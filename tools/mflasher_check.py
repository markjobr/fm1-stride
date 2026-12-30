#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Check a package as M-Flasher (github.com/tidelands/m-flasher) checks one before a firmware install:
its formats.rs Package::parse and app_files_status, and the refusals of ops.rs plan_firmware that the
package alone decides (the model, the size, the chip key, the firmware's end, the factory data). Written
from M-Flasher's code, independently of tools/fm1pkg_make.py, so the two can catch each other out.

  tools/mflasher_check.py PACKAGE.fwsc [--key 0x980F]      exit 0: M-Flasher would install it"""
import argparse
import struct
import sys

SECTOR, BOOT_AREA, FLASH_SIZE = 0x1000, 0x4000, 0x100000
KEY_MAC = (0xFF000, 0x100000)                 # the FM-1's factory data: never written
MODELS = ("FM-1", "MiniFM")                   # boards.rs FM1.models
BLOCK, KEEP = 0x30, 0x2F


def crc16(d, c=0):
    for b in d:
        c ^= b << 8
        for _ in range(8):
            c = ((c << 1) ^ 0x1021) if c & 0x8000 else c << 1
        c &= 0xFFFF
    return c


def enc(d, key):
    out = bytearray()
    for b in d:
        out.append(b ^ (key & 0xFF))
        key = ((key << 1) ^ (0x1021 if key & 0x8000 else 0)) & 0xFFFF
    return bytes(out)


def u16(b, a):
    return struct.unpack_from("<H", b, a)[0]


def u32(b, a):
    return struct.unpack_from("<I", b, a)[0]


def cstr(b):
    return b.split(b"\0", 1)[0].decode("latin-1")


class Refused(Exception):
    pass


def parse(raw):
    if len(raw) < 0x1000:
        raise Refused("not a firmware package (.fwsc)")
    head = enc(raw[:KEEP] + raw[BLOCK:0x41], 0xFFFF)
    if crc16(head[2:]) != u16(head, 0):
        raise Refused("not a firmware package, or a damaged one (header CRC)")
    size = u32(head, 4)
    n = len(raw) - size
    if n < 20 or n > len(raw) // BLOCK:
        raise Refused("not a firmware package (.fwsc): marker count")
    ident = ""
    for i in range(n):
        m = raw[i * BLOCK + KEEP]
        if m == 0x7D:
            break
        ident += chr((m - (i + 1)) & 0xFF)
    image = b"".join(raw[i * BLOCK:i * BLOCK + KEEP] for i in range(n)) + raw[n * BLOCK:]
    count = u16(head, 8)
    if 0x40 + 0x50 * count > len(image):
        raise Refused("damaged firmware package (file list)")
    lst = image[0x40:0x40 + 0x50 * count]
    if crc16(lst) != u16(head, 2):
        raise Refused("damaged firmware package (file list CRC)")
    files = {}
    for i in range(count):
        e = enc(lst[i * 0x50:(i + 1) * 0x50], 0xFFFF)
        typ, dcrc, off, sz = u16(e, 0), u16(e, 4), u32(e, 8), u32(e, 12)
        if off + sz > len(image):
            raise Refused("damaged firmware package (file outside the image)")
        name = cstr(e[0x40:])
        if typ == 101 and crc16(image[off:off + sz]) != dcrc:
            raise Refused(f"damaged firmware package ({name} CRC)")
        if typ == 0 or name not in files:
            files[name] = (typ, dcrc, image[off:off + sz])
    if files.get("flash.bin", (None,))[0] != 0:
        raise Refused("the package has no flash image (flash.bin)")
    _, dcrc, flash = files["flash.bin"]
    if crc16(flash) != dcrc:
        raise Refused("damaged firmware package (flash.bin CRC)")
    if len(flash) <= BOOT_AREA or len(flash) % SECTOR:
        raise Refused(f"unexpected flash image size {len(flash)}")
    return ident, files, flash


def app_read(flash, off, n, key):
    out, a = bytearray(), off - off % 32
    while a < off + n:
        s = BOOT_AREA + a
        if s + 32 > len(flash):
            break
        out += enc(flash[s:s + 32], key ^ ((a >> 2) & 0xFFFF))
        a += 32
    return bytes(out[off % 32:off % 32 + n])


def app_table(flash, key):
    out = []
    for i in range(16):
        r = app_read(flash, 32 * i, 32, key)
        if len(r) < 32 or crc16(r[2:]) != u16(r, 0):
            break
        out.append({"crc": u16(r, 2), "addr": u32(r, 4), "len": u32(r, 8), "attr": r[12], "name": cstr(r[16:32])})
    return out


def check(raw, key):
    ident, files, flash = parse(raw)
    model = ident.rsplit("_", 1)[0] if "_" in ident else ident
    print(f"identity {ident} (model {model}); files: " +
          ", ".join(f"{k} (type {v[0]}, {len(v[2])} B)" for k, v in files.items()))
    if model not in MODELS:
        raise Refused(f"this package is for the {model}, the connected unit is a FM-1")
    if len(flash) > FLASH_SIZE:
        raise Refused("the package is larger than the flash")
    padded = flash + b"\xFF" * (FLASH_SIZE - len(flash))
    table = app_table(padded, key)
    for e in table:
        print(f"  app table: {e['name']:<12} attr 0x{e['attr']:02X}  addr 0x{e['addr']:05X}  len 0x{e['len']:05X}")
    apps = [e for e in table if e["attr"] == 0x82]
    if not apps:
        raise Refused(f"the package's firmware does not decrypt with this unit's chip key (0x{key:04X}): no app file")
    for e in apps:
        if BOOT_AREA + e["addr"] + e["len"] > len(padded) or \
                crc16(app_read(padded, e["addr"], e["len"], key)) != e["crc"]:
            raise Refused(f"the package's firmware does not decrypt with this unit's chip key (0x{key:04X}): {e['name']} CRC")
    end = max([BOOT_AREA + e["addr"] + e["len"] for e in apps] +
              [e["addr"] + e["len"] for e in table if e["name"] == "PRCT"] + [0])
    if end > len(flash):
        raise Refused(f"the package's firmware reaches past its flash image (to 0x{end - 1:05X})")
    if BOOT_AREA < KEY_MAC[1] and KEY_MAC[0] < len(flash):
        raise Refused("the package's firmware reaches this unit's factory data")
    print(f"M-Flasher would write 0x{BOOT_AREA:05X}..0x{len(flash) - 1:05X} (the boot area and everything after "
          f"the image are kept); the firmware ends at 0x{end - 1:05X}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("package")
    ap.add_argument("--key", type=lambda s: int(s, 0), default=0x980F)
    a = ap.parse_args()
    try:
        check(open(a.package, "rb").read(), a.key)
    except Refused as e:
        print("REFUSED:", e)
        return 1
    print("ok: M-Flasher's package checks pass")
    return 0


if __name__ == "__main__":
    sys.exit(main())
