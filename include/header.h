/**
 * @file header.h
 * @brief Fichier d'en-tête global pour le projet Nectar-RxStation-LoRa32.
 * @version 1.6.2
 * @author Paul Miailhe
 * @date 27/06/2026
 * 
 * Contient les définitions des broches, les structures de données,
 * les paramètres de configuration native, et les déclarations de fonctions.
 * Version 1.6.2 : Alignement RF et suppression du saut de ligne série pour NectarMC.
 */

#ifndef HEADER_H
#define HEADER_H

#define FW_VERSION "1.6.2"

#include <Arduino.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <esp_idf_version.h>
#if __has_include(<esp_mac.h>)
#include <esp_mac.h>
#endif
#include <SPI.h>
#include <Wire.h>
#include <SD.h>
#include <FS.h>
#include <ESP32Time.h>
#include <RadioLib.h>
#include <U8g2lib.h>

// ============================================================================
// Configuration du Bluetooth et de la télémétrie
// ============================================================================
#define ENABLE_BLUETOOTH 1

#if ENABLE_BLUETOOTH
#include "BluetoothSerial.h"
extern BluetoothSerial SerialBT;
#endif

// ============================================================================
// Définitions des broches (Pinout TTGO LoRa32 v2.1.6)
// ============================================================================
// Bus I2C pour l'afficheur OLED
#define I2C_SDA                     21
#define I2C_SCL                     22

// Connexions du module radio LoRa (SX1276)
#define RADIO_SCLK_PIN              5
#define RADIO_MISO_PIN              19
#define RADIO_MOSI_PIN              27
#define RADIO_CS_PIN                18
#define RADIO_DIO0_PIN              26
#define RADIO_RST_PIN               23
#define RADIO_DIO1_PIN              33
#define RADIO_BUSY_PIN              32

// Connexions du lecteur de carte SD (bus HSPI)
#define SDCARD_MOSI                 15
#define SDCARD_MISO                 2
#define SDCARD_SCLK                 14
#define SDCARD_CS                   13

// LED embarquée
#define BOARD_LED                   25
#define LED_ON                      HIGH

// Broche de lecture de la tension de batterie
#define BATTERY_PIN                 35

// ============================================================================
// Paramètres LoRa et protocoles de trames
// ============================================================================
#define MAX_FRAME_SIZE              255
#define NECTAR_MAGIC                0xEB
#define NECTAR_TC_SYNC0             0xEB
#define NECTAR_TC_SYNC1             0x90
#define AT_CMD_BUF_SIZE             540
#define TX_POWER_MIN                2
#define TX_POWER_MAX                17
#define DEFAULT_TX_POWER            17

// Paramètres FreeRTOS des files RX/TX et du timeout d'émission
#define RX_QUEUE_LENGTH             10
#define TX_QUEUE_LENGTH             6
#define TX_TIMEOUT_MIN_MS           2000UL
#define TX_TIMEOUT_MAX_MS           15000UL
#define TX_TIMEOUT_MARGIN_MS        1500UL

// Paramètres du Watchdog matériel FreeRTOS (TWDT)
#define TWDT_TIMEOUT_S              10U
#define TASK_WDT_HEARTBEAT_MS       2000UL

// Détermination de la bande radio native
#ifndef LORA_BAND_NATIVE
#define LORA_BAND_NATIVE            868
#endif

#if LORA_BAND_NATIVE == 868
  #define FREQ_MIN                  863.0f
  #define FREQ_MAX                  870.0f
  #define DEFAULT_FREQUENCY         869.525f
  #define DEFAULT_SF                8
  #define DEFAULT_BW                250.0f
#elif LORA_BAND_NATIVE == 433
  #define FREQ_MIN                  433.05f
  #define FREQ_MAX                  434.79f
  #define DEFAULT_FREQUENCY         433.500f
  #define DEFAULT_SF                8
  #define DEFAULT_BW                250.0f
#else
  #error "Configuration LORA_BAND_NATIVE invalide !"
#endif

// ============================================================================
// Structures et variables globales
// ============================================================================
#define DEFAULT_FRAME_FORMAT        2 // 0: Sans GSFLAG, 1: GS 0x3F, 2: GS 0x03, 3: GS 0x00

enum class ResponseChannel : uint8_t {
  NONE = 0,
  USB_SERIAL = 1,
  BLUETOOTH = 2
};

enum class RadioIrqMode : uint8_t {
  IDLE = 0,
  RX = 1,
  TX = 2
};

struct LoRaConfig {
  float frequency;
  uint8_t spreadingFactor;
  float bandwidth;
  bool crcEnable;
  bool crcMode; // false = CCITT, true = IBM
  uint8_t activeFrameFormat; // Format de trame série (0: Sans GSFLAG, 1: GS 0x3F, 2: GS 0x03, 3: GS 0x00)
  int8_t txPower; // Puissance d'émission LoRa en dBm (2 à 17 dBm) pour les télécommandes
};

// Structure encapsulant un paquet reçu et ses métadonnées pour transfert inter-cœur
struct LoRaPacket {
  uint8_t data[MAX_FRAME_SIZE];
  size_t length;
  int8_t rssi;
  int8_t snr;
  uint32_t timestamp;
  uint8_t ssid_num;
  uint8_t apid;
  uint8_t ssid_type;
  uint16_t id_mission;
};

// Structure encapsulant une requête de télécommande pour la tâche TX dédiée
struct TelecommandRequest {
  uint8_t data[MAX_FRAME_SIZE];
  size_t length;
  ResponseChannel source;
  uint8_t repeatCount;
  uint16_t repeatIntervalMs;
  uint32_t queuedAtMs;
};

extern LoRaConfig activeConfig;
extern ESP32Time rtc;
extern char logFileName[32];
extern char dispStatus[32];
extern char dispSsidApid[32];
extern bool *SDCard;
extern float dispRssi;
extern float dispSnr;
extern bool dispHasFrame;
extern bool displayNeedsUpdate;

// Handles FreeRTOS pour la synchronisation et communication multitâche
extern SemaphoreHandle_t rxSemaphore;
extern SemaphoreHandle_t txDoneSemaphore;
extern SemaphoreHandle_t radioMutex;
extern SemaphoreHandle_t serialMutex;
extern SemaphoreHandle_t sdMutex;
extern QueueHandle_t rxQueue;
extern QueueHandle_t txQueue;
extern TaskHandle_t xRxTelemetryTaskHandle;
extern TaskHandle_t xTxTelecommandTaskHandle;
extern TaskHandle_t xIOProcessingTaskHandle;
extern TaskHandle_t xPeripheralTaskHandle;
extern portMUX_TYPE dispMux;

// Variables de statistiques partagées pour l'affichage
extern unsigned long lastTrackerPacketTime[256];
extern uint32_t bytesReceivedThisSecond;
extern uint32_t errCount;
extern uint32_t txCount;
extern uint32_t txErrCount;
extern unsigned long lastTxTimeMs;
extern bool lastTxOk;

// ============================================================================
// Prototypes de fonctions
// ============================================================================

// Fonctions matérielles et de mesure
static inline const char* getSsidPrefix(uint8_t type) {
  switch (type) {
    case 0:  return "FX";
    case 1:  return "MF";
    case 2:  return "BALLOON";
    default: return "OTHER";
  }
}

float readBatteryVoltage();
LoRaConfig getActiveConfigSnapshot();

// Watchdog matériel FreeRTOS (TWDT) et diagnostic de redémarrage
const char* getResetReasonString(esp_reset_reason_t reason);
esp_reset_reason_t getBootResetReason();
bool initHardwareWatchdog(uint32_t timeoutSec);
bool isHardwareWatchdogEnabled();
void feedTaskWatchdog();

// Gestion de l'affichage OLED
void ScreenText(U8G2_SSD1306_128X64_NONAME_F_HW_I2C* u8g2);
void updateDisplay(U8G2_SSD1306_128X64_NONAME_F_HW_I2C* u8g2, SX1276* radio);

// Gestion de la carte SD
void SDCardDetection(U8G2_SSD1306_128X64_NONAME_F_HW_I2C* u8g2, SPIClass* SDSPI, bool* SDCard);
void checkSDCardSpace();
void writeFrameToFile(const char* filepath, const uint8_t* frame, size_t length, float rssi, float snr, const char* ssid_str, uint8_t apid, uint32_t timestamp);

// Gestion de la configuration non-volatile (NVS)
void loadLoRaConfig();
void saveLoRaConfig();
void resetLoRaConfig();

// Gestion du module radio SX1276
void RadioSettings(U8G2_SSD1306_128X64_NONAME_F_HW_I2C* u8g2, SX1276 *radio);
size_t RadioReceive(SX1276 *radio, uint8_t* byteArr, size_t maxLen, float *outRssi, float *outSnr);
int RadioTransmit(SX1276 *radio, const uint8_t *data, size_t len);
void RadioStartListen(SX1276 *radio);
void IRAM_ATTR setFlag(void);

// Gestion des télécommandes (file asynchrone FreeRTOS)
bool initTelecommandSystem();
bool enqueueTelecommand(const uint8_t *data, size_t len, ResponseChannel source, uint8_t repeatCount = 1, uint16_t repeatIntervalMs = 0);
UBaseType_t getTelecommandQueuePending();

// Protocoles et communication NectarMC
uint16_t calculate_crc16(const uint8_t *data, size_t len);
void sendNectarFrame(const uint8_t *header_bytes, const uint8_t *payload, size_t len, int8_t rssi, int8_t snr, uint32_t timestamp);
void serialPrintfLocked(ResponseChannel ch, const char *fmt, ...);
void serialPrintlnLocked(ResponseChannel ch, const char *msg);
void serialLogLocked(const char *fmt, ...);
int parseHexPayload(const char *hexStr, uint8_t *outBuf, size_t maxLen);

// Commandes de configuration AT (Série / Bluetooth)
void checkSerialCommands(SX1276 *radio);
void handleConfigCommand(const char* cmd, ResponseChannel channel, SX1276 *radio);

// Tâches FreeRTOS (Dual-Core)
void vRxTelemetryTask(void *pvParameters);
void vTxTelecommandTask(void *pvParameters);
void vIOProcessingTask(void *pvParameters);
void vPeripheralTask(void *pvParameters);

#endif // HEADER_H
