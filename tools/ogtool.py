#!/usr/bin/env python3
"""OpenGE150-Werkzeug: Profilpaket per USB-MIDI (SysEx) auf den RT1052 laden.

  ogtool.py info                 Flash-ID, Paketstatus, Anzahl Modelle/IRs
  ogtool.py upload pack.bin      Bereich loeschen, schreiben, per CRC32 pruefen, aktivieren
  ogtool.py ping                 GD32-Firmware-Version
  ogtool.py fwupdate rt.bin      RT1052-Firmware (Zwischenspeicher, Pruefung, Installation)
  ogtool.py gd32update gd32.bin  GD32-Firmware (Selbstupdate: Zwischenspeicher im Flash, CRC, Kopie aus dem RAM)

Protokoll: SysEx  F0 7D 'O' 'G' <cmd> <7-Bit-kodierte Daten> F7
  01 PING -> 41 maj min        20 RT-Rahmen (FD ...) -> 21 Antwortrahmen, 7F = Fehler/Timeout
RT-Rahmen: siehe firmware/src/ota.h (CRC16-CCITT-FALSE, CRC32 zlib).
"""
import argparse, glob, os, re, select, struct, sys, time, zlib

PACK_ADDR = 0x80000          # Offset im QSPI (0x60080000)
USER_END = 0x100000


def find_midi():
    for line in open('/proc/asound/cards'):
        m = re.match(r'\s*(\d+)\s+\[\S+\s*\]:.*', line)
        nxt = line
        if 'OpenGE150' in line and m:
            card = int(m.group(1))
            for dev in (f'/dev/snd/midiC{card}D0',):
                if os.path.exists(dev):
                    return dev
    sys.exit('OpenGE150 MIDI-Geraet nicht gefunden (USB-B angeschlossen? Firmware >= 3.1?)')


def crc16(data):
    c = 0xFFFF
    for b in data:
        c ^= b << 8
        for _ in range(8):
            c = ((c << 1) ^ 0x1021) & 0xFFFF if c & 0x8000 else (c << 1) & 0xFFFF
    return c


def enc7(data):
    out = bytearray()
    for i in range(0, len(data), 7):
        grp = data[i:i + 7]
        out.append(sum((b >> 7) << j for j, b in enumerate(grp)))
        out.extend(b & 0x7F for b in grp)
    return bytes(out)


def dec7(data):
    out = bytearray()
    for i in range(0, len(data), 8):
        grp = data[i:i + 8]
        msb = grp[0]
        out.extend(b | (((msb >> j) & 1) << 7) for j, b in enumerate(grp[1:]))
    return bytes(out)


class Dev:
    def __init__(self, path=None):
        self.path = path or find_midi()
        self.fd = os.open(self.path, os.O_RDWR | os.O_NONBLOCK)

    def close(self):
        try:
            os.close(self.fd)
        except OSError:
            pass

    def drain(self):
        while select.select([self.fd], [], [], 0)[0]:
            if not os.read(self.fd, 4096):
                break

    def sysex(self, cmd, data=b'', timeout=3.0):
        self.drain()
        os.write(self.fd, bytes([0xF0, 0x7D, 0x4F, 0x47, cmd]) + data + b'\xF7')
        buf = bytearray(); t0 = time.time()
        while time.time() - t0 < timeout:
            if select.select([self.fd], [], [], 0.05)[0]:
                buf += os.read(self.fd, 4096)
                if 0xF7 in buf and 0xF0 in buf:
                    s = buf.index(0xF0); e = buf.index(0xF7, s)
                    return bytes(buf[s + 1:e])
        raise TimeoutError('keine Antwort vom Geraet')

    def rt(self, cmd, payload=b'', timeout=3.0):
        """FD-Rahmen an den RT; bei Timeout/kaputter Antwort bis zu 3 Versuche (ERASE/WRITE/CRC/INFO sind wiederholbar, INSTALL nicht)."""
        for attempt in range(3 if cmd != 0x14 else 1):
            try:
                return self._rt(cmd, payload, timeout)
            except (RuntimeError, TimeoutError) as e:
                if attempt == 2 or cmd == 0x14:
                    raise
                time.sleep(0.3)

    def _rt(self, cmd, payload=b'', timeout=3.0):
        f = bytes([cmd]) + struct.pack('<H', len(payload)) + payload
        f = b'\xFD' + f + struct.pack('<H', crc16(f))
        r = self.sysex(0x20, enc7(f), timeout)
        if r[3] != 0x21:
            raise RuntimeError('RT1052 antwortet nicht (Handshake/Firmware?) Antwort=%s' % r.hex())
        rep = dec7(r[4:])
        if rep[0] != 0xFD or rep[1] != (0x80 | cmd):
            raise RuntimeError('unerwartete Antwort %s' % rep.hex())
        n = rep[2] | (rep[3] << 8)
        body = rep[4:4 + n]
        if crc16(rep[1:4 + n]) != rep[4 + n] | (rep[5 + n] << 8):
            raise RuntimeError('CRC-Fehler in der Antwort')
        st = struct.unpack('b', body[:1])[0]
        return st, body[1:]


def cmd_info(d):
    st, b = d.rt(0x01)
    proto, jedec, us, ue, ps, nm, ni = struct.unpack('<BIIIbBB', b[:16])
    print(f'RT1052: status {st}, Protokoll {proto}, Flash-ID {jedec & 0xFF:02X} {jedec >> 8 & 0xFF:02X} {jedec >> 16 & 0xFF:02X}')
    print(f'  Benutzerbereich 0x{us:06X}..0x{ue:06X}, Paket: {"ok" if ps == 0 else "ungueltig (%d)" % ps}, {nm} Modelle, {ni} IRs')
    if len(b) >= 30:
        avg, mx, under, over = struct.unpack('<BBHH', b[24:30])
        print(f'  Rechenlast: Mittel {avg} %, Spitze {mx} % (Fenster ~0,7 s), Underruns {under}, Overruns {over}')


STAGE_ADDR, FW_MAX = 0x200000, 0x80000


def image_check(data):
    """Plausibilitaet eines RT-Firmware-Images (ab Flashanfang). Liefert eine Fehlermeldung oder None."""
    if not 0x2100 <= len(data) <= FW_MAX:
        return f'Groesse {len(data)} Byte unzulaessig (0x2100..0x{FW_MAX:X})'
    if data[:4] != b'FCFB':
        return 'kein Boot-Image (FCB-Kennung "FCFB" fehlt am Anfang)'
    if data[0x1000:0x1004] != bytes([0xD1, 0x00, 0x20, 0x41]):
        return 'IVT-Kennung bei 0x1000 fehlt'
    sp, rv = struct.unpack('<II', data[0x2000:0x2008])
    if not 0x20000000 <= sp <= 0x20080000 or not rv & 1 or not 0x60002000 <= rv & ~1 < 0x60000000 + len(data):
        return 'Vektortabelle bei 0x2000 unplausibel'
    return None


def cmd_fwupdate(d, path):
    """RT-Firmware ueber USB: Image in den Zwischenspeicher laden, vom RT pruefen lassen, installieren, neu starten."""
    data = open(path, 'rb').read()
    err = image_check(data)
    if err:
        sys.exit('Image abgelehnt: ' + err)
    st, b = d.rt(0x01)
    if st or b[0] < 2:
        sys.exit('Die laufende RT-Firmware kennt noch kein USB-Update. Einmalig per SWD flashen, danach geht es per USB.')
    stage, stage_end = struct.unpack('<II', b[16:24])
    if stage != STAGE_ADDR or len(data) > stage_end - stage:
        sys.exit('unerwarteter Zwischenspeicher im Geraet')
    want = zlib.crc32(data) & 0xFFFFFFFF
    print(f'Image {len(data)} Byte, CRC32 {want:08x}')
    t0 = time.time()
    for off in range(0, len(data), 4096):
        st, _ = d.rt(0x10, struct.pack('<I', STAGE_ADDR + off), timeout=3.0)
        if st:
            sys.exit(f'Loeschen im Zwischenspeicher fehlgeschlagen ({st})')
        print(f'\rloeschen {min(off + 4096, len(data)) * 100 // len(data):3d} %', end='', flush=True)
    print()
    for off in range(0, len(data), 256):
        st, _ = d.rt(0x11, struct.pack('<I', STAGE_ADDR + off) + data[off:off + 256])
        if st:
            sys.exit(f'Schreiben fehlgeschlagen ({st})')
        print(f'\rschreiben {min(off + 256, len(data)) * 100 // len(data):3d} %', end='', flush=True)
    print()
    st, b = d.rt(0x12, struct.pack('<II', STAGE_ADDR, len(data)))
    crc = struct.unpack('<I', b[:4])[0]
    print(f'CRC32 im Zwischenspeicher {crc:08x}', 'OK' if crc == want else 'FEHLER')
    if crc != want:
        sys.exit(1)
    st, _ = d.rt(0x14, struct.pack('<II', len(data), want))
    if st:
        sys.exit('Der RT lehnt das Image ab (%s)' % {-5: 'Laenge', -6: 'CRC', -7: 'Boot-Header weicht vom laufenden ab, einmal ueber den Update-Modus installieren', -8: 'Vektortabelle'}.get(st, st))
    print('Installation laeuft, der RT startet neu ...')
    time.sleep(3)
    for _ in range(40):
        try:
            st, b = d.rt(0x12, struct.pack('<II', 0, len(data)), timeout=2.0)
            if not st:
                got = struct.unpack('<I', b[:4])[0]
                print(f'CRC32 Firmware im Flash {got:08x}', 'OK' if got == want else 'FEHLER', f'({time.time() - t0:.1f} s)')
                sys.exit(0 if got == want else 1)
        except (TimeoutError, RuntimeError):
            pass
        time.sleep(1)
    sys.exit('Der RT meldet sich nach dem Update nicht zurueck')


def cmd_upload(d, path):
    data = open(path, 'rb').read()
    if len(data) > USER_END - PACK_ADDR:
        sys.exit('Paket zu gross')
    if data[:4] != b'OGPK':
        sys.exit('keine OGPK-Paketdatei')
    cmd_info(d)
    t0 = time.time()
    for off in range(0, len(data), 4096):
        st, _ = d.rt(0x10, struct.pack('<I', PACK_ADDR + off), timeout=3.0)
        if st:
            sys.exit(f'Loeschen bei 0x{PACK_ADDR + off:X} fehlgeschlagen ({st})')
        print(f'\rloeschen {min(off + 4096, len(data)) * 100 // len(data):3d} %', end='', flush=True)
    print()
    for off in range(0, len(data), 256):
        chunk = data[off:off + 256]
        st, _ = d.rt(0x11, struct.pack('<I', PACK_ADDR + off) + chunk)
        if st:
            sys.exit(f'Schreiben bei 0x{PACK_ADDR + off:X} fehlgeschlagen ({st})')
        print(f'\rschreiben {min(off + 256, len(data)) * 100 // len(data):3d} %', end='', flush=True)
    print()
    st, b = d.rt(0x12, struct.pack('<II', PACK_ADDR, len(data)))
    crc = struct.unpack('<I', b[:4])[0]
    want = zlib.crc32(data) & 0xFFFFFFFF
    print(f'CRC32 Geraet {crc:08x}, Datei {want:08x}', 'OK' if crc == want else 'FEHLER')
    if crc != want:
        sys.exit(1)
    st, b = d.rt(0x13)
    print(f'aktiviert: Paketstatus {st}, {b[0]} Modelle, {b[1]} IRs, {time.time() - t0:.1f} s')


GD32_APP = 0x08004000
GD32_ERR = {1: 'kein Zwischenspeicher / ungueltige Angabe', 2: 'Flashfehler', 3: 'Laenge', 4: 'CRC', 5: 'Vektortabelle'}


def gd32_image_check(data, max_len=0x3C000):
    """Plausibilitaet eines GD32-App-Images (ab 0x08004000). Liefert eine Fehlermeldung oder None."""
    if not 0x100 <= len(data) <= max_len:
        return f'Groesse {len(data)} Byte unzulaessig (0x100..0x{max_len:X})'
    sp, *vec = struct.unpack('<4I', data[:16])
    if not 0x20000000 <= sp <= 0x20010000:
        return 'Stackpointer unplausibel (kein GD32-App-Image fuer 0x08004000?)'
    for v in vec[:3]:
        if not v & 1 or not GD32_APP <= v & ~1 < GD32_APP + len(data):
            return 'Vektortabelle unplausibel (Image fuer 0x08004000 gelinkt?)'
    return None


def gd32_call(d, cmd, payload=b'', timeout=3.0, retries=3):
    """FW-Kommando 30..33; Antwort (status, daten). Wiederholbar bei Timeout (alle Kommandos ausser INSTALL)."""
    for attempt in range(retries if cmd != 0x33 else 1):
        try:
            r = d.sysex(cmd, enc7(payload), timeout)
            if r[3] != cmd + 0x40:
                raise RuntimeError('unerwartete Antwort %s' % r.hex())
            if cmd in (0x31, 0x33, 0x34):          # reine Statusantwort (ein Byte, nicht kodiert)
                return r[4], b''
            b = dec7(r[4:])
            return b[0], b[1:]
        except (TimeoutError, RuntimeError):
            if attempt == retries - 1 or cmd == 0x33:
                raise
            time.sleep(0.3)


def cmd_gd32update(d, path):
    data = open(path, 'rb').read()
    st, b = gd32_call(d, 0x30)
    if st:
        sys.exit('Das Geraet hat keinen Platz fuer den Zwischenspeicher im Flash')
    stage, max_len = struct.unpack('<II', b[1:9])
    print(f'GD32-Firmware v{b[9]}.{b[10]}, Zwischenspeicher 0x{stage:08X}, max. {max_len // 1024} KB')
    err = gd32_image_check(data, max_len)
    if err:
        sys.exit('Image abgelehnt: ' + err)
    if len(data) % 2:
        data += b'\xFF'
    want = zlib.crc32(data) & 0xFFFFFFFF
    print(f'Image {len(data)} Byte, CRC32 {want:08x}')
    t0 = time.time()
    st, _ = gd32_call(d, 0x34, struct.pack('<I', len(data)), timeout=15.0)
    if st:
        sys.exit('Loeschen des Zwischenspeichers fehlgeschlagen: ' + GD32_ERR.get(st, str(st)))
    for off in range(0, len(data), 256):
        st, _ = gd32_call(d, 0x31, struct.pack('<I', off) + data[off:off + 256], timeout=4.0)
        if st:
            sys.exit(f'Schreiben im Zwischenspeicher fehlgeschlagen bei {off}: {GD32_ERR.get(st, st)}')
        print(f'\rschreiben {min(off + 256, len(data)) * 100 // len(data):3d} %', end='', flush=True)
    print()
    st, b = gd32_call(d, 0x32, struct.pack('<I', len(data)))
    crc = struct.unpack('<I', b[:4])[0]
    print(f'CRC32 im Zwischenspeicher {crc:08x}', 'OK' if crc == want else 'FEHLER')
    if st or crc != want:
        sys.exit(1)
    st, _ = gd32_call(d, 0x33, struct.pack('<II', len(data), want), timeout=4.0)
    if st:
        sys.exit('Das Geraet lehnt das Image ab: ' + GD32_ERR.get(st, str(st)))
    print('Installation laeuft, das Geraet startet neu ...')
    d.close()
    time.sleep(6)
    for _ in range(30):
        try:
            d2 = Dev()
            r = d2.sysex(0x01, timeout=2.0)
        except (SystemExit, TimeoutError, OSError):   # find_midi beendet mit SystemExit, solange der Port fehlt
            time.sleep(1)
            continue
        print('GD32-Firmware jetzt v%d.%d (%.1f s)' % (r[4], r[5], time.time() - t0))
        return
    sys.exit('Das Geraet meldet sich nach dem Update nicht zurueck (Update-Modus als Rettung)')


if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('cmd', choices=['ping', 'info', 'upload', 'fwupdate', 'gd32update'])
    ap.add_argument('file', nargs='?')
    ap.add_argument('--dev', help='/dev/snd/midiCxDy')
    a = ap.parse_args()
    d = Dev(a.dev)
    if a.cmd == 'ping':
        r = d.sysex(0x01); print('GD32-Firmware v%d.%d' % (r[4], r[5]))
    elif a.cmd == 'info':
        cmd_info(d)
    elif a.cmd == 'gd32update':
        if not a.file:
            sys.exit('gd32update braucht ein GD32-Image (firmware_gd32/build/ge150_gd32_padded.bin)')
        cmd_gd32update(d, a.file)
    elif a.cmd == 'fwupdate':
        if not a.file:
            sys.exit('fwupdate braucht ein RT-Image (z. B. firmware/build/ge150_nam_test.bin)')
        cmd_fwupdate(d, a.file)
    else:
        if not a.file:
            sys.exit('upload braucht eine Paketdatei')
        cmd_upload(d, a.file)
