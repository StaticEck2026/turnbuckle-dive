#!/usr/bin/env python3
"""make_assets.py: writes ASSETS.BIN, the PS1 disc's copy of the game's data, from your ROM (docs/PS1.md, "The asset
archive").

    make_assets.py ROM.z64 ASSETS.BIN [ORDER.txt]

The N64 game loads a resource by reading it from the cartridge and, when it is compressed, unpacking it; the PC port
then turns some of it into its own byte order (src/res_convert.c). On the PS1 all of that happens here, once, on the
machine that builds the disc: the archive holds every resource as the game wants it in RAM, and the PS1 reads it with no
unpacking and no conversion (port_res_read in src/psx/platform.c). tools/res_digest.py does the reading, unpacking and
converting: it is the second reader of the ROM that the rom_loader test checks against the game's own loader.

The archive also holds:

- the parts of the ROM that the game still reads as they are, at ROM addresses (port_rom_read): the resources stored
  unpacked, which include the animations it streams, the block that func_80001260 copies to segment 1, and what follows
  the resources (the resource table and the sound data). The ROM's N64 code and its compressed resources are not
  copied: the PS1 runs the game's code compiled for it, and reads the resources unpacked.
- the CI textures in the PS1's order. A CI texture resource is an 8-byte header (byte 2: 1 for 8-bit texels, else 4-bit;
  bytes 6 and 7: the width and height as powers of two) and its texels. The PS1 keeps the first of two 4-bit texels in
  a byte's low half, the N64 in its high half, so the archive has a copy of each 4-bit texture's texels with the halves
  of every byte swapped. The game's texture loaders read these into SPU RAM with psx_tex_load (src/psx/texstore.c),
  and the renderer uploads them to VRAM as they are.

Layout, little-endian, in 2048-byte sectors:

- sector 0: the header: "TDA1", the resource count, the index's offset, the extents' count and offset.
- the extents: (ROM start, ROM end, file offset) of each range of the ROM kept as it is, 12 bytes each.
- the index: for each resource id from 1, 32 bytes: the offset and size of its bytes as the game loads them, its ROM
  start and end (lookupResourceDescriptor's descriptor), the offset and size of its texels in the PS1's order (0 when
  it is not a CI texture), its flags (bit 0: a CI texture; bit 1: 4-bit), and the first 4 bytes the ROM
  has at its start (the game reads those of every animation at boot: with them here, it needs no seek for each).
- the data. A ROM range starts at a file offset with the same remainder modulo 2048 as its ROM address, so that the
  sectors of a ROM read are whole sectors of the file; a resource of a sector or more starts on a sector.

ORDER.txt (tools/psx/load_order.txt, written by tools/psx/load_order.py from a boot's log) lists resources in the order
the game loads them: "t ID" for a texture read into SPU RAM, "r ID" for a resource read whole. Those go first in the
data, one after another in that order, so that the boot reads on through the disc instead of seeking for each one. A
CD seek costs as much as reading tens of sectors. The file names ids only; it holds none of the game's data.

The archive holds the game's data, so it is yours alone, like the disc it goes on: build it on your own machine, from
your own ROM, and never share it or commit it.
"""
from __future__ import annotations

import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import res_digest as rd  # noqa: E402  (tools/res_digest.py)

SECTOR = 2048
SEG1 = (0x0003C6D0, 0x0003C770)  # ROM_SEG1_INIT: the viewport and setup list func_80001260 copies to segment 1
GAP = 4096                       # unpacked ranges closer than this are kept as one (the compressed bytes between too)
ENTRY = 32
FLAG_TEXTURE, FLAG_CI4 = 1, 2


def texture_shape(data: bytes):
    """(texel offset, texel bytes, 4-bit) when data is a CI texture resource whose size its header gives exactly."""
    if len(data) < 9:
        return None
    mode, ws, hs = data[2], data[6], data[7]
    if ws > 10 or hs > 10:
        return None
    texels = (1 << ws) * (1 << hs)
    ci4 = mode != 1
    if ci4:
        texels //= 2
    if len(data) != 8 + texels:
        return None
    return 8, texels, ci4


def nibbles_swapped(data: bytes) -> bytes:
    return bytes(((b >> 4) | (b << 4)) & 0xFF for b in data)


class Writer:
    def __init__(self):
        self.out = bytearray(SECTOR)  # sector 0: the header, written last

    def align(self, n: int, rem: int = 0):
        pad = (rem - len(self.out)) % n
        self.out += bytes(pad)

    def put(self, data: bytes, sector_rem: int | None = None, tight: bool = False) -> int:
        if sector_rem is not None:
            self.align(SECTOR, sector_rem)
        elif len(data) >= (4 * SECTOR if tight else SECTOR):  # tight: only what is read straight to RAM by sectors
            self.align(SECTOR)
        else:
            self.align(4)
        at = len(self.out)
        self.out += data
        return at


def read_order(path: Path) -> list:
    order, seen = [], set()
    for line in path.read_text().splitlines():
        words = line.split('#')[0].split()
        if not words:
            continue
        if len(words) != 2 or words[0] not in ('r', 't'):
            sys.exit('make_assets.py: %s: "%s" is not "r ID" or "t ID"' % (path, line))
        key = (words[0], int(words[1], 16))
        if not 1 <= key[1] <= rd.RES_COUNT:
            sys.exit('make_assets.py: %s: no resource 0x%X' % (path, key[1]))
        if key not in seen:
            seen.add(key)
            order.append(key)
    return order


def build(rom: bytes, order: list = ()) -> bytes:
    res = list(rd.resources(rom))
    table = struct.unpack_from('>%dI' % (rd.RES_COUNT + 1), rom, rd.RES_TABLE)

    # The ROM ranges kept as they are: the unpacked resources (merged across small gaps), segment 1's block, and all
    # that follows the resources.
    ranges = [list(SEG1)]
    for rid, start, end, size, packed, data in res:
        if packed or end == start:
            continue
        if len(ranges) > 1 and start - ranges[-1][1] <= GAP:
            ranges[-1][1] = max(ranges[-1][1], end)
        else:
            ranges.append([start, end])
    tail = (table[rd.RES_COUNT] & ~1) + rd.RES_BASE
    ranges.append([min(tail, rd.RES_TABLE), len(rom)])

    w = Writer()
    extents_off = w.put(bytes(12 * len(ranges)))
    index_off = w.put(bytes(ENTRY * rd.RES_COUNT), sector_rem=0)
    # What a boot loads, in its order, packed tightly: the texels of a texture read into SPU RAM with their header
    # before them, the whole of a resource read to RAM.
    datas = {rid: data for rid, start, end, size, packed, data in res}
    data_at, tex_at_of = {}, {}
    w.align(SECTOR)
    ordered_from = len(w.out)
    for kind, rid in order:
        data = datas[rid]
        shape = texture_shape(data)
        if kind == 't' and shape is not None:
            off, _, ci4 = shape
            if rid not in tex_at_of:
                if ci4:
                    tex_at_of[rid] = w.put(data[:off] + nibbles_swapped(data[off:]), tight=True) + off
                else:
                    data_at.setdefault(rid, w.put(data, tight=True))
                    tex_at_of[rid] = data_at[rid] + off
        elif rid not in data_at:
            data_at[rid] = w.put(data, tight=True)
            if shape is not None and not shape[2]:
                tex_at_of.setdefault(rid, data_at[rid] + shape[0])
    ordered = len(w.out) - ordered_from
    extents = []
    for start, end in ranges:
        at = w.put(rom[start:end], sector_rem=start % SECTOR)
        extents.append((start, end, at))

    def in_rom_copy(start: int, end: int):
        for s, e, at in extents:
            if s <= start and end <= e:
                return at + (start - s)
        return None

    index = bytearray()
    textures = ci4s = copied = 0
    for rid, start, end, size, packed, data in res:
        # The bytes as the game loads them: in a kept ROM range when they are the ROM's own, else a copy of their own.
        at = data_at.get(rid)
        if at is None:
            at = in_rom_copy(start, end) if not packed and data == rom[start:end] else None
        if at is None:
            at = w.put(data)
            copied += len(data)
        tex_at = tex_size = flags = 0
        shape = texture_shape(data)
        if shape is not None:
            off, tex_size, ci4 = shape
            flags = FLAG_TEXTURE
            textures += 1
            if ci4:
                flags |= FLAG_CI4
                ci4s += 1
            if rid in tex_at_of:
                tex_at = tex_at_of[rid]
            elif ci4:
                tex_at = w.put(data[:off] + nibbles_swapped(data[off:])) + off  # the header before them, as in data
            else:
                tex_at = at + off  # 8-bit texels are the same in both orders
        head = struct.unpack('<I', rom[start:start + 4].ljust(4, b'\0'))[0]
        index += struct.pack('<8I', at, size, start, end, tex_at, tex_size, flags, head)
    w.out[index_off:index_off + len(index)] = index
    w.out[extents_off:extents_off + 12 * len(extents)] = b''.join(struct.pack('<3I', *e) for e in extents)
    w.out[0:20] = b'TDA1' + struct.pack('<4I', rd.RES_COUNT, index_off, len(extents), extents_off)
    w.align(SECTOR)
    kept = sum(e - s for s, e, _ in extents)
    print('make_assets.py: %d resources (%d KiB copied unpacked or converted), %d KiB of the ROM kept as it is in %d '
          'ranges, %d CI textures (%d 4-bit, in the PS1\'s order), %d KiB in the boot\'s load order; %d KiB in all'
          % (len(res), copied >> 10, kept >> 10, len(extents), textures, ci4s, ordered >> 10, len(w.out) >> 10))
    return bytes(w.out)


def main() -> int:
    if len(sys.argv) not in (3, 4):
        sys.exit(__doc__.split('\n\n')[1])
    rom = rd.to_z64(Path(sys.argv[1]).read_bytes())
    data = build(rom, read_order(Path(sys.argv[3])) if len(sys.argv) == 4 else ())
    out = Path(sys.argv[2])
    if not out.exists() or out.read_bytes() != data:
        out.write_bytes(data)
    return 0


if __name__ == '__main__':
    sys.exit(main())
