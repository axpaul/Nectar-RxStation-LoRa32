# Guide Complet des Commandes AT — Nectar RX Station v1.6.2

Ce document détaille toutes les commandes AT disponibles sur le récepteur Nectar RX Station. 

Les commandes peuvent être envoyées via la **liaison série USB** (115200 baud) ou en sans-fil via la **liaison Bluetooth SPP** (nommé `Nectar-RxStation-XXXX`, où `XXXX` correspond aux 2 derniers octets de l'adresse MAC).

---

## 🔒 Sécurité et Format

> [!IMPORTANT]
> **Sécurité Anti-Conflit :**
> Toutes les commandes doivent obligatoirement commencer par le préfixe **`AT`**. Tout flux série ou Bluetooth ne débutant pas par ces deux lettres est silencieusement ignoré. Cela évite tout conflit avec des trames de données binaires de télémétrie entrantes ou du bruit de fond.

* Les commandes sont insensibles à la casse (ex: `at+freq?` et `AT+FREQ?` sont identiques).
* Chaque commande se termine par un retour chariot (`\r` ou `\n`).
* La longueur maximale d'une commande est de **539 caractères** (permettant l'encapsulation hexadécimale d'une trame LoRa jusqu'à 255 octets via `AT+SEND=`). Au-delà, un message `ERROR: Command too long (max 539 chars)` est retourné pour des raisons de sécurité mémoire.

---

## 📋 Table des Matières

1. [Système et Diagnostic](#1-système-et-diagnostic)
2. [Configuration Physique de la Radio](#2-configuration-physique-de-la-radio)
3. [Émission de Télécommandes (NECTAR-TC-1)](#3-émission-de-télécommandes-nectar-tc-1)
4. [Résilience et Stockage](#4-résilience-et-stockage)
5. [Mesures de Signal](#5-mesures-de-signal)
6. [Gestion des Erreurs](#6-gestion-des-erreurs)

---

## 1. Système et Diagnostic

### `AT`
*   **Rôle** : Vérifie la communication avec le récepteur.
*   **Format de réponse** : `OK`

### `AT+HELP` ou `AT?`
*   **Rôle** : Renvoie la liste complète d'aide de toutes les commandes supportées.
*   **Format de réponse** : Une liste textuelle des commandes, terminée par `OK`.

### `AT+INFO` ou `AT+VER`
*   **Rôle** : Interroge l'identification de la station et sa version de firmware.
*   **Format de réponse** : `+INFO: NECTAR RX STATION,FW=1.6.2,Band=<bande>` (où bande = `868` or `433`).

### `AT+CFG` ou `AT+STATUS`
*   **Rôle** : Affiche un rapport complet de diagnostic de l'état actuel de la station.
*   **Informations affichées** : 
    *   Version du firmware, bande native, raison du dernier reboot (`Reset Reason`) et état du Watchdog matériel (`Hardware TWDT`).
    *   Paramètres LoRa actifs (Fréquence, SF, BW, Puissance TX, CRC), compteur de trames émises (`TX Frames Sent`), erreurs TX (`TX Errors`) et requêtes en file (`TX Queue Pending`).
    *   Statut matériel de la carte SD, du Bluetooth et de la mémoire heap libre (`Free Heap` / `min`).
    *   Taille de pile libre (**Stack High Water Mark**, en octets) de chaque tâche FreeRTOS (`vRxTelemetryTask`, `vTxTelecommandTask`, `vIOProcessingTask`, `vPeripheralTask`).
*   **Format de réponse** : Un récapitulatif multiligne, terminé par `OK`.

---

## 2. Configuration Physique de la Radio

### `AT+FREQ?`
*   **Rôle** : Interroge la fréquence de réception active (en MHz).
*   **Format de réponse** : `+FREQ: <frequence>` (ex: `+FREQ: 869.525`) suivi de `OK`.

### `AT+FREQ=<mhz>`
*   **Rôle** : Modifie la fréquence active (ex: `AT+FREQ=869.525`).
*   **Contraintes** : La valeur doit être située dans la bande native configurée par le matériel :
    *   **Bande 868 MHz** : Limites de `863.0` à `870.0` MHz.
    *   **Bande 433 MHz** : Limites de `433.05` à `434.79` MHz.
*   **Format de réponse** : `OK` ou `ERROR: Out of limits`.

### `AT+SF?`
*   **Rôle** : Interroge le Spreading Factor (facteur d'étalement) actif.
*   **Format de réponse** : `+SF: <valeur>` (ex: `+SF: 7`) suivi de `OK`.

### `AT+SF=<val>`
*   **Rôle** : Modifie le Spreading Factor.
*   **Contraintes** : Valeur entière comprise entre **6** et **12**.
*   **Format de réponse** : `OK` ou `ERROR: SF must be between 6 and 12`.

### `AT+BW?`
*   **Rôle** : Interroge la bande passante (Bandwidth) active (en kHz).
*   **Format de réponse** : `+BW: <valeur>` (ex: `+BW: 250.0`) suivi de `OK`.

### `AT+BW=<val>`
*   **Rôle** : Modifie la bande passante (en kHz).
*   **Contraintes** : Valeur positive supérieure à **0** (généralement 125.0, 250.0, ou 500.0).
*   **Format de réponse** : `OK` ou `ERROR: Bandwidth must be greater than 0`.

### `AT+PWR?`
*   **Rôle** : Interroge la puissance d'émission LoRa active (en dBm) utilisée lors des envois de télécommandes.
*   **Format de réponse** : `+PWR: <dBm>` (ex: `+PWR: 17`) suivi de `OK`.

### `AT+PWR=<2-17>`
*   **Rôle** : Définit la puissance d'émission LoRa du SX1276 (en dBm, sur PA_BOOST).
*   **Contraintes** : Valeur entière comprise entre **2** et **17** dBm (défaut : `17`). Persistée par `AT+SAVE`.
*   **Format de réponse** : `OK` ou `ERROR: TX power must be between 2 and 17 dBm`.

### `AT+CRC?`
*   **Rôle** : Interroge le statut du CRC matériel LoRa.
*   **Format de réponse** : `+CRC: <status>,<mode>` (ex: `+CRC: 1,0`) suivi de `OK`.

### `AT+CRC=<0|1>[,0|1]`
*   **Rôle** : Active/désactive le CRC matériel du SX1276 et définit le mode algorithmique.
*   **Arguments** :
    *   `paramètre 1` (requis) : `0` = CRC désactivé, `1` = CRC activé.
    *   `paramètre 2` (optionnel) : `0` = mode CCITT (par défaut), `1` = mode IBM.
*   **Format de réponse** : `OK` ou `ERROR`.

### `AT+FMT?`
*   **Rôle** : Interroge le format de trame série actif pour la transmission vers le PC.
*   **Format de réponse** : `+FMT: <format>` (0-3) suivi de `OK`.

### `AT+FMT=<format>`
*   **Rôle** : Modifie le format de trame série émis en direct sur USB et Bluetooth.
*   **Arguments** :
    *   `0` : **Sans GSFLAG (Historique v1.3.1)** -> MAGIC (1B) | Id_mission (2B) | Size (1B) | Payload (NB) | CRC16 (2B).
    *   `1` : **Avec GSFLAG complet** -> gs_flag = `0x3F` : RSSI + SNR + Timestamp.
    *   `2` : **Avec GSFLAG par défaut** -> gs_flag = `0x03` : RSSI + SNR uniquement.
    *   `3` : **Avec GSFLAG vide** -> gs_flag = `0x00` : aucune métadonnée.
*   **Format de réponse** : `OK` ou `ERROR: Format must be 0, 1, 2, or 3`.

---

## 3. Émission de Télécommandes (NECTAR-TC-1)

### `AT+SEND=<hex>`
*   **Rôle** : Décode une trame hexadécimale (typiquement une télécommande binaire **NECTAR-TC-1** issue du routeur NECTAR-MC ou de la console web) et l'enfile de façon **non-bloquante** dans `txQueue` (6 emplacements). La tâche FreeRTOS dédiée `vTxTelecommandTask` (Cœur 1, priorité 2) l'émet en half-duplex via interruption DIO0 `TX_DONE` (timeout dynamique basé sur le Time-on-Air LoRa + secours SPI), puis repasse automatiquement en écoute RX continue et répond `OK` ou `ERROR: TX failed (<code>)` sur le canal d'origine (USB ou Bluetooth).
*   **Format NECTAR-TC-1 attendu par les cartes bord** :
    `EB 90 | ID (2B LE: SSID<<6 | adresse) | SEQ (1B) | CODE (1B) | LEN (1B) | PARAMS (LEN B) | CRC16-CCITT (2B LE)`
*   **Exemple** (`PING` vers `FX42`, carte adresse `1`, `SEQ=1`, `CODE=1`) :
    ```text
    AT+SEND=EB90810A0101008D88
    ```
*   **Transparence** : Les octets décodés sont émis tels quels (sans altération du CRC NECTAR-TC), garantissant la compatibilité avec le mode **EXPERT** de NECTAR-MC (trames brutes ou tests `BAD_CRC`). Les espaces dans la chaîne hexadécimale et les minuscules/majuscules sont tolérés.
*   **Contraintes** : 1 à 255 octets (nombre pair de caractères hexadécimaux).
*   **Format de réponse** : `OK` en cas d'émission réussie, ou `ERROR: ...` (`ERROR: TX queue full` si la file est saturée).

### `AT+TX?`
*   **Rôle** : Renvoie le nombre cumulé de trames / télécommandes émises depuis le démarrage de la station.
*   **Format de réponse** : `+TX: <nombre>` (ex: `+TX: 3`) suivi de `OK`.

---

## 4. Résilience et Stockage

### `AT+TIME?`
*   **Rôle** : Interroge l'heure RTC de la station sous forme de Timestamp Unix Epoch.
*   **Format de réponse** : `+TIME: <timestamp>` (ex: `+TIME: 1781290382`) suivi de `OK`.

### `AT+TIME=<epoch>`
*   **Rôle** : Met à jour l'heure RTC de la station avec le Timestamp Epoch fourni (en secondes).
*   **Format de réponse** : `OK`.

### `AT+LIST`
*   **Rôle** : Liste tous les fichiers CSV de log présents sur la carte SD.
*   **Format de réponse** :
    ```
    +LIST: /log_0.csv,45023
    +LIST: /log_1.csv,102832
    OK
    ```

### `AT+DUMP=<file>`
*   **Rôle** : Transmet l'intégralité du contenu d'un fichier CSV de la carte SD via la liaison série/Bluetooth active.
*   **Format de réponse** :
    ```
    +DUMP: START
    Index,Timestamp,Length,RSSI,SNR,SSID,APID,RawFrame
    1,00:05:42,8,-85.00,8.50,FX99,7,EBC7181401020304
    ...
    +DUMP: END
    OK
    ```
*   **Remarque** : Si le fichier n'existe pas, retourne `ERROR: File not found`.

### `AT+SAVE`
*   **Rôle** : Persiste la configuration LoRa active (Freq, SF, BW, PWR, CRC, FMT) dans la mémoire non-volatile NVS de l'ESP32. Elle sera rechargée automatiquement à chaque démarrage.
*   **Format de réponse** : `OK`.

### `AT+RESET`
*   **Rôle** : Réinitialise tous les paramètres aux valeurs d'usine par défaut, efface la mémoire NVS et redémarre la station.
*   **Format de réponse** : `OK` (puis redémarrage physique).

---

## 5. Mesures de Signal

### `AT+RSSI?`
*   **Rôle** : Renvoie l'indicateur de force de signal reçu (RSSI) en dBm du tout dernier paquet LoRa reçu.
*   **Format de réponse** : `+RSSI: <rssi>` (ex: `+RSSI: -82.0`) suivi de `OK`.

### `AT+SNR?`
*   **Rôle** : Renvoie le rapport signal/bruit (SNR) en dB du tout dernier paquet LoRa reçu.
*   **Format de réponse** : `+SNR: <snr>` (ex: `+SNR: 9.7`) suivi de `OK`.

### `AT+SIG?`
*   **Rôle** : Renvoie simultanément le RSSI et le SNR du dernier paquet.
*   **Format de réponse** : `+SIG: RSSI=<rssi>,SNR=<snr>` suivi de `OK`.

### `AT+ERR?`
*   **Rôle** : Renvoie le nombre cumulé de paquets rejetés pour cause de trame non valide (ex: échec du contrôle CRC, taille trop courte, ou corruption en vol).
*   **Format de réponse** : `+ERR: <nombre_erreurs>` (ex: `+ERR: 14`) suivi de `OK`.

---

## 6. Gestion des Erreurs

Lorsqu'une commande n'a pas pu être traitée, le récepteur retourne un message structuré commençant par `ERROR: ` :

| Code d'Erreur | Signification |
| :--- | :--- |
| `ERROR: Unknown AT command '<saisie>'` | La commande saisie n'existe pas ou contient une faute de frappe. |
| `ERROR: Out of limits [<min> - <max>] MHz` | La fréquence demandée sort de la bande native de l'ESP32. |
| `ERROR: SF must be between 6 and 12` | Le Spreading Factor fourni est hors de la plage physique [6-12]. |
| `ERROR: Bandwidth must be greater than 0` | La bande passante doit être strictement positive. |
| `ERROR: TX power must be between 2 and 17 dBm` | La puissance d'émission demandée sort de la plage autorisée [2-17] dBm. |
| `ERROR: Empty hex payload` | `AT+SEND=` reçu sans aucun octet hexadécimal. |
| `ERROR: Invalid hex character` | `AT+SEND=` contient un caractère non hexadécimal (hors `0-9`, `A-F`, `a-f`, espaces). |
| `ERROR: Odd number of hex digits` | `AT+SEND=` contient un nombre impair de chiffres hexadécimaux. |
| `ERROR: Payload too large (max 255 bytes)` | La trame décodée dépasse la limite LoRa de 255 octets. |
| `ERROR: TX queue full` | La file asynchrone de télécommandes (`txQueue`) est pleine (6 requêtes en attente). |
| `ERROR: TX failed (<code>)` | Échec matériel, timeout Time-on-Air ou erreur RadioLib lors de la transmission sur le SX1276. |
| `ERROR: Command too long (max 539 chars)` | La ligne d'entrée dépasse la capacité sécurisée du buffer de traitement. |
| `ERROR: Invalid filename` | Le nom de fichier fourni à `AT+DUMP=` est vide ou contient une séquence de traversée (`..`). |
| `ERROR: File not found` | Le fichier demandé via `AT+DUMP` n'existe pas sur la carte SD. |
| `ERROR: SD busy` | La carte SD est temporairement occupée par une autre opération protégée par `sdMutex`. |
| `ERROR: SD card offline` | Impossible d'accéder à la liste ou au fichier car la carte SD est absente ou défectueuse. |
