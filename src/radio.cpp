/**
 * @file radio.cpp
 * @brief Contrôle du module radio SX1276 et routines d'interruption.
 * @version 1.6.2
 * @author Paul Miailhe
 * @date 27/06/2026
 * 
 * Version 1.6.2 : Alignement RF et suppression du saut de ligne série pour NectarMC.
 */

#include "header.h"

// Variables d'état d'interruption et d'horloge
volatile bool enableInterrupt = true;
volatile RadioIrqMode radioIrqMode = RadioIrqMode::IDLE;
ESP32Time rtc;

// Descripteurs globaux FreeRTOS définis pour la synchronisation inter-cœur
SemaphoreHandle_t rxSemaphore = NULL;
SemaphoreHandle_t txDoneSemaphore = NULL;
SemaphoreHandle_t radioMutex = NULL;
QueueHandle_t rxQueue = NULL;

// Métadonnées de la dernière trame pour l'affichage OLED
char dispStatus[32] = "RX:0";
static uint32_t rxCount = 0;
uint32_t errCount = 0;
uint32_t txCount = 0;
uint32_t txErrCount = 0;
unsigned long lastTxTimeMs = 0;
bool lastTxOk = true;
char dispSsidApid[32] = "No Frame";
float dispRssi = 0.0;
float dispSnr = 0.0;
bool dispHasFrame = false;
bool displayNeedsUpdate = false;

// Variables de statistiques globales pour l'OLED
unsigned long lastTrackerPacketTime[256] = {0};
uint32_t bytesReceivedThisSecond = 0;

// Spinlock pour la protection des variables d'affichage et de configuration partagées entre cœurs
portMUX_TYPE dispMux = portMUX_INITIALIZER_UNLOCKED;

/**
 * @brief Retourne une copie thread-safe de la configuration LoRa active.
 */
LoRaConfig getActiveConfigSnapshot() {
  LoRaConfig snapshot;
  taskENTER_CRITICAL(&dispMux);
  snapshot = activeConfig;
  taskEXIT_CRITICAL(&dispMux);
  return snapshot;
}

/**
 * @brief Routine de Service d'Interruption (ISR) déclenchée sur DIO0 (RX_DONE ou TX_DONE).
 *
 * Doit impérativement être placée en mémoire IRAM (attribut IRAM_ATTR) pour éviter
 * tout blocage système lors de l'accès simultané à la flash / carte SD.
 */
void IRAM_ATTR setFlag(void) {
  if (!enableInterrupt) {
    return;
  }
  BaseType_t xHigherPriorityTaskWoken = pdFALSE;
  RadioIrqMode mode = radioIrqMode;
  if (mode == RadioIrqMode::TX) {
    if (txDoneSemaphore != NULL) {
      xSemaphoreGiveFromISR(txDoneSemaphore, &xHigherPriorityTaskWoken);
    }
  } else if (mode == RadioIrqMode::RX) {
    if (rxSemaphore != NULL) {
      xSemaphoreGiveFromISR(rxSemaphore, &xHigherPriorityTaskWoken);
    }
  }
  if (xHigherPriorityTaskWoken == pdTRUE) {
    portYIELD_FROM_ISR();
  }
}

/**
 * @brief Initialise et configure le module LoRa SX1276 avec les réglages actifs.
 * @param u8g2 Pointeur vers l'afficheur OLED.
 * @param radio Pointeur vers l'instance de l'émetteur-récepteur SX1276 de RadioLib.
 *
 * Configure la fréquence, la bande passante, le spreading factor, la limite de courant,
 * active le CRC matériel et attache la routine d'interruption DIO0.
 * Bloque l'exécution avec un message d'erreur sur l'OLED en cas de panne matérielle.
 */
void RadioSettings(U8G2_SSD1306_128X64_NONAME_F_HW_I2C* u8g2, SX1276 *radio) {
  Serial.println("[SX1276] Initializing ...");
  rtc.setTime(0); // Démarrage à l'Epoch 0 (1er janvier 1970)

  int state = radio->begin(activeConfig.frequency);

  if (state == RADIOLIB_ERR_NONE) {
    radio->setOutputPower(activeConfig.txPower);
    radio->setBandwidth(activeConfig.bandwidth);
    radio->setCurrentLimit(120);
    radio->setSpreadingFactor(activeConfig.spreadingFactor);
    radio->setCRC(activeConfig.crcEnable, activeConfig.crcMode);
    radio->setDio0Action(setFlag, RISING);
    radioIrqMode = RadioIrqMode::RX;
    state = radio->startReceive();

    Serial.println("[SX1276] Complete!");
  } else {
    Serial.printf("[SX1276] begin FAILED, code: %d\n", state);
    u8g2->clearBuffer();
    u8g2->drawStr(0, 12, "Initializing radio: FAIL!");
    u8g2->sendBuffer();
    while (true) { delay(100); }
  }

  if (state != RADIOLIB_ERR_NONE) {
    Serial.printf("[SX1276] startReceive FAILED, code: %d\n", state);
    u8g2->clearBuffer();
    u8g2->drawStr(0, 12, "Initializing radio: FAIL!");
    u8g2->sendBuffer();
    while (true) { delay(100); }
  }
}

/**
 * @brief Lit et calcule la tension de la batterie.
 * @return La tension de la batterie filtrée en volts.
 * 
 * Effectue un suréchantillonnage (moyenne sur 8 mesures) sur la broche ADC BATTERY_PIN.
 * Valide si la tension dépasse 4.4V pour détecter l'alimentation directe via USB.
 */
float readBatteryVoltage() {
  uint32_t sum = 0;
  for (int i = 0; i < 8; i++) {
    sum += analogRead(BATTERY_PIN);
    delayMicroseconds(10);
  }
  float avgAdc = sum / 8.0;
  // Conversion pour cartes LilyGO LoRa32 avec pont diviseur interne 100k/100k
  float voltage = (avgAdc / 4095.0) * 3.3 * 2.0 * 1.05;
  return voltage;
}

/**
 * @brief Enregistre une erreur RX de manière thread-safe sans formatage dans la section critique.
 */
static void recordRxError(const char *reason, float localRssi, float localSnr, bool updateSignal) {
  uint32_t snapRx = 0;
  uint32_t snapErr = 0;
  taskENTER_CRITICAL(&dispMux);
  errCount++;
  snapRx = rxCount;
  snapErr = errCount;
  taskEXIT_CRITICAL(&dispMux);

  char tempStatus[32];
  snprintf(tempStatus, sizeof(tempStatus), "RX:%lu E:%lu", (unsigned long)(snapRx % 1000), (unsigned long)(snapErr % 1000));

  taskENTER_CRITICAL(&dispMux);
  strcpy(dispStatus, tempStatus);
  if (reason != nullptr) {
    strncpy(dispSsidApid, reason, sizeof(dispSsidApid) - 1);
    dispSsidApid[sizeof(dispSsidApid) - 1] = '\0';
  }
  if (updateSignal) {
    dispRssi = localRssi;
    dispSnr = localSnr;
  }
  displayNeedsUpdate = true;
  taskEXIT_CRITICAL(&dispMux);
}

/**
 * @brief Extrait la charge utile brute et les paramètres physiques d'une trame LoRa reçue.
 * @param radio Pointeur vers le composant SX1276.
 * @param byteArr Tableau recevant la charge utile décodée.
 * @param maxLen Capacité maximale du tableau de réception.
 * @param outRssi Pointeur recevant la valeur RSSI du paquet (en dBm).
 * @param outSnr Pointeur recevant la valeur SNR du paquet (en dB).
 * @return Taille du paquet reçu en octets, ou 0 en cas d'absence de paquet ou d'erreur.
 *
 * NOTE : L'appelant doit détenir radioMutex avant d'invoquer cette fonction.
 */
size_t RadioReceive(SX1276 *radio, uint8_t* byteArr, size_t maxLen, float *outRssi, float *outSnr) {
  // Désactiver les interruptions le temps de traiter le paquet
  enableInterrupt = false;

  LoRaConfig cfg = getActiveConfigSnapshot();

  // Obtenir la taille du paquet reçu
  size_t length = radio->getPacketLength();
  if (length > maxLen) {
    length = maxLen;
  }

  int state = radio->readData(byteArr, length);

  if (state == RADIOLIB_ERR_NONE) {
    // Si le CRC matériel est désactivé (Option B), on vérifie le CRC logiciel avant de valider la trame
    if (!cfg.crcEnable) {
      if (length < 6) {
        recordRxError("Invalid size (<6B)", 0.0f, 0.0f, false);
        *outRssi = 0;
        *outSnr = 0;
        RadioStartListen(radio);
        return 0;
      }

      uint16_t receivedCrc = byteArr[length - 2] | (byteArr[length - 1] << 8);
      uint16_t calculatedCrc = calculate_crc16(byteArr, length - 2);

      if (calculatedCrc != receivedCrc) {
        recordRxError("CRC Error (Soft)", 0.0f, 0.0f, false);
        *outRssi = 0;
        *outSnr = 0;
        RadioStartListen(radio);
        return 0;
      }

      // Retirer les 2 octets de CRC
      length -= 2;
    }

    // Lecture RSSI/SNR via SPI en dehors de la section critique (évite le blocage SPI)
    float localRssi = radio->getRSSI();
    float localSnr = radio->getSNR();

    // Validation stricte du format NectarMC :
    // 1. Vérification de la taille minimale (4 octets : MAGIC, ID_MISSION, payload_size)
    if (length < 4) {
      recordRxError("Invalid size (<4B)", localRssi, localSnr, true);
      *outRssi = 0;
      *outSnr = 0;
      RadioStartListen(radio);
      return 0;
    }

    // 2. Vérification du Magic Byte
    if (byteArr[0] != NECTAR_MAGIC) {
      recordRxError("Bad Magic Byte", localRssi, localSnr, true);
      *outRssi = 0;
      *outSnr = 0;
      RadioStartListen(radio);
      return 0;
    }

    // 3. Vérification de la cohérence de taille (payload_size vs longueur réelle)
    if (byteArr[3] != (length - 4)) {
      recordRxError("Size Mismatch", localRssi, localSnr, true);
      *outRssi = 0;
      *outSnr = 0;
      RadioStartListen(radio);
      return 0;
    }

    // Décodage du couple SSID et APID (Trame garantie NectarMC >= 4 octets)
    uint16_t id_mission = byteArr[1] | (byteArr[2] << 8);
    uint8_t apid = id_mission & 0x3F;
    uint8_t ssid_num = (id_mission >> 6) & 0xFF;
    uint8_t ssid_type = (id_mission >> 14) & 0x03;
    const char* ssid_prefix = getSsidPrefix(ssid_type);

    uint32_t nextRx = 0;
    uint32_t snapErr = 0;
    taskENTER_CRITICAL(&dispMux);
    rxCount++;
    nextRx = rxCount;
    snapErr = errCount;
    taskEXIT_CRITICAL(&dispMux);

    // Pré-formatage des chaînes de caractères hors section critique (Performance)
    char tempStatus[32];
    char tempSsidApid[32];
    uint32_t dispRx = nextRx % 1000;
    uint32_t dispErr = snapErr % 1000;

    if (snapErr == 0) {
      snprintf(tempStatus, sizeof(tempStatus), "RX:%lu", (unsigned long)dispRx);
    } else {
      snprintf(tempStatus, sizeof(tempStatus), "RX:%lu E:%lu", (unsigned long)dispRx, (unsigned long)dispErr);
    }
    snprintf(tempSsidApid, sizeof(tempSsidApid), "%s%d (APID:%d)", ssid_prefix, ssid_num, apid);

    // Section critique ultra-rapide (copies mémoire directes)
    taskENTER_CRITICAL(&dispMux);
    strcpy(dispStatus, tempStatus);
    strcpy(dispSsidApid, tempSsidApid);
    lastTrackerPacketTime[ssid_num] = millis();
    dispRssi = localRssi;
    dispSnr = localSnr;
    dispHasFrame = true;
    bytesReceivedThisSecond += length;
    displayNeedsUpdate = true;
    taskEXIT_CRITICAL(&dispMux);

    *outRssi = localRssi;
    *outSnr = localSnr;
    RadioStartListen(radio);
    return length;
  } else {
    // RADIOLIB_ERR_CRC_MISMATCH ou autre erreur de lecture radio
    float localRssi = radio->getRSSI();
    float localSnr = radio->getSNR();
    recordRxError(state == RADIOLIB_ERR_CRC_MISMATCH ? "CRC Error (HW)" : "RX Read Error", localRssi, localSnr, true);
    *outRssi = 0;
    *outSnr = 0;
    RadioStartListen(radio);
    return 0;
  }
}

/**
 * @brief Émet une trame binaire brute sur le lien LoRa (ex: télécommande NECTAR-TC-1).
 * @param radio Pointeur vers le composant SX1276.
 * @param data Pointeur vers les octets bruts à émettre.
 * @param len Longueur de la trame en octets (1 à MAX_FRAME_SIZE).
 * @return RADIOLIB_ERR_NONE en cas de succès, ou le code d'erreur RadioLib.
 *
 * Prend radioMutex avec un timeout borné, calcule dynamiquement le timeout depuis
 * le Time-on-Air LoRa, déclenche une émission non-bloquante par interruption DIO0
 * (txDoneSemaphore) avec secours par polling SPI, puis restaure proprement l'écoute RX.
 */
int RadioTransmit(SX1276 *radio, const uint8_t *data, size_t len) {
  if (radio == nullptr || data == nullptr || len == 0) {
    return RADIOLIB_ERR_UNKNOWN;
  }
  if (len > MAX_FRAME_SIZE) {
    return RADIOLIB_ERR_PACKET_TOO_LONG;
  }

  int state = RADIOLIB_ERR_TX_TIMEOUT;
  feedTaskWatchdog();
  if (xSemaphoreTake(radioMutex, pdMS_TO_TICKS(5000)) == pdTRUE) {
    feedTaskWatchdog();
    // Suspendre la capture ISR et passer la radio en veille avant de reconfigurer DIO0
    enableInterrupt = false;
    radioIrqMode = RadioIrqMode::IDLE;
    radio->standby();

    // Purger un éventuel jeton TX résiduel
    if (txDoneSemaphore != NULL) {
      xSemaphoreTake(txDoneSemaphore, 0);
    }

    // Timeout dynamique basé sur le Time-on-Air LoRa (en µs -> ms) + marge de sécurité
    uint32_t toaMs = (uint32_t)(radio->getTimeOnAir(len) / 1000UL);
    uint32_t txTimeoutMs = toaMs + TX_TIMEOUT_MARGIN_MS;
    if (txTimeoutMs < TX_TIMEOUT_MIN_MS) {
      txTimeoutMs = TX_TIMEOUT_MIN_MS;
    } else if (txTimeoutMs > TX_TIMEOUT_MAX_MS) {
      txTimeoutMs = TX_TIMEOUT_MAX_MS;
    }

    // Armer le mode d'interruption TX puis démarrer l'émission matérielle asynchrone
    radioIrqMode = RadioIrqMode::TX;
    enableInterrupt = true;

    state = radio->startTransmit(const_cast<uint8_t*>(data), len);
    if (state == RADIOLIB_ERR_NONE) {
      bool txDone = false;
      if (txDoneSemaphore != NULL) {
        // Attente découpée en tranches pour nourrir le TWDT même en SF12 (ToA long)
        uint32_t remainingMs = txTimeoutMs;
        while (remainingMs > 0) {
          uint32_t sliceMs = (remainingMs > TASK_WDT_HEARTBEAT_MS) ? TASK_WDT_HEARTBEAT_MS : remainingMs;
          if (xSemaphoreTake(txDoneSemaphore, pdMS_TO_TICKS(sliceMs)) == pdTRUE) {
            txDone = true;
            break;
          }
          feedTaskWatchdog();
          remainingMs -= sliceMs;
        }
      }

      if (!txDone) {
        // Failsafe SPI si l'interruption DIO0 TX_DONE a été manquée
        if (radio->getIRQFlags() & RADIOLIB_SX127X_CLEAR_IRQ_FLAG_TX_DONE) {
          txDone = true;
          serialLogLocked("[WARNING] DIO0 TX_DONE interrupt missed! Recovered via SPI polling.\n");
        } else {
          // Failsafe thermique PA : forcer la sortie d'émission
          state = RADIOLIB_ERR_TX_TIMEOUT;
        }
      }

      // Finaliser proprement l'émission (flush dernier bit, clear IRQ, standby)
      int finishState = radio->finishTransmit();
      if (txDone && finishState != RADIOLIB_ERR_NONE) {
        state = finishState;
      }
      feedTaskWatchdog();
    } else {
      radio->standby();
    }

    // Restaurer l'écoute RX de manière atomique avant de libérer radioMutex
    enableInterrupt = false;
    radioIrqMode = RadioIrqMode::IDLE;
    if (rxSemaphore != NULL) {
      xSemaphoreTake(rxSemaphore, 0);
    }
    RadioStartListen(radio);
    feedTaskWatchdog();
    xSemaphoreGive(radioMutex);
  }

  taskENTER_CRITICAL(&dispMux);
  if (state == RADIOLIB_ERR_NONE) {
    txCount++;
    lastTxOk = true;
  } else {
    txErrCount++;
    lastTxOk = false;
  }
  lastTxTimeMs = millis();
  displayNeedsUpdate = true;
  taskEXIT_CRITICAL(&dispMux);

  return state;
}

/**
 * @brief Repasse le composant RF en écoute de réception et réactive sa routine d'interruption.
 * @param radio Pointeur vers le composant SX1276.
 */
void RadioStartListen(SX1276 *radio) {
  radioIrqMode = RadioIrqMode::RX;
  radio->startReceive();
  enableInterrupt = true;
}