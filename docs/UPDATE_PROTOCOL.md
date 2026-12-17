# GE150-Update-Protokoll (USB-B, Bootloader)

Quelle: statische Analyse von „Mooer Studio for GE150 V1.3.8“ (Ghidra) und der `.mr`-Datei.
**Noch nie selbst gesendet, also am Gerät ungeprüft.**

## Update-Modus
Gerät aus, beide Fußschalter halten, einschalten. Display „Updating“, LEDs CAB und NS leuchten.
USB-B: `0483:5703` „GE150 Bootloader“ (HID). Der RT1052 erscheint dabei nicht an Micro-USB.
Normales Aus- und Einschalten führt zurück (zweimal beobachtet, ohne etwas gesendet zu haben).

## Transport
HID-Reports mit 64 Bytes: `[n ≤ 63][n Bytes des Datenstroms]` (über hidraw zusätzlich 0x00 als Report-ID voranstellen).

Rahmen im Datenstrom:
```
AA 55 | len (u16 LE) | payload (len Bytes) | CRC (u16 BE)
CRC = ~CRC16-XMODEM (Poly 0x1021, Init 0) über len und payload
```

## Ablauf des PC-Programms
| Schritt | payload PC → Gerät | Antwort (payload) |
|---|---|---|
| 1 | `AA 00` | wird nicht abgewartet |
| 2 | `00 00` | `01` + Gerätename (32 Bytes) + Versionsfelder |
| 3 | `02` + u32 `0x00000003` (LE, aus `.mr` 0x30) | `03 01` |
| 4 | GD32: `04` + Block (u16 BE) + 512 Bytes | `05 01` je Block |
| 5 | RT1052: `06` + Block (u16 BE) + 512 Bytes | `07 01` je Block |
| 6 | `FF 00` | keine |

Timeout je Antwort laut `.mr`: 2000 ms.

## `.mr`-Aufbau (ergänzt HARDWARE.md)
Dateikopf: 0x29 Kommando/0x2A Antwort (02/03), 0x2B Timeout u32, 0x2F Anzahl Teile, 0x30 u32 = 3 (Bitmaske der Teile?).

Teil-Kopf (ab `Mooer_TAG`): +0x09 Datenoffset+1, +0x0D nächster Kopf, +0x11 Länge, +0x15 Kommando, +0x16 Antwort,
+0x17 Timeout, +0x1B Startblock (u16).

| Teil | Startblock | Länge |
|---|---|---|
| GD32 | **0x20** (= 0x4000, passt zu Ladeadresse 0x08004000) | 0x54400 |
| RT1052 | 0 (= 0x60000000) | 0xBDE00 |

Im PC-Programm wurden außer der CRC keine Signatur- oder Prüfsummenprüfung der Images gesehen.
Ob der Bootloader selbst prüft, ist offen.

## Offen, vor jedem Flashen klären
**Wie schreibt der GD32-Bootloader das RT1052-Flash?** Falls dafür Code der originalen RT1052-Firmware nötig ist,
gäbe es nach dem Aufspielen eigener Firmware über USB-B keinen Weg zurück (dann nur noch SWD).

## Live bestätigt (2026-12-14)
`re/tools/update_protocol.py --probe` gegen das echte Gerät (USB-B, Update-Modus): Framing, CRC und
Schritt 1+2 stimmen. Antwort auf `00 00`: Name `MOOER_GE150`, danach drei Versionsfelder (je 8 Byte,
nullterminiert) **in dieser Reihenfolge**: `V1.0.0` (vermutlich Bootloader), `V1.3.0` (GD32-App, passt zum
Menü), `V1.0.0` (RT1052/"OTG", passt zum Menü). Transport lief über `/dev/hidrawN` direkt (nicht über die
hidapi-Lib, die hier libusb nutzt und zusätzliche USB-Bus-Rechte bräuchte).

## Schreibweg live bestätigt (2026-12-14)
`re/tools/update_protocol.py --flash-gd32 <bin> --confirm`: kompletten GD32-Teil aus V1.3.7 geschrieben
(Bitmaske `1` = nur GD32, RT1052 nicht angerührt). Ablauf exakt wie dokumentiert, Schritt 3 (Kommando `02`)
braucht aber **weit mehr als 2000 ms** (Löschvorgang ~332 KB) - erster Versuch mit 2 s Timeout brach ab,
Gerät hatte den App-Bereich da schon gelöscht und blieb im Update-Modus hängen ("Updating", kein Boot mehr).
Mit 674 Blöcken (512 B, ab Block 0x20) + `FF 00` lief der zweite Versuch sauber durch, Gerät bootet wieder
normal, zeigt V1.3.7. **Bitmaske 1 ist also gültig, keine Notwendigkeit, immer beide Teile (3) zu senden.**
Dieser Weg ersetzt SWD+RDP für eigene GD32-Firmware: kein Mass-Erase, Bootloader bleibt unangetastet.

## Erster eigener Patch getestet (2026-12-14)
Splash-Text "GE150" (Offsets 0x15E50 und 0x21528 im GD32-App-Image) durch "HELLO" ersetzt (gleiche Länge),
über `--flash-gd32 ... --confirm` geschrieben. **Wichtig: Der Schreibvorgang (Kommando 02) wirkt nur im echten
Update-Modus (Fußschalter beim Einschalten), nicht wenn die App normal läuft** - dort antwortet nur die
Namens-/Versionsabfrage, das Schreiben bleibt ohne Antwort (2× getestet, kein Schaden).
Ergebnis: Gerät bootet normal, zeigt aber nur ein einzelnes grünes "E" statt "HELLO" - der Splash-Text wird
vermutlich nicht als Fließtext gerendert, sondern zeichenweise über eine kleine Sprite-/Glyphtabelle, die wohl
nur G/E/1/5/0 kennt. "E" kommt in beiden Strings vor, der Rest hat dort offenbar kein Sprite.
**Schreibweg insgesamt bestätigt funktionsfähig** für beliebige Byte-Patches gleicher Länge.

**Nach dem Abschluss (`FF 00`) bootet das Gerät von selbst in die neue App** (Beobachtung Nutzer, 2026-12-14) - kein
manuelles Aus-/Einschalten nötig. Nur zum Schreiben muss das Gerät in den Update-Modus (Fußschalter beim Einschalten).
