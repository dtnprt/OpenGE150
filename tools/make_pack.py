#!/usr/bin/env python3
"""Baut ein OpenGE150-Profilpaket (Modelle + Cab-IRs) fuer den QSPI-Flash des RT1052.

Aufruf:
  make_pack.py -o pack.bin \
      --model "Twin Clean=/pfad/a.nam" --model "ENGL Crunch=/pfad/b.nam" ... \
      --ir "Mesa V30=/pfad/c.wav" ...

Paketformat (little endian, Offsets relativ zum Paketanfang, Ziel: 0x60080000):
  0   u32 magic 'OGPK'        4  u32 version (1)
  8   u8  n_models            9  u8 n_irs         12 u32 total_size
  16  u32 crc32 ueber [64, total_size)
  64  Modelltabelle  n_models * 64 B: name[40] | u32 off | u32 nweights | f32 trim_db | f32 reserved | u32[2]
  ..  IR-Tabelle     n_irs   * 64 B: name[40] | u32 off | u32 len | u32 rate | f32 gain | u32[2]
  ..  Daten: Modelle = nweights * f32 (A2-Lite, Reihenfolge wie .nam), IRs = len * f32 @48 kHz
trim_db gleicht die Ausgangslautheit der Modelle an (NAM-Metadaten 'loudness' -> Ziel TARGET_LOUDNESS).
"""
import argparse, json, os, struct, sys, tempfile, wave, zlib
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'nam', 'tools'))
import nam2namb  # noqa: E402

NW = 1871
IR_LEN = 560
TARGET_LOUDNESS = -20.0     # dB, Zielpegel nach Trim
MAX_TRIM = 24.0


def load_model(path, name):
    with tempfile.TemporaryDirectory() as d:
        out = os.path.join(d, 'm.namb')
        nam2namb.convert(path, out, name)
        b = open(out, 'rb').read()
    assert b[:4] == b'NAMB'
    w = b[128:128 + 4 * NW]
    assert len(w) == 4 * NW
    nam = json.load(open(path))
    sub, top = nam2namb.find_lite(nam)                     # Lautheit des tatsaechlich laufenden (kleinsten) Teilmodells
    meta = dict(top); meta.update(sub.get('metadata') or {})
    loud = meta.get('loudness')
    trim = 0.0 if loud is None else max(-MAX_TRIM, min(MAX_TRIM, TARGET_LOUDNESS - float(loud)))
    return w, trim, loud


def load_ir(path):
    wf = wave.open(path, 'rb')
    n, ch, sw, rate = wf.getnframes(), wf.getnchannels(), wf.getsampwidth(), wf.getframerate()
    raw = wf.readframes(n)
    if sw == 3:
        a = np.frombuffer(raw, dtype=np.uint8).reshape(-1, 3).astype(np.int32)
        v = (a[:, 0] | (a[:, 1] << 8) | (a[:, 2] << 16))
        v = np.where(v & 0x800000, v - (1 << 24), v).astype(np.float64) / 2**23
    elif sw == 2:
        v = np.frombuffer(raw, dtype='<i2').astype(np.float64) / 2**15
    else:
        raise SystemExit(f'{path}: {sw * 8}-bit nicht unterstuetzt')
    v = v.reshape(-1, ch)[:, 0]
    if rate != 48000:
        raise SystemExit(f'{path}: {rate} Hz, erwartet 48000 (bitte vorher resamplen)')
    h = v[:IR_LEN].copy()
    f = min(64, len(h))                                  # sanftes Ausblenden am Ende
    h[-f:] *= 0.5 * (1 + np.cos(np.pi * np.arange(f) / f))
    norm = float(np.sqrt(np.sum(h ** 2)))
    h = h / norm                                         # L2-Norm 1
    return h.astype('<f4').tobytes(), len(h), norm


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('-o', '--output', required=True)
    ap.add_argument('--model', action='append', default=[], help='"Name=pfad.nam"')
    ap.add_argument('--ir', action='append', default=[], help='"Name=pfad.wav"')
    a = ap.parse_args()
    models = [m.split('=', 1) for m in a.model]
    irs = [m.split('=', 1) for m in a.ir]
    nm, ni = len(models), len(irs)
    off = 64 + 64 * (nm + ni)
    mt, it, data = b'', b'', b''
    for name, path in models:
        w, trim, loud = load_model(path, name)
        mt += struct.pack('<40sIIffII', name.encode()[:39], off + len(data), NW, trim, 0.0, 0, 0)
        data += w
        print(f'Modell  {name:<16} loudness {loud}  trim {trim:+.1f} dB')
    for name, path in irs:
        h, n, norm = load_ir(path)
        it += struct.pack('<40sIIIfII', name.encode()[:39], off + len(data), n, 48000, norm, 0, 0)
        data += h
        print(f'IR      {name:<16} {n} Taps, Norm {norm:.3f}')
    body = mt + it + data
    total = 64 + len(body)
    total += (-total) % 4
    body += b'\0' * (total - 64 - len(body))
    crc = zlib.crc32(body) & 0xFFFFFFFF
    hdr = struct.pack('<4sIBBHII', b'OGPK', 1, nm, ni, 0, total, crc).ljust(64, b'\0')
    open(a.output, 'wb').write(hdr + body)
    print(f'{a.output}: {total} Byte, {nm} Modelle, {ni} IRs, CRC {crc:08x}')


if __name__ == '__main__':
    main()
