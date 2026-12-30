# Backlog Technique — Nectar-RxStation-LoRa32

Ce document centralise les recommandations issues de l'audit global du projet (firmware ESP32/FreeRTOS, protocole NectarMC/NECTAR-TC-1, console web, tests, CI et documentation), classées par priorité.

---

## Légende des priorités

| Priorité | Signification |
| :---: | :--- |
| **P0** | Fiabilité critique / sécurité en campagne de lancement (à traiter en premier) |
| **P1** | Qualité fonctionnelle, maintenabilité et outillage CI |
| **P2** | Améliorations confort, performance et documentation |

---

## P0 — Critique / Fiabilité

### 1. Watchdog matériel (`esp_task_wdt` / TWDT) & diagnostic `esp_reset_reason()` — **Terminé**
* **Contexte** : Dans la configuration par défaut `espressif32@^6.0.0` (ESP-IDF v4.4), `IWDT` (300 ms sur CPU0/CPU1) était actif, mais `TWDT` (5 s, `panic=y`) ne surveillait que `IDLE0`. Ni `IDLE1`, ni les 4 tâches applicatives n'étaient abonnées au watchdog.
* **Fichiers modifiés** : `include/header.h`, `src/function.cpp`, `src/main.cpp`, `src/telecommand.cpp`, `src/radio.cpp`, `src/at_commands.cpp`
* **Implémenté** :
  * Helpers `initHardwareWatchdog()`, `isHardwareWatchdogEnabled()`, `feedTaskWatchdog()`, `getBootResetReason()` et `getResetReasonString()` avec compatibilité IDF 4.x / 5.x (`#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)`).
  * Initialisation du TWDT **après** les animations OLED et l'init SD/SX1276 (`TWDT_TIMEOUT_S = 10 s`, `panic = true`).
  * Abonnement des 4 tâches applicatives (`vRxTelemetryTask`, `vTxTelecommandTask`, `vIOProcessingTask`, `vPeripheralTask`) ; `loop()` reste volontairement non abonnée.
  * Remplacement des attentes `portMAX_DELAY` par des heartbeats bornés (`TASK_WDT_HEARTBEAT_MS = 2000 ms`), découpage par tranches de `2000 ms` dans `RadioTransmit` (sécurisé même en SF12) et les délais de répétition de `vTxTelecommandTask`, et alimentation dans `AT+DUMP` et autour de `radioMutex`.
  * Journalisation de `esp_reset_reason()` au boot et exposition de `Reset Reason` et `Hardware TWDT` dans `AT+CFG`.
* **Reste à valider sur matériel (HIL)** :
  * Aucun faux déclenchement TWDT pendant `AT+DUMP`, `AT+SEND` (SF7→SF12), logging SD et BT actif.
  * Test de blocage simulé confirmant un reboot propre `TASK_WDT`.

---

## P1 — Qualité fonctionnelle, CI et Releases

### 2. Synchronisation fiable du compteur TX dans la console web
* **Contexte** : `TelecommandView.js` incrémente `txCount` dès le clic sur « Envoyer », avant confirmation de l'ESP32. Depuis le passage à l'émission asynchrone (`vTxTelecommandTask` + `txQueue`), une erreur (`ERROR: TX queue full` ou `ERROR: TX failed`) peut créer une divergence entre l'UI et la station.
* **Fichiers concernés** : `docs/js/app/TelecommandView.js`, `docs/js/app/NectarRxApp.js`, `docs/js/app/translations.js`
* **Actions prévues** :
  * Supprimer l'incrément optimiste immédiat du compteur TX.
  * Interroger `AT+TX?` après réception d'un `OK` / `ERROR` (ou suivre l'état « en attente / envoyé / erreur » dans l'UI).
  * Afficher un retour visuel explicite en cas de file pleine ou d'échec TX.
* **Critères d'acceptation** :
  * Le compteur affiché reflète toujours exactement `+TX: <n>` renvoyé par l'ESP32.
  * `python3 scripts/verify_web.py` passe au vert.

### 3. Tests unitaires natifs (`env:native`) exécutés en CI sans matériel
* **Contexte** : `test/test_crc.cpp` duplique manuellement `calculate_crc16` et `parseHexPayload` au lieu de tester le vrai code source, et ne tourne que sur carte physique ESP32.
* **Fichiers concernés** : `platformio.ini`, `lib/nectar_protocol/` (nouveau), `src/serial.cpp`, `src/at_commands.cpp`, `test/test_crc.cpp`, `.github/workflows/pio_ci.yml`
* **Actions prévues** :
  * Extraire la logique C++ pure (CRC16-CCITT, parsing hexadécimal, validation/encodage NectarMC et `NECTAR-TC-1`) dans une bibliothèque partagée sans dépendance Arduino.
  * Faire réutiliser cette bibliothèque par le firmware et par la suite de tests.
  * Ajouter `[env:native]` dans `platformio.ini` et exécuter `pio test -e native` dans `pio_ci.yml`.
* **Critères d'acceptation** :
  * Zéro duplication entre `src/` et `test/`.
  * `pio test -e native` s'exécute et passe en CI à chaque PR.

### 4. Régénération des binaires précompilés et release (`v1.6.3` / `v1.7.0`)
* **Contexte** : Les binaires de `docs/binaries/` correspondent à une version `v1.6.2` antérieure à l'architecture 4 tâches (`vTxTelecommandTask`).
* **Fichiers concernés** : `include/header.h`, `src/*.cpp`, `docs/binaries/`, `docs/index.html`, `docs/js/app/NectarRxApp.js`, `README.md`, `AT_GUIDE.md`
* **Actions prévues** :
  * Incrémenter `FW_VERSION` et aligner les en-têtes / dates de version.
  * Recompiler et publier les binaires `868` et `433` (avec et sans Bluetooth si maintenus).
  * Mettre à jour le sélecteur de version du flasheur web.
* **Critères d'acceptation** :
  * Le flasheur web déploie exactement la version embarquant `vTxTelecommandTask`.

---

## P2 — Améliorations, Performance et Validation Terrain

### 5. Mise à jour de `docs/ARCHITECTURE.md`
* **Contexte** : `docs/ARCHITECTURE.md` ne documente pas encore `TelecommandView.js` ni le flux `AT+SEND` vers `vTxTelecommandTask`.
* **Fichiers concernés** : `docs/ARCHITECTURE.md`
* **Actions prévues** :
  * Ajouter `TelecommandView.js` dans l'arborescence et le diagramme Mermaid de la console web.
  * Documenter le flux asynchrone de télécommande et la politique d'acquittement TX.

### 6. Répétitions programmables de télécommandes (`AT+SENDR` ou option)
* **Contexte** : `TelecommandRequest` et `enqueueTelecommand()` supportent déjà `repeatCount` (1–5) et `repeatIntervalMs`, mais aucune commande AT ne les expose encore.
* **Fichiers concernés** : `src/at_commands.cpp`, `AT_GUIDE.md`, `at_commands_list.txt`
* **Actions prévues** :
  * Définir une syntaxe AT compatible (ex. `AT+SENDR=<count>,<interval_ms>,<hex>`) sans casser `AT+SEND=<hex>`.
  * Valider les bornes et documenter les cas d'usage en environnement RF bruité.

### 7. Optimisation des écritures SD (buffering / `flush()` périodique)
* **Contexte** : `writeFrameToFile()` ouvre et ferme le fichier CSV à chaque trame reçue. Ce comportement garantit la sûreté en cas de coupure d'alimentation, mais peut devenir coûteux à fort débit.
* **Fichiers concernés** : `src/function.cpp`, `src/at_commands.cpp`
* **Actions prévues** :
  * Si le débit augmente, conserver le fichier `FILE_APPEND` ouvert avec `flush()` périodique (toutes les N trames ou toutes les 2 s).
  * Garantir la fermeture propre avant tout `AT+DUMP` ou `AT+LIST`.

### 8. Validation matérielle sur cible réelle (HIL)
* **Contexte** : Les builds `868` et `433` passent, mais l'exécution temps réel doit être mesurée sur TTGO LoRa32 v2.1.6.
* **Fichiers concernés** : `test/test_crc.cpp` (résultats à consigner dans la release / PR)
* **Actions prévues** :
  * Lancer `pio test -e ttgo-lora32-v21-868`.
  * Mesurer les vraies marges de pile via `AT+CFG` sous charge simultanée (RX continu + Bluetooth connecté + SD active + rafales `AT+SEND`).
  * Valider la commutation half-duplex RX/TX en conditions réelles avec un tracker compatible `NECTAR-TC-1`.
