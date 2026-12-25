/* Texels, and other data the game only reads, kept in the SPU's RAM (docs/PS1.md, "Textures in sound RAM").
 *
 * The game keeps every texture it has loaded in its heap, about half a megabyte in a match, which the PS1's heap
 * cannot hold. Its CI texture resources are an 8-byte header that the game's code reads (the clamp and mask bits, the
 * mode), then texels that only the RDP reads. So once such a resource is loaded, psx_tex_stash moves the texels to the
 * SPU's 512 KiB of RAM, which nothing else uses while the port plays no sound, and leaves a 16-byte stub in the heap:
 *
 *   +0  the resource's 8-byte header, which the game reads as before
 *   +8  STUB_MAGIC
 *   +12 the texels' address: PSX_TEX_VBASE plus their place in SPU RAM
 *
 * The game's display lists point the RDP at the resource's texels, stub + 8 (G_SETTIMG). The renderer sees the stub
 * there (psx_tex_from_stub) and takes the stored address instead, then reads the texels with psx_tex_read when it
 * converts them into VRAM. Stored texels never change, so the renderer tells them apart by their generation
 * (psx_tex_generation) instead of hashing them every frame. When the game releases the stub (releaseHeapBlock), the
 * heap calls psx_tex_freeing, which gives their place back.
 *
 * The game changes some textures' texels itself (func_80006E7C mirrors one in place): psx_tex_edit_begin gives it a
 * copy in the heap to change, and psx_tex_edit_end writes the copy back, as a new generation.
 *
 * Other read-only data can live there too (psx_blob_stash): the animations' metadata table, which the game reads a
 * record at a time through psx_blob_read and a small cache of 64-byte lines. Its address is then PSX_TEX_VBASE plus
 * its place, like stored texels, and releaseHeapBlock of that address gives the place back (psx_tex_drop).
 *
 * When the SPU's RAM is full, psx_tex_stash and psx_blob_stash leave the data in the heap as it is. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <psxspu.h>

#include "psx.h"

#define STUB_MAGIC 0x54585354u /* "TSXT" */
#define SPU_FIRST 0x1100u      /* below: the SPU's capture buffers and a silent block */
#define SPU_END 0x80000u
#define UNIT 64u /* SPU DMA moves blocks of 64 bytes */
#define MAX_OBJECTS 1024

typedef struct {
    uint32_t addr; /* in SPU RAM */
    uint32_t size; /* bytes, a whole number of UNITs */
    uint32_t gen;
    void *stub;
    uint32_t ps1_order; /* 4-bit texels with the first in a byte's low half (from the archive, psx_tex_load) */
} Obj;

static Obj g_obj[MAX_OBJECTS]; /* in address order */
/* The stubs have a pool of their own: taken from the heap while the resource's block is still there, they would sit
 * between the blocks freed after them and split the heap into small pieces. */
static uint32_t g_stub[MAX_OBJECTS][4];
static uint8_t g_stub_used[MAX_OBJECTS];
static int g_stub_next;
static int g_nobj;
static uint32_t g_used;
static uint32_t g_gen;
static uint32_t g_bounce[(4096 + UNIT) / 4];

void psx_texstore_init(void) {
    SpuInit();
    SpuSetTransferMode(SPU_TRANSFER_BY_DMA);
}

static void spu_wait(void) {
    SpuIsTransferCompleted(SPU_TRANSFER_WAIT);
}

/* The index of the object holding SPU address a, or -1. */
static int find(uint32_t a) {
    int lo = 0, hi = g_nobj - 1;

    while (lo <= hi) {
        int mid = (lo + hi) / 2;

        if (a < g_obj[mid].addr) {
            hi = mid - 1;
        } else if (a >= g_obj[mid].addr + g_obj[mid].size) {
            lo = mid + 1;
        } else {
            return mid;
        }
    }
    return -1;
}

/* A place for need bytes in SPU RAM, or -1; i is where its object goes in g_obj. */
static int32_t spu_alloc(uint32_t need, int *index) {
    uint32_t at = SPU_FIRST;
    int i;

    if (g_nobj == MAX_OBJECTS) {
        return -1;
    }
    /* first fit among the gaps between the objects */
    for (i = 0; i <= g_nobj; i++) {
        uint32_t end = i < g_nobj ? g_obj[i].addr : SPU_END;

        if (end >= at && end - at >= need) {
            *index = i;
            return (int32_t)at;
        }
        if (i < g_nobj) {
            at = g_obj[i].addr + g_obj[i].size;
        }
    }
    return -1;
}

static void obj_add(int i, uint32_t at, uint32_t need, void *stub) {
    memmove(&g_obj[i + 1], &g_obj[i], sizeof(Obj) * (size_t)(g_nobj - i));
    g_obj[i].addr = at;
    g_obj[i].size = need;
    g_obj[i].gen = ++g_gen;
    g_obj[i].stub = stub;
    g_obj[i].ps1_order = 0;
    g_nobj++;
    g_used += need;
}

static void obj_remove(int i) {
    g_used -= g_obj[i].size;
    memmove(&g_obj[i], &g_obj[i + 1], sizeof(Obj) * (size_t)(g_nobj - i - 1));
    g_nobj--;
}

/* the blob cache: 64-byte lines of SPU RAM */
#define LINES 32
static uint32_t g_line_tag[LINES]; /* SPU address + 1, or 0 */
static uint32_t g_line[LINES][UNIT / 4];

static void lines_forget(void) {
    memset(g_line_tag, 0, sizeof(g_line_tag));
}

static void spu_put(uint32_t at, const void *src, uint32_t need) {
    /* the DMA reads whole blocks: up to 63 bytes past the data, which are still the heap's */
    SpuSetTransferStartAddr(at);
    SpuWrite((const uint32_t *)src, need);
    spu_wait();
    lines_forget();
}

static uint32_t *stub_take(void) {
    for (; g_stub_used[g_stub_next]; g_stub_next = (g_stub_next + 1) % MAX_OBJECTS) {
    }
    g_stub_used[g_stub_next] = 1;
    return g_stub[g_stub_next];
}

/* A CI texture resource read from the archive straight into SPU RAM (its texels already in the PS1's order,
 * tools/psx/make_assets.py), with no block of the heap on the way; its stub, or NULL when id is not a CI texture or SPU
 * RAM is full (the caller then loads it into the heap, and psx_tex_stash moves what it can). */
void *psx_tex_load(uint32_t id) {
    const uint32_t *e = psx_res_entry(id);
    uint32_t tex_off = e[4], tex_size = e[5], flags = e[6];
    uint32_t need, done;
    uint32_t *stub;
    uint8_t *buf;
    int32_t at;
    int i;

    if (!(flags & 1) || tex_size == 0) {
        return NULL;
    }
    need = (tex_size + UNIT - 1) & ~(UNIT - 1);
    at = spu_alloc(need, &i);
    if (at < 0) {
        return NULL;
    }
#ifdef PSX_LOG_LOADS
    printf("td: load t %X\n", (unsigned)id); /* for tools/psx/load_order.py */
#endif
    stub = stub_take();
    /* The archive has the header just before the texels (tools/psx/make_assets.py): one read for both, through a
     * passing heap block, or else in pieces through the bounce buffer. */
    buf = port_heap_alloc(8 + need);
    if (buf != NULL) {
        psx_asset_read(buf, tex_off - 8, 8 + tex_size);
        memcpy(stub, buf, 8);
        spu_put((uint32_t)at, buf + 8, need);
        port_heap_free(buf);
        tex_size = 0;
    } else {
        psx_asset_read(stub, tex_off - 8, 8);
    }
    for (done = 0; done < tex_size; done += 2048) {
        uint32_t n = tex_size - done < 2048 ? tex_size - done : 2048;

        psx_asset_read(g_bounce, tex_off + done, n);
        spu_put((uint32_t)at + done, g_bounce, (n + UNIT - 1) & ~(UNIT - 1));
    }
    stub[2] = STUB_MAGIC;
    stub[3] = PSX_TEX_VBASE + (uint32_t)at;
    obj_add(i, (uint32_t)at, need, stub);
    g_obj[i].ps1_order = 1;
    return stub;
}

/* 1 when the stored texels at addr have their 4-bit texels in the PS1's order. */
int psx_tex_ps1_order(uint32_t addr) {
    int i = find((addr & 0x1FFFFFFFu) - (PSX_TEX_VBASE & 0x1FFFFFFFu));

    return i >= 0 && g_obj[i].ps1_order;
}

void *psx_tex_stash(void *block, uint32_t size) {
    uint32_t need;
    int32_t at;
    uint32_t *stub;
    int i;

    if (block == NULL || size <= 8) {
        return block;
    }
    need = (size - 8 + UNIT - 1) & ~(UNIT - 1);
    at = spu_alloc(need, &i);
    if (at < 0) {
        return block;
    }
    stub = stub_take();
    spu_put((uint32_t)at, (uint8_t *)block + 8, need);
    memcpy(stub, block, 8);
    stub[2] = STUB_MAGIC;
    stub[3] = PSX_TEX_VBASE + (uint32_t)at;
    port_heap_free(block);
    obj_add(i, (uint32_t)at, need, stub);
    return stub;
}

void *psx_blob_stash(void *block, uint32_t size) {
    uint32_t need = (size + UNIT - 1) & ~(UNIT - 1);
    int32_t at;
    int i;

    if (block == NULL || size == 0) {
        return block;
    }
    at = spu_alloc(need, &i);
    if (at < 0) {
        return block;
    }
    spu_put((uint32_t)at, block, need);
    port_heap_free(block);
    obj_add(i, (uint32_t)at, need, NULL);
    return (void *)(PSX_TEX_VBASE + (uint32_t)at);
}

void psx_tex_drop(void *stored) {
    int i = find((uint32_t)stored - PSX_TEX_VBASE);

    if (i < 0 || g_obj[i].addr != (uint32_t)stored - PSX_TEX_VBASE || g_obj[i].stub != NULL) {
        port_fatal("releaseHeapBlock: %p is not data in SPU RAM", stored);
    }
    obj_remove(i);
    lines_forget();
}

/* Copies n bytes at base + off to dst: base is a heap block or data in SPU RAM (psx_blob_stash). */
void psx_blob_read(void *dst, const void *base, int32_t off, uint32_t n) {
    uint32_t a = (uint32_t)base + (uint32_t)off;
    uint8_t *out = dst;

    if (!psx_tex_is_stored((uint32_t)base)) {
        memcpy(dst, (const uint8_t *)base + off, n);
        return;
    }
    a -= PSX_TEX_VBASE;
    while (n > 0) {
        uint32_t line = a & ~(UNIT - 1), at = a - line;
        uint32_t k = UNIT - at < n ? UNIT - at : n;
        int slot = (int)((line / UNIT) % LINES);

        if (line >= SPU_END) {
            memset(out, 0, k);
        } else {
            if (g_line_tag[slot] != line + 1) {
                SpuSetTransferStartAddr(line);
                SpuRead(g_line[slot], UNIT);
                spu_wait();
                g_line_tag[slot] = line + 1;
            }
            memcpy(out, (const uint8_t *)g_line[slot] + at, k);
        }
        out += k;
        a += k;
        n -= k;
    }
}

static int stub_object(uint32_t stub) {
    const uint32_t *w = (const uint32_t *)stub;
    int i;

    if (w[2] != STUB_MAGIC || w[3] < PSX_TEX_VBASE || w[3] >= PSX_TEX_VBASE + SPU_END) {
        return -1;
    }
    i = find(w[3] - PSX_TEX_VBASE);
    return i >= 0 && g_obj[i].stub == (void *)stub && g_obj[i].addr == w[3] - PSX_TEX_VBASE ? i : -1;
}

/* 1 when block is a stub, which is freed here with its texels; 0 when it is a heap block. */
int psx_tex_freeing(void *block) {
    uint32_t n = (uint32_t)((uint32_t (*)[4])block - g_stub);
    int i;

    if ((uint32_t *)block < g_stub[0] || n >= MAX_OBJECTS) {
        return 0;
    }
    i = stub_object((uint32_t)block);
    if (i < 0 || !g_stub_used[n]) {
        port_fatal("releaseHeapBlock: %p is not a texture in use", block);
    }
    obj_remove(i);
    g_stub_used[n] = 0;
    return 1;
}

uint32_t psx_tex_from_stub(uint32_t addr) {
    uint32_t p = addr & 0x1FFFFFFFu;
    int i;

    /* addr is a stub's texels (stub + 8) only in RAM, inside a 16-byte block */
    if (p < 0x10000u || p >= 0x200000u || (p & 3) != 0) {
        return addr;
    }
    i = stub_object((p | 0x80000000u) - 8);
    return i >= 0 ? PSX_TEX_VBASE + g_obj[i].addr : addr;
}

int psx_tex_is_stored(uint32_t addr) {
    uint32_t p = addr & 0x1FFFFFFFu;

    return p >= (PSX_TEX_VBASE & 0x1FFFFFFFu) && p < (PSX_TEX_VBASE & 0x1FFFFFFFu) + SPU_END;
}

uint32_t psx_tex_generation(uint32_t addr) {
    int i = find((addr & 0x1FFFFFFFu) - (PSX_TEX_VBASE & 0x1FFFFFFFu));

    return i >= 0 ? g_obj[i].gen : 0;
}

/* Copies size bytes of stored texels at addr to dst. */
void psx_tex_read(void *dst, uint32_t addr, uint32_t size) {
    uint32_t a = (addr & 0x1FFFFFFFu) - (PSX_TEX_VBASE & 0x1FFFFFFFu);
    uint8_t *out = dst;

    while (size > 0) {
        uint32_t a0 = a & ~7u, skip = a - a0;
        uint32_t n = size + skip > 4096 ? 4096 - skip : size;
        uint32_t len = n + skip;

        len = len < UNIT ? (len + 3) & ~3u : (len + UNIT - 1) & ~(UNIT - 1);
        if (a0 + len > SPU_END) {
            memset(out, 0, n);
        } else {
            SpuSetTransferStartAddr(a0);
            SpuRead(g_bounce, len);
            spu_wait();
            memcpy(out, (const uint8_t *)g_bounce + skip, n);
        }
        out += n;
        a += n;
        size -= n;
    }
}

/* The texels of stub as a heap block the caller may change, or NULL when stub's texels are in the heap anyway. */
void *psx_tex_edit_begin(void *stub) {
    int i = stub_object((uint32_t)stub);
    void *copy;

    if (i < 0) {
        return NULL;
    }
    copy = port_heap_alloc(g_obj[i].size);
    psx_tex_read(copy, PSX_TEX_VBASE + g_obj[i].addr, g_obj[i].size);
    return copy;
}

void psx_tex_edit_end(void *stub, void *copy) {
    int i = stub_object((uint32_t)stub);

    if (i >= 0 && copy != NULL) {
        spu_put(g_obj[i].addr, copy, g_obj[i].size);
        g_obj[i].gen = ++g_gen;
    }
    port_heap_free(copy);
}

void psx_texstore_stats(uint32_t *used, uint32_t *objects) {
    *used = g_used;
    *objects = (uint32_t)g_nobj;
}
