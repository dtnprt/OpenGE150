// Simuliertes Geraet (GD32-SysEx + RT-OTA) fuer midi.js. Prueft Rahmenformat, Status, Set, Upload mit CRC.
import { readFileSync } from 'node:fs';
import { enc7, dec7, crc16, crc32 } from '../js/codec.js';
import { buildPack, PACK_ADDR } from '../js/pack.js';
import { parseNam } from '../js/nam.js';
import { readWav, prepareIr } from '../js/wav.js';

let fails = 0;
const ok = (c, m) => { console.log((c ? 'ok   ' : 'FAIL ') + m); if (!c) fails++; };

import * as sim from '../js/sim.js';
const { mem, flash, dev, cfg, presetMem, gdStage, simAccess } = sim;
const stub = { requestMIDIAccess: async () => simAccess() };
Object.defineProperty(globalThis, "navigator", { configurable: true, value: stub });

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
ok(fr.crc === crc32(img) && sim.installed === img.length, 'Firmware-Update: installiert, CRC bestaetigt');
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
ok(gr.crc === crc32(gimg) && sim.gdApp && crc32(sim.gdApp) === crc32(gimg), 'GD32-Update: Zwischenspeicher == Image, installiert');
ok(gr.version.minor === 99, 'GD32-Update: nach Neustart wieder verbunden, neue Version gemeldet');
ok(['Erasing', 'Writing', 'Verifying'].every((p) => gph.has(p)), 'GD32-Update: Fortschrittsphasen');
const gimg2 = gimg.slice(0, 0x1001);                       // ungerade Laenge -> mit 0xFF aufgefuellt
gr = await g.updateGd32(gimg2);
ok(sim.gdApp.length === 0x1002 && sim.gdApp[0x1001] === 0xff, 'GD32-Update: ungerade Laenge aufgefuellt, zweites Update ueber altem Inhalt');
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
ok(cf.inputLevel === 0, 'Input level: Standard 0 dB'); await g.setSetting(SET.INPUT_LEVEL, 14); cf = await g.settings(); ok(cf.inputLevel === -6, 'Input level: -6 dB');
await g.setSetting(SET.TUNER, 1); cf = await g.settings();
ok(cf.view === 2 && cf.tuner && Math.abs(cf.tuner.hz - 82.4) < 1e-9 && cf.tuner.conf === 120, 'Tuner: laeuft, Frequenz 82,4 Hz');
await g.setSetting(SET.TUNER, 0); cf = await g.settings(); ok(cf.view === 0 && cf.tuner === null, 'Tuner: beendet');
await g.setSetting(SET.STORE, 0);
const pp = await g.presetGet(3);
ok(pp.name === 'P3' && !pp.eqOff && !pp.pedalIn && pp.cabR === 0 && pp.amp[5] === 80, 'PGET: Standardpreset inkl. Zusatzfelder');
await g.presetSet(3, { ...pp, eqOff: true, pedalIn: true, pedalOn: true, cabR: 4 });
const p2 = await g.presetGet(3);
ok(p2.eqOff && p2.pedalIn && p2.pedalOn && !pp.pedalOn && p2.cabR === 4 && p2.name === 'P3', 'PSET/PGET: EQ aus, Pedal-Ziel Eingang, CAB R roundtrip');
process.exit(fails ? 1 : 0);
