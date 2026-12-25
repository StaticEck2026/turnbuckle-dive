/* The PS1 program's start (docs/PS1.md, "From power-on to the game"): it sets up the GPU, the CD and the controllers,
 * reads main's data section from the disc to its N64 address, gives the game the free RAM as its heap and calls the
 * game's boot loop, which never returns.
 *
 * The PS1's 2 MiB of RAM, from the bottom (src/psx/psx.ld places the program):
 *   0x80000000  the BIOS's own memory (64 KiB)
 *   0x80010000  the SDK's small heap (malloc: the CD library's directory buffers), then game heap
 *   0x8002BE30  main's data and BSS, at their N64 addresses (the game's variables)
 *   0x8007FCE0  game heap
 *   0x800C5AD0  the overlays' data and BSS, at their N64 addresses
 *   0x800FB000  the program: the game's code, the port's code and the SDK's
 *   _end        game heap
 *   0x801F8000  the stack, down from 0x801FFFF0 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <psxapi.h>
#include <psxcd.h>
#include <psxgpu.h>

#include "psx.h"
#include "gfx_dl.h"

extern uint8_t _end[];
extern uint8_t td_main_lo[], td_main_hi[], td_overlays_lo[], td_overlays_hi[];
extern uint8_t D_800487F0[]; /* the song buffer: no music yet (cmake/patches/source-psx/0008), so it is heap */

#define SDK_HEAP_START ((uint8_t *)0x80010000)
#define SDK_HEAP_SIZE 0x8000u
#define STACK_BOTTOM ((uint8_t *)0x801F8000)

/* 1 when the machine has 8 MiB of RAM (a development console, or an emulator set to emulate one): on a retail PS1 the
 * 2 MiB repeat every 2 MiB, so a word written 2 MiB above another lands on it. */
static volatile uint32_t g_probe;

static int has_8mb(void) {
    volatile uint32_t *above = (volatile uint32_t *)((uint32_t)&g_probe + 0x200000u);
    uint32_t keep;
    int big;

    /* RAM_SIZE: the memory window to 8 MiB. Sony's BIOS leaves it so (0xB88) on every machine, where the 2 MiB of a
     * retail one then repeat; another BIOS may not, and an emulator may give its 8 MiB only when the window says so. */
    *(volatile uint32_t *)0x1F801060u = 0x00000B88u;
    g_probe = 0x12345678u;
    keep = *above;
    *above = 0x9ABCDEF0u;
    big = g_probe == 0x12345678u;
    if (big) {
        *above = keep;
    } else {
        g_probe = 0;
    }
    return big;
}

int main(void) {
    PsxRange heap[5];
    int ranges = 4;
    int big;

    /* The SDK's malloc gets a small region of its own; the startup code gave it all of RAM above the program. */
    InitHeap(SDK_HEAP_START, SDK_HEAP_SIZE);
    printf("Turnbuckle Dive (PS1)\n");
    psx_gfx_init();
    printf("td: the GPU is ready\n");
    /* Something on the screen from the first moment: the game's own first picture is some seconds of loading away,
     * and a black screen for that long looks like a disc that did not start. */
    big = has_8mb();
    if (!big) {
        /* no use loading for half a minute to stop at the first large allocation */
        port_fatal("this build needs 8 MB of RAM. This machine has 2.\n\n"
                   "DuckStation: Settings, Console,\n  Installed RAM: 8MB.\n"
                   "PCSX-Redux: Emulation, Settings, 8MB.\n"
                   "Then start the disc again.");
    }
    psx_gfx_show_message("Turnbuckle Dive", "Loading: starting the disc drive...");
    if (_end > STACK_BOTTOM) {
        port_fatal("the program ends at %p, past the stack's bottom %p", (void *)_end, (void *)STACK_BOTTOM);
    }
    if (CdInit() == 0) {
        port_fatal("the CD drive could not be started");
    }
    psx_pads_init();
    psx_gfx_show_message("Turnbuckle Dive", "Loading: reading the game from the disc...");
    psx_rom_open();
    psx_load_section(0);
    printf("td: main's data is loaded\n");

    heap[0].start = SDK_HEAP_START + SDK_HEAP_SIZE;
    heap[0].end = td_main_lo;
    heap[1].start = td_main_hi;
    heap[1].end = td_overlays_lo;
    heap[2].start = _end;
    heap[2].end = STACK_BOTTOM;
    heap[3].start = D_800487F0;
    heap[3].end = D_800487F0 + 0x8000;
    if (big) {
        /* a development console's other 6 MiB: the game's 2 MiB of N64 heap fit there whole */
        heap[4].start = (uint8_t *)0x80200000;
        /* the top 1.5 MiB is the disc reader's page cache. The heap hands out a range's top first, and the game reads
         * a little past some of its blocks, which on the N64 reads the next one: here that is the cache. */
        heap[4].end = (uint8_t *)0x80680000;
        psx_rom_cache(heap[4].end, 0x807DFF00u - 0x80680000u);
        /* and above it, 128K for a frame's primitives: a match's frame does not fit the renderer's own 48K */
        gfx_dl_arena((void *)0x807DFF00u, 0x20000u);
        ranges = 5;
        printf("td: 8 MiB of RAM\n");
    }
    psx_heap_init(heap, ranges);
    psx_texstore_init();
    printf("td: the game starts\n");
    psx_gfx_show_message("Turnbuckle Dive", "Loading: starting the game (a few seconds)...");

    func_80013108();
    port_fatal("the game's boot loop returned, which the N64's never does");
}
