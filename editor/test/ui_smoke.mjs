// Rauchtest der Editor-Oberflaeche ohne Browser: DOM-Attrappe, Demo-Modus (simuliertes Geraet) starten, Poll/Presets/Tabs/Chain durchlaufen.
// Faengt Laufzeitfehler wie unbekannte Variablen oder fehlende Element-IDs ab (kein Ersatz fuer einen Test im echten Browser).
import { readFileSync } from 'node:fs';
const html = readFileSync(new URL('../index.html', import.meta.url), 'utf8');
// a0..a5, g0..g2 (+ Wertfelder ...o) werden zur Laufzeit erzeugt und gelten nicht als unbekannt
const ids = new Set([...html.matchAll(/id="([^"]+)"/g)].map((m) => m[1]));
const errors = [], els = new Map();
const mk = (id) => {
  const store = { id, children: [], dataset: {}, style: {}, value: '', textContent: '', innerHTML: '', hidden: false, checked: false, className: '', files: [] };
  const cl = { _s: new Set(), add(c) { this._s.add(c); }, remove(c) { this._s.delete(c); }, toggle(c, f) { if (f === undefined ? !this._s.has(c) : f) this._s.add(c); else this._s.delete(c); }, contains(c) { return this._s.has(c); } };
  store.classList = cl;
  const fns = { append(...n) { store.children.push(...n); }, replaceChildren(...n) { store.children = n; }, addEventListener() {}, querySelector: () => mk('q'), querySelectorAll: () => [], click() {}, dispatchEvent() {}, setAttribute() {}, appendChild(n) { store.children.push(n); }, remove() {} };
  return new Proxy(store, { get: (t, k) => (k in t ? t[k] : fns[k] ?? (k === 'options' ? [] : undefined)), set: (t, k, v) => { t[k] = v; return true; } });
};
globalThis.document = {
  getElementById: (id) => { if (!ids.has(id) && !/^[ag]\d+o?$/.test(id)) { errors.push('unknown id ' + id); } if (!els.has(id)) els.set(id, mk(id)); return els.get(id); },
  querySelectorAll: () => [], createElement: () => mk('new'), body: mk('body'), addEventListener() {},
};
globalThis.window = { addEventListener() {} };
globalThis.location = { hash: '', origin: 'http://x', pathname: '/', search: '', href: '' };
globalThis.history = { replaceState() {} };
const ls = new Map(); globalThis.localStorage = { getItem: (k) => ls.get(k) ?? null, setItem: (k, v) => ls.set(k, v) };
globalThis.sessionStorage = globalThis.localStorage;
globalThis.confirm = () => true; globalThis.prompt = () => 'Neu'; globalThis.Option = function (t, v) { return { text: t, value: v }; };
const origSI = globalThis.setInterval; const timers = [];
globalThis.setInterval = (f) => { timers.push(f); return 0; };
globalThis.fetch = async () => ({ ok: false });
Object.defineProperty(globalThis, 'navigator', { configurable: true, value: { requestMIDIAccess: async () => { throw new Error('no midi'); } } });
process.on('unhandledRejection', (e) => errors.push('unhandled: ' + (e?.stack || e)));
const pause = (ms) => new Promise((r) => setTimeout(r, ms));
await import('../js/app.js');
els.get('offDemo').onclick();                       // Demo-Modus
await pause(400);
for (let i = 0; i < 12; i++) { for (const f of timers) await f(); await pause(30); }   // poll() mehrfach (Status + Einstellungen)
const connState = els.get('connState').textContent;
console.log('connState:', JSON.stringify(connState), '| Presets in Liste:', els.get('presetList').children.length, '| edName:', els.get('edName').textContent);
console.log('demoBanner hidden:', els.get('demoBanner').hidden, '| offlineScreen hidden:', els.get('offlineScreen').hidden, '| page-edit hidden:', els.get('page-edit').hidden);
els.get('tunBtn').onclick(); await pause(50); for (let i = 0; i < 8; i++) { for (const f of timers) await f(); await pause(20); }
console.log('Tuner-Note:', els.get('tunNote').textContent, '|', els.get('tunHz').textContent);
let bad = errors.filter((e, i) => errors.indexOf(e) === i);
if (!els.get('presetList').children.length) bad.push('Preset-Liste leer');
if (!/Connected/.test(connState)) bad.push('nicht verbunden: ' + connState);
console.log(bad.length ? 'FEHLER:\n' + bad.join('\n') : 'ok   UI-Rauchtest');
process.exit(bad.length ? 1 : 0);
