/* The picture on the PS1: the GPU's set-up, the frame's start and end, and the developer text. The game's display
 * lists are drawn by src/psx/gfx_dl.c (the N64's F3DEX2 commands on the PS1's GPU and GTE).
 *
 * The N64 game draws 480 x 240 (a 4:3 picture of wide pixels). The PS1 shows 512 x 240, its nearest mode, with the
 * picture's 480 columns in the middle: no scaling, the same pixels. Two framebuffers in VRAM, at (0, 0) and (0, 256),
 * take turns; the textures go to VRAM from x = 512 on. */
#include <stdint.h>
#include <stdio.h>

#include <psxetc.h>
#include <psxgpu.h>
#include <psxgte.h>

#include "psx.h"
#include "gfx_dl.h"

#define SCREEN_W 512
#define SCREEN_H 240

static DISPENV g_disp[2];
static DRAWENV g_draw[2];
static int g_db;
/* the developer's four lines over the picture: CMake option TD_PSX_INFO. The TTY has them either way. */
#ifdef PSX_SHOW_INFO
static int g_show_info = 1;
#else
static int g_show_info = 0;
#endif

void psx_gfx_init(void) {
    ResetGraph(0);
    InitGeom();
    SetDefDispEnv(&g_disp[0], 0, 0, SCREEN_W, SCREEN_H);
    SetDefDispEnv(&g_disp[1], 0, 256, SCREEN_W, SCREEN_H);
    SetDefDrawEnv(&g_draw[0], 0, 256, SCREEN_W, SCREEN_H);
    SetDefDrawEnv(&g_draw[1], 0, 0, SCREEN_W, SCREEN_H);
    g_draw[0].isbg = 1;
    g_draw[1].isbg = 1;
    setRGB0(&g_draw[0], 0, 0, 0);
    setRGB0(&g_draw[1], 0, 0, 0);
    g_draw[0].dtd = 1; /* dither the 24-bit shading into the 15-bit framebuffer */
    g_draw[1].dtd = 1;
    PutDispEnv(&g_disp[0]);
    PutDrawEnv(&g_draw[0]);
    FntLoad(960, 0);
    FntOpen(24, 16, 464, 64, 0, 512);
    SetDispMask(1);
    gfx_dl_init();
}

/* The frame's drawing area: g_draw[g_db], which psx_gfx_end_frame draws into while g_disp[g_db] shows the other
 * framebuffer (the last frame). */
void psx_gfx_begin_frame(void) {
    gfx_dl_begin(g_draw[g_db].clip.x, g_draw[g_db].clip.y);
}

void psx_gfx_submit(const void *list, uint32_t count) {
    gfx_dl_run(list, count);
}

void psx_gfx_end_frame(void) {
    uint32_t *list = gfx_dl_end();

    if (g_show_info) {
        uint32_t total, used, peak;
        GfxDlStats s;

        psx_heap_stats(&total, &used, &peak);
        gfx_dl_stats(&s);
        FntPrint(-1, "TURNBUCKLE DIVE PS1  FRAME %d  OVL %d\n", (int)psx_frames(), psx_overlay());
        FntPrint(-1, "HEAP %dK/%dK PEAK %dK\n", (int)(used >> 10), (int)(total >> 10), (int)(peak >> 10));
        FntPrint(-1, "CMD %d TRI %d RECT %d TEX %d\n", (int)s.commands, (int)s.vertices, (int)s.triangles, (int)s.tri_cmds, (int)s.tri_away,
           (int)s.rects,
                 (int)s.texture_loads);
        FntPrint(-1, "PRIM %dK DROP %d UNK %d FLUSH %d\n", (int)(s.arena_used >> 10), (int)s.dropped,
                 (int)s.unknown, (int)s.cache_flushes);
    }
    /* the last frame's drawing has to end before this one starts (the GPU drew it while the CPU built this one) */
    DrawSync(0);
    {
        /* The game is made for 30 frames a second: a frame is shown for two retraces at least, as the N64's video
         * interface was set to. A machine fast enough for more (an emulator's overclock) would play at double speed. */
        static int shown;

        do {
            VSync(0);
        } while (VSync(-1) - shown < 2);
        shown = VSync(-1);
    }
    PutDispEnv(&g_disp[g_db]);
    PutDrawEnv(&g_draw[g_db]);
    DrawOTag(list);
    if (g_show_info) {
        FntFlush(-1);
    }
    g_db = !g_db;
}

void psx_gfx_show_message(const char *title, const char *text) {
    int i;

    for (i = 0; i < 2; i++) {
        DrawSync(0);
        VSync(0);
        g_db = !g_db;
        PutDispEnv(&g_disp[g_db]);
        PutDrawEnv(&g_draw[g_db]);
        FntPrint(-1, "%s\n\n%s\n", title, text);
        FntFlush(-1);
    }
}

/* func_80003098's clear of the game's three framebuffers (cmake/patches/source-psx/0002): the PS1 keeps them in
 * VRAM, so both of its framebuffers are cleared to black there. */
void psx_clear_framebuffers(void) {
    FILL f;
    int i;

    for (i = 0; i < 2; i++) {
        setFill(&f);
        setRGB0(&f, 0, 0, 0);
        setXY0(&f, 0, i * 256);
        setWH(&f, SCREEN_W, 256);
        DrawSync(0);
        DrawPrim(&f);
    }
    DrawSync(0);
}

/* One line on the TTY about the frame: what the developer overlay shows, for runs without a screen. */
extern int16_t D_80047060; /* the scene's scratch blocks used this frame (func_80001694.s pool) */
extern int16_t D_80047062; /* the scene's objects this frame (func_80001544) */

static uint32_t g_cd_seen; /* disc reads at the last status line */

void psx_log_status(void) {
    uint32_t total, used, peak, spu, objs, mtx_done, mtx_skipped;
    GfxDlStats s;

    psx_heap_stats(&total, &used, &peak);
    psx_texstore_stats(&spu, &objs);
    gfx_dl_stats(&s);
    psx_mtx_stats(&mtx_done, &mtx_skipped); /* since the last line */
    printf("td: spu %dK in %d textures\n", (int)(spu >> 10), (int)objs);
    printf("td: frame %d vsync %d ovl %d heap %dK/%dK peak %dK cmd %d vtx %d tri %d/%d-%d rect %d tex %d prim %dK drop %d fb %d unk %d pool %d objs %d mtx %d+%d cd %d\n",
           (int)psx_frames(), VSync(-1), psx_overlay(), (int)(used >> 10), (int)(total >> 10), (int)(peak >> 10),
           (int)s.commands, (int)s.vertices, (int)s.triangles, (int)s.tri_cmds, (int)s.tri_away,
           (int)s.rects, (int)s.texture_loads, (int)(s.arena_used >> 10),
           (int)s.dropped, (int)s.fb_reads, (int)s.unknown, (int)D_80047060, (int)D_80047062, (int)mtx_done,
           (int)mtx_skipped, (int)(psx_cd_reads() - g_cd_seen));
    g_cd_seen = psx_cd_reads();
}
