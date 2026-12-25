# DOOM-Demo (Spaßprojekt, nicht Teil des Produkts)

Basis: doomgeneric (GPL, https://github.com/ozkl/doomgeneric), nicht im Repo, bei Bedarf klonen.
WAD: Freedoom (BSD) nur für PC-Tests; Freedoom1 hat 28 MB und passt nicht in den 4-MB-QSPI.

## Stand 2026-12-14
- PC-Test läuft: `dg_host_ppm.c` + doomgeneric-Quellen (ohne allegro/sdl/xlib/win/emscripten/soso/linuxvt/i_cdmus/gusconf/icon),
  `gcc -O1 -w -DNORMALUNIX -DLINUX -D_DEFAULT_SOURCE`, `-iwad freedoom1.wad -warp 1 1` rendert E1M1 korrekt.
- Gerät: SDRAM (32 MB @0x80000000) wird seit RT v0.2 nicht mehr initialisiert (eigener Boot-Header ohne DCD); der Port muss es im C-Code starten.

- WAD vom Nutzer: Shareware-DOOM1.WAD (4 196 020 Bytes) liegt in `data/doom/doom1.wad` (privat). `make_doomwad.py` kürzt sie auf
  E1M1 ohne Ton/Musik/Demos (Lumpnamen bleiben, Inhalt leer) -> `data/doom/doom1_e1m1.wad`, 2 553 232 Bytes, läuft auf dem PC-Test.
- Cortex-M7-Übersetzung der Engine (ohne Ton): ca. 218 KB Code, 60 KB Daten, 244 KB BSS.

## Offen
1. WAD (2,55 MB) in den QSPI ab 0x100000 (frei bis 0x400000) per Upload; Flash-Schutzbereich in qspi.c dafür erweitern.
2. RT-Port: eigenes Build-Ziel `ge150_doom.bin`, `DOOMGENERIC_RESX/RESY` 320x200, malloc auf SDRAM (_sbrk), WAD per Speicher-Datei (w_file_mem.c).
3. Bildstrecke: 8-Bit-Palettenbild über schnellere UART (3-4 Mbaud) zum GD32, der es in RGB565 auf das ST7789 schreibt.
4. Eingabe: Encoder/Taster vom GD32 über dieselbe UART.
