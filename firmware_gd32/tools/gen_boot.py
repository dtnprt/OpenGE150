#!/usr/bin/env python3
"""Erzeugt src/boot_frames.h aus docs/GD32_BOOT_SEQUENCE.md (Original-Startsequenz GD32 -> RT1052)."""
import re
doc = open("../docs/GD32_BOOT_SEQUENCE.md", encoding="utf-8").read()
block = doc[doc.index("boot_frames[][5] = {"):]
block = block[:block.index("};")]
rows = re.findall(r"\{(0x[0-9A-F]{2}(?:, 0x[0-9A-F]{2}){4})\}", block)
out = ["#include <stdint.h>", "/* Erzeugt von tools/gen_boot.py aus docs/GD32_BOOT_SEQUENCE.md: Startsequenz der Original-App, %d Frames. */" % len(rows),
       "#define N_BOOT_FRAMES %d" % len(rows),
       "static const uint8_t boot_frames[N_BOOT_FRAMES][5] = {"]
out += ["    {%s}," % r for r in rows]
out.append("};")
open("src/boot_frames.h", "w").write("\n".join(out) + "\n")
print(len(rows), "Frames")
