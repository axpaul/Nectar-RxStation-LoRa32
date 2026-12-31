# 📐 Architecture Logicielle - RocketStation Nectar (RX)

Ce document décrit l'architecture modulaire unifiée de la console web de la station sol Nectar RX. Elle partage exactement le même socle `css/` et `js/core/` que la console émetteur **Wasp-TX**.

---

## 🗂️ 1. Structure des Fichiers (`docs/`)

```text
docs/
├── css/                         # Socle CSS partagé à l'identique (RX & TX)
│   ├── tokens.css               # Palette sombre, polices, rayons, espacements
│   ├── base.css                 # Reset, accessibilité clavier, prefers-reduced-motion
│   ├── components.css           # Composants UI (cartes, formulaires, tables, terminal, carte)
│   └── layout.css               # En-tête sticky, grille 12 colonnes, breakpoints responsive
├── js/
│   ├── core/                    # Classes ES6 partagées à l'identique (RX & TX)
│   │   ├── I18nManager.js       # Localisation FR/EN + propagation lang-changed
│   │   ├── SerialPortManager.js # Transport Web Serial + file d'attente séquentielle d'écriture
│   │   ├── FrameDecoder.js      # CRC16-CCITT, décodage binaire NectarMC/WASP & FrameStreamParser
│   │   ├── EspFlasher.js        # Flash USB ESP32 via esptool-js
│   │   ├── FirmwareCatalog.js   # Liste des versions flashables (firmware/index.json)
│   │   ├── TerminalView.js      # Console logs + aide-mémoire AT accessible
│   │   ├── MapView.js           # Cartographie Leaflet multi-trackers
│   │   └── StorageManager.js    # Persistance LocalStorage & IndexedDB
│   └── app/                     # Couche métier spécifique RocketStation (RX)
│       ├── translations.js      # Dictionnaire FR/EN RX
│       ├── SignalChartsView.js  # Indicateurs RSSI/SNR/débit et courbes SVG
│       ├── TelemetryTableView.js# Tableaux trames & trackers + export CSV
│       ├── WaspCockpitView.js   # Cockpit WASP 3×3 + bandeau d'alerte APID 63 / taille 29B
│       ├── SdLogsManager.js     # Protocole AT+LIST / AT+DUMP pour logs carte SD
│       └── NectarRxApp.js       # Orchestrateur principal (NectarRxApp)
├── firmware/                    # Généré par la CI (non versionné) : index.json + binaires de chaque version
└── index.html                   # Structure sémantique sans style inline
```

---

## 🧩 2. Flux de Données & Classes

```mermaid
graph TD
  USB[Port Série USB] --> Serial[SerialPortManager]
  Serial -->|chunk Uint8Array| Parser[FrameStreamParser]
  Parser -->|frame| App[NectarRxApp]
  Parser -->|line| App
  Parser -->|crc-error| App
  App -->|RSSI / SNR| Charts[SignalChartsView]
  App -->|Trames & Trackers| Tables[TelemetryTableView]
  App -->|APID 63| WaspDecoder[decodeWaspPayload]
  WaspDecoder --> Cockpit[WaspCockpitView]
  WaspDecoder --> Map[MapView]
  App -->|Logs / AT| Terminal[TerminalView]
  App -->|AT+LIST / AT+DUMP| SD[SdLogsManager]
```

*   **Séparation stricte** : `FrameDecoder.js` ne touche jamais au DOM ; `SerialPortManager.js` ne connaît pas le protocole NectarMC ; chaque panneau UI possède sa propre classe dédiée dans `js/app/`.
*   **Décodage WASP sécurisé** : déclenché uniquement lorsque la case utilisateur est activée et `APID === 63`, avec contrôle de taille (29 octets) et contrôle de cohérence physique.
