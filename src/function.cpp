/**
 * @file function.cpp
 * @brief Fonctions utilitaires, gestion de la carte SD, de l'OLED et de la configuration NVS.
 * @version 1.6.2
 * @author Paul Miailhe
 * @date 27/06/2026
 * 
 * Version 1.6.2 : Alignement RF et suppression du saut de ligne série pour NectarMC.
 */

#include "header.h"
#include <Preferences.h>

SemaphoreHandle_t sdMutex = NULL;

static bool s_twdtEnabled = false;
static esp_reset_reason_t s_bootResetReason = ESP_RST_UNKNOWN;
static bool s_bootResetReasonCached = false;

/**
 * @brief Convertit un code esp_reset_reason_t en chaîne lisible.
 */
const char* getResetReasonString(esp_reset_reason_t reason) {
  switch (reason) {
    case ESP_RST_POWERON:   return "POWERON";
    case ESP_RST_EXT:       return "EXT_PIN";
    case ESP_RST_SW:        return "SW_RESET";
    case ESP_RST_PANIC:     return "PANIC";
    case ESP_RST_INT_WDT:   return "INT_WDT";
    case ESP_RST_TASK_WDT:  return "TASK_WDT";
    case ESP_RST_WDT:       return "OTHER_WDT";
    case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
    case ESP_RST_BROWNOUT:  return "BROWNOUT";
    case ESP_RST_SDIO:      return "SDIO";
    default:                return "UNKNOWN";
  }
}

/**
 * @brief Retourne (et met en cache) la raison du dernier redémarrage de l'ESP32.
 */
esp_reset_reason_t getBootResetReason() {
  if (!s_bootResetReasonCached) {
    s_bootResetReason = esp_reset_reason();
    s_bootResetReasonCached = true;
  }
  return s_bootResetReason;
}

/**
 * @brief Initialise ou reconfigure le Task Watchdog Timer (TWDT) matériel.
 * @param timeoutSec Délai maximal en secondes avant panic/reboot.
 * @return true si le TWDT est actif, false en cas d'erreur.
 */
bool initHardwareWatchdog(uint32_t timeoutSec) {
  esp_err_t err = ESP_FAIL;
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
  esp_task_wdt_config_t wdtCfg = {
    .timeout_ms = timeoutSec * 1000U,
    .idle_core_mask = (1U << 0), // Conserve la surveillance de IDLE0
    .trigger_panic = true
  };
  err = esp_task_wdt_reconfigure(&wdtCfg);
  if (err == ESP_ERR_INVALID_STATE) {
    err = esp_task_wdt_init(&wdtCfg);
  }
#else
  err = esp_task_wdt_init(timeoutSec, true);
#endif
  s_twdtEnabled = (err == ESP_OK);
  return s_twdtEnabled;
}

/**
 * @brief Indique si le TWDT matériel a été configuré avec succès.
 */
bool isHardwareWatchdogEnabled() {
  return s_twdtEnabled;
}

/**
 * @brief Réinitialise le TWDT pour la tâche appelante si elle y est abonnée.
 */
void feedTaskWatchdog() {
  if (s_twdtEnabled && esp_task_wdt_status(NULL) == ESP_OK) {
    esp_task_wdt_reset();
  }
}



/**
 * @brief Détecte, initialise et affiche l'état de la carte SD au démarrage.
 * @param u8g2 Pointeur vers l'écran OLED.
 * @param SDSPI Bus SPI dédié à la carte SD.
 * @param SDCard Variable de retour indiquant si la carte est active.
 * 
 * Configure le bus SPI et démarre le système de fichiers SD.
 * - En cas d'échec : Lance un avertissement visuel clignotant sur l'écran (triangle '⚠').
 * - En cas de réussite : Affiche un logo circulaire de validation '✓' et la taille de la carte.
 */
void SDCardDetection(U8G2_SSD1306_128X64_NONAME_F_HW_I2C* u8g2, SPIClass* SDSPI, bool* SDCard) {
  pinMode(SDCARD_MISO, INPUT_PULLUP);
  SDSPI->begin(SDCARD_SCLK, SDCARD_MISO, SDCARD_MOSI, SDCARD_CS);

  u8g2->setFont(u8g2_font_ncenB08_tr);
  if (!SD.begin(SDCARD_CS, *SDSPI, 20000000)) {
    *SDCard = false;
    Serial.println("[SD] Initialization FAILED!");
    
    // Alerte clignotante en cas d'erreur de carte SD (6 itérations de 300ms = 1.8s)
    for (int i = 0; i < 6; i++) {
      u8g2->clearBuffer();
      if (i % 2 == 0) {
        // Dessin du triangle d'avertissement
        u8g2->drawLine(64, 10, 46, 38);
        u8g2->drawLine(64, 10, 82, 38);
        u8g2->drawLine(46, 38, 82, 38);
        u8g2->drawLine(64, 11, 47, 37);
        u8g2->drawLine(64, 11, 81, 37);
        u8g2->drawLine(47, 37, 81, 37);
        
        // Point d'exclamation au centre
        u8g2->drawBox(63, 18, 2, 10);
        u8g2->drawBox(63, 31, 2, 2);
        
        // Libellé de l'erreur
        int w = u8g2->getStrWidth("SD CARD: FAILED!");
        u8g2->drawStr((128 - w) / 2, 56, "SD CARD: FAILED!");
      }
      u8g2->sendBuffer();
      delay(300);
    }
  }  
  else {
    *SDCard = true;
    uint32_t cardSize = SD.cardSize() / (1024 * 1024);
    Serial.printf("[SD] Initialization OK. Size: %.2f GB\n", cardSize / 1024.0);

    // Écran de succès graphique
    u8g2->clearBuffer();
    
    // Cercle de validation
    u8g2->drawCircle(64, 26, 14);
    u8g2->drawCircle(64, 26, 13);
    
    // Symbole '✓' (coche) tracé manuellement
    u8g2->drawLine(55, 25, 61, 31);
    u8g2->drawLine(55, 26, 61, 32);
    u8g2->drawLine(55, 27, 61, 33);
    
    u8g2->drawLine(61, 31, 73, 19);
    u8g2->drawLine(61, 32, 73, 20);
    u8g2->drawLine(61, 33, 73, 21);

    // Affichage textuel de la capacité de stockage détectée
    char buf[64];
    snprintf(buf, sizeof(buf), "SD CARD: OK (%.1f GB)", cardSize / 1024.0);
    int w = u8g2->getStrWidth(buf);
    u8g2->drawStr((128 - w) / 2, 56, buf);
    
    u8g2->sendBuffer();
    delay(1500);
  }
}

/**
 * @brief Calcule et affiche l'espace disponible sur la carte SD via le port série.
 */
void checkSDCardSpace() {
  uint64_t totalBytes = SD.totalBytes();
  uint64_t usedBytes = SD.usedBytes();
  uint64_t freeBytes = totalBytes - usedBytes;

  double freeSpaceGB = freeBytes / (1024.0 * 1024.0 * 1024.0);
  double totalSpaceGB = totalBytes / (1024.0 * 1024.0 * 1024.0);

  Serial.printf("[SD] Free Space: %.2f GB / %.2f GB\n", freeSpaceGB, totalSpaceGB);
}

/**
 * @brief Enregistre les métadonnées et la charge utile brute d'une trame dans le fichier log CSV.
 * @param filepath Chemin absolu du fichier log (ex: "/log_0.csv").
 * @param frame Pointeur vers le tableau de données reçues.
 * @param length Taille en octets de la trame brute.
 * @param rssi Valeur RSSI (puissance du signal radio reçu).
 * @param snr Rapport signal/bruit (SNR).
 * @param ssid_str Chaîne de caractères décrivant l'identifiant du tracker.
 * @param apid Code de l'APID du tracker.
 * 
 * Cette fonction est optimisée pour minimiser le temps de traitement dans la boucle
 * principale. Elle écrit une ligne au format CSV :
 * Index,Timestamp,Length,RSSI,SNR,SSID,APID,RawFrame
 * La trame est écrite en hexadécimal continu rapide grâce à une table statique,
 * ce qui évite les conversions lentes basées sur 'sprintf'.
 */
void writeFrameToFile(const char* filepath, const uint8_t* frame, size_t length, float rssi, float snr, const char* ssid_str, uint8_t apid, uint32_t timestamp) {
  static uint32_t logPacketCount = 0;
  if (filepath == nullptr || frame == nullptr || ssid_str == nullptr) {
    return;
  }

  // Timeout court pour ne jamais bloquer la télémétrie temps réel si AT+DUMP utilise la carte SD
  if (sdMutex != NULL && xSemaphoreTake(sdMutex, pdMS_TO_TICKS(200)) != pdTRUE) {
    return;
  }

  logPacketCount++;

  File log = SD.open(filepath, FILE_APPEND);
  if (log) {
    // 1. Index du message reçu pour cette session
    log.print(logPacketCount);
    log.print(",");

    // 2. Horodatage (HH:MM:SS) dérivé du timestamp capturé au moment de la réception
    uint32_t secOfDay = timestamp % 86400UL;
    uint32_t hh = secOfDay / 3600UL;
    uint32_t mm = (secOfDay % 3600UL) / 60UL;
    uint32_t ss = secOfDay % 60UL;
    char timeStr[16];
    snprintf(timeStr, sizeof(timeStr), "%02lu:%02lu:%02lu",
             (unsigned long)hh, (unsigned long)mm, (unsigned long)ss);
    log.print(timeStr);
    log.print(",");

    // 3. Nombre d'octets de la trame
    log.print(length);
    log.print(",");

    // 4. Paramètres physiques radio
    log.print(rssi);
    log.print(",");
    log.print(snr);
    log.print(",");

    // 5. SSID décodé et APID
    log.print(ssid_str);
    log.print(",");
    log.print(apid);
    log.print(",");

    // 6. Charge utile brute convertie en Hexadécimal continu (static protégé par sdMutex)
    static const char hexChars[] = "0123456789ABCDEF";
    static char hexBuffer[MAX_FRAME_SIZE * 2 + 1];
    size_t safeLen = (length > MAX_FRAME_SIZE) ? MAX_FRAME_SIZE : length;
    for (size_t i = 0; i < safeLen; i++) {
      hexBuffer[i * 2] = hexChars[(frame[i] >> 4) & 0x0F];
      hexBuffer[i * 2 + 1] = hexChars[frame[i] & 0x0F];
    }
    hexBuffer[safeLen * 2] = '\0';
    log.println(hexBuffer);

    log.close();
  } else {
    serialLogLocked("[SD] Error: Failed to open log file. SD card marked as OFFLINE.\n");
    *SDCard = false;
  }

  if (sdMutex != NULL) {
    xSemaphoreGive(sdMutex);
  }
}

/**
 * @brief Récupère les configurations LoRa enregistrées en mémoire non-volatile (NVS).
 *
 * Si aucune configuration personnalisée n'est stockée, applique les valeurs
 * par défaut issues de la bande native de la carte de développement.
 */
void loadLoRaConfig() {
  Preferences prefs;

  // Ouvre le namespace "loracfg" en mode lecture seule pour plus de sécurité
  prefs.begin("loracfg", true);

  // Lecture ou application des valeurs par défaut si non trouvées
  activeConfig.frequency = prefs.getFloat("freq", DEFAULT_FREQUENCY);
  activeConfig.spreadingFactor = prefs.getUChar("sf", DEFAULT_SF);
  activeConfig.bandwidth = prefs.getFloat("bw", DEFAULT_BW);
  activeConfig.crcEnable = prefs.getBool("crc", true);
  activeConfig.crcMode = prefs.getBool("crcMode", false);
  activeConfig.activeFrameFormat = prefs.getUChar("fmt", DEFAULT_FRAME_FORMAT);
  activeConfig.txPower = prefs.getChar("txPwr", DEFAULT_TX_POWER);
  if (activeConfig.txPower < TX_POWER_MIN || activeConfig.txPower > TX_POWER_MAX) {
    activeConfig.txPower = DEFAULT_TX_POWER;
  }

  prefs.end(); // Fermeture propre de la NVS

  Serial.printf("[CONFIG] Loaded from NVS: Freq=%.3f MHz, SF=%d, BW=%.1f kHz, CRC=%s (Mode=%s), FMT=%d, PWR=%d dBm\n",
                activeConfig.frequency, activeConfig.spreadingFactor, activeConfig.bandwidth,
                activeConfig.crcEnable ? "ON" : "OFF", activeConfig.crcMode ? "IBM" : "CCITT",
                activeConfig.activeFrameFormat, activeConfig.txPower);
}

/**
 * @brief Enregistre définitivement la configuration radio actuelle dans la NVS.
 */
void saveLoRaConfig() {
  LoRaConfig cfg = getActiveConfigSnapshot();
  Preferences prefs;
  prefs.begin("loracfg", false);

  prefs.putFloat("freq", cfg.frequency);
  prefs.putUChar("sf", cfg.spreadingFactor);
  prefs.putFloat("bw", cfg.bandwidth);
  prefs.putBool("crc", cfg.crcEnable);
  prefs.putBool("crcMode", cfg.crcMode);
  prefs.putUChar("fmt", cfg.activeFrameFormat);
  prefs.putChar("txPwr", cfg.txPower);

  prefs.end();

  serialLogLocked("[CONFIG] Saved current config to NVS.\n");
}

/**
 * @brief Supprime l'intégralité des configurations stockées dans la NVS.
 * 
 * Permet de restaurer les paramètres d'usine lors d'un appel ultérieur ou d'un reboot.
 */
void resetLoRaConfig() {
  Preferences prefs;
  prefs.begin("loracfg", false);
  
  prefs.clear(); // Supprime toutes les clés du namespace
  
  prefs.end();
  
  Serial.println("[CONFIG] NVS configuration cleared.");
}