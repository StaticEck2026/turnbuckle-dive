/* The game's display lists on the PS1: the N64's F3DEX2 microcode and its RDP commands, run on the CPU and drawn by the
 * PS1's GPU (docs/PS1.md, "Drawing").
 *
 * The game writes the same lists as on the N64 (gbi.h, F3DEX2): its own lists in the PS1's byte order, as plain C
 * stores them, and the lists of the ROM's data, which the disc builder turned into the PS1's order. They name memory
 * by N64 addresses, which on the PS1 are the same addresses (the port keeps the N64's memory map). Vertices, matrices
 * and viewports are in the PS1's order; textures and palettes stay in the N64's (most significant byte first).
 *
 * How it maps:
 * - Geometry. Matrices are the N64's 16.16 fixed point, multiplied in integers. Each vertex is moved to clip space and
 *   lit as F3DEX2 does (the lights turned into the model's space once per matrix). A triangle is clipped in clip
 *   space against the near plane and a band twice the viewport's size, so what reaches the GPU always fits its
 *   coordinate limits; then it is culled and drawn as one or more PS1 triangles.
 * - Depth. The PS1 has no depth buffer. Primitives drawn with the depth test go into buckets by their distance (a
 *   logarithmic scale of w), and a pass of buckets is drawn far to near; a primitive without the depth test ends the
 *   pass and is drawn in the list's order, as the N64 draws it.
 * - Colour. The colour combiner's formula is read as a polynomial in the texel and the shade colour; the PS1 draws
 *   texel x colour (its modulation) or a plain colour. Blending with the framebuffer becomes the PS1's
 *   semi-transparency.
 * - Textures. TMEM is not copied: each load is remembered (where it came from in RAM and where it went in TMEM), and a
 *   tile is read straight from RAM. Each texture is converted once into the PS1's formats (4- and 8-bit with a palette,
 *   or 15-bit) and kept in VRAM, found again by its address and layout, and checked by a hash of its bytes. A texture is written to VRAM
 *   at once, into a place that no primitive still waiting reads (vram_write).
 *
 * VRAM: the two framebuffers at x 0..511; textures at x 512..1023, y 0..479, apart from the debug font at (960, 0);
 * palettes in rows 480..511. */
#include <stdint.h>
#include <string.h>

#include <hwregs_c.h>
#include <psxgpu.h>
#include <psxgte.h>
#include <inline_c.h>

#include "gfx_dl.h"
#include "psx.h"

/* ---------------------------------------------------------------------------------------------------------------
 * The frame's GPU list. Packets live in one arena, which the next frame reuses once the GPU has drawn it (RAM is too
 * short for a second one, which would let the CPU build a frame while the GPU draws the last). A packet is a
 * header word (its length in words << 24 | the next packet's address) and its GP0 words. */

/* A menu frame uses less than this; a match's frame uses some 60K, and a frame that fills the arena drops what is left
 * (GfxDlStats.dropped): a wrestler's chest, in a match. With 8 MiB the arena is a larger one from the top of RAM
 * (gfx_dl_arena). */
#define ARENA_BYTES (48 * 1024)
#define ARENA_WORDS (ARENA_BYTES / 4)
#define SCREEN_X0 16 /* the N64's 480 columns sit in the middle of the PS1's 512 */
#define N64_W 480
#define N64_H 240

static uint32_t g_arena_own[ARENA_WORDS];
static uint32_t *g_arena = g_arena_own;
static uint32_t g_arena_words = ARENA_WORDS;
static uint32_t *g_ap;
static uint32_t *g_aend;
static uint32_t *g_head;
static uint32_t *g_tail;
static int g_fb_x;
static int g_fb_y;
static uint32_t g_frame;
static GfxDlStats g_stats;
static GfxDlStats g_last_stats;

static uint32_t *pkt_alloc(unsigned words) {
    uint32_t *p = g_ap;

    if (words > 255 || p + words + 1 > g_aend) {
        g_stats.dropped++;
        return NULL;
    }
    g_ap = p + words + 1;
    p[0] = (words << 24) | 0xFFFFFF;
    return p;
}

static void link_after(uint32_t *a, uint32_t *b) {
    *a = (*a & 0xFF000000u) | ((uint32_t)b & 0xFFFFFFu);
}

/* Depth buckets: z-tested primitives of the current pass, by distance. */
#define NB 2048
static uint32_t *g_bh[NB];
static uint32_t *g_bt[NB];
static int g_blo = NB;
static int g_bhi = -1;

static void pass_flush(void) {
    int b;

    for (b = g_bhi; b >= g_blo; b--) {
        if (g_bh[b] != NULL) {
            link_after(g_tail, g_bh[b]);
            g_tail = g_bt[b];
            g_bh[b] = NULL;
        }
    }
    g_blo = NB;
    g_bhi = -1;
}

/* Appends a packet: in order (bucket < 0) or into a depth bucket. */
static void emit(uint32_t *p, int bucket) {
    if (bucket < 0) {
        pass_flush();
        link_after(g_tail, p);
        g_tail = p;
        return;
    }
    if (bucket >= NB) {
        bucket = NB - 1;
    }
    if (g_bh[bucket] == NULL) {
        g_bh[bucket] = p;
    } else {
        link_after(g_bt[bucket], p);
    }
    g_bt[bucket] = p;
    if (bucket < g_blo) {
        g_blo = bucket;
    }
    if (bucket > g_bhi) {
        g_bhi = bucket;
    }
}

/* ---------------------------------------------------------------------------------------------------------------
 * The RSP's state. */

typedef struct {
    int32_t m[4][4]; /* 16.16 */
} Mat;

typedef struct {
    int32_t x, y, z, w; /* clip space, 24.8 */
    int32_t s, t;       /* texture coordinates, 10.5, after gSPTexture's scale */
    int16_t sx, sy;     /* the screen position in pixels (the N64's screen), when not clipped */
    uint8_t r, g, b, a; /* shade */
    uint8_t sr, sg, sb; /* its colour by the combiner, when shade_key is the state's (tri) */
    uint32_t shade_key;
    int32_t ts, tt;     /* its texels in the tile (tex_coords), when tex_key is the state's */
    uint32_t tex_key;
    uint8_t out;        /* outside the screen: bit 0..3 x<-w, x>w, y<-w, y>w */
    uint8_t clip;       /* needs clipping: bits 0..3 the guard band, bit 4 the near plane */
} Vtx32;

typedef struct {
    uint8_t col[3];
    int8_t dir[3];
    int32_t mdir[3]; /* the direction in the model's space, length 127 */
} Light;

#define MTX_STACK 18
#define G_ZBUFFER 0x00000001u
#define G_SHADE 0x00000004u
#define G_CULL_FRONT 0x00000200u
#define G_CULL_BACK 0x00000400u
#define G_FOG 0x00010000u
#define G_LIGHTING 0x00020000u
#define G_TEXTURE_GEN 0x00040000u
#define G_SHADING_SMOOTH 0x00200000u

static uint32_t g_seg[16];
static Mat g_mv[MTX_STACK];
static int g_mv_sp;
static Mat g_proj;
static Mat g_mvp;
static int g_mvp_dirty = 1;
static int g_lights_dirty = 1;
static Vtx32 g_vtx[64];
static uint32_t g_geom;
static int16_t g_vp_scale[4];
static int16_t g_vp_trans[4];
static Light g_light[9];
static Light g_lookat[2];
static int g_numlights;
static uint16_t g_tex_sscale;
static uint16_t g_tex_tscale;
static int g_tex_tile;
static int g_tex_on;

/* The RDP's state. */
static uint32_t g_oth_h;
static uint32_t g_oth_l;
static uint32_t g_comb0;
static uint32_t g_comb1;
static uint8_t g_prim[4];
static uint8_t g_env[4];
static uint8_t g_prim_lod;
static uint32_t g_fill;
static uint32_t g_cimg;
static int g_draw_ok = 1; /* the colour image is a framebuffer (not the depth buffer or a texture) */
static int g_sc_x0, g_sc_y0, g_sc_x1, g_sc_y1;
static uint32_t g_rdphalf1;

/* Texture images and TMEM. */
typedef struct {
    uint8_t fmt, siz, palette, cms, cmt, masks, maskt, shifts, shiftt;
    uint16_t line, tmem;
    uint16_t uls, ult, lrs, lrt; /* 10.2 */
} Tile;

typedef struct {
    uint32_t addr;
    uint16_t width;
    uint8_t fmt, siz;
} TexImage;

typedef struct {
    uint16_t tmem;    /* first 64-bit word */
    uint16_t words;   /* how many words it filled */
    uint8_t block;    /* 1: LOADBLOCK, 0: LOADTILE */
    uint8_t swap_odd; /* LOADBLOCK without dxt: odd rows come from RAM already interleaved */
    uint32_t src;     /* the first byte loaded */
    uint32_t stride;  /* LOADTILE: bytes from one row of the image to the next */
} TmemLoad;

typedef struct {
    uint16_t tmem;
    uint16_t count;
    uint32_t src;
} TlutLoad;

static Tile g_tile[8];
static TexImage g_timg;
#define MAX_LOADS 8
static TmemLoad g_load[MAX_LOADS];
static int g_nload;
static TlutLoad g_tlut[4];
static int g_ntlut;

/* ---------------------------------------------------------------------------------------------------------------
 * Small maths. */

static uint32_t seg_addr(uint32_t a) {
    uint32_t phys = g_seg[(a >> 24) & 0xF] + (a & 0xFFFFFF);

    return (phys & 0x1FFFFFFFu) | 0x80000000u;
}

static void mtx_read(Mat *o, const uint32_t *w) {
    int k;

    for (k = 0; k < 16; k++) {
        uint32_t iw = w[k >> 1];
        uint32_t fw = w[8 + (k >> 1)];
        uint32_t v = (k & 1) ? ((iw << 16) | (fw & 0xFFFF)) : ((iw & 0xFFFF0000u) | (fw >> 16));

        o->m[k >> 2][k & 3] = (int32_t)v;
    }
}

/* r = a x b (row vectors: a is applied first). */
static void mtx_mul(Mat *r, const Mat *a, const Mat *b) {
    Mat t;
    int i, j;

    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            int64_t s = (int64_t)a->m[i][0] * b->m[0][j] + (int64_t)a->m[i][1] * b->m[1][j] +
                        (int64_t)a->m[i][2] * b->m[2][j] + (int64_t)a->m[i][3] * b->m[3][j];
            t.m[i][j] = (int32_t)(s >> 16);
        }
    }
    *r = t;
}

static uint32_t isqrt64(uint64_t v) {
    uint64_t r = 0, bit = (uint64_t)1 << 62;

    while (bit > v) {
        bit >>= 2;
    }
    while (bit != 0) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return (uint32_t)r;
}

/* The PS1's CPU has no instruction for this, and the compiler's is a call. */
static inline int clz32(uint32_t v) {
    int n = 0;

    if (v == 0) {
        return 32;
    }
    if (!(v >> 16)) {
        n += 16;
        v <<= 16;
    }
    if (!(v >> 24)) {
        n += 8;
        v <<= 8;
    }
    if (!(v >> 28)) {
        n += 4;
        v <<= 4;
    }
    if (!(v >> 30)) {
        n += 2;
        v <<= 2;
    }
    return n + !(v >> 31);
}

/* a / w as 16.16, for w > 0. */
static int32_t div16(int32_t a, int32_t w) {
    int s = 31 - clz32((uint32_t)w);
    int d = s > 15 ? s - 15 : 0;
    uint32_t wn = (uint32_t)w >> d;
    uint32_t r = wn > 1 ? 0x80000000u / wn : 0x7FFFFFFFu;
    int64_t q;

    if (r > 0x7FFFFFFFu) {
        r = 0x7FFFFFFFu;
    }
    q = ((int64_t)a * (int32_t)r) >> (15 + d);
    if (q > 0x3FFFFFFF) {
        q = 0x3FFFFFFF;
    } else if (q < -0x3FFFFFFF) {
        q = -0x3FFFFFFF;
    }
    return (int32_t)q;
}

/* The depth bucket of a clip-space w (24.8): a logarithmic scale, 64 steps per power of two. */
static int depth_of(int32_t w) {
    uint32_t u = w > 0 ? (uint32_t)w : 1;
    int p = 31 - clz32(u);
    uint32_t m = p >= 6 ? (u >> (p - 6)) & 63 : (u << (6 - p)) & 63;

    return p * 64 + (int)m;
}

/* ---------------------------------------------------------------------------------------------------------------
 * Matrices and lights. */

/* The combined matrix for the vertices' sums in 32 bits: each column's three rotation entries moved down to 14 bits
 * (g_mr, by g_ms[column] places), so that a vertex's three products with them add up within 31 bits. A column loses
 * what is under 1/8192 of its largest entry: a hundredth of a pixel on the screen. */
static int32_t g_mr[3][4];
static int8_t g_ms[4];
static int g_ms_down;   /* every g_ms is a shift down: the usual case */
static int32_t g_mt[4]; /* the translation row, 24.8 */
static int g_mr_dirty = 1;
/* The same entries for the GTE, which adds three such products in eight cycles (MVMVA) where the CPU takes some forty:
 * the rotation matrix's rows are the x, y and w columns, the light matrix's first row is the z column. */
static MATRIX g_gte_xyw, g_gte_z;

static void update_mr(void) {
    int i, j;

    for (j = 0; j < 4; j++) {
        uint32_t big = 0;
        int bits, sh;

        for (i = 0; i < 3; i++) {
            int32_t e = g_mvp.m[i][j];

            big |= (uint32_t)(e < 0 ? ~e : e);
        }
        bits = 32 - clz32(big);
        sh = bits > 14 ? bits - 14 : 0;
        for (i = 0; i < 3; i++) {
            g_mr[i][j] = g_mvp.m[i][j] >> sh;
        }
        g_ms[j] = (int8_t)(8 - sh); /* the sum goes down by this many places to 24.8, or up when it is negative */
        g_mt[j] = g_mvp.m[3][j] >> 8;
    }
    g_ms_down = g_ms[0] >= 0 && g_ms[1] >= 0 && g_ms[2] >= 0 && g_ms[3] >= 0;
    for (i = 0; i < 3; i++) {
        g_gte_xyw.m[0][i] = (int16_t)g_mr[i][0];
        g_gte_xyw.m[1][i] = (int16_t)g_mr[i][1];
        g_gte_xyw.m[2][i] = (int16_t)g_mr[i][3];
        g_gte_z.m[0][i] = (int16_t)g_mr[i][2];
        g_gte_z.m[1][i] = 0;
        g_gte_z.m[2][i] = 0;
    }
    gte_SetRotMatrix(&g_gte_xyw);
    gte_SetLightMatrix(&g_gte_z);
    g_mr_dirty = 0;
}

static void update_mvp(void) {
    if (g_mvp_dirty) {
        mtx_mul(&g_mvp, &g_mv[g_mv_sp], &g_proj);
        g_mvp_dirty = 0;
        g_mr_dirty = 1;
    }
    if (g_mr_dirty) {
        update_mr();
    }
}

/* A direction in the model's space: the modelview's rows (the model's axes) dotted with d, scaled to length 127. */
static void to_model(int32_t out[3], const int8_t d[3]) {
    const Mat *m = &g_mv[g_mv_sp];
    int64_t v[3];
    uint64_t len2;
    uint32_t len;
    int i;

    for (i = 0; i < 3; i++) {
        v[i] = ((int64_t)m->m[i][0] * d[0] + (int64_t)m->m[i][1] * d[1] + (int64_t)m->m[i][2] * d[2]) >> 8;
    }
    len2 = (uint64_t)(v[0] * v[0]) + (uint64_t)(v[1] * v[1]) + (uint64_t)(v[2] * v[2]);
    len = isqrt64(len2);
    for (i = 0; i < 3; i++) {
        out[i] = len ? (int32_t)(v[i] * 127 / (int64_t)len) : 0;
    }
}

static void update_lights(void) {
    int i;

    if (!g_lights_dirty) {
        return;
    }
    for (i = 0; i < g_numlights; i++) {
        to_model(g_light[i].mdir, g_light[i].dir);
    }
    to_model(g_lookat[0].mdir, g_lookat[0].dir);
    to_model(g_lookat[1].mdir, g_lookat[1].dir);
    g_lights_dirty = 0;
}

/* ---------------------------------------------------------------------------------------------------------------
 * Vertices. */

static void vtx_project(Vtx32 *v) {
    int32_t qx, qy, sx, sy;

    {
        int32_t x = v->x, y = v->y, w = v->w;
        uint32_t out = (uint32_t)((x < -w) | ((x > w) << 1) | ((y < -w) << 2) | ((y > w) << 3));
        uint32_t clip = (uint32_t)((v->z < -w || w <= 0) << 4);

        if (out) {
            /* only a vertex off the screen can be past the guard band */
            clip |= (uint32_t)((x < -2 * w) | ((x > 2 * w) << 1) | ((y < -2 * w) << 2) | ((y > 2 * w) << 3));
        }
        v->out = (uint8_t)out;
        v->clip = (uint8_t)clip;
        if (clip) {
            return;
        }
    }
    {
        /* x / w and y / w as 16.16 with one division and in 32 bits: w is over 0 here and x and y are within twice
         * w. w goes to 16 bits and x and y with it; the reciprocal keeps 13, which is a thirtieth of a pixel. */
        int sh = 31 - clz32((uint32_t)v->w);
        int32_t xs, ys;
        uint32_t wn, rc;

        if (sh >= 15) {
            wn = (uint32_t)v->w >> (sh - 15);
            xs = v->x >> (sh - 15);
            ys = v->y >> (sh - 15);
        } else {
            wn = (uint32_t)v->w << (15 - sh);
            xs = (int32_t)((uint32_t)v->x << (15 - sh));
            ys = (int32_t)((uint32_t)v->y << (15 - sh));
        }
        rc = (0x80000000u / wn) >> 3;
        qx = (xs * (int32_t)rc) >> 12;
        qy = (ys * (int32_t)rc) >> 12;
    }
    sx = g_vp_trans[0] + (((qx >> 2) * g_vp_scale[0]) >> 14);
    sy = g_vp_trans[1] - (((qy >> 2) * g_vp_scale[1]) >> 14);
    v->sx = (int16_t)((sx + 2) >> 2);
    v->sy = (int16_t)((sy + 2) >> 2);
}

static void cmd_vtx(uint32_t w0, uint32_t w1) {
    unsigned n = (w0 >> 12) & 0xFF;
    unsigned end = (w0 >> 1) & 0x7F;
    unsigned v0 = end - n;
    const int16_t *src = (const int16_t *)seg_addr(w1);
    unsigned i;
    int lit = (g_geom & G_LIGHTING) != 0;
    int texgen = (g_geom & G_TEXTURE_GEN) != 0;
    int aligned = ((uintptr_t)src & 3) == 0;

    if (n == 0 || end > 64 || v0 >= 64) {
        return;
    }
    update_mvp();
    g_stats.vertices += n;
    if (lit) {
        update_lights();
    }
    for (i = 0; i < n; i++, src += 8) {
        Vtx32 *v = &g_vtx[v0 + i];
        int32_t x = src[0], y = src[1], z = src[2];
        const uint8_t *cn = (const uint8_t *)(src + 6);

        int32_t c[4], sum[4];
        int j;

        if (aligned) {
            /* the vertex's first six bytes are the GTE's vector as they lie */
            gte_ldv0(src);
            gte_mvmva(0, 0, 0, 3, 0); /* with its two nops: a load into the GTE is a cycle late */
            gte_stlvnl(sum);
            sum[3] = sum[2];
            gte_mvmva_b(0, 1, 0, 3, 0);
            gte_stlvnl0(&sum[2]);
        } else {
            for (j = 0; j < 4; j++) {
                sum[j] = x * g_mr[0][j] + y * g_mr[1][j] + z * g_mr[2][j];
            }
        }
        if (g_ms_down) {
            c[0] = (sum[0] >> g_ms[0]) + g_mt[0];
            c[1] = (sum[1] >> g_ms[1]) + g_mt[1];
            c[2] = (sum[2] >> g_ms[2]) + g_mt[2];
            c[3] = (sum[3] >> g_ms[3]) + g_mt[3];
        } else {
            for (j = 0; j < 4; j++) {
                c[j] = (g_ms[j] >= 0 ? sum[j] >> g_ms[j] : (int32_t)((uint32_t)sum[j] << -g_ms[j])) + g_mt[j];
            }
        }
        v->x = c[0];
        v->y = c[1];
        v->z = c[2];
        v->w = c[3];
        if (lit) {
            int32_t nx = (int8_t)cn[0], ny = (int8_t)cn[1], nz = (int8_t)cn[2];
            int32_t r = g_light[g_numlights].col[0], g = g_light[g_numlights].col[1],
                    b = g_light[g_numlights].col[2];
            int l;

            for (l = 0; l < g_numlights; l++) {
                int32_t d = nx * g_light[l].mdir[0] + ny * g_light[l].mdir[1] + nz * g_light[l].mdir[2];

                if (d > 0) {
                    r += (g_light[l].col[0] * d) >> 14;
                    g += (g_light[l].col[1] * d) >> 14;
                    b += (g_light[l].col[2] * d) >> 14;
                }
            }
            v->r = r > 255 ? 255 : (uint8_t)r;
            v->g = g > 255 ? 255 : (uint8_t)g;
            v->b = b > 255 ? 255 : (uint8_t)b;
            if (texgen) {
                int32_t ds = nx * g_lookat[0].mdir[0] + ny * g_lookat[0].mdir[1] + nz * g_lookat[0].mdir[2];
                int32_t dt = nx * g_lookat[1].mdir[0] + ny * g_lookat[1].mdir[1] + nz * g_lookat[1].mdir[2];

                v->s = ((ds + 16384) * (int32_t)g_tex_sscale) >> 16;
                v->t = ((dt + 16384) * (int32_t)g_tex_tscale) >> 16;
            }
        } else {
            v->r = cn[0];
            v->g = cn[1];
            v->b = cn[2];
        }
        v->a = cn[3];
        v->shade_key = 0;
        v->tex_key = 0;
        if (!(lit && texgen)) {
            v->s = ((int32_t)src[4] * g_tex_sscale) >> 16;
            v->t = ((int32_t)src[5] * g_tex_tscale) >> 16;
        }
        vtx_project(v);
    }
}

static void cmd_modifyvtx(uint32_t w0, uint32_t w1) {
    unsigned where = (w0 >> 16) & 0xFF;
    unsigned i = (w0 & 0xFFFF) / 2;
    Vtx32 *v;

    if (i >= 64) {
        return;
    }
    v = &g_vtx[i];
    switch (where) {
    case 0x10: /* G_MWO_POINT_RGBA */
        v->r = w1 >> 24;
        v->g = w1 >> 16;
        v->b = w1 >> 8;
        v->a = w1;
        break;
    case 0x14: /* G_MWO_POINT_ST */
        v->s = (int16_t)(w1 >> 16);
        v->t = (int16_t)w1;
        break;
    case 0x18: /* G_MWO_POINT_XYSCREEN (10.2): the vertex is placed on the screen */
        v->sx = (int16_t)((int16_t)(w1 >> 16) >> 2);
        v->sy = (int16_t)((int16_t)w1 >> 2);
        v->clip = 0;
        v->out = 0;
        break;
    default: /* G_MWO_POINT_ZSCREEN: the depth is not drawn */
        break;
    }
}

/* ---------------------------------------------------------------------------------------------------------------
 * The colour combiner, as polynomials in the shade S and the texel T: c1 + cS*S + cT*T + cTS*T*S, each 8.8 fixed point
 * (256 = 1.0), with S*S = S and T*T = T (an approximation where a formula squares one). */

typedef struct {
    int32_t c1, cS, cT, cTS;
} Poly;

typedef struct {
    Poly rgb[3];
    Poly a;
    int textured;    /* the result depends on the texel */
    int shade_alpha; /* the colour's shade is the vertex's alpha, not its colour */
} Comb;

static Comb g_comb;
static int g_comb_dirty = 1;

static int g_comb_uses_alpha; /* set by input_rgb while comb_update works a formula out */

static Poly poly_const(int v) {
    Poly p = {v, 0, 0, 0};
    return p;
}

static Poly poly_mul(Poly a, Poly b) {
    Poly r;

    r.c1 = (a.c1 * b.c1) >> 8;
    r.cS = (a.c1 * b.cS + a.cS * b.c1 + a.cS * b.cS) >> 8;
    r.cT = (a.c1 * b.cT + a.cT * b.c1 + a.cT * b.cT) >> 8;
    r.cTS = (a.c1 * b.cTS + a.cTS * b.c1 + a.cS * b.cT + a.cT * b.cS + a.cS * b.cTS + a.cTS * b.cS +
             a.cT * b.cTS + a.cTS * b.cT + a.cTS * b.cTS) >> 8;
    return r;
}

static Poly poly_add(Poly a, Poly b, int sign) {
    Poly r;

    r.c1 = a.c1 + sign * b.c1;
    r.cS = a.cS + sign * b.cS;
    r.cT = a.cT + sign * b.cT;
    r.cTS = a.cTS + sign * b.cTS;
    return r;
}

static Poly poly_shade(void) {
    Poly p = {0, 256, 0, 0};
    return p;
}

static Poly poly_texel(void) {
    Poly p = {0, 0, 256, 0};
    return p;
}

static int c8(uint8_t v) {
    return v + (v >> 7); /* 0..255 to 0..256 */
}

/* A colour input of channel ch. kind 0: a or b (4 bits), 1: c (5 bits), 2: d (3 bits). */
static Poly input_rgb(int sel, int ch, int kind, Poly combined, Poly combined_a) {
    if (kind == 1) {
        switch (sel) {
        case 0: return combined;
        case 1: case 2: return poly_texel();
        case 3: return poly_const(c8(g_prim[ch]));
        case 4: return poly_shade();
        case 5: return poly_const(c8(g_env[ch]));
        case 6: return poly_const(256);
        case 7: return combined_a;
        case 8: case 9: return poly_const(256);
        case 10: return poly_const(c8(g_prim[3]));
        case 11:
            /* The shade's alpha. The game lights its models itself: a vertex's colour bytes hold its normal and its
             * alpha the light on it (func_80001930), and the models' combiner is texel times shade alpha. The shade
             * term then stands for the alpha (tri puts it in place of the colour). */
            g_comb_uses_alpha = 1;
            return poly_shade();
        case 12: return poly_const(c8(g_env[3]));
        case 14: return poly_const(c8(g_prim_lod));
        default: return poly_const(0);
        }
    }
    switch (sel) {
    case 0: return combined;
    case 1: case 2: return poly_texel();
    case 3: return poly_const(c8(g_prim[ch]));
    case 4: return poly_shade();
    case 5: return poly_const(c8(g_env[ch]));
    case 6: return poly_const(256);                 /* 1 (a, d) or CENTER (b) */
    case 7: return poly_const(kind == 2 ? 0 : 128); /* NOISE (a), K4 (b) or 0 (d) */
    default: return poly_const(0);
    }
}

/* An alpha input (3 bits); the texel's alpha is taken as 1 (the texture's transparent texels are cut out instead). */
static Poly input_a(int sel, int kind, Poly combined) {
    switch (sel) {
    case 0: return kind == 1 ? poly_const(0) : combined; /* c: the LOD fraction */
    case 1: case 2: return poly_const(256);
    case 3: return poly_const(c8(g_prim[3]));
    case 4: return poly_shade();
    case 5: return poly_const(c8(g_env[3]));
    case 6: return kind == 1 ? poly_const(c8(g_prim_lod)) : poly_const(256);
    default: return poly_const(0);
    }
}

static int cycle_type(void) {
    return (g_oth_h >> 20) & 3; /* 0 one cycle, 1 two, 2 copy, 3 fill */
}

static void comb_update_now(void);
static int comb_alpha(int sa);
static int g_comb_alpha_same = -1; /* the combiner's alpha when it is the same for every shade, else -1 */

static inline void comb_update(void) {
    if (g_comb_dirty) {
        comb_update_now();
    }
}

static void comb_update_now(void) {
    int cycles = cycle_type() == 1 ? 2 : 1;
    int ch, cyc;
    uint32_t w0 = g_comb0, w1 = g_comb1;
    int sa[2] = {(int)((w0 >> 20) & 0xF), (int)((w0 >> 5) & 0xF)};
    int sb[2] = {(int)((w1 >> 28) & 0xF), (int)((w1 >> 24) & 0xF)};
    int mm[2] = {(int)((w0 >> 15) & 0x1F), (int)(w0 & 0x1F)};
    int ad[2] = {(int)((w1 >> 15) & 7), (int)((w1 >> 6) & 7)};
    int aa[2] = {(int)((w0 >> 12) & 7), (int)((w1 >> 21) & 7)};
    int ab[2] = {(int)((w1 >> 12) & 7), (int)((w1 >> 3) & 7)};
    int am[2] = {(int)((w0 >> 9) & 7), (int)((w1 >> 18) & 7)};
    int aD[2] = {(int)((w1 >> 9) & 7), (int)(w1 & 7)};
    Poly alpha = poly_const(0);

    for (cyc = 0; cyc < cycles; cyc++) {
        Poly prev = alpha;

        alpha = poly_add(poly_mul(poly_add(input_a(aa[cyc], 0, prev), input_a(ab[cyc], 0, prev), -1),
                                  input_a(am[cyc], 1, prev)),
                         input_a(aD[cyc], 2, prev), 1);
    }
    g_comb.a = alpha;
    g_comb.textured = 0;
    g_comb_uses_alpha = 0;
    for (ch = 0; ch < 3; ch++) {
        Poly c = poly_const(0);
        Poly ca = poly_const(0);

        for (cyc = 0; cyc < cycles; cyc++) {
            Poly a = input_rgb(sa[cyc], ch, 0, c, ca);
            Poly b = input_rgb(sb[cyc], ch, 0, c, ca);
            Poly k = input_rgb(mm[cyc], ch, 1, c, ca);
            Poly d = input_rgb(ad[cyc], ch, 2, c, ca);

            c = poly_add(poly_mul(poly_add(a, b, -1), k), d, 1);
            ca = alpha;
        }
        g_comb.rgb[ch] = c;
        if (c.cT != 0 || c.cTS != 0) {
            g_comb.textured = 1;
        }
    }
    g_comb.shade_alpha = g_comb_uses_alpha;
    g_comb_dirty = 0;
    /* the alpha is the same for every vertex when the shade has no part in it */
    g_comb_alpha_same = (g_comb.a.cS == 0 && g_comb.a.cTS == 0) ? comb_alpha(0) : -1;
}

static int clamp8(int32_t v) {
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

/* The colour of one channel for a shade s (0..255): the texel's factor k (256 = 1.0) and the constant part l. */
static void comb_eval(int ch, int s, int32_t *k, int32_t *l) {
    const Poly *p = &g_comb.rgb[ch];
    int32_t sv = s + (s >> 7);

    *k = p->cT + ((p->cTS * sv) >> 8);
    *l = p->c1 + ((p->cS * sv) >> 8);
}

static int comb_alpha(int sa) {
    int32_t sv = sa + (sa >> 7);

    return clamp8(g_comb.a.c1 + ((g_comb.a.cS * sv) >> 8) + g_comb.a.cT + ((g_comb.a.cTS * sv) >> 8));
}

/* ---------------------------------------------------------------------------------------------------------------
 * Render modes. */

static int z_test(void) {
    return (g_geom & G_ZBUFFER) && (g_oth_l & 0x10);
}

/* The blender mixes with the framebuffer by the colour's alpha (FORCE_BL and a CLR_MEM term weighted 1 - alpha). */
static int blended(void) {
    uint32_t l = g_oth_l;

    if (!(l & 0x4000)) {
        return 0;
    }
    if (cycle_type() == 1) {
        return ((l >> 20) & 3) == 1 && ((l >> 16) & 3) == 0;
    }
    return ((l >> 22) & 3) == 1 && ((l >> 18) & 3) == 0;
}

/* Texels below half alpha are not drawn: alpha compare, or blending. */
static int alpha_cut(void) {
    return (g_oth_l & 3) != 0 || blended() || (g_oth_l & 0x2000);
}

/* ---------------------------------------------------------------------------------------------------------------
 * Textures in VRAM. */

#define CELL 16
#define GRID_W 32 /* cells of 16 x 16 halfwords over x 512..1023 */
#define GRID_H 30 /* rows 0..479 */
#define CLUT_Y0 480
#define CLUT_Y1 509 /* the palettes made as textures arrive; 509..511 hold the fixed ones */

static uint32_t g_grid[GRID_H]; /* bit c: cell column c is taken */
static int g_clut_x = 512;
static int g_clut_y = CLUT_Y0;

/* The fixed palettes for the intensity formats (an I or IA texture is drawn with a palette of greys), without and
 * with the cut-out of low alpha. */
static uint16_t g_clut_i4[2], g_clut_ia4[2], g_clut_i8[2], g_clut_ia8[2];

enum { PSX_4BIT = 0, PSX_8BIT = 1, PSX_16BIT = 2 };

typedef struct {
    uint32_t src, pal, frame;
    uint32_t hash[4]; /* of the rows 0, 4, 8...; 1, 5, 9...; and so on (tex_hash) */
    uint32_t stride; /* bytes from one row to the next in RAM */
    uint16_t w, h;   /* texels */
    uint8_t fmt, siz, flags, used;
    uint8_t mode;    /* PSX_4BIT, ... */
    uint8_t live;    /* its palette can change: g_shared's index + 1 */
    uint8_t u0, v0;
    uint16_t tpage;  /* without the blend mode */
    uint16_t clut;
} TexEntry;

#define TEX_FLAG_CUT 1
#define TEX_FLAG_STP 2
#define TEX_FLAG_SWAP 4
#define TEX_FLAG_IA16PAL 8
#define TEX_FLAG_PS1NIB 16 /* 4-bit texels already in the PS1's order (the archive's CI textures, texstore.c) */

#define TEX_SLOTS 512
static TexEntry g_tex[TEX_SLOTS];

static uint16_t g_decode[8192 + 256] __attribute__((aligned(4))); /* one texture as PS1 halfwords, then its palette */

static uint32_t g_state_gen = 1; /* counts what may change the triangles' style (tri) */

/* The palettes in VRAM. A picture drawn in 70 tiles has one palette, not 70, and the game changes a palette where it
 * lies to fade a picture or flash it. So a palette in the game's RAM is known by its address, and once a frame, when
 * a texture that uses it is drawn, it is converted again and sent again if it has changed. A palette in SPU RAM
 * (texstore.c) cannot change and is known by what it holds (pal 0). */
#define SHARED_CLUTS 96
static struct {
    uint32_t pal; /* its address in the game's RAM, or 0 */
    uint32_t h1, h2;
    uint32_t frame; /* the frame it was last compared in */
    uint16_t n, flags;
    uint16_t clut;
} g_shared[SHARED_CLUTS];
static int g_nshared;

static void vram_reset(void) {
    int r;

    g_state_gen++; /* the style points into g_tex */

    memset(g_grid, 0, sizeof(g_grid));
    for (r = 0; r < 16; r++) {
        g_grid[r] |= 0xFu << 28; /* the debug font at x 960..1023, y 0..255 */
    }
    memset(g_tex, 0, sizeof(g_tex));
    g_clut_x = 512;
    g_clut_y = CLUT_Y0;
    g_nshared = 0;
}

/* A place for an hw x h halfword image of texw texels across (tpp texels per halfword). Its texture page keeps the u
 * range inside 256 texels; a texture wider than a cell starts at a multiple of its width, so a texture window can
 * repeat it. */
static int vram_alloc(int hw, int h, int tpp, int texw, int *ox, int *oy) {
    int cw = (hw + CELL - 1) / CELL;
    int chh = (h + CELL - 1) / CELL;
    int ax = 1, ay = 1;
    int cx, cy, i;

    if (hw > CELL && (hw & (hw - 1)) == 0) {
        ax = hw / CELL;
    }
    if (h > CELL && (h & (h - 1)) == 0) {
        ay = h / CELL;
    }
    for (cy = 0; cy + chh <= GRID_H; cy += ay) {
        if ((cy * CELL) / 256 != ((cy + chh) * CELL - 1) / 256) {
            continue; /* a texture page is 256 rows high */
        }
        for (cx = 0; cx + cw <= GRID_W; cx += ax) {
            uint32_t mask = (cw >= 32 ? 0xFFFFFFFFu : ((1u << cw) - 1)) << cx;
            int u0 = ((cx * CELL) & 63) * tpp;
            int ok = 1;

            if (u0 + texw > 256) {
                continue;
            }
            for (i = 0; i < chh; i++) {
                if (g_grid[cy + i] & mask) {
                    ok = 0;
                    break;
                }
            }
            if (!ok) {
                continue;
            }
            for (i = 0; i < chh; i++) {
                g_grid[cy + i] |= mask;
            }
            *ox = 512 + cx * CELL;
            *oy = cy * CELL;
            return 1;
        }
    }
    return 0;
}

static int clut_alloc(int n, int *ox, int *oy) {
    if (g_clut_x + n > 1024) {
        g_clut_x = 512;
        g_clut_y++;
    }
    if (g_clut_y >= CLUT_Y1) {
        return 0;
    }
    *ox = g_clut_x;
    *oy = g_clut_y;
    g_clut_x += n;
    return 1;
}

/* Writes a w x h halfword image at (x, y) in VRAM now, then clears the GPU's texture cache. The place is one that
 * vram_alloc or clut_alloc just gave, which nothing drawn or waiting to be drawn reads. (It once went through the
 * frame's list, whose memory a picture drawn in many strips then filled: the strips that did not fit were tried again
 * every frame.) data is word-aligned (g_decode). A DMA transfer takes whole words, so an image of an odd number of
 * halfwords has its last row sent apart with one halfword more, a zero, which lands in the cell's unused edge. */
static uint32_t g_last_row[1024 / 2 + 1];

static void vram_send(const uint16_t *data, int x, int y, int w, int h) {
    RECT r;

    r.x = (int16_t)x;
    r.y = (int16_t)y;
    r.w = (int16_t)w;
    r.h = (int16_t)h;
    LoadImage(&r, (const uint32_t *)data);
    DrawSync(0); /* data is g_decode, which the next texture reuses */
}

static int vram_write(const uint16_t *data, int x, int y, int w, int h) {
    if (w < 1 || h < 1 || w > 1023) {
        return 0;
    }
    if ((w * h) & 1) {
        if (h > 1) {
            vram_send(data, x, y, w, h - 1);
        }
        memcpy(g_last_row, data + (h - 1) * w, (size_t)w * 2);
        ((uint16_t *)g_last_row)[w] = 0;
        vram_send((const uint16_t *)g_last_row, x, y + h - 1, w + 1, 1);
    } else {
        vram_send(data, x, y, w, h);
    }
    GPU_GP0 = 0x01000000u; /* the GPU keeps a few texels it read: forget them */
    return 1;
}

/* An N64 RGBA5551 colour as a PS1 halfword. A PS1 texel of 0 is not drawn, so an opaque black gets the STP bit. */
static uint16_t conv5551(uint16_t c, int flags) {
    uint16_t r = (c >> 11) & 31, g = (c >> 6) & 31, b = (c >> 1) & 31;
    uint16_t px = r | (g << 5) | (b << 10);

    if (!(c & 1) && (flags & TEX_FLAG_CUT)) {
        return 0;
    }
    if (flags & TEX_FLAG_STP) {
        return px | 0x8000;
    }
    return px ? px : 0x8000;
}

static uint16_t grey_ps1(int i, int a, int flags) {
    uint16_t v = (uint16_t)(i >> 3);
    uint16_t px = v | (v << 5) | (v << 10);

    if ((flags & TEX_FLAG_CUT) && a < 128) {
        return 0;
    }
    if (flags & TEX_FLAG_STP) {
        return px | 0x8000;
    }
    return px ? px : 0x8000;
}

static uint16_t be16(const uint8_t *p) {
    return (uint16_t)(p[0] << 8 | p[1]);
}

#define PAL_FLAGS (TEX_FLAG_CUT | TEX_FLAG_STP | TEX_FLAG_IA16PAL)

/* The n colours of the palette at addr (0: a ramp of greys) as the PS1's, and two sums of them. */
static void clut_convert(uint32_t addr, int n, int flags, uint16_t *pal, uint32_t *ph1, uint32_t *ph2) {
    uint32_t h1 = 0x811C9DC5u, h2 = 0;
    int i;

    for (i = 0; i < n; i++) {
        const uint8_t *pp = (const uint8_t *)addr + i * 2;

        if (addr == 0) {
            pal[i] = grey_ps1(i * (256 / n), 255, flags);
        } else if (flags & TEX_FLAG_IA16PAL) {
            pal[i] = grey_ps1(pp[0], pp[1], flags);
        } else {
            pal[i] = conv5551(be16(pp), flags);
        }
        h1 = (h1 ^ pal[i]) * 0x01000193u;
        h2 = ((h2 << 5) | (h2 >> 27)) + pal[i] + (uint32_t)i;
    }
    *ph1 = h1;
    *ph2 = h2;
}

static uint32_t g_fetch[6144 / 4];
static uint32_t g_fetch_pal[512 / 4];

/* Byte j of row r of a texture in RAM, with LOADBLOCK's odd-row interleave undone. */
static uint8_t tex_byte(const TexEntry *e, int r, uint32_t j) {
    if ((e->flags & TEX_FLAG_SWAP) && (r & 1)) {
        j ^= 4;
    }
    return ((const uint8_t *)e->src)[(uint32_t)r * e->stride + j];
}

/* A hash of every fourth row of e's texels, from row phase, and of its palette. A texture in the cache is checked
 * against the game's memory once a frame, a different quarter of its rows each frame: hashing all of every texture
 * every frame took an eighth of the CPU's time, and a texture the game rewrites is then seen within four frames. */
static uint32_t tex_hash(const TexEntry *e, int phase) {
    uint32_t h = 0x811C9DC5u;
    int rowbytes = ((e->w << e->siz) + 1) >> 1; /* 4 << siz bits per texel */
    int r, j;

    if (psx_tex_is_stored(e->src)) {
        /* stored texels never change: their generation tells them apart (texstore.c) */
        h ^= psx_tex_generation(e->src) * 2654435761u;
        rowbytes = 0;
    }
    if (e->pal && psx_tex_is_stored(e->pal)) {
        return h ^ psx_tex_generation(e->pal) * 40503u;
    }
    for (r = phase; rowbytes > 0 && r < e->h; r += 4) {
        const uint8_t *row = (const uint8_t *)e->src + (uint32_t)r * e->stride;

        for (j = 0; j + 4 <= rowbytes; j += 4) {
            uint32_t w = (uint32_t)row[j] | (uint32_t)row[j + 1] << 8 | (uint32_t)row[j + 2] << 16 |
                         (uint32_t)row[j + 3] << 24;
            h = ((h << 5) | (h >> 27)) ^ w;
        }
        for (; j < rowbytes; j++) {
            h = ((h << 5) | (h >> 27)) ^ row[j];
        }
    }
    if (e->pal) {
        const uint8_t *p = (const uint8_t *)e->pal;
        int n = e->siz == 0 ? 32 : 512;

        for (j = 0; j < n; j += 2) {
            h = ((h << 5) | (h >> 27)) ^ be16(p + j);
        }
    }
    return h;
}

/* Converts e's texels and palette into the PS1's formats and puts them in VRAM. 1 done, 0 no room in the frame's
 * list, -1 VRAM is full. */
static int tex_upload(TexEntry *e) {
    int fmt = e->fmt, siz = e->siz;
    int w = e->w, h = e->h, hw, tpp, r, x;
    int vx, vy, cx = 0, cy = 0;
    uint16_t *out = g_decode;
    uint16_t clut = 0;

    e->mode = siz <= 1 && (fmt == 2 || fmt == 3 || fmt == 4) ? (siz == 0 ? PSX_4BIT : PSX_8BIT) : PSX_16BIT;
    tpp = e->mode == PSX_4BIT ? 4 : e->mode == PSX_8BIT ? 2 : 1;
    hw = (w + tpp - 1) / tpp;
    if (hw * h > 8192) {
        return 0;
    }
    for (r = 0; r < h; r++) {
        uint16_t *row = out + r * hw;

        if (e->mode == PSX_4BIT) {
            for (x = 0; x < hw; x++) {
                uint8_t b0 = tex_byte(e, r, (uint32_t)x * 2), b1 = tex_byte(e, r, (uint32_t)x * 2 + 1);

                if (e->flags & TEX_FLAG_PS1NIB) {
                    row[x] = (uint16_t)(b0 | b1 << 8);
                } else {
                    /* the N64 keeps the first texel in the high nibble, the PS1 in the low one */
                    row[x] = (uint16_t)((b0 >> 4) | (b0 & 0xF) << 4 | (b1 >> 4) << 8 | (b1 & 0xF) << 12);
                }
            }
        } else if (e->mode == PSX_8BIT) {
            for (x = 0; x < hw; x++) {
                row[x] = (uint16_t)(tex_byte(e, r, (uint32_t)x * 2) | tex_byte(e, r, (uint32_t)x * 2 + 1) << 8);
            }
        } else if (siz == 2 && fmt == 0) { /* RGBA16 */
            for (x = 0; x < w; x++) {
                row[x] = conv5551(
                    (uint16_t)(tex_byte(e, r, (uint32_t)x * 2) << 8 | tex_byte(e, r, (uint32_t)x * 2 + 1)), e->flags);
            }
        } else if (siz == 2) { /* IA16 */
            for (x = 0; x < w; x++) {
                row[x] = grey_ps1(tex_byte(e, r, (uint32_t)x * 2), tex_byte(e, r, (uint32_t)x * 2 + 1), e->flags);
            }
        } else if (siz == 3) { /* RGBA32 */
            for (x = 0; x < w; x++) {
                uint8_t cr = tex_byte(e, r, (uint32_t)x * 4), cg = tex_byte(e, r, (uint32_t)x * 4 + 1),
                        cb = tex_byte(e, r, (uint32_t)x * 4 + 2), ca = tex_byte(e, r, (uint32_t)x * 4 + 3);
                uint16_t px = (uint16_t)((cr >> 3) | (cg >> 3) << 5 | (cb >> 3) << 10);

                if ((e->flags & TEX_FLAG_CUT) && ca < 128) {
                    px = 0;
                } else if ((e->flags & TEX_FLAG_STP) || px == 0) {
                    px |= 0x8000;
                }
                row[x] = px;
            }
        } else { /* RGBA at 4 or 8 bits, which the RDP does not draw: grey */
            for (x = 0; x < w; x++) {
                row[x] = grey_ps1(128, 255, e->flags);
            }
        }
    }
    if (!vram_alloc(hw, h, tpp, w, &vx, &vy)) {
        return -1;
    }
    if (e->mode != PSX_16BIT) {
        int n = e->mode == PSX_4BIT ? 16 : 256;
        int cut = (e->flags & TEX_FLAG_CUT) ? 1 : 0;

        if (fmt == 4) {
            clut = n == 16 ? g_clut_i4[cut] : g_clut_i8[cut];
        } else if (fmt == 3) {
            clut = n == 16 ? g_clut_ia4[cut] : g_clut_ia8[cut];
        } else {
            /* after the texels, at a whole word: vram_write's transfer starts at one */
            uint16_t *pal = out + ((hw * h + 1) & ~1);
            uint32_t h1, h2;
            uint32_t key = (e->pal == 0 || e->pal == (uint32_t)g_fetch_pal) ? 0 : e->pal;
            int pf = e->flags & PAL_FLAGS;
            int i, found = -1;

            clut_convert(e->pal, n, e->flags, pal, &h1, &h2);
            for (i = 0; i < g_nshared; i++) {
                if (g_shared[i].n == n && g_shared[i].pal == key &&
                    (key != 0 ? g_shared[i].flags == pf : g_shared[i].h1 == h1 && g_shared[i].h2 == h2)) {
                    found = i;
                    break;
                }
            }
            if (found >= 0) {
                clut = g_shared[found].clut;
                if (g_shared[found].h1 != h1 || g_shared[found].h2 != h2) {
                    if (!vram_write(pal, (clut & 0x3F) * 16, clut >> 6, n, 1)) {
                        return 0;
                    }
                    g_shared[found].h1 = h1;
                    g_shared[found].h2 = h2;
                }
                g_shared[found].frame = g_frame;
            } else {
                if (!clut_alloc(n, &cx, &cy)) {
                    return -1;
                }
                if (!vram_write(pal, cx, cy, n, 1)) {
                    return 0;
                }
                clut = (uint16_t)getClut(cx, cy);
                if (g_nshared < SHARED_CLUTS) {
                    found = g_nshared++;
                    g_shared[found].pal = key;
                    g_shared[found].h1 = h1;
                    g_shared[found].h2 = h2;
                    g_shared[found].frame = g_frame;
                    g_shared[found].n = (uint16_t)n;
                    g_shared[found].flags = (uint16_t)pf;
                    g_shared[found].clut = clut;
                }
            }
            e->live = (uint8_t)(key != 0 && found >= 0 ? found + 1 : 0);
        }
    }
    if (!vram_write(out, vx, vy, hw, h)) {
        return 0;
    }
    e->tpage = (uint16_t)getTPage(e->mode, 0, vx, vy);
    e->u0 = (uint8_t)(((vx - 512) & 63) * tpp);
    e->v0 = (uint8_t)(vy & 255);
    e->clut = clut;
    g_stats.texture_loads++;
    return 1;
}

/* tex_upload for texels or a palette in SPU RAM (texstore.c): they are read into g_fetch and g_fetch_pal first. */

static int tex_upload_any(TexEntry *k) {
    TexEntry t;
    int res;

    if (!psx_tex_is_stored(k->src) && !(k->pal && psx_tex_is_stored(k->pal))) {
        return tex_upload(k);
    }
    t = *k;
    if (psx_tex_is_stored(k->src)) {
        uint32_t rowbytes = (((uint32_t)k->w << k->siz) + 1) >> 1;
        uint32_t rowlen = (rowbytes + 7) & ~7u; /* the odd rows' interleave reads up to the next 8 bytes */
        uint32_t span = (uint32_t)(k->h - 1) * k->stride + rowlen;
        int r;

        if (span <= sizeof(g_fetch)) {
            psx_tex_read(g_fetch, k->src, span);
        } else if (rowlen * k->h <= sizeof(g_fetch)) {
            for (r = 0; r < k->h; r++) {
                psx_tex_read((uint8_t *)g_fetch + r * rowlen, k->src + (uint32_t)r * k->stride, rowlen);
            }
            t.stride = rowlen;
        } else {
            return 0;
        }
        if (k->siz == 0 && psx_tex_ps1_order(k->src)) {
            t.flags |= TEX_FLAG_PS1NIB;
        }
        t.src = (uint32_t)g_fetch;
    }
    if (k->pal && psx_tex_is_stored(k->pal)) {
        psx_tex_read(g_fetch_pal, k->pal, k->siz == 0 ? 32 : 512);
        t.pal = (uint32_t)g_fetch_pal;
    }
    res = tex_upload(&t);
    k->mode = t.mode;
    k->tpage = t.tpage;
    k->u0 = t.u0;
    k->v0 = t.v0;
    k->clut = t.clut;
    k->live = t.live;
    return res;
}

static uint32_t tex_slot(const TexEntry *k) {
    uint32_t h = k->src * 2654435761u ^ k->pal * 40503u ^ (uint32_t)k->w << 16 ^ k->h ^
                 (uint32_t)(k->fmt << 5 | k->siz << 3 | k->flags) << 24 ^ k->stride * 977u;

    return (h >> 7) % TEX_SLOTS;
}

static int same_key(const TexEntry *a, const TexEntry *b) {
    return a->src == b->src && a->pal == b->pal && a->w == b->w && a->h == b->h && a->fmt == b->fmt &&
           a->siz == b->siz && a->flags == b->flags && a->stride == b->stride;
}

/* The texture for key k (its address, layout and flags filled in): found in the cache, or converted and uploaded. */
static const TexEntry *tex_get(TexEntry *k) {
    uint32_t i = tex_slot(k);
    int probe;
    int res;
    TexEntry *slot = NULL;

    for (probe = 0; probe < 16; probe++) {
        TexEntry *e = &g_tex[(i + probe) % TEX_SLOTS];

        if (!e->used) {
            if (slot == NULL) {
                slot = e;
            }
            break;
        }
        if (same_key(e, k)) {
            if (e->frame != g_frame) {
                if (tex_hash(k, (int)(g_frame & 3)) != e->hash[g_frame & 3]) {
                    /* the same place now holds other texels: convert them again, into a new place */
                    slot = e;
                    break;
                }
                e->frame = g_frame;
                if (e->live && g_shared[e->live - 1].frame != g_frame) {
                    /* its palette, once a frame: sent again where it is if the game has changed it */
                    uint32_t h1, h2;
                    int sh = e->live - 1;

                    clut_convert(g_shared[sh].pal, g_shared[sh].n, g_shared[sh].flags, g_decode, &h1, &h2);
                    if (h1 != g_shared[sh].h1 || h2 != g_shared[sh].h2) {
                        vram_write(g_decode, (g_shared[sh].clut & 0x3F) * 16, g_shared[sh].clut >> 6, g_shared[sh].n,
                                   1);
                        g_shared[sh].h1 = h1;
                        g_shared[sh].h2 = h2;
                    }
                    g_shared[sh].frame = g_frame;
                }
            }
            return e;
        }
        if (slot == NULL && e->frame != g_frame && e->frame + 2 < g_frame) {
            slot = e; /* not used for a while: its place in the table can go (its VRAM stays taken) */
        }
    }
    for (probe = 0; probe < 4; probe++) {
        k->hash[probe] = tex_hash(k, probe);
    }
    k->frame = g_frame;
    res = tex_upload_any(k);
    if (res < 0) {
        /* VRAM is full: start again (the primitives still waiting in this pass are drawn first) */
        pass_flush();
        vram_reset();
        g_stats.cache_flushes++;
        slot = &g_tex[i];
        res = tex_upload_any(k);
    }
    if (res <= 0) {
        return NULL;
    }
    if (slot == NULL) {
        slot = &g_tex[i];
    }
    *slot = *k;
    slot->used = 1;
    return slot;
}

/* The palette that a CI tile reads: palette p of the TLUT in upper TMEM. */
static uint32_t tlut_addr(int siz, int p) {
    unsigned want = siz == 0 ? 256u + (unsigned)p * 16 : 256u;
    int i;

    for (i = g_ntlut - 1; i >= 0; i--) {
        if (want >= g_tlut[i].tmem && want < (unsigned)g_tlut[i].tmem + g_tlut[i].count) {
            return g_tlut[i].src + (want - g_tlut[i].tmem) * 2;
        }
    }
    return 0;
}

static int is_framebuffer(uint32_t a);

/* The texture a tile reads, as a cache key, and its repeat (0: none). 0 if no load fills its part of TMEM. -1 if it
 * reads a framebuffer: the game then draws a frame it drew before as a picture, in strips (a frozen screen behind a
 * menu). The N64's framebuffers are names without RAM here (docs/PS1.md, "Memory"), so there is nothing to read. Until
 * the renderer keeps such a frame in VRAM, those strips are not drawn. */
static int tile_key(int t, TexEntry *k, int *pw, int *ph) {
    const Tile *tl = &g_tile[t];
    const TmemLoad *ld = NULL;
    int i, w, h;
    int bits = 4 << tl->siz;

    for (i = g_nload - 1; i >= 0; i--) {
        if (tl->tmem >= g_load[i].tmem && tl->tmem < g_load[i].tmem + (g_load[i].words ? g_load[i].words : 1)) {
            ld = &g_load[i];
            break;
        }
    }
    if (ld == NULL) {
        return 0;
    }
    if (is_framebuffer(ld->src)) {
        g_stats.fb_reads++;
        return -1;
    }
    w = ((tl->lrs - tl->uls) >> 2) + 1;
    h = ((tl->lrt - tl->ult) >> 2) + 1;
    if (tl->masks && (1 << tl->masks) < w) {
        w = 1 << tl->masks;
    }
    if (tl->maskt && (1 << tl->maskt) < h) {
        h = 1 << tl->maskt;
    }
    if (w <= 0 || h <= 0 || w > 256 || h > 256) {
        return 0;
    }
    memset(k, 0, sizeof(*k));
    k->fmt = tl->fmt;
    k->siz = tl->siz;
    k->w = (uint16_t)w;
    k->h = (uint16_t)h;
    if (ld->block) {
        k->stride = tl->line * 8u;
        if (k->stride == 0) {
            k->stride = (uint32_t)(w * bits) / 8;
        }
        k->src = ld->src + (tl->tmem - ld->tmem) * 8u;
        if (ld->swap_odd) {
            k->flags |= TEX_FLAG_SWAP;
        }
    } else {
        unsigned line = tl->line ? tl->line : 1;

        k->stride = ld->stride;
        k->src = ld->src + ((tl->tmem - ld->tmem) / line) * ld->stride;
    }
    /* With the palette on (the other modes' TLUT type), the RDP looks every 4- or 8-bit texel up in it, whatever
     * format the tile names: the game's pictures and its text are loaded as IA and drawn through a palette. */
    if (tl->siz <= 1 && (tl->fmt == 2 || tl->fmt == 0 || ((g_oth_h >> 14) & 3) != 0)) {
        k->fmt = 2;
        k->pal = tlut_addr(tl->siz, tl->palette);
        if (((g_oth_h >> 14) & 3) == 3) {
            k->flags |= TEX_FLAG_IA16PAL;
        }
    }
    if (alpha_cut()) {
        k->flags |= TEX_FLAG_CUT;
    }
    if (blended()) {
        k->flags |= TEX_FLAG_STP;
    }
    *pw = (tl->masks && !(tl->cms & 2)) ? 1 << tl->masks : 0;
    *ph = (tl->maskt && !(tl->cmt & 2)) ? 1 << tl->maskt : 0;
    return 1;
}

/* ---------------------------------------------------------------------------------------------------------------
 * Primitives. */

typedef struct {
    int32_t x, y; /* pixels, the N64's screen */
    int32_t s, t; /* texels, 16.16, relative to the tile */
    uint8_t r, g, b, a;
} SVtx;

typedef struct {
    const TexEntry *tex;
    int period_s, period_t; /* the repeat, in texels; 0: clamps */
    int semi, abr;
    int gouraud;
    int depth; /* bucket, or -1 in order */
} Style;

/* The texture window word (GP0 0xE2) that repeats a period pw x ph at (u0, v0); 0 for an axis that does not repeat. */
static uint32_t twin_word(int pw, int ph, int u0, int v0) {
    uint32_t w = 0xE2000000u;

    if (pw > 0 && pw < 256) {
        w |= (uint32_t)((~(pw / 8 - 1)) & 0x1F) | (uint32_t)((u0 / 8) & 0x1F) << 10;
    }
    if (ph > 0 && ph < 256) {
        w |= (uint32_t)((~(ph / 8 - 1)) & 0x1F) << 5 | (uint32_t)((v0 / 8) & 0x1F) << 15;
    }
    return w;
}

/* Shifts n texture coordinates (16.16) by whole periods so the smallest lies in the texture; 1 when they still run
 * past it (then the texture window repeats it). */
static inline __attribute__((always_inline)) int wrap_coords(int32_t *c, int n, int period, int size) {
    int32_t lo = c[0], hi = c[0], k;
    int i;

    if (period < 8) {
        return 0;
    }
    for (i = 1; i < n; i++) {
        if (c[i] < lo) {
            lo = c[i];
        }
        if (c[i] > hi) {
            hi = c[i];
        }
    }
    if ((uint32_t)(lo >> 16) < (uint32_t)period) {
        return (hi >> 16) > size; /* the usual case: already in the first period */
    }
    if ((period & (period - 1)) == 0) {
        k = (lo >> 16) >> (31 - clz32((uint32_t)period)); /* a power of two: no division */
    } else {
        k = (lo >> 16) / period;
        if (lo < 0 && ((lo >> 16) % period) != 0) {
            k--;
        }
    }
    k = (k * period) << 16;
    for (i = 0; i < n; i++) {
        c[i] -= k;
    }
    hi -= k;
    return (hi >> 16) > size;
}

static uint32_t xy_word(int32_t x, int32_t y) {
    return ((uint32_t)(y & 0xFFFF) << 16) | (uint32_t)((x + SCREEN_X0) & 0xFFFF);
}

static uint32_t rgb_word(int r, int g, int b) {
    return (uint32_t)r | (uint32_t)g << 8 | (uint32_t)b << 16;
}

/* A texture coordinate on the PS1: clamped to the texture unless a window repeats it, moved to its place in the page. */
static uint32_t uv_byte(int32_t c, int size, int origin, int window) {
    int32_t v = c >> 16;

    if (!window) {
        v = v < 0 ? 0 : v > size ? size : v;
    }
    v += origin;
    return (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v);
}

/* One triangle on the PS1's GPU. */
static void draw_tri(const SVtx *v0, const SVtx *v1, const SVtx *v2, const Style *st) {
    const SVtx *v[3] = {v0, v1, v2};
    uint32_t *p;
    int i, idx;
    int textured = st->tex != NULL;
    int window = 0;
    uint32_t code;
    int32_t us[3], ts[3];

    if (textured) {
        for (i = 0; i < 3; i++) {
            us[i] = v[i]->s;
            ts[i] = v[i]->t;
        }
        window |= wrap_coords(us, 3, st->period_s, st->tex->w);
        window |= wrap_coords(ts, 3, st->period_t, st->tex->h);
        if (!window) {
            /* the usual triangle, straight into its packet: textured, no texture window. Its own tpage word sets
             * the page and the blend; dithering stays on from the frame's other drawing-mode words. */
            const TexEntry *tx = st->tex;
            int tw = tx->w, th = tx->h;
            uint32_t uv[3];

            for (i = 0; i < 3; i++) {
                int32_t a = us[i] >> 16, b = ts[i] >> 16;

                a = (a < 0 ? 0 : a > tw ? tw : a) + tx->u0;
                b = (b < 0 ? 0 : b > th ? th : b) + tx->v0;
                uv[i] = (uint32_t)(a > 255 ? 255 : a) | (uint32_t)(b > 255 ? 255 : b) << 8;
            }
            code = (st->gouraud ? 0x34u : 0x24u) | (st->semi ? 2u : 0u);
            p = pkt_alloc(st->gouraud ? 9 : 7);
            if (p == NULL) {
                return;
            }
            p[1] = rgb_word(v0->r, v0->g, v0->b) | code << 24;
            p[2] = xy_word(v0->x, v0->y);
            p[3] = uv[0] | (uint32_t)tx->clut << 16;
            if (st->gouraud) {
                p[4] = rgb_word(v1->r, v1->g, v1->b);
                p[5] = xy_word(v1->x, v1->y);
                p[6] = uv[1] | (uint32_t)(tx->tpage | (st->abr << 5)) << 16;
                p[7] = rgb_word(v2->r, v2->g, v2->b);
                p[8] = xy_word(v2->x, v2->y);
                p[9] = uv[2];
                p[0] = (9u << 24) | 0xFFFFFF;
            } else {
                p[4] = xy_word(v1->x, v1->y);
                p[5] = uv[1] | (uint32_t)(tx->tpage | (st->abr << 5)) << 16;
                p[6] = xy_word(v2->x, v2->y);
                p[7] = uv[2];
                p[0] = (7u << 24) | 0xFFFFFF;
            }
            emit(p, st->depth);
            g_stats.triangles++;
            return;
        }
    }
    p = pkt_alloc(12);
    if (p == NULL) {
        return;
    }
    idx = 1;
    /* the drawing mode first: semi-transparency's mode (untextured primitives take it from here) and dithering */
    p[idx++] = 0xE1000000u | 0x200u | (textured ? (st->tex->tpage & 0x1FFu) : 0) | ((uint32_t)st->abr << 5);
    if (window) {
        p[idx++] = twin_word(st->period_s, st->period_t, st->tex->u0, st->tex->v0);
    }
    code = textured ? (st->gouraud ? 0x34 : 0x24) : (st->gouraud ? 0x30 : 0x20);
    if (st->semi) {
        code |= 2;
    }
    for (i = 0; i < 3; i++) {
        if (i == 0 || st->gouraud) {
            p[idx++] = rgb_word(v[i]->r, v[i]->g, v[i]->b) | (i == 0 ? code << 24 : 0);
        }
        p[idx++] = xy_word(v[i]->x, v[i]->y);
        if (textured) {
            uint32_t uv = uv_byte(us[i], st->tex->w, st->tex->u0, window) |
                          uv_byte(ts[i], st->tex->h, st->tex->v0, window) << 8;

            if (i == 0) {
                uv |= (uint32_t)st->tex->clut << 16;
            } else if (i == 1) {
                uv |= (uint32_t)(st->tex->tpage | (st->abr << 5)) << 16;
            }
            p[idx++] = uv;
        }
    }
    if (window) {
        p[idx++] = 0xE2000000u;
    }
    p[0] = ((uint32_t)(idx - 1) << 24) | 0xFFFFFF;
    g_ap = p + idx; /* the packet's unused words go back */
    emit(p, st->depth);
    g_stats.triangles++;
}

/* The colour of a screen vertex from its shade, by the combiner. */
static void shade_vtx(SVtx *o, int r, int g, int b, int textured) {
    int c[3] = {r, g, b};
    uint8_t *dst[3] = {&o->r, &o->g, &o->b};
    int ch;

    for (ch = 0; ch < 3; ch++) {
        int32_t k, l;

        comb_eval(ch, c[ch], &k, &l);
        /* textured: the PS1 modulates by colour / 128 */
        *dst[ch] = (uint8_t)(textured ? clamp8((k + l / 2) >> 1) : clamp8(l));
    }
}

/* The style of a run of triangles: texture, blending and depth. 0 when they are not drawn at all. */
static int style_for_tris(Style *st, int alpha) {
    memset(st, 0, sizeof(*st));
    comb_update();
    st->gouraud = (g_geom & G_SHADING_SMOOTH) != 0;
    st->depth = z_test() ? 0 : -1;
    if (blended() && alpha < 248) {
        if (alpha < 8) {
            return 0;
        }
        st->semi = 1;
        st->abr = 0; /* half and half */
    }
    if (g_comb.textured && g_tex_on) {
        TexEntry k;

        int have = tile_key(g_tex_tile, &k, &st->period_s, &st->period_t);

        if (have < 0) {
            return 0;
        }
        if (have) {
            st->tex = tex_get(&k);
        }
    }
    return 1;
}

/* A clipped polygon's vertex. */
typedef struct {
    int32_t x, y, z, w, s, t;
    int32_t r, g, b, a;
} CVtx;

static int32_t lerp32(int32_t a, int32_t b, int32_t f) {
    return a + (int32_t)(((int64_t)(b - a) * f) >> 16);
}

static void cv_lerp(CVtx *o, const CVtx *a, const CVtx *b, int32_t f) {
    o->x = lerp32(a->x, b->x, f);
    o->y = lerp32(a->y, b->y, f);
    o->z = lerp32(a->z, b->z, f);
    o->w = lerp32(a->w, b->w, f);
    o->s = lerp32(a->s, b->s, f);
    o->t = lerp32(a->t, b->t, f);
    o->r = lerp32(a->r, b->r, f);
    o->g = lerp32(a->g, b->g, f);
    o->b = lerp32(a->b, b->b, f);
    o->a = lerp32(a->a, b->a, f);
}

/* How far a vertex is inside plane i (>= 0 inside): the guard band's four sides, then the near plane. */
static int32_t plane_dist(const CVtx *v, int i) {
    switch (i) {
    case 0: return 2 * v->w + v->x;
    case 1: return 2 * v->w - v->x;
    case 2: return 2 * v->w + v->y;
    case 3: return 2 * v->w - v->y;
    default: return v->w + v->z - 16; /* a little inside, so w stays positive */
    }
}

static int clip_poly(const CVtx *in, int n, CVtx *out, int plane) {
    int i, m = 0;

    for (i = 0; i < n; i++) {
        const CVtx *a = &in[i], *b = &in[(i + 1) % n];
        int32_t da = plane_dist(a, plane), db = plane_dist(b, plane);

        if (da >= 0) {
            out[m++] = *a;
        }
        if ((da >= 0) != (db >= 0)) {
            int32_t f = (int32_t)(((int64_t)da << 16) / ((int64_t)da - db));

            cv_lerp(&out[m++], a, b, f);
        }
    }
    return m;
}

/* The screen position of a clipped vertex (inside the guard band, w > 0). */
static void cv_screen(SVtx *o, const CVtx *c) {
    int32_t qx = div16(c->x, c->w), qy = div16(c->y, c->w);
    int32_t sx = g_vp_trans[0] + (int32_t)(((int64_t)qx * g_vp_scale[0]) >> 16);
    int32_t sy = g_vp_trans[1] - (int32_t)(((int64_t)qy * g_vp_scale[1]) >> 16);

    o->x = (sx + 2) >> 2;
    o->y = (sy + 2) >> 2;
}

/* Texture coordinates (10.5) as texels of the tile (16.16). */
static void tex_coords(SVtx *o, int32_t s, int32_t t, int tile) {
    const Tile *tl = &g_tile[tile];
    int32_t ss = s * 2048 - (int32_t)tl->uls * 16384;
    int32_t tt = t * 2048 - (int32_t)tl->ult * 16384;

    if (tl->shifts) {
        ss = tl->shifts <= 10 ? ss >> tl->shifts : ss << (16 - tl->shifts);
    }
    if (tl->shiftt) {
        tt = tl->shiftt <= 10 ? tt >> tl->shiftt : tt << (16 - tl->shiftt);
    }
    o->s = ss;
    o->t = tt;
}

static int signed_area(const SVtx *a, const SVtx *b, const SVtx *c) {
    return (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x);
}

static uint32_t g_style_gen;
static Style g_style;
static int g_style_ok, g_style_alpha;

static void tri(unsigned i0, unsigned i1, unsigned i2) {
    const Vtx32 *v[3];
    SVtx sv[10];
    Style st;
    int n = 3, i, cull, textured, alpha;
    int flat_r, flat_g, flat_b;
    uint8_t clip;

    if (i0 >= 64 || i1 >= 64 || i2 >= 64 || !g_draw_ok) {
        return;
    }
    v[0] = &g_vtx[i0];
    v[1] = &g_vtx[i1];
    v[2] = &g_vtx[i2];
    g_stats.tri_cmds++;
    if (v[0]->out & v[1]->out & v[2]->out) {
        g_stats.tri_away++;
        return;
    }
    cull = (int)(g_geom & (G_CULL_FRONT | G_CULL_BACK));
    clip = v[0]->clip | v[1]->clip | v[2]->clip;
    if (clip == 0 && cull) {
        /* a face turned away goes before anything is worked out for it (the same test as below) */
        int area = (v[1]->sx - v[0]->sx) * (v[2]->sy - v[0]->sy) - (v[1]->sy - v[0]->sy) * (v[2]->sx - v[0]->sx);

        if (area == 0 || ((cull & G_CULL_BACK) && area > 0) || ((cull & G_CULL_FRONT) && area < 0)) {
            g_stats.tri_away++;
            return;
        }
        cull = 0;
    }
    comb_update();
    /* The style is the same for every triangle until a command changes the RDP's state (gfx_dl_run counts those in
     * g_state_gen) or the texture cache starts again: working it out finds the texture in the cache each time. */
    alpha = g_comb_alpha_same >= 0 ? g_comb_alpha_same : comb_alpha(v[0]->a);
    if (g_style_gen != g_state_gen || g_style_alpha != alpha) {
        g_style_ok = style_for_tris(&g_style, alpha);
        g_style_gen = g_state_gen;
        g_style_alpha = alpha;
    }
    if (!g_style_ok) {
        return;
    }
    st = g_style;
    textured = st.tex != NULL;
    if (clip == 0) {
        for (i = 0; i < 3; i++) {
            sv[i].x = v[i]->sx;
            sv[i].y = v[i]->sy;
            if (textured) {
                Vtx32 *m = (Vtx32 *)v[i];

                if (m->tex_key != g_state_gen) {
                    tex_coords(&sv[i], m->s, m->t, g_tex_tile);
                    m->ts = sv[i].s;
                    m->tt = sv[i].t;
                    m->tex_key = g_state_gen;
                } else {
                    sv[i].s = m->ts;
                    sv[i].t = m->tt;
                }
            }
            sv[i].r = v[i]->r;
            sv[i].g = v[i]->g;
            sv[i].b = v[i]->b;
            sv[i].a = v[i]->a;
        }
    } else {
        CVtx a[10], b[10];
        int pl;

        for (i = 0; i < 3; i++) {
            a[i].x = v[i]->x;
            a[i].y = v[i]->y;
            a[i].z = v[i]->z;
            a[i].w = v[i]->w;
            a[i].s = v[i]->s << 8;
            a[i].t = v[i]->t << 8;
            a[i].r = v[i]->r << 8;
            a[i].g = v[i]->g << 8;
            a[i].b = v[i]->b << 8;
            a[i].a = v[i]->a << 8;
        }
        for (pl = 4; pl >= 0 && n >= 3; pl--) {
            if (clip & (pl == 4 ? 16 : 1 << pl)) {
                n = clip_poly(a, n, b, pl);
                memcpy(a, b, sizeof(CVtx) * (size_t)n);
            }
        }
        if (n < 3) {
            return;
        }
        for (i = 0; i < n; i++) {
            cv_screen(&sv[i], &a[i]);
            if (textured) {
                tex_coords(&sv[i], a[i].s >> 8, a[i].t >> 8, g_tex_tile);
            }
            sv[i].r = (uint8_t)clamp8(a[i].r >> 8);
            sv[i].g = (uint8_t)clamp8(a[i].g >> 8);
            sv[i].b = (uint8_t)clamp8(a[i].b >> 8);
            sv[i].a = (uint8_t)clamp8(a[i].a >> 8);
        }
    }
    if (cull) {
        int area = signed_area(&sv[0], &sv[1], &sv[2]);

        /* the screen's y runs down, so a face that is counter-clockwise in the model (the front) has area < 0 */
        if (area == 0 || ((cull & G_CULL_BACK) && area > 0) || ((cull & G_CULL_FRONT) && area < 0)) {
            return;
        }
    }
    if (st.depth >= 0) {
        int d = (depth_of(v[0]->w) + depth_of(v[1]->w) + depth_of(v[2]->w)) / 3;

        if ((g_oth_l & 0xC00) == 0xC00) {
            d -= 2; /* a decal is drawn over its surface */
        } else if (st.semi) {
            d -= 1;
        }
        st.depth = d < 0 ? 0 : d;
    }
    if (clip == 0 && st.gouraud) {
        /* a vertex is in several triangles: its colour by the combiner is worked out once, until a command changes
         * the state (g_state_gen) or loads another vertex in its place */
        uint32_t key = (g_state_gen << 1) | (uint32_t)textured;

        for (i = 0; i < 3; i++) {
            Vtx32 *m = (Vtx32 *)v[i];

            if (m->shade_key != key) {
                SVtx t;

                if (g_comb.shade_alpha) {
                    shade_vtx(&t, m->a, m->a, m->a, textured);
                } else {
                    shade_vtx(&t, m->r, m->g, m->b, textured);
                }
                m->sr = t.r;
                m->sg = t.g;
                m->sb = t.b;
                m->shade_key = key;
            }
            sv[i].r = m->sr;
            sv[i].g = m->sg;
            sv[i].b = m->sb;
        }
    } else {
        if (g_comb.shade_alpha) {
            for (i = 0; i < n; i++) {
                sv[i].r = sv[i].g = sv[i].b = sv[i].a;
            }
        }
        flat_r = sv[0].r;
        flat_g = sv[0].g;
        flat_b = sv[0].b;
        for (i = 0; i < n; i++) {
            if (st.gouraud) {
                shade_vtx(&sv[i], sv[i].r, sv[i].g, sv[i].b, textured);
            } else {
                shade_vtx(&sv[i], flat_r, flat_g, flat_b, textured);
            }
        }
    }
    for (i = 1; i + 1 < n; i++) {
        draw_tri(&sv[0], &sv[i], &sv[i + 1], &st);
    }
}

/* A plain rectangle: x1 and y1 exclusive, in pixels of the N64's screen. */
static void draw_tile(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int r, int g, int b, int semi) {
    uint32_t *p = pkt_alloc(4);

    if (p == NULL) {
        return;
    }
    p[1] = 0xE1000200u;
    p[2] = (semi ? 0x62000000u : 0x60000000u) | rgb_word(r, g, b);
    p[3] = xy_word(x0, y0);
    p[4] = ((uint32_t)(y1 - y0) << 16) | (uint32_t)(x1 - x0);
    emit(p, -1);
    g_stats.rects++;
}

/* A rectangle (FILLRECT, TEXRECT): x0..x1, y0..y1 in pixels of the N64's screen, x1 and y1 exclusive; for a texture,
 * its tile, the first texel (s, t, 10.5) and the steps per pixel (5.10). */
static void draw_rect(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int tile, int32_t s, int32_t t, int32_t dsdx,
                      int32_t dtdy, int flip, int textured_cmd) {
    uint32_t *p;
    Style st;
    int alpha, r, g, b, i, window = 0;
    int copy = cycle_type() == 2;

    if (!g_draw_ok) {
        return;
    }
    if (copy) {
        dsdx >>= 2; /* copy mode steps four texels a clock */
    }
    if (x0 < g_sc_x0) {
        if (textured_cmd) {
            if (flip) {
                t += ((g_sc_x0 - x0) * dtdy) >> 5;
            } else {
                s += ((g_sc_x0 - x0) * dsdx) >> 5;
            }
        }
        x0 = g_sc_x0;
    }
    if (y0 < g_sc_y0) {
        if (textured_cmd) {
            if (flip) {
                s += ((g_sc_y0 - y0) * dsdx) >> 5;
            } else {
                t += ((g_sc_y0 - y0) * dtdy) >> 5;
            }
        }
        y0 = g_sc_y0;
    }
    if (x1 > g_sc_x1) {
        x1 = g_sc_x1;
    }
    if (y1 > g_sc_y1) {
        y1 = g_sc_y1;
    }
    if (x1 <= x0 || y1 <= y0) {
        return;
    }
    if (cycle_type() == 3) { /* fill mode: the fill colour */
        uint16_t c = (uint16_t)(g_fill >> 16);

        draw_tile(x0, y0, x1, y1, ((c >> 11) & 31) << 3, ((c >> 6) & 31) << 3, ((c >> 1) & 31) << 3, 0);
        return;
    }
    memset(&st, 0, sizeof(st));
    st.depth = -1;
    comb_update();
    alpha = copy ? 255 : comb_alpha(255);
    if (blended() && alpha < 248) {
        if (alpha < 8) {
            return;
        }
        st.semi = 1;
    }
    if (textured_cmd && (copy || g_comb.textured)) {
        TexEntry key;

        int have = tile_key(tile, &key, &st.period_s, &st.period_t);

        if (have < 0) {
            return;
        }
        if (have) {
            st.tex = tex_get(&key);
        }
    }
    if (copy) {
        r = g = b = 128;
    } else {
        int32_t kk[3], ll[3];
        int ch;

        for (ch = 0; ch < 3; ch++) {
            comb_eval(ch, 255, &kk[ch], &ll[ch]);
        }
        if (st.tex) {
            r = clamp8((kk[0] + ll[0] / 2) >> 1);
            g = clamp8((kk[1] + ll[1] / 2) >> 1);
            b = clamp8((kk[2] + ll[2] / 2) >> 1);
        } else {
            r = clamp8(ll[0]);
            g = clamp8(ll[1]);
            b = clamp8(ll[2]);
        }
    }
    if (st.tex == NULL) {
        draw_tile(x0, y0, x1, y1, r, g, b, st.semi);
        return;
    }
    {
        const Tile *tl = &g_tile[tile];
        int32_t cs[4], ct[4]; /* s, t of the four corners (16.16 texels, relative to the tile) */
        int32_t s0 = s * 2048 - (int32_t)tl->uls * 16384;
        int32_t t0 = t * 2048 - (int32_t)tl->ult * 16384;
        int32_t ds = dsdx * 64, dt = dtdy * 64; /* 5.10 to 16.16 */
        int32_t w = x1 - x0, h = y1 - y0;

        if (!flip) {
            cs[0] = s0;          ct[0] = t0;
            cs[1] = s0 + ds * w; ct[1] = t0;
            cs[2] = s0;          ct[2] = t0 + dt * h;
            cs[3] = s0 + ds * w; ct[3] = t0 + dt * h;
        } else {
            cs[0] = s0;          ct[0] = t0;
            cs[1] = s0;          ct[1] = t0 + dt * w;
            cs[2] = s0 + ds * h; ct[2] = t0;
            cs[3] = s0 + ds * h; ct[3] = t0 + dt * w;
        }
        window |= wrap_coords(cs, 4, st.period_s, st.tex->w);
        window |= wrap_coords(ct, 4, st.period_t, st.tex->h);
        p = pkt_alloc(12);
        if (p == NULL) {
            return;
        }
        i = 1;
        p[i++] = 0xE1000200u | (st.tex->tpage & 0x1FFu) | ((uint32_t)st.abr << 5);
        if (window) {
            p[i++] = twin_word(st.period_s, st.period_t, st.tex->u0, st.tex->v0);
        }
        p[i++] = (copy ? 0x2D000000u : 0x2C000000u) | (st.semi ? 0x02000000u : 0) | rgb_word(r, g, b);
        p[i++] = xy_word(x0, y0);
        p[i++] = uv_byte(cs[0], st.tex->w, st.tex->u0, window) | uv_byte(ct[0], st.tex->h, st.tex->v0, window) << 8 |
                 (uint32_t)st.tex->clut << 16;
        p[i++] = xy_word(x1, y0);
        p[i++] = uv_byte(cs[1], st.tex->w, st.tex->u0, window) | uv_byte(ct[1], st.tex->h, st.tex->v0, window) << 8 |
                 (uint32_t)(st.tex->tpage | (st.abr << 5)) << 16;
        p[i++] = xy_word(x0, y1);
        p[i++] = uv_byte(cs[2], st.tex->w, st.tex->u0, window) | uv_byte(ct[2], st.tex->h, st.tex->v0, window) << 8;
        p[i++] = xy_word(x1, y1);
        p[i++] = uv_byte(cs[3], st.tex->w, st.tex->u0, window) | uv_byte(ct[3], st.tex->h, st.tex->v0, window) << 8;
        if (window) {
            p[i++] = 0xE2000000u;
        }
        p[0] = ((uint32_t)(i - 1) << 24) | 0xFFFFFF;
        g_ap = p + i;
        emit(p, -1);
        g_stats.rects++;
    }
}

/* The drawing area (GP0 0xE3, 0xE4) for the scissor, in VRAM. */
static void set_area(void) {
    uint32_t *p = pkt_alloc(2);
    int x0 = g_fb_x + SCREEN_X0 + g_sc_x0, y0 = g_fb_y + g_sc_y0;
    int x1 = g_fb_x + SCREEN_X0 + g_sc_x1 - 1, y1 = g_fb_y + g_sc_y1 - 1;

    if (p == NULL) {
        return;
    }
    p[1] = 0xE3000000u | (uint32_t)(x0 & 0x3FF) | (uint32_t)(y0 & 0x3FF) << 10;
    p[2] = 0xE4000000u | (uint32_t)(x1 & 0x3FF) | (uint32_t)(y1 & 0x3FF) << 10;
    emit(p, -1);
}

/* ---------------------------------------------------------------------------------------------------------------
 * The commands. */

static void cmd_mtx(uint32_t w0, uint32_t w1) {
    unsigned param = (w0 & 0xFF) ^ 1; /* F3DEX2 stores G_MTX_PUSH inverted */
    Mat m;

    mtx_read(&m, (const uint32_t *)seg_addr(w1));
    if (param & 4) { /* the projection */
        if (param & 2) {
            g_proj = m;
        } else {
            mtx_mul(&g_proj, &m, &g_proj);
        }
    } else {
        if ((param & 1) && g_mv_sp + 1 < MTX_STACK) {
            g_mv[g_mv_sp + 1] = g_mv[g_mv_sp];
            g_mv_sp++;
        }
        if (param & 2) {
            g_mv[g_mv_sp] = m;
        } else {
            mtx_mul(&g_mv[g_mv_sp], &m, &g_mv[g_mv_sp]);
        }
        g_lights_dirty = 1;
    }
    g_mvp_dirty = 1;
}

static void cmd_moveword(uint32_t w0, uint32_t w1) {
    unsigned index = (w0 >> 16) & 0xFF;
    unsigned offset = w0 & 0xFFFF;

    switch (index) {
    case 0x02: /* G_MW_NUMLIGHT */
        g_numlights = (int)(w1 / 24);
        if (g_numlights > 7) {
            g_numlights = 7;
        }
        g_lights_dirty = 1;
        break;
    case 0x06: /* G_MW_SEGMENT */
        g_seg[(offset / 4) & 15] = w1 & 0x1FFFFFFF;
        break;
    case 0x0A: /* G_MW_LIGHTCOL */
        if (offset / 24 < 8 && (offset % 24) == 0) {
            Light *l = &g_light[offset / 24];

            l->col[0] = w1 >> 24;
            l->col[1] = w1 >> 16;
            l->col[2] = w1 >> 8;
        }
        break;
    default: /* the matrix, the clip ratio, fog, the perspective normal: not needed */
        break;
    }
}

static void cmd_movemem(uint32_t w0, uint32_t w1) {
    unsigned index = w0 & 0xFF;
    unsigned offset = ((w0 >> 8) & 0xFF) * 8;
    const uint8_t *src = (const uint8_t *)seg_addr(w1);

    if (index == 8) { /* G_MV_VIEWPORT */
        const int16_t *vp = (const int16_t *)src;
        int i;

        for (i = 0; i < 4; i++) {
            g_vp_scale[i] = vp[i];
            g_vp_trans[i] = vp[4 + i];
        }
    } else if (index == 14) { /* G_MV_MATRIX */
        /* gSPForceMatrix: the combined matrix as it is, until a G_MTX makes another. The game multiplies its own
         * matrices (func_80001EA8) and sends every object's this way; it never sends a G_MTX. */
        mtx_read(&g_mvp, (const uint32_t *)src);
        g_mr_dirty = 1;
        g_mvp_dirty = 0;
    } else if (index == 10) { /* G_MV_LIGHT */
        unsigned slot = offset / 24;
        Light *l;

        if (slot < 2) {
            l = &g_lookat[slot];
        } else if (slot - 2 < 9) {
            l = &g_light[slot - 2];
        } else {
            return;
        }
        l->col[0] = src[0];
        l->col[1] = src[1];
        l->col[2] = src[2];
        l->dir[0] = (int8_t)src[8];
        l->dir[1] = (int8_t)src[9];
        l->dir[2] = (int8_t)src[10];
        g_lights_dirty = 1;
    }
}

static void cmd_othermode(int high, uint32_t w0, uint32_t w1) {
    unsigned len = (w0 & 0xFF) + 1;
    unsigned sft = 32 - len - ((w0 >> 8) & 0xFF);
    uint32_t mask = (len >= 32 ? 0xFFFFFFFFu : ((1u << len) - 1)) << sft;

    if (high) {
        g_oth_h = (g_oth_h & ~mask) | (w1 & mask);
    } else {
        g_oth_l = (g_oth_l & ~mask) | (w1 & mask);
    }
    g_comb_dirty = 1;
}

static void cmd_settile(uint32_t w0, uint32_t w1) {
    Tile *t = &g_tile[(w1 >> 24) & 7];

    t->fmt = (w0 >> 21) & 7;
    t->siz = (w0 >> 19) & 3;
    t->line = (w0 >> 9) & 0x1FF;
    t->tmem = w0 & 0x1FF;
    t->palette = (w1 >> 20) & 0xF;
    t->cmt = (w1 >> 18) & 3;
    t->maskt = (w1 >> 14) & 0xF;
    t->shiftt = (w1 >> 10) & 0xF;
    t->cms = (w1 >> 8) & 3;
    t->masks = (w1 >> 4) & 0xF;
    t->shifts = w1 & 0xF;
}

static void cmd_settilesize(uint32_t w0, uint32_t w1) {
    Tile *t = &g_tile[(w1 >> 24) & 7];

    t->uls = (w0 >> 12) & 0xFFF;
    t->ult = w0 & 0xFFF;
    t->lrs = (w1 >> 12) & 0xFFF;
    t->lrt = w1 & 0xFFF;
}

static void add_load(const TmemLoad *l) {
    int i;

    for (i = 0; i < g_nload; i++) {
        if (g_load[i].tmem == l->tmem) { /* a later load replaces an earlier one at the same place */
            memmove(&g_load[i], &g_load[i + 1], sizeof(TmemLoad) * (size_t)(g_nload - i - 1));
            g_nload--;
            break;
        }
    }
    if (g_nload == MAX_LOADS) {
        memmove(&g_load[0], &g_load[1], sizeof(TmemLoad) * (MAX_LOADS - 1));
        g_nload--;
    }
    g_load[g_nload++] = *l;
}

static void cmd_loadblock(uint32_t w0, uint32_t w1) {
    const Tile *t = &g_tile[(w1 >> 24) & 7];
    unsigned uls = (w0 >> 12) & 0xFFF, ult = w0 & 0xFFF;
    unsigned texels = ((w1 >> 12) & 0xFFF) + 1;
    unsigned dxt = w1 & 0xFFF;
    unsigned bits = 4u << g_timg.siz;
    TmemLoad l;

    l.tmem = t->tmem;
    l.words = (uint16_t)((texels * bits + 63) / 64);
    l.block = 1;
    l.swap_odd = dxt == 0;
    l.src = g_timg.addr + ((ult * g_timg.width + uls) * bits) / 8;
    l.stride = 0;
    add_load(&l);
}

static void cmd_loadtile(uint32_t w0, uint32_t w1) {
    const Tile *t = &g_tile[(w1 >> 24) & 7];
    unsigned uls = ((w0 >> 12) & 0xFFF) >> 2, ult = (w0 & 0xFFF) >> 2;
    unsigned lrt = (w1 & 0xFFF) >> 2;
    unsigned bits = 4u << g_timg.siz;
    TmemLoad l;

    l.tmem = t->tmem;
    l.words = (uint16_t)((t->line ? t->line : 1) * (lrt - ult + 1));
    l.block = 0;
    l.swap_odd = 0;
    l.stride = (g_timg.width * bits) / 8;
    l.src = g_timg.addr + ult * l.stride + (uls * bits) / 8;
    add_load(&l);
}

static void cmd_loadtlut(uint32_t w1) {
    const Tile *t = &g_tile[(w1 >> 24) & 7];
    TlutLoad l;
    int i;

    l.tmem = t->tmem;
    l.count = (uint16_t)(((w1 >> 14) & 0x3FF) + 1);
    l.src = g_timg.addr;
    for (i = 0; i < g_ntlut; i++) {
        if (g_tlut[i].tmem == l.tmem) {
            g_tlut[i] = l;
            return;
        }
    }
    if (g_ntlut == 4) {
        memmove(&g_tlut[0], &g_tlut[1], sizeof(TlutLoad) * 3);
        g_ntlut--;
    }
    g_tlut[g_ntlut++] = l;
}

/* The three framebuffers are VRAM on the PS1, named by addresses 0x80E00000.. (src/psx/psx.ld). */
static int is_framebuffer(uint32_t a) {
    uint32_t p = a & 0x1FFFFFFF;

    return p >= 0x00E00000 && p < 0x00EC0000;
}

/* G_CULLDL: 1 when the vertices v0..v1 are all off the screen on one side. */
static int cull_dl(unsigned v0, unsigned v1) {
    unsigned i;
    uint8_t all = 0x0F;

    for (i = v0; i <= v1 && i < 64; i++) {
        all &= g_vtx[i].out;
    }
    return all != 0;
}

#define DL_STACK 18

static void run_list(const uint32_t *cmd, uint32_t count) {
    const uint32_t *stack[DL_STACK];
    const uint32_t *top_end = cmd + 2 * count;
    int sp = 0;
    uint32_t steps = 0;

    for (;;) {
        uint32_t w0, w1;
        unsigned op;

        if (sp == 0 && count && cmd >= top_end) {
            return;
        }
        w0 = cmd[0];
        w1 = cmd[1];
        op = w0 >> 24;
        cmd += 2;
        g_stats.commands++;
        if (++steps > 400000) {
            return; /* a list that never ends */
        }
        if (op != 0x01 && (op < 0x03 || op > 0x07)) {
            g_state_gen++; /* not a vertex load or a triangle: the triangles' style may change (tri) */
        }
        switch (op) {
        case 0x00: /* G_SPNOOP */
            break;
        case 0x01:
            cmd_vtx(w0, w1);
            break;
        case 0x02:
            cmd_modifyvtx(w0, w1);
            break;
        case 0x03: /* G_CULLDL */
            if (cull_dl((w0 & 0xFFFF) / 2, (w1 & 0xFFFF) / 2)) {
                goto end_dl;
            }
            break;
        case 0x04: { /* G_BRANCH_Z: to the near version (RDPHALF_1) when the vertex is near enough */
            unsigned vi = ((w0 >> 1) & 0x7FF) / 5;

            if (vi < 64 && g_vtx[vi].w > 0 && g_vtx[vi].z <= (int32_t)w1) {
                cmd = (const uint32_t *)seg_addr(g_rdphalf1);
            }
            break;
        }
        case 0x05:
            tri(((w0 >> 16) & 0xFF) / 2, ((w0 >> 8) & 0xFF) / 2, (w0 & 0xFF) / 2);
            break;
        case 0x06:
        case 0x07:
            tri(((w0 >> 16) & 0xFF) / 2, ((w0 >> 8) & 0xFF) / 2, (w0 & 0xFF) / 2);
            tri(((w1 >> 16) & 0xFF) / 2, ((w1 >> 8) & 0xFF) / 2, (w1 & 0xFF) / 2);
            break;
        case 0xD7: /* G_TEXTURE */
            g_tex_sscale = (uint16_t)(w1 >> 16);
            g_tex_tscale = (uint16_t)w1;
            g_tex_tile = (w0 >> 8) & 7;
            g_tex_on = ((w0 >> 1) & 0x7F) != 0;
            break;
        case 0xD8: { /* G_POPMTX */
            int n = (int)(w1 / 64);

            g_mv_sp = n > g_mv_sp ? 0 : g_mv_sp - n;
            g_mvp_dirty = 1;
            g_lights_dirty = 1;
            break;
        }
        case 0xD9: /* G_GEOMETRYMODE */
            g_geom = (g_geom & (w0 & 0xFFFFFF)) | w1;
            break;
        case 0xDA:
            cmd_mtx(w0, w1);
            break;
        case 0xDB:
            cmd_moveword(w0, w1);
            break;
        case 0xDC:
            cmd_movemem(w0, w1);
            break;
        case 0xDE: /* G_DL */
            if (((w0 >> 16) & 0xFF) == 0) {
                if (sp == DL_STACK) {
                    return;
                }
                stack[sp++] = cmd;
            }
            cmd = (const uint32_t *)seg_addr(w1);
            break;
        case 0xDF: /* G_ENDDL */
        end_dl:
            if (sp == 0) {
                return;
            }
            cmd = stack[--sp];
            break;
        case 0xE1: /* G_RDPHALF_1 */
            g_rdphalf1 = w1;
            break;
        case 0xF1: /* G_RDPHALF_2 */
            break;
        case 0xE2:
            cmd_othermode(0, w0, w1);
            break;
        case 0xE3:
            cmd_othermode(1, w0, w1);
            break;
        case 0xEF: /* G_RDPSETOTHERMODE */
            g_oth_h = w0 & 0xFFFFFF;
            g_oth_l = w1;
            g_comb_dirty = 1;
            break;
        case 0xE4:   /* G_TEXRECT */
        case 0xE5: { /* G_TEXRECTFLIP */
            int32_t lrx = (w0 >> 12) & 0xFFF, lry = w0 & 0xFFF;
            int32_t ulx = (w1 >> 12) & 0xFFF, uly = w1 & 0xFFF;
            uint32_t h1 = 0, h2 = 0;
            int extra = cycle_type() >= 2 ? 1 : 0;

            if ((cmd[0] >> 24) == 0xE1) {
                h1 = cmd[1];
                cmd += 2;
            }
            if ((cmd[0] >> 24) == 0xF1) {
                h2 = cmd[1];
                cmd += 2;
            }
            draw_rect(ulx >> 2, uly >> 2, (lrx >> 2) + extra, (lry >> 2) + extra, (int)((w1 >> 24) & 7),
                      (int16_t)(h1 >> 16), (int16_t)h1, (int16_t)(h2 >> 16), (int16_t)h2, op == 0xE5, 1);
            break;
        }
        case 0xE6: case 0xE7: case 0xE8: case 0xE9: /* the syncs */
            break;
        case 0xED: /* G_SETSCISSOR */
            g_sc_x0 = (int)((w0 >> 12) & 0xFFF) >> 2;
            g_sc_y0 = (int)(w0 & 0xFFF) >> 2;
            g_sc_x1 = (int)((w1 >> 12) & 0xFFF) >> 2;
            g_sc_y1 = (int)(w1 & 0xFFF) >> 2;
            if (g_sc_x1 > N64_W) {
                g_sc_x1 = N64_W;
            }
            if (g_sc_y1 > N64_H) {
                g_sc_y1 = N64_H;
            }
            set_area();
            break;
        case 0xEE: /* G_SETPRIMDEPTH */
            break;
        case 0xF0:
            cmd_loadtlut(w1);
            break;
        case 0xF2:
            cmd_settilesize(w0, w1);
            break;
        case 0xF3:
            cmd_loadblock(w0, w1);
            break;
        case 0xF4:
            cmd_loadtile(w0, w1);
            break;
        case 0xF5:
            cmd_settile(w0, w1);
            break;
        case 0xF6: { /* G_FILLRECT */
            int32_t lrx = (w0 >> 12) & 0xFFF, lry = w0 & 0xFFF;
            int32_t ulx = (w1 >> 12) & 0xFFF, uly = w1 & 0xFFF;
            int extra = cycle_type() >= 2 ? 1 : 0;

            draw_rect(ulx >> 2, uly >> 2, (lrx >> 2) + extra, (lry >> 2) + extra, 0, 0, 0, 0, 0, 0, 0);
            break;
        }
        case 0xF7: /* G_SETFILLCOLOR */
            g_fill = w1;
            break;
        case 0xF8: /* G_SETFOGCOLOR */
        case 0xF9: /* G_SETBLENDCOLOR */
            break;
        case 0xFA: /* G_SETPRIMCOLOR */
            g_prim[0] = w1 >> 24;
            g_prim[1] = w1 >> 16;
            g_prim[2] = w1 >> 8;
            g_prim[3] = w1;
            g_prim_lod = w0 & 0xFF;
            g_comb_dirty = 1;
            break;
        case 0xFB: /* G_SETENVCOLOR */
            g_env[0] = w1 >> 24;
            g_env[1] = w1 >> 16;
            g_env[2] = w1 >> 8;
            g_env[3] = w1;
            g_comb_dirty = 1;
            break;
        case 0xFC: /* G_SETCOMBINE */
            g_comb0 = w0 & 0xFFFFFF;
            g_comb1 = w1;
            g_comb_dirty = 1;
            break;
        case 0xFD: /* G_SETTIMG */
            g_timg.fmt = (w0 >> 21) & 7;
            g_timg.siz = (w0 >> 19) & 3;
            g_timg.width = (uint16_t)((w0 & 0xFFF) + 1);
            g_timg.addr = psx_tex_from_stub(seg_addr(w1)); /* texels in SPU RAM (texstore.c) */
            break;
        case 0xFE: /* G_SETZIMG */
            break;
        case 0xFF: /* G_SETCIMG */
            g_cimg = seg_addr(w1);
            g_draw_ok = is_framebuffer(g_cimg);
            break;
        default:
            g_stats.unknown++;
            break;
        }
    }
}

/* ---------------------------------------------------------------------------------------------------------------
 * The frame. */

static void load_row(int x, int y, int n, const uint16_t *data) {
    RECT r;

    setRECT(&r, x, y, n, 1);
    LoadImage(&r, (const uint32_t *)data);
    DrawSync(0);
}

/* The palettes of greys for the intensity formats, once, into the last palette rows. */
static void make_fixed_cluts(void) {
    static uint16_t buf[256];
    int cut, i;

    for (cut = 0; cut < 2; cut++) {
        int flags = cut ? TEX_FLAG_CUT : 0;
        int x16 = 512 + cut * 32;

        for (i = 0; i < 16; i++) {
            buf[i] = grey_ps1(i * 17, i * 17, flags); /* I4: the intensity is the alpha too */
        }
        load_row(x16, 511, 16, buf);
        g_clut_i4[cut] = (uint16_t)getClut(x16, 511);
        for (i = 0; i < 16; i++) {
            buf[i] = grey_ps1((i >> 1) * 36, (i & 1) ? 255 : 0, flags); /* IA4: 3 bits of intensity, 1 of alpha */
        }
        load_row(x16 + 16, 511, 16, buf);
        g_clut_ia4[cut] = (uint16_t)getClut(x16 + 16, 511);
        for (i = 0; i < 256; i++) {
            buf[i] = grey_ps1(i, i, flags);
        }
        load_row(512 + cut * 256, 510, 256, buf);
        g_clut_i8[cut] = (uint16_t)getClut(512 + cut * 256, 510);
        for (i = 0; i < 256; i++) {
            buf[i] = grey_ps1((i >> 4) * 17, (i & 15) * 17, flags); /* IA8: 4 bits each */
        }
        load_row(512 + cut * 256, 509, 256, buf);
        g_clut_ia8[cut] = (uint16_t)getClut(512 + cut * 256, 509);
    }
}

void gfx_dl_init(void) {
    int i;

    vram_reset();
    make_fixed_cluts();
    for (i = 0; i < MTX_STACK; i++) {
        memset(&g_mv[i], 0, sizeof(Mat));
        g_mv[i].m[0][0] = g_mv[i].m[1][1] = g_mv[i].m[2][2] = g_mv[i].m[3][3] = 0x10000;
    }
    g_proj = g_mv[0];
    g_vp_scale[0] = N64_W * 2;
    g_vp_scale[1] = N64_H * 2;
    g_vp_trans[0] = N64_W * 2;
    g_vp_trans[1] = N64_H * 2;
    g_sc_x1 = N64_W;
    g_sc_y1 = N64_H;
    g_tex_sscale = g_tex_tscale = 0xFFFF;
}

void gfx_dl_begin(int x, int y) {
    DrawSync(0); /* the GPU may still be reading the last frame's packets */
    g_fb_x = x;
    g_fb_y = y;
    g_frame++;
    g_ap = g_arena;
    g_aend = g_arena + g_arena_words;
    memset(&g_stats, 0, sizeof(g_stats));
    g_head = pkt_alloc(0);
    g_tail = g_head;
    g_blo = NB;
    g_bhi = -1;
    set_area();
}

void gfx_dl_run(const void *list, uint32_t count) {
    run_list((const uint32_t *)list, count);
    pass_flush();
}

void gfx_dl_arena(void *mem, uint32_t bytes) {
    g_arena = (uint32_t *)mem;
    g_arena_words = bytes / 4;
}

uint32_t *gfx_dl_end(void) {
    pass_flush();
    g_stats.arena_used = (uint32_t)((g_ap - g_arena) * 4);
    g_last_stats = g_stats;
    return g_head;
}

void gfx_dl_stats(GfxDlStats *out) {
    *out = g_last_stats;
}
