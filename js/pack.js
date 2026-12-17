// OGPK profile pack, byte-identical to tools/make_pack.py. Flash target: 0x60080000.
import { crc32 } from './codec.js';
import { NWEIGHTS_LITE } from './nam.js';

export const PACK_ADDR = 0x80000;
export const USER_END = 0x100000;
export const MAX_PROFILES = 16;

function putName(dv, off, name, max) {
  const bytes = new TextEncoder().encode(name).subarray(0, max - 1);
  new Uint8Array(dv.buffer, dv.byteOffset + off, max).set(bytes);
}

/** models: [{name, weights: Float32Array(1871), trimDb}], irs: [{name, taps: Float32Array, norm}] */
export function buildPack(models, irs) {
  if (models.length > MAX_PROFILES || irs.length > MAX_PROFILES) throw new Error(`At most ${MAX_PROFILES} models and ${MAX_PROFILES} IRs`);
  const nm = models.length, ni = irs.length;
  let off = 64 + 64 * (nm + ni), dataLen = 0;
  for (const m of models) dataLen += 4 * NWEIGHTS_LITE;
  for (const r of irs) dataLen += 4 * r.taps.length;
  let total = 64 + 64 * (nm + ni) + dataLen;
  total += (-total) & 3;
  if (PACK_ADDR + total > USER_END) throw new Error(`Pack too large (${total} bytes)`);
  const buf = new ArrayBuffer(total), dv = new DataView(buf), u8 = new Uint8Array(buf);
  let t = 64, d = off;
  for (const m of models) {
    putName(dv, t, m.name, 40);
    dv.setUint32(t + 40, d, true); dv.setUint32(t + 44, NWEIGHTS_LITE, true);
    dv.setFloat32(t + 48, m.trimDb, true); dv.setFloat32(t + 52, 0, true);
    for (let i = 0; i < NWEIGHTS_LITE; i++) dv.setFloat32(d + 4 * i, m.weights[i], true);
    d += 4 * NWEIGHTS_LITE; t += 64;
  }
  for (const r of irs) {
    putName(dv, t, r.name, 40);
    dv.setUint32(t + 40, d, true); dv.setUint32(t + 44, r.taps.length, true); dv.setUint32(t + 48, 48000, true);
    dv.setFloat32(t + 52, r.norm, true);
    for (let i = 0; i < r.taps.length; i++) dv.setFloat32(d + 4 * i, r.taps[i], true);
    d += 4 * r.taps.length; t += 64;
  }
  u8.set([0x4f, 0x47, 0x50, 0x4b], 0);                       // 'OGPK'
  dv.setUint32(4, 1, true); dv.setUint8(8, nm); dv.setUint8(9, ni); dv.setUint32(12, total, true);
  dv.setUint32(16, crc32(u8.subarray(64)), true);
  return u8;
}
