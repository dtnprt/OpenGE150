// GD32- und RT1052-Firmware ueber den Update-Modus (USB-HID, 0483:5703) - Port von re/tools/update_protocol.py.
// Der Update-Modus ist der eingebaute Bootloader des Geraets (beide Fusstaster beim Einschalten halten);
// er beruehrt nur den Anwendungsbereich ab 0x08004000, sich selbst nie.
export const HID_FILTER = { vendorId: 0x0483, productId: 0x5703 };
export const APP_BASE = 0x08004000, START_BLOCK = 0x20, BLOCK = 512;
export const APP_MAX = 0x3B000;                                   // 236 KB: kleinster Flash (256 KB) minus Bootloader (16 KB) minus Preset-Speicher (4 KB)

export class UpdateError extends Error {}

export function crc16x(data) {                                    // CRC-16/XMODEM, am Ende invertiert (wie im Original)
  let crc = 0;
  for (const b of data) {
    crc ^= b << 8;
    for (let i = 0; i < 8; i++) crc = (crc & 0x8000) ? ((crc << 1) ^ 0x1021) & 0xffff : (crc << 1) & 0xffff;
  }
  return (~crc) & 0xffff;
}

export function buildFrame(payload) {                             // AA 55 | len LE | payload | crc BE
  const f = new Uint8Array(2 + 2 + payload.length + 2);
  f[0] = 0xaa; f[1] = 0x55; f[2] = payload.length & 255; f[3] = payload.length >> 8;
  f.set(payload, 4);
  const c = crc16x(f.subarray(2, 4 + payload.length));
  f[4 + payload.length] = c >> 8; f[5 + payload.length] = c & 255;
  return f;
}

/** Plausibilitaet eines GD32-Images (Anwendung ab 0x08004000). Liefert eine Fehlermeldung oder null. */
export function checkGd32Vectors(img) {
  const w = (o) => (img[o] | (img[o + 1] << 8) | (img[o + 2] << 16) | (img[o + 3] << 24)) >>> 0;
  const sp = w(0), rst = w(4);
  if (img[0] === 0x46 && img[1] === 0x43 && img[2] === 0x46 && img[3] === 0x42) return 'This is an RT1052 image, not a GD32 image';
  if (sp < 0x20000000 || sp > 0x20018000) return 'Vector table: stack pointer is not in RAM (not a GD32 application image?)';
  if (!(rst & 1) || rst < APP_BASE || rst >= APP_BASE + img.length) return 'Vector table: reset vector is outside the image (wrong base address?)';
  return null;
}
export function checkGd32Image(img) {
  if (img.length < 0x400) return 'Image is too small';
  if (img.length > APP_MAX) return `Image is too large (${img.length} bytes, maximum ${APP_MAX})`;
  return checkGd32Vectors(img);
}

/** Zugriff auf das HID-Geraet; dev = WebHID-HIDDevice (oder ein Nachbau fuer Tests). */
export class HidUpdater {
  constructor(dev) {
    this.dev = dev; this.buf = []; this.waiter = null;
    this.onReport = (e) => {
      const d = new Uint8Array(e.data.buffer, e.data.byteOffset, e.data.byteLength), n = Math.min(d[0], d.length - 1);
      for (let i = 0; i < n; i++) this.buf.push(d[1 + i]);
      this._check();
    };
    dev.addEventListener('inputreport', this.onReport);
  }
  close() { this.dev.removeEventListener('inputreport', this.onReport); }
  async send(payload) {
    const f = buildFrame(payload);
    for (let off = 0; off < f.length; off += 63) {
      const chunk = f.subarray(off, off + 63), rep = new Uint8Array(64);
      rep[0] = chunk.length; rep.set(chunk, 1);
      await this.dev.sendReport(0, rep);
    }
  }
  _frame() {                                                       // vollstaendiger Rahmen im Puffer? -> Nutzdaten
    const b = this.buf;
    while (b.length >= 2 && !(b[0] === 0xaa && b[1] === 0x55)) b.shift();
    if (b.length < 4) return null;
    const n = b[2] | (b[3] << 8);
    if (b.length < 4 + n + 2) return null;
    const fr = b.splice(0, 4 + n + 2);
    return Uint8Array.from(fr.slice(4, 4 + n));
  }
  _check() {
    if (!this.waiter) return;
    const f = this._frame();
    if (f) { const w = this.waiter; this.waiter = null; clearTimeout(w.t); w.res(f); }
  }
  recv(timeoutMs = 2000) {
    return new Promise((res, rej) => {
      const f = this._frame();
      if (f) return res(f);
      const t = setTimeout(() => { this.waiter = null; rej(new UpdateError('No answer from the device (is it still in update mode?)')); }, timeoutMs);
      this.waiter = { res, t };
    });
  }
}

const hex = (u) => Array.from(u, (b) => b.toString(16).padStart(2, '0')).join('');

// ---- Original-Paket (.mr) von Mooer: Kopf "Mooer_TAGMOOER_GE150", dann Teile (Befehl 4 = GD32, 6 = RT1052) ----
const SIG = new TextEncoder().encode('Mooer_TAGMOOER_GE150');
const u32 = (d, o) => (d[o] | (d[o + 1] << 8) | (d[o + 2] << 16) | (d[o + 3] << 24)) >>> 0;
function indexOfBytes(hay, needle) {
  outer: for (let i = 0; i + needle.length <= hay.length; i++) {
    if (hay[i] !== needle[0]) continue;
    for (let k = 1; k < needle.length; k++) if (hay[i + k] !== needle[k]) continue outer;
    return i;
  }
  return -1;
}
/** Sucht das Mooer-Paket in einer Datei (auch mitten in einer groesseren, unkomprimierten Datei).
 *  Liefert { version, parts: [{ name, cmd, startBlock, data }] } oder wirft UpdateError. */
export function parseMr(file) {
  const base = indexOfBytes(file, SIG);
  if (base < 0) throw new UpdateError('This file does not contain a Mooer GE150 firmware package (.mr)');
  const d = file.subarray(base);
  const nparts = d[0x2f];
  if (nparts < 1 || nparts > 4) throw new UpdateError('Unexpected package layout');
  const parts = [];
  let off = 0x80;
  for (let i = 0; i < nparts; i++) {
    const tag = new TextDecoder().decode(d.subarray(off, off + 9));
    if (tag !== 'Mooer_TAG') throw new UpdateError('Package part header not found');
    const dataOff = u32(d, off + 9) - 1, next = u32(d, off + 13), len = u32(d, off + 17), cmd = d[off + 0x15];
    const startBlock = d[off + 0x1b] | (d[off + 0x1c] << 8);
    if (dataOff < 0 || dataOff + len > d.length) throw new UpdateError('Package is truncated');
    if (len % BLOCK) throw new UpdateError('Package part length is not a multiple of 512');
    if (cmd !== 4 && cmd !== 6) throw new UpdateError(`Unknown package part type ${cmd}`);
    parts.push({ name: cmd === 4 ? 'GD32 (UI)' : 'RT1052 (DSP)', cmd, startBlock, data: d.subarray(dataOff, dataOff + len) });
    off = next;
  }
  const gd = parts.find((p) => p.cmd === 4), rt = parts.find((p) => p.cmd === 6);
  if (gd) {
    if (gd.startBlock !== START_BLOCK) throw new UpdateError('Unexpected GD32 start block');
    const bad = checkGd32Vectors(gd.data);
    if (bad) throw new UpdateError('GD32 part: ' + bad);
    if (gd.data.length > 0x60000) throw new UpdateError('GD32 part is unexpectedly large');
  }
  if (rt) {
    const x = rt.data;
    if (rt.startBlock !== 0 || String.fromCharCode(x[0], x[1], x[2], x[3]) !== 'FCFB' || x[0x1000] !== 0xd1 || x[0x1003] !== 0x41) throw new UpdateError('RT1052 part is not a boot image');
    if (rt.data.length > 0x400000) throw new UpdateError('RT1052 part is too large');
  }
  return { parts };
}

/** Teile ueber den Update-Kanal schreiben. mask: Bit 0 = GD32 (cmd 4), Bit 1 = RT1052 (cmd 6). progress(phase, 0..1) */
async function flashParts(up, parts, progress) {
  await up.send(Uint8Array.of(0xaa, 0x00));
  await up.send(Uint8Array.of(0x00, 0x00));
  const hs = await up.recv(3000);
  const name = new TextDecoder().decode(hs.subarray(1, 33)).split('\0')[0];
  if (hs[0] !== 1 || name !== 'MOOER_GE150') throw new UpdateError(`Unexpected device (${name || hex(hs)})`);
  const mask = parts.reduce((m, p) => m | (p.cmd === 4 ? 1 : 2), 0);
  progress('Erasing (can take a while)', 0);
  await up.send(Uint8Array.of(0x02, mask, 0, 0, 0));
  const r3 = await up.recv(120000);
  if (r3.length !== 2 || r3[0] !== 3 || r3[1] !== 1) throw new UpdateError('Unexpected answer to the erase step: ' + hex(r3));
  const total = parts.reduce((n, p) => n + p.data.length / BLOCK, 0);
  let done = 0;
  for (const part of parts) {
    const nb = part.data.length / BLOCK;
    for (let i = 0; i < nb; i++) {
      const blk = part.startBlock + i, pk = new Uint8Array(3 + BLOCK);
      pk[0] = part.cmd; pk[1] = blk >> 8; pk[2] = blk & 255; pk.set(part.data.subarray(i * BLOCK, (i + 1) * BLOCK), 3);
      await up.send(pk);
      const r = await up.recv(part.cmd === 6 ? 5000 : 3000);
      if (r.length !== 2 || r[0] !== part.cmd + 1 || r[1] !== 1) throw new UpdateError(`${part.name}: block ${i + 1}/${nb} failed: ${hex(r)}`);
      progress(`Writing ${part.name}`, ++done / total);
    }
  }
  await up.send(Uint8Array.of(0xff, 0x00));
  progress('Done', 1);
  return total;
}

/** Eigenes GD32-Image (Anwendung ab 0x08004000) schreiben. */
export async function flashGd32(up, img, progress = () => {}) {
  const bad = checkGd32Image(img);
  if (bad) throw new UpdateError(bad);
  const data = new Uint8Array(Math.ceil(img.length / BLOCK) * BLOCK).fill(0xff);
  data.set(img);
  return flashParts(up, [{ name: 'GD32', cmd: 4, startBlock: START_BLOCK, data }], progress);
}

// ---- Erstinstallation: GD32 + RT1052 in einer Sitzung ----
const sha256 = async (d) => hex(new Uint8Array(await crypto.subtle.digest('SHA-256', d)));
const padBlock = (img) => { const d = new Uint8Array(Math.ceil(img.length / BLOCK) * BLOCK).fill(0xff); d.set(img); return d; };

/** Plausibilitaet eines RT1052-Images (Boot-Header + Vektortabelle). Liefert eine Fehlermeldung oder null. */
export function checkRtImage(img) {
  if (img.length < 0x2100 || img.length > 0x80000) return 'unexpected size';
  const dv = new DataView(img.buffer, img.byteOffset, img.byteLength), w = (o) => dv.getUint32(o, true), sp = w(0x2000), rv = w(0x2004);
  if (w(0) !== 0x42464346 || w(0x1000) !== 0x412000d1 || w(0x1004) !== 0x60002000 || w(0x1014) !== 0x60001000) return 'boot header is implausible';
  if (sp < 0x20000000 || sp > 0x20080000 || !(rv & 1) || (rv & ~1) < 0x60002000 || (rv & ~1) >= 0x60000000 + img.length) return 'vector table is implausible';
  return null;
}
/** Prueft alles und liefert die Teile fuer installOpen(). Schreibt nichts. fw = { manifest, gd32, rt } (editor/firmware/) */
export async function buildInstall({ manifest: m, gd32, rt }) {
  for (const [name, img, e, check] of [['GD32', gd32, m.gd32, checkGd32Image], ['RT1052', rt, m.rt, checkRtImage]]) {
    if (img.length !== e.size || await sha256(img) !== e.sha256) throw new UpdateError(`OpenGE150 ${name} image is damaged or incomplete. Reload the page and try again.`);
    const bad = check(img);
    if (bad) throw new UpdateError(`${name} image: ${bad}`);
  }
  return [
    { name: 'GD32 (UI)', cmd: 4, startBlock: START_BLOCK, data: padBlock(gd32) },
    { name: 'RT1052 (DSP)', cmd: 6, startBlock: 0, data: padBlock(rt) },
  ];
}
/** Beide Chips schreiben; parts aus buildInstall(). */
export const installOpen = (up, parts, progress = () => {}) => flashParts(up, parts, progress);

/** Originalfirmware zurueckspielen: parts aus parseMr(); withRt = auch den DSP-Teil. */
export async function restoreOriginal(up, pkg, withRt, progress = () => {}) {
  const parts = pkg.parts.filter((p) => p.cmd === 4 || (withRt && p.cmd === 6));
  if (!parts.length) throw new UpdateError('Nothing to write');
  return flashParts(up, parts, progress);
}
