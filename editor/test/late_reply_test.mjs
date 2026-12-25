// Verspaetete Antworten (nach Zeitueberschreitung) duerfen nie der naechsten Anfrage zugeordnet werden.
const { Ge150 } = await import(process.argv[2] || '../js/midi.js');
let fails = 0; const ok = (c, m) => { console.log((c ? 'ok   ' : 'FAIL ') + m); if (!c) fails++; };
const H = [0xf0, 0x7d, 0x4f, 0x47], inp = { name: 'OpenGE150 MIDI', state: 'connected' };
let free = 0, slow = {};                                              // slow[n] = Dauer der n-ten PGET/STATUS-Anfrage in ms; Antworten in Reihenfolge
let n = 0;
const out = { name: 'OpenGE150 MIDI', state: 'connected', send(d) {
  const c = d[4]; let r;
  if (c === 0x01) r = [0x41, 0, 22];
  else if (c === 0x02) r = [0x42, ...Array(36).fill(0)];
  else if (c === 0x04) r = [0x44, ...Buffer.from(`P${d[5]}`.padEnd(16)), ...Array(16).fill(0)];
  else r = [0x7f, c];
  const t = Math.max(free, Date.now()) + (c === 0x01 ? 0 : slow[n++] ?? 0); free = t;
  setTimeout(() => inp.onmidimessage({ data: Uint8Array.from([...H, ...r, 0xf7]) }), t - Date.now());
} };
const g = new Ge150();
await g.connect({ inputs: new Map([[1, inp]]), outputs: new Map([[1, out]]) });
const run = async (label, s, status) => {
  n = 0; slow = s; let err = null, names = [];
  if (status) g.status().catch(() => {});
  try { for (let i = 0; i < 6; i++) names.push((await g.presetGet(i)).name); } catch (e) { err = e.message; }
  ok(!err && names.join() === 'P0,P1,P2,P3,P4,P5', `${label}: ${err || names.join()}`);
  await new Promise((r) => setTimeout(r, 300));
};
await run('normal', {}, true);
await run('STATUS zu spaet, danach PGET', { 0: 1300 }, true);
await run('PGET zu spaet, Namen nicht verschoben', { 2: 1800 }, false);
// Funkpause: trotz Abfrage alle 100 ms muss das Geraet > 400 ms Ruhe sehen
{ const sent = []; const o = out.send; out.send = (d) => { sent.push(Date.now()); o(d); };
  n = 0; slow = {}; const iv = setInterval(() => g.status().catch(() => {}), 100);
  await new Promise((r) => setTimeout(r, 500)); const before = Math.max(...sent.slice(1).map((t, i) => t - sent[i]));
  await g.quiet(1500); await new Promise((r) => setTimeout(r, 300)); clearInterval(iv);
  const gap = Math.max(...sent.slice(1).map((t, i) => t - sent[i]));
  ok(before < 400 && gap >= 1400, `Funkpause: vorher max. ${before} ms, danach ${gap} ms`); }
process.exit(fails ? 1 : 0);
