#!/usr/bin/env python3
"""Convert a NAM A2 model (.nam, JSON) into a compact binary .namb for the GE150 firmware.

.namb layout (little endian, 128-byte header + payload):
  0   char[4]  magic "NAMB"
  4   u16      format version (1)
  6   u16      architecture (1 = A2-Lite, 3 channels)
  8   u32      sample rate (48000)
  12  u32      number of weights N
  16  f32      loudness (dB, from metadata, NaN if missing)
  20  f32      input_level_dbu (NaN if missing)
  24  f32      output gain metadata (NaN if missing)
  28  u32      receptive field in samples
  32  char[64] model name (UTF-8, zero padded)
  96  u8[28]   reserved (0)
  124 u32      CRC32 of the payload (weights)
  128 f32[N]   weights in .nam order
"""
import json, math, struct, sys, zlib, os, argparse

A2_K = [6]*14 + [15, 15] + [6]*7
A2_D = [1, 3, 7, 17, 41, 101, 239]*2 + [1, 13] + [1, 3, 7, 17, 41, 101, 239]
NWEIGHTS_LITE = 1871


def find_lite(nam):
    """Return (wavenet_model_dict, top_metadata) for the A2-Lite (3-channel) model."""
    top_meta = nam.get('metadata', {}) or {}
    arch = nam.get('architecture')
    if arch == 'SlimmableContainer':
        subs = nam['config']['submodels']
        for s in sorted(subs, key=lambda s: s['max_value']):
            m = s['model']
            if m.get('architecture') == 'WaveNet' and m['config']['layers'][0]['channels'] == 3:
                return m, top_meta
        raise SystemExit('no 3-channel (A2-Lite) submodel in this container')
    if arch == 'WaveNet':
        return nam, top_meta
    raise SystemExit(f'unsupported architecture {arch!r} (need A2 / SlimmableContainer)')


def check_a2_lite(m):
    c = m['config']
    if len(c['layers']) != 1:
        raise SystemExit('expected exactly one layer array')
    l = c['layers'][0]
    errs = []
    if l['channels'] != 3 or l.get('bottleneck', 3) != 3: errs.append('channels/bottleneck != 3')
    if l['input_size'] != 1 or l['condition_size'] != 1: errs.append('input/condition size != 1')
    if l['kernel_sizes'] != A2_K: errs.append('kernel sizes differ')
    if l['dilations'] != A2_D: errs.append('dilations differ')
    for a in l['activation']:
        if a.get('type') != 'LeakyReLU' or abs(a.get('negative_slope', 0) - 0.01) > 1e-7:
            errs.append('activation is not LeakyReLU(0.01)'); break
    h = l.get('head', {})
    if h.get('out_channels') != 1 or h.get('kernel_size') != 16 or not h.get('bias'): errs.append('head != 3->1 K16 bias')
    if l.get('head1x1', {}).get('active'): errs.append('head1x1 active')
    if not l.get('layer1x1', {}).get('active', True): errs.append('layer1x1 inactive')
    for k, v in l.items():
        if k.endswith('_film') and isinstance(v, dict) and v.get('active'): errs.append(f'{k} active')
    if any(g != 'none' for g in l.get('gating_mode', [])): errs.append('gating used')
    if l.get('groups_input', 1) != 1 or l.get('groups_input_mixin', 1) != 1: errs.append('grouped convs')
    if len(m['weights']) != NWEIGHTS_LITE: errs.append(f"{len(m['weights'])} weights, expected {NWEIGHTS_LITE}")
    sr = m.get('sample_rate', 48000)
    if int(round(sr)) != 48000: errs.append(f'sample rate {sr} != 48000')
    if errs:
        raise SystemExit('not an A2-Lite model: ' + '; '.join(errs))


def receptive_field():
    return 1 + sum((k - 1) * d for k, d in zip(A2_K, A2_D)) + 15


def convert(src, dst, name=None):
    nam = json.load(open(src))
    m, top_meta = find_lite(nam)
    check_a2_lite(m)
    meta = dict(top_meta); meta.update(m.get('metadata', {}) or {})
    def f(key):
        v = meta.get(key)
        return float(v) if isinstance(v, (int, float)) else float('nan')
    w = m['weights']
    payload = struct.pack('<%df' % len(w), *w)
    name = (name or meta.get('name') or os.path.splitext(os.path.basename(src))[0]).encode('utf-8')[:63]
    hdr = struct.pack('<4sHHII fff I 64s 28s I', b'NAMB', 1, 1, 48000, len(w),
                      f('loudness'), top_meta.get('input_level_dbu', f('input_level_dbu')) if isinstance(top_meta.get('input_level_dbu'), (int, float)) else f('input_level_dbu'),
                      f('gain'), receptive_field(), name, b'\0' * 28, zlib.crc32(payload) & 0xFFFFFFFF)
    assert len(hdr) == 128, len(hdr)
    open(dst, 'wb').write(hdr + payload)
    return len(hdr) + len(payload), name.decode()


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description='NAM A2 (.nam) -> GE150 .namb (A2-Lite)')
    ap.add_argument('input'); ap.add_argument('output', nargs='?')
    ap.add_argument('--name', help='display name stored in the file (max 63 bytes)')
    a = ap.parse_args()
    out = a.output or os.path.splitext(a.input)[0] + '.namb'
    size, nm = convert(a.input, out, a.name)
    print(f'{out}: {size} bytes, "{nm}", A2-Lite, 48 kHz')
