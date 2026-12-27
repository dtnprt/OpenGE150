// WAV-Leser (PCM 16/24/32, Float32) + Aufbereitung zur Cab-IR (48 kHz, 560 Taps), Port von make_pack.py / chain.c
export const IR_LEN = 560;
export class WavError extends Error {}

export function readWav(buf) {
  const dv = new DataView(buf);
  const tag = (o) => String.fromCharCode(dv.getUint8(o), dv.getUint8(o + 1), dv.getUint8(o + 2), dv.getUint8(o + 3));
  if (buf.byteLength < 44 || tag(0) !== 'RIFF' || tag(8) !== 'WAVE') throw new WavError('Not a WAV file');
  let fmt = null, data = null;
  for (let o = 12; o + 8 <= buf.byteLength;) {
    const id = tag(o), sz = dv.getUint32(o + 4, true), body = o + 8;
    if (id === 'fmt ') fmt = { format: dv.getUint16(body, true), ch: dv.getUint16(body + 2, true), rate: dv.getUint32(body + 4, true), bits: dv.getUint16(body + 14, true) };
    if (id === 'fmt ' && fmt.format === 0xfffe && sz >= 26) fmt.format = dv.getUint16(body + 24, true);   // WAVE_FORMAT_EXTENSIBLE
    if (id === 'data') { data = { off: body, len: Math.min(sz, buf.byteLength - body) }; break; }
    o = body + sz + (sz & 1);
  }
  if (!fmt || !data) throw new WavError('WAV ohne fmt/data');
  const bps = fmt.bits / 8, frames = Math.floor(data.len / (bps * fmt.ch)), out = new Float32Array(frames);
  for (let i = 0; i < frames; i++) {                       // first channel only
    const o = data.off + i * bps * fmt.ch;
    let v;
    if (fmt.format === 3 && fmt.bits === 32) v = dv.getFloat32(o, true);
    else if (fmt.format === 1 && fmt.bits === 16) v = dv.getInt16(o, true) / 32768;
    else if (fmt.format === 1 && fmt.bits === 24) { let x = dv.getUint8(o) | (dv.getUint8(o + 1) << 8) | (dv.getUint8(o + 2) << 16); if (x & 0x800000) x -= 1 << 24; v = x / 8388608; }
    else if (fmt.format === 1 && fmt.bits === 32) v = dv.getInt32(o, true) / 2147483648;
    else throw new WavError(`WAV format ${fmt.format}/${fmt.bits} bit not supported`);
    out[i] = v;
  }
  return { rate: fmt.rate, samples: out };
}

function sinc(x) { return x === 0 ? 1 : Math.sin(Math.PI * x) / (Math.PI * x); }

/** Blackman-windowed sinc, 16 taps, as in chain.c; keeps the cabinet gain */
export function resampleTo48k(h, rate) {
  if (rate === 48000) return Float32Array.from(h);
  const ratio = rate / 48000, n = Math.floor(h.length / ratio) + 1, fc = ratio < 1 ? 1 : 1 / ratio, out = new Float32Array(n);
  for (let i = 0; i < n; i++) {
    const pos = i * ratio, c = Math.floor(pos);
    let acc = 0;
    for (let k = c - 7; k <= c + 8; k++) {
      if (k < 0 || k >= h.length) continue;
      const d = pos - k, w = (d + 8) / 16;
      const win = 0.42 - 0.5 * Math.cos(2 * Math.PI * w) + 0.08 * Math.cos(4 * Math.PI * w);
      acc += h[k] * sinc(fc * d) * fc * win;
    }
    out[i] = acc * ratio;
  }
  return out;
}

/** Preparation as in make_pack.py: truncate to 560 taps, fade out the last 64, L2 norm 1. Liefert {taps, norm}. */
export function prepareIr(wav) {
  const x = resampleTo48k(wav.samples, wav.rate);
  const h = Float64Array.from(x.subarray(0, IR_LEN));          // compute in double like numpy, convert to f32 only at the end
  const f = Math.min(64, h.length);
  for (let i = 0; i < f; i++) h[h.length - f + i] *= 0.5 * (1 + Math.cos((Math.PI * i) / f));
  let e = 0;
  for (const v of h) e += v * v;
  const norm = Math.sqrt(e);
  if (!(norm > 0)) throw new WavError('IR is silent (all zeros)');
  return { taps: Float32Array.from(h, (v) => v / norm), norm };
}
