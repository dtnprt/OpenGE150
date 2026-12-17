#!/usr/bin/env python3
"""Kürzt eine DOOM-IWAD für den Flash des GE150: nur ein Level, kein Ton/Musik.
Benutzung: make_doomwad.py in.wad out.wad [E1M1]   (Eingabe wird nur gelesen, nie ausgeführt)"""
import struct, sys, re
src, dst = sys.argv[1], sys.argv[2]
keep_map = sys.argv[3] if len(sys.argv) > 3 else 'E1M1'
d = open(src, 'rb').read()
tag, n, off = struct.unpack('<4sii', d[:12])
assert tag in (b'IWAD', b'PWAD') and 0 < n < 20000 and 12 <= off <= len(d) - 16 * n
ents = []
for i in range(n):
    p, s, nm = struct.unpack('<ii8s', d[off + 16 * i:off + 16 * i + 16])
    assert 0 <= p and p + s <= len(d)
    ents.append((nm.rstrip(b'\0').decode('ascii'), p, s))
MAPLUMPS = {'THINGS','LINEDEFS','SIDEDEFS','VERTEXES','SEGS','SSECTORS','NODES','SECTORS','REJECT','BLOCKMAP'}
out, cur = [], None
for nm, p, s in ents:
    if re.fullmatch(r'E\dM\d', nm): cur = nm; keep = nm == keep_map
    elif nm in MAPLUMPS and cur: keep = cur == keep_map
    else:
        cur = None if nm not in MAPLUMPS else cur
        keep = not (re.match(r'DEMO\d', nm) or nm in ('ENDOOM','DMXGUS'))
        if keep and re.match(r'(DS|DP|D_)', nm) or nm == 'GENMIDI': out.append((nm, b'')); continue   # Name bleibt, Inhalt leer
    if keep: out.append((nm, d[p:p + s]))
blob = b''; dire = b''; pos = 12
for nm, data in out:
    dire += struct.pack('<ii8s', pos + len(blob), len(data), nm.encode().ljust(8, b'\0')); blob += data
hdr = struct.pack('<4sii', tag, len(out), 12 + len(blob))
open(dst, 'wb').write(hdr + blob + dire)
print(f'{len(ents)} -> {len(out)} Lumps, {len(d)} -> {12+len(blob)+len(dire)} Bytes')
