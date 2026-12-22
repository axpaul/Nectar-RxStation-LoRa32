/**
 * @file WaspCockpitView.js
 * @brief Manages the Decrypted WASP Telemetry cockpit, tracker selector, and alert banner.
 */

export class WaspCockpitView {
  constructor() {
    this.section = document.getElementById('wasp-section');
    this.chkWaspDecoding = document.getElementById('chk-wasp-decoding');
    this.selectTracker = document.getElementById('select-wasp-tracker');
    this.btnRecenter = document.getElementById('btn-recenter-wasp');
    this.banner = document.getElementById('wasp-warning-banner');
    this.bannerText = document.getElementById('wasp-warning-text');

    this.fields = {
      alt: document.getElementById('wasp-alt'),
      spd: document.getElementById('wasp-spd'),
      cog: document.getElementById('wasp-cog'),
      lat: document.getElementById('wasp-lat'),
      lon: document.getElementById('wasp-lon'),
      sats: document.getElementById('wasp-sats'),
      temp: document.getElementById('wasp-temp'),
      vbat: document.getElementById('wasp-vbat'),
      signal: document.getElementById('wasp-signal')
    };
  }

  /**
   * Returns true if WASP decoding is enabled by the user.
   * @returns {boolean}
   */
  isEnabled() {
    return Boolean(this.chkWaspDecoding?.checked);
  }

  /**
   * Shows or hides the WASP telemetry + map section.
   * @param {boolean} visible
   */
  setVisible(visible) {
    if (!this.section) return;
    this.section.classList.toggle('hidden', !visible);
  }

  /**
   * Enforces the 10-tracker cap in WASP telemetry memory, evicting the oldest inactive tracker.
   * @param {Object<string, Object>} waspTrackersData
   * @param {Object<string, Object>} activeTrackers
   * @param {string} activeWaspTrackerName
   * @param {import('../core/MapView.js').MapView|null} mapView
   */
  enforceCapacity(waspTrackersData, activeTrackers, activeWaspTrackerName, mapView) {
    if (Object.keys(waspTrackersData).length < 10) return;

    let oldestName = '';
    let oldestTime = Infinity;
    Object.keys(waspTrackersData).forEach((name) => {
      const lastSeen = activeTrackers[name]?.lastSeen ?? 0;
      if (lastSeen < oldestTime && name !== activeWaspTrackerName) {
        oldestTime = lastSeen;
        oldestName = name;
      }
    });

    if (!oldestName) return;
    mapView?.removeTracker(oldestName);
    delete waspTrackersData[oldestName];

    if (this.selectTracker) {
      const opt = Array.from(this.selectTracker.options).find((o) => o.value === oldestName);
      if (opt) this.selectTracker.removeChild(opt);
    }
  }

  /**
   * Rebuilds the WASP tracker dropdown options cleanly.
   * @param {Object<string, Object>} waspTrackersData
   * @param {string} activeTrackerName
   * @param {string} waitingText
   */
  syncSelector(waspTrackersData, activeTrackerName, waitingText = 'Attente émetteur…') {
    if (!this.selectTracker) return;
    const names = Object.keys(waspTrackersData);

    if (names.length === 0) {
      this.selectTracker.innerHTML = '';
      const placeholder = document.createElement('option');
      placeholder.value = '';
      placeholder.disabled = true;
      placeholder.selected = true;
      placeholder.setAttribute('data-i18n', 'wasp_waiting_tracker');
      placeholder.textContent = waitingText;
      this.selectTracker.appendChild(placeholder);
      return;
    }

    this.selectTracker.innerHTML = '';
    names.forEach((name) => {
      const opt = document.createElement('option');
      opt.value = name;
      opt.textContent = `${name} (APID: ${waspTrackersData[name].apid})`;
      this.selectTracker.appendChild(opt);
    });

    if (activeTrackerName && waspTrackersData[activeTrackerName]) {
      this.selectTracker.value = activeTrackerName;
    }
  }

  /**
   * Renders either the decoded WASP telemetry values or the inline error banner.
   * @param {Object|null} data
   * @param {string} lang
   */
  render(data, lang = 'fr') {
    if (!data) {
      this.banner?.classList.add('hidden');
      Object.values(this.fields).forEach((el) => {
        if (el) el.textContent = '--';
      });
      return;
    }

    if (data.errorType) {
      if (this.banner && this.bannerText) {
        this.banner.classList.remove('hidden');
        if (data.errorType === 'apid_invalid') {
          this.bannerText.textContent = lang === 'fr'
            ? `APID 63 requis pour le décodage WASP (actuel : APID ${data.apid})`
            : `APID 63 required for WASP decoding (current: APID ${data.apid})`;
        } else if (data.errorType === 'size_invalid') {
          this.bannerText.textContent = lang === 'fr'
            ? `Taille de trame incorrecte (${data.invalidSize} octets au lieu de 29)`
            : `Incorrect frame size (${data.invalidSize} bytes instead of 29)`;
        } else {
          this.bannerText.textContent = lang === 'fr'
            ? `Échec décodage : ${data.decodeError}`
            : `Decode failed: ${data.decodeError}`;
        }
      }

      if (this.fields.alt) this.fields.alt.textContent = '--';
      if (this.fields.spd) this.fields.spd.textContent = '--';
      if (this.fields.cog) this.fields.cog.textContent = '--';
      if (this.fields.lat) this.fields.lat.textContent = '--';
      if (this.fields.lon) this.fields.lon.textContent = '--';
      if (this.fields.sats) {
        this.fields.sats.textContent = '--';
        this.fields.sats.classList.remove('stat-val--ok', 'stat-val--err');
      }
      if (this.fields.temp) this.fields.temp.textContent = '--';
      if (this.fields.vbat) this.fields.vbat.textContent = '--';
      if (this.fields.signal) this.fields.signal.textContent = `${data.rssi} / ${data.snr}`;
      return;
    }

    this.banner?.classList.add('hidden');
    if (this.fields.alt) this.fields.alt.textContent = `${data.alt.toFixed(1)} m`;
    if (this.fields.spd) this.fields.spd.textContent = `${data.spd.toFixed(1)} km/h`;
    if (this.fields.cog) this.fields.cog.textContent = `${data.cog.toFixed(1)}°`;
    if (this.fields.lat) this.fields.lat.textContent = data.lat.toFixed(5);
    if (this.fields.lon) this.fields.lon.textContent = data.lon.toFixed(5);
    if (this.fields.sats) {
      const fixLabel = data.gpsFix ? 'Fix' : (lang === 'fr' ? 'Sans fix' : 'No fix');
      this.fields.sats.textContent = `${data.numSats} (${fixLabel})`;
      this.fields.sats.classList.toggle('stat-val--ok', Boolean(data.gpsFix));
      this.fields.sats.classList.toggle('stat-val--err', !data.gpsFix);
    }
    if (this.fields.temp) this.fields.temp.textContent = `${data.temp.toFixed(2)} °C`;
    if (this.fields.vbat) this.fields.vbat.textContent = `${data.vbat.toFixed(2)} V`;
    if (this.fields.signal) this.fields.signal.textContent = `${data.rssi} / ${data.snr}`;
  }
}
