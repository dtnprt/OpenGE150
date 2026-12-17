#!/usr/bin/env python3
"""
GE150-Update-Protokoll über USB-B (HID), siehe docs/UPDATE_PROTOCOL.md.
NOCH NIE am Gerät verifiziert - dieses Skript macht zuerst nur lesende Schritte (Handshake,
Gerätename/Version), bevor irgendetwas geschrieben wird.

Gerät: beide Fußschalter halten, einschalten -> Update-Modus, USB-B: 0483:5703.

Nutzung:
    python3 update_protocol.py --probe          # nur Schritt 1+2 (Handshake, Name/Version), liest nichts Falsches
"""
import argparse
import struct
import sys
import time

VID, PID = 0x0483, 0x5703


def crc16_xmodem(data: bytes) -> int:
    crc = 0
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if (crc & 0x8000) else (crc << 1) & 0xFFFF
    return (~crc) & 0xFFFF


def build_frame(payload: bytes) -> bytes:
    body = struct.pack("<H", len(payload)) + payload
    crc = crc16_xmodem(body)
    return b"\xAA\x55" + body + struct.pack(">H", crc)


class HidrawDevice:
    """Direkter Zugriff auf /dev/hidrawN - braucht nur Rechte auf den Knoten selbst,
    nicht auf den USB-Bus (im Unterschied zur hidapi-Lib, die hier libusb nutzt)."""

    def __init__(self, path):
        self.f = open(path, "rb+", buffering=0)

    def write(self, report: bytes):
        self.f.write(report)

    def read(self, size, timeout_ms=100):
        import select

        r, _, _ = select.select([self.f], [], [], timeout_ms / 1000)
        if not r:
            return None
        return self.f.read(size)


def open_device(path=None):
    import glob

    if path is None:
        for cand in glob.glob("/sys/class/hidraw/hidraw*"):
            try:
                vp = open(cand + "/device/../../idVendor").read().strip()
                pp = open(cand + "/device/../../idProduct").read().strip()
            except OSError:
                continue
            if int(vp, 16) == VID and int(pp, 16) == PID:
                path = "/dev/" + cand.rsplit("/", 1)[-1]
                break
        if path is None:
            raise RuntimeError(f"kein hidraw-Gerät für {VID:04x}:{PID:04x} gefunden")
    print(f"Nutze {path}")
    return HidrawDevice(path)


def send(d, payload: bytes):
    frame = build_frame(payload)
    off = 0
    while off < len(frame):
        chunk = frame[off : off + 63]
        report = bytes([0x00, len(chunk)]) + chunk + b"\x00" * (63 - len(chunk))
        d.write(report)
        off += len(chunk)


def recv(d, timeout_ms=2000):
    end = time.time() + timeout_ms / 1000
    buf = b""
    while time.time() < end:
        r = d.read(64, timeout_ms=100)
        if r:
            n = r[0]
            buf += bytes(r[1 : 1 + n])
            # Rahmen vollständig? AA 55 + len(2) + payload + crc(2)
            if len(buf) >= 4 and buf[0:2] == b"\xAA\x55":
                plen = struct.unpack("<H", buf[2:4])[0]
                if len(buf) >= 4 + plen + 2:
                    return buf[4 : 4 + plen]
    raise TimeoutError("keine/unvollständige Antwort")


def probe():
    d = open_device()

    send(d, b"\xAA\x00")
    print("Schritt 1 (AA 00) gesendet, Antwort nicht erwartet")

    send(d, b"\x00\x00")
    resp = recv(d)
    print(f"Schritt 2 Antwort ({len(resp)} Byte): {resp.hex()}")
    if resp[:1] == b"\x01":
        name = resp[1:33].split(b"\x00")[0].decode("ascii", "replace")
        print(f"  Gerätename: {name!r}")
        print(f"  Rest (Versionsfelder?): {resp[33:].hex()}")


GD32_START_BLOCK = 0x20  # = 0x4000 Byte, Ladeadresse 0x08004000
BLOCK_SIZE = 512


def flash_gd32(path, confirm=False):
    data = open(path, "rb").read()
    if len(data) % BLOCK_SIZE:
        raise ValueError(f"{path}: Länge {len(data)} ist kein Vielfaches von {BLOCK_SIZE}")
    nblocks = len(data) // BLOCK_SIZE
    print(f"{path}: {len(data)} Byte, {nblocks} Blöcke ab Block 0x{GD32_START_BLOCK:x}")

    d = open_device()

    send(d, b"\xAA\x00")
    send(d, b"\x00\x00")
    resp = recv(d)
    print("Handshake:", resp[1:12].rstrip(b"\x00").decode("ascii", "replace"))

    if not confirm:
        print("Trockenlauf beendet (kein --confirm). Es wurde nichts geschrieben.")
        return

    send(d, b"\x02" + struct.pack("<I", 1))  # Bitmaske: nur GD32-Teil
    print("Schritt 3 gesendet, warte (Löschvorgang kann dauern) ...")
    resp = recv(d, timeout_ms=30000)
    print("Schritt 3 Antwort:", resp.hex())
    if resp != b"\x03\x01":
        raise RuntimeError(f"unerwartete Antwort auf Schritt 3: {resp.hex()}")

    for i in range(nblocks):
        block = GD32_START_BLOCK + i
        chunk = data[i * BLOCK_SIZE : (i + 1) * BLOCK_SIZE]
        send(d, b"\x04" + struct.pack(">H", block) + chunk)
        resp = recv(d)
        if resp != b"\x05\x01":
            raise RuntimeError(f"Block {i}/{nblocks} (0x{block:x}): unerwartete Antwort {resp.hex()}")
        if i % 50 == 0 or i == nblocks - 1:
            print(f"  Block {i + 1}/{nblocks}")

    send(d, b"\xFF\x00")
    print("Fertig, Abschluss gesendet.")


def flash_rt(path, confirm=False):
    """RT1052-Teil ueber den Update-Kanal (Bitmaske 2, Kommando 06/07, ab Block 0 = 0x60000000).
    UNGETESTET: wie der Bootloader das QSPI schreibt, ist ungeklaert (siehe UPDATE_PROTOCOL.md). Nur im Update-Modus."""
    data = open(path, "rb").read()
    if data[:4] != b"FCFB" or data[0x1000:0x1004] != bytes([0xD1, 0, 0x20, 0x41]):
        raise ValueError(f"{path}: kein RT1052-Boot-Image (FCB/IVT fehlen)")
    data += b"\xFF" * (-len(data) % BLOCK_SIZE)
    nblocks = len(data) // BLOCK_SIZE
    print(f"{path}: {len(data)} Byte, {nblocks} Blöcke ab Block 0")
    d = open_device()
    send(d, b"\xAA\x00")
    send(d, b"\x00\x00")
    resp = recv(d)
    print("Handshake:", resp[1:12].rstrip(b"\x00").decode("ascii", "replace"))
    if not confirm:
        print("Trockenlauf beendet (kein --confirm). Es wurde nichts geschrieben.")
        return
    send(d, b"\x02" + struct.pack("<I", 2))  # Bitmaske: nur RT1052-Teil
    print("Schritt 3 gesendet, warte (Löschvorgang kann dauern) ...")
    resp = recv(d, timeout_ms=60000)
    print("Schritt 3 Antwort:", resp.hex())
    if resp != b"\x03\x01":
        raise RuntimeError(f"unerwartete Antwort auf Schritt 3: {resp.hex()}")
    for i in range(nblocks):
        send(d, b"\x06" + struct.pack(">H", i) + data[i * BLOCK_SIZE : (i + 1) * BLOCK_SIZE])
        resp = recv(d, timeout_ms=5000)
        if resp != b"\x07\x01":
            raise RuntimeError(f"Block {i}/{nblocks}: unerwartete Antwort {resp.hex()}")
        if i % 20 == 0 or i == nblocks - 1:
            print(f"  Block {i + 1}/{nblocks}")
    send(d, b"\xFF\x00")
    print("Fertig, Abschluss gesendet.")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--probe", action="store_true", help="nur Handshake + Name/Version, nichts schreiben")
    ap.add_argument("--flash-gd32", metavar="BIN", help="GD32-Teil schreiben (Schritte 3/4/6, kein RT1052)")
    ap.add_argument("--flash-rt", metavar="BIN", help="RT1052-Teil schreiben (Bitmaske 2, ungetestet)")
    ap.add_argument("--confirm", action="store_true", help="wirklich schreiben, sonst nur Trockenlauf")
    args = ap.parse_args()
    if args.probe:
        probe()
    elif args.flash_gd32:
        flash_gd32(args.flash_gd32, confirm=args.confirm)
    elif args.flash_rt:
        flash_rt(args.flash_rt, confirm=args.confirm)
    else:
        print("Nichts zu tun. --probe, --flash-gd32 BIN oder --flash-rt BIN [--confirm] angeben.")
        sys.exit(1)


if __name__ == "__main__":
    main()
