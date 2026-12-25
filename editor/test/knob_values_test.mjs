// Regler der Seite gegen die GD32-Firmware: Reihenfolge, Namen, Parameter und angezeigte Werte 0..100.
import { readFileSync } from 'node:fs';
let fails = 0; const ok = (c, m) => { console.log((c ? 'ok   ' : 'FAIL ') + m); if (!c) fails++; };
const app = readFileSync(new URL('../js/app.js', import.meta.url), 'utf8'), fw = readFileSync(new URL('../../firmware_gd32/src/main.c', import.meta.url), 'utf8');
const part = app.slice(app.indexOf('const dB ='), app.indexOf('// Stored in the preset'));
const KNOBS = new Function('BLK', part + 'return KNOBS;')({ AMP: 2, NS: 4 });
const lbl = [...fw.match(/knob_lbl\[6\] = \{([^}]+)\}/)[1].matchAll(/"([^"]+)"/g)].map((m) => m[1]), par = fw.match(/knob_par\[6\] = \{([^}]+)\}/)[1].split(',').map(Number);
ok(KNOBS.map((k) => k.label).join() === lbl.join(), 'Namen/Reihenfolge: ' + lbl.join(' '));
ok(KNOBS.map((k) => k.par + (k.blk === 4 ? 6 : 0)).join() === par.join(), 'Parameter: ' + par.join(' '));
const dev = (p, v) => p === 6 ? `-${80 - Math.trunc((v * 60) / 100)}dB` : p === 5 ? (Math.trunc((v * 36) / 100) === 36 ? '0dB' : `-${36 - Math.trunc((v * 36) / 100)}dB`) : String(v);   // draw_knob_ex
let bad = []; KNOBS.forEach((k, i) => { for (let v = 0; v <= 100; v++) if (k.fmt(v) !== dev(par[i], v)) bad.push(`${k.label} ${v}: ${k.fmt(v)} / ${dev(par[i], v)}`); });
ok(!bad.length, 'angezeigte Werte 0..100 gleich ' + bad.slice(0, 3)); process.exit(fails ? 1 : 0);
