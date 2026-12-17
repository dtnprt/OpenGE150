# Mooer GE150 – Hardware-Notizen aus Firmware V1.3.8

Quelle: `MOOER_GE150.mr` aus `Mooer_GE150_WIN_Setup_V1.3.8.exe`, statisch analysiert (Ghidra 11.4.2 + Unicorn-Emulation).
Mit "?" markierte Punkte sind Vermutungen und müssen an der Hardware geprüft werden.

## .mr-Container
| Offset | Inhalt |
|---|---|
| 0x000 | Header `Mooer_TAG` + `MOOER_GE150` (0x80 Bytes) |
| 0x080 | Teil-Header (0x200): `Mooer_TAG`, 0x81, ID, End-Offset u32, Länge u32, Version |
| 0x280 | GD32F103-Image, 0x54400 Bytes, Basis 0x08000000 |
| 0x54680 | Teil-Header |
| 0x54880 | RT1052-FlexSPI-Image, 0xBDE00 Bytes, Basis 0x60000000 |

Keine Verschlüsselung, keine Signatur gefunden. Eine CRC-Prüfung im Updater oder Gerät ist noch nicht untersucht.

## i.MX RT1052 (MIMXRT1052DVL6B)
- Boot: FlexSPI-NOR, QSPI 4 MB, FCB bei 0x0, IVT bei 0x1000, Entry 0x60002000, **HAB/CSF = 0 (unsigniert)**
- DCD: SEMC-SDRAM 32 MB bei 0x80000000 (entspricht der DCD des IMXRT1050-EVKB)
- FlexRAM: Initial-SP 0x20050000, also großer DTCM; Code teils im ITCM
- ARMCC-Scatterload (Region$$Table @ 0x60002710):
  - ITCM 0x00000000 ← Kopie von 0x60002760, 0x1D2B0 Bytes
  - DTCM 0x20000000 ← LZ-komprimiert, 0xD4E4 Bytes
  - SDRAM 0x80000000 ← Kopie, 0x344B8 Bytes
  - SDRAM 0x800344B8 ← „komprimiert“, ~29,7 MB, aber fast komplett Nullen → Audio-/Looper-Puffer
  - DTCM 0x2000D4E4 ← Zero-Init, 0x19FAC Bytes

### Pinmux (BOARD_InitPins @ 0x60005624, per Emulation ermittelt)
| Pad | ALT | Funktion |
|---|---|---|
| GPIO_AD_B0_12 / _13 | ALT2 | LPUART1 TX / RX (gemuxt, aber im Betrieb ohne Interrupt – vermutlich ungenutzt) |
| GPIO_B1_12 / _13 | ALT1 | **LPUART5 TX / RX** = Verbindung zum GD32 (USART1), 115200 8N1; Original-printf() läuft auch hierüber |
| GPIO_SD_B0_00…05 | ALT0 | **USDHC1** CMD/CLK/DATA0–3 (SD/eMMC → unbestückter BGA-Footprint?) |
| GPIO_B1_14 | ALT5 | GPIO2_IO30 (Funktion ?) |
| GPIO_SD_B1_03 | ALT3 | **SAI1_MCLK** |
| GPIO_AD_B1_12 | ALT3 | **SAI1_RX_DATA0** |
| GPIO_AD_B1_13 | ALT3 | **SAI1_TX_DATA0** |
| GPIO_AD_B1_14 | ALT3 | **SAI1_TX_BCLK** |
| GPIO_AD_B1_15 | ALT3 | **SAI1_TX_SYNC** |
| GPIO_AD_B0_10 | ALT3 | **SAI2_MCLK** |
| GPIO_AD_B0_08 | ALT3 | **SAI2_RX_DATA0** |
| GPIO_AD_B0_09 | ALT3 | **SAI2_TX_DATA0** |
| GPIO_AD_B0_05 | ALT3 | **SAI2_TX_BCLK** |
| GPIO_AD_B0_04 | ALT3 | **SAI2_TX_SYNC** |
| GPIO_B1_04…07 | ALT1 | **LPSPI4** PCS0 / SDI / SDO / SCK – RT1052 ist Master, 8 Bit; Gegenstelle unbekannt (Volume-/Gain-Chip?) |
| GPIO_AD_B1_09 | GPIO | GPIO1_IO25 (separat initialisiert @ 0x60009d8c) |
| GPIO_B1_15 | GPIO | GPIO2_IO31 (separat initialisiert @ 0x60009d8c) |

Pad-Config überall 0x10B0 (Standardwert der NXP-SDK-Beispiele).

### SAI1-Setup (FUN @ ~0x6001ca90)
- CCM CSCMR1.SAI1_CLK_SEL = 2 → Audio PLL (PLL4)
- CS1CDR: SAI1 PRED = 0, PODF = 63 → MCLK = PLL4 / 64
- IOMUXC_GPR1 Bit 19 = SAI1_MCLK_DIR → MCLK wird ausgegeben
- **44 100 Hz, 32-Bit-Wörter, TX und RX synchron, Master**
- SAI2 wird analog konfiguriert (GPR1 Bit 20); SAI1 und SAI2 sind also zwei Stereo-Pfade (2 Codecs bzw. ADC/DAC-Paare?)

Kein LPI2C-Zugriff im analysierten Code gefunden → Codecs vermutlich im Hardware-Mode oder per SPI gesteuert. **Chip-Markierungen der Codecs prüfen!**

### Sonstiges
- USB OTG1 wird benutzt (USB-Audio / OTG am RT1052)
- PIT, GPT1/2 und eDMA werden benutzt

## GD32F103RET6
- Image ab 0x08000000, SP 0x20009D10, Reset 0x08004149
- Peripherie im Code: USART1, SPI2, USBD (ST-USB-Lib, HID), ADC1 (Expression-Pedal / Potis), TIM2/3
- UI-Strings: Effekt- und Menünamen, `..\USER\menu.c`, `..\Drivers\adc.c`

## Dateien im Paket
- `GE150_RT1052_v1.3.8.c` – Ghidra-Pseudo-C (1026 Funktionen inkl. ITCM/SDRAM-Code)
- `GE150_GD32F103_v1.3.8.c` – Ghidra-Pseudo-C (812 Funktionen)
- `rt_itcm_00000000.bin`, `rt_dtcm_20000000.bin`, `rt_sdram_80000000_code.bin` – Speicherabbilder nach dem Scatterload
- `tools/` – scatter.py (Unicorn-Scatterload), Ghidra-Headless-Skripte (SetupMem, FindFuncs, ExportC)

## GD32F103RET6 – Details (aus Firmware-Analyse)
Firmware basiert auf STM32-HAL (HAL_GPIO_Init @ 0x0800D2E8, WritePin @ 0x0800D4FA).

### Display
- **ST7789**, 320 × 240 (Querformat, MADCTL 0xB0), RGB565
- **8080-Parallelbus 8 Bit, per GPIO gebitbangt**:

| Signal | Pin |
|---|---|
| D0–D7 | PB2–PB9 (ein BSRR-Zugriff pro Byte) |
| CS | PB1 |
| DC/RS | PC13 |
| WR | PC14 |
| RD | PC15 (dauerhaft high) |
| RESET | PB0 |
| Backlight | **PA15, active-low** (Low = an). Per Binärcode-Test bestätigt (2026-12-14). Nach Reset ist PA15 der JTAG-Pin JTDI mit Pull-up = Backlight aus; erst `AFIO_MAPR.SWJ_CFG` setzen (JTAG aus), dann PA15 als Ausgang auf Low. PC0/PB10/PC2 waren falsch |

- Init-Sequenz: `11` (100 ms) · `B2 0C 0C 00 33 33` · `B7 35` · `3A 05` · `36 B0` · `BB 1C` · `C2 01` · `C3 12` · `C4 20` · `C6 0F` · `D0 A4 A2` · `E0 D0 00 05 0D 0F 2B 3B 44 4A 18 0F 0B 1F 22` · `E1 D0 00 05 0D 10 2B 3D 54 50 2F 1F 1F 1F 23` · `2B 0000 00EF` · `2A 0000 013F` · `29` · `2C`

### Schnittstellen
- **USART1** (PA9 TX, PA10 RX): 115200 8N1 → RT1052 LPUART5
- **SPI2 Master** (PB13 SCK, PB14 MISO, PB15 MOSI), Mode 0, /4 → vermutlich SPI-Flash (SOIC-8 neben dem GD32) für Grafiken/Presets; CS evtl. PA2
- **USBD** (USB Full-Speed, HID) → Editor-Software am PC
- **ADC1** → MASTER-Poti, Expression-Pedal (Pins noch offen, vermutlich PC1/PC2)
- TIM2 / TIM3 → vermutlich Drehencoder im Encoder-Mode (PA0/PA1 = TIM2 CH1/CH2, PC6/PC7 = TIM3 CH1/CH2 Remap)
- 74HC595 (TSSOP-16 oberhalb des GD32) → LEDs

### GPIO (MX_GPIO_Init @ 0x08018574)
- Eingänge mit Pull-up (Taster/Fußtaster/Encoder): PA0, PA1, PA8, PB11, PC3, PC4, PC6, PC7, PC8, PC10, PC12, PD2
- Ausgänge: PA2–PA7, PB0–PB10, PB12, PC0, PC5, PC9–PC11, PC13–PC15
- Genaue Zuordnung Taster ↔ Pin noch offen (geht schnell mit Durchgangsprüfer oder durch Auslesen von IDR in der eigenen Firmware)

### Debug-Zugang
- **P01** auf dem Frontboard: 3,3V / GND / SWDIO / SWCLK → vermutlich GD32 (mit CPUID prüfen)
- RT1052-Debugtext abgreifen: **GD32 Pin 43 (PA10 = USART1_RX)**, obere Reihe, 6. Pin von links (wenn die „1“-Markierung unten links liegt); besser an einem Vorwiderstand oder einer Durchkontaktierung dieser Leitung

## Protokoll GD32 ↔ RT1052 (LPUART5 / USART1, 115200 8N1)
Parser im RT1052: FUN @ 0x600190F8.

**Befehle GD32 → RT1052: 5 Bytes, MIDI-artig**
```
[Block 0xE0..0xFB] [Parameter 0x80..0x8A] [d2] [d3] [d4]
Wert = ((d2 & 3) << 14) | (d3 << 7) | d4      (16 Bit in 7-Bit-Häppchen)
```
| Block | Parameter | Bedeutung (soweit bekannt) |
|---|---|---|
| E0 | 83 | SAI1 Master/Slave umschalten (d4 = 0 → Master); Antwort `E0 84 00 00` |
| E2 | 80 | Flag setzen |
| E3 | 80 / 81 / 88 | Systemparameter (u. a. Bit-Flags, 11-Bit-Wert) |
| E4 | 80 | Flag |
| F0…FB | 81 | Block an/aus (Bit 0 von d4) + Typ |
| F0…FB | 82…8A | Effektparameter (16-Bit-Wert) |

Vermutung: F0–FB sind die Effektblöcke (FX, DS, AMP, CAB, NS, EQ, MOD, DLY, REV, …), 81 = On/Typ, 82 ff. = Regler.

**Bulk-Transfer `FE EF …`**: Datenblöcke mit 24-Bit-Samples (3 Ebenen à 0x200 Byte) → float → IR-Upload (Editor → GD32 → RT1052).

**RT1052 → GD32: 4 Bytes**
| Frame | Wirkung im GD32 |
|---|---|
| `AA AA 00 00` | DSP bereit (Handshake); GD32 schickt bis dahin alle ~100 ms `FB 86 00 00 01` (max. 50×) |
| `AA BB xx 00` | Wert xx gespeichert (Funktion offen) |
| `E0 84 00 00` | Quittung für `E0 83` |
| `E1 98 …` / `E2 01|00 …` / `E3 01 …` | Status-Flags |
| `E8 E9 hi lo` | 16-Bit-Wert (z. B. Anzeige) |
| `9A …`, `8A …`, `8B …` | vermutlich Tuner-Daten (Note/Cent) |

**IR-Upload `FE EF 02 slot 01`** + 1536 Byte: 512 Samples, 24 Bit, Ebenen High (0x000), Mid (0x200), Low (0x400). Der GD32 liest die IRs aus seinem SPI-Flash (0xD000 + slot × 0x1000) und schickt sie beim Start. `FE EF 01 …` (0x800 Byte) ist ein weiterer Datentyp (noch offen).

## USB-Anschlüsse (am Gerät gemessen, 2026-12-13, Original-Firmware)
| Buchse | Chip | VID:PID | Funktion |
|---|---|---|---|
| Micro-USB | **RT1052** (USB OTG) | `1fc9:00a4` „NXP SEMICONDUCTORS / MOOER GE150“ | USB Audio Class 1.0, High Speed: 2 in / 2 out, 24 Bit, nur 44,1 kHz (OUT async mit Feedback-EP). Kein HID/MIDI/CDC |
| USB-B | **GD32** (vermutet wegen ST-VID und USBD im GD32-Image) | `0483:5703` „STMicroelectronics / GE150“, Serial `00000000001A` | HID (Editor), Full Speed, 64-Byte-Reports IN (EP 0x81) und OUT (EP 0x02), ohne Report-ID |

HID-Report-Deskriptor: `05 01 09 00 a1 01 15 00 25 ff 19 01 29 08 95 40 75 08 81 02 19 01 29 08 91 02 c0`

Offen: Ob der ROM-Serial-Downloader des RT1052 über die Micro-USB-Buchse erreichbar ist (dann Backup/Flashen ohne SWD).
Dafür `BOOT_MODE`-Pins auf dem Modul suchen.

## Korrektur: Ladeadresse des GD32-Images ist 0x08004000 (nicht 0x08000000)
Belege: alle 19 Vektorziele landen nur mit 0x08004000 auf Code (sonst 1/19), 56 statt 1 Literale zeigen auf String-Anfänge,
und die App setzt VTOR = 0x08004000.
- Alle GD32-Adressen oben, in `re/decomp/GE150_GD32F103_v1.3.8.c` und im Dateinamen des Images sind um 0x4000 zu niedrig.
- Im Decomp sind absolute Zeiger ins Flash (Strings, Tabellen, Funktionszeiger) falsch aufgelöst. Neu exportieren; `re/tools/emu_gd.py` prüfen.
- 0x08000000–0x08003FFF ist ein **Bootloader, der nicht im `.mr` enthalten ist**.

## Firmware-Update (laut Mooer, nicht selbst getestet)
Aus: beide Fußschalter halten, einschalten, loslassen, wenn „Update“ im Display steht. Dann über **USB-B** mit der
Mooer-Software „START“. Quelle: https://www.mooeraudio.com/companyfile/GE150-Downloads-146.html

Befund: Die GD32-App enthält keinen Flash-Freischaltschlüssel (0x45670123), das Update macht also vermutlich der Bootloader.
Offen: Wie das RT1052-Image ins QSPI kommt. In der RT1052-App wurde kein Zugriff auf den FlexSPI-Controller gefunden.

## DSP-Modul C052_V02 – Sichtprüfung Oberseite (Fotos 2026-12-14, `../data/PXL_20261214_*.jpg`)
- U1 MIMXRT1052DVL6B, U4 Nanya NT5SV16M16CS-6K (32 MB), Y1 24 MHz. UE1 (BGA) unbestückt, vermutlich eMMC.
- Kein QSPI-NOR auf der Oberseite zu sehen (sitzt auf der Unterseite, siehe unten).
- **CON2**: 7 Löcher, unbestückt, Pin 1 (eckig) an der Seite mit der Beschriftung „CON2“. Daneben R101/R59/R63/R103/R43
  → vermutlich 5 Signale + 3V3 + GND, evtl. JTAG/SWD (nicht gemessen).
- Weitere Punkte: TP1/TP2 (rechts neben U1), TP3 (beim Quarz), TP4/TP5 (neben CON2), TEST1/TEST2.
- Widerstandsfeld R94–R96, R102, R106, R107, R115, R116 neben TP4/TP5: evtl. Boot-Konfiguration (nicht geprüft).

## SWD an P01 (2026-12-14)
- Bei laufender App: „No ACK“ (1 MHz bis 20 kHz).
- Passende Ursache: Die GD32-App setzt bei 0x080138E0 AFIO_MAPR.SWJ_CFG = 100 (SWD und JTAG aus).
- **Im Update-Modus** (beide Fußschalter beim Einschalten) funktioniert SWD: CPUID 0x412FC231 (Cortex-M3 r2p1),
  DBGMCU_IDCODE 0x13090414 (High Density), VTOR 0x08000000 (Bootloader läuft).
- **Ausleseschutz ist aktiv:** FLASH_OBR = 0x03FFFFFE (RDPRT gesetzt), Lesen ab 0x08000000 / 0x08004000 schlägt fehl.
  Schutz NIE aufheben: Mass-Erase löscht den Bootloader, der in keinem `.mr` enthalten ist.

### Unterseite (Modul abgezogen, Fotos `PXL_20261214_060021879/060032113.jpg`)
- **U3**: Winbond SOIC-8, Aufdruck schwer lesbar, vermutlich W25Q32JV (4 MB) = Boot-QSPI.
  Mit CON2 links unten: Pin 4 (GND) = obere Reihe ganz links, Pin 8 (VCC) = untere Reihe ganz rechts.
- **U2**: TI 16-Pin, vermutlich SN74LV4053A (3× 2:1-Analogschalter), Aufgabe offen.
- **U7**: 8-Pin, Aufdruck nicht lesbar, Funktion offen. U6 (Regler) unbestückt.
- Modul ist steckbar (Stiftleisten), nicht eingelötet.
- **CON2, stromlos gemessen (2026-12-14):** Pin 1 (eckig) = 3,3 V (Durchgang zu U3 Pin 8), Pin 2 = GND (U3 Pin 4).
  Pin 3–7: noch offen.
- CON2 unter Spannung: Pin 3–6 = 3,3 V, Pin 7 = 0 V. SWD-Versuch mit SWCLK = Pin 7 und SWDIO = Pin 6/5/4/3: jeweils „No ACK“
  (Kontakt an den Pins noch nicht geprüft). Laut Foto sind in der Gruppe neben CON2 wohl nur zwei von vier Widerständen bestückt.
- Widerstand (stromlos) gegen 3,3 V: Pin 5 = 10 kΩ, Pin 6 = 1,7 MΩ, Pin 3/4/7 = 10 MΩ. Gegen GND: Pin 3/4 = 10 MΩ, Pin 6 = 2 MΩ.
- **CON2 Pin 5 = Reset** (wahrscheinlich): LED1 blinkt im Betrieb und bleibt stehen, wenn Pin 5 auf GND liegt.
- Durchgang (stromlos): R101 oberes Pad = CON2 Pin 1, unteres = Pin 3 (vermutlich unbestückter Pull-up).
  R103 beide Pads = Pin 4 (vermutlich 0 Ω bestückt). R43, R59, R63 noch offen.
  R59 unteres Pad = Pin 3, R63 unteres Pad = Pin 4 (obere Pads noch ungeklärt).
  R59 beide Pads = Pin 3 (vermutlich 0 Ω, wie R103 an Pin 4). Vermutung: Pin 3/4 = LPUART1 (AD_B0_12/13), nicht geprüft.
  R63 = 0 Ω (bestückt), R43 unbestückt (Durchgang noch nicht geprüft). Zuordnung Beschriftung ↔ Platz per Nahfoto klären.
  R43 unteres Pad = Pin 4. Bisher kein Platz der Gruppe mit Durchgang zu Pin 6/7. SWCLK = Pin 3, 4 oder 6 noch nicht probiert.

## CON2 – Belegung und Flash-Backup (2026-12-14, bestätigt)
**1 = 3,3 V · 2 = GND · 3 = SWDIO · 4 = SWCLK · 5 = Reset (wahrscheinlich) · 6/7 = offen**
(ersetzt die Vermutung „Pin 3/4 = LPUART1“). CPUID 0x411FC271, SWD geht bei laufender App:
`pyocd commander -t cortex_m -M attach -f 4000000 -c "savemem 0x60000000 0x400000 qspi.bin"`
- Backup: `../data/backup/qspi_1.bin`, `qspi_2.bin` (identisch, SHA-256 in `SHA256SUMS`).
- FCB nennt 4 MB. Belegt nur 0x000000–0x0BDE00, Rest leer (kein separater Lader im QSPI).
- Die installierte Firmware ist nicht byte-gleich mit V1.3.8 (gleiche Länge, erste 8 KB und Vektoren gleich).
- Zurückschreiben ist noch **nicht** getestet.

## Recherche Bootloader-Auslesung (2026-12-14)
- Kein GE150-Teardown/-Leak im Web gefunden. Zusätzlich heruntergeladene Pakete **V1.3.7** (Win/Mac) ausgepackt
  und geprüft (`../data/analyse_1.3.7/`): enthalten den Bootloader (0x08000000–0x08003FFF) ebenfalls **nicht**,
  gleicher Aufbau wie V1.3.8. Vergleich RT1052-Image Gerät ↔ V1.3.7/V1.3.8: ~52–54 % der Bytes unterschiedlich,
  genauso viel wie zwischen V1.3.7 und V1.3.8 selbst → bei diesem ARMCC-Build kein brauchbares Versionsmerkmal.
  **Geklärt (Menü des Geräts): installiert ist V1.3.0** (dazu „OTG Version 1.0.0") – also älter als beide
  verglichenen Pakete, der große Byte-Unterschied ist damit einfach eine andere Version, keine Auffälligkeit.
  Vermutung (Nutzer): „OTG" = RT1052-Firmware (USB OTG1 am RT1052, siehe Pinmux oben), getrennt vom
  GD32-App-Stand gezählt. V1.3.0-Paket nicht online gefunden (nur neuere bis V1.5.0 erwähnt).
- Öffentliche Forschung zu GD32F103-Ausleseschutz: **CVE-2020-13472** / „GigaVulnerability" (Positive Technologies):
  Schutz blockiert nur direkte Flash-Zugriffe der CPU, nicht aber Speicher-zu-Speicher-Transfers des DMA-Controllers.
  Für GD32F401 gibt es ein öffentliches Rezept (Habr, russisch, Stand der Technik unvollständig dokumentiert):
  kleiner Thumb-Code im SRAM lässt den DMA den Flash häppchenweise nach SRAM kopieren, dazwischen IWDG füttern,
  Auslesen über SWD. **Nur normaler SWD-Debugger nötig, keine Glitching-Hardware; nicht-destruktiv** (keine
  Löschung). Ob das 1:1 auf den GD32F103 (statt GD32F401) übertragbar ist: ungeklärt, nicht getestet.
  PT-2024-39 (RDP-Bypass vor erstem Power-On) ließ sich nicht im Detail nachlesen (TLS-Fehler beim Abruf);
  betrifft laut Kurzbeschreibung GD32F1x0/F4xx/F3x0, nicht explizit F103.
- Einschätzung: Für das NAM-Projekt wird der GD32-Bootloader nicht gebraucht (GD32 bleibt unverändert).
  Der DMA-Weg wäre bei Interesse ein Experiment auf eigenes Risiko, kein nötiger nächster Schritt.

## DMA-Test gegen den Ausleseschutz (2026-12-14) – gescheitert
`re/tools/gd32_dma_dump.py --test`, SWD an P01 im Update-Modus:
- Gegenprobe SRAM→SRAM per DMA: Testmuster kommt bitgenau an, der Mechanismus selbst funktioniert.
- SRAM→SRAM-Testmuster: siehe Git-Historie dieses Abschnitts, exakte Übereinstimmung bestätigt.
- Flash→SRAM (`0x08000000`, 64 Byte): DMA-Transfer meldet „fertig", Ziel-RAM ist aber **lauter `00`**,
  kein Bus-Fehler (im Unterschied zum direkten SWD-Lesezugriff, der mit „memory transfer failed" abbricht).
- **Schluss: Die für GD32F401 dokumentierte DMA-Lücke (CVE-2020-13472) betrifft den GD32F103RET6 so nicht.**
  Der Flash-Controller scheint gesperrte Bereiche für jeden Busmaster (nicht nur Debugport) auf 0 zu setzen.
- Bootloader-Auslesung über diesen Weg damit erledigt, kein weiterer Versuch ohne Fault-Injection/Hardware-Angriff.

## Pin-Zuordnung per eigener Firmware (2026-12-14)
- Direkt an GPIO hängen die LEDs **REV (grün), TAP (blau), EXP (grün)** - Pins noch nicht zugeordnet, liegen unter
  PA2-7, PB10, PB12, PC0, PC5, PC9-11 (in einem Sammeltest blinkten sie mit).
- Display-Backlight: **PA15, active-low** (Binärcode-Test v0.5: Display nur in Phase 2 = Nr. 2 und in der Kontrollphase 5 aus). Die ersten Schätzungen PC2/"1 3 5" waren falsch.

## Display mit eigener Firmware bestätigt (2026-12-14)
`firmware_gd32` v0.6: ST7789-Init-Sequenz aus dem Original + Bitbang-8080-Bus (Pins wie oben) + Backlight PA15 low
funktioniert beim ersten Versuch. Farbbalken R/G/B/W/S/Gelb/Cyan/Magenta in dieser Reihenfolge von links, weißes
Quadrat oben links (MADCTL 0xB0): keine Spiegelung, keine Invertierung nötig. Voraussetzung: JTAG per
`AFIO_MAPR.SWJ_CFG=2` abschalten, sonst sind PA15/PB3/PB4 (Backlight, D1, D2) nicht frei.

## Bedienelemente per eigener Firmware zugeordnet (2026-12-14, Eingabetest v0.7)
Alle Eingänge mit Pull-up, aktiv = Low.
| Element | Pin |
|---|---|
| Oberer Encoder A/B | PA0 / PA1 |
| Oberer Encoder Taster | PC3 |
| Unterer Encoder A/B | PC7 / PC8 |
| Unterer Encoder Taster | PC6 |
| Linker Fußtaster | PA8 |
| Rechter Fußtaster | PB11 |
Keine Reaktion auf: die Taster unter den LEDs, IR-Sensor (U12), PC4, PC12, PD2. Die Taster unter den LEDs hängen
vermutlich in einer Matrix (Zeilen als Ausgang) oder hinter dem 74HC595; nächster Test: Durchgangssuche zwischen
allen noch freien Pins.
- **TAP hat zwei getrennte LEDs (rot und blau; LED12 und LED14 auf dem PCB), keine Zweifarben-LED**, im Sammeltest blinkte nur die blaue. LEDs REV (grün), EXP (grün), RHYTHM und TAP
  hängen direkt an GPIO-Pins (leuchten mit Pull-up schwach). Die Taster unter den LEDs reagieren weder auf Pull-up-Beobachtung
  noch auf paarweise Durchgangssuche (v0.8) -> vermutlich ADC-Leiter, 74HC165 oder Matrix mit Zeilen am 74HC595.

## Tastermatrix zugeordnet (2026-12-14, v1.0, am Gerät bestätigt)
Original-Scan: Zeile PA7 bzw. PC5 auf Low, 2 ms warten, Spalten PD2/PC4/PC12 lesen (Pull-up, aktiv Low).
| Taster | Zeile | Spalte | Bit im Original |
|---|---|---|---|
| SAVE | PA7 | PD2 | 0 |
| RHYTHM | PA7 | PC4 | 1 |
| TAP | PA7 | PC12 | 2 |
| PLAY | PC5 | PD2 | 3 |
| EXP | PC5 | PC4 | 4 |
| SYSTEM | PC5 | PC12 | 5 |
Bit 6 = PA8 (FS links), 7 = PB11 (FS rechts), 8 = PC6 (Enc unten), 9 = PC3 (Enc oben).

## LEDs zugeordnet (2026-12-14, v1.0, am Gerät bestätigt)
74HC595 (Byte, MSB zuerst; SCK PB13, MOSI PB15, Latch PA2 - bei uns Bitbang, im Original SPI2): Bit 0 = DLY, 1 = MOD, 2 = EQ,
3 = NS, 4 = CAB, 5 = AMP, 6 = DS, 7 = FX. Direkt (High = an, Push-Pull): PA4 = TAP blau, PA5 = REV, PA6 = EXP,
PA13 = RHYTHM, PA14 = TAP rot (PA13/PA14 = SWD-Pins, nur nutzbar mit `AFIO_MAPR.SWJ_CFG=4`).
Der SPI-Flash teilt sich SPI2 (SCK/MOSI wie 595) mit CS = PA3 und muss beim 595-Schreiben deselektiert (High) sein.
Offen am GD32: ADC-Pins (MASTER-Poti, Expression-Pedal), USART1 zum RT1052, SPI-Flash lesen, USB-HID, IR-Sensor U12.

## ADC zugeordnet (2026-12-14, v1.1, am Gerät bestätigt)
- **PC2 (ADC1 ch12) = MASTER-Poti** (Master Volume).
- **PC1 (ADC1 ch11) = IR-Sensor U12 des Expression-Pedals** (im Original `PADEL`, Anzeige im Testmenü). Das Original hat eine Kalibrierung
  ("EXP CALIBRATE"): Min/Max müssen eingelernt werden. 12 Bit, lange Abtastzeit (239,5 Zyklen) wegen hochohmiger Quelle.
- Original: ADC1 im Scan-Modus, 2 Wandlungen (ch11 dann ch12), DMA/Puffer, Anzeige `MASTER:%04d` / `PADEL:%04d`.
