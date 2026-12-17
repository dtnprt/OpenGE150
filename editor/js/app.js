import { Ge150, BLK, SET, DeviceError, midiSupported } from './midi.js';
import { parseNam, NamError } from './nam.js';
import { readWav, prepareIr, WavError } from './wav.js';
import { buildPack, MAX_PROFILES, PACK_ADDR, USER_END } from './pack.js';
import * as t3k from './tone3000.js';
import { HID_FILTER, HidUpdater, flashGd32, parseMr, restoreOriginal } from './update.js';

const $ = (id) => document.getElementById(id);
const dev = new Ge150();
let st = null, busy = false, namesKey = '', uploading = false;
const lastEdit = {};

// ---------- Hinweise ----------
function log(msg) {
  const el = $('log'), t = new Date().toLocaleTimeString();
  el.textContent += `${t}  ${msg}\n`;
  if (el.textContent.length > 20000) el.textContent = el.textContent.slice(-12000);
  el.scrollTop = el.scrollHeight; $('logLast').textContent = msg;
}
function notice(msg, kind = 'error') { const n = $('notice'); n.textContent = msg; n.className = kind === 'info' ? 'info' : ''; n.hidden = !msg; if (msg) log((kind === 'info' ? '' : 'ERROR: ') + msg.split('\n')[0]); }
const fail = (e) => { console.error(e); notice(e.message || String(e)); };

// ---------- Bibliothek (im Browser gespeichert) ----------
const b64 = (u8) => btoa(String.fromCharCode(...u8));
const unb64 = (s) => Uint8Array.from(atob(s), (c) => c.charCodeAt(0));
let lib = { models: [], irs: [] };
try { lib = JSON.parse(localStorage.getItem('ge150_lib')) || lib; } catch { /* leer */ }
const saveLib = () => { try { localStorage.setItem('ge150_lib', JSON.stringify(lib)); } catch { notice('The library could not be saved in the browser (storage full?)'); } };

function addModel(m) {
  if (lib.models.length >= MAX_PROFILES) throw new Error(`Maximal ${MAX_PROFILES} Modelle`);
  lib.models.push({ name: m.name.slice(0, 39), w: b64(new Uint8Array(m.weights.buffer)), trimDb: m.trimDb, loud: m.loudness });
}
function addIr(name, ir) {
  if (lib.irs.length >= MAX_PROFILES) throw new Error(`Maximal ${MAX_PROFILES} IRs`);
  lib.irs.push({ name: name.slice(0, 39), t: b64(new Uint8Array(ir.taps.buffer)), norm: ir.norm });
}

function renderLib() {
  const row = (kind, i, name, info, n) => {
    const li = document.createElement('li');
    li.innerHTML = `<span class="n"></span><small>${info}</small><button data-a="up">↑</button><button data-a="down">↓</button><button data-a="ren">Name</button><button data-a="del">✕</button>`;
    li.querySelector('.n').textContent = `${i + 1}. ${name}`;
    li.onclick = (e) => {
      const a = e.target.dataset?.a; if (!a) return;
      const arr = lib[kind];
      if (a === 'del') arr.splice(i, 1);
      if (a === 'up' && i > 0) [arr[i - 1], arr[i]] = [arr[i], arr[i - 1]];
      if (a === 'down' && i < arr.length - 1) [arr[i + 1], arr[i]] = [arr[i], arr[i + 1]];
      if (a === 'ren') { const nn = prompt('Neuer Name (max. 39 Zeichen)', arr[i].name); if (nn) arr[i].name = nn.slice(0, 39); }
      saveLib(); renderLib();
    };
    return li;
  };
  for (const [kind, ul, cnt] of [['models', $('listModels'), $('cntModels')], ['irs', $('listIrs'), $('cntIrs')]]) {
    ul.replaceChildren();
    lib[kind].forEach((x, i) => ul.append(row(kind, i, x.name, kind === 'models' ? `Trim ${x.trimDb >= 0 ? '+' : ''}${x.trimDb.toFixed(1)} dB` : '560 Taps')));
    if (!lib[kind].length) ul.innerHTML = '<li class="empty">leer</li>';
    cnt.textContent = `(${lib[kind].length}/${MAX_PROFILES})`;
  }
  let size = 0;
  try { size = currentPack().length; } catch { /* too large */ }
  $('packInfo').textContent = lib.models.length || lib.irs.length ? `Pack: ${(size / 1024).toFixed(1)} KB of ${((USER_END - PACK_ADDR) / 1024).toFixed(0)} KB` : 'Nothing in the library yet.';
  $('btnUpload').disabled = !dev.connected || uploading || !lib.models.length;
}

function currentPack() {
  const models = lib.models.map((m) => ({ name: m.name, weights: new Float32Array(unb64(m.w).buffer), trimDb: m.trimDb }));
  const irs = lib.irs.map((r) => ({ name: r.name, taps: new Float32Array(unb64(r.t).buffer), norm: r.norm }));
  return buildPack(models, irs);
}

async function addNamText(text, name) { addModel(parseNam(text, name)); }
async function addFiles(files, kind) {
  const errs = [];
  for (const f of files) {
    try {
      if (kind === 'nam') await addNamText(await f.text(), f.name.replace(/\.nam$/i, ''));
      else addIr(f.name.replace(/\.wav$/i, ''), prepareIr(readWav(await f.arrayBuffer())));
    } catch (e) { errs.push(`${f.name}: ${e.message}`); }
  }
  saveLib(); renderLib();
  notice(errs.join('\n'));
}

async function loadDemo() {
  try {
    // hosted site: demo/ next to index.html; from the project folder (editor/): ../demo/
    const base = (await fetch('demo/A2.nam', { method: 'HEAD' }).catch(() => null))?.ok ? 'demo/' : '../demo/';
    const [nam, wav] = await Promise.all([fetch(base + 'A2.nam').then((r) => { if (!r.ok) throw new Error('demo/A2.nam not found (start the editor from the project folder)'); return r.text(); }), fetch(base + 'demo_cab.wav').then((r) => r.arrayBuffer())]);
    lib = { models: [], irs: [] };
    await addNamText(nam, 'NAM A2 Demo');
    addIr('Demo Cab', prepareIr(readWav(wav)));
    saveLib(); renderLib(); notice('Demo added to the library. Use "Upload to device" to transfer it.', 'info');
  } catch (e) { fail(e); }
}

// ---------- Settings display ----------
const AMP = [['Gain', (v) => `${((v / 100 - 0.5) * 40).toFixed(0)} dB`], ['Bass', (v) => `${((v / 100 - 0.5) * 24).toFixed(0)} dB`], ['Mid', (v) => `${((v / 100 - 0.5) * 24).toFixed(0)} dB`],
  ['Treble', (v) => `${((v / 100 - 0.5) * 24).toFixed(0)} dB`], ['Presence', (v) => `${((v / 100 - 0.5) * 24).toFixed(0)} dB`], ['Master', (v) => `${(-36 + v * 0.36).toFixed(0)} dB`]];
const GATE = [['Threshold', (v) => `${(-80 + 0.6 * v).toFixed(0)} dB`], ['Release', (v) => `${(20 + 4.8 * v).toFixed(0)} ms`], ['Depth', (v) => `${(10 + 0.7 * v).toFixed(0)} dB`]];

function sliders(host, defs, blk, key) {
  host.replaceChildren();
  defs.forEach(([label, fmt], j) => {
    const id = `${key}${j}`, div = document.createElement('div');
    div.className = 'sl';
    div.innerHTML = `<span>${label}</span><input type="range" min="0" max="100" value="50" id="${id}"><output id="${id}o"></output>`;
    host.append(div);
    const inp = div.querySelector('input'), out = div.querySelector('output');
    const upd = () => { out.textContent = fmt(+inp.value); };
    let timer = null;
    inp.addEventListener('input', () => { upd(); lastEdit[id] = Date.now(); clearTimeout(timer); timer = setTimeout(() => dev.set(blk, 2 + j, +inp.value).catch(fail), 30); });
    upd();
  });
}
const setSlider = (id, v) => { const el = $(id); if (el && Date.now() - (lastEdit[id] || 0) > 800) { el.value = v; el.dispatchEvent(new Event('x')); $(id + 'o').textContent = (id.startsWith('a') ? AMP : GATE)[+id.slice(-1)][1](v); } };

function bindToggle(id, blk) { $(id).addEventListener('change', () => { lastEdit[id] = Date.now(); dev.set(blk, 0, $(id).checked ? 1 : 0).catch(fail); }); }
function setToggle(id, v) { if (Date.now() - (lastEdit[id] || 0) > 800) $(id).checked = v; }

function bindSelect(id, blk) { $(id).addEventListener('change', () => { lastEdit[id] = Date.now(); dev.set(blk, 1, +$(id).value).catch(fail); }); }

async function refreshNames(s) {
  const key = `${s.nAmp}/${s.nCab}`;
  if (key === namesKey) return;
  namesKey = key;
  const fill = async (sel, kind, n, empty) => {
    sel.replaceChildren();
    if (!n) { sel.append(new Option(empty, '0')); sel.disabled = true; return; }
    sel.disabled = false;
    for (let i = 0; i < n; i++) sel.append(new Option(`${i + 1}. ${await dev.name(kind, i)}`, String(i)));
  };
  await fill($('model'), 0, s.nAmp, '(no model on the device)');
  await fill($('ir'), 1, s.nCab, '(no IR on the device)');
  const cr = $('cabR');
  cr.replaceChildren(new Option('Same as left', '0'));
  for (let i = 0; i < s.nCab; i++) cr.append(new Option(`${i + 1}. ${await dev.name(1, i)}`, String(i + 1)));
}

// ---------- Device settings, tuner ----------
const NOTES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
let tunerOn = false, pollTick = 0;
function showSettings(g) {
  const fresh = (id) => Date.now() - (lastEdit[id] || 0) > 800;
  setToggle('eqOn', g.eqOn); setToggle('midiSend', !g.midiSendOff); setToggle('midiRecv', !g.midiRecvOff); setToggle('midiCc', !g.midiCcOff); setToggle('bigDisplay', g.bigDisplay);
  if (fresh('cabR')) $('cabR').value = String(g.cabR);
  if (fresh('pedalTgt')) $('pedalTgt').value = g.pedalIn ? '1' : '0';
  if (fresh('midiCh')) $('midiCh').value = String(g.midiCh);
  showChain(st, g);
  tunerOn = g.view === 2;
  $('tunBtn').textContent = tunerOn ? 'Stop tuner' : 'Start tuner'; $('tunBox').hidden = !tunerOn;
  if (tunerOn) {
    const note = $('tunNote'), needle = $('tunNeedle');
    if (g.tuner && g.tuner.hz >= 16.4) {
      const n = Math.round(12 * Math.log2(g.tuner.hz / 440) + 57), ref = 440 * 2 ** ((n - 57) / 12), cents = 1200 * Math.log2(g.tuner.hz / ref);
      note.textContent = `${NOTES[((n % 12) + 12) % 12]}${Math.floor(n / 12)}`; note.className = Math.abs(cents) <= 4 ? 'ok' : '';
      needle.style.left = `${50 + Math.max(-50, Math.min(50, cents))}%`; needle.className = Math.abs(cents) <= 4 ? 'ok' : '';
      $('tunHz').textContent = `${g.tuner.hz.toFixed(1)} Hz · ${cents >= 0 ? '+' : ''}${cents.toFixed(1)} cent`;
    } else { note.textContent = '--'; note.className = ''; needle.style.left = '50%'; $('tunHz').textContent = ''; }
  }
}

const pct = (db) => `${Math.max(0, Math.min(100, ((db + 60) / 60) * 100)).toFixed(1)}%`;
function showStatus(s) {
  st = s;
  $('mIn').style.width = pct(s.inDb); $('mOut').style.width = pct(s.outDb);
  $('tIn').textContent = s.inDb <= -59.5 ? '–' : `${s.inDb.toFixed(0)} dB`; $('tOut').textContent = s.outDb <= -59.5 ? '–' : `${s.outDb.toFixed(0)} dB`;
  $('clip').className = 'led' + (s.clip ? ' bad' : '');
  $('gateLed').textContent = s.gateOn ? (s.gateOpen ? 'open' : 'closed') : 'off'; $('gateLed').className = 'led' + (s.gateOn && s.gateOpen ? ' on' : '');
  setToggle('ampOn', s.ampOn); setToggle('gateOn', s.gateOn); setToggle('cabOn', s.cabOn); setToggle('pedalOn', s.pedalMode);
  s.amp.forEach((v, j) => setSlider(`a${j}`, v)); s.gate.forEach((v, j) => setSlider(`g${j}`, v));
  if (Date.now() - (lastEdit.model || 0) > 800) $('model').value = String(s.ampType);
  if (Date.now() - (lastEdit.ir || 0) > 800) $('ir').value = String(s.cabType);
  markCurrentPreset(); presetInfo(); showChain(s, null);
  $('pedalVal').textContent = s.pedalMode ? `${Math.round((s.pedal / 4095) * 100)} %` : '';
  const chip = $('connState');
  if (!s.rtOk) { chip.textContent = 'Device connected, DSP starting …'; chip.className = 'chip warn'; }
  else if (!s.hasModel) { chip.textContent = s.hasPack ? 'Connected, model does not fit' : 'Connected, no model (bypass)'; chip.className = 'chip warn'; }
  else { chip.textContent = 'Connected'; chip.className = 'chip on'; }
}

async function poll() {
  if (busy || uploading || bulk || !dev.connected) return;
  busy = true;
  try {
    const s = await dev.status(); await refreshNames(s); showStatus(s);
    if (tunerOn || ++pollTick % 5 === 0) showSettings(await dev.settings());
  } catch (e) { if (dev.connected) console.warn(e); } finally { busy = false; }
}

// ---------- Tabs, Offline-Bildschirm ----------
const TABS = ['edit', 'files', 'settings', 'firmware'], NEEDS_DEVICE = ['edit', 'settings'];
let curTab = 'edit';
function showTab(t) {
  if (!TABS.includes(t)) t = 'edit';
  curTab = t;
  for (const x of TABS) $('page-' + x).hidden = x !== t || (NEEDS_DEVICE.includes(x) && !dev.connected);
  document.querySelectorAll('.tab').forEach((b) => b.classList.toggle('active', b.dataset.tab === t));
  $('offlineScreen').hidden = !(NEEDS_DEVICE.includes(t) && !dev.connected);
  $('sidebar').hidden = !(t === 'edit' && dev.connected);
  document.body.classList.toggle('offline', !dev.connected);
  if (location.hash.slice(1) !== t) history.replaceState(null, '', '#' + t);
}
document.querySelectorAll('.tab').forEach((b) => { b.onclick = () => showTab(b.dataset.tab); });
window.addEventListener('hashchange', () => showTab(location.hash.slice(1)));

// signal chain: click a block -> its panel
function selectPanel(name) {
  for (const p of ['gate', 'amp', 'cab', 'pedal']) $('panel-' + p).hidden = p !== name;
  document.querySelectorAll('#chain .node').forEach((n) => n.classList.toggle('sel', n.dataset.panel === name && (name !== 'amp' || n.id === (selNode || 'nAmp'))));
}
let selNode = 'nAmp';
document.querySelectorAll('#chain .node').forEach((n) => { n.onclick = () => { selNode = n.id; selectPanel(n.dataset.panel); }; });
function showChain(s, g) {
  const node = (id, on, txt) => { $(id).classList.toggle('on', !!on); $(id + 'V').textContent = txt; };
  node('nGate', s.gateOn, s.gateOn ? (s.gateOpen ? 'open' : 'closed') : 'off');
  node('nAmp', s.ampOn, s.ampOn ? (s.hasModel ? 'on' : 'no model') : 'off');
  if (g) node('nEq', g.eqOn, g.eqOn ? 'on' : 'off');
  node('nCab', s.cabOn, s.cabOn ? 'on' : 'off');
  node('nPedal', s.pedalMode, s.pedalMode ? `${Math.round((s.pedal / 4095) * 100)} %` : 'off');
}

// ---------- Aktionen ----------
async function connect(access) {
  notice('');
  try {
    const v = await dev.connect(access);
    log(`connected, GD32 v${v.major}.${v.minor}`);
    $('btnConnect').textContent = 'Reconnect';
    $('connState').textContent = `Connected (GD32 v${v.major}.${v.minor})`; $('connState').className = 'chip on';
    if (v.major === 0 && v.minor < 20) notice(`GD32 firmware v${v.major}.${v.minor}: tuner, device settings and per-preset extras need v0.20 or newer. Update it below ("UI firmware (GD32) over USB").`, 'info');
    namesKey = ''; showTab(curTab); renderLib(); poll(); loadPresets();
  } catch (e) { fail(e); $('connState').textContent = 'Not connected'; $('connState').className = 'chip off'; showTab(curTab); }
}
dev.onDisconnect = () => { $('connState').textContent = 'Not connected'; $('connState').className = 'chip off'; showTab(curTab); renderLib(); notice('Connection to the device lost.'); };
async function startDemo() {
  const sim = await import('./sim.js');
  sim.simSetup(); $('demoBanner').hidden = false; log('demo mode: simulated device');
  await connect(sim.simAccess());
}

async function upload() {
  if (!confirm('The pack on the device will be overwritten. Audio drops out briefly while uploading. Continue?')) return;
  uploading = true; $('btnUpload').disabled = true; $('prog').hidden = false; notice('');
  try {
    const pack = currentPack();
    const r = await dev.upload(pack, (phase, f) => { $('prog').value = f; $('progText').textContent = phase; });
    $('progText').textContent = `Done: ${r.nModels} models, ${r.nIrs} IRs active`;
    namesKey = ''; notice(`Pack transferred (${(pack.length / 1024).toFixed(1)} KB), CRC verified.`, 'info');
  } catch (e) { fail(e); $('progText').textContent = 'Failed'; }
  uploading = false; $('prog').hidden = true; renderLib();
}

async function updateFirmware(file) {
  const img = new Uint8Array(await file.arrayBuffer());
  const bad = Ge150.checkFirmware(img);
  if (bad) return notice('Image rejected: ' + bad);
  if (!confirm(`RT firmware "${file.name}" (${(img.length / 1024).toFixed(1)} KB). Install it? Do not switch the device off meanwhile.`)) return;
  uploading = true; $('fwProg').hidden = false; notice('');
  try {
    await dev.updateFirmware(img, (phase, f) => { $('fwProg').value = f; $('fwText').textContent = phase; });
    $('fwText').textContent = 'Done, the RT is running the new image';
    namesKey = ''; notice('RT firmware installed and confirmed by CRC.', 'info');
  } catch (e) { fail(e); $('fwText').textContent = 'Failed'; }
  uploading = false; $('fwProg').hidden = true; renderLib();
}

async function updateGd32(file) {
  const img = new Uint8Array(await file.arrayBuffer());
  const bad = Ge150.checkGd32Firmware(img);
  if (bad) return notice('Image rejected: ' + bad);
  if (!confirm(`GD32 firmware "${file.name}" (${(img.length / 1024).toFixed(1)} KB). Install it? The device restarts. Do not switch it off meanwhile.`)) return;
  uploading = true; $('fwGdProg').hidden = false; notice('');
  try {
    const r = await dev.updateGd32(img, (phase, f) => { $('fwGdProg').value = f; $('fwGdText').textContent = phase; });
    $('fwGdText').textContent = `Done, GD32 firmware v${r.version.major}.${r.version.minor} is running`;
    namesKey = ''; notice('GD32 firmware installed and confirmed by CRC.', 'info');
  } catch (e) { fail(e); $('fwGdText').textContent = 'Failed'; }
  uploading = false; $('fwGdProg').hidden = true; renderLib();
}

// ---------- Update mode (USB-HID): GD32 firmware and restoring the original ----------
let upDev = null, up = null;
const hidOk = () => 'hid' in navigator;
function updUi() {
  const c = !!up;
  $('updState').textContent = c ? 'Connected (update mode)' : 'Not connected'; $('updState').className = 'chip ' + (c ? 'on' : 'off');
  $('updGd').disabled = !c; $('updMr').disabled = !c;
  $('updConnect').textContent = c ? 'Reconnect' : 'Connect update mode';
}
async function updConnect() {
  if (!hidOk()) return notice('This browser does not support WebHID. Please use Chrome or Edge.');
  try {
    const list = await navigator.hid.requestDevice({ filters: [HID_FILTER] });
    if (!list.length) return;
    if (up) { up.close(); try { await upDev.close(); } catch { /* schon zu */ } }
    upDev = list[0];
    if (!upDev.opened) await upDev.open();
    up = new HidUpdater(upDev); notice('');
  } catch (e) { up = null; fail(e); }
  updUi();
}
async function updRun(job) {
  $('updProg').hidden = false; $('updProg').value = 0; notice('');
  $('updGd').disabled = $('updMr').disabled = $('updConnect').disabled = true;
  try {
    await job((phase, f) => { $('updProg').value = f; $('updText').textContent = phase; });
    $('updText').textContent = 'Done. Switch the device off and on again.';
    notice('Flashing finished. Switch the device off and on again (without holding the foot switches).', 'info');
    up.close(); up = null;
  } catch (e) { fail(e); $('updText').textContent = 'Failed - the device stays in update mode, just try again.'; }
  $('updProg').hidden = true; $('updConnect').disabled = false; updUi();
}
$('updConnect').onclick = updConnect;
$('updGd').onclick = () => $('fileUpdGd').click();
$('fileUpdGd').onchange = async (e) => {
  const f = e.target.files[0]; e.target.value = ''; if (!f || !up) return;
  const img = new Uint8Array(await f.arrayBuffer());
  if (!confirm(`Flash GD32 firmware "${f.name}" (${(img.length / 1024).toFixed(1)} KB)? Do not switch the device off meanwhile.`)) return;
  updRun((p) => flashGd32(up, img, p));
};
$('updMr').onclick = () => $('fileUpdMr').click();
$('fileUpdMr').onchange = async (e) => {
  const f = e.target.files[0]; e.target.value = ''; if (!f || !up) return;
  let pkg;
  try { pkg = parseMr(new Uint8Array(await f.arrayBuffer())); } catch (err) { return fail(err); }
  const withRt = $('updRt').checked;
  const what = withRt ? 'the UI firmware AND the DSP firmware' : 'the UI firmware only';
  if (!confirm(`Restore the original Mooer firmware (${what}) from "${f.name}"? ${withRt ? 'The OpenGE150 DSP firmware and your model pack will be removed. ' : ''}Do not switch the device off meanwhile.`)) return;
  updRun((p) => restoreOriginal(up, pkg, withRt, p));
};
if (hidOk()) navigator.hid.addEventListener('disconnect', (e) => { if (upDev && e.device === upDev) { up = null; updUi(); } });
updUi();

async function fromTone3000Callback() {
  let cb;
  try { cb = await t3k.handleCallback(); } catch (e) { return fail(e); }
  if (!cb || cb.canceled) return;
  try {
    const models = await t3k.listModels(cb.toneId, cb.token);
    if (!models.length) return notice('This tone has no A2 models.');
    const errs = []; let n = 0;
    for (const m of models) {
      try { await addNamText(await t3k.downloadModel(m.model_url, cb.token), m.name); n++; } catch (e) { errs.push(`${m.name}: ${e.message}`); if (e.message.startsWith('Der Download')) break; }
    }
    saveLib(); renderLib();
    notice(`${n} model(s) added from TONE3000.${errs.length ? '\n' + errs.join('\n') : ''}`, errs.length ? 'error' : 'info');
  } catch (e) { fail(e); }
}

// ---------- Presets ----------
let presets = [], uncommitted = false, bulk = false;
const N_PRESETS = 32;

async function loadPresets() {
  bulk = true;
  try {
    presets = [];
    for (let i = 0; i < N_PRESETS; i++) presets.push(await dev.presetGet(i));
    renderPresets();
  } catch (e) { fail(e); } finally { bulk = false; }
}

function presetInfo() {
  const parts = [];
  if (st?.presetDirty) parts.push('Device: current preset modified');
  if (uncommitted) parts.push('not stored in the device');
  $('presetInfo').textContent = parts.join(' · ');
  $('presetCommit').disabled = !dev.connected || !uncommitted;
}

function renderPresets() {
  const ol = $('presetList'), q = $('search').value.trim().toLowerCase();
  ol.replaceChildren();
  presets.forEach((p, i) => {
    const num = String(i + 1).padStart(2, '0');
    if (q && !`${num} ${p.name}`.toLowerCase().includes(q)) return;
    const li = document.createElement('li');
    li.dataset.i = i;
    li.innerHTML = `<span class="num">${num}</span><span class="nm"></span><button data-a="ren" title="rename">&#9998;</button><button data-a="cap" title="store the current sound in this slot">&#10515;</button>`;
    li.querySelector('.nm').textContent = p.name || '';
    const rename = async () => {
      const nn = prompt('Preset name (max. 16 characters)', presets[i].name);
      if (nn === null) return;
      try { presets[i] = { ...presets[i], name: nn.slice(0, 16) }; await dev.presetSet(i, presets[i]); uncommitted = true; presetInfo(); renderPresets(); } catch (e) { fail(e); }
    };
    li.ondblclick = (e) => { if (!e.target.dataset?.a) rename(); };
    li.onclick = async (e) => {
      const a = e.target.dataset?.a;
      try {
        if (a === 'ren') return rename();
        if (a === 'cap') {
          await dev.presetCapture(i);
          presets[i] = { ...(await dev.presetGet(i)), name: presets[i].name };
          await dev.presetSet(i, presets[i]);
          uncommitted = true; presetInfo(); log(`stored the current sound in preset ${num}`);
        } else await dev.presetSelect(i);
      } catch (err) { fail(err); }
    };
    ol.append(li);
  });
  markCurrentPreset();
  presetInfo();
}

function markCurrentPreset() {
  if (!st) return;
  [...$('presetList').children].forEach((li) => li.classList.toggle('cur', +li.dataset.i === st.preset));
  const num = String(st.preset + 1).padStart(2, '0'), nm = presets[st.preset]?.name || '';
  $('curLabel').textContent = num; $('curName').textContent = nm; $('edLabel').textContent = num; $('edName').textContent = nm || 'No name';
  $('edDirty').hidden = !st.presetDirty; $('edSave').disabled = !dev.connected;
}

async function commitPresets() {
  try { await dev.presetCommit(); uncommitted = false; presetInfo(); notice('Presets stored in the device.', 'info'); } catch (e) { fail(e); }
}

function exportPresets() {
  const blob = new Blob([JSON.stringify({ format: 'OpenGE150-presets', version: 1, presets }, null, 1)], { type: 'application/json' });
  const a = document.createElement('a');
  a.href = URL.createObjectURL(blob); a.download = 'ge150-presets.json'; a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 2000);
}

async function importPresets(file) {
  bulk = true;
  try {
    const j = JSON.parse(await file.text());
    if (j.format !== 'OpenGE150-presets' || !Array.isArray(j.presets)) throw new Error('This is not a preset file');
    const n = Math.min(N_PRESETS, j.presets.length);
    for (let i = 0; i < n; i++) await dev.presetSet(i, j.presets[i]);
    uncommitted = true;
    bulk = false; await loadPresets(); presetInfo();
    notice(`${n} presets loaded. Use "Store presets in device" to make them permanent.`, 'info');
  } catch (e) { fail(e); } finally { bulk = false; }
}

// ---------- Start ----------
sliders($('ampParams'), AMP, BLK.AMP, 'a'); sliders($('gateParams'), GATE, BLK.NS, 'g');
// Sliders-IDs: a0..a5 (Amp), g0..g2 (Gate)
bindToggle('ampOn', BLK.AMP); bindToggle('gateOn', BLK.NS); bindToggle('cabOn', BLK.CAB);
bindSelect('model', BLK.AMP); bindSelect('ir', BLK.CAB);
$('model').addEventListener('change', () => { lastEdit.model = Date.now(); }); $('ir').addEventListener('change', () => { lastEdit.ir = Date.now(); });
$('pedalOn').addEventListener('change', () => { lastEdit.pedalOn = Date.now(); dev.setPedalMode($('pedalOn').checked).catch(fail); });
$('eqOn').addEventListener('change', () => { lastEdit.eqOn = Date.now(); dev.set(BLK.EQ, 0, $('eqOn').checked ? 1 : 0).catch(fail); });
for (let i = 0; i < 17; i++) $('midiCh').append(new Option(i === 16 ? 'Omni (all channels)' : `Channel ${i + 1}`, String(i)));
const bindSetting = (id, key, conv = (v) => +v) => $(id).addEventListener('change', () => { lastEdit[id] = Date.now(); dev.setSetting(key, conv($(id).type === 'checkbox' ? ($(id).checked ? 1 : 0) : $(id).value)).catch(fail); });
bindSetting('cabR', SET.CAB_R); bindSetting('pedalTgt', SET.PEDAL_TARGET); bindSetting('midiCh', SET.MIDI_CH);
bindSetting('midiSend', SET.MIDI_SEND); bindSetting('midiRecv', SET.MIDI_RECV); bindSetting('midiCc', SET.MIDI_CC); bindSetting('bigDisplay', SET.BIG_DISPLAY);
$('tunBtn').onclick = () => dev.setSetting(SET.TUNER, tunerOn ? 0 : 1).catch(fail);
$('setStore').onclick = () => dev.setSetting(SET.STORE, 0).then(() => notice('Settings stored in the device.', 'info')).catch(fail);
$('pedalReset').onclick = () => dev.resetPedal().catch(fail);
$('btnConnect').onclick = () => connect(); $('offConnect').onclick = () => connect(); $('offDemo').onclick = () => startDemo().catch(fail);
$('demoExit').onclick = () => location.reload();
$('search').oninput = renderPresets;
$('edSave').onclick = async () => {
  try {
    const i = st.preset;
    await dev.presetCapture(i);
    presets[i] = { ...(await dev.presetGet(i)), name: presets[i].name };
    await dev.presetSet(i, presets[i]);
    await dev.presetCommit(); uncommitted = false; presetInfo(); renderPresets();
    notice(`Preset ${i + 1} stored in the device.`, 'info');
  } catch (e) { fail(e); }
};
$('logToggle').onclick = () => { const h = !$('log').hidden; $('log').hidden = h; $('logToggle').innerHTML = h ? 'Log &#9652;' : 'Log &#9662;'; };
const about = (v) => { $('aboutDialog').hidden = !v; };
$('aboutBtn').onclick = () => about(true); $('aboutLink').onclick = (e) => { e.preventDefault(); about(true); }; $('aboutClose').onclick = () => about(false);
$('aboutDialog').onclick = (e) => { if (e.target === $('aboutDialog')) about(false); };
$('btnUpload').onclick = upload;
$('fwPick').onclick = () => { if (dev.connected) $('fileFw').click(); else notice('Connect to the device first.'); };
$('fwGdPick').onclick = () => { if (dev.connected) $('fileFwGd').click(); else notice('Connect to the device first.'); };
$('fileFwGd').onchange = (e) => { if (e.target.files[0]) updateGd32(e.target.files[0]); e.target.value = ''; };
$('fileFw').onchange = (e) => { if (e.target.files[0]) updateFirmware(e.target.files[0]); e.target.value = ''; };
$('presetCommit').onclick = commitPresets; $('presetExport').onclick = exportPresets;
$('presetImport').onclick = () => $('filePresets').click();
$('filePresets').onchange = (e) => { if (e.target.files[0]) importPresets(e.target.files[0]); e.target.value = ''; };
$('addNam').onclick = () => $('fileNam').click(); $('addIr').onclick = () => $('fileIr').click();
$('fileNam').onchange = (e) => { addFiles([...e.target.files], 'nam'); e.target.value = ''; };
$('fileIr').onchange = (e) => { addFiles([...e.target.files], 'ir'); e.target.value = ''; };
$('addDemo').onclick = loadDemo;
$('addT3k').onclick = () => t3k.startSelect(t3k.getClientId()).catch(fail);
$('t3kId').value = t3k.getClientId(); $('t3kId').onchange = () => t3k.setClientId($('t3kId').value);
$('redir').textContent = location.origin + location.pathname;
if (!midiSupported()) notice('This browser does not support WebMIDI. Please use Chrome or Edge (Firefox only with an add-on, Safari not at all).');
renderLib(); fromTone3000Callback(); selectPanel('amp'); showTab(location.hash.slice(1) || 'edit');
setInterval(poll, 100);
