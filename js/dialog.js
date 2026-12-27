// Rueckfragen als Overlay in der Seite (natives <dialog>: Esc, Fokusfalle und Fokus-Rueckgabe macht der Browser).
const $ = (id) => document.getElementById(id);

/**
 * Asks in the page. text: string or list of paragraphs, warn: highlighted last line, input: {value, max} for a text field.
 * Resolves to true (or the entered text) on OK, to null on Cancel, Esc or a click outside.
 */
export function ask({ title, text = [], warn = '', ok = 'OK', input = null }) {
  const dlg = $('ask'), field = $('askInput');
  if (dlg.open) return Promise.resolve(null);
  $('askTitle').textContent = title;
  $('askText').replaceChildren(...[].concat(text).filter(Boolean).map((t) => { const p = document.createElement('p'); p.textContent = t; return p; }));
  $('askWarn').textContent = warn; $('askWarn').hidden = !warn;
  $('askOk').textContent = ok;
  field.hidden = !input;
  if (input) { field.value = input.value ?? ''; field.maxLength = input.max ?? 100; }
  return new Promise((resolve) => {
    let result = null;
    $('askForm').onsubmit = () => { result = input ? field.value : true; };      // method="dialog" schliesst danach selbst
    $('askCancel').onclick = () => dlg.close();
    dlg.onpointerdown = (e) => { if (e.target === dlg) dlg.close(); };            // Klick auf den Hintergrund
    dlg.onclose = () => resolve(result);
    dlg.showModal();
    if (input) { field.focus(); field.select(); } else $('askCancel').focus();    // Enter loest nie versehentlich ein Flashen aus
  });
}
