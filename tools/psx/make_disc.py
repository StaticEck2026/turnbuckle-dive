#!/usr/bin/env python3
"""make_disc.py: builds the PS1 disc image of Turnbuckle Dive from your ROM (docs/PS1.md, "The disc").

    make_disc.py --rom ROM.z64 --elf turnbuckle-dive.elf --map source/port/game_vars.tsv --out DIR
                 [--sdk /opt/psn00bsdk] [--nm mipsel-linux-gnu-nm]

It writes DIR/turnbuckle-dive.bin and DIR/turnbuckle-dive.cue, which an emulator or an optical drive emulator plays.
The disc holds:

- TDIVE.EXE: the program (the ELF, turned into a PS-EXE: elf_to_exe below);
- SYSTEM.CNF: what the BIOS starts;
- OVL1.BIN, OVL2.BIN: the code of the two overlays, which share one range of RAM (src/psx/psx.ld);
- MAIN.DAT, OVL1.DAT, OVL2.DAT: the game's data sections of main and of its two overlays, ready for the PS1
  (tools/psx/game_vars_psx.py, "images");
- ASSETS.BIN: the game's resources, unpacked and in the PS1's byte order, its CI textures in the PS1's texel order,
  and the parts of the ROM the game still reads as they are (tools/psx/make_assets.py). The ROM itself is not on the
  disc.

The disc holds the game's data, so it is yours alone: build it on your own machine, from your own ROM, and never share
it or commit it. This repository holds no byte of the game.
"""
from __future__ import annotations

import argparse
import hashlib
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROM_SHA1 = "e1711a2511394b9357b5f1ac8ca5cc17bd674836"  # the one supported ROM, as the PC port's

SYSTEM_CNF = "BOOT=cdrom:\\TDIVE.EXE;1\r\nTCB=4\r\nEVENT=10\r\nSTACK=801FFFF0\r\n"

ISO_XML = """<?xml version="1.0" encoding="utf-8"?>
<iso_project image_name="{image}" cue_sheet="{cue}">
  <track type="data">
    <identifiers system="PLAYSTATION" application="PLAYSTATION" volume="TURNBUCKLE_DIVE"
      volume_set="TURNBUCKLE_DIVE" publisher="TURNBUCKLE DIVE" data_preparer="TURNBUCKLE DIVE MAKE_DISC"
      copyright="README.TXT;1" />
    <directory_tree>
      <file name="SYSTEM.CNF" type="data" source="{dir}/SYSTEM.CNF" />
      <file name="TDIVE.EXE" type="data" source="{dir}/TDIVE.EXE" />
      <file name="MAIN.DAT" type="data" source="{dir}/MAIN.DAT" />
      <file name="OVL1.DAT" type="data" source="{dir}/OVL1.DAT" />
      <file name="OVL2.DAT" type="data" source="{dir}/OVL2.DAT" />
      <file name="OVL1.BIN" type="data" source="{dir}/OVL1.BIN" />
      <file name="OVL2.BIN" type="data" source="{dir}/OVL2.BIN" />
      <file name="ASSETS.BIN" type="data" source="{dir}/ASSETS.BIN" />
      <dummy sectors="1024" />
    </directory_tree>
  </track>
</iso_project>
"""


def run(cmd):
    r = subprocess.run([str(c) for c in cmd], capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit(f"make_disc.py: {' '.join(str(c) for c in cmd)} failed:\n{r.stdout}{r.stderr}")
    return r.stdout


# The overlays' code is kept in the ELF at these load addresses (src/psx/psx.ld's OVL_STORE), apart from the program.
OVL_STORE = 0x10000000
OVL_STORE_END = 0x10200000


def elf_sections(elf: bytes) -> dict:
    """The ELF's sections by name: (address, bytes)."""
    shoff = struct.unpack_from("<I", elf, 0x20)[0]
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", elf, 0x2E)
    heads = [struct.unpack_from("<10I", elf, shoff + i * shentsize) for i in range(shnum)]
    names = heads[shstrndx][4]
    out = {}
    for h in heads:
        name = elf[names + h[0]:elf.index(b"\0", names + h[0])].decode()
        out[name] = (h[3], elf[h[4]:h[4] + h[5]] if h[1] != 8 else b"")
    return out


def overlay_code(elf: bytes, name: str) -> bytes:
    """An overlay's code and read-only data (section .ovl1 or .ovl2), padded to whole CD sectors."""
    sections = elf_sections(elf)
    if name not in sections:
        sys.exit(f"make_disc.py: the program has no section {name} (src/psx/psx.ld)")
    data = sections[name][1]
    return data + bytes(-len(data) % 2048)


def elf_to_exe(elf: bytes) -> bytes:
    """A PS-EXE from a 32-bit little-endian MIPS ELF: a 2048-byte header, then the image of its loadable segments from
    the lowest address, padded to whole CD sectors. Only PT_LOAD segments count (PSn00bSDK's elf2x also takes the
    GNU_STACK header, at address 0, as part of the program)."""
    if elf[:4] != b"\x7fELF" or elf[4] != 1 or elf[5] != 1:
        sys.exit("make_disc.py: the program is not a 32-bit little-endian ELF")
    entry, phoff = struct.unpack_from("<II", elf, 0x18)
    phentsize, phnum = struct.unpack_from("<HH", elf, 0x2A)
    loads = []
    for i in range(phnum):
        p_type, p_offset, p_vaddr, p_paddr, p_filesz, p_memsz = struct.unpack_from("<6I", elf, phoff + i * phentsize)
        if p_type == 1 and p_memsz and not OVL_STORE <= p_paddr < OVL_STORE_END:
            loads.append((p_vaddr, elf[p_offset:p_offset + p_filesz]))
    if not loads:
        sys.exit("make_disc.py: the program has no loadable segment")
    lo = min(a for a, _ in loads)
    hi = max(a + len(d) for a, d in loads)
    image = bytearray((hi - lo + 2047) // 2048 * 2048)
    for a, d in loads:
        image[a - lo:a - lo + len(d)] = d
    head = bytearray(2048)
    head[0:8] = b"PS-X EXE"
    struct.pack_into("<IIIIIIIIII", head, 0x10, entry, 0, lo, len(image), 0, 0, 0, 0, 0x801FFFF0, 0)
    head[0x4C:0x4C + 32] = b"Turnbuckle Dive (PS1 port)".ljust(32, b"\0")  # free text; the BIOS does not read it
    return bytes(head) + bytes(image)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--rom", required=True, type=Path)
    ap.add_argument("--elf", required=True, type=Path)
    ap.add_argument("--map", required=True, type=Path, help="the decompilation's port/game_vars.tsv")
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--sdk", type=Path, default=Path("/opt/psn00bsdk"), help="PSn00bSDK's install folder")
    ap.add_argument("--nm", default="mipsel-linux-gnu-nm")
    args = ap.parse_args()

    rom = args.rom.read_bytes()
    if hashlib.sha1(rom).hexdigest() != ROM_SHA1:
        sys.exit(f"make_disc.py: {args.rom} is not the supported ROM (SHA-1 {ROM_SHA1}); a .v64 or .n64 copy must be "
                 "turned into .z64 byte order first")
    out = args.out
    files = out / "disc"
    files.mkdir(parents=True, exist_ok=True)

    (files / "symbols.txt").write_text(run([args.nm, args.elf]))
    run([sys.executable, HERE / "game_vars_psx.py", "images", args.map, args.rom, files / "symbols.txt", files])
    elf = args.elf.read_bytes()
    (files / "TDIVE.EXE").write_bytes(elf_to_exe(elf))
    (files / "OVL1.BIN").write_bytes(overlay_code(elf, ".ovl1"))
    (files / "OVL2.BIN").write_bytes(overlay_code(elf, ".ovl2"))
    (files / "SYSTEM.CNF").write_bytes(SYSTEM_CNF.encode())
    (files / "ROM.BIN").unlink(missing_ok=True)  # the disc of earlier builds held the ROM
    order = HERE / "load_order.txt"  # the order a boot loads resources in (tools/psx/load_order.py)
    run([sys.executable, HERE / "make_assets.py", args.rom, files / "ASSETS.BIN"] + ([order] if order.exists() else []))
    xml = out / "disc.xml"
    xml.write_text(ISO_XML.format(image=out / "turnbuckle-dive.bin", cue=out / "turnbuckle-dive.cue",
                                  dir=files.resolve()))
    run([args.sdk / "bin" / "mkpsxiso", "-y", "-q", xml])
    print(f"make_disc.py: wrote {out / 'turnbuckle-dive.bin'} and {out / 'turnbuckle-dive.cue'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
