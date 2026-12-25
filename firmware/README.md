# GE150 Custom Firmware v0.5 – Passthrough + NAM-A2-Lite-Test

Eigene Firmware für den i.MX RT1052 im Mooer GE150, ohne SDK, registernah.
Ziel dieses Schritts: Der Audioweg funktioniert, Taktung und Pins stimmen, Debug-Ausgabe über UART.
Danach kommt NAM A2-Lite in `audio_process()`.

## Was die Firmware macht
- Eigener **Boot-Header** (`src/boot_header.c`: FCB/IVT, erste 8 KB) → gleiches Flash-Setup wie das Original, kein DCD, SDRAM bleibt aus
- Schaltet die Watchdogs ab und taktet wie das Original: **600 MHz** (DCDC 1,25 V, PLL1 1200 MHz / 2), IPG 150 MHz
- Audio-PLL 722,5344 MHz → SAI1-MCLK 11,2896 MHz (= 256 × 44,1 kHz)
- **SAI1 als Master** (I²S, 2 × 32 Bit, 44,1 kHz), **SAI2 als Slave** – Registerwerte 1:1 wie das Original
- Reset-Puls an GPIO2_IO31 vor SAI2 (wie das Original), GPIO1_IO25 high, Heartbeat-LED GPIO2_IO30
- Jedes SAI schleift seinen Eingang auf seinen Ausgang (Gain 1,0)
- **UART-Diagnose** auf LPUART5 (GPIO_B1_12 = TX), 115200 8N1 – das ist die Leitung zum GD32. Abgreifen an GD32 Pin 43 (PA10) mit Pico GP5 (RX) + GND:
  ```
  === GE150 custom firmware: passthrough v0.2 ===
  CBCDR=... CBCMR=... PLL_ARM=80002064 PLL_AUDIO=8010201E
  SAI1 f=22050 L=-38dB R=-144dB err=0  | SAI2 f=0 L=-144dB R=-144dB err=0
  ```
  `f` = verarbeitete Frames, `L`/`R` = Spitzenpegel der Eingänge pro halbe Sekunde.
  Damit siehst du sofort, auf welchem SAI und Slot die Gitarre ankommt.

Nicht enthalten: GD32-Kommunikation (Display zeigt evtl. Unsinn oder hängt), USB, Presets.

## Zwei Images
| Datei | Inhalt |
|---|---|
| `ge150_passthrough.bin` | 44,1 kHz wie das Original, jeder SAI-Eingang → eigener Ausgang. **Zuerst testen.** |
| `ge150_nam_test.bin` | SAI1 auf **48 kHz**: Eingang links → Gain → **NAM A2-Lite** → EQ → **Cab-IR** → Master → Ausgang L+R. **Gesteuert über die Original-GD32-Oberfläche** (siehe `BRIDGE.md`). Debug-Ausgabe per RTT über SWD (`pyocd rtt`), nicht mehr auf der UART. |

NAM-Kern: `src/nam_a2lite.c`, optimiert (geschätzt 19–32 % CPU) und bitgenau gegen NeuralAmpModelerCore verifiziert, auch direkt im Firmware-Binary. Details in `nam_tools/README.md`. Läuft blockweise (32 Samples) im PendSV-Interrupt, Latenz ca. 1,3 ms.
FlexRAM wie Original: DTCM 320 KB, ITCM 128 KB, OCRAM 64 KB. Der NAM-Zustand (~100 KB) liegt im DTCM.
Eigene Modelle: `python3 tools/nam2namb.py modell.nam` (nur A2 bzw. A2-Lite). Modelle und IRs liegen nicht in der Firmware: `tools/make_pack.py` baut daraus ein Paket, `tools/ogtool.py upload` lädt es per USB-MIDI in den Flash. Ohne Paket läuft das Signal im Bypass.

## Neu in v0.5
- GD32-Brücke: Original-Display/Taster/Regler steuern NAM, EQ, Cab-IR und Master (`BRIDGE.md`)
- Cab-IR-Faltung (bis 1024 Taps), IR-Upload aus dem Mooer-Editor bzw. beim Boot, automatisch 44,1 → 48 kHz
- 4-Band-EQ, Debug-Ausgabe über SEGGER RTT
- Build mit FMA-Fusion (`-std=gnu11 -ffp-contract=fast`): NAM ~45 % schneller als im v0.4-Build

## Vorher: Backup!
Mit der Pico-Debugprobe (GP2 = SWCLK, GP3 = SWDIO, GND):
```
pip install pyocd
pyocd cmd -t mimxrt1050_quadspi
> halt
> savemem 0x60000000 0x400000 ge150_backup_full.bin
> exit
```
Prüfen: Die Datei muss mit `FCFB` beginnen, und ab Offset 0x1000 muss `D1 00 20 41` stehen.
Am besten zweimal dumpen und vergleichen.

## Flashen
```
pyocd flash -t mimxrt1050_quadspi -a 0x60000000 ge150_passthrough.bin
# danach:
pyocd flash -t mimxrt1050_quadspi -a 0x60000000 ge150_nam_test.bin
```
Dann Reset bzw. Strom aus und wieder an.

## Zurück zur Original-Firmware
```
pyocd flash -t mimxrt1050_quadspi -a 0x60000000 ge150_backup_full.bin
```
Die SWD-Pins (GPIO_AD_B0_06/07) fasst diese Firmware nicht an, der Debugzugang bleibt also immer erhalten.

Hinweis: Der Flash-Algorithmus von pyOCD für `mimxrt1050_quadspi` ist für das NXP-EVK gedacht.
Er sollte mit dem 4-MB-QSPI-Flash des GE150 funktionieren. Falls nicht, gibt es zwei Alternativen:
J-Link (Segger-Flashloader für MIMXRT1052 + QSPI) oder der ROM-Serial-Downloader über USB (`blhost`).

## Bauen
```
sudo apt install gcc-arm-none-eabi
make                      # build/ge150_passthrough.bin + build/ge150_nam_test.bin
make DEFS=-DROUTE_MODE=1  # SAI1-Eingang links auf alle Ausgänge
make DEFS=-DCPU_600MHZ=0  # ROM-Takt beibehalten (falls 600 MHz Probleme macht)
```

## Speicherlayout
| Bereich | Inhalt |
|---|---|
| 0x60000000 | eigener Boot-Header (8 KB) |
| 0x60002000 | Vektortabelle, Code |
| ITCM 0x00000000 (128 KB) | `.ramfunc` – Audio-ISR/DSP |
| DTCM 0x20000000 (128 KB) | Daten, Stack |
| OCRAM 0x20200000 (256 KB) | `.ocram` – große Puffer |
| SDRAM 0x80000000 (32 MB) | nicht initialisiert, bei Bedarf im C-Code starten (Boot-Header dafür nicht ändern) |

## Getestet
- Build mit arm-none-eabi-gcc 13.2, 11 KB Image
- Boot von Reset in Unicorn-Emulation: Watchdogs, Clocks, PLL-Lock, UART-Ausgabe, Hauptschleife
- SAI1-/SAI2-Registerwerte mit dem Original verglichen: identisch
- Audio-ISR mit simulierter FIFO: bitgenauer Passthrough, Pegelmessung korrekt
- **Auf echter Hardware noch nicht getestet**
