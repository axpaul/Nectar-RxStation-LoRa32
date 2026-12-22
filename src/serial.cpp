/**
 * @file serial.cpp
 * @brief Gestion de la liaison série USB et Bluetooth pour l'envoi des trames NectarMC.
 * @version 1.6.2
 * @author Paul Miailhe
 * @date 27/06/2026
 * 
 * Version 1.6.2 : Alignement RF et suppression du saut de ligne série pour NectarMC.
 */

#include "header.h"
#include <stdarg.h>

SemaphoreHandle_t serialMutex = NULL;

#if ENABLE_BLUETOOTH
BluetoothSerial SerialBT;
#endif

/**
 * @brief Résout le flux de sortie correspondant à un canal de réponse AT.
 */
static Stream* getChannelStream(ResponseChannel ch) {
    if (ch == ResponseChannel::USB_SERIAL) {
        return &Serial;
    }
#if ENABLE_BLUETOOTH
    if (ch == ResponseChannel::BLUETOOTH) {
        return &SerialBT;
    }
#endif
    return nullptr;
}

/**
 * @brief Écrit une ligne terminée par '\n' sur un canal AT de manière thread-safe.
 */
void serialPrintlnLocked(ResponseChannel ch, const char *msg) {
    Stream *stream = getChannelStream(ch);
    if (stream == nullptr || msg == nullptr) {
        return;
    }

    if (serialMutex != NULL) {
        if (xSemaphoreTake(serialMutex, pdMS_TO_TICKS(500)) != pdTRUE) {
            return;
        }
        stream->println(msg);
        xSemaphoreGive(serialMutex);
    } else {
        stream->println(msg);
    }
}

/**
 * @brief Formate et écrit une chaîne sur un canal AT de manière thread-safe.
 */
void serialPrintfLocked(ResponseChannel ch, const char *fmt, ...) {
    Stream *stream = getChannelStream(ch);
    if (stream == nullptr || fmt == nullptr) {
        return;
    }

    char buf[256];
    va_list args;
    va_start(args, fmt);
    int written = vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    if (written <= 0) {
        return;
    }
    size_t len = (written >= (int)sizeof(buf)) ? (sizeof(buf) - 1) : (size_t)written;

    if (serialMutex != NULL) {
        if (xSemaphoreTake(serialMutex, pdMS_TO_TICKS(500)) != pdTRUE) {
            return;
        }
        stream->write(reinterpret_cast<const uint8_t*>(buf), len);
        xSemaphoreGive(serialMutex);
    } else {
        stream->write(reinterpret_cast<const uint8_t*>(buf), len);
    }
}

/**
 * @brief Formate et écrit un message de log système sur le port USB de manière thread-safe.
 */
void serialLogLocked(const char *fmt, ...) {
    if (fmt == nullptr) {
        return;
    }

    char buf[256];
    va_list args;
    va_start(args, fmt);
    int written = vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    if (written <= 0) {
        return;
    }
    size_t len = (written >= (int)sizeof(buf)) ? (sizeof(buf) - 1) : (size_t)written;

    if (serialMutex != NULL) {
        if (xSemaphoreTake(serialMutex, pdMS_TO_TICKS(500)) != pdTRUE) {
            return;
        }
        Serial.write(reinterpret_cast<const uint8_t*>(buf), len);
        xSemaphoreGive(serialMutex);
    } else {
        Serial.write(reinterpret_cast<const uint8_t*>(buf), len);
    }
}

/**
 * @brief Calcule le CRC16-CCITT d'un tableau d'octets.
 * @param data Pointeur vers le tableau de données.
 * @param len Longueur du tableau de données.
 * @return Valeur du CRC16 calculé.
 *
 * Utilise le polynôme standard 0x1021 avec une valeur initiale de 0xFFFF.
 */
uint16_t calculate_crc16(const uint8_t *data, size_t len) {
    if (data == nullptr || len == 0) {
        return 0xFFFF;
    }
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; ++i) {
        crc ^= (data[i] << 8);
        for (int j = 0; j < 8; ++j) {
            if (crc & 0x8000) {
                crc = (crc << 1) ^ 0x1021;
            } else {
                crc <<= 1;
            }
        }
    }
    return crc;
}

/**
 * @brief Construit, valide et émet une trame binaire conforme au protocole NectarMC.
 * @param header_bytes Pointeur vers les 3 premiers octets du header LoRa (MAGIC, ID_MISSION LE).
 * @param payload Pointeur vers les données utiles de la trame.
 * @param len Longueur des données utiles en octets.
 * @param rssi Valeur RSSI en dBm.
 * @param snr Valeur SNR en quarts de dB.
 * @param timestamp Horodatage Unix Epoch capturé au moment exact de la réception.
 */
void sendNectarFrame(const uint8_t *header_bytes, const uint8_t *payload, size_t len, int8_t rssi, int8_t snr, uint32_t timestamp) {
    // 1. Limiter la longueur brute de LoRa à 250 octets max pour laisser de la place
    if (len > 250) {
        len = 250;
    }

    LoRaConfig cfg = getActiveConfigSnapshot();
    uint8_t frame[275];
    size_t frameIndex = 0;

    // Écriture unique du header commun NectarMC brut
    frame[0] = header_bytes[0];
    frame[1] = header_bytes[1];
    frame[2] = header_bytes[2];

    // 3. Assembler le buffer série selon le format configuré
    if (cfg.activeFrameFormat >= 1) {
        // --- FORMAT AVEC GSFLAG ---
        // Header (5 octets) : MAGIC | Id_mission (2B) | gs_flag (1B) | payload_size (1B)
        uint8_t gs_flag = 0x00;
        if (cfg.activeFrameFormat == 1) {
            gs_flag = 0x3F; // RSSI + SNR + Timestamp
        } else if (cfg.activeFrameFormat == 2) {
            gs_flag = 0x03; // RSSI + SNR
        } else if (cfg.activeFrameFormat == 3) {
            gs_flag = 0x00; // Pas de métadonnées, GSFLAG à 0
        }

        frame[3] = gs_flag;
        frame[4] = (uint8_t)(len & 0xFF);
        frameIndex = 5;

        // Payload LoRa
        if (len > 0 && payload != nullptr) {
            memcpy(frame + frameIndex, payload, len);
        }
        frameIndex += len;

        // Footer conditionnel
        if (gs_flag & 0x01) {
            frame[frameIndex++] = (uint8_t)rssi;
        }
        if (gs_flag & 0x02) {
            frame[frameIndex++] = (uint8_t)snr;
        }

        // Ajout conditionnel du Timestamp Unix Epoch capturé en RX (4 octets - Little-Endian)
        if (gs_flag & 0x3C) {
            frame[frameIndex++] = timestamp & 0xFF;
            frame[frameIndex++] = (timestamp >> 8) & 0xFF;
            frame[frameIndex++] = (timestamp >> 16) & 0xFF;
            frame[frameIndex++] = (timestamp >> 24) & 0xFF;
        }

        // Calcul du CRC16 sur l'ensemble [Header + Payload + Footer + (Timestamp si présent)]
        uint16_t crc = calculate_crc16(frame, frameIndex);
        frame[frameIndex++] = crc & 0xFF;
        frame[frameIndex++] = (crc >> 8) & 0xFF;
    }
    else {
        // --- FORMAT SANS GSFLAG (Original - v1.3.1 / master) ---
        // Header (4 octets) : MAGIC | Id_mission (2B) | payload_size (1B)
        frame[3] = (uint8_t)(len & 0xFF);
        frameIndex = 4;

        // Payload LoRa
        if (len > 0 && payload != nullptr) {
            memcpy(frame + frameIndex, payload, len);
        }
        frameIndex += len;

        // CRC16 sur [Header + Payload] uniquement (sans metadata)
        uint16_t crc = calculate_crc16(frame, frameIndex);
        frame[frameIndex++] = crc & 0xFF;
        frame[frameIndex++] = (crc >> 8) & 0xFF;
    }

    // 4. Émettre la trame complète de manière atomique sous serialMutex (USB et Bluetooth)
    if (serialMutex != NULL) {
        if (xSemaphoreTake(serialMutex, pdMS_TO_TICKS(500)) != pdTRUE) {
            return;
        }
    }

    Serial.write(frame, frameIndex);

#if ENABLE_BLUETOOTH
    if (SerialBT.connected()) {
        SerialBT.write(frame, frameIndex);
    }
#endif

    if (serialMutex != NULL) {
        xSemaphoreGive(serialMutex);
    }
}