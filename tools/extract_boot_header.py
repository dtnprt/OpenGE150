#!/usr/bin/env python3
"""Boot-Header (erste 8 KB: FlexSPI-FCB, IVT, DCD mit SDRAM-Setup) aus DEINEM eigenen Original-Flash holen.

Der Header gehoert zur Hardware deines Geraets und wird deshalb nicht mit diesem Repo ausgeliefert. Quelle ist deine
eigene Sicherung des RT1052-Flash (z. B. per `pyocd savemem 0x60000000 0x400000 qspi.bin`) oder ein RT-Image.

  tools/extract_boot_header.py qspi_1.bin            -> firmware/src/boot_header_stock.bin
"""
import os, sys

src = sys.argv[1] if len(sys.argv) > 1 else sys.exit(__doc__)
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'firmware', 'src', 'boot_header_stock.bin')
d = open(src, 'rb').read(0x2000)
if len(d) < 0x2000 or d[:4] != b'FCFB' or d[0x1000:0x1004] != bytes([0xD1, 0x00, 0x20, 0x41]):
    sys.exit('Das ist kein i.MX-RT-Boot-Image (FCB "FCFB" bei 0 und IVT-Kennung bei 0x1000 erwartet).')
open(out, 'wb').write(d)
print('geschrieben:', os.path.normpath(out), '(8192 Byte)')
