# Profil-Upload über USB-MIDI (SysEx) -> GD32 -> UART -> RT1052-Flash

Stand 2026-12-14: gebaut und am PC getestet (`firmware/tests/ota_test.c`, Codec C<->Python verglichen), **noch nicht am Gerät erprobt**.

## Weg
PC (`tools/ogtool.py`, später Web-Editor mit WebMIDI) -- USB-MIDI SysEx --> GD32 (`firmware_gd32/src/main.c`, `sysex_service`)
-- UART 115200, Rahmen `FD ...` --> RT1052 (`firmware/src/ota.c`, aufgerufen aus `bridge.c`) -- FlexSPI-IP-Kommandos
(`firmware/src/qspi.c`, läuft aus dem ITCM, Interrupts gesperrt) --> QSPI-NOR.

## SysEx
`F0 7D 'O' 'G' <cmd> <Daten, 7-Bit-kodiert: je 7 Byte -> 8 Byte, MSB-Byte vorweg> F7`
- `01` PING -> `41 major minor` (nur GD32)
- `20` RT-Rahmen durchreichen -> `21` Antwortrahmen (oder `7F 20` bei Timeout 1,5 s)

## RT-Rahmen (ota.h)
`FD cmd lenL lenH payload crcL crcH` mit CRC16-CCITT-FALSE über cmd..payload; Antwort `FD (0x80|cmd) ... status(i8) daten`.
`01` INFO (JEDEC-ID, Bereich, Paketstatus), `10` ERASE 4 KB, `11` WRITE (<=256 B), `12` CRC32, `13` APPLY (Paket neu laden).

## Schutz
Schreiben/Löschen nur im Benutzerbereich 0x60080000..0x60100000 (`QSPI_USER_*`); Firmware (ab 0x60000000) bleibt unangetastet.
Während Löschen/Schreiben sind Interrupts gesperrt, das Audio setzt kurz aus (Löschen 4 KB typ. 50 ms).

## Erste Inbetriebnahme am Gerät (Reihenfolge)
1. GD32 v3.1 (`firmware_gd32/build/ge150_gd32_padded.bin`) über den Update-Modus.
2. RT-Firmware (`firmware/build/ge150_nam_test.bin`) per SWD unter Reset (`-O connect_mode=under-reset`).
3. `python3 tools/ogtool.py ping` -> v3.1; `python3 tools/ogtool.py info` -> **nur Lesen** (JEDEC-ID, Paketstatus).
4. Erst wenn JEDEC-ID plausibel (Winbond EF 40 16 / GigaDevice C8 40 16 o. ä.): `python3 tools/ogtool.py upload data/pack/pack_v1.bin`.

## RT-Firmware über USB (Protokoll 2)

Neue RT-Firmware wird in einen Zwischenspeicher (0x200000..0x280000) geladen, nie direkt über die laufende Firmware.
`ERASE`/`WRITE` gehen nur in den Benutzerbereich und den Zwischenspeicher, `CRC` liest alles unterhalb 0x280000.

`14 INSTALL len u32, crc32 u32` prüft das Image im Zwischenspeicher: Länge (0x2100..0x80000), CRC32, die ersten 0x2000 Byte
(FCB, IVT, DCD) müssen mit dem laufenden Image identisch sein (die Boot-Konfiguration lässt sich so nie per USB ändern),
Vektortabelle plausibel. Bei Erfolg Antwort `0`, danach kopiert `qspi_install()` komplett aus dem ITCM sektorweise
(Löschen, Programmieren, Vergleich je Page, bis zu drei Versuche) über den Flashanfang und löst einen Reset aus.
Fehlercodes: -5 Länge, -6 CRC, -7 Boot-Header, -8 Vektoren.

    python3 tools/ogtool.py fwupdate firmware/build/ge150_nam_test.bin

oder im Editor „RT-Firmware“. Fällt der Strom während der Kopie (etwa eine Sekunde) aus, startet der RT nicht mehr;
dann hilft SWD (Debugprobe) oder der Serial-Downloader des Boot-ROMs. Die erste Firmware mit `INSTALL` muss einmalig per
SWD aufgespielt werden.
