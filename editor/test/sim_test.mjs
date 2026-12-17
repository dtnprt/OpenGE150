// Simuliertes Geraet (GD32-SysEx + RT-OTA) fuer midi.js. Prueft Rahmenformat, Status, Set, Upload mit CRC.
import { readFileSync } from 'node:fs';
import { enc7, dec7, crc16, crc32 } from '../js/codec.js';
import { buildPack, PACK_ADDR } from '../js/pack.js';
import { parseNam } from '../js/nam.js';
import { readWav, prepareIr } from '../js/wav.js';

let fails = 0;
const ok = (c, m) => { console.log((c ? 'ok   ' : 'FAIL ') + m); if (!c) fails++; };

// ---- Geraetezustand ----
const mem = new Uint8Array(0x280000).fill(0xff);          // Flash ab 0x60000000 (bis Ende Zwischenspeicher)
const flash = mem.subarray(PACK_ADDR, 0x100000);          // Benutzerbereich ab PACK_ADDR
let installed = 0;
const dev = { amp: { on: 1, type: 0, p: [50, 50, 50, 50, 50, 80] }, cab: { on: 1, type: 0 }, ns: { on: 0, p: [40, 35, 60] }, names: ['A', 'B'], irs: ['IR1'] };
const HDR = [0xf0, 0x7d, 0x4f, 0x47];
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
const GD_MAX = 0x3c000, gdStage = new Uint8Array(GD_MAX).fill(0xff); let gdApp = null, gdVer = [4, 0];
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
const cfg = { eq: 1, cabR: 0, pedIn: 0, flags: 0, ch: 0, pedMode: 0, view: 0, nCab: 1, tun: null };
const presetMem = Array.from({ length: 32 }, (_, i) => ({ name: ('P' + i).padEnd(16, ' '), core: [1, 0, 1, 0, 0, 50, 50, 50, 50, 50, 80, 40, 35, 60], rsv: [0, 0] }));
function gdCfg(cmd, d) {
  if (cmd === 0x16) return reply(0x56, [cfg.eq, cfg.cabR, cfg.pedIn, cfg.flags, cfg.ch, cfg.pedMode, cfg.view, cfg.nCab, ...(cfg.tun ? [(cfg.tun.hz10 >> 7) & 127, cfg.tun.hz10 & 127, cfg.tun.conf, 1] : [0, 0, 0, 0])]);
  if (cmd === 0x17) {
    const [id, hi, lo] = d, v = (hi << 7) | lo; let st = 0;
    const flag = (bit) => { if (v) cfg.flags &= ~bit; else cfg.flags |= bit; };
    if (id === 0) cfg.eq = v ? 1 : 0; else if (id === 1) { if (v > cfg.nCab) st = 1; else cfg.cabR = v; }
    else if (id === 2) cfg.pedIn = v ? 1 : 0; else if (id === 3) flag(1); else if (id === 4) flag(2); else if (id === 5) flag(4);
    else if (id === 6) { dev.cab.on = v ? 1 : 0; if (v) cfg.flags &= ~8; else cfg.flags |= 8; }
    else if (id === 7) { if (v) cfg.flags |= 16; else cfg.flags &= ~16; }
    else if (id === 8) { if (v > 16) st = 1; else cfg.ch = v; }
    else if (id === 9) { cfg.view = v ? 2 : 0; cfg.tun = v ? { hz10: 824, conf: 120 } : null; }
    else if (id !== 10) st = 1;
    return reply(0x57, [st]);
  }
  if (cmd === 0x04) { const p = presetMem[d[0]]; return reply(0x44, [...Buffer.from(p.name), ...p.core, p.rsv[0], p.rsv[1]]); }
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
  if (cmd === 0x03) return reply(0x43, [...Buffer.from(d[0] === 0 ? dev.names[d[1]] : dev.irs[d[1]])]);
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
Object.defineProperty(globalThis, "navigator", { configurable: true, value: { requestMIDIAccess: async () => ({
  inputs: new Map([['i', { name: 'OpenGE150 MIDI', open: async () => {}, set onmidimessage(f) { listener = f; } }]]),
  outputs: new Map([['o', { name: 'OpenGE150 MIDI', open: async () => {}, send: (d) => { const r = gd32(Uint8Array.from(d)); setTimeout(() => listener({ data: r }), 1); } }]]),
}) } });

const { Ge150, BLK } = await import('../js/midi.js');
const g = new Ge150();
const v = await g.connect();
ok(v.major === 4 && v.minor === 0, 'PING liefert v4.0');
let s = await g.status();
ok(s.rtOk && s.hasModel && s.nAmp === 2 && s.nCab === 1, 'STATUS: rt ok, Modell, 2 Modelle, 1 IR');
ok(Math.abs(s.inDb - (80 * 60 / 127 - 60)) < 1e-9 && s.amp[5] === 80 && s.gate[1] === 35 && s.pedal === 4095, 'STATUS: Pegel, Parameter, Pedalwert');
ok((await g.name(0, 1)) === 'B' && (await g.name(1, 0)) === 'IR1', 'NAME');
await g.set(BLK.AMP, 3, 77); await g.set(BLK.NS, 0, 1); await g.set(BLK.CAB, 1, 0);
s = await g.status();
ok(s.amp[1] === 77 && s.gateOn && s.cabType === 0, 'SET wirkt (Bass 77, Gate an)');
const info = await g.info();
ok(info.jedec === 0x1640ef && info.userStart === PACK_ADDR && info.userEnd === 0x100000, `RT INFO (JEDEC ${info.jedec.toString(16)})`);

const r = '../'; const base = new URL('../../', import.meta.url).pathname;
const nam = parseNam(readFileSync(base + 'demo/A2.nam', 'utf8'), 'A2');
const wb = readFileSync(base + 'demo/demo_cab.wav'); const ir = prepareIr(readWav(wb.buffer.slice(wb.byteOffset, wb.byteOffset + wb.byteLength)));
const pack = buildPack([{ name: 'A2', weights: nam.weights, trimDb: nam.trimDb }], [{ name: 'Cab', taps: ir.taps, norm: ir.norm }]);
const phases = new Set();
const res = await g.upload(pack, (p) => phases.add(p));
ok(res.nModels === 1 && res.nIrs === 1, 'Upload: APPLY-Antwort');
ok(Buffer.compare(Buffer.from(flash.subarray(0, pack.length)), Buffer.from(pack)) === 0, 'Upload: Flash-Inhalt identisch zum Paket');
ok(['Erasing', 'Writing', 'Verifying'].every((p) => phases.has(p)), 'Upload: Fortschrittsphasen');
// ---- RT-Firmware ueber USB ----
const img = new Uint8Array(0x9000).fill(0xa5);
img.set([0x46, 0x43, 0x46, 0x42]); img.set([0xd1, 0, 0x20, 0x41], 0x1000);
new DataView(img.buffer).setUint32(0x2000, 0x20050000, true); new DataView(img.buffer).setUint32(0x2004, 0x60002201, true);
ok(Ge150.checkFirmware(img) === null, 'Firmware-Image plausibel');
const bad1 = img.slice(); bad1[0] = 0; ok(Ge150.checkFirmware(bad1) !== null, 'Image ohne FCFB abgelehnt');
const bad2 = img.slice(); new DataView(bad2.buffer).setUint32(0x2004, 0x60000100, true); ok(Ge150.checkFirmware(bad2) !== null, 'Image mit falschem Reset-Vektor abgelehnt');
ok(Ge150.checkFirmware(img.subarray(0, 0x100)) !== null, 'zu kleines Image abgelehnt');
const fphases = new Set();
const fr = await g.updateFirmware(img, (p) => fphases.add(p));
ok(fr.crc === crc32(img) && installed === img.length, 'Firmware-Update: installiert, CRC bestaetigt');
ok(Buffer.compare(Buffer.from(mem.subarray(0, img.length)), Buffer.from(img)) === 0, 'Firmware-Update: Flash-Inhalt identisch');
ok(['Erasing', 'Writing', 'Verifying'].every((p) => fphases.has(p)), 'Firmware-Update: Fortschrittsphasen');
// ---- GD32-Selbstupdate ----
const gimg = new Uint8Array(0x2000).map((_, i) => (i * 7 + 3) & 255);
const gdv = new DataView(gimg.buffer); gdv.setUint32(0, 0x20010000, true); [1, 2, 3].forEach((k) => gdv.setUint32(4 * k, 0x08004101 + 8 * k, true));
ok(Ge150.checkGd32Firmware(gimg) === null, 'GD32-Image plausibel');
const gb1 = gimg.slice(); gdv.setUint32.call(new DataView(gb1.buffer), 0, 0x08000000, true); ok(Ge150.checkGd32Firmware(gb1) !== null, 'GD32-Image mit falschem Stackpointer abgelehnt');
const gb2 = gimg.slice(); new DataView(gb2.buffer).setUint32(4, 0x08000101, true); ok(Ge150.checkGd32Firmware(gb2) !== null, 'GD32-Image mit Reset-Vektor ausserhalb abgelehnt');
ok(Ge150.checkGd32Firmware(new Uint8Array(0x50)) !== null && Ge150.checkGd32Firmware(new Uint8Array(0x50000)) !== null, 'zu kleines/grosses GD32-Image abgelehnt');
g.restartDelay = 5;
const gph = new Set();
gdStage.fill(0x00, 0, 300);                                // Altlast im Zwischenspeicher: muss vom FWERASE geloescht werden
let gr = await g.updateGd32(gimg, (p) => gph.add(p));
ok(gr.crc === crc32(gimg) && gdApp && crc32(gdApp) === crc32(gimg), 'GD32-Update: Zwischenspeicher == Image, installiert');
ok(gr.version.minor === 99, 'GD32-Update: nach Neustart wieder verbunden, neue Version gemeldet');
ok(['Erasing', 'Writing', 'Verifying'].every((p) => gph.has(p)), 'GD32-Update: Fortschrittsphasen');
const gimg2 = gimg.slice(0, 0x1001);                       // ungerade Laenge -> mit 0xFF aufgefuellt
gr = await g.updateGd32(gimg2);
ok(gdApp.length === 0x1002 && gdApp[0x1001] === 0xff, 'GD32-Update: ungerade Laenge aufgefuellt, zweites Update ueber altem Inhalt');
// ---- Einstellungen, Tuner, Preset-Zusatzfelder ----
let cf = await g.settings();
ok(cf.eqOn && cf.cabR === 0 && !cf.pedalIn && !cf.midiSendOff && cf.midiCh === 0 && cf.view === 0 && cf.tuner === null, 'SGET: Anfangszustand');
const { SET } = await import('../js/midi.js');
await g.setSetting(SET.EQ, 0); await g.setSetting(SET.CAB_R, 1); await g.setSetting(SET.PEDAL_TARGET, 1);
await g.setSetting(SET.MIDI_SEND, 0); await g.setSetting(SET.MIDI_CC, 0); await g.setSetting(SET.BIG_DISPLAY, 1); await g.setSetting(SET.MIDI_CH, 16);
cf = await g.settings();
ok(!cf.eqOn && cf.cabR === 1 && cf.pedalIn && cf.midiSendOff && !cf.midiRecvOff && cf.midiCcOff && cf.bigDisplay && cf.midiCh === 16, 'SSET: EQ, CAB R, Pedal-Ziel, MIDI, Grossanzeige, Kanal');
await g.setSetting(SET.CAB_GLOBAL, 0); cf = await g.settings(); ok(cf.cabOff, 'SSET: Cab global aus');
let rejected = false; try { await g.setSetting(SET.CAB_R, 5); } catch { rejected = true; } ok(rejected, 'SSET: CAB R ausserhalb abgelehnt');
await g.setSetting(SET.TUNER, 1); cf = await g.settings();
ok(cf.view === 2 && cf.tuner && Math.abs(cf.tuner.hz - 82.4) < 1e-9 && cf.tuner.conf === 120, 'Tuner: laeuft, Frequenz 82,4 Hz');
await g.setSetting(SET.TUNER, 0); cf = await g.settings(); ok(cf.view === 0 && cf.tuner === null, 'Tuner: beendet');
await g.setSetting(SET.STORE, 0);
const pp = await g.presetGet(3);
ok(pp.name === 'P3' && !pp.eqOff && !pp.pedalIn && pp.cabR === 0 && pp.amp[5] === 80, 'PGET: Standardpreset inkl. Zusatzfelder');
await g.presetSet(3, { ...pp, eqOff: true, pedalIn: true, cabR: 4 });
const p2 = await g.presetGet(3);
ok(p2.eqOff && p2.pedalIn && p2.cabR === 4 && p2.name === 'P3', 'PSET/PGET: EQ aus, Pedal-Ziel Eingang, CAB R roundtrip');
process.exit(fails ? 1 : 0);
