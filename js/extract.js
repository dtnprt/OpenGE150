// Holt das Firmware-Paket (.mr) aus Mooers eigenen Downloads: .zip -> Windows-Installer (.exe) oder macOS-Abbild (.dmg).
// Laeuft ganz im Browser, laedt nichts hoch und nichts herunter.
import { UpdateError, parseMr } from './update.js';

// SHA-256 der unveraenderten Pakete (Windows- und Mac-Download enthalten dieselbe Datei)
export const KNOWN_MR = {
  bba278e136f4e83ee61e512016433225e043bf076ebeb4367bc7aa848c4bd23b: 'V1.3.7',
  '80d331ccdbcf578adedfb006c3960e389a735693727c4979dba14acd9b309165': 'V1.3.8',
};
const LIMIT = 128 * 1024 * 1024;                                   // Obergrenze fuer alles Entpackte
const SIG = 'Mooer_TAGMOOER_GE150';
const view = (d) => new DataView(d.buffer, d.byteOffset, d.byteLength);
const ascii = (d, o, n) => String.fromCharCode(...d.subarray(o, o + n));
const damaged = (what) => new UpdateError(`${what} is damaged or incomplete. Download it again.`);

async function inflate(data, format, size) {
  const out = new Uint8Array(size); let n = 0;
  const rd = new Blob([data]).stream().pipeThrough(new DecompressionStream(format)).getReader();
  for (;;) {
    const { done, value } = await rd.read();
    if (done) break;
    if (n + value.length > size) { await rd.cancel(); throw new Error('too long'); }
    out.set(value, n); n += value.length;
  }
  if (n !== size) throw new Error('too short');
  return out;
}

// ---------- ZIP ----------
async function unzip(d) {                                          // -> [{ name, data }], nur .mr/.exe/.dmg
  const v = view(d); let e = d.length - 22;
  while (e >= 0 && e > d.length - 65558 && v.getUint32(e, true) !== 0x06054b50) e--;
  if (e < 0 || v.getUint32(e, true) !== 0x06054b50) throw damaged('The ZIP file');
  const out = []; let p = v.getUint32(e + 16, true), total = 0;
  for (let i = v.getUint16(e + 10, true); i > 0; i--) {
    if (v.getUint32(p, true) !== 0x02014b50) throw damaged('The ZIP file');
    const flags = v.getUint16(p + 8, true), method = v.getUint16(p + 10, true), clen = v.getUint32(p + 20, true), ulen = v.getUint32(p + 24, true);
    const nlen = v.getUint16(p + 28, true), lo = v.getUint32(p + 42, true), name = new TextDecoder().decode(d.subarray(p + 46, p + 46 + nlen));
    p += 46 + nlen + v.getUint16(p + 30, true) + v.getUint16(p + 32, true);
    if (!/\.(mr|exe|dmg)$/i.test(name) || /(^|\/)(__MACOSX\/|\._)/.test(name)) continue;
    if (flags & 1) throw new UpdateError('The ZIP file is password protected');
    if ((total += ulen) > LIMIT) throw new UpdateError('The ZIP file is unexpectedly large');
    const start = lo + 30 + v.getUint16(lo + 26, true) + v.getUint16(lo + 28, true), raw = d.subarray(start, start + clen);
    if (raw.length !== clen || (method !== 0 && method !== 8)) throw damaged('The ZIP file');
    try { out.push({ name, data: method ? await inflate(raw, 'deflate-raw', ulen) : raw }); } catch { throw damaged('The ZIP file'); }
  }
  return out;
}

// ---------- macOS-Abbild (UDIF): zlib-Bloecke, das Paket liegt darin am Stueck ----------
async function undmg(d) {
  const v = view(d), k = d.length - 512, u64 = (dv, o) => Number(dv.getBigUint64(o));
  const dfo = u64(v, k + 24), xo = u64(v, k + 216), xl = u64(v, k + 224);
  const xml = new TextDecoder().decode(d.subarray(xo, xo + xl)), arr = /<key>blkx<\/key>\s*<array>([\s\S]*?)<\/array>/.exec(xml);
  if (!arr) throw damaged('The disk image');
  const images = []; let total = 0;
  for (const m of arr[1].matchAll(/<data>([\s\S]*?)<\/data>/g)) {
    const b = Uint8Array.from(atob(m[1].replace(/\s+/g, '')), (c) => c.charCodeAt(0)), t = view(b);
    const size = u64(t, 16) * 512, dataOff = u64(t, 24), n = t.getUint32(200);
    if ((total += size) > LIMIT) throw new UpdateError('The disk image is unexpectedly large');
    const img = new Uint8Array(size);
    for (let i = 0, o = 204; i < n; i++, o += 40) {
      const type = t.getUint32(o), at = u64(t, o + 8) * 512, len = u64(t, o + 16) * 512, co = dfo + dataOff + u64(t, o + 24), cl = u64(t, o + 32);
      if (type === 0 || type === 2 || type === 0x7ffffffe || type === 0xffffffff) continue;          // Nullen, leer, Kommentar, Ende
      const raw = d.subarray(co, co + cl);
      if (type === 1) img.set(raw, at);
      else if (type === 0x80000005) { try { img.set(await inflate(raw, 'deflate', len), at); } catch { throw damaged('The disk image'); } }
      else throw new UpdateError('This disk image uses an unsupported compression. Use the Windows download instead.');
    }
    images.push(img);
  }
  return images;
}

// ---------- LZX (Microsoft CAB) ----------
const LZX_BASE = [], LZX_EXTRA = [];
for (let i = 0, b = 0; i < 50; i++) { const x = i < 4 ? 0 : Math.min(17, (i >> 1) - 1); LZX_BASE.push(b); LZX_EXTRA.push(x); b += 2 ** x; }

function huffman(lens) {                                           // kanonischer Code: Anzahl je Laenge + sortierte Symbole
  const count = new Uint16Array(17), offs = new Uint16Array(18), syms = new Uint16Array(lens.length);
  for (const l of lens) if (l) count[l]++;
  let left = 1;
  for (let l = 1; l <= 16; l++) { left = left * 2 - count[l]; if (left < 0) throw new Error('huffman'); offs[l + 1] = offs[l] + count[l]; }
  lens.forEach((l, s) => { if (l) syms[offs[l]++] = s; });
  return { count, syms };
}

/** Entpackt LZX-Rahmen (je CFDATA-Block einer, hoechstens 32 KB) in einen fortlaufenden Puffer. */
export class Lzx {
  constructor(windowBits, capacity) {
    this.out = new Uint8Array(capacity); this.pos = 0; this.win = 2 ** windowBits;
    this.nMain = 256 + 8 * (windowBits === 20 ? 42 : windowBits === 21 ? 50 : 2 * windowBits);
    this.mainLen = new Uint8Array(this.nMain); this.lenLen = new Uint8Array(249);
    this.r = [1, 1, 1]; this.left = 0; this.type = 0; this.odd = false; this.e8 = null;
  }
  bit() {
    if (!this.n) {
      if (this.p + 2 > this.d.length) throw new Error('eof');
      this.w = this.d[this.p] | (this.d[this.p + 1] << 8); this.p += 2; this.n = 16;
    }
    return (this.w >> --this.n) & 1;
  }
  bits(k) { let v = 0; while (k--) v = v * 2 + this.bit(); return v; }
  sym(t) {
    let code = 0, first = 0, index = 0;
    for (let l = 1; l <= 16; l++) {
      code |= this.bit(); const c = t.count[l];
      if (code - c < first) return t.syms[index + (code - first)];
      index += c; first = (first + c) << 1; code <<= 1;
    }
    throw new Error('symbol');
  }
  lengths(lens, from, to) {
    const pre = huffman(Array.from({ length: 20 }, () => this.bits(4)));
    for (let i = from; i < to;) {
      let s = this.sym(pre), run = 1, v;
      if (s === 17) { run = 4 + this.bits(4); v = 0; } else if (s === 18) { run = 20 + this.bits(5); v = 0; }
      else { if (s === 19) { run = 4 + this.bits(1); s = this.sym(pre); if (s > 16) throw new Error('pretree'); } v = (lens[i] - s + 17) % 17; }
      if (i + run > to) throw new Error('lengths');
      while (run--) lens[i++] = v;
    }
  }
  block() {
    if (this.odd) { this.p++; this.odd = false; }                  // unkomprimierter Block ungerader Laenge: ein Fuellbyte
    this.type = this.bits(3); this.left = this.bits(24);
    if (this.type === 3) {
      if (this.n === 0) this.p += 2;                               // immer 1..16 Bit bis zur Wortgrenze
      this.n = 0;
      const v = view(this.d); this.r = [0, 4, 8].map((o) => v.getUint32(this.p + o, true)); this.p += 12;
      this.odd = !!(this.left & 1);
    } else if (this.type === 1 || this.type === 2) {
      if (this.type === 2) this.aligned = huffman(Array.from({ length: 8 }, () => this.bits(3)));
      this.lengths(this.mainLen, 0, 256); this.lengths(this.mainLen, 256, this.nMain); this.main = huffman(this.mainLen);
      this.lengths(this.lenLen, 0, 249); this.lenTree = huffman(this.lenLen);
    } else throw new Error('block type');
  }
  frame(data, size) {
    this.d = data; this.p = 0; this.n = 0;
    if (this.e8 === null) this.e8 = this.bit() ? this.bits(16) * 65536 + this.bits(16) : 0;
    const out = this.out, end = this.pos + size;
    if (end > out.length) throw new Error('capacity');
    while (this.pos < end) {
      if (!this.left) { this.block(); continue; }
      if (this.type === 3) {
        const n = Math.min(this.left, end - this.pos);
        if (this.p + n > data.length) throw new Error('eof');
        out.set(data.subarray(this.p, this.p + n), this.pos); this.p += n; this.pos += n; this.left -= n; continue;
      }
      const s = this.sym(this.main);
      if (s < 256) { out[this.pos++] = s; this.left--; continue; }
      let len = (s - 256) & 7; const slot = (s - 256) >> 3, r = this.r;
      if (len === 7) len += this.sym(this.lenTree);
      len += 2;
      let off;
      if (slot === 0) off = r[0];
      else if (slot < 3) { off = r[slot]; r[slot] = r[0]; r[0] = off; }
      else {
        const x = LZX_EXTRA[slot]; let v = 0;
        if (this.type === 2 && x >= 3) v = this.bits(x - 3) * 8 + this.sym(this.aligned); else v = this.bits(x);
        off = LZX_BASE[slot] - 2 + v; r[2] = r[1]; r[1] = r[0]; r[0] = off;
      }
      if (off < 1 || off > this.pos || off > this.win || len > this.left || this.pos + len > end) throw new Error('match');
      for (let i = 0; i < len; i++, this.pos++) out[this.pos] = out[this.pos - off];
      this.left -= len;
    }
  }
  /** Ergebnis; macht die x86-Vorbehandlung (E8-Sprungadressen) des Packers rueckgaengig. */
  result() {
    const o = this.out.slice(0, this.pos), v = view(o), size = this.e8;
    if (size) for (let f = 0; f < o.length && f < 32768 * 32768; f += 32768) {
      const end = Math.min(f + 32768, o.length) - 10;
      for (let i = f; i < end; i++) {
        if (o[i] !== 0xe8) continue;
        const a = v.getInt32(i + 1, true);
        if (a >= -i && a < size) v.setInt32(i + 1, a >= 0 ? a - i : a + size, true);
        i += 4;
      }
    }
    return o;
  }
}

function cabSum(d, seed) {                                         // Pruefsumme eines CFDATA-Blocks
  let c = seed, i = 0;
  for (; i + 4 <= d.length; i += 4) c ^= d[i] | (d[i + 1] << 8) | (d[i + 2] << 16) | (d[i + 3] << 24);
  let t = 0; for (; i < d.length; i++) t = (t << 8) | d[i];
  return (c ^ t) >>> 0;
}

// ---------- Windows-Installer (Smart Install Maker): CAB-Kopf im Programm, dem die ersten 8 Byte ("MSCF" + 0) fehlen ----------
function* findCabs(d) {
  const v = view(d);
  for (let p = d.indexOf(3, 24); p >= 0 && p + 12 < d.length; p = d.indexOf(3, p + 1)) {
    if (d[p + 1] !== 1) continue;                                  // Version 1.3
    const b = p - 24;                                              // hier staende "MSCF"
    if (b < 0 || v.getUint32(b + 12, true) || v.getUint32(b + 20, true)) continue;
    const size = v.getUint32(b + 8, true), files = v.getUint32(b + 16, true), nFold = v.getUint16(b + 26, true), nFile = v.getUint16(b + 28, true);
    if (size < 44 || b + size > d.length || files < 44 || files >= size || !nFold || nFold > 100 || !nFile || nFile > 5000 || v.getUint16(b + 30, true) > 7) continue;
    yield b;
  }
}
function mrFromCab(d, b) {                                         // -> Uint8Array oder null
  const v = view(d), flags = v.getUint16(b + 30, true); let p = b + 36, dataRes = 0;
  if (flags & 4) { const h = v.getUint16(p, true); dataRes = d[p + 3]; p += 4 + h; }
  for (const f of [1, 2]) if (flags & f) for (let i = 0; i < 2; i++) p = d.indexOf(0, p) + 1;
  const comp = v.getUint16(p + 6, true), nData = v.getUint16(p + 4, true), dataStart = b + v.getUint32(p, true), wb = comp >> 8;
  if ((comp & 15) !== 3 || wb < 15 || wb > 21) return null;
  // Dateien im ersten Ordner, die gross genug fuer ein Paket sind; das Paket liegt weit vorn
  const cand = [];
  for (let i = 0, q = b + v.getUint32(b + 16, true), n = v.getUint16(b + 28, true); i < n; i++) {
    const size = v.getUint32(q, true), off = v.getUint32(q + 4, true), e = d.indexOf(0, q + 16);
    if (e < 0) return null;
    if (v.getUint16(q + 8, true) === 0 && size >= 0x40000 && size <= 0x800000 && off + size <= 0x2000000) cand.push({ off, size });
    q = e + 1;
  }
  cand.sort((x, y) => x.off - y.off);
  for (const c of cand) {
    const need = c.off + c.size, lzx = new Lzx(wb, need + 32768);
    for (let i = 0, q = dataStart; i < nData && lzx.pos < need; i++) {
      const cb = v.getUint16(q + 4, true), ub = v.getUint16(q + 6, true), s = q + 8 + dataRes, raw = d.subarray(s, s + cb), sum = v.getUint32(q, true);
      if (raw.length !== cb || !ub || ub > 32768 || (sum && !dataRes && cabSum(d.subarray(q + 4, q + 8), cabSum(raw, 0)) !== sum)) throw damaged('The installer');
      try { lzx.frame(raw, ub); } catch { throw damaged('The installer'); }
      q = s + cb;
      if (lzx.pos >= c.off + SIG.length && ascii(lzx.out, c.off, SIG.length) !== SIG) break;   // falsche Datei: nicht weiter entpacken
    }
    if (lzx.pos >= need) return lzx.result().subarray(c.off, need);
  }
  return null;
}

// ---------- Einstieg ----------
function cutMr(d) {                                                // Paket (auch mitten in d) auf genaue Laenge schneiden
  const n = SIG.charCodeAt(0);
  for (let i = d.indexOf(n); i >= 0; i = d.indexOf(n, i + 1)) {
    if (d[i + 1] !== 111 || ascii(d, i, SIG.length) !== SIG) continue;
    const parts = parseMr(d.subarray(i)).parts;
    return d.slice(i, Math.max(...parts.map((p) => p.data.byteOffset + p.data.length)) - d.byteOffset);
  }
  return null;
}
async function find(d, depth) {
  if (d.length > 4 && ascii(d, 0, 4) === 'PK\x03\x04') {
    if (depth) return null;
    for (const f of await unzip(d)) { const r = await find(f.data, 1); if (r) return r; }
    return null;
  }
  if (d.length > 512 && ascii(d, d.length - 512, 4) === 'koly') {
    for (const img of await undmg(d)) { const r = cutMr(img); if (r) return r; }
    return null;
  }
  const direct = cutMr(d);
  if (direct) return direct;
  if (ascii(d, 0, 2) === 'MZ') for (const b of findCabs(d)) { const m = mrFromCab(d, b), r = m && cutMr(m); if (r) return r; }
  return null;
}
/** file: Uint8Array einer .zip/.exe/.dmg/.mr. Liefert { mr, version } (version = null: unbekanntes Paket) oder wirft UpdateError. */
export async function extractMr(file) {
  if (file.length > LIMIT) throw new UpdateError('This file is too large to be a GE150 download');
  let mr;
  try { mr = await find(file, 0); } catch (e) { if (e instanceof UpdateError) throw e; throw damaged('The file'); }
  if (!mr) throw new UpdateError('No Mooer GE150 firmware found in this file. Choose the GE150 download from the Mooer website (.zip), or the .exe, .dmg or .mr from it.');
  const h = new Uint8Array(await crypto.subtle.digest('SHA-256', mr));
  return { mr, version: KNOWN_MR[Array.from(h, (b) => b.toString(16).padStart(2, '0')).join('')] ?? null };
}
