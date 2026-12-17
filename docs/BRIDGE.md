# GD32-Brücke: Original-Bedienoberfläche steuert NAM

Ab v0.5 spricht `ge150_nam_test.bin` das Mooer-Protokoll. Die **originale GD32-Firmware bleibt drauf**.
Display, Taster, Fußtaster und Regler funktionieren weiter, steuern aber unsere DSP-Kette:

```
Eingang → Gain → NAM A2-Lite → EQ (Bass/Mid/Treble/Presence) → Cab-IR → Master → Ausgang
```

## Zuordnung (Vermutung aus der Firmware-Analyse, per RTT-Log überprüfbar)
| Mooer-UI | Frame | wirkt auf |
|---|---|---|
| AMP an/aus | `F3 81` | NAM an / Bypass |
| AMP-Typ | `F3 81` (d3) | Modell-Slot (derzeit nur 1 Modell eingebaut) |
| AMP Gain | `F3 82` | Eingangsverstärkung −20…+20 dB |
| AMP Bass / Mid / Treble | `F3 83/84/85` | ±12 dB bei 120 Hz / 800 Hz / 3,2 kHz |
| AMP Presence | `F3 86` | ±12 dB High-Shelf 6,5 kHz |
| AMP Master | `F3 87` | Ausgang −36…0 dB |
| CAB an/aus + Typ | `F4 81` | IR an/aus, IR-Slot = Typ mod 10 |
| IR-Upload (Editor/Boot) | `FE EF 02 slot 01` + 1536 Byte | IR-Slot 0–9, automatisch 44,1 → 48 kHz umgerechnet |

Annahme: Die Reglerwerte laufen von 0 bis 100. Bis der GD32 Werte schickt, gelten neutrale Defaults (alles Mitte, Master 100).

Handshake wie beim Original: nach dem Boot `AA AA 00 00`. Auf `FB 86` (das „Hallo“ des GD32) wird bis zu dreimal mit `AA AA 00 00` geantwortet, `E0 83` wird mit `E0 84 00 00` quittiert.

## Debug-Ausgabe über SWD (RTT)
Auf der UART zum GD32 läuft im NAM-Build **kein Text** mehr, damit der GD32 nicht durcheinanderkommt.
Alle Meldungen gehen per SEGGER RTT über den Debugger:

```
pyocd rtt -t mimxrt1050_quadspi
# falls der Block nicht gefunden wird (Adresse aus build/ge150_nam_test.map, Symbol _SEGGER_RTT):
pyocd rtt -t mimxrt1050_quadspi --address 0x20000960 --size 0x100
```

Beispielausgabe:
```
RX f3 82 00 00 4b  val=75
  -> amp on slot 5 gain 10 bass 0 mid -12 treb 12 pres -12 out -7 | cab on ir 3
IR slot 3 uploaded (h[0..2] = 8999 4040 1598)
SAI1 f=24000 L=-38dB R=-144dB ... | NAM cpu avg=xx% max=yy% ... | gd32 frames=123 junk=0
```

**Beim ersten Test bitte:** Jeden Regler einmal drehen und Block an/aus schalten, dann das RTT-Log schicken.
Damit lässt sich die Zuordnung (welcher Block ist AMP/CAB, Wertebereiche) sicher bestätigen.

## Kosten (Emulation, Instruktionen pro Sample bei 48 kHz)
| Teil | Instr./Sample | obere Grenze CPU (CPI = 1) |
|---|---|---|
| NAM A2-Lite | ~3.800 | ~30 % |
| Cab-IR 560 Taps | ~810 | ~6,5 % |
| EQ, Gain, Rest | ~90 | <1 % |
| **gesamt** | **~4.700** | **~38 %** (realistisch eher 25–30 %) |

## Getestet (Emulation)
- Boot, Handshake auf der UART (nur `AA AA 00 00`, kein Text)
- Simulierte GD32-Frames inkl. Müll-Bytes, Resync, `E0 83`-Quittung
- IR-Upload im Mooer-Format: bitgenau gespeichert
- Resampling 44,1 → 48 kHz: Frequenzgang ±0,1 dB zum Original
- Komplette Kette NAM → EQ → IR gegen Python-Referenz: 99,5 dB SNR
- EQ-Frequenzgang geprüft

## Erster Lauf auf Hardware (2026-12-14): HardFault durch unausgerichteten NVIC-Zugriff
`REG32(NVIC_IPR(IRQ_SAI2)) = 0x20` schrieb 32 Bit auf 0xE000E439 -> UsageFault.UNALIGNED -> HardFault, danach hing der Chip
(SWD ohne Reset nicht mehr erreichbar). Die Emulation (Unicorn) hat das nicht gemeldet. Fix: NVIC_IPR byteweise (`REG8`).
Diagnose-Weg: SWD **unter Reset** (CON2 Pin 5 an Probe GP1) verbinden, `halt`, CFSR/HFSR + gesicherten Rahmen bei SP lesen.
Merke: Flash-Zugriff `-O connect_mode=under-reset`; ohne Reset-Leitung ist ein hängender RT1052 kaum zu retten.
