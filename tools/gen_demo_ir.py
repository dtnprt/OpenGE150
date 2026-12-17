#!/usr/bin/env python3
"""Erzeugt eine synthetische Demo-Cab-IR (48 kHz, 560 Taps, 24-Bit-WAV, mono). Keine fremden Daten: reine Rechenkurve.

Kurve (grob 4x12-artig): Hochpass 80 Hz, Resonanz +5 dB @ 110 Hz, leichte Senke @ 500 Hz, Praesenz +5 dB @ 2,8 kHz,
steiler Tiefpass um 5,5 kHz. Minimalphasig ueber das Cepstrum, am Ende ausgeblendet. MIT-Lizenz wie der Rest des Projekts.
Aufruf: gen_demo_ir.py [ausgabe.wav]
"""
import sys, wave
import numpy as np

FS, N, NFFT = 48000, 560, 1 << 15


def bump(f, f0, gain_db, q):
    return gain_db * np.exp(-0.5 * (np.log2(np.maximum(f, 1e-3) / f0) * q) ** 2)


def mag_db(f):
    hp = -10 * np.log10(1 + (80.0 / np.maximum(f, 1e-3)) ** 4)           # 2. Ordnung
    lp = -10 * np.log10(1 + (np.maximum(f, 1e-3) / 5500.0) ** 8)         # 4. Ordnung
    return hp + lp + bump(f, 110, 5.0, 3.0) + bump(f, 500, -3.0, 2.0) + bump(f, 2800, 5.0, 2.5)


def design():
    f = np.fft.rfftfreq(NFFT, 1 / FS)
    m = 10 ** (mag_db(f) / 20)
    logm = np.log(np.maximum(m, 1e-9))
    c = np.fft.irfft(logm, NFFT)                                         # reelles Cepstrum
    fold = np.zeros(NFFT); fold[0] = c[0]; fold[1:NFFT // 2] = 2 * c[1:NFFT // 2]; fold[NFFT // 2] = c[NFFT // 2]
    h = np.fft.irfft(np.exp(np.fft.rfft(fold)), NFFT)[:N]                # minimalphasig
    fade = 96
    h[-fade:] *= 0.5 * (1 + np.cos(np.pi * np.arange(fade) / fade))
    return h / np.max(np.abs(h)) * 0.9


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else 'demo_cab.wav'
    h = design()
    v = np.round(h * (2 ** 23 - 1)).astype(np.int32)
    raw = b''.join(int(x & 0xFFFFFF).to_bytes(3, 'little') for x in v)
    with wave.open(out, 'wb') as w:
        w.setnchannels(1); w.setsampwidth(3); w.setframerate(FS); w.writeframes(raw)
    print(f'{out}: {N} Taps @ {FS} Hz')


if __name__ == '__main__':
    main()
