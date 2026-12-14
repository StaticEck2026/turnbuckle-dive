#!/usr/bin/env python3
"""game_vars_psx.py: the game's variables on the PlayStation, from the decompilation's port/game_vars.tsv.

The PC port gives every variable that holds an address storage of its own, because its pointers are 8 bytes. The
PlayStation's are 4 bytes, as on the N64, so every record the game's C declares has exactly its N64 layout there
(docs/PS1.md, "The game's variables"). The PS1 port therefore keeps the N64's memory map: every game variable lives at
its N64 address, which the PS1's 2 MiB of RAM holds (the highest, the end of overlay 2's BSS, is 0x800FAFA0). The
addresses inside the ROM's data then stay valid as they are, and the ROM's data sections only need two changes before
the PS1 can use them:

- every 2-, 4- and 8-byte value turned into the PS1's byte order (little-endian), by the same swap patterns as on PC;
- every function address that an address table holds turned into the PS1 function's address, which the link decides.

Both are done when the disc is built, on the player's machine, so loading an overlay is one read from the disc.

Two commands:

    game_vars_psx.py ld MAP OUT.ld
        Writes the linker script that places every game variable at its N64 address (NAME = 0x8002EEB0;), the
        functions' old names (OLD = NEW;), and the variables the port provides (PORT below).

    game_vars_psx.py images MAP ROM SYMBOLS OUTDIR
        Writes MAIN.DAT, OVL1.DAT and OVL2.DAT into OUTDIR: the data section of main and of each overlay, as the PS1
        loads it (SECTIONS). SYMBOLS is the output of `nm` on the linked program, for the functions' addresses. The
        files hold the game's data, so they are written only on the player's machine, from their ROM, and never go
        into the repository.
"""
from __future__ import annotations

import struct
import sys
from pathlib import Path

# The N64 sections: first address, end, ROM offset of the first byte (None: zeroed), overlay (0: main). The same values
# as the decompilation's tools/port_data.py and the PC port's tools/game_vars.py.
SECTIONS = {
    "main.data": (0x8002BE30, 0x8003BAD0, 0x2CA30, 0),
    "main.bss": (0x8003BAD0, 0x8007FCE0, None, 0),
    "ovl1.data": (0x800C5AD0, 0x800D6D30, 0x72240, 1),
    "ovl1.bss": (0x800D6D30, 0x800EA350, None, 1),
    "ovl2.data": (0x800E2B10, 0x800E77B0, 0xD5FB0, 2),
    "ovl2.bss": (0x800E77B0, 0x800FAFA0, None, 2),
}
IMAGE_OF = {"main.data": "MAIN.DAT", "ovl1.data": "OVL1.DAT", "ovl2.data": "OVL2.DAT"}

# The variables the port provides. osTvType and rspbootTextStart are ordinary C variables of src/psx/platform.c, which
# defines them. The three framebuffers have no memory on the PS1: the picture is drawn into the GPU's own memory, and
# the game's CPU code never writes them once func_80003098's clear is left out on the PS1
# (cmake/patches/source-psx). Their addresses are only names that the renderer knows (src/psx/gfx.c: a texture inside
# one is read from the GPU's memory). They lie outside the PS1's RAM and its mirrors, so a stray read or write stops
# with a bus error instead of changing a variable.
FRAMEBUFFERS = {"D_80147000": 0x80E00000, "D_8017F400": 0x80E40000, "D_801B7800": 0x80E80000}
PORT_IN_C = {"osTvType", "rspbootTextStart"}


def read_map(path: Path):
    rows = []
    for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        if not line or line.startswith("#"):
            continue
        f = line.split("\t")
        if len(f) != 6:
            sys.exit(f"{path}:{number}: expected 6 columns, found {len(f)}")
        rows.append((f[0], int(f[1], 16), f[2], f[3], f[4], f[5]))
    return rows


def write_if_changed(path: Path, data: bytes):
    if not path.exists() or path.read_bytes() != data:
        path.write_bytes(data)


# ---- ld ----------------------------------------------------------------------------------------------------------------

def cmd_ld(map_path: Path, out: Path) -> int:
    rows = read_map(map_path)
    lines = ["/* Written by turnbuckle-dive's tools/psx/game_vars_psx.py from the decompilation's port/game_vars.tsv; do",
             " * not edit. Every game variable at its N64 address (docs/PS1.md, \"The game's variables\"). */"]
    placed: dict[str, int] = {}
    for name, addr, sec, storage, size, _swap in rows:
        if storage in ("block", "own", "data", "gfx"):
            if name in placed:
                if placed[name] != addr:
                    sys.exit(f"{map_path}: {name} has two addresses, {placed[name]:#x} and {addr:#x}")
                continue
            placed[name] = addr
            lines.append(f"{name} = {addr:#010x};")
        elif storage == "gfxentry":
            sys.exit(f"{map_path}: {name}: entries inside a display list are not supported yet on the PS1")
        elif storage == "alias":
            lines.append(f"{name} = {size};")
        elif storage == "function":
            lines.append(f"{name} = {size};")
        elif storage == "port":
            if name in FRAMEBUFFERS:
                lines.append(f"{name} = {FRAMEBUFFERS[name]:#010x};")
            elif name not in PORT_IN_C:
                sys.exit(f"{map_path}: {name} is provided by the port, but game_vars_psx.py does not know it")
        elif storage == "entry":
            # A function only an address table names: the table is filled when the disc is built, so nothing in the
            # program refers to it, and the link's garbage collection would drop it.
            lines.append(f"EXTERN({size});")
        else:
            sys.exit(f"{map_path}: {name}: unknown storage {storage}")
    lines.append("")
    # The game's sections, which the program's own sections must not overlap (src/psx/psx.ld checks it).
    lo = min(v[0] for v in SECTIONS.values() if v[3] == 0)
    hi = max(v[1] for v in SECTIONS.values() if v[3] == 0)
    lines.append(f"td_main_lo = {lo:#010x};")
    lines.append(f"td_main_hi = {hi:#010x};")
    lo = min(v[0] for v in SECTIONS.values() if v[3] != 0)
    hi = max(v[1] for v in SECTIONS.values() if v[3] != 0)
    lines.append(f"td_overlays_lo = {lo:#010x};")
    lines.append(f"td_overlays_hi = {hi:#010x};")
    write_if_changed(out, ("\n".join(lines) + "\n").encode())
    return 0


# ---- images ------------------------------------------------------------------------------------------------------------

class Image:
    """One data section's bytes, as the PS1 loads them."""

    def __init__(self, name, lo, hi, rom_off, rom):
        self.name, self.lo, self.hi = name, lo, hi
        self.raw = rom[rom_off:rom_off + (hi - lo)]  # the N64's bytes, big-endian, as the ROM holds them
        self.out = bytearray(self.raw)
        self.done = bytearray(hi - lo)  # 1 where a byte has been converted, to find two conversions of one byte

    def mark(self, off, n, what):
        if off < 0 or off + n > len(self.out):
            sys.exit(f"game_vars_psx.py: {what} lies outside {self.name}")
        if any(self.done[off:off + n]):
            sys.exit(f"game_vars_psx.py: {what} converts bytes of {self.name} at {self.lo + off:#x} a second time")
        self.done[off:off + n] = b"\1" * n

    def swap(self, off, w, what):
        self.mark(off, w, what)
        self.out[off:off + w] = self.raw[off:off + w][::-1]

    def swap_view(self, off, w, what):
        """A block or data variable's value. On the PS1 a block variable can lie on the same bytes as an address table
        (D_8003A4FC, the 16-bit values of the table D_8003A4F8), which the PC keeps apart: the table, converted first,
        decides those bytes, and the view's own swap skips them. Returns 1 when it skipped."""
        done = self.done[off:off + w]
        if all(done):
            return 1
        if any(done):
            sys.exit(f"game_vars_psx.py: {what}: a {w}-byte value at {self.lo + off:#x} is only partly converted")
        self.swap(off, w, what)
        return 0

    def word(self, off):
        return struct.unpack_from(">I", self.raw, off)[0]

    def put_word(self, off, value, what):
        self.mark(off, 4, what)
        struct.pack_into("<I", self.out, off, value)


def apply_swap(img: Image, addr: int, extent: int, swap: str, name: str):
    """A block or data row's swap pattern P:o.w,o.w (hex): a w-byte value at each offset o, again every P bytes, as long
    as it fits in the variable."""
    period, _, pattern = swap.partition(":")
    items = [(int(o, 16), int(w)) for o, w in (x.split(".") for x in filter(None, pattern.split(",")))]
    if not items:
        return
    base = addr - img.lo
    period = int(period, 16)
    skipped = 0
    for start in range(0, extent, period):
        for o, w in items:
            if start + o + w <= extent:
                skipped += img.swap_view(base + start + o, w, name)
    return skipped


def cmd_images(map_path: Path, rom_path: Path, symbols: Path, outdir: Path) -> int:
    rows = read_map(map_path)
    rom = rom_path.read_bytes()
    funcs = {}
    for line in symbols.read_text().splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[1] in "Tt":
            funcs[parts[2]] = int(parts[0], 16)
    entries = {addr: size for name, addr, sec, storage, size, swap in rows if storage == "entry"}
    images = {s: Image(s, *SECTIONS[s][:3], rom) for s in IMAGE_OF}
    port_addr = {n: a for n, a, s, st, _sz, _sw in rows if st == "port"}
    fb_of = {port_addr[n]: v for n, v in FRAMEBUFFERS.items() if n in port_addr}

    def in_sections(a, ovl):
        return any((o == 0 or o == ovl) and lo <= a < hi for lo, hi, _r, o in SECTIONS.values())

    def address(a, ovl, what):
        """An N64 address the ROM holds, on the PS1: the same address, or a framebuffer's name."""
        if a == 0:
            return 0
        if a in fb_of:
            return fb_of[a]
        if not in_sections(a, ovl):
            sys.exit(f"game_vars_psx.py: {what}: {a:#010x} names nothing of overlay {ovl}")
        return a

    def function(a, what):
        if a == 0:
            return 0
        if a not in entries:
            sys.exit(f"game_vars_psx.py: {what}: {a:#010x} is not a function of the map's entries")
        name = entries[a]
        if name not in funcs:
            sys.exit(f"game_vars_psx.py: {what}: the program has no function {name}")
        return funcs[name]

    # Address tables and display lists first; then the block and data variables, which skip bytes a table has
    # converted (Image.swap_view).
    for name, addr, sec, storage, size, swap in rows:
        if sec not in images:
            continue
        img = images[sec]
        ovl = SECTIONS[sec][3]
        if storage == "own":
            # On the PC an own variable starts as zeros and, if it is an address table, is built from the ROM. On the
            # PS1 its layout is the N64's, so it is converted in place: each field of each element by its kind.
            if swap == "-":
                off = addr - img.lo
                n = int(size, 16)
                img.mark(off, n, name)
                img.out[off:off + n] = bytes(n)
                continue
            count, n64size, _pcsize, spec = swap.split(":")
            count, n64size = int(count, 16), int(n64size, 16)
            fields = [(int(o4, 16), kind) for o4, _o8, kind in (x.split(".") for x in spec.split(","))]
            for k in range(count):
                for o, kind in fields:
                    off = addr - img.lo + k * n64size + o
                    what = f"{name}[{k}]+{o:#x}"
                    if kind == "p":
                        img.put_word(off, address(img.word(off), ovl, what), what)
                    elif kind == "k":
                        w = img.word(off)
                        if (w & 0x80000000) and w != 0xFFFFFFFF:
                            w = address(w, ovl, what)
                        img.put_word(off, w, what)
                    elif kind == "f":
                        img.put_word(off, function(img.word(off), what), what)
                    elif kind == "z":
                        img.put_word(off, 0, what)
                    else:
                        img.swap(off, int(kind), what)
        elif storage == "gfx":
            # A display list of the ROM's data, in place: each command's two words in the PS1's order, and an address
            # (physical, as the N64 writes it) as the KSEG0 address the PS1's renderer reads.
            off = addr - img.lo
            for k in range(int(swap, 16)):
                w0, w1 = img.word(off + 8 * k), img.word(off + 8 * k + 4)
                if (w0 >> 24) in (0x01, 0xDE, 0xFD, 0xDC):
                    w1 = address(w1 | 0x80000000, ovl, f"{name} command {k}")
                img.put_word(off + 8 * k, w0, name)
                img.put_word(off + 8 * k + 4, w1, name)
    shared = 0
    for name, addr, sec, storage, size, swap in rows:
        if sec in images and storage in ("block", "data") and swap not in ("-", "1:"):
            shared += apply_swap(images[sec], addr, int(size, 16), swap, name) or 0
    if shared:
        print(f"game_vars_psx.py: {shared} values of block variables lie on address tables, which converted them")
    outdir.mkdir(parents=True, exist_ok=True)
    for sec, fname in IMAGE_OF.items():
        write_if_changed(outdir / fname, bytes(images[sec].out))
    print(f"game_vars_psx.py: wrote {', '.join(IMAGE_OF.values())} into {outdir}")
    return 0


def main() -> int:
    if len(sys.argv) == 4 and sys.argv[1] == "ld":
        return cmd_ld(Path(sys.argv[2]), Path(sys.argv[3]))
    if len(sys.argv) == 6 and sys.argv[1] == "images":
        return cmd_images(Path(sys.argv[2]), Path(sys.argv[3]), Path(sys.argv[4]), Path(sys.argv[5]))
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main())
