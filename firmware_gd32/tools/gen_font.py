#!/usr/bin/env python3
"""Erzeugt src/font8x16.h (ASCII 32..126) aus einer PSF-Konsolenschrift (Standard: Lat2-Terminus16, SIL OFL 1.1)."""
import gzip, struct, sys

src = sys.argv[1] if len(sys.argv) > 1 else "/usr/share/kbd/consolefonts/Lat2-Terminus16.psfu.gz"
out = sys.argv[2] if len(sys.argv) > 2 else "src/font8x16.h"
d = gzip.open(src).read() if src.endswith(".gz") else open(src, "rb").read()
if d[:4] == b"\x72\xb5\x4a\x86":
    _, _, hdr, _, length, charsize, height, width = struct.unpack("<8I", d[:32])
else:
    assert d[:2] == b"\x36\x04", "kein PSF"
    mode, charsize = d[2], d[3]
    hdr, height, width = 4, charsize, 8
assert width == 8 and height == 16, (width, height)
lines = ["/* Erzeugt von tools/gen_font.py aus Terminus 8x16 (SIL OFL 1.1). ASCII 32..126, MSB = linkes Pixel. */",
         "static const unsigned char font8x16[95][16] = {"]
for c in range(32, 127):
    g = d[hdr + c * charsize: hdr + c * charsize + 16]
    lines.append("    {" + ",".join("0x%02X" % b for b in g) + "},  /* '%s' */" % (chr(c) if chr(c) not in "\\'" else "\\" + chr(c)))
lines.append("};")
open(out, "w").write("\n".join(lines) + "\n")
print("geschrieben:", out)
