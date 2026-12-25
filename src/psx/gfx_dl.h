/* The game's display lists on the PS1 (src/psx/gfx_dl.c): the N64's F3DEX2 commands, as the game writes them, turned
 * into the PS1 GPU's primitives (docs/PS1.md, "Drawing"). */
#ifndef TD_PSX_GFX_DL_H
#define TD_PSX_GFX_DL_H

#include <stdint.h>

typedef struct {
    uint32_t commands;      /* display-list commands run */
    uint32_t triangles;     /* triangles drawn (after clipping and culling) */
    uint32_t rects;         /* rectangles drawn */
    uint32_t texture_loads; /* textures written to VRAM */
    uint32_t dropped;       /* primitives left out: the frame's primitive memory was full */
    uint32_t unknown;       /* commands the renderer does not know */
    uint32_t cache_flushes; /* times the texture cache filled VRAM and started again */
    uint32_t arena_used;    /* bytes of primitive memory the frame used */
    uint32_t fb_reads;      /* primitives left out: their texture is a framebuffer (gfx_dl.c, tile_key) */
    uint32_t vertices;      /* vertices transformed */
    uint32_t tri_cmds;      /* triangles asked for */
    uint32_t tri_away;      /* of those: off the screen or turned away, dropped before any work */
} GfxDlStats;

/* Once, after the GPU is reset: the fixed palettes in VRAM. */
void gfx_dl_init(void);
/* Before the first frame, optionally: memory for the frame's primitives in place of the renderer's own 48K. */
void gfx_dl_arena(void *mem, uint32_t bytes);
/* Starts a frame drawn into the framebuffer whose top-left corner in VRAM is (x, y). */
void gfx_dl_begin(int x, int y);
/* Runs one graphics task's list: count 8-byte commands (its G_ENDDL left out). */
void gfx_dl_run(const void *list, uint32_t count);
/* Ends the frame: the GPU's linked list to draw (DrawOTag). */
uint32_t *gfx_dl_end(void);
/* The last finished frame's numbers. */
void gfx_dl_stats(GfxDlStats *out);

#endif
