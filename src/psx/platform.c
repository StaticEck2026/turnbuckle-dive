/* The PS1 port's answers to the game's port functions (the decompilation's include/port.h): stopping with a message,
 * memory, the cartridge (from the disc), the resources, the overlays, and the port's settings. docs/PS1.md explains the
 * whole PS1 build; src/psx/sdk.c has the N64 system library's stand-ins and src/psx/gfx.c the drawing.
 *
 * The PS1 keeps the N64's memory map (tools/psx/game_vars_psx.py): every game variable is at its N64 address, so a
 * pointer the game stores in a 4-byte field is the pointer itself, as on the N64, and port.h's handles need no table. */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <psxapi.h>
#include <psxcd.h>
#include <psxgpu.h>

#include "psx.h"

/* ---- Stopping with a message ----
 * The message goes to the TTY (an emulator's log) and onto the screen, and the program stops there. */
_Noreturn void port_fatal(const char *fmt, ...) {
    static char message[256];
    va_list args;

    va_start(args, fmt);
    vsnprintf(message, sizeof(message), fmt, args);
    va_end(args);
    printf("Turnbuckle Dive stopped: %s\n", message);
    {
        /* where from, for the map file: the caller, and what on the stack looks like a return address */
        const uint32_t *sp = (const uint32_t *)__builtin_frame_address(0);
        int i, shown = 0;

        printf("td: stopped from %p; stack:", __builtin_return_address(0));
        for (i = 0; i < 512 && shown < 12 && (uintptr_t)(sp + i) < 0x801FFFF0u; i++) {
            if (sp[i] >= 0x80010000u && sp[i] < 0x80200000u && (sp[i] & 3) == 0) {
                printf(" %08X", (unsigned)sp[i]);
                shown++;
            }
        }
        printf("\n");
    }
    psx_gfx_show_message("Turnbuckle Dive stopped", message);
    for (;;) {
    }
}

/* ---- The N64 boot state the game reads (the PC port's tools/game_vars.py, PORT) ----
 * osTvType: 1, NTSC, the only region of the supported ROM. rspbootTextStart: the RSP's boot code, whose address the
 * game only puts into its graphics tasks. */
int32_t osTvType = 1;
uint8_t rspbootTextStart[0xD0];

/* ---- Handles ----
 * port.h's PTR_TO_SLOT and SLOT_TO_PTR: on the PS1 a pointer is 32 bits, as on the N64, so the handle is the address
 * itself, which is what the N64's macros give. */
uint32_t port_ptr_to_slot(void *p) {
    return (uint32_t)p;
}

void *port_slot_to_ptr(uint32_t slot) {
    return (void *)slot;
}

/* ---- The game's heap ----
 * The N64 gives the game 2 MiB of heap at 0x801F0000 (allocateHeap); the PS1 has 2 MiB of RAM in all. The game's
 * heap here is every range of RAM that neither the game's sections (at their N64 addresses), the program, its stack
 * nor the SDK's own small heap use (psx_heap_init, from main.c). It is a first-fit list of free blocks, each with an
 * 8-byte header {size, magic}; freed blocks are merged with free neighbours. Blocks are 16-byte units and are handed
 * out zeroed, as port.h asks. The highest use is kept, for the memory line of the developer overlay. */
typedef struct Block {
    uint32_t size;  /* bytes, header included; bit 0 set while the block is in use */
    uint32_t magic; /* HEAP_MAGIC: a check against a bad free */
    struct Block *next_free;
} Block;
#define HEAP_MAGIC 0x54444850u /* "TDHP" */
#define HEADER 16u             /* a block's header, rounded up to the game's 16-byte units */

static Block *g_free;
static uint32_t g_heap_total, g_heap_used, g_heap_peak;

static void heap_add(void *start, void *end) {
    uintptr_t lo = ((uintptr_t)start + 15) & ~(uintptr_t)15;
    uintptr_t hi = (uintptr_t)end & ~(uintptr_t)15;
    Block *b;
    Block **at;

    if (hi <= lo + 64) {
        return;
    }
    b = (Block *)lo;
    b->size = (uint32_t)(hi - lo);
    b->magic = HEAP_MAGIC;
    /* keep the free list in address order, so neighbours can be merged */
    for (at = &g_free; *at != NULL && *at < b; at = &(*at)->next_free) {
    }
    b->next_free = *at;
    *at = b;
    g_heap_total += b->size;
}

void psx_heap_init(const PsxRange *ranges, int count) {
    int i;

    for (i = 0; i < count; i++) {
        heap_add(ranges[i].start, ranges[i].end);
    }
}

void *port_heap_alloc(uint32_t bytes) {
    uint32_t need = ((bytes + 15) & ~15u) + HEADER;
    Block **at;

    if (bytes == 0) {
        need = HEADER + 16;
    }
    for (at = &g_free; *at != NULL; at = &(*at)->next_free) {
        Block *b = *at;

        if (b->size >= need) {
            if (b->size - need >= HEADER + 64) {
                /* split: the front stays free, the back is handed out */
                Block *taken = (Block *)((uint8_t *)b + b->size - need);

                b->size -= need;
                taken->size = need;
                b = taken;
            } else {
                *at = b->next_free;
            }
            b->magic = HEAP_MAGIC;
            g_heap_used += b->size;
            if (g_heap_used > g_heap_peak) {
                g_heap_peak = g_heap_used;
            }
            b->size |= 1;
            memset((uint8_t *)b + HEADER, 0, (b->size & ~1u) - HEADER);
            return (uint8_t *)b + HEADER;
        }
    }
    port_fatal("allocateHeap: no memory for 0x%X bytes (heap 0x%X, in use 0x%X)", (unsigned)bytes,
               (unsigned)g_heap_total, (unsigned)g_heap_used);
}

void port_heap_free(void *p) {
    Block *b = (Block *)((uint8_t *)p - HEADER);
    Block **at;
    Block *prev = NULL;

    if (p == NULL) {
        return;
    }
    if (psx_tex_is_stored((uint32_t)p)) {
        psx_tex_drop(p); /* data in SPU RAM (psx_blob_stash) */
        return;
    }
    if (psx_tex_freeing(p)) {
        return; /* a texture's stub, which gave its texels' place in SPU RAM back */
    }
    if (b->magic != HEAP_MAGIC || !(b->size & 1)) {
        port_fatal("releaseHeapBlock: %p is not a block in use", p);
    }
    b->size &= ~1u;
    g_heap_used -= b->size;
    for (at = &g_free; *at != NULL && *at < b; at = &(*at)->next_free) {
        prev = *at;
    }
    b->next_free = *at;
    *at = b;
    /* merge with the next block, then with the previous one, when they touch */
    if (b->next_free != NULL && (uint8_t *)b + b->size == (uint8_t *)b->next_free) {
        b->size += b->next_free->size;
        b->next_free = b->next_free->next_free;
    }
    if (prev != NULL && (uint8_t *)prev + prev->size == (uint8_t *)b) {
        prev->size += b->size;
        prev->next_free = b->next_free;
    }
}

void psx_heap_stats(uint32_t *total, uint32_t *used, uint32_t *peak) {
    *total = g_heap_total;
    *used = g_heap_used;
    *peak = g_heap_peak;
}

/* ---- The game's data, from the disc ----
 * The disc holds the game's data as ASSETS.BIN (tools/psx/make_assets.py): every resource as the game wants it in RAM,
 * already unpacked and in the PS1's byte order; the ranges of the ROM that the game still reads as they are (its
 * unpacked resources, among them the animations it streams, and what follows the resources); and the CI textures with
 * their texels in the PS1's order. asset_read reads any bytes of the file: the sectors it covers whole go straight to
 * dst when dst is 4-byte aligned; the first and last, when partly covered, come through two read-ahead windows of
 * sectors, which also serve the many small reads the game makes of the same places (the animation streams). The
 * index's entries come through a sector of their own. */
#define SECTOR 2048u
#define WINDOWS 4
#define WINDOW_SECTORS 4
#define MAX_EXTENTS 64
#define ENTRY_WORDS 8

static int g_rom_lba;
static uint32_t g_rom_size;
/* Each window holds WINDOW_SECTORS consecutive sectors of the file. A miss reads the next WINDOW_SECTORS from the
 * sector asked for in one CdRead: a seek costs as much as reading several sectors, and the game mostly reads on. */
static struct {
    int32_t first; /* the file's first sector it holds, or -1 */
    uint32_t count;
    uint32_t used; /* for replacing the least recently used */
    uint32_t data[WINDOW_SECTORS * SECTOR / 4];
} g_win[WINDOWS];
static uint32_t g_win_clock;

static struct {
    uint32_t rom_start, rom_end, file_off;
} g_extent[MAX_EXTENTS];
static uint32_t g_extents;
static uint32_t g_res_count, g_index_off;
static uint32_t g_entry[ENTRY_WORDS];

/* Waits for the drive to finish its last command. A read ends with a CdlPause that PSn00bSDK sends from its interrupt
 * handler, and CdReadSync waits for that only as long as a counted loop lasts, which is less than a pause can take.
 * A command sent while the pause's interrupt is still to come is then cut in two by it: the handler empties the
 * parameter buffer under the command, the drive answers "wrong number of parameters", and the SDK's state and the
 * drive's no longer agree. So nothing is sent until the pause is over; the wait is by the retrace counter. */
static uint32_t g_cd_reads; /* for the status line */

static void cd_idle(void) {
    int until = VSync(-1) + 300;

    while (CdSync(1, NULL) == CdlNoIntr && VSync(-1) < until) {
    }
}

/* Waits for a CdRead to end; 1 when it read everything. CdReadSync(0) ends with that counted loop, which runs out
 * before the pause is over on a machine whose CPU is faster than its drive (an emulator's overclock), and it then
 * says the read failed although every sector came. So the read is polled, and the pause waited for by the clock. */
static int cd_read_wait(void) {
    int left;

    while ((left = CdReadSync(1, NULL)) > 0) {
    }
    cd_idle();
    return left == 0;
}

static void cd_read(uint32_t sector, uint32_t count, void *dst) {
    CdlLOC loc;
    int tries;
    int why[3] = {0, 0, 0}; /* the tries that failed at the seek's position, at the read's start, in the read */

    g_cd_reads++;
    for (tries = 0; tries < 8; tries++) {
        cd_idle();
        CdIntToPos(g_rom_lba + (int)sector, &loc);
        if (!CdControl(CdlSetloc, &loc, NULL)) {
            why[0]++;
            continue;
        }
        if (!CdRead((int)count, (uint32_t *)dst, CdlModeSpeed)) {
            why[1]++;
            continue;
        }
        if (cd_read_wait()) {
            return;
        }
        why[2]++;
    }
    port_fatal("the disc could not be read at sector %u of ASSETS.BIN (%d %d %d)", (unsigned)sector, why[0], why[1],
               why[2]);
}

static const uint8_t *cached_sector(uint32_t sector) {
    uint32_t last = (g_rom_size + SECTOR - 1) / SECTOR;
    int i, oldest = 0;

    for (i = 0; i < WINDOWS; i++) {
        if (g_win[i].first >= 0 && sector - (uint32_t)g_win[i].first < g_win[i].count) {
            g_win[i].used = ++g_win_clock;
            return (const uint8_t *)g_win[i].data + (sector - (uint32_t)g_win[i].first) * SECTOR;
        }
        if (g_win[i].used < g_win[oldest].used) {
            oldest = i;
        }
    }
    g_win[oldest].count = last - sector < WINDOW_SECTORS ? last - sector : WINDOW_SECTORS;
    cd_read(sector, g_win[oldest].count, g_win[oldest].data);
    g_win[oldest].first = (int32_t)sector;
    g_win[oldest].used = ++g_win_clock;
    return (const uint8_t *)g_win[oldest].data;
}

/* ---- The page cache of a machine with 8 MiB ----
 * The game reads its cartridge as if it were memory: a menu plays a flip-book by loading a picture, drawing it and
 * giving it back, every frame, and an animation is read a few bytes at a time from wherever its frame is. A cartridge
 * answers at once; a CD seeks, a tenth of a second or more each time, and the four windows above hold too little to
 * spare many. With 8 MiB there is room for more: psx_rom_cache gives the reader a range of RAM, which it cuts into
 * pages of PAGE_SECTORS sectors, at whole multiples of that in the file, and every read then goes through them. The
 * pages a read lacks, up to RUN_PAGES in a row, come from the disc in one CdRead into a buffer at the range's start
 * and are copied to the least recently used pages. */
#define PAGE_SECTORS 4u
#define PAGE (PAGE_SECTORS * SECTOR)
#define RUN_PAGES 8u

static struct Page {
    int32_t page; /* the file's page it holds, or -1 */
    uint32_t used;
} *g_page;
static uint8_t *g_page_data, *g_run;
static uint32_t g_pages, g_page_last;

void psx_rom_cache(void *mem, uint32_t bytes) {
    uint32_t i;

    g_run = mem;
    g_page = (struct Page *)(g_run + RUN_PAGES * PAGE);
    g_pages = (bytes - RUN_PAGES * PAGE) / (PAGE + sizeof(struct Page));
    g_page_data = (uint8_t *)(g_page + g_pages);
    for (i = 0; i < g_pages; i++) {
        g_page[i].page = -1;
        g_page[i].used = 0;
    }
}

uint32_t psx_cd_reads(void) {
    return g_cd_reads;
}

static int page_find(uint32_t page) {
    uint32_t i;

    if ((uint32_t)g_page[g_page_last].page == page) {
        return (int)g_page_last;
    }
    for (i = 0; i < g_pages; i++) {
        if ((uint32_t)g_page[i].page == page) {
            g_page_last = i;
            return (int)i;
        }
    }
    return -1;
}

static void paged_read(uint8_t *out, uint32_t src, uint32_t size) {
    uint32_t sectors = (g_rom_size + SECTOR - 1) / SECTOR;

    while (size > 0) {
        uint32_t page = src / PAGE, at = src % PAGE;
        uint32_t n = PAGE - at < size ? PAGE - at : size;
        int slot = page_find(page);

        if (slot < 0) {
            uint32_t last = (src + size - 1) / PAGE, run = 1, count, i;

            while (page + run <= last && run < RUN_PAGES && page_find(page + run) < 0) {
                run++;
            }
            count = run * PAGE_SECTORS;
            if (count > sectors - page * PAGE_SECTORS) {
                count = sectors - page * PAGE_SECTORS;
            }
            cd_read(page * PAGE_SECTORS, count, g_run);
            for (i = 0; i < run; i++) {
                uint32_t j, oldest = 0;

                for (j = 1; j < g_pages; j++) {
                    if (g_page[j].used < g_page[oldest].used) {
                        oldest = j;
                    }
                }
                memcpy(g_page_data + oldest * PAGE, g_run + i * PAGE, PAGE);
                g_page[oldest].page = (int32_t)(page + i);
                g_page[oldest].used = ++g_win_clock;
            }
            slot = page_find(page);
        }
        g_page[slot].used = ++g_win_clock;
        memcpy(out, g_page_data + (uint32_t)slot * PAGE + at, n);
        out += n;
        src += n;
        size -= n;
    }
}

void psx_asset_read(void *dst, uint32_t src, uint32_t size) {
    uint8_t *out = dst;

    if (src > g_rom_size || size > g_rom_size - src) {
        port_fatal("psx_asset_read: 0x%X bytes at 0x%X, outside ASSETS.BIN's 0x%X", (unsigned)size, (unsigned)src,
                   (unsigned)g_rom_size);
    }
    if (g_pages != 0) {
        paged_read(out, src, size);
        return;
    }
    while (size > 0) {
        uint32_t sector = src / SECTOR;
        uint32_t at = src % SECTOR;

        /* a run of a window's sectors or more goes straight to dst; less goes through the windows, which read ahead */
        if (at == 0 && size >= WINDOW_SECTORS * SECTOR && ((uintptr_t)out & 3) == 0) {
            uint32_t whole = size / SECTOR;

            cd_read(sector, whole, out);
            out += whole * SECTOR;
            src += whole * SECTOR;
            size -= whole * SECTOR;
        } else {
            uint32_t n = SECTOR - at < size ? SECTOR - at : size;

            memcpy(out, cached_sector(sector) + at, n);
            out += n;
            src += n;
            size -= n;
        }
    }
}

void psx_rom_open(void) {
    CdlFILE file;
    const uint32_t *head;
    int i;

    if (CdSearchFile(&file, "\\ASSETS.BIN;1") == NULL) {
        port_fatal("the disc has no ASSETS.BIN: build it with tools/psx/make_disc.py from your ROM");
    }
    g_rom_lba = CdPosToInt(&file.pos);
    g_rom_size = file.size;
    for (i = 0; i < WINDOWS; i++) {
        g_win[i].first = -1;
    }
    head = (const uint32_t *)cached_sector(0);
    if (head[0] != 0x31414454u) { /* "TDA1" */
        port_fatal("ASSETS.BIN is not an archive of this version: build the disc again");
    }
    g_res_count = head[1];
    g_index_off = head[2];
    g_extents = head[3];
    if (g_res_count != PSX_RES_COUNT || g_extents > MAX_EXTENTS) {
        port_fatal("ASSETS.BIN holds %u resources in %u ranges: build the disc again", (unsigned)g_res_count,
                   (unsigned)g_extents);
    }
    psx_asset_read(g_extent, head[4], g_extents * sizeof(g_extent[0]));
}

/* A ROM address the game reads as it is (an animation stream, segment 1's block, the sound data) is in one of the
 * archive's kept ranges. */
static uint32_t g_desc_start, g_desc_head; /* the last descriptor psx_res_desc gave: its ROM start and first word */

void port_rom_read(void *dst, uint32_t src, uint32_t size) {
    uint32_t i;

    /* At boot func_80008810 and func_800084AC read the first 4 bytes of each of the 2,500 animations, each just after
     * looking up its descriptor: the index has them, which spares a seek for each. */
    if (src == g_desc_start && size <= 4) {
        memcpy(dst, &g_desc_head, size);
        return;
    }

    for (i = 0; i < g_extents; i++) {
        if (src >= g_extent[i].rom_start && size <= g_extent[i].rom_end - src && src < g_extent[i].rom_end) {
            psx_asset_read(dst, g_extent[i].file_off + (src - g_extent[i].rom_start), size);
            return;
        }
    }
    port_fatal("port_rom_read: ROM 0x%X..0x%X is not in ASSETS.BIN (tools/psx/make_assets.py keeps what the game "
               "reads as it is)", (unsigned)src, (unsigned)(src + size));
}

/* Resource id's entry in the index: {offset, size, ROM start, ROM end, texels' offset, texels' size, flags, the ROM's
 * first 4 bytes at its start}. */
const uint32_t *psx_res_entry(uint32_t id) {
    uint32_t n = id - 1;

    if (id < 1 || id > g_res_count) {
        port_fatal("resource id 0x%X is outside 1..0x%X", (unsigned)id, (unsigned)g_res_count);
    }
    psx_asset_read(g_entry, g_index_off + n * sizeof(g_entry), sizeof(g_entry)); /* through the windows */
    return g_entry;
}

/* Reads a whole file of the disc to dst (the overlays' data, tools/psx/game_vars_psx.py). */
void psx_read_file(const char *name, void *dst, uint32_t size) {
    CdlFILE file;
    char path[32];

    snprintf(path, sizeof(path), "\\%s;1", name);
    if (CdSearchFile(&file, path) == NULL) {
        port_fatal("the disc has no %s: build it again with tools/psx/make_disc.py", name);
    }
    /* make_disc.py pads the overlays' code to whole sectors */
    if ((uint32_t)file.size != size && (uint32_t)file.size != (size + SECTOR - 1) / SECTOR * SECTOR) {
        port_fatal("%s has %u bytes, not %u: the disc was built for another version of the program", name,
                   (unsigned)file.size, (unsigned)size);
    }
    CdControl(CdlSetloc, &file.pos, NULL);
    /* whole sectors through the first window for the tail, to write no byte past dst + size */
    if (size >= SECTOR) {
        if (!CdRead((int)(size / SECTOR), (uint32_t *)dst, CdlModeSpeed) || !cd_read_wait()) {
            port_fatal("the disc could not be read: %s", name);
        }
    }
    if (size % SECTOR != 0) {
        CdlLOC loc;

        CdIntToPos(CdPosToInt(&file.pos) + (int)(size / SECTOR), &loc);
        CdControl(CdlSetloc, &loc, NULL);
        if (!CdRead(1, g_win[0].data, CdlModeSpeed) || !cd_read_wait()) {
            port_fatal("the disc could not be read: %s", name);
        }
        g_win[0].first = -1;
        memcpy((uint8_t *)dst + size / SECTOR * SECTOR, g_win[0].data, size % SECTOR);
    }
}

/* ---- Resources ----
 * The game loads a resource with func_80003684, which asks port_res_read first: here it always answers, from the
 * archive, so the game neither reads the ROM nor unpacks. The archive's bytes are already in the PS1's byte order
 * (tools/psx/make_assets.py does what the PC port's res_convert does as each resource loads), so port_res_loaded has
 * nothing left to do. psx_res_desc gives lookupResourceDescriptor its descriptor from the index (patch 0007): the
 * resource's ROM range, which the animation streams read, and its size, and no packed size, since nothing is to be
 * unpacked. */
void psx_res_desc(uint32_t id, uint32_t *start, uint32_t *end, int32_t *size) {
    const uint32_t *e = psx_res_entry(id);

    *start = e[2];
    *end = e[3];
    *size = (int32_t)e[1];
    g_desc_start = e[2];
    g_desc_head = e[7];
}

int32_t port_res_read(uint32_t id, void *buf, int32_t size) {
    const uint32_t *e = psx_res_entry(id);
    uint32_t at = e[0];

    if ((uint32_t)size != e[1]) {
        port_fatal("port_res_read: resource 0x%X is 0x%X bytes, not 0x%X", (unsigned)id, (unsigned)e[1],
                   (unsigned)size);
    }
#ifdef PSX_LOG_LOADS
    printf("td: load r %X\n", (unsigned)id); /* for tools/psx/load_order.py */
#endif
    psx_asset_read(buf, at, (uint32_t)size);
    return 1;
}

void port_res_loaded(uint32_t id, void *buf, int32_t size) {
    (void)buf;
    (void)size;
    if (id < 1 || id > PSX_RES_COUNT) {
        port_fatal("port_res_loaded: resource id 0x%X is outside 1..0x%X", (unsigned)id, PSX_RES_COUNT);
    }
}

/* ---- Overlays ----
 * The game's boot loop loads overlay 1 (the menus) or 2 (the match) with func_80000700. As on the N64, the two
 * overlays' code shares one range of RAM (src/psx/psx.ld: td_ovl_code): loading one reads its code (OVL1.BIN or
 * OVL2.BIN, which make_disc.py takes from the program) there, then its data section, ready for the PS1, from the disc
 * to its N64 address, and zeroes its BSS. The data sections are written by tools/psx/game_vars_psx.py from the
 * player's ROM. */
extern uint8_t td_ovl_code[];
extern uint8_t td_ovl1_code_size[], td_ovl2_code_size[]; /* sizes: the symbols' values, not memory */
static const struct {
    uint32_t rom_lo, rom_hi;  /* the overlay's range of the ROM, as the overlay table names it */
    uint32_t data, data_end;  /* its data section */
    uint32_t bss_end;         /* the end of its BSS, which follows its data */
    const char *file;
} g_overlays[3] = {
    { 0, 0, 0x8002BE30, 0x8003BAD0, 0x8007FCE0, "MAIN.DAT" },
    { 0x3C770, 0x834A0, 0x800C5AD0, 0x800D6D30, 0x800EA350, "OVL1.DAT" },
    { 0x834A0, 0xDAC50, 0x800E2B10, 0x800E77B0, 0x800FAFA0, "OVL2.DAT" },
};
static int g_overlay;

void psx_load_section(int overlay) {
    uint8_t *data = (uint8_t *)g_overlays[overlay].data;
    uint32_t size = g_overlays[overlay].data_end - g_overlays[overlay].data;

    psx_read_file(g_overlays[overlay].file, data, size);
    memset(data + size, 0, g_overlays[overlay].bss_end - g_overlays[overlay].data_end);
}

int32_t port_overlay_of(uint32_t rom_start, uint32_t rom_end) {
    int i;

    for (i = 1; i <= 2; i++) {
        if (rom_start <= g_overlays[i].rom_lo && g_overlays[i].rom_lo < rom_end) {
            return i;
        }
    }
    port_fatal("port_overlay_of: the ROM range 0x%X to 0x%X holds no overlay", (unsigned)rom_start,
               (unsigned)rom_end);
}

void port_overlay_load(int32_t overlay) {
    if (overlay != 1 && overlay != 2) {
        port_fatal("port_overlay_load: no overlay %d", (int)overlay);
    }
    g_overlay = overlay;
    printf("td: overlay %d\n", (int)overlay);
    psx_read_file(overlay == 1 ? "OVL1.BIN" : "OVL2.BIN", td_ovl_code,
                  (uint32_t)(overlay == 1 ? td_ovl1_code_size : td_ovl2_code_size));
    FlushCache(); /* the instruction cache may hold the other overlay's code */
    psx_load_section(overlay);
}

int psx_overlay(void) {
    return g_overlay;
}

/* ---- The port's settings and its Extra Characters ----
 * The PS1 port has no settings window yet: every setting is the original game's. */
int32_t port_championship_matches(void) {
    return 9;
}

int32_t port_cruiserweight_all_groups(void) {
    return 0;
}

int32_t port_costume_ramp(uint16_t character, int32_t channel, uint16_t *ramp) {
    (void)character;
    (void)channel;
    (void)ramp;
    return 0; /* no colour of the player's own: the game's table */
}

void port_anim_started(int32_t slot, int16_t anim, int16_t previous, int32_t mode) {
    (void)slot;
    (void)anim;
    (void)previous;
    (void)mode;
}

void port_song_asked(int32_t song) {
    (void)song;
}

/* Extra Characters is off: no character of the port's on any page. */
int32_t port_extra_number(int32_t i) {
    (void)i;
    return 0;
}

int32_t port_moves_from(int32_t id) {
    (void)id;
    return 0;
}

void port_extra_costumes_changed(int32_t id) {
    (void)id;
}

void port_costume_memory_built(void) {
}

void port_titles_loaded(void) {
}
