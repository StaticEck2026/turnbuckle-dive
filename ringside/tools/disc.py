#!/usr/bin/env python3
"""disc.py ELF OUTDIR MKPSXISO [region]: the program as a PS-EXE and a disc image (ringside.bin and .cue)."""
import struct
import subprocess
import sys
from pathlib import Path

CNF = "BOOT=cdrom:\\RINGSIDE.EXE;1\r\nTCB=4\r\nEVENT=10\r\nSTACK=801FFFF0\r\n"
XML = """<?xml version="1.0" encoding="utf-8"?>
<iso_project image_name="{d}/ringside.bin" cue_sheet="{d}/ringside.cue">
  <track type="data">
    <identifiers system="PLAYSTATION" application="PLAYSTATION" volume="RINGSIDE" publisher="RINGSIDE" />
    <directory_tree>
      <file name="SYSTEM.CNF" type="data" source="{d}/SYSTEM.CNF" />
      <file name="RINGSIDE.EXE" type="data" source="{d}/RINGSIDE.EXE" />
      <dummy sectors="1024" />
    </directory_tree>
  </track>
</iso_project>
"""
# The words by which a console or an emulator tells the disc's region. Sony's logo, which follows on a licensed disc,
# is not there: an emulator wants its fast boot.
REGION = {"america": "          Licensed  by          Sony Computer Entertainment Amer  ica ",
          "europe": "          Licensed  by          Sony Computer Entertainment Euro pe   "}


def exe(elf):
    entry, phoff = struct.unpack_from("<II", elf, 0x18)
    size, n = struct.unpack_from("<HH", elf, 0x2A)
    loads, top = [], 0
    for i in range(n):
        t, off, va, _, fs, ms = struct.unpack_from("<6I", elf, phoff + i * size)
        if t == 1 and ms:
            loads.append((va, elf[off:off + fs]))
            top = max(top, va + ms)
    lo = min(a for a, _ in loads)
    hi = max(a + len(d) for a, d in loads)
    image = bytearray((hi - lo + 2047) // 2048 * 2048)
    for a, d in loads:
        image[a - lo:a - lo + len(d)] = d
    head = bytearray(2048)
    head[:8] = b"PS-X EXE"
    struct.pack_into("<10I", head, 0x10, entry, 0, lo, len(image), 0, 0, 0, 0, 0x801FFFF0, 0)
    print("program %d KB; everything it uses ends at %08x, %d KB below the top of 2 MB" % (len(image) // 1024, top, (0x80200000 - top) // 1024))
    assert top < 0x801F8000, "it has to fit a stock console, with room for the stack"
    return bytes(head) + bytes(image)


def edc(data):
    e = 0
    for b in data:
        x = (e ^ b) & 255
        for _ in range(8):
            x = x >> 1 ^ (0xD8018001 if x & 1 else 0)
        e = e >> 8 ^ x
    return e


def ecc(src, major, minor, mult, inc):
    f = [(i << 1 ^ (0x11D if i & 0x80 else 0)) & 255 for i in range(256)]
    b = [0] * 256
    for i in range(256):
        b[i ^ f[i]] = i
    out, size = bytearray(major * 2), major * minor
    for m in range(major):
        i, a, c = (m >> 1) * mult + (m & 1), 0, 0
        for _ in range(minor):
            v = src[i]
            i = i + inc if i + inc < size else i + inc - size
            a ^= v
            c ^= v
            a = f[a]
        a = b[f[a] ^ c]
        out[m], out[m + major] = a, a ^ c
    return out


def sector(header, data):
    s = bytearray(2352)
    s[:16] = header
    s[16:24] = bytes([0, 0, 8, 0, 0, 0, 8, 0])
    s[24:24 + len(data)] = data
    s[2072:2076] = edc(s[16:2072]).to_bytes(4, "little")
    body = bytearray(s[12:])
    body[:4] = bytes(4)
    body[0x810:0x8BC] = ecc(body, 86, 24, 2, 86)
    body[0x8BC:0x924] = ecc(body, 52, 43, 86, 88)
    s[0x81C:0x930] = body[0x810:0x924]
    return bytes(s)


elf, d, mk = Path(sys.argv[1]), Path(sys.argv[2]).resolve(), sys.argv[3]
region = sys.argv[4] if len(sys.argv) > 4 else "america"
d.mkdir(parents=True, exist_ok=True)
(d / "RINGSIDE.EXE").write_bytes(exe(elf.read_bytes()))
(d / "SYSTEM.CNF").write_bytes(CNF.encode())
(d / "disc.xml").write_text(XML.format(d=d))
subprocess.run([mk, "-y", "-q", str(d / "disc.xml")], check=True)
with open(d / "ringside.bin", "r+b") as f:
    f.seek(4 * 2352)
    head = f.read(16)
    f.seek(4 * 2352)
    f.write(sector(head, REGION[region].encode()))
print("disc", d / "ringside.cue")
