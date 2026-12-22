/**
 * @file TelemetryTableView.js
 * @brief Renders live NectarMC frame rows, active tracker statuses, and CSV export.
 */

export class TelemetryTableView {
  constructor() {
    this.telemetryBody = document.querySelector('#table-telemetry tbody');
    this.rowEmptyTelemetry = document.getElementById('row-empty');
    this.trackersBody = document.querySelector('#table-trackers tbody');
    this.rowEmptyTrackers = document.getElementById('row-empty-trackers');
  }

  /**
   * Renders up to the last 50 received frames (most recent first).
   * @param {Array<Object>} frames
   * @param {Function} translateFn
   */
  renderFrames(frames, translateFn) {
    if (!this.telemetryBody) return;

    if (!frames || frames.length === 0) {
      this.telemetryBody.innerHTML = '';
      if (this.rowEmptyTelemetry) {
        this.rowEmptyTelemetry.classList.remove('hidden');
        this.telemetryBody.appendChild(this.rowEmptyTelemetry);
      }
      return;
    }

    if (this.rowEmptyTelemetry) {
      this.rowEmptyTelemetry.classList.add('hidden');
    }

    this.telemetryBody.innerHTML = '';
    const visibleFrames = frames.slice(-50).reverse();
    visibleFrames.forEach((frame) => {
      this.telemetryBody.appendChild(this.createFrameRow(frame, translateFn));
    });
  }

  /**
   * Prepends a single newly received frame row and caps the DOM at 50 rows.
   * @param {Object} frame
   * @param {Function} translateFn
   */
  prependFrame(frame, translateFn) {
    if (!this.telemetryBody) return;
    if (this.rowEmptyTelemetry) {
      this.rowEmptyTelemetry.classList.add('hidden');
      if (this.rowEmptyTelemetry.parentNode === this.telemetryBody) {
        this.rowEmptyTelemetry.remove();
      }
    }

    this.telemetryBody.prepend(this.createFrameRow(frame, translateFn));
    while (this.telemetryBody.children.length > 50) {
      this.telemetryBody.lastElementChild.remove();
    }
  }

  /**
   * Updates the active trackers table cleanly per tracker row.
   * @param {Object<string, Object>} activeTrackers
   * @param {Function} translateFn
   */
  renderTrackers(activeTrackers, translateFn) {
    if (!this.trackersBody) return;
    const keys = Object.keys(activeTrackers);

    if (keys.length === 0) {
      this.trackersBody.innerHTML = '';
      if (this.rowEmptyTrackers) {
        this.rowEmptyTrackers.classList.remove('hidden');
        this.trackersBody.appendChild(this.rowEmptyTrackers);
      }
      return;
    }

    if (this.rowEmptyTrackers) {
      this.rowEmptyTrackers.classList.add('hidden');
      if (this.rowEmptyTrackers.parentNode === this.trackersBody) {
        this.rowEmptyTrackers.remove();
      }
    }

    keys.forEach((key) => {
      const tracker = activeTrackers[key];
      const rowId = `tracker-row-${tracker.name}`;
      let tr = document.getElementById(rowId);
      if (!tr) {
        tr = document.createElement('tr');
        tr.id = rowId;
        this.trackersBody.appendChild(tr);
      }
      tr.className = 'tracker-row';
      tr.innerHTML = '';

      const tdName = this.createCell('tracker-cell');
      const codeName = document.createElement('span');
      codeName.className = 'code-id';
      codeName.textContent = tracker.name;
      tdName.appendChild(codeName);

      const tdType = this.createCell('tracker-cell', translateFn(tracker.typeLabelKey));
      const tdApid = this.createCell('tracker-cell cell-mono', String(tracker.lastApid));
      const tdCount = this.createCell('tracker-cell cell-mono cell-strong', String(tracker.packetCount));
      const tdLast = this.createCell('tracker-cell cell-mono', new Date(tracker.lastSeen).toLocaleTimeString());

      const tdStatus = this.createCell('tracker-cell');
      const statusEl = document.createElement('span');
      statusEl.className = tracker.isLost ? 'inline-status inline-status--off' : 'inline-status inline-status--ok';
      statusEl.textContent = tracker.isLost ? translateFn('status_lost') : translateFn('status_active');
      tdStatus.appendChild(statusEl);

      const tdSignal = this.createCell(
        'tracker-cell cell-mono',
        `${tracker.lastRssi} dBm / ${tracker.lastSnr} dB`
      );

      tr.append(tdName, tdType, tdApid, tdCount, tdLast, tdStatus, tdSignal);
    });
  }

  /**
   * Exports all stored frames to a downloadable CSV file.
   * @param {Array<Object>} frames
   * @param {Function} translateFn
   */
  exportCsv(frames, translateFn) {
    if (!frames || frames.length === 0) {
      alert(translateFn('alert_no_frames_export'));
      return;
    }

    const csvRows = ['Index,Horodatage,Tracker,APID,Taille(octets),RSSI(dBm),SNR(dB),ChargeUtileHex'];
    frames.forEach((f) => {
      csvRows.push(`${f.index},${f.timestamp},${f.tracker},${f.apid},${f.size},${f.rssi},${f.snr},${f.payload}`);
    });

    const blob = new Blob([csvRows.join('\n')], { type: 'text/csv;charset=utf-8;' });
    const url = URL.createObjectURL(blob);
    const link = document.createElement('a');
    const dateStr = new Date().toISOString().slice(0, 10);
    const timeStr = new Date().toTimeString().slice(0, 8).replace(/:/g, '-');

    link.setAttribute('href', url);
    link.setAttribute('download', `nectar_telemetry_${dateStr}_${timeStr}.csv`);
    document.body.appendChild(link);
    link.click();
    document.body.removeChild(link);
    URL.revokeObjectURL(url);
  }

  /**
   * @private
   */
  createFrameRow(frame, translateFn) {
    const tr = document.createElement('tr');

    const tdIndex = this.createCell('cell-mono', String(frame.index));
    const tdTime = this.createCell('cell-mono', frame.timestamp);

    const tdTracker = document.createElement('td');
    const codeSpan = document.createElement('span');
    codeSpan.className = 'code-id';
    codeSpan.textContent = frame.tracker;
    tdTracker.appendChild(codeSpan);

    const tdApid = this.createCell('cell-mono', String(frame.apid));
    const tdSize = this.createCell('cell-mono', `${frame.size} ${translateFn('unit_bytes')}`);
    const tdRssi = this.createCell('cell-mono', `${frame.rssi} dBm`);
    const tdSnr = this.createCell('cell-mono', `${frame.snr} dB`);

    const tdCrc = document.createElement('td');
    const crcSpan = document.createElement('span');
    crcSpan.className = 'cell-crc-ok';
    crcSpan.textContent = frame.crcHex;
    tdCrc.appendChild(crcSpan);

    const tdPayload = this.createCell('cell-payload', frame.payload);
    tdPayload.title = frame.payload;

    tr.append(tdIndex, tdTime, tdTracker, tdApid, tdSize, tdRssi, tdSnr, tdCrc, tdPayload);
    return tr;
  }

  /**
   * @private
   */
  createCell(className, text = '') {
    const td = document.createElement('td');
    if (className) td.className = className;
    if (text) td.textContent = text;
    return td;
  }
}
