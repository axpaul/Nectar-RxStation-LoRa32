/**
 * @file TelecommandView.js
 * @brief NECTAR-TC-1 telecommand composer and raw AT+SEND hex transmitter UI.
 */

import { bytesToHex, encodeNectarTcFrame, hexToBytes } from '../core/FrameDecoder.js';

export class TelecommandView {
  /**
   * @param {Object} options
   * @param {Function} options.onSend Callback receiving `(atCommand, meta)`.
   * @param {Function} options.translate Translation function `(key, replacements)`.
   */
  constructor({ onSend, translate }) {
    this.onSend = onSend;
    this.translate = translate;

    this.mode = 'tc1'; // 'tc1' | 'raw'
    this.connected = false;
    this.txCount = 0;
    this.lastValidCommand = '';

    this.cacheDom();
    this.bindEvents();
    this.refreshPreview();
  }

  /**
   * @private
   */
  cacheDom() {
    this.btnModeTc1 = document.getElementById('btn-tc-mode-tc1');
    this.btnModeRaw = document.getElementById('btn-tc-mode-raw');
    this.panelTc1 = document.getElementById('tc-panel-tc1');
    this.panelRaw = document.getElementById('tc-panel-raw');

    this.selectSsidType = document.getElementById('tc-ssid-type');
    this.inputSsidNum = document.getElementById('tc-ssid-num');
    this.inputBoardAddr = document.getElementById('tc-board-addr');
    this.inputSeq = document.getElementById('tc-seq');
    this.inputCode = document.getElementById('tc-code');
    this.inputParams = document.getElementById('tc-params');
    this.chkAutoSeq = document.getElementById('tc-auto-seq');

    this.inputRawHex = document.getElementById('tc-raw-hex');

    this.previewCmd = document.getElementById('tc-preview-cmd');
    this.previewMeta = document.getElementById('tc-preview-meta');
    this.previewError = document.getElementById('tc-preview-error');
    this.lblTxCount = document.getElementById('tc-tx-count');

    this.btnSend = document.getElementById('btn-tc-send');
    this.btnCopy = document.getElementById('btn-tc-copy');
  }

  /**
   * @private
   */
  bindEvents() {
    this.btnModeTc1?.addEventListener('click', () => this.setMode('tc1'));
    this.btnModeRaw?.addEventListener('click', () => this.setMode('raw'));

    const watchInputs = [
      this.selectSsidType,
      this.inputSsidNum,
      this.inputBoardAddr,
      this.inputSeq,
      this.inputCode,
      this.inputParams,
      this.inputRawHex
    ];
    watchInputs.forEach((el) => {
      el?.addEventListener('input', () => this.refreshPreview());
      el?.addEventListener('change', () => this.refreshPreview());
    });

    this.btnSend?.addEventListener('click', () => this.handleSend());
    this.btnCopy?.addEventListener('click', () => this.handleCopy());
  }

  /**
   * Switches between structured NECTAR-TC-1 mode and raw HEX expert mode.
   * @param {'tc1'|'raw'} mode
   */
  setMode(mode) {
    this.mode = mode === 'raw' ? 'raw' : 'tc1';
    const isTc1 = this.mode === 'tc1';

    this.btnModeTc1?.classList.toggle('active', isTc1);
    this.btnModeTc1?.setAttribute('aria-pressed', String(isTc1));
    this.btnModeRaw?.classList.toggle('active', !isTc1);
    this.btnModeRaw?.setAttribute('aria-pressed', String(!isTc1));

    this.panelTc1?.classList.toggle('hidden', !isTc1);
    this.panelRaw?.classList.toggle('hidden', isTc1);

    this.refreshPreview();
  }

  /**
   * Enables or disables transmission depending on serial link state.
   * @param {boolean} connected
   */
  setEnabled(connected) {
    this.connected = Boolean(connected);
    this.updateSendButtonState();
  }

  /**
   * Updates the displayed TX frame counter.
   * @param {number} count
   */
  setTxCount(count) {
    this.txCount = Math.max(0, Number(count) || 0);
    if (this.lblTxCount) {
      this.lblTxCount.textContent = `${this.txCount} TX`;
    }
  }

  /**
   * Parses integer input supporting decimal or 0x-prefixed hex.
   * @private
   */
  parseIntField(raw) {
    const str = String(raw ?? '').trim();
    if (!str) return NaN;
    if (/^0x[0-9a-fA-F]+$/i.test(str)) return parseInt(str, 16);
    if (/^\d+$/.test(str)) return parseInt(str, 10);
    return NaN;
  }

  /**
   * Recomputes the frame preview and validation state.
   */
  refreshPreview() {
    this.lastValidCommand = '';

    try {
      if (this.mode === 'tc1') {
        const encoded = encodeNectarTcFrame({
          ssidType: this.parseIntField(this.selectSsidType?.value ?? '0'),
          ssidNum: this.parseIntField(this.inputSsidNum?.value ?? ''),
          boardAddress: this.parseIntField(this.inputBoardAddr?.value ?? ''),
          seq: this.parseIntField(this.inputSeq?.value ?? ''),
          code: this.parseIntField(this.inputCode?.value ?? ''),
          params: this.inputParams?.value ?? ''
        });

        this.lastValidCommand = encoded.atCommand;
        if (this.previewCmd) {
          this.previewCmd.textContent = encoded.atCommand;
        }
        if (this.previewMeta) {
          const crcHex = encoded.crc.toString(16).toUpperCase().padStart(4, '0');
          const idHex = encoded.idWord.toString(16).toUpperCase().padStart(4, '0');
          this.previewMeta.textContent =
            `${encoded.missionLabel} · ID 0x${idHex} · ${encoded.totalLength} ${this.translate('unit_bytes')} · CRC 0x${crcHex}`;
        }
        this.setError('');
      } else {
        const bytes = hexToBytes(this.inputRawHex?.value ?? '');
        if (bytes.length === 0) {
          throw new Error('empty_hex');
        }
        if (bytes.length > 255) {
          throw new Error('raw_too_long');
        }
        const hex = bytesToHex(bytes);
        this.lastValidCommand = `AT+SEND=${hex}`;
        if (this.previewCmd) {
          this.previewCmd.textContent = this.lastValidCommand;
        }
        if (this.previewMeta) {
          this.previewMeta.textContent =
            `${this.translate('tc_mode_raw')} · ${bytes.length} ${this.translate('unit_bytes')}`;
        }
        this.setError('');
      }
    } catch (err) {
      if (this.previewCmd) {
        this.previewCmd.textContent = 'AT+SEND=--';
      }
      if (this.previewMeta) {
        this.previewMeta.textContent = '';
      }
      this.setError(this.formatError(err.message));
    }

    this.updateSendButtonState();
  }

  /**
   * @private
   */
  formatError(code) {
    const map = {
      odd_hex_length: 'tc_err_odd_hex',
      invalid_hex_chars: 'tc_err_invalid_hex',
      invalid_ssid_num: 'tc_err_ssid_num',
      invalid_board_address: 'tc_err_board_addr',
      invalid_seq: 'tc_err_seq',
      invalid_code: 'tc_err_code',
      params_too_long: 'tc_err_too_long',
      raw_too_long: 'tc_err_too_long',
      empty_hex: 'tc_err_empty_hex'
    };
    const key = map[code] || 'tc_err_invalid_frame';
    return this.translate(key);
  }

  /**
   * @private
   */
  setError(message) {
    if (!this.previewError) return;
    if (message) {
      this.previewError.textContent = message;
      this.previewError.classList.remove('hidden');
    } else {
      this.previewError.textContent = '';
      this.previewError.classList.add('hidden');
    }
  }

  /**
   * @private
   */
  updateSendButtonState() {
    if (this.btnSend) {
      this.btnSend.disabled = !this.connected || !this.lastValidCommand;
    }
    if (this.btnCopy) {
      this.btnCopy.disabled = !this.lastValidCommand;
    }
  }

  /**
   * @private
   */
  handleSend() {
    if (!this.connected || !this.lastValidCommand) return;

    this.onSend?.(this.lastValidCommand, { mode: this.mode });
    this.setTxCount(this.txCount + 1);

    if (this.mode === 'tc1' && this.chkAutoSeq?.checked && this.inputSeq) {
      const current = this.parseIntField(this.inputSeq.value);
      if (Number.isInteger(current)) {
        const next = current >= 255 ? 1 : current + 1;
        this.inputSeq.value = String(next);
        this.refreshPreview();
      }
    }
  }

  /**
   * @private
   */
  async handleCopy() {
    if (!this.lastValidCommand) return;
    try {
      await navigator.clipboard.writeText(this.lastValidCommand);
      if (this.btnCopy) {
        const original = this.translate('tc_btn_copy');
        this.btnCopy.textContent = this.translate('tc_btn_copied');
        setTimeout(() => {
          if (this.btnCopy) this.btnCopy.textContent = original;
        }, 1400);
      }
    } catch (_) {
      // Clipboard API unavailable in non-secure contexts
    }
  }
}
