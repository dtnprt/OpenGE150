#!/usr/bin/env python3
"""Synthetische 'Gitarren-DI'-Testsignale (Karplus-Strong) als 16-Bit-Mono-WAV, 44,1 kHz, ca. -20 dBFS.
Aufruf: gen_guitar_di.py <Ausgabeordner>"""
import sys, wave, numpy as np
SR = 44100
rng = np.random.default_rng(1)

def pluck(freq, dur, decay=0.996, bright=0.5):
    n = int(SR / freq)
    buf = rng.uniform(-1, 1, n) * 0.5
    buf = np.convolve(buf, [bright, 1 - bright], "same")      # etwas weicherer Anschlag
    out = np.empty(int(dur * SR))
    for i in range(len(out)):
        out[i] = buf[i % n]
        buf[i % n] = decay * 0.5 * (buf[i % n] + buf[(i + 1) % n])
    return out

def mix(events, total):
    y = np.zeros(int(total * SR))
    for t, freqs, dur in events:
        for k, f in enumerate(freqs):                           # Akkord: Saiten leicht versetzt anschlagen
            s = pluck(f, dur)
            a = int((t + 0.012 * k) * SR)
            y[a:a + len(s)] += s[: len(y) - a]
    return y

def save(path, y, peak_db=-12.0):
    y = y / np.max(np.abs(y)) * 10 ** (peak_db / 20)
    with wave.open(path, "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR)
        w.writeframes((y * 32767).astype("<i2").tobytes())
    print(path, "%.1f s" % (len(y) / SR))

def note(m):
    return 440.0 * 2 ** ((m - 69) / 12)

out = sys.argv[1] if len(sys.argv) > 1 else "."
import os; os.makedirs(out, exist_ok=True)
E, A, D, G, B = 40, 45, 50, 55, 59
# 1) Akkorde: Em, C, G, D (je 2 s)
ch = [[E, E+7, A+7, D+7, G+7, E+31], [A+3, E+7, A+7, D+12, G+9, E+27], [E+3, A+2, D+5, G+4, B+3, E+31], [D+7, A+7, D+14, G+12, B+8, E+30]]
ev = [(i * 2.0, [note(m) for m in c], 2.4) for i, c in enumerate(ch)]
save(os.path.join(out, "di_chords.wav"), mix(ev, 9.0))
# 2) Palm-Mute-Riff E2 (Achtel, 110 BPM)
step = 60 / 110 / 2
riff = [E, E, E, E+3, E, E, E+5, E+3] * 2
ev = [(i * step, [note(m)], step * 0.9) for i, m in enumerate(riff)]
y = mix(ev, step * len(riff) + 0.5)
save(os.path.join(out, "di_riff.wav"), y)
# 3) Einzeltöne / Skala (A-Moll-Pentatonik), laenger ausklingend
sc = [A, A+3, A+5, A+7, A+10, A+12, A+10, A+7, A+5, A+3, A]
ev = [(i * 0.7, [note(m)], 1.5) for i, m in enumerate(sc)]
save(os.path.join(out, "di_scale.wav"), mix(ev, 0.7 * len(sc) + 1.0))
# 4) Sweep 80 Hz - 8 kHz (Frequenzgang/Pegel pruefen)
t = np.arange(int(8 * SR)) / SR
f = 80 * (8000 / 80) ** (t / 8)
save(os.path.join(out, "sweep.wav"), np.sin(2 * np.pi * np.cumsum(f) / SR), peak_db=-20.0)
