/**
 * @file test_crc.cpp
 * @brief Tests unitaires sur cible avec la bibliothèque Unity (CRC, ADC, piles FreeRTOS).
 * @version 1.6.2
 * @author Paul Miailhe
 * @date 27/06/2026
 */

#include <Arduino.h>
#include <unity.h>

// 1. Fonction de calcul du CRC16-CCITT sous test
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

// 2. Fonction de conversion Hexadécimale rapide sous test (SD Card logging)
void bytes_to_hex_string(const uint8_t *bytes, size_t len, char *hex_str) {
    static const char hexChars[] = "0123456789ABCDEF";
    for (size_t i = 0; i < len; i++) {
        hex_str[i * 2] = hexChars[(bytes[i] >> 4) & 0x0F];
        hex_str[i * 2 + 1] = hexChars[bytes[i] & 0x0F];
    }
    hex_str[len * 2] = '\0';
}

// 3. Fonction mathématique de conversion de tension de batterie ADC sous test
float convert_adc_to_voltage(uint32_t adc_val) {
    return (adc_val / 4095.0f) * 3.3f * 2.0f * 1.05f;
}

// ============================================================================
// Cas de Test
// ============================================================================

// Tests pour le CRC16
void test_calculate_crc16_ccitt_standard() {
    const uint8_t test_str[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    uint16_t result = calculate_crc16(test_str, 9);
    TEST_ASSERT_EQUAL_HEX16(0x29B1, result);
}

void test_calculate_crc16_zeros() {
    const uint8_t test_zeros[] = {0x00, 0x00, 0x00, 0x00};
    uint16_t result = calculate_crc16(test_zeros, 4);
    TEST_ASSERT_EQUAL_HEX16(0x84C0, result);
}

void test_calculate_crc16_single_byte() {
    const uint8_t test_byte[] = {0xA5};
    uint16_t result = calculate_crc16(test_byte, 1);
    TEST_ASSERT_EQUAL_HEX16(0x04BF, result);
}

// Test pour l'encodage et décodage bitwise de l'identifiant de mission
void test_mission_id_encoding_decoding() {
    uint8_t input_type = 2; // BALLOON
    uint8_t input_num = 99; // SSID_NUM
    uint8_t input_apid = 15; // APID

    // Encodage (identique à src/serial.cpp)
    uint16_t ssid = ((input_type & 0x03) << 8) | input_num;
    uint16_t id_mission = (ssid << 6) | (input_apid & 0x3F);

    // Décodage (identique à docs/app.js)
    uint16_t decoded_ssid = id_mission >> 6;
    uint8_t decoded_apid = id_mission & 0x3F;
    uint8_t decoded_type = (decoded_ssid >> 8) & 0x03;
    uint8_t decoded_num = decoded_ssid & 0xFF;

    TEST_ASSERT_EQUAL_UINT8(input_type, decoded_type);
    TEST_ASSERT_EQUAL_UINT8(input_num, decoded_num);
    TEST_ASSERT_EQUAL_UINT8(input_apid, decoded_apid);
}

// Helper pour simuler la validation stricte NectarMC sous test
bool validate_nectarmc_frame(const uint8_t *byteArr, size_t length) {
    if (length < 4 || byteArr[0] != 0xEB || byteArr[3] != (length - 4)) {
        return false;
    }
    return true;
}

// Helper pour simuler le décodage NectarMC
struct TestDecodedMission {
    uint8_t type;
    uint8_t num;
    uint8_t apid;
};

TestDecodedMission decode_nectarmc_mission(const uint8_t *byteArr) {
    uint16_t id_mission = byteArr[1] | (byteArr[2] << 8);
    TestDecodedMission result;
    result.apid = id_mission & 0x3F;
    result.num = (id_mission >> 6) & 0xFF;
    result.type = (id_mission >> 14) & 0x03;
    return result;
}

// Test de la validation stricte NectarMC (Rejet et acceptation de trames)
void test_nectarmc_strict_validation() {
    // 1. Trame valide standard NectarMC (payload_size = 1)
    const uint8_t valid_frame[] = {0xEB, 0xC1, 0x01, 0x01, 0x44};
    TEST_ASSERT_TRUE(validate_nectarmc_frame(valid_frame, 5));

    // 2. Trame trop courte (moins de 4 octets)
    const uint8_t short_frame[] = {0xEB, 0xC1, 0x01};
    TEST_ASSERT_FALSE(validate_nectarmc_frame(short_frame, 3));

    // 3. Trame avec un mauvais Magic Byte (ex: 0xAA)
    const uint8_t bad_magic_frame[] = {0xAA, 0xC1, 0x01, 0x01, 0x44};
    TEST_ASSERT_FALSE(validate_nectarmc_frame(bad_magic_frame, 5));

    // 4. Trame avec un mauvais payload_size
    const uint8_t bad_size_frame[] = {0xEB, 0xC1, 0x01, 0x99, 0x44};
    TEST_ASSERT_FALSE(validate_nectarmc_frame(bad_size_frame, 5));
}

// Test du décodage SSID/APID simplifié
void test_nectarmc_ssid_apid_decoding() {
    // 1. Cas FX7 avec APID 1 (type=0, num=7, apid=1)
    // SSID = (0 << 8) | 7 = 7
    // Id_mission = (7 << 6) | 1 = 449 = 0x01C1 (Little-Endian: 0xC1, 0x01)
    const uint8_t frame_fx7[] = {0xEB, 0xC1, 0x01};
    TestDecodedMission decoded1 = decode_nectarmc_mission(frame_fx7);
    TEST_ASSERT_EQUAL_UINT8(0, decoded1.type);
    TEST_ASSERT_EQUAL_UINT8(7, decoded1.num);
    TEST_ASSERT_EQUAL_UINT8(1, decoded1.apid);

    // 2. Cas BALLOON3 avec APID 15 (type=2, num=3, apid=15)
    // SSID = (2 << 8) | 3 = 515
    // Id_mission = (515 << 6) | 15 = 32975 = 0x80CF (Little-Endian: 0xCF, 0x80)
    const uint8_t frame_balloon3[] = {0xEB, 0xCF, 0x80};
    TestDecodedMission decoded2 = decode_nectarmc_mission(frame_balloon3);
    TEST_ASSERT_EQUAL_UINT8(2, decoded2.type);
    TEST_ASSERT_EQUAL_UINT8(3, decoded2.num);
    TEST_ASSERT_EQUAL_UINT8(15, decoded2.apid);
}

// Test pour la conversion hexadécimale de la payload
void test_bytes_to_hex_conversion() {
    const uint8_t test_bytes[] = {0x00, 0x1A, 0xBC, 0xFF, 0x09};
    char result_str[11];
    bytes_to_hex_string(test_bytes, 5, result_str);
    TEST_ASSERT_EQUAL_STRING("001ABCFF09", result_str);
}

// Test pour la formule de conversion ADC vers tension physique de batterie
void test_convert_adc_to_voltage() {
    // 0 ADC -> 0V
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, convert_adc_to_voltage(0));
    // 2048 ADC -> ~3.466V
    TEST_ASSERT_FLOAT_WITHIN(0.005f, 3.4655f, convert_adc_to_voltage(2048));
    // 4095 ADC (Max) -> ~6.930V (USB connecté ou surtension factice)
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 6.930f, convert_adc_to_voltage(4095));
}

// handles pour les tâches de test
TaskHandle_t testRxTelemetryTaskHandle = NULL;
TaskHandle_t testTxTelecommandTaskHandle = NULL;
TaskHandle_t testIOTaskHandle = NULL;
TaskHandle_t testPeriTaskHandle = NULL;
QueueHandle_t testQueue = NULL;

void dummyRxTelemetryTask(void *param) {
    uint8_t dummyBuf[256] = {0};
    for (;;) {
        uint16_t crc = calculate_crc16(dummyBuf, 100);
        xQueueSend(testQueue, &crc, 10);
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void dummyTxTelecommandTask(void *param) {
    (void)param;
    for (;;) {
        // Simulation d'une requête de télécommande (copie + formatage réponse AT)
        uint8_t txFrame[16] = {0xEB, 0x90, 0x81, 0x0A, 0x01, 0x01, 0x00, 0x8D, 0x88};
        uint16_t crc = calculate_crc16(txFrame, 7);
        char resp[64];
        snprintf(resp, sizeof(resp), "ERROR: TX failed (%u)\n", (unsigned)crc);
        (void)resp;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void dummyIOTask(void *param) {
    uint16_t val;
    for (;;) {
        if (xQueueReceive(testQueue, &val, 10) == pdTRUE) {
            char hex[32];
            bytes_to_hex_string((uint8_t*)&val, 2, hex);
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void dummyPeriTask(void *param) {
    for (;;) {
        // Simulation de traitement de commandes AT (lecture, parsing, formattage de chaîne)
        char cmd[] = "AT+FREQ=869.525";
        float val = atof(cmd + 8);
        char response[64];
        snprintf(response, sizeof(response), "+FREQ: %.3f\n", val);
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void test_task_stacks_high_water_mark() {
    testQueue = xQueueCreate(5, sizeof(uint16_t));
    TEST_ASSERT_NOT_NULL(testQueue);

    // Démarrage des tâches de test avec les mêmes tailles de pile que le firmware réel (en octets sur ESP32)
    // 4096 B RX TM (C1, P3), 4096 B TX TC (C1, P2), 8192 B IO (C0, P1), 4096 B Peripheral (C0, P1)
    xTaskCreatePinnedToCore(dummyRxTelemetryTask, "TestRxTm", 4096, NULL, 3, &testRxTelemetryTaskHandle, 1);
    xTaskCreatePinnedToCore(dummyTxTelecommandTask, "TestTxTc", 4096, NULL, 2, &testTxTelecommandTaskHandle, 1);
    xTaskCreatePinnedToCore(dummyIOTask, "TestIOTask", 8192, NULL, 1, &testIOTaskHandle, 0);
    xTaskCreatePinnedToCore(dummyPeriTask, "TestPeriTask", 4096, NULL, 1, &testPeriTaskHandle, 0);

    // Laisser tourner les tâches un court instant
    delay(500);

    // Sur ESP32-IDF FreeRTOS, StackType_t vaut 1 octet (uint8_t) : multiplier par sizeof(StackType_t)
    size_t rxFreeBytes   = uxTaskGetStackHighWaterMark(testRxTelemetryTaskHandle) * sizeof(StackType_t);
    size_t tcFreeBytes   = uxTaskGetStackHighWaterMark(testTxTelecommandTaskHandle) * sizeof(StackType_t);
    size_t ioFreeBytes   = uxTaskGetStackHighWaterMark(testIOTaskHandle) * sizeof(StackType_t);
    size_t periFreeBytes = uxTaskGetStackHighWaterMark(testPeriTaskHandle) * sizeof(StackType_t);

    // Affichage des informations de débogage sur le port série
    Serial.printf("[TEST] TestRxTm stack high water mark: %u bytes free\n", (unsigned)rxFreeBytes);
    Serial.printf("[TEST] TestTxTc stack high water mark: %u bytes free\n", (unsigned)tcFreeBytes);
    Serial.printf("[TEST] TestIOTask stack high water mark: %u bytes free\n", (unsigned)ioFreeBytes);
    Serial.printf("[TEST] TestPeriTask stack high water mark: %u bytes free\n", (unsigned)periFreeBytes);

    // Nettoyage impératif avant les assertions pour éviter les fuites ou blocages en cas d'échec
    vTaskDelete(testRxTelemetryTaskHandle);
    vTaskDelete(testTxTelecommandTaskHandle);
    vTaskDelete(testIOTaskHandle);
    vTaskDelete(testPeriTaskHandle);
    vQueueDelete(testQueue);

    // Vérification qu'il reste au moins ~10% d'espace libre de sécurité
    TEST_ASSERT_TRUE_MESSAGE(rxFreeBytes > 400, "TestRxTm stack is critically low!");
    TEST_ASSERT_TRUE_MESSAGE(tcFreeBytes > 400, "TestTxTc stack is critically low!");
    TEST_ASSERT_TRUE_MESSAGE(ioFreeBytes > 800, "TestIOTask stack is critically low!");
    TEST_ASSERT_TRUE_MESSAGE(periFreeBytes > 400, "TestPeriTask stack is critically low!");
}

// Helper identique à src/at_commands.cpp pour tester le parsing hexadécimal AT+SEND
static int test_hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static int test_parse_hex_payload(const char *hexStr, uint8_t *outBuf, size_t maxLen) {
    if (hexStr == nullptr || outBuf == nullptr) return -1;
    size_t outLen = 0;
    int highNibble = -1;
    for (const char *p = hexStr; *p != '\0'; ++p) {
        char c = *p;
        if (c == ' ' || c == '\t') continue;
        int nib = test_hex_nibble(c);
        if (nib < 0) return -1;
        if (highNibble < 0) {
            highNibble = nib;
        } else {
            if (outLen >= maxLen) return -3;
            outBuf[outLen++] = (uint8_t)((highNibble << 4) | nib);
            highNibble = -1;
        }
    }
    if (highNibble >= 0) return -2;
    return (int)outLen;
}

// Vecteurs officiels NECTAR-TC-1 (FX42) : PING et CAM_RECORD(300)
void test_nectar_tc_vectors_and_hex_parser() {
    uint8_t buf[32];

    // 1. PING -> FX42 (SSID=42), carte SEQ (adresse=1), SEQ=1, CODE=1, LEN=0
    int lenPing = test_parse_hex_payload("EB90810A0101008D88", buf, sizeof(buf));
    TEST_ASSERT_EQUAL_INT(9, lenPing);
    TEST_ASSERT_EQUAL_HEX8(0xEB, buf[0]);
    TEST_ASSERT_EQUAL_HEX8(0x90, buf[1]);
    uint16_t crcPing = calculate_crc16(buf, 7);
    TEST_ASSERT_EQUAL_HEX16((uint16_t)(buf[7] | (buf[8] << 8)), crcPing);

    // 2. CAM_RECORD(300) avec espaces et minuscules -> FX42, carte CAM (2), SEQ=1, CODE=64
    int lenCam = test_parse_hex_payload("eb 90 82 0a 01 40 02 01 2c 01 aa", buf, sizeof(buf));
    TEST_ASSERT_EQUAL_INT(11, lenCam);
    uint16_t crcCam = calculate_crc16(buf, 9);
    TEST_ASSERT_EQUAL_HEX16(0xAA01, crcCam);
    TEST_ASSERT_EQUAL_HEX16((uint16_t)(buf[9] | (buf[10] << 8)), crcCam);

    // 3. Cas d'erreur du parseur hexadécimal
    TEST_ASSERT_EQUAL_INT(0, test_parse_hex_payload("   ", buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_INT(-1, test_parse_hex_payload("EB90ZZ", buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_INT(-2, test_parse_hex_payload("EB908", buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_INT(-3, test_parse_hex_payload("01020304", buf, 3));
}

void setup() {
    delay(2000);
    UNITY_BEGIN();
    
    // Suite CRC16
    RUN_TEST(test_calculate_crc16_ccitt_standard);
    RUN_TEST(test_calculate_crc16_zeros);
    RUN_TEST(test_calculate_crc16_single_byte);
    
    // Suite Logique binaire & Formats
    RUN_TEST(test_mission_id_encoding_decoding);
    RUN_TEST(test_bytes_to_hex_conversion);
    RUN_TEST(test_nectarmc_strict_validation);
    RUN_TEST(test_nectarmc_ssid_apid_decoding);
    RUN_TEST(test_nectar_tc_vectors_and_hex_parser);
    
    // Suite Tension & Mathématiques
    RUN_TEST(test_convert_adc_to_voltage);

    // Suite Multitâche FreeRTOS (Stabilité des piles)
    RUN_TEST(test_task_stacks_high_water_mark);
    
    UNITY_END();
}

void loop() {
}
