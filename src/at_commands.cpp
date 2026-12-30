/**
 * @file at_commands.cpp
 * @brief Gestion de l'analyse, du décodage et de l'application des commandes AT.
 * @version 1.6.2
 * @author Paul Miailhe
 * @date 27/06/2026
 * 
 * Version 1.6.2 : Alignement RF et suppression du saut de ligne série pour NectarMC.
 */

#include "header.h"
#include <strings.h>

/**
 * @brief Convertit un caractère hexadécimal ASCII en quartet (0-15), ou -1 si invalide.
 */
static int hexNibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

/**
 * @brief Décode une chaîne hexadécimale (espaces tolérés) en tableau d'octets.
 * @param hexStr Chaîne hexadécimale source (ex: "EB90810A0101008D88").
 * @param outBuf Tampon de destination.
 * @param maxLen Capacité maximale de outBuf en octets.
 * @return Nombre d'octets décodés (>0), 0 si vide, -1 caractère invalide,
 *         -2 nombre impair de quartets, -3 dépassement de maxLen.
 */
int parseHexPayload(const char *hexStr, uint8_t *outBuf, size_t maxLen) {
  if (hexStr == nullptr || outBuf == nullptr) {
    return -1;
  }

  size_t outLen = 0;
  int highNibble = -1;

  for (const char *p = hexStr; *p != '\0'; ++p) {
    char c = *p;
    if (c == ' ' || c == '\t') {
      continue;
    }

    int nib = hexNibble(c);
    if (nib < 0) {
      return -1;
    }

    if (highNibble < 0) {
      highNibble = nib;
    } else {
      if (outLen >= maxLen) {
        return -3;
      }
      outBuf[outLen++] = (uint8_t)((highNibble << 4) | nib);
      highNibble = -1;
    }
  }

  if (highNibble >= 0) {
    return -2;
  }

  return (int)outLen;
}

static Stream* getResponseStream(ResponseChannel channel) {
  if (channel == ResponseChannel::USB_SERIAL) {
    return &Serial;
  }
#if ENABLE_BLUETOOTH
  if (channel == ResponseChannel::BLUETOOTH) {
    return &SerialBT;
  }
#endif
  return nullptr;
}

static bool hasPathTraversal(const char *path) {
  return (path == nullptr || path[0] == '\0' || strstr(path, "..") != nullptr);
}

/**
 * @brief Écoute et accumule les commandes série sur l'USB et le Bluetooth.
 * @param radio Pointeur vers le module radio SX1276.
 */
void checkSerialCommands(SX1276 *radio) {
  static char serialBuf[AT_CMD_BUF_SIZE];
  static size_t serialIdx = 0;
  static bool serialDiscard = false;

  // Lecture des commandes sur le port USB
  while (Serial.available() > 0) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      if (serialDiscard) {
        serialDiscard = false;
        serialIdx = 0;
      } else if (serialIdx > 0) {
        serialBuf[serialIdx] = '\0';
        handleConfigCommand(serialBuf, ResponseChannel::USB_SERIAL, radio);
        serialIdx = 0;
      }
    } else if (serialDiscard) {
      continue;
    } else if (serialIdx < sizeof(serialBuf) - 1) {
      serialBuf[serialIdx++] = c;
    } else {
      // Commande trop longue : rejeter jusqu'au prochain retour chariot/ligne
      serialIdx = 0;
      serialDiscard = true;
      serialPrintfLocked(ResponseChannel::USB_SERIAL, "ERROR: Command too long (max %u chars)\n", (unsigned)(AT_CMD_BUF_SIZE - 1));
    }
  }

#if ENABLE_BLUETOOTH
  static char btBuf[AT_CMD_BUF_SIZE];
  static size_t btIdx = 0;
  static bool btDiscard = false;

  // Lecture des commandes sur le port Bluetooth SPP
  while (SerialBT.available() > 0) {
    char c = (char)SerialBT.read();
    if (c == '\n' || c == '\r') {
      if (btDiscard) {
        btDiscard = false;
        btIdx = 0;
      } else if (btIdx > 0) {
        btBuf[btIdx] = '\0';
        handleConfigCommand(btBuf, ResponseChannel::BLUETOOTH, radio);
        btIdx = 0;
      }
    } else if (btDiscard) {
      continue;
    } else if (btIdx < sizeof(btBuf) - 1) {
      btBuf[btIdx++] = c;
    } else {
      btIdx = 0;
      btDiscard = true;
      serialPrintfLocked(ResponseChannel::BLUETOOTH, "ERROR: Command too long (max %u chars)\n", (unsigned)(AT_CMD_BUF_SIZE - 1));
    }
  }
#endif
}

/**
 * @brief Analyse, décode et applique les commandes de configuration au format AT.
 * @param cmd Tampon de la ligne de commande reçue.
 * @param channel Canal de réponse (USB ou Bluetooth).
 * @param radio Pointeur vers le module radio SX1276.
 */
void handleConfigCommand(const char* cmd, ResponseChannel channel, SX1276 *radio) {
  // Ignorer silencieusement si la commande ne commence pas par "AT" (insensible à la casse)
  if (cmd == nullptr || strncasecmp(cmd, "AT", 2) != 0) {
    return;
  }

  // AT
  if (strcasecmp(cmd, "AT") == 0) {
    serialPrintlnLocked(channel, "OK");
    return;
  }

  // AT+SEND=<hex> : Mise en file asynchrone d'une télécommande NECTAR-TC-1 vers vTxTelecommandTask
  if (strncasecmp(cmd, "AT+SEND=", 8) == 0) {
    static uint8_t txBuf[MAX_FRAME_SIZE];
    int parsedLen = parseHexPayload(cmd + 8, txBuf, MAX_FRAME_SIZE);
    if (parsedLen == 0) {
      serialPrintlnLocked(channel, "ERROR: Empty hex payload");
      return;
    } else if (parsedLen == -1) {
      serialPrintlnLocked(channel, "ERROR: Invalid hex character");
      return;
    } else if (parsedLen == -2) {
      serialPrintlnLocked(channel, "ERROR: Odd number of hex digits");
      return;
    } else if (parsedLen == -3) {
      serialPrintfLocked(channel, "ERROR: Payload too large (max %d bytes)\n", MAX_FRAME_SIZE);
      return;
    }

    if (!enqueueTelecommand(txBuf, (size_t)parsedLen, channel)) {
      serialPrintlnLocked(channel, "ERROR: TX queue full");
    }
    return;
  }

  // AT+PWR=<2-17> ou AT+PWR? : Puissance d'émission LoRa en dBm
  if (strncasecmp(cmd, "AT+PWR=", 7) == 0) {
    int val = atoi(cmd + 7);
    if (val >= TX_POWER_MIN && val <= TX_POWER_MAX) {
      int state = RADIOLIB_ERR_UNKNOWN;
      feedTaskWatchdog();
      if (xSemaphoreTake(radioMutex, pdMS_TO_TICKS(5000)) == pdTRUE) {
        state = radio->setOutputPower((int8_t)val);
        RadioStartListen(radio);
        xSemaphoreGive(radioMutex);
      }
      feedTaskWatchdog();
      if (state == RADIOLIB_ERR_NONE) {
        taskENTER_CRITICAL(&dispMux);
        activeConfig.txPower = (int8_t)val;
        displayNeedsUpdate = true;
        taskEXIT_CRITICAL(&dispMux);
        serialPrintlnLocked(channel, "OK");
      } else {
        serialPrintfLocked(channel, "ERROR: %d\n", state);
      }
    } else {
      serialPrintfLocked(channel, "ERROR: TX power must be between %d and %d dBm\n", TX_POWER_MIN, TX_POWER_MAX);
    }
    return;
  } else if (strcasecmp(cmd, "AT+PWR?") == 0) {
    LoRaConfig cfg = getActiveConfigSnapshot();
    serialPrintfLocked(channel, "+PWR: %d\nOK\n", cfg.txPower);
    return;
  }

  // AT+TX? : Nombre cumulé de trames / télécommandes émises
  if (strcasecmp(cmd, "AT+TX?") == 0) {
    uint32_t snapTx = 0;
    taskENTER_CRITICAL(&dispMux);
    snapTx = txCount;
    taskEXIT_CRITICAL(&dispMux);
    serialPrintfLocked(channel, "+TX: %lu\nOK\n", (unsigned long)snapTx);
    return;
  }

  // AT+FREQ=<mhz> ou AT+FREQ?
  if (strncasecmp(cmd, "AT+FREQ=", 8) == 0) {
    float val = (float)atof(cmd + 8);
    if (val >= FREQ_MIN && val <= FREQ_MAX) {
      int state = RADIOLIB_ERR_UNKNOWN;
      feedTaskWatchdog();
      if (xSemaphoreTake(radioMutex, pdMS_TO_TICKS(5000)) == pdTRUE) {
        state = radio->setFrequency(val);
        RadioStartListen(radio);
        xSemaphoreGive(radioMutex);
      }
      feedTaskWatchdog();
      if (state == RADIOLIB_ERR_NONE) {
        taskENTER_CRITICAL(&dispMux);
        activeConfig.frequency = val;
        displayNeedsUpdate = true;
        taskEXIT_CRITICAL(&dispMux);
        serialPrintlnLocked(channel, "OK");
      } else {
        serialPrintfLocked(channel, "ERROR: %d\n", state);
      }
    } else {
      serialPrintfLocked(channel, "ERROR: Out of limits [%.1f - %.1f] MHz\n", FREQ_MIN, FREQ_MAX);
    }
  } else if (strcasecmp(cmd, "AT+FREQ?") == 0) {
    LoRaConfig cfg = getActiveConfigSnapshot();
    serialPrintfLocked(channel, "+FREQ: %.3f\nOK\n", cfg.frequency);
  }

  // AT+TIME=<epoch> ou AT+TIME?
  else if (strncasecmp(cmd, "AT+TIME=", 8) == 0) {
    uint32_t epoch = strtoul(cmd + 8, NULL, 10);
    rtc.setTime(epoch);
    serialPrintlnLocked(channel, "OK");
  } else if (strcasecmp(cmd, "AT+TIME?") == 0) {
    serialPrintfLocked(channel, "+TIME: %lu\nOK\n", (unsigned long)rtc.getEpoch());
  }

  // AT+RSSI?
  else if (strcasecmp(cmd, "AT+RSSI?") == 0) {
    float snapRssi = 0.0f;
    taskENTER_CRITICAL(&dispMux);
    snapRssi = dispRssi;
    taskEXIT_CRITICAL(&dispMux);
    serialPrintfLocked(channel, "+RSSI: %.1f\nOK\n", snapRssi);
  }

  // AT+SNR?
  else if (strcasecmp(cmd, "AT+SNR?") == 0) {
    float snapSnr = 0.0f;
    taskENTER_CRITICAL(&dispMux);
    snapSnr = dispSnr;
    taskEXIT_CRITICAL(&dispMux);
    serialPrintfLocked(channel, "+SNR: %.1f\nOK\n", snapSnr);
  }

  // AT+SIG?
  else if (strcasecmp(cmd, "AT+SIG?") == 0) {
    float snapRssi = 0.0f;
    float snapSnr = 0.0f;
    taskENTER_CRITICAL(&dispMux);
    snapRssi = dispRssi;
    snapSnr = dispSnr;
    taskEXIT_CRITICAL(&dispMux);
    serialPrintfLocked(channel, "+SIG: RSSI=%.1f, SNR=%.1f\nOK\n", snapRssi, snapSnr);
  }

  // AT+ERR?
  else if (strcasecmp(cmd, "AT+ERR?") == 0) {
    uint32_t snapErr = 0;
    taskENTER_CRITICAL(&dispMux);
    snapErr = errCount;
    taskEXIT_CRITICAL(&dispMux);
    serialPrintfLocked(channel, "+ERR: %lu\nOK\n", (unsigned long)snapErr);
  }

  // AT+SF=<6-12> ou AT+SF?
  else if (strncasecmp(cmd, "AT+SF=", 6) == 0) {
    int val = atoi(cmd + 6);
    if (val >= 6 && val <= 12) {
      int state = RADIOLIB_ERR_UNKNOWN;
      feedTaskWatchdog();
      if (xSemaphoreTake(radioMutex, pdMS_TO_TICKS(5000)) == pdTRUE) {
        state = radio->setSpreadingFactor((uint8_t)val);
        RadioStartListen(radio);
        xSemaphoreGive(radioMutex);
      }
      feedTaskWatchdog();
      if (state == RADIOLIB_ERR_NONE) {
        taskENTER_CRITICAL(&dispMux);
        activeConfig.spreadingFactor = (uint8_t)val;
        displayNeedsUpdate = true;
        taskEXIT_CRITICAL(&dispMux);
        serialPrintlnLocked(channel, "OK");
      } else {
        serialPrintfLocked(channel, "ERROR: %d\n", state);
      }
    } else {
      serialPrintlnLocked(channel, "ERROR: SF must be between 6 and 12");
    }
  } else if (strcasecmp(cmd, "AT+SF?") == 0) {
    LoRaConfig cfg = getActiveConfigSnapshot();
    serialPrintfLocked(channel, "+SF: %d\nOK\n", cfg.spreadingFactor);
  }

  // AT+BW=<khz> ou AT+BW?
  else if (strncasecmp(cmd, "AT+BW=", 6) == 0) {
    float val = (float)atof(cmd + 6);
    if (val > 0.0f) {
      int state = RADIOLIB_ERR_UNKNOWN;
      feedTaskWatchdog();
      if (xSemaphoreTake(radioMutex, pdMS_TO_TICKS(5000)) == pdTRUE) {
        state = radio->setBandwidth(val);
        RadioStartListen(radio);
        xSemaphoreGive(radioMutex);
      }
      feedTaskWatchdog();
      if (state == RADIOLIB_ERR_NONE) {
        taskENTER_CRITICAL(&dispMux);
        activeConfig.bandwidth = val;
        displayNeedsUpdate = true;
        taskEXIT_CRITICAL(&dispMux);
        serialPrintlnLocked(channel, "OK");
      } else {
        serialPrintfLocked(channel, "ERROR: %d\n", state);
      }
    } else {
      serialPrintlnLocked(channel, "ERROR: Bandwidth must be greater than 0");
    }
  } else if (strcasecmp(cmd, "AT+BW?") == 0) {
    LoRaConfig cfg = getActiveConfigSnapshot();
    serialPrintfLocked(channel, "+BW: %.1f\nOK\n", cfg.bandwidth);
  }

  // AT+CRC=0 ou AT+CRC=1 ou AT+CRC?
  else if (strncasecmp(cmd, "AT+CRC=", 7) == 0) {
    int enable = -1;
    int mode = 0; // Default to CCITT
    int numArgs = sscanf(cmd + 7, "%d,%d", &enable, &mode);
    if (numArgs >= 1 && (enable == 0 || enable == 1)) {
      if (numArgs == 2 && mode != 0 && mode != 1) {
        serialPrintlnLocked(channel, "ERROR: CRC mode must be 0 (CCITT) or 1 (IBM)");
      } else {
        LoRaConfig current = getActiveConfigSnapshot();
        bool newEnable = (enable == 1);
        bool newMode = (numArgs == 2) ? (mode == 1) : current.crcMode;
        int state = RADIOLIB_ERR_UNKNOWN;
        feedTaskWatchdog();
        if (xSemaphoreTake(radioMutex, pdMS_TO_TICKS(5000)) == pdTRUE) {
          state = radio->setCRC(newEnable, newMode);
          RadioStartListen(radio);
          xSemaphoreGive(radioMutex);
        }
        feedTaskWatchdog();
        if (state == RADIOLIB_ERR_NONE) {
          taskENTER_CRITICAL(&dispMux);
          activeConfig.crcEnable = newEnable;
          activeConfig.crcMode = newMode;
          displayNeedsUpdate = true;
          taskEXIT_CRITICAL(&dispMux);
          serialPrintlnLocked(channel, "OK");
        } else {
          serialPrintfLocked(channel, "ERROR: %d\n", state);
        }
      }
    } else {
      serialPrintlnLocked(channel, "ERROR: CRC must be 0 (Disabled) or 1 (Enabled) with optional mode: AT+CRC=<0|1>[,0|1]");
    }
  } else if (strcasecmp(cmd, "AT+CRC?") == 0) {
    LoRaConfig cfg = getActiveConfigSnapshot();
    serialPrintfLocked(channel, "+CRC: %d,%d\nOK\n", cfg.crcEnable ? 1 : 0, cfg.crcMode ? 1 : 0);
  }

  // AT+FMT=<0-3> ou AT+FMT?
  else if (strncasecmp(cmd, "AT+FMT=", 7) == 0) {
    int val = atoi(cmd + 7);
    if (val >= 0 && val <= 3) {
      taskENTER_CRITICAL(&dispMux);
      activeConfig.activeFrameFormat = (uint8_t)val;
      taskEXIT_CRITICAL(&dispMux);
      serialPrintlnLocked(channel, "OK");
    } else {
      serialPrintlnLocked(channel, "ERROR: Format must be 0 (No GSFLAG), 1 (GS 0x3F), 2 (GS 0x03) or 3 (GS 0x00)");
    }
  } else if (strcasecmp(cmd, "AT+FMT?") == 0) {
    LoRaConfig cfg = getActiveConfigSnapshot();
    serialPrintfLocked(channel, "+FMT: %d\nOK\n", cfg.activeFrameFormat);
  }

  // AT+CFG ou AT+STATUS
  else if (strcasecmp(cmd, "AT+CFG") == 0 || strcasecmp(cmd, "AT+STATUS") == 0) {
    LoRaConfig cfg = getActiveConfigSnapshot();
    uint32_t snapTx = 0;
    uint32_t snapTxErr = 0;
    taskENTER_CRITICAL(&dispMux);
    snapTx = txCount;
    snapTxErr = txErrCount;
    taskEXIT_CRITICAL(&dispMux);

    const char* fmtStr = "Unknown";
    if (cfg.activeFrameFormat == 0) fmtStr = "0 (Sans GSFLAG - Sans Metadata)";
    else if (cfg.activeFrameFormat == 1) fmtStr = "1 (GSFLAG 0x3F - RSSI + SNR + Time)";
    else if (cfg.activeFrameFormat == 2) fmtStr = "2 (GSFLAG 0x03 - RSSI + SNR)";
    else if (cfg.activeFrameFormat == 3) fmtStr = "3 (GSFLAG 0x00 - No Metadata)";

    Stream *responseStream = getResponseStream(channel);
    if (responseStream == nullptr) return;
    if (serialMutex != NULL && xSemaphoreTake(serialMutex, pdMS_TO_TICKS(1000)) != pdTRUE) {
      return;
    }

    responseStream->println("--- Nectar RxStation Configuration ---");
    responseStream->printf("Firmware Version  : %s\n", FW_VERSION);
    responseStream->printf("Reset Reason      : %s (%d)\n", getResetReasonString(getBootResetReason()), (int)getBootResetReason());
    if (isHardwareWatchdogEnabled()) {
      responseStream->printf("Hardware TWDT     : ON (%us, panic=ON)\n", (unsigned)TWDT_TIMEOUT_S);
    } else {
      responseStream->println("Hardware TWDT     : OFF");
    }
    responseStream->printf("Native Band Limit : %d MHz\n", LORA_BAND_NATIVE);
    responseStream->printf("Allowed Range     : [%.1f - %.1f] MHz\n", FREQ_MIN, FREQ_MAX);
    responseStream->printf("Frequency (Active): %.3f MHz\n", cfg.frequency);
    responseStream->printf("Spreading Factor  : %d\n", cfg.spreadingFactor);
    responseStream->printf("Bandwidth         : %.1f kHz\n", cfg.bandwidth);
    responseStream->printf("TX Power          : %d dBm\n", cfg.txPower);
    responseStream->printf("TX Frames Sent    : %lu\n", (unsigned long)snapTx);
    responseStream->printf("TX Errors         : %lu\n", (unsigned long)snapTxErr);
    responseStream->printf("TX Queue Pending  : %u / %d\n", (unsigned)getTelecommandQueuePending(), TX_QUEUE_LENGTH);
    if (cfg.crcEnable) {
      responseStream->printf("Hardware CRC      : ON (%s)\n", cfg.crcMode ? "IBM" : "CCITT");
    } else {
      responseStream->println("Hardware CRC      : OFF");
    }
    responseStream->printf("Serial Frame Format: %s\n", fmtStr);
    responseStream->printf("SD Card Connected : %s\n", *SDCard ? "Yes" : "No");
#if ENABLE_BLUETOOTH
    responseStream->printf("Bluetooth Client  : %s\n", SerialBT.connected() ? "Connected" : "Disconnected");
#endif
    responseStream->printf("Free Heap         : %u B (min %u B)\n", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap());
    if (xRxTelemetryTaskHandle != NULL) {
      responseStream->printf("RxTelemetryTask Stack Free: %u B\n", (unsigned)(uxTaskGetStackHighWaterMark(xRxTelemetryTaskHandle) * sizeof(StackType_t)));
    }
    if (xTxTelecommandTaskHandle != NULL) {
      responseStream->printf("TxTelecommandTask Stack Free: %u B\n", (unsigned)(uxTaskGetStackHighWaterMark(xTxTelecommandTaskHandle) * sizeof(StackType_t)));
    }
    if (xIOProcessingTaskHandle != NULL) {
      responseStream->printf("IOProcessingTask Stack Free: %u B\n", (unsigned)(uxTaskGetStackHighWaterMark(xIOProcessingTaskHandle) * sizeof(StackType_t)));
    }
    if (xPeripheralTaskHandle != NULL) {
      responseStream->printf("PeripheralTask Stack Free: %u B\n", (unsigned)(uxTaskGetStackHighWaterMark(xPeripheralTaskHandle) * sizeof(StackType_t)));
    }
    responseStream->println("-----------------------------------");
    responseStream->println("OK");

    if (serialMutex != NULL) {
      xSemaphoreGive(serialMutex);
    }
  }

  // AT+SAVE
  else if (strcasecmp(cmd, "AT+SAVE") == 0) {
    saveLoRaConfig();
    serialPrintlnLocked(channel, "OK");
  }

  // AT+RESET
  else if (strcasecmp(cmd, "AT+RESET") == 0) {
    resetLoRaConfig();
    serialPrintlnLocked(channel, "OK");
    vTaskDelay(pdMS_TO_TICKS(1000));
    ESP.restart();
  }

  // AT+HELP ou AT?
  else if (strcasecmp(cmd, "AT+HELP") == 0 || strcasecmp(cmd, "AT?") == 0) {
    Stream *responseStream = getResponseStream(channel);
    if (responseStream == nullptr) return;
    if (serialMutex != NULL && xSemaphoreTake(serialMutex, pdMS_TO_TICKS(1000)) != pdTRUE) {
      return;
    }

    responseStream->println("--- Available AT Commands ---");
    responseStream->println("AT             : Test link");
    responseStream->println("AT+HELP or AT? : Print this help menu");
    responseStream->println("AT+INFO or AT+VER : Print station identification");
    responseStream->println("AT+FREQ=<mhz>  : Set active frequency (e.g. 869.525)");
    responseStream->println("AT+FREQ?       : Get active frequency");
    responseStream->println("AT+SF=<6-12>   : Set active Spreading Factor");
    responseStream->println("AT+SF?         : Get active Spreading Factor");
    responseStream->println("AT+BW=<khz>    : Set active Bandwidth");
    responseStream->println("AT+BW?         : Get active Bandwidth");
    responseStream->println("AT+PWR=<2-17>  : Set TX output power in dBm");
    responseStream->println("AT+PWR?        : Get active TX output power");
    responseStream->println("AT+CRC=<0|1>[,0|1] : Set Hardware CRC (0=OFF, 1=ON; 0=CCITT, 1=IBM)");
    responseStream->println("AT+CRC?        : Get Hardware CRC status");
    responseStream->println("AT+FMT=<0-3>   : Set output format (0=No GSFLAG, 1=GS 0x3F, 2=GS 0x03, 3=GS 0x00)");
    responseStream->println("AT+FMT?        : Get active output format");
    responseStream->println("AT+SEND=<hex>  : Queue raw/NECTAR-TC-1 hex frame for async LoRa TX");
    responseStream->println("AT+TX?         : Get transmitted telecommand/frame count");
    responseStream->println("AT+TIME=<epoch>: Set RTC time (Unix Epoch)");
    responseStream->println("AT+TIME?       : Get RTC time (Unix Epoch)");
    responseStream->println("AT+RSSI?       : Get last received packet RSSI");
    responseStream->println("AT+SNR?        : Get last received packet SNR");
    responseStream->println("AT+SIG?        : Get RSSI and SNR of last packet");
    responseStream->println("AT+ERR?        : Get invalid/corrupted packet count");
    responseStream->println("AT+CFG         : Get detailed configuration");
    responseStream->println("AT+LIST        : List CSV log files on SD card");
    responseStream->println("AT+DUMP=<file> : Dump CSV log file contents");
    responseStream->println("AT+SAVE        : Save current config to NVS");
    responseStream->println("AT+RESET       : Reset config to factory & reboot");
    responseStream->println("-----------------------------");
    responseStream->println("OK");

    if (serialMutex != NULL) {
      xSemaphoreGive(serialMutex);
    }
  }

  // AT+INFO ou AT+VER
  else if (strcasecmp(cmd, "AT+INFO") == 0 || strcasecmp(cmd, "AT+VER") == 0) {
    serialPrintfLocked(channel, "+INFO: NECTAR RX STATION,FW=%s,Band=%d\nOK\n", FW_VERSION, LORA_BAND_NATIVE);
  }

  // AT+LIST
  else if (strcasecmp(cmd, "AT+LIST") == 0) {
    if (!*SDCard) {
      serialPrintlnLocked(channel, "ERROR: SD card offline");
      return;
    }
    if (sdMutex != NULL && xSemaphoreTake(sdMutex, pdMS_TO_TICKS(2000)) != pdTRUE) {
      serialPrintlnLocked(channel, "ERROR: SD busy");
      return;
    }
    File root = SD.open("/");
    if (!root) {
      if (sdMutex != NULL) xSemaphoreGive(sdMutex);
      serialPrintlnLocked(channel, "ERROR: Failed to open root");
      return;
    }
    File file = root.openNextFile();
    while (file) {
      if (!file.isDirectory()) {
        const char* name = file.name();
        if (strstr(name, "log") != NULL && strstr(name, ".csv") != NULL) {
          serialPrintfLocked(channel, "+LIST: %s,%lu\n", name, (unsigned long)file.size());
        }
      }
      file = root.openNextFile();
    }
    root.close();
    if (sdMutex != NULL) xSemaphoreGive(sdMutex);
    serialPrintlnLocked(channel, "OK");
  }

  // AT+DUMP=<file>
  else if (strncasecmp(cmd, "AT+DUMP=", 8) == 0) {
    if (!*SDCard) {
      serialPrintlnLocked(channel, "ERROR: SD card offline");
      return;
    }
    const char* filename = cmd + 8;
    if (hasPathTraversal(filename)) {
      serialPrintlnLocked(channel, "ERROR: Invalid filename");
      return;
    }
    char fullPath[64];
    if (filename[0] != '/') {
      snprintf(fullPath, sizeof(fullPath), "/%s", filename);
    } else {
      snprintf(fullPath, sizeof(fullPath), "%s", filename);
    }

    if (sdMutex != NULL && xSemaphoreTake(sdMutex, pdMS_TO_TICKS(2000)) != pdTRUE) {
      serialPrintlnLocked(channel, "ERROR: SD busy");
      return;
    }
    if (!SD.exists(fullPath)) {
      if (sdMutex != NULL) xSemaphoreGive(sdMutex);
      serialPrintfLocked(channel, "ERROR: File %s not found\n", fullPath);
      return;
    }
    File file = SD.open(fullPath, FILE_READ);
    if (!file) {
      if (sdMutex != NULL) xSemaphoreGive(sdMutex);
      serialPrintlnLocked(channel, "ERROR: Failed to open file");
      return;
    }

    Stream *responseStream = getResponseStream(channel);
    serialPrintlnLocked(channel, "+DUMP: START");
    uint8_t buf[64];
    uint32_t chunks = 0;
    while (file.available()) {
      int len = file.read(buf, sizeof(buf));
      if (len > 0 && responseStream != nullptr) {
        if (serialMutex == NULL || xSemaphoreTake(serialMutex, pdMS_TO_TICKS(500)) == pdTRUE) {
          responseStream->write(buf, len);
          if (serialMutex != NULL) xSemaphoreGive(serialMutex);
        }
      }
      if ((++chunks % 16) == 0) {
        feedTaskWatchdog();
        vTaskDelay(pdMS_TO_TICKS(1));
      }
    }
    file.close();
    if (sdMutex != NULL) xSemaphoreGive(sdMutex);
    serialPrintlnLocked(channel, "");
    serialPrintlnLocked(channel, "+DUMP: END");
    serialPrintlnLocked(channel, "OK");
  }

  // Cas d'erreur : commande non reconnue
  else {
    serialPrintfLocked(channel, "ERROR: Unknown AT command '%s'\n", cmd);
  }
}
