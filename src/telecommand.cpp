/**
 * @file telecommand.cpp
 * @brief Tâche FreeRTOS dédiée à l'émission asynchrone des télécommandes LoRa (NECTAR-TC-1).
 * @version 1.6.2
 * @author Paul Miailhe
 * @date 22/12/2026
 *
 * Découple l'émission half-duplex SX1276 de la tâche périphérique (vPeripheralTask)
 * via une file FreeRTOS à taille fixe (txQueue) et une interruption DIO0 TX_DONE.
 */

#include "header.h"

QueueHandle_t txQueue = NULL;
TaskHandle_t xTxTelecommandTaskHandle = NULL;

/**
 * @brief Initialise les objets FreeRTOS nécessaires au sous-système de télécommande.
 * @return true si la file txQueue et le sémaphore txDoneSemaphore ont été créés.
 */
bool initTelecommandSystem() {
  if (txQueue == NULL) {
    txQueue = xQueueCreate(TX_QUEUE_LENGTH, sizeof(TelecommandRequest));
  }
  if (txDoneSemaphore == NULL) {
    txDoneSemaphore = xSemaphoreCreateBinary();
  }
  return (txQueue != NULL && txDoneSemaphore != NULL);
}

/**
 * @brief Enfile une requête de télécommande pour émission asynchrone par vTxTelecommandTask.
 * @param data Octets bruts de la trame à émettre.
 * @param len Longueur de la trame (1 à MAX_FRAME_SIZE).
 * @param source Canal d'origine pour envoyer la réponse AT (OK / ERROR).
 * @param repeatCount Nombre de répétitions souhaitées (borné à [1..5]).
 * @param repeatIntervalMs Délai entre deux répétitions en millisecondes.
 * @return true si la requête a été placée dans txQueue, false sinon.
 */
bool enqueueTelecommand(const uint8_t *data, size_t len, ResponseChannel source, uint8_t repeatCount, uint16_t repeatIntervalMs) {
  if (txQueue == NULL || data == nullptr || len == 0 || len > MAX_FRAME_SIZE) {
    return false;
  }

  TelecommandRequest req;
  memcpy(req.data, data, len);
  req.length = len;
  req.source = source;

  if (repeatCount < 1) {
    repeatCount = 1;
  } else if (repeatCount > 5) {
    repeatCount = 5;
  }
  req.repeatCount = repeatCount;
  req.repeatIntervalMs = repeatIntervalMs;
  req.queuedAtMs = millis();

  return (xQueueSend(txQueue, &req, pdMS_TO_TICKS(50)) == pdTRUE);
}

/**
 * @brief Retourne le nombre de requêtes de télécommande en attente dans txQueue.
 */
UBaseType_t getTelecommandQueuePending() {
  if (txQueue == NULL) {
    return 0;
  }
  return uxQueueMessagesWaiting(txQueue);
}

/**
 * @brief Tâche FreeRTOS d'émission de télécommandes (Cœur 1, priorité 2).
 *
 * Consomme les requêtes depuis txQueue, exécute l'émission half-duplex sous radioMutex
 * (pilotée par interruption DIO0 TX_DONE + failsafe SPI), puis renvoie la réponse
 * au canal AT d'origine sous serialMutex.
 */
void vTxTelecommandTask(void *pvParameters) {
  SX1276 *radio = static_cast<SX1276 *>(pvParameters);
  TelecommandRequest req;

  if (isHardwareWatchdogEnabled()) {
    esp_task_wdt_add(NULL);
  }

  for (;;) {
    feedTaskWatchdog();

    if (xQueueReceive(txQueue, &req, pdMS_TO_TICKS(TASK_WDT_HEARTBEAT_MS)) != pdTRUE) {
      continue;
    }

    if (radio == nullptr || req.length == 0 || req.length > MAX_FRAME_SIZE) {
      serialPrintlnLocked(req.source, "ERROR: Invalid telecommand request");
      continue;
    }

    int state = RADIOLIB_ERR_NONE;
    for (uint8_t attempt = 0; attempt < req.repeatCount; ++attempt) {
      feedTaskWatchdog();
      state = RadioTransmit(radio, req.data, req.length);
      if (state != RADIOLIB_ERR_NONE) {
        break;
      }
      if ((attempt + 1) < req.repeatCount && req.repeatIntervalMs > 0) {
        uint32_t remainingMs = req.repeatIntervalMs;
        while (remainingMs > 0) {
          uint32_t sliceMs = (remainingMs > TASK_WDT_HEARTBEAT_MS) ? TASK_WDT_HEARTBEAT_MS : remainingMs;
          vTaskDelay(pdMS_TO_TICKS(sliceMs));
          feedTaskWatchdog();
          remainingMs -= sliceMs;
        }
      }
    }

    if (state == RADIOLIB_ERR_NONE) {
      serialPrintlnLocked(req.source, "OK");
    } else {
      serialPrintfLocked(req.source, "ERROR: TX failed (%d)\n", state);
    }
  }
}
