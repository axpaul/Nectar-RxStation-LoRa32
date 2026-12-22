/**
 * @file SignalChartsView.js
 * @brief Manages RX link quality metrics, throughput display, and SVG RSSI/SNR trend charts.
 */

export class SignalChartsView {
  /**
   * @param {Object} [options]
   * @param {number} [options.maxPoints=30]
   */
  constructor({ maxPoints = 30 } = {}) {
    this.maxPoints = maxPoints;
    this.rssiHistory = [];
    this.snrHistory = [];

    this.statRssi = document.getElementById('stat-rssi');
    this.statSnr = document.getElementById('stat-snr');
    this.statCount = document.getElementById('stat-count');
    this.statCrcErrors = document.getElementById('stat-crc-errors');
    this.lblThroughput = document.getElementById('lbl-throughput');
    this.lblRssiTime = document.getElementById('chart-rssi-time');
    this.lblSnrTime = document.getElementById('chart-snr-time');
  }

  /**
   * Resets all signal histories and DOM counters.
   */
  reset() {
    this.rssiHistory = [];
    this.snrHistory = [];
    if (this.statRssi) this.statRssi.textContent = '--';
    if (this.statSnr) this.statSnr.textContent = '--';
    if (this.statCount) this.statCount.textContent = '0';
    if (this.statCrcErrors) this.statCrcErrors.textContent = '0';
    this.drawCharts();
  }

  /**
   * Updates RSSI/SNR live counters and appends a sample to the SVG trend charts.
   * @param {number} rssi
   * @param {number} snr
   * @param {string} timestamp
   */
  pushSample(rssi, snr, timestamp) {
    if (this.statRssi) this.statRssi.textContent = `${rssi} dBm`;
    if (this.statSnr) this.statSnr.textContent = `${snr} dB`;

    this.rssiHistory.push({ value: rssi, time: timestamp });
    if (this.rssiHistory.length > this.maxPoints) this.rssiHistory.shift();

    this.snrHistory.push({ value: snr, time: timestamp });
    if (this.snrHistory.length > this.maxPoints) this.snrHistory.shift();

    this.drawCharts();
  }

  /**
   * Updates packet and CRC error counters.
   * @param {number} packetCount
   * @param {number} crcErrors
   */
  setCounts(packetCount, crcErrors) {
    if (this.statCount) this.statCount.textContent = String(packetCount);
    if (this.statCrcErrors) this.statCrcErrors.textContent = String(crcErrors);
  }

  /**
   * Formats and renders the serial throughput pill at 1 Hz.
   * @param {number} bytesPerSecond
   * @param {string} lang
   */
  updateThroughput(bytesPerSecond, lang = 'fr') {
    if (!this.lblThroughput) return;
    if (bytesPerSecond < 1000) {
      const unit = lang === 'fr' ? 'o/s' : 'B/s';
      this.lblThroughput.textContent = `${bytesPerSecond} ${unit}`;
    } else {
      const kbps = (bytesPerSecond * 8) / 1000.0;
      this.lblThroughput.textContent = `${kbps.toFixed(1)} kbps`;
    }
  }

  /**
   * Redraws both RSSI and SNR SVG trend lines and timestamps.
   */
  drawCharts() {
    this.drawSingleChart('rssi-chart-line', 'rssi-chart-fill', this.rssiHistory, -120, 0);
    this.drawSingleChart('snr-chart-line', 'snr-chart-fill', this.snrHistory, -20, 20);
    this.updateTimeRange(this.lblRssiTime, this.rssiHistory);
    this.updateTimeRange(this.lblSnrTime, this.snrHistory);
  }

  /**
   * @private
   */
  updateTimeRange(el, history) {
    if (!el) return;
    if (history.length === 0) {
      el.textContent = '--:--:--';
      return;
    }
    el.textContent = history.length === 1
      ? history[0].time
      : `${history[0].time} → ${history[history.length - 1].time}`;
  }

  /**
   * @private
   */
  drawSingleChart(lineId, fillId, history, minVal, maxVal) {
    const chartLine = document.getElementById(lineId);
    const chartFill = document.getElementById(fillId);
    if (!chartLine || !chartFill) return;

    const padX = 2;
    const padTop = 8;
    const padBottom = 8;
    const width = 400 - padX * 2;
    const plotHeight = 120 - padTop - padBottom;
    const baseline = 120 - padBottom;
    const count = history.length;

    if (count === 0) {
      chartLine.setAttribute('d', '');
      chartFill.setAttribute('d', `M ${padX} ${baseline} L ${padX + width} ${baseline} Z`);
      return;
    }

    let dLine = '';
    let dFill = `M ${padX} ${baseline}`;

    for (let i = 0; i < count; i++) {
      const clamped = Math.max(minVal, Math.min(maxVal, history[i].value));
      const ratio = (clamped - minVal) / (maxVal - minVal);
      const x = padX + (i / (this.maxPoints - 1)) * width;
      const y = baseline - ratio * plotHeight;
      dLine += i === 0 ? `M ${x.toFixed(1)} ${y.toFixed(1)}` : ` L ${x.toFixed(1)} ${y.toFixed(1)}`;
      dFill += ` L ${x.toFixed(1)} ${y.toFixed(1)}`;
    }

    const lastX = padX + ((count - 1) / (this.maxPoints - 1)) * width;
    dFill += ` L ${lastX.toFixed(1)} ${baseline} Z`;

    chartLine.setAttribute('d', dLine);
    chartFill.setAttribute('d', dFill);
  }
}
