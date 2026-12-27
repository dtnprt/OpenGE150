import { Ge150, BLK, SET, DeviceError, midiSupported } from './midi.js';
import { parseNam, NamError } from './nam.js';
import { readWav, prepareIr, WavError } from './wav.js';
import { buildPack, MAX_PROFILES, PACK_ADDR, USER_END } from './pack.js';
import * as t3k from './tone3000.js';
import { HID_FILTER, HidUpdater, flashGd32, parseMr, restoreOriginal, buildInstall, installOpen } from './update.js';
import { extractMr } from './extract.js';
import { ask } from './dialog.js';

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
      if (a === 'ren') return ask({ title: kind === 'models' ? 'Rename model' : 'Rename IR', text: 'Up to 39 characters.', ok: 'Rename', input: { value: arr[i].name, max: 39 } }).then((nn) => { if (nn?.trim()) { arr[i].name = nn.trim(); saveLib(); renderLib(); } });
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
const dB = (v, lo, span) => `${lo + Math.floor((v * span) / 100)}dB`;
// The six knobs of the device display: same order, names and values (GD32 main.c: knob_lbl, draw_knob_ex)
const KNOBS = [
  { id: 'a0', blk: BLK.AMP, par: 0, label: 'Gain', sw: 'ampOn', fmt: String, tip: (v) => `${((v / 100 - 0.5) * 40).toFixed(1)} dB` },
  { id: 'g0', blk: BLK.NS, par: 0, label: 'Gate', sw: 'gateOn', fmt: (v) => dB(v, -80, 60), tip: () => 'Noise gate threshold' },
  ...['Bass', 'Mid', 'Treb'].map((label, i) => ({ id: `a${i + 1}`, blk: BLK.AMP, par: i + 1, label, sw: 'eqOn', fmt: String, tip: (v) => `${((v / 100 - 0.5) * 24).toFixed(1)} dB` })),
  { id: 'a5', blk: BLK.AMP, par: 5, label: 'Volume', sw: null, fmt: (v) => dB(v, -36, 36), tip: () => 'Level of this preset' },
];
// Stored in the preset, but without a knob on the device
const EXTRA_AMP = [{ id: 'a4', blk: BLK.AMP, par: 4, label: 'Presence', fmt: (v) => `${((v / 100 - 0.5) * 24).toFixed(0)} dB` }];
const EXTRA_GATE = [{ id: 'g1', blk: BLK.NS, par: 1, label: 'Release', fmt: (v) => `${(20 + 4.8 * v).toFixed(0)} ms` }, { id: 'g2', blk: BLK.NS, par: 2, label: 'Depth', fmt: (v) => `${(10 + 0.7 * v).toFixed(0)} dB` }];
const ctl = {};                                                       // id -> {show(v)}

function bindControl(c, inp, show) {
  let timer = null;
  const edit = () => { show(+inp.value); lastEdit[c.id] = Date.now(); clearTimeout(timer); timer = setTimeout(() => dev.set(c.blk, 2 + c.par, +inp.value).catch(fail), 30); };
  inp.addEventListener('input', edit);
  ctl[c.id] = { show: (v) => { inp.value = v; show(v); } };
  show(50);
  return (v) => { v = Math.max(0, Math.min(100, Math.round(v))); if (v !== +inp.value) { inp.value = v; edit(); } };
}

function sliders(host, defs) {
  host.replaceChildren();
  for (const c of defs) {
    const div = document.createElement('div');
    div.className = 'sl';
    div.innerHTML = `<span>${c.label}</span><input type="range" min="0" max="100" value="50" aria-label="${c.label}"><output></output>`;
    host.append(div);
    const out = div.querySelector('output');
    bindControl(c, div.querySelector('input'), (v) => { out.textContent = c.fmt(v); });
  }
}

/** Round knobs like on the display: drag up/down, mouse wheel, or arrow keys (a hidden range input takes the focus). */
function knobs(host, defs) {
  const ARC = 'M8.21 35.79A19.5 19.5 0 1 1 35.79 35.79';                // -135 .. +135 degrees
  host.replaceChildren();
  for (const c of defs) {
    const div = document.createElement('div');
    div.className = 'knob';
    div.innerHTML = `<span class="kl">${c.label}</span><svg viewBox="0 0 44 44" aria-hidden="true"><path class="ring" d="${ARC}"/><path class="val" pathLength="100" d="${ARC}"/><circle class="disc" cx="22" cy="22" r="17.5"/><circle class="dot" cx="22" cy="9" r="2"/></svg><output></output><input type="range" min="0" max="100" value="50" aria-label="${c.label}">`;
    host.append(div);
    const inp = div.querySelector('input'), out = div.querySelector('output'), val = div.querySelector('.val'), dot = div.querySelector('.dot');
    const turn = bindControl(c, inp, (v) => {
      out.textContent = c.fmt(v); div.title = c.tip(v);
      val.setAttribute('stroke-dasharray', `${v} 200`); dot.setAttribute('transform', `rotate(${-135 + 2.7 * v} 22 22)`);
    });
    let drag = null;
    div.addEventListener('pointerdown', (e) => { if (e.button) return; e.preventDefault(); inp.focus(); div.setPointerCapture(e.pointerId); drag = { y: e.clientY, v: +inp.value }; });
    div.addEventListener('pointermove', (e) => { if (drag) turn(drag.v + (drag.y - e.clientY) / 2); });
    for (const ev of ['pointerup', 'pointercancel']) div.addEventListener(ev, () => { drag = null; });
    div.addEventListener('wheel', (e) => { e.preventDefault(); if (e.deltaY) turn(+inp.value - Math.sign(e.deltaY)); }, { passive: false });
    ctl[c.id].on = (on) => div.classList.toggle('dim', !on);
  }
}
const setSlider = (id, v) => { if (Date.now() - (lastEdit[id] || 0) > 800) ctl[id]?.show(v); };
const knobStates = () => { for (const c of KNOBS) ctl[c.id].on(!c.sw || $(c.sw).checked); };      // grey while the block is off, like on the device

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
const showInLevel = () => { const v = +$('inLevel').value; $('inLevelV').textContent = `${v > 0 ? '+' : ''}${v} dB`; };
function showSettings(g) {
  const fresh = (id) => Date.now() - (lastEdit[id] || 0) > 800;
  setToggle('eqOn', g.eqOn); setToggle('midiSend', !g.midiSendOff); setToggle('midiRecv', !g.midiRecvOff); setToggle('midiCc', !g.midiCcOff); setToggle('bigDisplay', g.bigDisplay);
  if (fresh('cabR')) $('cabR').value = String(g.cabR);
  if (fresh('pedalTgt')) $('pedalTgt').value = g.pedalIn ? '1' : '0';
  if (fresh('midiCh')) $('midiCh').value = String(g.midiCh);
  $('inLevel').disabled = g.inputLevel === null;
  if (g.inputLevel === null) $('inLevelV').textContent = 'needs UI firmware v0.24';
  else if (fresh('inLevel')) { $('inLevel').value = String(g.inputLevel); showInLevel(); }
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
  knobStates(); markCurrentPreset(); presetInfo(); showChain(s, null);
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
    if (v.major === 0 && v.minor < 20) notice(`GD32 firmware v${v.major}.${v.minor}: tuner, device settings and per-preset extras need v0.20 or newer. Update it on this site ("UI firmware (GD32) over USB").`, 'info');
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
  if (!await ask({ title: 'Upload to device?', text: ['The models and IRs on the device are replaced by this list.', 'Audio drops out briefly while uploading.'], ok: 'Upload' })) return;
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
  if (!await ask({ title: 'Install DSP firmware?', text: `${file.name} (${(img.length / 1024).toFixed(1)} KB)`, warn: 'Do not switch the device off or unplug it meanwhile.', ok: 'Install' })) return;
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
  if (!await ask({ title: 'Install UI firmware?', text: [`${file.name} (${(img.length / 1024).toFixed(1)} KB)`, 'The device restarts afterwards.'], warn: 'Do not switch the device off or unplug it meanwhile.', ok: 'Install' })) return;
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
  $('updInst').disabled = !c; $('updGd').disabled = !c; $('updMr').disabled = !c;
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
async function updRun(btn, job) {                                   // Fortschritt steht neben dem Knopf, der den Vorgang gestartet hat
  const prog = $(btn + 'Prog'), text = $(btn + 'Text');
  for (const b of ['updInst', 'updGd', 'updMr']) $(b + 'Text').textContent = '';
  prog.hidden = false; prog.value = 0; notice('');
  $('updInst').disabled = $('updGd').disabled = $('updMr').disabled = $('updConnect').disabled = true;
  try {
    await job((phase, f) => { prog.value = f; text.textContent = phase; });
    text.textContent = 'Done. Switch the device off and on again.';
    notice('Flashing finished. Switch the device off and on again (without holding the foot switches).', 'info');
  } catch (e) { fail(e); text.textContent = 'Failed. Switch the device off, start update mode again (hold both foot switches), reconnect and retry.'; }
  if (up) { up.close(); up = null; }                                // der Bootloader nimmt pro Einschalten nur eine Sitzung an
  prog.hidden = true; $('updConnect').disabled = false; updUi();
}
$('updConnect').onclick = updConnect;
// Extractor: .mr aus dem Mooer-Download speichern (braucht kein Geraet)
$('exPick').onclick = () => $('fileEx').click();
$('fileEx').onchange = async (e) => {
  const f = e.target.files[0]; e.target.value = ''; if (!f) return;
  notice(''); $('exText').textContent = 'Reading …';
  try {
    const { mr, version } = await extractMr(new Uint8Array(await f.arrayBuffer()));
    const a = document.createElement('a'), url = URL.createObjectURL(new Blob([mr], { type: 'application/octet-stream' }));
    a.href = url; a.download = `MOOER_GE150${version ? '_' + version : ''}.mr`; a.click(); setTimeout(() => URL.revokeObjectURL(url), 60000);
    $('exText').textContent = version ? `Original firmware ${version}, checksum verified. Saved as ${a.download}.` : `Saved as ${a.download}. This is not a package we know (V1.3.7, V1.3.8), so it could not be verified.`;
  } catch (err) { fail(err); $('exText').textContent = 'Failed'; }
};
async function loadOpenFw() {                                        // editor/firmware/, erzeugt von tools/make_webfw.py
  const get = async (n) => { const r = await fetch('firmware/' + n, { cache: 'no-cache' }); if (!r.ok) throw new Error(`Could not load firmware/${n} from this site`); return r; };
  const manifest = await (await get('manifest.json')).json();
  const bin = async (n) => new Uint8Array(await (await get(n)).arrayBuffer());
  return { manifest, gd32: await bin(manifest.gd32.file), rt: await bin(manifest.rt.file) };
}
// Version shown above the install button: from the same manifest that the installation uses
(async () => {
  try {
    const r = await fetch('firmware/manifest.json', { cache: 'no-cache' }); if (!r.ok) return;
    const m = await r.json();
    $('updVer').textContent = `Installs UI firmware v${m.gd32.version} and DSP firmware v${m.rt.version}.`; $('updVer').hidden = false;
  } catch { /* the install button reports a missing firmware itself */ }
})();
$('updInst').onclick = async () => {
  if (!up) return;
  let parts, m;
  try { const fw = await loadOpenFw(); m = fw.manifest; parts = await buildInstall(fw); } catch (err) { return fail(err); }
  if (!up) return notice('The device was disconnected. Nothing was written.');
  if (!await ask({ title: 'Install OpenGE150?', text: [`Writes both chips: UI v${m.gd32.version}, DSP v${m.rt.version}. This replaces the Mooer firmware and erases a loaded model pack.`, 'To go back later you need the firmware download from Mooer.'], warn: 'Do not switch the device off or unplug it meanwhile.', ok: 'Install' })) return;
  if (!up) return notice('The device was disconnected. Nothing was written.');
  updRun('updInst', (p) => installOpen(up, parts, p));
};
$('updGd').onclick = () => $('fileUpdGd').click();
$('fileUpdGd').onchange = async (e) => {
  const f = e.target.files[0]; e.target.value = ''; if (!f || !up) return;
  const img = new Uint8Array(await f.arrayBuffer());
  if (!await ask({ title: 'Flash UI firmware?', text: `${f.name} (${(img.length / 1024).toFixed(1)} KB)`, warn: 'Do not switch the device off or unplug it meanwhile.', ok: 'Flash' })) return;
  if (!up) return notice('The device was disconnected. Nothing was written.');
  updRun('updGd', (p) => flashGd32(up, img, p));
};
$('updMr').onclick = () => $('fileUpdMr').click();
$('fileUpdMr').onchange = async (e) => {
  const f = e.target.files[0]; e.target.value = ''; if (!f || !up) return;
  let pkg, version;
  try { const x = await extractMr(new Uint8Array(await f.arrayBuffer())); version = x.version; pkg = parseMr(x.mr); } catch (err) { return fail(err); }
  if (!up) return notice('The device was disconnected. Nothing was written.');
  const withRt = $('updRt').checked;
  const what = withRt ? 'the UI firmware AND the DSP firmware' : 'the UI firmware only';
  if (!await ask({ title: `Restore original Mooer firmware${version ? ' ' + version : ''}?`, text: [`Writes ${what} from ${f.name}.`, withRt && 'The OpenGE150 DSP firmware and your model pack will be removed.', !version && 'Careful: this is not a package we know (V1.3.7, V1.3.8). It may be modified or damaged.'], warn: 'Do not switch the device off or unplug it meanwhile.', ok: 'Restore' })) return;
  if (!up) return notice('The device was disconnected. Nothing was written.');
  updRun('updMr', (p) => restoreOriginal(up, pkg, withRt, p));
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
      const nn = await ask({ title: `Rename preset ${num}`, text: 'Up to 16 characters.', ok: 'Rename', input: { value: presets[i].name, max: 16 } });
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
knobs($('knobs'), KNOBS); sliders($('ampParams'), EXTRA_AMP); sliders($('gateParams'), EXTRA_GATE);
bindToggle('ampOn', BLK.AMP); bindToggle('gateOn', BLK.NS); bindToggle('cabOn', BLK.CAB);
bindSelect('model', BLK.AMP); bindSelect('ir', BLK.CAB);
$('model').addEventListener('change', () => { lastEdit.model = Date.now(); }); $('ir').addEventListener('change', () => { lastEdit.ir = Date.now(); });
$('pedalOn').addEventListener('change', () => { lastEdit.pedalOn = Date.now(); dev.setPedalMode($('pedalOn').checked).catch(fail); });
$('eqOn').addEventListener('change', () => { lastEdit.eqOn = Date.now(); dev.set(BLK.EQ, 0, $('eqOn').checked ? 1 : 0).catch(fail); });
for (let i = 0; i < 17; i++) $('midiCh').append(new Option(i === 16 ? 'Omni (all channels)' : `Channel ${i + 1}`, String(i)));
const bindSetting = (id, key, conv = (v) => +v) => $(id).addEventListener('change', () => { lastEdit[id] = Date.now(); dev.setSetting(key, conv($(id).type === 'checkbox' ? ($(id).checked ? 1 : 0) : $(id).value)).catch(fail); });
bindSetting('cabR', SET.CAB_R); bindSetting('pedalTgt', SET.PEDAL_TARGET); bindSetting('midiCh', SET.MIDI_CH);
bindSetting('midiSend', SET.MIDI_SEND); bindSetting('midiRecv', SET.MIDI_RECV); bindSetting('midiCc', SET.MIDI_CC); bindSetting('bigDisplay', SET.BIG_DISPLAY);
$('inLevel').addEventListener('input', () => { lastEdit.inLevel = Date.now(); showInLevel(); });
bindSetting('inLevel', SET.INPUT_LEVEL, (v) => +v + 20);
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
