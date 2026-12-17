// Vergleich: JS-Paketbau gegen tools/make_pack.py (Python) mit Demo-Modell und Demo-IR
import { readFileSync, writeFileSync } from 'node:fs';
import { execFileSync } from 'node:child_process';
import { parseNam } from '../js/nam.js';
import { readWav, prepareIr } from '../js/wav.js';
import { buildPack } from '../js/pack.js';
import { enc7, dec7, crc16, crc32 } from '../js/codec.js';

const root = new URL('../../', import.meta.url).pathname;
let fails = 0;
const ok = (c, m) => { console.log((c ? 'ok   ' : 'FAIL ') + m); if (!c) fails++; };

// Codec
const rnd = Uint8Array.from({ length: 301 }, (_, i) => (i * 73 + 11) & 0xff);
ok(Buffer.compare(dec7(enc7(rnd)), rnd) === 0, 'enc7/dec7 Rundlauf');
ok(crc16(Buffer.from('123456789')) === 0x29b1, 'crc16 CCITT-FALSE Pruefwert');
ok(crc32(Buffer.from('123456789')) === 0xcbf43926, 'crc32 Pruefwert');

// Paket
const nam = parseNam(readFileSync(root + 'demo/A2.nam', 'utf8'), 'NAM A2 Demo');
const wb = readFileSync(root + 'demo/demo_cab.wav');
const wav = readWav(wb.buffer.slice(wb.byteOffset, wb.byteOffset + wb.byteLength));
const ir = prepareIr(wav);
const js = buildPack([{ name: 'NAM A2 Demo', weights: nam.weights, trimDb: nam.trimDb }], [{ name: 'Demo Cab', taps: ir.taps, norm: ir.norm }]);
const py = root + 'demo/demo_pack.bin';
const ref = readFileSync(py);
ok(js.length === ref.length, `Laenge ${js.length} == ${ref.length}`);
let diff = 0, first = -1;
for (let i = 0; i < Math.min(js.length, ref.length); i++) if (js[i] !== ref[i]) { diff++; if (first < 0) first = i; }
ok(diff === 0, `Paket byteidentisch zu make_pack.py (${diff} Abweichungen${first >= 0 ? ', erste bei ' + first : ''})`);

// Fehlerfaelle
try { parseNam('{"architecture":"LSTM"}'); ok(false, 'LSTM muss abgelehnt werden'); } catch (e) { ok(/architecture/i.test(e.message), 'LSTM abgelehnt: ' + e.message); }
try { parseNam('kein json'); ok(false, 'Muell muss abgelehnt werden'); } catch (e) { ok(/JSON/.test(e.message), 'Kein JSON abgelehnt'); }
process.exit(fails ? 1 : 0);
