/**
 * @file SdLogsManager.js
 * @brief Handles AT+LIST and AT+DUMP SD card log transfer protocol.
 */

export class SdLogsManager {
  /**
   * @param {Object} options
   * @param {Function} options.sendCommand
   * @param {Function} options.onLog
   * @param {Function} options.translate
   */
  constructor({ sendCommand, onLog, translate }) {
    this.sendCommand = sendCommand;
    this.onLog = onLog;
    this.translate = translate;

    this.isDownloading = false;
    this.filename = '';
    this.expectedSize = 0;
    this.buffer = [];
    this.linesCount = 0;
  }

  /**
   * Processes incoming serial lines related to SD card file dumping.
   * @param {string} line
   * @returns {boolean} True if the line was consumed by an active SD dump.
   */
  handleLine(line) {
    if (line === '+DUMP: START') {
      this.isDownloading = true;
      this.buffer = [];
      this.linesCount = 0;
      return true;
    }

    if (line === '+DUMP: END') {
      this.isDownloading = false;
      this.finishDownload();
      return true;
    }

    if (this.isDownloading) {
      this.buffer.push(line);
      this.linesCount++;
      const approxBytes = this.linesCount * 60;
      let percent = Math.min(99, Math.round((approxBytes / Math.max(1, this.expectedSize)) * 100));
      if (Number.isNaN(percent) || percent < 0) percent = 50;
      this.updateProgress(percent);
      return true;
    }

    if (line.startsWith('+LIST:')) {
      const parts = line.split(':')[1]?.split(',') || [];
      if (parts.length === 2) {
        const name = parts[0].trim();
        const size = parseInt(parts[1].trim(), 10);
        this.addFileToTable(name, size);
      }
    }

    return false;
  }

  /**
   * Requests SD file listing from the ground station.
   */
  requestList() {
    const tableBody = document.querySelector('#table-sd-files tbody');
    if (tableBody) {
      tableBody.innerHTML = '';
      const rowEmpty = document.createElement('tr');
      rowEmpty.id = 'row-empty-sd-files';
      const td = document.createElement('td');
      td.colSpan = 3;
      td.className = 'text-center text-secondary cell-empty';
      td.textContent = this.translate('sd_files_empty');
      rowEmpty.appendChild(td);
      tableBody.appendChild(rowEmpty);
    }
    this.sendCommand('AT+LIST');
  }

  /**
   * @private
   */
  startDownload(filename, size) {
    this.filename = filename;
    this.expectedSize = size;
    this.buffer = [];
    this.linesCount = 0;

    this.onLog(this.translate('log_sd_download_start', { file: filename }), 'sys-out');
    this.sendCommand(`AT+DUMP=${filename}`);
  }

  /**
   * @private
   */
  finishDownload() {
    this.updateProgress(100);
    this.onLog(
      this.translate('log_sd_download_success', { file: this.filename, lines: this.linesCount }),
      'sys-out'
    );

    const blob = new Blob([this.buffer.join('\n')], { type: 'text/csv;charset=utf-8;' });
    const url = URL.createObjectURL(blob);
    const link = document.createElement('a');
    link.setAttribute('href', url);
    link.setAttribute('download', this.filename.replace(/\//g, '_'));
    document.body.appendChild(link);
    link.click();
    document.body.removeChild(link);
    URL.revokeObjectURL(url);

    setTimeout(() => {
      const progressContainer = document.getElementById('sd-progress-container');
      if (progressContainer) progressContainer.classList.add('hidden');
    }, 2000);
  }

  /**
   * @private
   */
  updateProgress(percent) {
    const progressContainer = document.getElementById('sd-progress-container');
    const progressBar = document.getElementById('sd-progress-bar');
    const percentText = document.getElementById('lbl-sd-progress-percent');

    if (progressContainer) progressContainer.classList.remove('hidden');
    if (progressBar) progressBar.style.width = `${percent}%`;
    if (percentText) percentText.textContent = `${percent}%`;
  }

  /**
   * @private
   */
  addFileToTable(filename, size) {
    const tableBody = document.querySelector('#table-sd-files tbody');
    if (!tableBody) return;

    const rowEmpty = document.getElementById('row-empty-sd-files');
    if (rowEmpty) rowEmpty.classList.add('hidden');

    const rowId = `sd-file-row-${filename.replace(/[/.]/g, '_')}`;
    if (document.getElementById(rowId)) return;

    const row = document.createElement('tr');
    row.id = rowId;
    row.className = 'sd-file-row';

    const tdName = document.createElement('td');
    tdName.className = 'sd-file-cell cell-mono';
    tdName.textContent = filename;

    const tdSize = document.createElement('td');
    tdSize.className = 'sd-file-cell cell-mono';
    tdSize.textContent = `${(size / 1024).toFixed(2)} KB`;

    const tdAction = document.createElement('td');
    tdAction.className = 'sd-file-cell';
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = 'btn btn-primary btn-sm';
    btn.textContent = this.translate('sd_download_btn');
    btn.addEventListener('click', () => this.startDownload(filename, size));
    tdAction.appendChild(btn);

    row.append(tdName, tdSize, tdAction);
    tableBody.appendChild(row);
  }
}
