// Overlay-Rueckfragen (js/dialog.js) mit DOM-Attrappe, dazu: keine nativen Browser-Fragen mehr im Editor.
import { readFileSync, readdirSync } from 'node:fs';
let fails = 0; const ok = (c, m) => { console.log((c ? 'ok   ' : 'FAIL ') + m); if (!c) fails++; };
const html = readFileSync(new URL('../index.html', import.meta.url), 'utf8'), els = {};
const mk = () => ({ hidden: false, value: '', textContent: '', kids: [], replaceChildren(...k) { this.kids = k; }, focus() { mk.focus = this; }, select() {} });
globalThis.document = { createElement: mk, getElementById: (id) => { if (!html.includes(`id="${id}"`)) throw new Error('unknown id ' + id); return els[id] ??= mk(); } };
const dlg = document.getElementById('ask'); dlg.open = false;
dlg.showModal = () => { dlg.open = true; }; dlg.close = () => { dlg.open = false; dlg.onclose(); };
const submit = () => { els.askForm.onsubmit(); dlg.close(); };          // so verhaelt sich method="dialog"
const { ask } = await import('../js/dialog.js');
let p = ask({ title: 'T', text: ['a', false, 'b'], warn: 'W', ok: 'Install' });
ok(els.askTitle.textContent === 'T' && els.askText.kids.length === 2 && !els.askWarn.hidden && els.askOk.textContent === 'Install' && els.askInput.hidden, 'Inhalt, leere Absaetze weg, kein Textfeld');
ok(mk.focus === els.askCancel, 'Fokus steht auf Cancel'); ok(await ask({ title: 'X' }) === null && els.askTitle.textContent === 'T', 'zweite Frage waehrend einer offenen: abgelehnt');
submit(); ok(await p === true, 'OK -> true');
p = ask({ title: 'T' }); ok(els.askWarn.hidden, 'ohne Warnung ausgeblendet'); els.askCancel.onclick(); ok(await p === null, 'Cancel -> null');
p = ask({ title: 'T' }); dlg.close(); ok(await p === null, 'Esc -> null');
p = ask({ title: 'T' }); dlg.onpointerdown({ target: els.askText }); ok(dlg.open, 'Klick im Fenster laesst es offen'); dlg.onpointerdown({ target: dlg }); ok(await p === null, 'Klick daneben -> null');
p = ask({ title: 'T', input: { value: 'alt', max: 16 } }); ok(els.askInput.value === 'alt' && els.askInput.maxLength === 16 && mk.focus === els.askInput, 'Textfeld vorbelegt'); els.askInput.value = ''; submit(); ok(await p === '', 'leerer Name ist nicht Abbruch');
const dir = new URL('../js/', import.meta.url), left = readdirSync(dir).filter((f) => /\b(confirm|prompt|alert)\(/.test(readFileSync(new URL(f, dir), 'utf8')));
ok(!left.length, 'keine confirm/prompt/alert im Code ' + left);
process.exit(fails ? 1 : 0);
