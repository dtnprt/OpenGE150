// Simuliertes Geraet (GD32-SysEx + RT-OTA), wie firmware_gd32/src/main.c und firmware/src/ota.c. Wird vom Demo-Modus des Editors
// und von test/sim_test.mjs benutzt. Der Zustand ist modulweit (ein simuliertes Geraet).
import { enc7, dec7, crc16, crc32 } from './codec.js';
import { PACK_ADDR } from './pack.js';

// ---- Geraetezustand ----
export const mem = new Uint8Array(0x280000).fill(0xff);          // Flash ab 0x60000000 (bis Ende Zwischenspeicher)
export const flash = mem.subarray(PACK_ADDR, 0x100000);          // Benutzerbereich ab PACK_ADDR
export let installed = 0;
export const dev = { amp: { on: 1, type: 0, p: [50, 50, 50, 50, 50, 80] }, cab: { on: 1, type: 0 }, ns: { on: 0, p: [40, 35, 60] }, names: ['A', 'B'], irs: ['IR1'] };
const HDR = [0xf0, 0x7d, 0x4f, 0x47];
const ascii = (t) => [...String(t)].map((c) => c.charCodeAt(0) & 0x7f);      // no Buffer: this also runs in the browser
const reply = (cmd, data = []) => Uint8Array.from([...HDR, cmd, ...data, 0xf7]);
function rtHandle(f) {
  const cmd = f[1], n = f[2] | (f[3] << 8), p = f.subarray(4, 4 + n);
  if (crc16(f.subarray(1, 4 + n)) !== (f[4 + n] | (f[5 + n] << 8))) throw new Error('CRC am RT falsch');
  const u32 = (o) => (p[o] | (p[o + 1] << 8) | (p[o + 2] << 16) | (p[o + 3] << 24)) >>> 0;
  let body = [0];
  if (cmd === 0x01) body = [0, 2, 0xef, 0x40, 0x16, 0, ...[PACK_ADDR, 0x100000].flatMap((v) => [v & 255, (v >> 8) & 255, (v >> 16) & 255, v >>> 24]), 0, 0, 0, ...[0x200000, 0x280000].flatMap((v) => [v & 255, (v >> 8) & 255, (v >> 16) & 255, v >>> 24])];
  if (cmd === 0x10) { const a = u32(0); mem.fill(0xff, a, a + 4096); }
  if (cmd === 0x11) { const a = u32(0); mem.set(p.subarray(4), a); }
  if (cmd === 0x12) { const a = u32(0), l = u32(4), c = crc32(mem.subarray(a, a + l)); body = [0, c & 255, (c >> 8) & 255, (c >> 16) & 255, c >>> 24]; }
  if (cmd === 0x14) { const l = u32(0), c = u32(4); if (crc32(mem.subarray(0x200000, 0x200000 + l)) !== c) body = [0xfa]; else { mem.set(mem.subarray(0x200000, 0x200000 + l), 0); installed = l; } }
  if (cmd === 0x13) body = [0, 1, 1];
  const out = [0xfd, 0x80 | cmd, body.length & 255, body.length >> 8, ...body];
  const c = crc16(out.slice(1)); out.push(c & 255, c >> 8);
  return Uint8Array.from(out);
}
// GD32-Selbstupdate: Zwischenspeicher mit Flash-Semantik (nur 1->0 Bits, Loeschen = 0xFF), wie in firmware_gd32/src/main.c
export const GD_MAX = 0x3c000, gdStage = new Uint8Array(GD_MAX).fill(0xff); export let gdApp = null, gdVer = [4, 0];
function gdFw(cmd, p) {
  const u32 = (o) => (p[o] | (p[o + 1] << 8) | (p[o + 2] << 16) | (p[o + 3] << 24)) >>> 0;
  const raw = (st) => reply(cmd + 0x40, [st]);
  const encd = (a) => reply(cmd + 0x40, [...enc7(Uint8Array.from(a))]);
  if (cmd === 0x30) return encd([0, 1, 0x00, 0x00, 0x04, 0x08, GD_MAX & 255, (GD_MAX >> 8) & 255, (GD_MAX >> 16) & 255, GD_MAX >>> 24, ...gdVer]);
  if (cmd === 0x34) { gdStage.fill(0xff, 0, Math.min(GD_MAX, Math.ceil(u32(0) / 2048) * 2048)); return raw(0); }
  if (cmd === 0x31) {
    const off = u32(0), dat = p.subarray(4);
    for (let i = 0; i < dat.length; i++) { if (gdStage[off + i] !== 0xff && gdStage[off + i] !== dat[i]) return raw(2); }
    gdStage.set(dat, off); return raw(0);
  }
  if (cmd === 0x32) { const c = crc32(gdStage.subarray(0, u32(0))); return encd([0, c & 255, (c >> 8) & 255, (c >> 16) & 255, c >>> 24]); }
  if (cmd === 0x33) {
    const l = u32(0), c = u32(4);
    if (crc32(gdStage.subarray(0, l)) !== c) return raw(4);
    gdApp = gdStage.slice(0, l); gdVer = [0, 99]; return raw(0);
  }
  return reply(0x7f, [cmd]);
}
// Einstellungen + Presets (wie firmware_gd32/src/main.c: SGET 16 / SSET 17, PGET 04 / PSET 12 mit rsv-Bytes)
export const cfg = { eq: 1, cabR: 0, pedIn: 0, flags: 0, ch: 0, pedMode: 0, view: 0, nCab: 1, tun: null, trim: 20 };
export const presetMem = Array.from({ length: 32 }, (_, i) => ({ name: ('P' + i).padEnd(16, ' '), core: [1, 0, 1, 0, 0, 50, 50, 50, 50, 50, 80, 40, 35, 60], rsv: [0, 0] }));
function gdCfg(cmd, d) {
  if (cmd === 0x16) return reply(0x56, [cfg.eq, cfg.cabR, cfg.pedIn, cfg.flags, cfg.ch, cfg.pedMode, cfg.view, cfg.nCab, ...(cfg.tun ? [(cfg.tun.hz10 >> 7) & 127, cfg.tun.hz10 & 127, cfg.tun.conf, 1] : [0, 0, 0, 0]), cfg.trim]);
  if (cmd === 0x17) {
    const [id, hi, lo] = d, v = (hi << 7) | lo; let st = 0;
    const flag = (bit) => { if (v) cfg.flags &= ~bit; else cfg.flags |= bit; };
    if (id === 0) cfg.eq = v ? 1 : 0; else if (id === 1) { if (v > cfg.nCab) st = 1; else cfg.cabR = v; }
    else if (id === 2) cfg.pedIn = v ? 1 : 0; else if (id === 3) flag(1); else if (id === 4) flag(2); else if (id === 5) flag(4);
    else if (id === 6) { dev.cab.on = v ? 1 : 0; if (v) cfg.flags &= ~8; else cfg.flags |= 8; }
    else if (id === 7) { if (v) cfg.flags |= 16; else cfg.flags &= ~16; }
    else if (id === 8) { if (v > 16) st = 1; else cfg.ch = v; }
    else if (id === 9) { cfg.view = v ? 2 : 0; cfg.tun = v ? { hz10: 824, conf: 120 } : null; }
    else if (id === 11) { if (v > 40) st = 1; else cfg.trim = v; }
    else if (id !== 10) st = 1;
    return reply(0x57, [st]);
  }
  if (cmd === 0x04) { const p = presetMem[d[0]]; return reply(0x44, [...ascii(p.name), ...p.core, p.rsv[0], p.rsv[1]]); }
  if (cmd === 0x12) { const i = d[0], body = [...d.subarray(1)]; presetMem[i] = { name: String.fromCharCode(...body.slice(0, 16)), core: body.slice(16, 30), rsv: body.length >= 32 ? [body[30], body[31]] : [0, 0] }; return reply(0x52, [0]); }
  return null;
}
function gd32(msg) {
  const cmd = msg[4], d = msg.subarray(5, msg.length - 1);
  if (cmd === 0x01) return reply(0x41, gdVer);
  if (cmd === 0x02) {
    const w = (v) => [v >> 7, v & 127];
    return reply(0x42, [1, 80, 100, 1 | 4 | 8, dev.amp.on, dev.amp.type, dev.cab.on, dev.cab.type, dev.ns.on, 2, 1, 100, 0, 31, 127, ...dev.amp.p.flatMap(w), ...dev.ns.p.flatMap(w)]);
  }
  if (cmd === 0x03) return reply(0x43, [...ascii(d[0] === 0 ? dev.names[d[1]] : dev.irs[d[1]])]);
  if (cmd === 0x10) {
    const [b, par, hi, lo] = d, v = (hi << 7) | lo, t = b === 2 ? dev.amp : b === 3 ? dev.cab : dev.ns;
    if (par === 0) t.on = v; else if (par === 1) t.type = v; else t.p[par - 2] = v;
    return reply(0x50, [0]);
  }
  { const r = gdCfg(cmd, d); if (r) return r; }
  if (cmd === 0x20) { const f = dec7(d); return reply(0x21, [...enc7(rtHandle(f))]); }
  if (cmd >= 0x30 && cmd <= 0x34) return gdFw(cmd, dec7(d));
  return reply(0x7f, [cmd]);
}
let listener = null;
/** Gleiche Form wie das Ergebnis von navigator.requestMIDIAccess(): ein Ein-/Ausgang "OpenGE150 MIDI (Demo)". */
export function simAccess() {
  return {
    inputs: new Map([['i', { name: 'OpenGE150 MIDI', open: async () => {}, set onmidimessage(f) { listener = f; } }]]),
    outputs: new Map([['o', { name: 'OpenGE150 MIDI', open: async () => {}, send: (d) => { const r = gd32(Uint8Array.from(d)); setTimeout(() => listener && listener({ data: r }), 1); } }]]),
  };
}

/** Demo-Modus: Anzeigenamen und Version des simulierten Geraets setzen. */
export function simSetup({ version = [0, 23], models = ['Demo Clean', 'Demo Crunch'], irs = ['Demo Cab 1', 'Demo Cab 2'] } = {}) {
  gdVer = version; dev.names = models; dev.irs = irs; cfg.nCab = irs.length;
}
