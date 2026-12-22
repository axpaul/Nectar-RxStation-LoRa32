/**
 * @file NectarRxApp.js
 * @brief Main orchestrator for Nectar RX Station (LoRa32) web control console.
 */

import { I18nManager } from '../core/I18nManager.js';
import { SerialPortManager } from '../core/SerialPortManager.js';
import { FrameStreamParser, bytesToHex, decodeWaspPayload } from '../core/FrameDecoder.js';
import { EspFlasher } from '../core/EspFlasher.js';
import { TerminalView } from '../core/TerminalView.js';
import { MapView } from '../core/MapView.js';
import { StorageManager } from '../core/StorageManager.js';

import { translations } from './translations.js';
import { SignalChartsView } from './SignalChartsView.js';
import { TelemetryTableView } from './TelemetryTableView.js';
import { WaspCockpitView } from './WaspCockpitView.js';
import { SdLogsManager } from './SdLogsManager.js';
import { TelecommandView } from './TelecommandView.js';

const STORAGE_KEYS = {
  lang: 'nectar_lang',
  theme: 'nectar_theme',
  trackers: 'nectar_trackers_state',
  waspData: 'nectar_wasp_data',
  activeWasp: 'nectar_active_wasp_tracker'
};

const AT_COMMANDS_HELP = [
  { cmd: 'AT', descKey: 'at_desc_at' },
  { cmd: 'AT+HELP', descKey: 'at_desc_help' },
  { cmd: 'AT+INFO', descKey: 'at_desc_info' },
  { cmd: 'AT+SEND=', descKey: 'at_desc_send' },
  { cmd: 'AT+TX?', descKey: 'at_desc_tx_get' },
  { cmd: 'AT+PWR?', descKey: 'at_desc_pwr_get' },
  { cmd: 'AT+PWR=', descKey: 'at_desc_pwr_set' },
  { cmd: 'AT+FREQ?', descKey: 'at_desc_freq_get' },
  { cmd: 'AT+FREQ=', descKey: 'at_desc_freq_set' },
  { cmd: 'AT+SF?', descKey: 'at_desc_sf_get' },
  { cmd: 'AT+SF=', descKey: 'at_desc_sf_set' },
  { cmd: 'AT+BW?', descKey: 'at_desc_bw_get' },
  { cmd: 'AT+BW=', descKey: 'at_desc_bw_set' },
  { cmd: 'AT+CRC?', descKey: 'at_desc_crc_get' },
  { cmd: 'AT+CRC=', descKey: 'at_desc_crc_set' },
  { cmd: 'AT+FMT?', descKey: 'at_desc_fmt_get' },
  { cmd: 'AT+FMT=', descKey: 'at_desc_fmt_set' },
  { cmd: 'AT+TIME?', descKey: 'at_desc_time_get' },
  { cmd: 'AT+TIME=', descKey: 'at_desc_time_set' },
  { cmd: 'AT+RSSI?', descKey: 'at_desc_rssi_get' },
  { cmd: 'AT+SNR?', descKey: 'at_desc_snr_get' },
  { cmd: 'AT+SIG?', descKey: 'at_desc_sig_get' },
  { cmd: 'AT+ERR?', descKey: 'at_desc_err_get' },
  { cmd: 'AT+CFG', descKey: 'at_desc_cfg' },
  { cmd: 'AT+LIST', descKey: 'at_desc_list' },
  { cmd: 'AT+DUMP=', descKey: 'at_desc_dump' },
  { cmd: 'AT+SAVE', descKey: 'at_desc_save' },
  { cmd: 'AT+RESET', descKey: 'at_desc_reset' }
];

class NectarRxApp {
  constructor() {
    this.i18n = new I18nManager({ translations, storageKey: STORAGE_KEYS.lang });
    this.storage = new StorageManager({ dbName: 'nectar_telemetry_db' });
    this.serial = new SerialPortManager();
    this.parser = new FrameStreamParser({ mode: 'gs_flag', throwOnCrcError: true });
    this.flasher = new EspFlasher();
    this.map = new MapView('wasp-map');

    this.charts = null;
    this.tables = null;
    this.waspCockpit = null;
    this.terminal = null;
    this.sdLogs = null;
    this.telecommand = null;

    this.theme = 'light';
    this.packetIndex = 0;
    this.crcErrorsCount = 0;
    this.bytesCountThisSecond = 0;
    this.allReceivedFrames = [];
    this.activeTrackers = {};
    this.waspTrackersData = {};
    this.activeWaspTrackerName = '';
    this.currentPortName = '';
    this.dom = {};
  }

  /**
   * Initializes all views, core modules, event bindings, and persisted state.
   */
  init() {
    this.cacheDom();
    this.initTheme();

    this.charts = new SignalChartsView({ maxPoints: 30 });
    this.tables = new TelemetryTableView();
    this.waspCockpit = new WaspCockpitView();
    this.terminal = new TerminalView({
      logsEl: this.dom.terminalLogs,
      formEl: this.dom.terminalForm,
      inputEl: this.dom.terminalInput,
      sendBtn: this.dom.btnSend,
      clearBtn: this.dom.btnClearTerminal,
      helperListEl: this.dom.atHelperList,
      maxLines: 500,
      showTimestamps: true,
      onSend: (cmd) => this.serial.sendLine(cmd)
    });
    this.sdLogs = new SdLogsManager({
      sendCommand: (cmd) => this.serial.sendLine(cmd),
      onLog: (msg, type) => this.terminal.log(msg, type),
      translate: (key, rep) => this.i18n.t(key, rep)
    });
    this.telecommand = new TelecommandView({
      onSend: (atCommand) => {
        this.serial.sendLine(atCommand);
        this.updateStatusBar();
      },
      translate: (key, rep) => this.i18n.t(key, rep)
    });

    this.bindModuleEvents();
    this.bindDomEvents();

    this.i18n.init();
    this.updateThemeButton();
    this.terminal.renderHelperCommands(AT_COMMANDS_HELP, (k) => this.i18n.t(k));
    this.telecommand.refreshPreview();
    this.updateFlashTexts();
    this.updateStatusBar();

    setInterval(() => this.tickThroughput(), 1000);
    setInterval(() => this.checkTrackersTimeout(), 2000);

    this.restoreSession();
  }

  /**
   * @private
   */
  cacheDom() {
    this.dom = {
      btnTheme: document.getElementById('btn-theme'),
      btnConnect: document.getElementById('btn-connect'),
      btnDisconnect: document.getElementById('btn-disconnect'),
      lblPortName: document.getElementById('lbl-port-name'),
      connBadge: document.getElementById('conn-badge'),
      selectBaudrate: document.getElementById('baudrate'),
      selectFwVersion: document.getElementById('select-fw-version'),

      inputFreq: document.getElementById('input-freq'),
      selectSf: document.getElementById('select-sf'),
      selectBw: document.getElementById('select-bw'),
      selectTxPower: document.getElementById('select-tx-power'),
      selectCrc: document.getElementById('select-crc'),
      btnReadCfg: document.getElementById('btn-read-cfg'),
      btnWriteCfg: document.getElementById('btn-write-cfg'),
      btnSaveCfg: document.getElementById('btn-save-cfg'),
      btnResetCfg: document.getElementById('btn-reset-cfg'),

      terminalLogs: document.getElementById('terminal-logs'),
      terminalForm: document.getElementById('terminal-form'),
      terminalInput: document.getElementById('terminal-input'),
      btnSend: document.getElementById('btn-send'),
      btnClearTerminal: document.getElementById('btn-clear-terminal'),
      atHelperList: document.getElementById('at-helper-list'),

      btnFlash: document.getElementById('btn-flash'),
      selectBand: document.getElementById('select-band'),
      selectFlashFwVersion: document.getElementById('select-flash-fw-version'),
      flashProgressContainer: document.getElementById('flash-progress-container'),
      flashProgressBar: document.getElementById('flash-progress-bar'),
      lblFlashStatus: document.getElementById('lbl-flash-status'),
      lblFlashPercent: document.getElementById('lbl-flash-percent'),

      btnClearTelemetry: document.getElementById('btn-clear-telemetry'),
      btnExportTelemetry: document.getElementById('btn-export-telemetry'),
      btnClearTrackers: document.getElementById('btn-clear-trackers'),
      btnListSd: document.getElementById('btn-list-sd'),
      chkVoiceAlerts: document.getElementById('chk-voice-alerts'),

      statusBarLink: document.getElementById('statusbar-link'),
      statusBarMeta: document.getElementById('statusbar-meta')
    };
  }

  /**
   * Initializes light/dark theme (light by default, following NECTAR-MC).
   * @private
   */
  initTheme() {
    const saved = this.storage.getString(STORAGE_KEYS.theme, '');
    const initial = saved === 'dark' || saved === 'light'
      ? saved
      : (document.documentElement.dataset.theme === 'dark' ? 'dark' : 'light');
    this.setTheme(initial, false);
  }

  /**
   * Applies and optionally persists the UI theme.
   * @param {'light'|'dark'} theme
   * @param {boolean} [persist=true]
   */
  setTheme(theme, persist = true) {
    this.theme = theme === 'dark' ? 'dark' : 'light';
    document.documentElement.dataset.theme = this.theme;
    if (persist) {
      this.storage.setString(STORAGE_KEYS.theme, this.theme);
    }
    this.updateThemeButton();
  }

  /**
   * @private
   */
  updateThemeButton() {
    if (!this.dom.btnTheme) return;
    const isDark = this.theme === 'dark';
    this.dom.btnTheme.textContent = isDark
      ? this.i18n.t('theme_switch_light')
      : this.i18n.t('theme_switch_dark');
    this.dom.btnTheme.setAttribute('aria-pressed', String(isDark));
  }

  /**
   * @private
   */
  bindModuleEvents() {
    this.serial.addEventListener('bytes-read', (e) => {
      this.bytesCountThisSecond += e.detail;
    });
    this.serial.addEventListener('chunk', (e) => {
      this.parser.pushBytes(e.detail);
    });
    this.serial.addEventListener('tx-line', (e) => {
      this.terminal.log(e.detail, 'cmd-in');
    });
    this.serial.addEventListener('log', (e) => {
      this.terminal.log(e.detail.message, e.detail.type);
    });
    this.serial.addEventListener('connection-changed', (e) => {
      this.updateConnectionUI(e.detail.connected, e.detail.name);
    });
    this.serial.addEventListener('physical-disconnect', () => {
      this.terminal.log(this.i18n.t('log_physical_disconnect'), 'sys-err');
    });

    this.parser.addEventListener('frame', (e) => this.onPacketReceived(e.detail));
    this.parser.addEventListener('line', (e) => this.onLineReceived(e.detail));
    this.parser.addEventListener('crc-error', (e) => {
      this.crcErrorsCount++;
      this.charts.setCounts(this.packetIndex, this.crcErrorsCount);
      this.terminal.log(`[CRC] ${e.detail.message}`, 'sys-err');
    });

    window.addEventListener('lang-changed', () => this.onLanguageChanged());
  }

  /**
   * @private
   */
  bindDomEvents() {
    this.dom.btnTheme?.addEventListener('click', () => {
      this.setTheme(this.theme === 'dark' ? 'light' : 'dark');
    });

    this.dom.btnConnect?.addEventListener('click', () => this.handleConnect());
    this.dom.btnDisconnect?.addEventListener('click', () => this.serial.disconnect());
    this.dom.selectFwVersion?.addEventListener('change', () => {
      this.parser.setMode(this.dom.selectFwVersion.value);
      this.updateStatusBar();
    });

    this.dom.btnReadCfg?.addEventListener('click', () => {
      ['AT+FREQ?', 'AT+SF?', 'AT+BW?', 'AT+PWR?', 'AT+CRC?', 'AT+TX?'].forEach((cmd) => this.serial.sendLine(cmd));
    });

    this.dom.btnWriteCfg?.addEventListener('click', () => this.handleWriteRadioConfig());
    this.dom.btnSaveCfg?.addEventListener('click', () => this.serial.sendLine('AT+SAVE'));
    this.dom.btnResetCfg?.addEventListener('click', () => {
      if (confirm(this.i18n.t('confirm_factory_reset'))) {
        this.serial.sendLine('AT+RESET');
      }
    });

    this.dom.btnListSd?.addEventListener('click', () => this.sdLogs.requestList());

    this.dom.btnClearTelemetry?.addEventListener('click', () => this.handleClearTelemetry());
    this.dom.btnExportTelemetry?.addEventListener('click', () => {
      this.tables.exportCsv(this.allReceivedFrames, (k, r) => this.i18n.t(k, r));
    });
    this.dom.btnClearTrackers?.addEventListener('click', () => this.handleClearTrackers());

    this.waspCockpit.chkWaspDecoding?.addEventListener('change', () => this.handleWaspToggle());
    this.waspCockpit.selectTracker?.addEventListener('change', () => this.handleWaspTrackerSelect());
    this.waspCockpit.btnRecenter?.addEventListener('click', () => {
      if (this.activeWaspTrackerName) {
        this.map.focusTracker(this.activeWaspTrackerName);
      }
    });

    this.dom.btnFlash?.addEventListener('click', () => this.handleFlashFirmware());
    this.dom.selectFlashFwVersion?.addEventListener('change', () => this.updateFlashTexts());
  }

  /**
   * @private
   */
  async handleConnect() {
    const baud = this.dom.selectBaudrate ? parseInt(this.dom.selectBaudrate.value, 10) : 115200;
    const fmt = this.dom.selectFwVersion ? this.dom.selectFwVersion.value : 'gs_flag';
    this.parser.reset();
    this.parser.setMode(fmt);

    try {
      await this.serial.connect(baud, this.i18n.getLang());
      setTimeout(() => {
        if (!this.serial.isConnected) return;
        const currentEpoch = Math.floor(Date.now() / 1000);
        this.serial.sendLine(`AT+TIME=${currentEpoch}`);
        this.serial.sendLine('AT+FREQ?');
        this.serial.sendLine('AT+SF?');
        this.serial.sendLine('AT+BW?');
        this.serial.sendLine('AT+PWR?');
        this.serial.sendLine('AT+CRC?');
        this.serial.sendLine('AT+TX?');
      }, 6000);
    } catch (err) {
      if (err.message === 'unsupported') {
        alert(this.i18n.t('alert_browser_unsupported'));
      }
    }
  }

  /**
   * @private
   */
  handleWriteRadioConfig() {
    if (this.dom.inputFreq) {
      const freq = parseFloat(this.dom.inputFreq.value);
      if (!Number.isNaN(freq)) this.serial.sendLine(`AT+FREQ=${freq.toFixed(3)}`);
    }
    if (this.dom.selectSf) this.serial.sendLine(`AT+SF=${this.dom.selectSf.value}`);
    if (this.dom.selectBw) this.serial.sendLine(`AT+BW=${this.dom.selectBw.value}`);
    if (this.dom.selectTxPower) this.serial.sendLine(`AT+PWR=${this.dom.selectTxPower.value}`);
    if (this.dom.selectCrc) this.serial.sendLine(`AT+CRC=${this.dom.selectCrc.value}`);
  }

  /**
   * @private
   */
  handleClearTelemetry() {
    if (this.allReceivedFrames.length > 0 && !confirm(this.i18n.t('confirm_clear_telemetry'))) {
      return;
    }
    this.allReceivedFrames = [];
    this.packetIndex = 0;
    this.crcErrorsCount = 0;
    this.charts.reset();
    this.tables.renderFrames([], (k, r) => this.i18n.t(k, r));
    this.storage.clearFrames();
    this.updateStatusBar();
  }

  /**
   * @private
   */
  handleClearTrackers() {
    if (!confirm(this.i18n.t('confirm_clear_trackers'))) return;
    this.activeTrackers = {};
    this.waspTrackersData = {};
    this.activeWaspTrackerName = '';

    this.tables.renderTrackers(this.activeTrackers, (k, r) => this.i18n.t(k, r));
    this.map.clear();
    this.waspCockpit.syncSelector(this.waspTrackersData, '', this.i18n.t('wasp_waiting_tracker'));
    this.waspCockpit.render(null, this.i18n.getLang());

    this.storage.clearFrames();
    this.storage.remove(STORAGE_KEYS.trackers);
    this.storage.remove(STORAGE_KEYS.waspData);
    this.storage.remove(STORAGE_KEYS.activeWasp);
  }

  /**
   * @private
   */
  handleWaspToggle() {
    const enabled = this.waspCockpit.isEnabled();
    this.waspCockpit.setVisible(enabled);
    if (!enabled) return;

    this.map.init();
    const lang = this.i18n.getLang();
    Object.keys(this.waspTrackersData).forEach((name) => {
      const data = this.waspTrackersData[name];
      if (!data.errorType) {
        this.map.updateTrackerPosition(name, data, {
          activeTrackerName: this.activeWaspTrackerName,
          lang
        });
      }
    });

    setTimeout(() => {
      this.map.invalidateSize();
      if (this.map.lastPos) {
        this.map.setView(this.map.lastPos.lat, this.map.lastPos.lon, 13);
      }
    }, 150);

    this.waspCockpit.section?.scrollIntoView({ behavior: 'smooth' });
  }

  /**
   * @private
   */
  handleWaspTrackerSelect() {
    this.activeWaspTrackerName = this.waspCockpit.selectTracker?.value || '';
    this.storage.setString(STORAGE_KEYS.activeWasp, this.activeWaspTrackerName);
    this.waspCockpit.render(this.waspTrackersData[this.activeWaspTrackerName] || null, this.i18n.getLang());

    const data = this.waspTrackersData[this.activeWaspTrackerName];
    if (data && !data.errorType && data.lat !== 0 && data.lon !== 0) {
      this.map.focusTracker(this.activeWaspTrackerName);
    }
  }

  /**
   * @private
   */
  async handleFlashFirmware() {
    if (this.serial.isConnected) {
      alert(this.i18n.t('alert_monitor_active_disconnect'));
      return;
    }

    const band = this.dom.selectBand?.value || '868';
    const fwVersion = this.dom.selectFlashFwVersion?.value || 'latest';
    const verTag = fwVersion === 'latest' ? 'v1.6.2' : fwVersion;
    const binUrl = `binaries/firmware_bluetooth_${band}_${verTag}.bin`;

    this.setFlasherControlsDisabled(true);
    this.dom.flashProgressContainer?.classList.remove('hidden');
    if (this.dom.lblFlashStatus) this.dom.lblFlashStatus.textContent = this.i18n.t('flash_status_connecting');
    if (this.dom.lblFlashPercent) this.dom.lblFlashPercent.textContent = '0%';
    if (this.dom.flashProgressBar) this.dom.flashProgressBar.style.width = '0%';

    try {
      await this.flasher.flashFiles(
        [{ url: binUrl, address: 0x10000 }],
        {
          onProgress: (percent, statusKey, extra) => {
            if (this.dom.lblFlashPercent) this.dom.lblFlashPercent.textContent = `${percent}%`;
            if (this.dom.flashProgressBar) this.dom.flashProgressBar.style.width = `${percent}%`;
            if (this.dom.lblFlashStatus) {
              this.dom.lblFlashStatus.textContent = extra
                ? this.i18n.t(statusKey, { chip: extra })
                : this.i18n.t(statusKey);
            }
          },
          onLog: (msg, type) => this.terminal.log(msg, type)
        }
      );
    } catch (err) {
      if (this.dom.lblFlashStatus) this.dom.lblFlashStatus.textContent = this.i18n.t('flash_status_failed');
      console.error('Flash failure:', err);
    } finally {
      this.setFlasherControlsDisabled(false);
    }
  }

  /**
   * @private
   */
  async restoreSession() {
    try {
      const savedFrames = await this.storage.loadFrames();
      if (savedFrames.length > 0) {
        this.allReceivedFrames = savedFrames;
        this.packetIndex = Math.max(...savedFrames.map((f) => f.index)) || 0;

        savedFrames.slice(-30).forEach((f) => {
          this.charts.pushSample(f.rssi, f.snr, f.timestamp);
        });
        this.charts.setCounts(this.packetIndex, this.crcErrorsCount);
        this.tables.renderFrames(savedFrames, (k, r) => this.i18n.t(k, r));
      }

      const savedTrackers = this.storage.getJson(STORAGE_KEYS.trackers, {});
      if (Object.keys(savedTrackers).length > 0) {
        this.activeTrackers = savedTrackers;
        this.tables.renderTrackers(this.activeTrackers, (k, r) => this.i18n.t(k, r));
      }

      const savedWaspData = this.storage.getJson(STORAGE_KEYS.waspData, {});
      const savedActiveWasp = this.storage.getString(STORAGE_KEYS.activeWasp, '');
      if (Object.keys(savedWaspData).length > 0) {
        this.waspTrackersData = savedWaspData;
        this.activeWaspTrackerName = savedActiveWasp;
        this.waspCockpit.syncSelector(
          this.waspTrackersData,
          this.activeWaspTrackerName,
          this.i18n.t('wasp_waiting_tracker')
        );
        if (this.activeWaspTrackerName) {
          this.waspCockpit.render(this.waspTrackersData[this.activeWaspTrackerName], this.i18n.getLang());
        }
      }
      this.updateStatusBar();
    } catch (err) {
      console.error('Session restore failed:', err);
    }
  }

  /**
   * @private
   */
  onPacketReceived(decoded) {
    const { ssidType, ssidNum, apid, trackerName, missionTypeLabelKey } = decoded.header;
    const { rssi, snr, timestamp: epoch } = decoded.metrics;
    const payload = decoded.payload;
    const payloadSize = payload.length;

    this.packetIndex++;
    const timestamp = epoch > 100000000
      ? new Date(epoch * 1000).toLocaleTimeString()
      : new Date().toLocaleTimeString();
    const crcHex = `0x${decoded.crc.received.toString(16).toUpperCase().padStart(4, '0')}`;
    const payloadHex = bytesToHex(payload);

    const frameObj = {
      index: this.packetIndex,
      timestamp,
      tracker: trackerName,
      apid,
      size: payloadSize,
      payload: payloadHex,
      rssi,
      snr,
      crcHex
    };

    this.allReceivedFrames.push(frameObj);
    if (this.allReceivedFrames.length > 5000) this.allReceivedFrames.shift();
    this.storage.saveFrame(frameObj);

    this.charts.setCounts(this.packetIndex, this.crcErrorsCount);
    this.charts.pushSample(rssi, snr, timestamp);
    this.tables.prependFrame(frameObj, (k, r) => this.i18n.t(k, r));

    const isNew = !this.activeTrackers[trackerName];
    if (isNew) {
      this.activeTrackers[trackerName] = {
        name: trackerName,
        typeLabelKey: missionTypeLabelKey,
        lastApid: apid,
        packetCount: 0,
        lastSeen: Date.now(),
        lastPayloadHex: payloadHex,
        lastRssi: rssi,
        lastSnr: snr,
        isLost: false
      };
      this.speak(this.i18n.t('voice_new_tracker', { name: trackerName.split('').join(' ') }));
    } else if (this.activeTrackers[trackerName].isLost) {
      this.activeTrackers[trackerName].isLost = false;
      this.speak(this.i18n.t('voice_tracker_back', { name: trackerName.split('').join(' ') }));
    }

    Object.assign(this.activeTrackers[trackerName], {
      lastApid: apid,
      packetCount: this.activeTrackers[trackerName].packetCount + 1,
      lastSeen: Date.now(),
      lastPayloadHex: payloadHex,
      lastRssi: rssi,
      lastSnr: snr
    });
    this.storage.setJson(STORAGE_KEYS.trackers, this.activeTrackers);

    // Strict WASP decoding: enabled by user AND APID === 63
    if (this.waspCockpit.isEnabled() && apid === 63) {
      this.processWaspPacket(trackerName, ssidNum, ssidType, apid, payload, rssi, snr);
    }

    this.tables.renderTrackers(this.activeTrackers, (k, r) => this.i18n.t(k, r));
    this.updateStatusBar();
  }

  /**
   * @private
   */
  processWaspPacket(trackerName, ssidNum, ssidType, apid, payload, rssi, snr) {
    let errorType = null;
    let decodeError = '';
    let waspData = null;

    if (payload.length !== 29) {
      errorType = 'size_invalid';
    } else {
      try {
        waspData = decodeWaspPayload(payload, { strictValidation: true });
      } catch (err) {
        errorType = 'decode_failed';
        decodeError = err.message;
      }
    }

    const isNewWasp = !this.waspTrackersData[trackerName];
    if (isNewWasp) {
      this.waspCockpit.enforceCapacity(
        this.waspTrackersData,
        this.activeTrackers,
        this.activeWaspTrackerName,
        this.map
      );
    }

    this.waspTrackersData[trackerName] = errorType
      ? {
          id: ssidNum,
          apid,
          type: ssidType,
          errorType,
          decodeError,
          invalidSize: payload.length,
          rssi,
          snr
        }
      : {
          id: ssidNum,
          apid,
          type: ssidType,
          ...waspData,
          rssi,
          snr
        };

    this.storage.setJson(STORAGE_KEYS.waspData, this.waspTrackersData);

    if (isNewWasp) {
      if (!this.activeWaspTrackerName) {
        this.activeWaspTrackerName = trackerName;
        this.storage.setString(STORAGE_KEYS.activeWasp, trackerName);
      }
      this.waspCockpit.syncSelector(
        this.waspTrackersData,
        this.activeWaspTrackerName,
        this.i18n.t('wasp_waiting_tracker')
      );
    }

    if (!errorType && waspData.lat !== 0 && waspData.lon !== 0) {
      this.map.updateTrackerPosition(
        trackerName,
        { ...waspData, apid },
        { activeTrackerName: this.activeWaspTrackerName, lang: this.i18n.getLang() }
      );
    }

    if (trackerName === this.activeWaspTrackerName) {
      this.waspCockpit.render(this.waspTrackersData[trackerName], this.i18n.getLang());
    }
  }

  /**
   * @private
   */
  onLineReceived(line) {
    if (this.sdLogs.handleLine(line)) return;
    this.terminal.log(line, 'cmd-out');
    this.parseAtResponse(line);
  }

  /**
   * @private
   */
  parseAtResponse(line) {
    if (line.startsWith('+FREQ:')) {
      const val = parseFloat(line.split(':')[1]);
      if (this.dom.inputFreq && !Number.isNaN(val)) this.dom.inputFreq.value = val.toFixed(3);
    } else if (line.startsWith('+SF:')) {
      const val = parseInt(line.split(':')[1], 10);
      if (this.dom.selectSf && !Number.isNaN(val)) this.dom.selectSf.value = String(val);
    } else if (line.startsWith('+BW:')) {
      const val = parseFloat(line.split(':')[1]);
      if (this.dom.selectBw && !Number.isNaN(val)) this.dom.selectBw.value = String(val);
    } else if (line.startsWith('+PWR:')) {
      const val = parseInt(line.split(':')[1], 10);
      if (this.dom.selectTxPower && !Number.isNaN(val)) this.dom.selectTxPower.value = String(val);
    } else if (line.startsWith('+CRC:')) {
      const raw = line.split(':')[1]?.trim() || '';
      if (this.dom.selectCrc && raw) {
        if (raw.startsWith('0')) this.dom.selectCrc.value = '0';
        else if (raw === '1,1') this.dom.selectCrc.value = '1,1';
        else this.dom.selectCrc.value = '1,0';
      }
    } else if (line.startsWith('+TX:')) {
      const val = parseInt(line.split(':')[1], 10);
      if (!Number.isNaN(val)) {
        this.telecommand.setTxCount(val);
        this.updateStatusBar();
      }
    }
  }

  /**
   * @private
   */
  onLanguageChanged() {
    this.updateThemeButton();
    this.updateConnectionUI(this.serial.isConnected, this.currentPortName);
    this.tables.renderFrames(this.allReceivedFrames, (k, r) => this.i18n.t(k, r));
    this.tables.renderTrackers(this.activeTrackers, (k, r) => this.i18n.t(k, r));
    this.terminal.renderHelperCommands(AT_COMMANDS_HELP, (k) => this.i18n.t(k));
    this.telecommand.refreshPreview();
    this.updateFlashTexts();
    this.updateStatusBar();
    if (this.activeWaspTrackerName && this.waspTrackersData[this.activeWaspTrackerName]) {
      this.waspCockpit.render(this.waspTrackersData[this.activeWaspTrackerName], this.i18n.getLang());
    }
  }

  /**
   * @private
   */
  updateConnectionUI(connected, portName = '') {
    this.currentPortName = portName;

    if (this.dom.connBadge) {
      this.dom.connBadge.textContent = connected
        ? this.i18n.t('badge_connected')
        : this.i18n.t('badge_disconnected');
      this.dom.connBadge.className = connected ? 'status-pill status-pill--ok' : 'status-pill status-pill--off';
    }
    if (this.dom.lblPortName) {
      this.dom.lblPortName.textContent = connected
        ? `${this.i18n.t('conn_port_prefix')}${portName}`
        : this.i18n.t('conn_no_device');
    }

    this.setDisabled(this.dom.btnConnect, connected);
    this.setDisabled(this.dom.btnDisconnect, !connected);
    this.setDisabled(this.dom.selectBaudrate, connected);

    const configDisabled = !connected;
    [
      this.dom.inputFreq,
      this.dom.selectSf,
      this.dom.selectBw,
      this.dom.selectTxPower,
      this.dom.selectCrc,
      this.dom.btnReadCfg,
      this.dom.btnWriteCfg,
      this.dom.btnSaveCfg,
      this.dom.btnResetCfg,
      this.dom.btnListSd
    ].forEach((el) => this.setDisabled(el, configDisabled));

    this.terminal.setEnabled(connected);
    this.telecommand.setEnabled(connected);
    this.updateStatusBar();
  }

  /**
   * Updates the NECTAR-MC style bottom status bar.
   * @private
   */
  updateStatusBar() {
    if (this.dom.statusBarLink) {
      const state = this.serial.isConnected
        ? `${this.i18n.t('badge_connected')} · ${this.currentPortName}`
        : this.i18n.t('badge_disconnected');
      this.dom.statusBarLink.textContent = state;
    }
    if (this.dom.statusBarMeta) {
      const fmt = this.dom.selectFwVersion?.value === '1.3.1' ? 'v1.3.1' : 'GS-Flag';
      const tx = this.telecommand ? this.telecommand.txCount : 0;
      this.dom.statusBarMeta.textContent = `FW v1.6.2 · ${fmt} · RX ${this.packetIndex} · TX ${tx}`;
    }
  }

  /**
   * @private
   */
  updateFlashTexts() {
    const fwVersion = this.dom.selectFlashFwVersion?.value || 'latest';
    const verStr = fwVersion === 'v1.3.1' ? 'v1.3.1' : 'v1.6.2';
    const lang = this.i18n.getLang();

    const descEl = document.querySelector('[data-i18n="flash_desc"]');
    if (descEl) {
      descEl.innerHTML = lang === 'fr'
        ? `Flashez le firmware <strong>${verStr}</strong> directement par USB depuis le navigateur.`
        : `Flash firmware <strong>${verStr}</strong> directly over USB from your browser.`;
    }
    if (this.dom.btnFlash) {
      this.dom.btnFlash.textContent = lang === 'fr'
        ? `Flasher la carte (${verStr})`
        : `Flash board (${verStr})`;
    }
  }

  /**
   * @private
   */
  setFlasherControlsDisabled(disabled) {
    this.setDisabled(this.dom.btnFlash, disabled);
    this.setDisabled(this.dom.selectBand, disabled);
    this.setDisabled(this.dom.selectFlashFwVersion, disabled);
  }

  /**
   * @private
   */
  tickThroughput() {
    this.charts.updateThroughput(this.bytesCountThisSecond, this.i18n.getLang());
    this.bytesCountThisSecond = 0;
  }

  /**
   * @private
   */
  checkTrackersTimeout() {
    const now = Date.now();
    let changed = false;

    Object.values(this.activeTrackers).forEach((tracker) => {
      if (!tracker.isLost && now - tracker.lastSeen > 15000) {
        tracker.isLost = true;
        changed = true;
        this.speak(this.i18n.t('voice_tracker_lost', { name: tracker.name.split('').join(' ') }));
      }
    });

    if (changed) {
      this.tables.renderTrackers(this.activeTrackers, (k, r) => this.i18n.t(k, r));
      this.storage.setJson(STORAGE_KEYS.trackers, this.activeTrackers);
    }
  }

  /**
   * @private
   */
  speak(text) {
    if (!this.dom.chkVoiceAlerts?.checked || !('speechSynthesis' in window)) return;
    const utterance = new SpeechSynthesisUtterance(text);
    utterance.lang = this.i18n.getLang() === 'fr' ? 'fr-FR' : 'en-US';
    window.speechSynthesis.speak(utterance);
  }

  /**
   * @private
   */
  setDisabled(el, disabled) {
    if (el) el.disabled = disabled;
  }
}

document.addEventListener('DOMContentLoaded', () => {
  const app = new NectarRxApp();
  app.init();
});
