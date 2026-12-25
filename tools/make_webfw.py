#!/usr/bin/env python3
"""Firmware-Dateien fuer den Knopf "Install OpenGE150" im Web-Editor erzeugen oder pruefen (editor/firmware/).

  tools/make_webfw.py            aus firmware/build und firmware_gd32/build erzeugen (vorher beide mit make bauen)
  tools/make_webfw.py --check    vorhandene Dateien gegen manifest.json pruefen (macht auch tools/deploy_pages.sh)

Beide Images sind vollstaendig, der Boot-Header des RT ist unser eigener (firmware/src/boot_header.c). Ein Image mit dem
Original-Header von Mooer wird abgelehnt.
"""
import hashlib, json, os, re, sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
OUT = os.path.join(ROOT, 'editor', 'firmware')
HDR = 0x2000
MOOER_HDR = '2472e74ffb59768119e4dc639fc18154736269061afb1d25d51f8274ede91c20'     # SHA-256 der ersten 8 KB des Originals
rd = lambda *p: open(os.path.join(ROOT, *p), 'rb').read()
sha = lambda d: hashlib.sha256(d).hexdigest()


def define(text, name):
    m = re.search(r'#define\s+%s\s+(\d+)' % name, text)
    return m.group(1) if m else sys.exit(f'{name} nicht gefunden')


def check():
    m = json.loads(rd('editor', 'firmware', 'manifest.json'))
    want = {'manifest.json', m['gd32']['file'], m['rt']['file']}
    if set(os.listdir(OUT)) != want:
        sys.exit(f'editor/firmware: unerwartete oder fehlende Dateien, erwartet {sorted(want)}')
    for k in ('gd32', 'rt'):
        d = rd('editor', 'firmware', m[k]['file'])
        if len(d) != m[k]['size'] or sha(d) != m[k]['sha256']:
            sys.exit(f'{k}: Datei passt nicht zum Manifest')
        if k == 'rt' and (d[:4] != b'FCFB' or sha(d[:HDR]) == MOOER_HDR or d[0x100C:0x1010] != bytes(4)):
            sys.exit('rt: Boot-Header fehlt oder ist der von Mooer (DCD), nicht veroeffentlichen')
    print(f"ok: GD32 v{m['gd32']['version']}, RT v{m['rt']['version']}, eigener Boot-Header")


def build():
    gd = rd('firmware_gd32', 'build', 'ge150_gd32_padded.bin')
    rt = rd('firmware', 'build', 'ge150_nam_test.bin')
    if rt[:4] != b'FCFB' or rt[0x1000:0x1004] != bytes([0xD1, 0, 0x20, 0x41]) or len(rt) <= HDR:
        sys.exit('RT-Image unplausibel')
    gsrc, rsrc = rd('firmware_gd32', 'src', 'main.c').decode(), rd('firmware', 'src', 'version.h').decode()
    m = {
        'gd32': {'file': 'opengd32.bin', 'version': f"{define(gsrc, 'FW_VMAJOR')}.{define(gsrc, 'FW_VMINOR')}", 'size': len(gd), 'sha256': sha(gd)},
        'rt': {'file': 'openrt.bin', 'version': f"{define(rsrc, 'OG_RT_MAJOR')}.{define(rsrc, 'OG_RT_MINOR')}", 'size': len(rt), 'sha256': sha(rt)},
    }
    os.makedirs(OUT, exist_ok=True)
    for name, d in ((m['gd32']['file'], gd), (m['rt']['file'], rt), ('manifest.json', (json.dumps(m, indent=2) + '\n').encode())):
        with open(os.path.join(OUT, name), 'wb') as f:
            f.write(d)


if '--check' not in sys.argv:
    build()
check()
