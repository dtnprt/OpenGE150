// Prueft den GD32-Flasher gegen ein simuliertes Update-Modus-Geraet (Rahmenformat identisch zu re/tools/update_protocol.py).
import { readFileSync, existsSync } from 'node:fs';
import { buildFrame, crc16x, checkGd32Image, HidUpdater, flashGd32, parseMr, restoreOriginal, buildInstall, installOpen, START_BLOCK, BLOCK } from '../js/update.js';
let fails = 0;
const ok = (c, m) => { console.log((c ? 'ok   ' : 'FAIL ') + m); if (!c) fails++; };

// Referenzrahmen aus dem Python-Skript: build_frame(b"\xAA\x00") und (b"\x00\x00")

// Geraetesimulation
const written = new Map(), writtenRt = new Map(); let erased = 0, finished = false, rx = [], lastMask = 0;
class FakeHid {
  constructor() { this.l = []; }
  addEventListener(_, f) { this.l.push(f); } removeEventListener() {}
  reply(payload) { const f = buildFrame(payload); for (let o = 0; o < f.length; o += 63) { const c = f.subarray(o, o + 63), r = new Uint8Array(64); r[0] = c.length; r.set(c, 1); this.l.forEach((fn) => fn({ data: new DataView(r.buffer) })); } }
  async sendReport(id, d) {
    rx.push(...d.subarray(1, 1 + d[0]));
    while (rx.length >= 4) {
      const n = rx[2] | (rx[3] << 8); if (rx.length < 4 + n + 2) return;
      const f = Uint8Array.from(rx.splice(0, 4 + n + 2));
      if (crc16x(f.subarray(2, 4 + n)) !== ((f[4 + n] << 8) | f[5 + n])) throw new Error('CRC falsch beim Geraet');
      const p = f.subarray(4, 4 + n);
      if (p[0] === 0xaa) continue;
      if (p[0] === 0x00) { const name = new Uint8Array(33 + 24); name[0] = 1; name.set(new TextEncoder().encode('MOOER_GE150'), 1); this.reply(name); }
      else if (p[0] === 0x02) { erased++; lastMask = p[1]; this.reply(Uint8Array.of(3, 1)); }
      else if (p[0] === 0x04) { written.set((p[1] << 8) | p[2], p.slice(3)); this.reply(Uint8Array.of(5, 1)); }
      else if (p[0] === 0x06) { writtenRt.set((p[1] << 8) | p[2], p.slice(3)); this.reply(Uint8Array.of(7, 1)); }
      else if (p[0] === 0xff) finished = true;
    }
  }
}
const path = new URL('../../firmware_gd32/build/ge150_gd32_padded.bin', import.meta.url);
const img = existsSync(path) ? new Uint8Array(readFileSync(path)) : null;
if (img) {
  ok(checkGd32Image(img) === null, 'echtes GD32-Image besteht die Pruefung');
  const hid = new FakeHid(), up = new HidUpdater(hid);
  const n = await flashGd32(up, img.subarray(0, img.length - 100));       // absichtlich kein Vielfaches von 512
  ok(erased === 1 && finished, 'Loeschen einmal, Abschluss gesendet');
  ok(written.size === n && written.has(START_BLOCK) && written.has(START_BLOCK + n - 1), `${n} Bloecke ab 0x${START_BLOCK.toString(16)}`);
  const first = written.get(START_BLOCK);
  ok(first.length === BLOCK && Buffer.compare(Buffer.from(first), Buffer.from(img.subarray(0, BLOCK))) === 0, 'Block 0 byteidentisch');
  const last = written.get(START_BLOCK + n - 1);
  ok(last[last.length - 1] === 0xff, 'letzter Block mit 0xFF aufgefuellt');
}
// Original-Paket (.mr): nur pruefen, wenn lokal vorhanden (Mooer-Material, nicht im Repo)
const mrPath = new URL('../../../data/analyse/MOOER_GE150_v1.3.8.mr', import.meta.url);
if (existsSync(mrPath)) {
  const mr = new Uint8Array(readFileSync(mrPath));
  const pkg = parseMr(mr);
  ok(pkg.parts.length === 2 && pkg.parts[0].cmd === 4 && pkg.parts[1].cmd === 6, '.mr: GD32- und RT-Teil gefunden');
  ok(pkg.parts[0].data.length === 0x54400 && pkg.parts[1].data.length === 0xbde00, '.mr: Laengen 0x54400 / 0xBDE00');
  // Signatur mitten in einer groesseren Datei
  const wrapped = new Uint8Array(5000 + mr.length); wrapped.set(mr, 5000);
  ok(parseMr(wrapped).parts[1].data.length === 0xbde00, '.mr in groesserer Datei gefunden');
  written.clear(); writtenRt.clear(); erased = 0; finished = false;
  const up2 = new HidUpdater(new FakeHid());
  const tot = await restoreOriginal(up2, pkg, false);
  ok(lastMask === 1 && written.size === 674 && writtenRt.size === 0 && finished, 'Wiederherstellen nur GD32: Maske 1, 674 Bloecke');
  written.clear(); writtenRt.clear();
  await restoreOriginal(up2, pkg, true);
  ok(lastMask === 3 && written.size === 674 && writtenRt.size === 1519, 'Wiederherstellen GD32+RT: Maske 3, 674 + 1519 Bloecke');
  ok(Buffer.compare(Buffer.from(writtenRt.get(0)), Buffer.from(pkg.parts[1].data.subarray(0, 512))) === 0 && writtenRt.has(1518), 'RT-Block 0 byteidentisch, Bloecke ab 0');
}
let bad2 = false; try { parseMr(new Uint8Array(1000)); } catch { bad2 = true; } ok(bad2, 'Datei ohne Mooer-Signatur abgelehnt');
// Erstinstallation (GD32 + RT) mit den Dateien aus editor/firmware/
const F = (n) => new Uint8Array(readFileSync(new URL('../firmware/' + n, import.meta.url)));
if (existsSync(new URL('../firmware/manifest.json', import.meta.url))) {
  const manifest = JSON.parse(Buffer.from(F('manifest.json')).toString()), fw = { manifest, gd32: F(manifest.gd32.file), rt: F(manifest.rt.file) };
  written.clear(); writtenRt.clear(); erased = 0; finished = false;
  const parts = await buildInstall(fw);
  ok(erased === 0, 'Install: Pruefung schreibt nichts');
  await installOpen(new HidUpdater(new FakeHid()), parts);
  ok(lastMask === 3 && erased === 1 && finished, 'Install: Maske 3, eine Sitzung, Abschluss');
  const join = (m, s) => Buffer.concat(Array.from({ length: m.size }, (_, i) => Buffer.from(m.get(s + i))));
  const same = (got, file) => { const w = readFileSync(new URL(file, import.meta.url)); return got.subarray(0, w.length).equals(w) && got.subarray(w.length).every((b) => b === 0xff) && got.length - w.length < 512; };
  ok(same(join(writtenRt, 0), '../../firmware/build/ge150_nam_test.bin'), 'Install: RT byteidentisch zum gebauten Image');
  ok(same(join(written, START_BLOCK), '../../firmware_gd32/build/ge150_gd32_padded.bin'), 'Install: GD32 byteidentisch zum gebauten Image');
  const rejects = async (f) => { try { await buildInstall(f); return false; } catch { return true; } };
  const flip = (a, i) => { const c = a.slice(); c[i] ^= 1; return c; };
  ok(await rejects({ ...fw, rt: flip(fw.rt, 999) }), 'Install: beschaedigtes RT-Image abgelehnt');
  ok(await rejects({ ...fw, gd32: flip(fw.gd32, 999) }), 'Install: beschaedigtes GD32-Image abgelehnt');
  const badHdr = flip(fw.rt, 0x1004), sum = Buffer.from(await crypto.subtle.digest('SHA-256', badHdr)).toString('hex');
  ok(await rejects({ manifest: { ...manifest, rt: { ...manifest.rt, sha256: sum } }, gd32: fw.gd32, rt: badHdr }), 'Install: falscher Boot-Header trotz passender Pruefsumme abgelehnt');
} else console.log('uebersprungen: Install-Test (editor/firmware fehlt)');
// Schutz
const bad1 = new Uint8Array(0x1000); ok(checkGd32Image(bad1) !== null, 'leeres Image abgelehnt (SP/Reset)');
const rt = new Uint8Array(0x4000); rt.set([0x46, 0x43, 0x46, 0x42]); ok(checkGd32Image(rt) !== null, 'RT-Image abgelehnt');
ok(checkGd32Image(new Uint8Array(0x40000)) !== null, 'zu grosses Image abgelehnt');
process.exit(fails ? 1 : 0);
