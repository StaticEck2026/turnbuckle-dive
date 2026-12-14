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

extern uint8_t _end[];
extern uint8_t td_main_lo[], td_main_hi[], td_overlays_lo[], td_overlays_hi[];

#define SDK_HEAP_START ((uint8_t *)0x80010000)
#define SDK_HEAP_SIZE 0x8000u
#define STACK_BOTTOM ((uint8_t *)0x801F8000)

int main(void) {
    PsxRange heap[3];

    /* The SDK's malloc gets a small region of its own; the startup code gave it all of RAM above the program. */
    InitHeap(SDK_HEAP_START, SDK_HEAP_SIZE);
    printf("Turnbuckle Dive (PS1)\n");
    psx_gfx_init();
    printf("td: the GPU is ready\n");
    if (_end > STACK_BOTTOM) {
        port_fatal("the program ends at %p, past the stack's bottom %p", (void *)_end, (void *)STACK_BOTTOM);
    }
    if (CdInit() == 0) {
        port_fatal("the CD drive could not be started");
    }
    psx_pads_init();
    psx_rom_open();
    psx_load_section(0);
    printf("td: main's data is loaded\n");

    heap[0].start = SDK_HEAP_START + SDK_HEAP_SIZE;
    heap[0].end = td_main_lo;
    heap[1].start = td_main_hi;
    heap[1].end = td_overlays_lo;
    heap[2].start = _end;
    heap[2].end = STACK_BOTTOM;
    psx_heap_init(heap, 3);
    psx_texstore_init();
    printf("td: the game starts\n");

    func_80013108();
    port_fatal("the game's boot loop returned, which the N64's never does");
}
