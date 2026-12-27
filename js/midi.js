// Verbindung zum OpenGE150 per WebMIDI-SysEx. Protokoll: siehe docs/EDITOR_PROTOCOL.md
import { enc7, dec7, crc16, crc32 } from './codec.js';
import { PACK_ADDR } from './pack.js';

const HDR = [0xf0, 0x7d, 0x4f, 0x47];
export const BLK = { AMP: 2, CAB: 3, NS: 4, EQ: 5 };
// ids of the SSET command (0x17), see docs/EDITOR_PROTOCOL.md
export const SET = { EQ: 0, CAB_R: 1, PEDAL_TARGET: 2, MIDI_SEND: 3, MIDI_RECV: 4, MIDI_CC: 5, CAB_GLOBAL: 6, BIG_DISPLAY: 7, MIDI_CH: 8, TUNER: 9, STORE: 10, INPUT_LEVEL: 11 };

export class DeviceError extends Error {}
export const midiSupported = () => typeof navigator !== 'undefined' && !!navigator.requestMIDIAccess;
/** Does message m answer command cmd? (cmd + 0x40, 0x21 for RT frames, 7F cmd = rejected/no RT reply) */
const isReply = (m, cmd) => HDR.every((b, i) => m[i] === b) && (m[4] === (cmd === 0x20 ? 0x21 : cmd + 0x40) || (m[4] === 0x7f && m[5] === cmd));
const dbOf = (v) => (v * 60) / 127 - 60;

export class Ge150 {
  constructor() { this.input = this.output = null; this.chain = Promise.resolve(); this.waiter = null; this.buf = []; this.stale = false; this.access = null; this.onDisconnect = null; }

  async connect(access) {
    if (!access && !midiSupported()) throw new DeviceError('This browser does not support WebMIDI. Please use Chrome or Edge.');
    this.access = access || await navigator.requestMIDIAccess({ sysex: true });      // access: simulated device (demo mode)
    await this._attach();
    return this.ping();
  }

  async _attach() {
    const find = (map) => [...map.values()].find((p) => /OpenGE150/i.test(p.name || ''));
    this.input = find(this.access.inputs); this.output = find(this.access.outputs);
    if (!this.input || !this.output) throw new DeviceError('No OpenGE150 found. Is the USB-B cable connected and the device switched on?');
    this.input.onmidimessage = (e) => this._rx(e.data);
    this.access.onstatechange = (e) => { if (e.port.state === 'disconnected' && /OpenGE150/i.test(e.port.name || '')) { this.input = this.output = null; if (!this.restarting) this.onDisconnect?.(); } };
    await this.input.open?.(); await this.output.open?.();
  }

  get connected() { return !!(this.input && this.output); }

  _rx(d) {
    for (const b of d) {
      if (b === 0xf0) this.buf = [b];
      else if (this.buf.length) { this.buf.push(b); if (b === 0xf7) { const m = Uint8Array.from(this.buf); this.buf = []; this.waiter?.(m); } }
    }
  }

  /** One request at a time (the device answers only one at once). */
  request(cmd, data = [], timeout = 2500) {
    const run = () => new Promise((resolve, reject) => {
      if (!this.connected) return reject(new DeviceError('Nicht verbunden'));
      const timer = setTimeout(() => { this.waiter = null; this.stale = true; reject(new DeviceError(`No response to command 0x${cmd.toString(16)}`)); }, timeout);
      this.waiter = (m) => { if (!isReply(m, cmd)) return; clearTimeout(timer); this.waiter = null; resolve(m); };
      this.output.send(Uint8Array.from([...HDR, cmd, ...data, 0xf7]));
    });
    const next = async () => { if (this.stale) await this._resync(); return run(); };
    const p = this.chain.then(next, next);
    this.chain = p.catch(() => {});
    return p;
  }

  /** Send nothing for ms. The device reloads its model/IR list only after 400 ms without editor traffic (GD32 main.c, names_dirty). */
  quiet(ms) {
    const p = this.chain.then(() => new Promise((r) => setTimeout(r, ms)));
    this.chain = p;
    return p;
  }

  /** After a timeout the old reply may still arrive. The device answers in order, so everything before the PING reply is old and dropped. */
  _resync() {
    return new Promise((resolve, reject) => {
      if (!this.connected) return reject(new DeviceError('Nicht verbunden'));
      const timer = setTimeout(() => { this.waiter = null; reject(new DeviceError('The device does not answer')); }, 2500);
      this.waiter = (m) => { if (!isReply(m, 0x01)) return; clearTimeout(timer); this.waiter = null; this.stale = false; resolve(); };
      this.output.send(Uint8Array.from([...HDR, 0x01, 0xf7]));
    });
  }

  async ping() {
    const r = await this.request(0x01);
    if (r[4] !== 0x41) throw new DeviceError('Unexpected response to PING');
    return { major: r[5], minor: r[6] };
  }

  async status() {
    const r = await this.request(0x02, [], 1000);
    if (r[4] !== 0x42) throw new DeviceError('Unexpected response to STATUS');
    const d = r.subarray(5, r.length - 1), w = (i) => (d[i] << 7) | d[i + 1];
    return {
      rtOk: !!d[0], inDb: dbOf(d[1]), outDb: dbOf(d[2]),
      gateOpen: !!(d[3] & 1), clip: !!(d[3] & 2), hasModel: !!(d[3] & 4), hasPack: !!(d[3] & 8),
      ampOn: !!d[4], ampType: d[5], cabOn: !!d[6], cabType: d[7], gateOn: !!d[8], nAmp: d[9], nCab: d[10],
      master: d[11], pedalMode: !!d[12], pedal: w(13),
      amp: [0, 1, 2, 3, 4, 5].map((j) => w(15 + 2 * j)), gate: [0, 1, 2].map((j) => w(27 + 2 * j)),
      preset: d[33] ?? 0, presetDirty: !!d[34], midiCh: d[35] ?? 0,
    };
  }

  // ---- Presets (32, stored in the GD32 flash) ----
  async presetGet(i) {
    const get = () => this.request(0x04, [i], 1500);
    const r = await get().catch(get);                                // only reads, so one retry is safe
    if (r[4] !== 0x44) throw new DeviceError('Unexpected response to PGET');
    const d = r.subarray(5, r.length - 1);
    return {
      name: String.fromCharCode(...d.subarray(0, 16)).replace(/[\x00\s]+$/, ''),
      ampOn: !!d[16], model: d[17], cabOn: !!d[18], ir: d[19], nsOn: !!d[20], amp: [...d.subarray(21, 27)], gate: [...d.subarray(27, 30)],
      eqOff: !!((d[30] ?? 0) & 1), pedalIn: !!((d[30] ?? 0) & 2), pedalOn: !!((d[30] ?? 0) & 4), cabR: d[31] ?? 0,
    };
  }
  async presetSet(i, p) {
    const nm = [...(p.name || '').padEnd(16, ' ').slice(0, 16)].map((c) => (c.charCodeAt(0) >= 32 && c.charCodeAt(0) < 127 ? c.charCodeAt(0) : 63));
    const clamp = (v) => Math.max(0, Math.min(100, v | 0));
    const r = await this.request(0x12, [i, ...nm, p.ampOn ? 1 : 0, p.model & 0x7f, p.cabOn ? 1 : 0, p.ir & 0x7f, p.nsOn ? 1 : 0, ...p.amp.map(clamp), ...p.gate.map(clamp), (p.eqOff ? 1 : 0) | (p.pedalIn ? 2 : 0) | (p.pedalOn ? 4 : 0), (p.cabR ?? 0) & 0x7f], 1500);
    if (r[4] !== 0x52 || r[5] !== 0) throw new DeviceError(`Preset ${i + 1} was not accepted`);
  }
  async presetSelect(i) { const r = await this.request(0x13, [i], 1500); if (r[4] !== 0x53 || r[5] !== 0) throw new DeviceError('Preset-Wahl abgelehnt'); }
  async presetCapture(i) { const r = await this.request(0x15, [i], 1500); if (r[4] !== 0x55 || r[5] !== 0) throw new DeviceError('Speichern in den Slot abgelehnt'); }
  async presetCommit() {
    const r = await this.request(0x14, [], 4000);
    if (r[4] !== 0x54) throw new DeviceError('Unexpected response to COMMIT');
    if (r[5] === 1) throw new DeviceError('This device has no flash space for presets');
    if (r[5] !== 0) throw new DeviceError('Writing the presets to flash failed');
  }

  async name(kind, idx) {
    const r = await this.request(0x03, [kind, idx], 1000);
    if (r[4] !== 0x43) throw new DeviceError('Unexpected response to NAME');
    return String.fromCharCode(...r.subarray(5, r.length - 1));
  }

  async set(blk, par, value) {
    const r = await this.request(0x10, [blk, par, (value >> 7) & 0x7f, value & 0x7f], 1000);
    if (r[4] !== 0x50 || r[5] !== 0) throw new DeviceError(`Geraet lehnt Einstellung ab (${r[5]})`);
  }
  /** Device settings (SGET). tuner: {hz, conf} while the tuner runs on the device. */
  async settings() {
    const r = await this.request(0x16, [], 1000);
    if (r[4] !== 0x56) throw new DeviceError('Unexpected response to SGET');
    const d = r.subarray(5, r.length - 1);
    return {
      eqOn: !!d[0], cabR: d[1], pedalIn: !!d[2], midiSendOff: !!(d[3] & 1), midiRecvOff: !!(d[3] & 2), midiCcOff: !!(d[3] & 4), cabOff: !!(d[3] & 8), bigDisplay: !!(d[3] & 16),
      midiCh: d[4], pedalMode: !!d[5], view: d[6], nCab: d[7], tuner: d[11] ? { hz: ((d[8] << 7) | d[9]) / 10, conf: d[10] } : null,
      inputLevel: d.length > 12 ? d[12] - 20 : null,      // dB, null = firmware before GD32 v0.24
    };
  }
  async setSetting(id, value) {
    const r = await this.request(0x17, [id, (value >> 7) & 0x7f, value & 0x7f], id === 10 ? 4000 : 1500);
    if (r[4] !== 0x57 || r[5] !== 0) throw new DeviceError(`The device does not accept this setting (${id})`);
  }
  /** Belongs to the preset since GD32 v0.23 (before: global and lost at power-off). */
  setPedalMode(on) { return this.request(0x11, [0, 0, on ? 1 : 0], 1000); }
  resetPedal() { return this.request(0x11, [1, 0, 0], 1000); }

  /** FD-Rahmen an den RT. Liefert {status, data}. */
  async rt(cmd, payload = [], timeout = 4000) {
    // up to 3 attempts on timeout/corrupt reply (never repeat INSTALL)
    for (let attempt = 0; ; attempt++) {
      try { return await this.rt1(cmd, payload, timeout); } catch (e) {
        if (attempt >= 2 || cmd === 0x14 || !(e instanceof DeviceError)) throw e;
        await new Promise((r) => setTimeout(r, 300));
      }
    }
  }
  async rt1(cmd, payload, timeout) {
    const f = [0xfd, cmd, payload.length & 0xff, payload.length >> 8, ...payload];
    const c = crc16(f.slice(1));
    f.push(c & 0xff, c >> 8);
    const r = await this.request(0x20, enc7(Uint8Array.from(f)), timeout);
    if (r[4] === 0x7f) throw new DeviceError('The RT1052 does not answer');
    if (r[4] !== 0x21) throw new DeviceError('Unexpected reply from the RT1052');
    const b = dec7(r.subarray(5, r.length - 1));
    if (b[0] !== 0xfd || b[1] !== (0x80 | cmd)) throw new DeviceError('Unexpected RT frame');
    const n = b[2] | (b[3] << 8);
    if (crc16(b.subarray(1, 4 + n)) !== (b[4 + n] | (b[5 + n] << 8))) throw new DeviceError('CRC error in the RT reply');
    return { status: (b[4] << 24) >> 24, data: b.subarray(5, 4 + n) };
  }

  async info() {
    const { status, data } = await this.rt(0x01);
    const dv = new DataView(data.buffer, data.byteOffset, data.byteLength);
    return { status, jedec: data[1] | (data[2] << 8) | (data[3] << 16), userStart: dv.getUint32(5, true), userEnd: dv.getUint32(9, true), packStatus: (data[13] << 24) >> 24, nModels: data[14], nIrs: data[15] };
  }

  /** Plausibility check of an RT firmware image; returns an error message or null. */
  static checkFirmware(img) {
    if (img.length < 0x2100 || img.length > 0x80000) return `Size ${img.length} bytes not allowed`;
    if (String.fromCharCode(...img.subarray(0, 4)) !== 'FCFB') return 'Not a boot image (FCFB missing at the start)';
    if (img[0x1000] !== 0xd1 || img[0x1001] !== 0 || img[0x1002] !== 0x20 || img[0x1003] !== 0x41) return 'IVT tag at 0x1000 missing';
    const dv = new DataView(img.buffer, img.byteOffset, img.byteLength), sp = dv.getUint32(0x2000, true), rv = dv.getUint32(0x2004, true);
    if (sp < 0x20000000 || sp > 0x20080000 || !(rv & 1) || (rv & ~1) < 0x60002000 || (rv & ~1) >= 0x60000000 + img.length) return 'Vector table at 0x2000 implausible';
    return null;
  }

  /** RT firmware over USB: write the staging area, let the RT verify it, install, wait for the restart. */
  async updateFirmware(img, progress = () => {}) {
    const u32 = (v) => [v & 0xff, (v >> 8) & 0xff, (v >> 16) & 0xff, (v >>> 24) & 0xff];
    const STAGE = 0x200000;
    const bad = Ge150.checkFirmware(img);
    if (bad) throw new DeviceError('Image rejected: ' + bad);
    const { status, data } = await this.rt(0x01);
    if (status || data[0] < 2) throw new DeviceError('The running RT firmware does not support USB updates yet. Flash it once via SWD.');
    const dv = new DataView(data.buffer, data.byteOffset, data.byteLength);
    if (dv.getUint32(16, true) !== STAGE || img.length > dv.getUint32(20, true) - STAGE) throw new DeviceError('Unexpected staging area in the device');
    const want = crc32(img);
    for (let off = 0; off < img.length; off += 4096) {
      const r = await this.rt(0x10, u32(STAGE + off), 6000);
      if (r.status) throw new DeviceError(`Erasing the staging area failed (${r.status})`);
      progress('Erasing', Math.min(1, (off + 4096) / img.length));
    }
    for (let off = 0; off < img.length; off += 256) {
      const r = await this.rt(0x11, [...u32(STAGE + off), ...img.subarray(off, off + 256)], 6000);
      if (r.status) throw new DeviceError(`Writing failed (${r.status})`);
      progress('Writing', Math.min(1, (off + 256) / img.length));
    }
    progress('Verifying', 1);
    const c = await this.rt(0x12, [...u32(STAGE), ...u32(img.length)]);
    if ((((c.data[0] | (c.data[1] << 8) | (c.data[2] << 16) | (c.data[3] << 24)) >>> 0)) !== want) throw new DeviceError('CRC in the staging area does not match');
    const i = await this.rt(0x14, [...u32(img.length), ...u32(want)]);
    if (i.status) throw new DeviceError('The RT rejects the image: ' + ({ '-5': 'length', '-6': 'CRC', '-7': 'boot header differs from the running one, use "Install OpenGE150" in update mode once', '-8': 'vector table' }[i.status] || i.status));
    progress('Installing, RT restarting', 1);
    await new Promise((r) => setTimeout(r, 3000));
    for (let t = 0; t < 40; t++) {
      try {
        const v = await this.rt(0x12, [0, 0, 0, 0, ...u32(img.length)], 2500);
        if (!v.status) {
          const got = ((v.data[0] | (v.data[1] << 8) | (v.data[2] << 16) | (v.data[3] << 24)) >>> 0);
          if (got !== want) throw new DeviceError('Firmware in flash differs from the image (CRC)');
          return { crc: want };
        }
      } catch (e) { if (e instanceof DeviceError && /weicht/.test(e.message)) throw e; }
      await new Promise((r) => setTimeout(r, 1000));
    }
    throw new DeviceError('The RT does not come back after the update');
  }

  // ---- GD32 firmware over USB-MIDI (self update): staging area in the GD32 flash, CRC check, copy from RAM ----
  /** Plausibility check of a GD32 app image (linked for 0x08004000); returns an error message or null. */
  static checkGd32Firmware(img, maxLen = 0x3c000) {
    if (img.length < 0x100 || img.length > maxLen) return `Size ${img.length} bytes not allowed`;
    const dv = new DataView(img.buffer, img.byteOffset, img.byteLength), sp = dv.getUint32(0, true);
    if (sp < 0x20000000 || sp > 0x20010000) return 'Stack pointer implausible (not a GD32 app image for 0x08004000?)';
    for (let k = 1; k <= 3; k++) { const v = dv.getUint32(4 * k, true); if (!(v & 1) || (v & ~1) < 0x08004000 || (v & ~1) >= 0x08004000 + img.length) return 'Vector table implausible (linked for 0x08004000?)'; }
    return null;
  }

  /** One GD32 update command (0x30..0x34). Status-only replies (31, 33, 34) are one raw byte, 30 and 32 are 7-bit coded. */
  async fw(cmd, payload = [], timeout = 4000) {
    for (let attempt = 0; ; attempt++) {
      try {
        const r = await this.request(cmd, [...enc7(Uint8Array.from(payload))], timeout);
        if (r[4] !== cmd + 0x40) throw new DeviceError('Unexpected reply to the GD32 update command');
        if (cmd === 0x31 || cmd === 0x33 || cmd === 0x34) return { status: r[5], data: new Uint8Array(0) };
        const b = dec7(r.subarray(5, r.length - 1));
        return { status: b[0], data: b.subarray(1) };
      } catch (e) {
        if (attempt >= 2 || cmd === 0x33 || !(e instanceof DeviceError)) throw e;
        await new Promise((r) => setTimeout(r, 300));
      }
    }
  }

  async updateGd32(img, progress = () => {}) {
    const u32 = (v) => [v & 0xff, (v >> 8) & 0xff, (v >> 16) & 0xff, (v >>> 24) & 0xff];
    const ERR = { 1: 'no staging area / invalid request', 2: 'flash error', 3: 'length', 4: 'CRC', 5: 'vector table' };
    const info = await this.fw(0x30);
    if (info.status) throw new DeviceError('This device has no space for the staging area in flash');
    const dv = new DataView(info.data.buffer, info.data.byteOffset, info.data.byteLength), maxLen = dv.getUint32(5, true);
    const bad = Ge150.checkGd32Firmware(img, maxLen);
    if (bad) throw new DeviceError('Image rejected: ' + bad);
    const data = img.length % 2 ? Uint8Array.from([...img, 0xff]) : img;
    const want = crc32(data);
    progress('Erasing', 0);
    const er = await this.fw(0x34, u32(data.length), 20000);
    if (er.status) throw new DeviceError('Erasing the staging area failed: ' + (ERR[er.status] || er.status));
    for (let off = 0; off < data.length; off += 256) {
      const w = await this.fw(0x31, [...u32(off), ...data.subarray(off, off + 256)], 5000);
      if (w.status) throw new DeviceError(`Writing at ${off} failed: ` + (ERR[w.status] || w.status));
      progress('Writing', Math.min(1, (off + 256) / data.length));
    }
    progress('Verifying', 1);
    const c = await this.fw(0x32, u32(data.length));
    const got = ((c.data[0] | (c.data[1] << 8) | (c.data[2] << 16) | (c.data[3] << 24)) >>> 0);
    if (c.status || got !== want) throw new DeviceError('CRC in the staging area does not match');
    this.restarting = true;
    try {
      const i = await this.fw(0x33, [...u32(data.length), ...u32(want)], 5000);
      if (i.status) throw new DeviceError('The device rejects the image: ' + (ERR[i.status] || i.status));
      progress('Installing, the device restarts', 1);
      await new Promise((r) => setTimeout(r, this.restartDelay ?? 6000));
      for (let t = 0; t < 40; t++) {
        try { await this._attach(); const v = await this.ping(); return { crc: want, version: v }; } catch (e) { /* port not back yet */ }
        await new Promise((r) => setTimeout(r, 1000));
      }
      throw new DeviceError('The device does not come back after the update. Use update mode to recover (see below).');
    } finally { this.restarting = false; }
  }

  /** Write the pack to flash: erase, write, verify CRC, activate. progress(phase, 0..1) */
  async upload(pack, progress = () => {}) {
    const u32 = (v) => [v & 0xff, (v >> 8) & 0xff, (v >> 16) & 0xff, (v >>> 24) & 0xff];
    const info = await this.info();
    if (info.userStart !== PACK_ADDR) throw new DeviceError('Unexpected user area in the device');
    for (let off = 0; off < pack.length; off += 4096) {
      const r = await this.rt(0x10, u32(PACK_ADDR + off), 6000);
      if (r.status) throw new DeviceError(`Erasing at 0x${(PACK_ADDR + off).toString(16)} fehlgeschlagen (${r.status})`);
      progress('Erasing', Math.min(1, (off + 4096) / pack.length));
    }
    for (let off = 0; off < pack.length; off += 256) {
      const chunk = Array.from(pack.subarray(off, off + 256));
      const r = await this.rt(0x11, [...u32(PACK_ADDR + off), ...chunk], 6000);
      if (r.status) throw new DeviceError(`Writing at 0x${(PACK_ADDR + off).toString(16)} fehlgeschlagen (${r.status})`);
      progress('Writing', Math.min(1, (off + 256) / pack.length));
    }
    progress('Verifying', 1);
    const c = await this.rt(0x12, [...u32(PACK_ADDR), ...u32(pack.length)]);
    const dev = (c.data[0] | (c.data[1] << 8) | (c.data[2] << 16) | (c.data[3] << 24)) >>> 0, want = crc32(pack);
    if (dev !== want) throw new DeviceError(`CRC mismatch (device ${dev.toString(16)}, pack ${want.toString(16)})`);
    const a = await this.rt(0x13);
    if (a.status) throw new DeviceError(`The pack was not accepted (status ${a.status})`);
    progress('The device is loading the new list', 1);
    await this.quiet(1500);
    return { nModels: a.data[0], nIrs: a.data[1] };
  }
}
