// editor/midi.html gegen die GD32-Firmware: dieselben CC-Nummern, Funktionen und Richtungen wie in main.c.
import { readFileSync } from 'node:fs';
let fails = 0; const ok = (c, m) => { console.log((c ? 'ok   ' : 'FAIL ') + m); if (!c) fails++; };
const fw = readFileSync(new URL('../../firmware_gd32/src/main.c', import.meta.url), 'utf8'), html = readFileSync(new URL('../midi.html', import.meta.url), 'utf8');
const cc = html.slice(html.indexOf('id="cc"'), html.indexOf('</table>', html.indexOf('id="cc"')));
const rows = [...cc.matchAll(/<tr><td>(\d+)<\/td><td>(.*?)<\/td><td>(.*?)<\/td><td>(yes|no)<\/td><td>(yes|no)<\/td>/g)].map((m) => ({ n: +m[1], name: m[2], rx: m[4] === 'yes', tx: m[5] === 'yes' }));
const fn = (n) => { const i = fw.search(new RegExp(`^static void ${n}\\([^;{]*\\) \\{`, 'm')); return fw.slice(i, fw.indexOf('\n}', i)); };
const poll = fn('midi_poll'), out = fn('midi_cc_out');
const evalC = (s, v) => new Function(...Object.keys(v), 'return ' + s.replace(/(\d)u\b/g, '$1'))(...Object.values(v));
const conds = [...poll.matchAll(/if \((\(?c >= 20.*?|c >= 25.*?|\(c == 29.*?)\) \{/g)].map((m) => m[1]); ok(conds.length === 3, 'drei CC-Gruppen in midi_poll gefunden');
const rx = [...Array(128).keys()].filter((c) => conds.some((e) => evalC(e, { c, n_amp: 1, n_cab: 1 }))), ex = out.match(/\(uint8_t\)\((knob == 5.*?)\), \(uint8_t\)/)[1];
const tx = [...[0, 1, 2, 3, 4, 5].map((knob) => evalC(ex, { knob })), 7].sort((a, b) => a - b);
ok(/usb_midi_send\(0xB0, 7,/.test(fw), 'Master-Poti sendet CC 7');
ok(rows.filter((r) => r.rx).map((r) => r.n).join() === rx.join(), 'Empfang: ' + rx); ok(rows.filter((r) => r.tx).map((r) => r.n).join() === tx.join(), 'Senden: ' + tx);
const lbl = [...fw.match(/knob_lbl\[6\] = \{([^}]+)\}/)[1].matchAll(/"([^"]+)"/g)].map((m) => m[1].toLowerCase());
ok([20, 21, 22, 23, 24, 31].every((n, k) => rows.find((r) => r.n === n).name.toLowerCase().includes(lbl[k])), 'Reglernamen: ' + lbl);
const sw = poll.match(/c == 25 \? (\w+) : \(c == 26 \? (\w+) : \(c == 27 \? (\w+) : (\w+)\)\)/).slice(1), nm = { B_NS: 'gate', B_EQ: 'EQ', B_AMP: 'Amp', B_CAB: 'Cab' };
ok(sw.every((b, i) => rows.find((r) => r.n === 25 + i).name.includes(nm[b])), 'Schalter 25-28: ' + sw); ok(/N_PRESETS 32\b/.test(fw) && html.includes('<td>0-31</td><td>Preset 1-32</td>'), '32 Presets');
process.exit(fails ? 1 : 0);
