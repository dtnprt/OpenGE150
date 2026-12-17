# NAM-Werkzeuge

- `../src/nam_a2lite.c` – optimierter A2-Lite-Kern (Firmware), bitgenau zu NeuralAmpModelerCore
- `nam_a2lite_reference_port.c` – erste, direkte Portierung (zum Vergleichen)
- `pc_render.c` – PC-Test: `.namb` + Roh-float32 (48 kHz, mono) rein → Roh-float32 raus
- `../../nam/tools/m7eval.py` – baut den Kern für Cortex-M7, zählt Instruktionen pro Sample (Unicorn) und prüft die Genauigkeit
- `../tools/nam2namb.py` – `.nam` (A2) → `.namb`

## Messergebnisse (Emulation, Instruktionen pro Sample)
| Variante | Instr./Sample | FP-Ops | Speicher | geschätzt @600 MHz/48 kHz |
|---|---|---|---|---|
| direkte Portierung | 5176 | 2107 | 1915 | 24–41 % |
| optimiert (Tiling, Mirror-Ringe, vmaxnm) | 4030 | 2109 | 1716 | 19–32 % |
| + `-DNAM_FOLD_BIAS=1` | 3938 | 2088 | 1646 | 19–31 % (nicht mehr bitgenau, 95 dB SNR nach dem Einschwingen) |

Untergrenze durch das Modell: 1728 FMAs pro Sample (≈ 14 %). Die echte Last zeigt die Firmware per DWT-Zähler auf der UART.

PC-Test:
```
gcc -O2 -Isrc nam_tools/pc_render.c src/nam_a2lite.c -lm -o pc_render
python3 tools/nam2namb.py mein_modell.nam
./pc_render mein_modell.namb in.f32 out.f32 32
```
