# The PlayStation port

This is a second target for the same game code: the decompilation's C, built with the PC port's `TARGET_PC` code,
running on a PlayStation (or an emulator of one) from a disc that the player makes from their own ROM. As with the PC
port, this repository contains no ROM data, graphics, models, sounds or music. The disc is built on the player's
machine and must never be shared.

**Status.** The whole game compiles and links for the PS1 (all 1201 game files). The disc boots into the game's own
boot loop. A display-list renderer draws the game's F3DEX2 lists with the PS1's GPU. Sound and saving are not done yet,
and the game has not been played through on hardware or in an emulator. [What is left](#what-is-left) lists what is
missing and what is known to be at risk.

## Building

You need:

- a mipsel GCC: `gcc-mipsel-linux-gnu` on Ubuntu and Debian (any mipsel GCC works; set `TD_PSX_PREFIX`);
- [PSn00bSDK](https://github.com/Lameguy64/PSn00bSDK), built for that compiler and installed. The default location is
  `/opt/psn00bsdk`; set `TD_PSN00BSDK_DIR` to use another. It also provides `mkpsxiso`, which writes the disc. Build it
  with `-DPSN00BSDK_TARGET=mipsel-linux-gnu -DSKIP_EXAMPLES=ON`;
- the decompilation (its `port-groundwork` branch) next to this repository, as for the PC build (`TD_DECOMP_DIR`);
- your ROM: WCW/nWo Revenge (USA), `.z64`. The default is the decompilation's `baserom.z64` (`TD_ROM`);
- Python 3 and CMake 3.25 or newer.

```
cmake --preset psx
cmake --build --preset psx                      # build/psx/tdive.elf
cmake --build --preset psx --target psx_disc    # build/psx/disc/turnbuckle-dive.cue and .bin
```

The `psx` preset configures the root `CMakeLists.txt` with `TD_PSX=ON` and the toolchain file
`psx/toolchain.cmake`. The root then hands over to `psx/CMakeLists.txt`, which does the following:

1. Copies the decompilation's `include/` and `src/` into `build/psx/game-src` with `tools/psx/prepare_source.py`. It
   relaxes the checks that compare a record with its size on a 64-bit PC, then applies `cmake/patches/source-psx`.
2. Compiles every game file in `port/game_files.txt` for the R3000 (soft float, no PIC, `-G0`, `-Os`), with the same
   game flags as the PC build plus `TARGET_PSX`.
3. Compiles compiler-rt's soft-float and 64-bit division builtins. The R3000 has no FPU, and the distributions' mipsel
   libgcc expects one; its `__divdi3` also uses MIPS32's `clz` and `mul`, which the R3000 does not have. The files are
   downloaded at a fixed llvm-project commit and checked against `psx/compiler-rt-builtins.txt`; set
   `TD_COMPILER_RT_DIR` to use a local checkout.
4. Writes `game_vars.ld` (`tools/psx/game_vars_psx.py ld`) and links `tdive.elf` with `src/psx/psx.ld`.

`psx_disc` runs `tools/psx/make_disc.py` (see [The disc](#the-disc)).

### Testing in an emulator

[PCSX-Redux](https://github.com/grumpycoders/pcsx-redux) runs the disc. Without a BIOS image of your own, build the
OpenBIOS that comes with it (`make -C src/mips/openbios PREFIX=mipsel-linux-gnu FORMAT=elf32-tradlittlemips`), then:

```
pcsx-redux -8mb -no-ui -run -bios openbios.bin -iso build/psx/disc/turnbuckle-dive.cue
```

`-8mb` emulates a development console's 8 MiB of RAM, which the game needs for now ([2 MiB and 8 MiB](#2-mib-and-8-mib)).
In DuckStation the setting is Console, "Enable 8MB RAM (Dev Console)". Without a window, PCSX-Redux draws nothing, so
look at the picture in a run with its window.

The port writes its progress to the TTY (the emulator's standard output): `td: the game starts`, each overlay it
loads, and every 60 frames a line with the heap's use, the renderer's counts and the scene pool's use
(`psx_log_status`). A stop (`port_fatal`) prints `Turnbuckle Dive stopped:` and the reason.

## Why `TARGET_PC` works on a PS1

The PC port's game code already does what any machine that is not an N64 needs:

- It reads the ROM's data in little-endian order.
- It gets memory through port functions (the heap, the overlays, the slots).
- It replaces the RSP and RDP with `port_gfx_submit`, and the SDK with stand-ins.

Its records hold real pointers. On the PC those are 8 bytes, so the decompilation carries 64-bit layouts and checks
them. On a 32-bit CPU every record has exactly its N64 size: Wrestler 0x3B0, Nw2MenuEl 0x148, Nw2Menu 0x138, Gfx 8. So
only two kinds of code need changing:

- the checks that name the 64-bit numbers, which `prepare_source.py` keeps on 64-bit machines and skips on 32-bit ones;
- a few *views*, local structs whose padding was written as 64-bit numbers. `0001-views-follow-their-records-on-32-bit`
  rewrites each padding as an `offsetof` expression, so the view follows its record on any machine.

## Memory

The PS1 has 2 MiB of RAM, from 0x80000000. The port keeps the **N64's memory map**: every game variable lives at its
N64 address. The addresses stored inside the ROM's data therefore stay valid as they are.

| Range | What |
| :-- | :-- |
| 0x80000000–0x8000FFFF | The BIOS and the kernel. |
| 0x80010000–0x80017FFF | PSn00bSDK's own heap (32 KiB). |
| 0x80018000–0x8002BE2F | Game heap. |
| 0x8002BE30–0x8007FCDF | main's data and BSS, at their N64 addresses. |
| 0x8007FCE0–0x800C5ACF | Game heap. |
| 0x800C5AD0–0x800FAF9F | The overlays' data and BSS: overlay 1, or overlay 2 over the same range. |
| 0x800FB000–`td_ovl_code` | The program: main's code, the port, PSn00bSDK. |
| `td_ovl_code`–`_end` | The loaded overlay's code (overlay 1's or overlay 2's, about 200 KiB and 300 KiB), then the BSS of the port and the SDK. |
| `_end`–0x801F7FFF | Game heap. |
| 0x801F8000–0x801FFFF0 | The stack. |

The N64 game's three framebuffers (0x80147000, 0x8017F400, 0x801B7800, 230400 bytes each) get no RAM: on the PS1 the
framebuffers are in VRAM. `game_vars.ld` gives them the addresses 0x80E00000, 0x80E40000 and 0x80E80000, which name
them and nothing else. The only CPU write to them is `func_80003098`'s clear. Patch
`0002-framebuffer-clear-goes-to-vram` sends it to `psx_clear_framebuffers`, which fills VRAM instead.

The two overlays' code is linked at the same address (`OVERLAY` in `src/psx/psx.ld`, with `NOCROSSREFS`: neither
may call the other). Its bytes are not in the PS-EXE: `make_disc.py` writes them to `OVL1.BIN` and `OVL2.BIN`, and
`port_overlay_load` reads the one the game asks for over the other, with its data.

The heap is the port's tightest resource: about 700 KiB in three ranges, where the N64 had 2 MiB. The heap is
first-fit, address-ordered and coalescing (`src/psx/platform.c`). The developer overlay shows its use and its peak.
What the port does to save memory:

| Where | N64 | PS1 | Saves |
| :-- | :-- | :-- | :-- |
| The overlays' code | both in RAM | one at a time, from the disc | about 200 KiB |
| The render-list records (`func_80001260`, patch 0003) | four | one: the port draws a list when it is submitted | 48 KiB |
| The RSP's stack, yield and output buffers (patch 0003) | 0x400, 0xC00, 0x10008 bytes | 16 bytes each: no RSP | 69 KiB |
| The scene's scratch pool (patch 0004) | 0x200 blocks of 0xB8 bytes | `PSX_SCENE_BLOCKS`, 0x200 for now (a smaller pool stops the game with a message when a frame needs more) | |
| The renderer's primitive arena | — | one of 48 KiB: a frame waits for the GPU to finish the last | |
| Textures' texels (patch 0005) | in the heap | in SPU RAM, at their own size | about 300 KiB at boot |
| The animations' metadata table (patch 0006) | in the heap | in SPU RAM | 141 KiB |
| The resources' offset and size tables (patch 0007) | in the heap | in SPU RAM | 60 KiB |
| The song buffer `D_800487F0` (patch 0008) | 32 KiB of BSS | heap: no music player yet, so no song is loaded | 32 KiB |

### 2 MiB and 8 MiB

At boot the game builds a front-end scene that, measured in the emulator, takes about 790 KiB of heap at its peak
with SPU RAM full (about 507 KiB of stored data). A retail PS1 leaves the port about 737 KiB of heap, so there the
game stops with `allocateHeap: no memory` before its first frame. A development console has 8 MiB of RAM, and
DuckStation and PCSX-Redux can emulate one. `main` tests for the extra RAM at boot (on a retail console the 2 MiB
repeat, so a word written 2 MiB higher lands on the first), and gives the extra 6 MiB to the heap when it is there.
The same disc then runs: the boot reaches overlay 1 and draws frames.

### Textures in sound RAM

The PS1's SPU has 512 KiB of RAM of its own, which nothing uses while the port plays no sound (`Mus*` are stubs).
`src/psx/texstore.c` keeps there the data the game loads and then only reads, so that the heap does not have to:

- **Texels.** A CI texture resource is an 8-byte header, which the game's code reads, then texels, which only the
  RDP reads. Patch 0005 makes the three loaders (`func_80004E08`, and the shared texture caches of `func_80007020` and
  `func_800074A4`) hand each resource to `psx_tex_stash`. That moves the texels to SPU RAM and gives the game a
  16-byte stub instead: the header, a magic word and the texels' new address, `0x80800000` plus their place in SPU
  RAM. The game's display lists still point the RDP at `stub + 8`. The renderer sees the stub there at `G_SETTIMG`
  and uses the stored address instead. When it converts a texture into VRAM it reads the texels back by DMA
  (`psx_tex_read`), and it tells stored textures apart by a generation number rather than by hashing their texels
  every frame. The stubs come from a pool of their own: taken from the heap next to the 2 KiB blocks the resources
  are loaded into, they split it into pieces too small to use. `func_80006E7C`, which mirrors a texture in place, edits a
  copy (`psx_tex_edit_begin` and `psx_tex_edit_end`).
- **The animations' metadata table** (resource 0x20F: 4017 records of 36 bytes). Patch 0006 stores it with
  `psx_blob_stash`. Its three readers (`func_800085E4`, `decodeAnimationMetadata`, `func_8000AD00`) copy the bytes
  they need with `psx_blob_read`, through a cache of 64-byte lines.

`releaseHeapBlock` frees either as it frees a heap block. When SPU RAM is full, the data stays in the heap. Sound will
need some of this RAM back. A CPU access to an address from `0x80800000` up is a bus error, so a game function that
reads stored data, and that the patches miss, stops the game rather than reading the wrong bytes.

## The game's variables

`tools/psx/game_vars_psx.py` reads the decompilation's map, `port/game_vars.tsv`, and has two commands.

- `ld` writes the linker script:
  - every `block`, `own`, `data` and `gfx` variable at its N64 address;
  - each `alias` and `function` row as the new name of the old one;
  - an `EXTERN` for each function that only a table reaches, so `--gc-sections` keeps it;
  - the section bounds (`td_main_lo`, `td_overlays_hi`, ...).
- `images` writes MAIN.DAT, OVL1.DAT and OVL2.DAT: the data sections of main and each overlay, as the PS1 loads them.
  - Every 2-, 4- and 8-byte value is swapped by the same patterns as on PC.
  - Every function address in a table becomes the PS1 function's address, from the linked program's symbols.
  - The ROM's display lists get their words swapped, and their addresses (VTX, DL, SETTIMG, MOVEMEM) are made KSEG0
    addresses.
  - A value that an address table already converted is not swapped again.

Loading an overlay (`port_overlay_load`) is one read from the disc into its N64 range, then the BSS cleared.

## The disc

`tools/psx/make_disc.py --rom ROM --elf tdive.elf --map game_vars.tsv --out DIR`:

1. Checks the ROM's SHA-1 (only WCW/nWo Revenge USA is supported).
2. Writes the data images with `game_vars_psx.py images`.
3. Turns the ELF into a PS-EXE (`TDIVE.EXE`), using its own converter.
4. Writes the overlays' code as `OVL1.BIN` and `OVL2.BIN`, padded to whole sectors.
5. Writes `SYSTEM.CNF` and copies the ROM as `ROM.BIN`.
6. Runs `mkpsxiso`.

The game reads its resources from `ROM.BIN` at the ROM's own offsets (`port_rom_read`). Reads of whole sectors go
straight to the game's buffer. The rest come through two read-ahead windows of four sectors each, because the game
mostly reads on from where it stopped, and a seek costs as much as reading several sectors.
So the loader, the archive and the resource conversion (`src/res_convert.c`, shared with the PC port) work as they do
on PC.

## From power-on to the game

`src/psx/main.c`:

1. Starts PSn00bSDK's heap, the GPU (`psx_gfx_init`), the CD and the pads.
2. Opens `ROM.BIN` and loads main's data image.
3. Gives the game its heap ranges.
4. Calls `func_80013108`, the game's boot loop. From there the game runs as on PC: the port's `port_present`
   (`src/psx/sdk.c`) runs `port_render_frame` (game code) once a frame, and each graphics task's list comes back
   through `port_gfx_submit`.

`port_fatal` prints its message on the TTY and on the screen, then stops.

The N64 pad maps onto a DualShock as follows:

| N64 | PlayStation |
| :-- | :-- |
| A, B | Cross, Square |
| C-up, C-down | Triangle, Circle |
| C-left, C-right | L1, R1 |
| L, R, Z | L2, R2, Select |
| Start | Start |
| D-pad | D-pad and left stick |
| Analog stick | Right stick |

## Drawing

`src/psx/gfx_dl.c` runs the game's F3DEX2 lists on the CPU and draws them with the GPU.

- **Geometry.**
  - Matrices are the N64's 16.16 fixed point, multiplied in integers.
  - Vertices are lit as F3DEX2 lights them: each light's direction is turned into the model's space once per
    matrix.
  - Triangles are clipped in clip space against the near plane and a guard band twice the viewport's size. Every
    primitive therefore fits the GPU's coordinate limits.
- **Depth.** The PS1 has no depth buffer.
  - Z-tested primitives are sorted into 2048 buckets on a logarithmic scale of w, and drawn far to near.
  - A primitive without the depth test ends the current pass and is drawn in the list's order, as on the N64.
  - Decals and translucent surfaces move slightly nearer, so they draw over the surfaces they sit on.
- **Colour.**
  - The combiner's formula, (A − B) × C + D in one or two cycles, is evaluated as a polynomial in the texel and the
    shade. The result is the PS1's texel × colour, or a plain colour.
  - Blending by alpha becomes the PS1's half-and-half semi-transparency.
- **Textures.**
  - TMEM is not emulated byte for byte. Each LOADBLOCK, LOADTILE and LOADTLUT is remembered (where in RAM, where in
    TMEM), and a tile is read straight from RAM, with LOADBLOCK's odd-row interleave undone.
  - CI4 and CI8 stay 4- and 8-bit with a palette. I and IA become 4- or 8-bit with fixed grey palettes. RGBA16, IA16
    and RGBA32 become 15-bit.
  - Converted textures are kept in VRAM at x 512–1023 and found again by address, layout and a hash of their bytes,
    checked once a frame. When VRAM is full, the cache starts again.
  - Uploads go into the frame's GPU list as GP0 0xA0 packets, so they always reach VRAM before the primitives that
    use them.
  - Repeating textures use the GPU's texture window.
- **Frames.**
  - Two 512×240 framebuffers in VRAM, with the N64's 480 columns in the middle.
  - Two 96 KiB primitive arenas: one is drawn while the next frame is built in the other.
  - The developer overlay shows the frame, the overlay, the heap and the renderer's counts.

## What is left

- **Testing.** Run the disc in an emulator, then on hardware, and fix what breaks. In particular:
  - the backface cull's sign;
  - the combiner's approximations;
  - fill rectangles on the depth buffer, which the renderer skips because the colour image is not a framebuffer.
- **Memory.** The largest heap users left at boot:
  - the four animation streams' buffers (4 × 0x6200 bytes);
  - overlay 1's 0x2000-command display list (64 KiB);
  - the menus' pictures (`func_8000670C`);
  - the resources' size tables (2 × 30 KiB).
  A match loads more textures than SPU RAM holds; those then stay in the heap. To run on a retail PS1 the front end
  needs about 60 KiB more; a match will need much more.
- **Speed.**
  - Soft-float arithmetic is slow, and the game does much of it in double precision.
  - The vertex transform could use the GTE.
- **Sound.** `Mus*` are silent stubs. The N64 sequences and samples would need a player on the SPU.
- **Saving.** The cartridge's SRAM is RAM only. A memory-card backend is still to do.
- **Streaming.** Animations stream from `ROM.BIN` through the read-ahead windows, and CD seeks are much slower than
  cartridge reads.
