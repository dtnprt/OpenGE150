// Extractor gegen die echten Mooer-Downloads (nur lokal vorhanden, nicht im Repo) und gegen kaputte Dateien.
import { readFileSync, existsSync } from 'node:fs';
import { createHash } from 'node:crypto';
import { inflateRawSync } from 'node:zlib';
import { extractMr } from '../js/extract.js';
let fails = 0;
const ok = (c, m) => { console.log((c ? 'ok   ' : 'FAIL ') + m); if (!c) fails++; };
const D = new URL('../../../data/', import.meta.url), rd = (n) => new Uint8Array(readFileSync(new URL(n, D)));
const sha = (d) => createHash('sha256').update(d).digest('hex');
const fails_ = async (d) => { try { await extractMr(d); return null; } catch (e) { return e.constructor.name === 'UpdateError' ? e.message : 'FALSCHER TYP ' + e; } };
for (const [ver, ref] of [['1.3.7', 'analyse_1.3.7/MOOER_GE150_v1.3.7.mr'], ['1.3.8', 'analyse/MOOER_GE150_v1.3.8.mr']]) {
  if (!existsSync(new URL(ref, D))) { console.log('uebersprungen: ' + ref); continue; }
  const want = sha(rd(ref));
  for (const os of ['Win', 'Mac']) {
    const n = `GE150_V${ver}_${os}.zip`, t = Date.now(), r = await extractMr(rd(n));
    ok(sha(r.mr) === want && r.version === 'V' + ver, `${n}: byteidentisch, ${r.version}, ${Date.now() - t} ms`);
  }
  const r = await extractMr(rd(ref)); ok(sha(r.mr) === want && r.version === 'V' + ver, `${ref}: .mr direkt`);
  const c = rd(ref); c[0x3000] ^= 1; ok((await extractMr(c)).version === null, 'veraendertes .mr: Version unbekannt');
}
const W = 'GE150_V1.3.8_Win.zip', M = 'GE150_V1.3.8_Mac.zip';
if (existsSync(new URL(W, D))) {
  const z = rd(W), v = new DataView(z.buffer), s = 30 + v.getUint16(26, true) + v.getUint16(28, true), exe = new Uint8Array(inflateRawSync(z.subarray(s)));
  ok((await extractMr(exe)).version === 'V1.3.8', 'Windows-.exe direkt');
  const e2 = exe.slice(); e2[0x4c202 + 3000] ^= 0x10; ok(/damaged/.test(await fails_(e2)), 'beschaedigte .exe abgelehnt');
  ok(/damaged/.test(await fails_(z.subarray(0, 5e6))), 'abgeschnittene ZIP abgelehnt');
  const m2 = rd(M); m2[1e6] ^= 0x10; ok(!!(await fails_(m2)), 'beschaedigte Mac-ZIP abgelehnt');
}
for (const [n, d] of [['leer', new Uint8Array(0)], ['Nullen', new Uint8Array(5000)], ['MZ ohne CAB', Uint8Array.from({ length: 5000 }, (_, i) => (i ? (i === 1 ? 90 : i & 255) : 77))]]) ok(/No Mooer/.test(await fails_(d)), n + ': verstaendliche Meldung');
process.exit(fails ? 1 : 0);
