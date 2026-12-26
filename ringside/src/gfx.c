/* Drawing: skinned bodies whose joints close, the ring, the crowd and the picture's text, all through the GTE. */
#include <psxapi.h>
#include <psxetc.h>
#include <psxgpu.h>
#include <psxgte.h>
#include <inline_c.h>
#include <hwregs_c.h>
#include "gfx.h"

/* The SDK's loads do not tell the compiler that they read memory: without this it drops what was just written there. */
#define SYNC __asm__ volatile("" ::: "memory")

#define OTN 2048
#define FRONT 1024          /* 0: text. 1..1023: bodies, ropes, posts by depth. From 1024: what is always behind them */
#define PRIM_BYTES 98304
#define NEAR 160

static DISPENV disp[2];
static DRAWENV draw[2];
static uint32_t ot[2][OTN];
static uint8_t prim[2][PRIM_BYTES] __attribute__((aligned(4)));
static uint8_t *pp, *pend;
static uint32_t *o;
static int db, shown;
static MATRIX view;
static VECTOR vt;           /* the world's origin seen from the camera */
static int geom_h;
int cam_pos[3], gfx_cpu, gfx_gpu, gfx_prims;
static uint16_t tp_body[3], cl_body[3], tp_mat, cl_mat, tp_crowd, cl_crowd, tp_misc, cl_misc, tp_hud[3], cl_hud[8];

static const MATRIX light_dir = {{{1800, 3000, 2100}, {-2600, 1200, -2900}, {0, 4096, 0}}, {0, 0, 0}};
static const MATRIX light_flat = {{{2750, 620, 400}, {2680, 650, 420}, {2540, 800, 480}}, {0, 0, 0}};   /* a colour is drawn as it is, a texture at up to twice */
static const MATRIX light_col = {{{1500, 420, 260}, {1460, 440, 280}, {1380, 560, 330}}, {0, 0, 0}};

int isq(uint32_t v) {
    uint32_t r = 0, b = 0x40000000u;
    while (b > v) b >>= 2;
    while (b) {
        if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1;
        b >>= 2;
    }
    return (int)r;
}

/* the angle whose sine goes with y and cosine with x */
int iatan2(int y, int x) {
    int ax = x < 0 ? -x : x, ay = y < 0 ? -y : y, t, a;
    if (!(ax | ay)) return 0;
    while ((ax | ay) > 0x3FFFF) { ax >>= 1; ay >>= 1; }
    t = ax > ay ? (ay << 12) / ax : (ax << 12) / ay;
    a = (512 * t + ((178 * t >> 12) * (4096 - t))) >> 12;
    if (ay > ax) a = 1024 - a;
    if (x < 0) a = 2048 - a;
    return (y < 0 ? -a : a) & 4095;
}

static void upload(const void *data, int x, int y, int w, int h) {
    RECT r;
    setRECT(&r, x, y, w, h);
    LoadImage(&r, (const uint32_t *)data);
    DrawSync(0);
}

static void tex8(const uint8_t *t, const uint8_t *pal, int x, int w, int row, uint16_t *tp, uint16_t *cl) {
    upload(t, x, 0, w, 256);
    upload(pal, 0, 480 + row, 256, 1);
    *tp = getTPage(1, 0, x, 0);
    *cl = getClut(0, 480 + row);
}

static void build_arena(void);
void gfx_init(void) {
    int i;
    ResetGraph(0);
    InitGeom();
    for (i = 0; i < 2; i++) {
        SetDefDispEnv(&disp[i], 0, i * H, W, H);
        SetDefDrawEnv(&draw[i], 0, (1 - i) * H, W, H);
        draw[i].isbg = 1;
        draw[i].dtd = 1;
        setRGB0(&draw[i], 6, 6, 12);
    }
    tex8(tex_buck, tex_buck_pal, 320, 64, 0, &tp_body[0], &cl_body[0]);
    tex8(tex_ref, tex_ref_pal, 448, 64, 2, &tp_body[2], &cl_body[2]);
    tex8(tex_mat, tex_mat_pal, 512, 128, 3, &tp_mat, &cl_mat);
    tex8(tex_crowd, tex_crowd_pal, 640, 128, 4, &tp_crowd, &cl_crowd);
    tex8(tex_misc, tex_misc_pal, 768, 64, 5, &tp_misc, &cl_misc);
    upload(tex_hud, 832, 0, 64, 256);
    upload(pal_hud, 0, 486, 16, 8);
    for (i = 0; i < 3; i++) tp_hud[i] = getTPage(0, i, 832, 0);
    for (i = 0; i < 8; i++) cl_hud[i] = getClut(0, 486 + i);
    gte_SetGeomOffset(W / 2, H / 2);
    build_arena();
    SetDispMask(1);
}

void gfx_begin(void) {
    o = ot[db];
    pp = prim[db];
    pend = pp + PRIM_BYTES - 256;
    ClearOTagR(o, OTN);
}

int gfx_end(void) {
    int n;
    gfx_prims = (int)(pp - prim[db]);
#ifdef STATS
    static int t0;
    gfx_cpu = (TIMER_VALUE(1) - t0) & 0xFFFF;
#endif
    DrawSync(0);
#ifdef STATS
    gfx_gpu = (TIMER_VALUE(1) - t0) & 0xFFFF;
#endif
    /* sixty pictures a second for as long as it keeps up; an even thirty, for a few seconds, when it does not */
    {
        static int late, calm;
        do VSync(0); while (calm && VSync(-1) - shown < 2);
        if (calm) calm--;
        else if (VSync(-1) - shown > 1) { late += 4; if (late > 60) { late = 0; calm = 150; } }
        else if (late) late--;
    }
#ifdef STATS
    TIMER_CTRL(1) = 0x100;
    t0 = TIMER_VALUE(1);
#endif
    n = VSync(-1) - shown;
    shown = VSync(-1);
    PutDispEnv(&disp[db]);
    PutDrawEnv(&draw[db]);
    DrawOTag(o + OTN - 1);
    db ^= 1;
    return n;
}

static void world_matrix(void) {
    MATRIX m = view;
    m.t[0] = vt.vx; m.t[1] = vt.vy; m.t[2] = vt.vz;
    SYNC; gte_SetRotMatrix(&m);
    SYNC; gte_SetTransMatrix(&m);
}

void gfx_camera(int ex, int ey, int ez, int tx, int ty, int tz, int h) {
    int fx = tx - ex, fy = ty - ey, fz = tz - ez, l = isq(fx * fx + fy * fy + fz * fz), hl = isq(fx * fx + fz * fz);
    int rx, rz;
    if (!l) l = 1;
    if (!hl) hl = 1;
    fx = fx * 4096 / l; fy = fy * 4096 / l; fz = fz * 4096 / l;
    rx = -(tz - ez) * 4096 / hl; rz = (tx - ex) * 4096 / hl;   /* forward x up */
    view.m[0][0] = rx; view.m[0][1] = 0; view.m[0][2] = rz;
    view.m[1][0] = (rz * fy) >> 12; view.m[1][1] = (rx * fz - rz * fx) >> 12; view.m[1][2] = -(rx * fy) >> 12;
    view.m[2][0] = fx; view.m[2][1] = fy; view.m[2][2] = fz;
    cam_pos[0] = ex; cam_pos[1] = ey; cam_pos[2] = ez;
    vt.vx = -((view.m[0][0] * ex + view.m[0][2] * ez) >> 12);
    vt.vy = -((view.m[1][0] * ex + view.m[1][1] * ey + view.m[1][2] * ez) >> 12);
    vt.vz = -((view.m[2][0] * ex + view.m[2][1] * ey + view.m[2][2] * ez) >> 12);
    geom_h = h;
    gte_SetGeomScreen(h);
    world_matrix();
}

static void quat_matrix(const int16_t *q, MATRIX *m) {
    int w = q[0], x = q[1], y = q[2], z = q[3];
    int xx = x * x, yy = y * y, zz = z * z, xy = x * y, xz = x * z, yz = y * z, wx = w * x, wy = w * y, wz = w * z;
    m->m[0][0] = 4096 - ((yy + zz) >> 11); m->m[0][1] = (xy - wz) >> 11; m->m[0][2] = (xz + wy) >> 11;
    m->m[1][0] = (xy + wz) >> 11; m->m[1][1] = 4096 - ((xx + zz) >> 11); m->m[1][2] = (yz - wx) >> 11;
    m->m[2][0] = (xz - wy) >> 11; m->m[2][1] = (yz + wx) >> 11; m->m[2][2] = 4096 - ((xx + yy) >> 11);
}

static uint32_t sxy[520], rgbs[520];
static uint32_t szs[520];

/* a soft dark patch on the canvas under a part of a body */
static void shadow(int x, int y, int z, int r) {
    SVECTOR v[4];
    POLY_FT4 *p = (POLY_FT4 *)pp;
    int s = 120 - y / 14, zz[4];
    if (s < 24 || pp > pend) return;
    r += y / 6;
    setVector(&v[0], x - r, 3, z - r); setVector(&v[1], x + r, 3, z - r);
    setVector(&v[2], x - r, 3, z + r); setVector(&v[3], x + r, 3, z + r);
    SYNC; gte_ldv3(&v[0], &v[1], &v[2]);
    gte_rtpt();
    gte_stsxy3(&p->x0, &p->x1, &p->x2);
    gte_stsz3c(zz);
    SYNC; gte_ldv0(&v[3]);
    gte_rtps();
    gte_stsxy(&p->x3);
    if (zz[0] < NEAR || zz[1] < NEAR || zz[2] < NEAR) return;
    setPolyFT4(p);
    setSemiTrans(p, 1);
    setRGB0(p, s, s, s);
    setUVWH(p, 64, 128, 63, 63);
    p->tpage = tp_hud[2];
    p->clut = cl_hud[PAL_SHADE];
    addPrim(o + FRONT + 1, p);
    pp += sizeof(*p);
}

/* one bone's flat triangles: those that face us are lit, once each, and drawn in the console's cheapest way */
static int flat_tris(const Tri *t, const Tri *e) {
    for (; t < e; t++) {
        uint32_t *p = (uint32_t *)pp;
        uint32_t a = *(uint32_t *)((uint8_t *)sxy + t->i[0]), b = *(uint32_t *)((uint8_t *)sxy + t->i[1]), c = *(uint32_t *)((uint8_t *)sxy + t->i[2]);
        int area, z;
        gte_ldsxy3(a, b, c);
        gte_nclip();
        gte_stopz(&area);
        if (area <= 0) continue;
        z = (int)((*(uint32_t *)((uint8_t *)szs + t->i[0]) + *(uint32_t *)((uint8_t *)szs + t->i[1]) + *(uint32_t *)((uint8_t *)szs + t->i[2])) * 21 >> 10) - t->up;
        if (z < 12) continue;
        if (z > 1023) z = 1023;
        SYNC; gte_ldrgb(&t->rgb);
        gte_ldv0((const SVECTOR *)t->n);
        gte_nccs();
        gte_strgb(&p[1]);
        p[2] = a; p[3] = b; p[4] = c;
        SYNC;
        p[0] = 4u << 24 | (o[z] & 0xFFFFFF);
        o[z] = (uint32_t)p & 0xFFFFFF;
        pp += 20;
        if (pp > pend) return 0;
    }
    return 1;
}

void gfx_body(int model, const Pose *ps) {
    const Model *m = &models[model];
    /* the matrices live in the scratchpad, which is as fast as a register's neighbour */
    typedef struct { MATRIX rot[BONES], local, s, lm; int pos[BONES][3]; } Fast;
    Fast *const f = (Fast *)0x1F800000;
    MATRIX *const rot = f->rot;
    int (*const pos)[3] = f->pos;
    int b, i;
    const Quad *q = m->q, *qe = q + m->nq;
    uint32_t t0 = (uint32_t)cl_body[model] << 16, t1 = (uint32_t)tp_body[model] << 16;
    const int tiny = model == 2 ? 0x7FFFFFFF : 14;
    static const uint8_t shade_bone[4] = {0, 9, 12, 1};

    quat_matrix(ps->q[0], &rot[0]);
    pos[0][0] = ps->p[0]; pos[0][1] = ps->p[1]; pos[0][2] = ps->p[2];
    for (b = 1; b < BONES; b++) {
        const Bone *bn = &bones[b];
        const MATRIX *r = &rot[bn->parent];
        quat_matrix(ps->q[b], &f->local);
        MulMatrix0((MATRIX *)r, &f->local, &rot[b]);
        for (i = 0; i < 3; i++)
            pos[b][i] = pos[bn->parent][i] + ((r->m[i][0] * bn->off[0] + r->m[i][1] * bn->off[1] + r->m[i][2] * bn->off[2]) >> 12);
    }
    world_matrix();
    for (i = 0; i < 4; i++) {
        b = shade_bone[i];
        if (i && model == 2) break;
        if (b == 1) {   /* the chest's only when it is not above the hips */
            int dx = pos[1][0] - pos[0][0], dz = pos[1][2] - pos[0][2];
            if (dx * dx + dz * dz < 120 * 120) break;
        }
        shadow(pos[b][0], pos[b][1], pos[b][2], b <= 1 ? 300 : 170);
    }
    SYNC; gte_SetColorMatrix(m->t ? &light_flat : &light_col);
    if (m->t) gte_SetBackColor(122, 122, 134);
    else gte_SetBackColor(60, 60, 68);
    {
        CVECTOR code = {0, 0, 0, 0x3C};
        SYNC; gte_ldrgb(&code);   /* NCT copies the code into each colour: a shaded, textured four-pointed polygon */
    }
    for (b = 0; b < BONES; b++) {
        int dx = pos[b][0] - cam_pos[0], dy = pos[b][1] - cam_pos[1], dz = pos[b][2] - cam_pos[2];
        MulMatrix0(&view, &rot[b], &f->s);
        for (i = 0; i < 3; i++) f->s.t[i] = (view.m[i][0] * dx + view.m[i][1] * dy + view.m[i][2] * dz) >> 12;
        MulMatrix0((MATRIX *)&light_dir, &rot[b], &f->lm);
        SYNC; gte_SetRotMatrix(&f->s);
        SYNC; gte_SetTransMatrix(&f->s);
        SYNC; gte_SetLightMatrix(&f->lm);
        for (i = m->first[b]; i < m->first[b + 1]; i += 3) {
            SYNC; gte_ldv3c(&m->v[i]);
            gte_rtpt();
            gte_stsxy3c(&sxy[i]);
            gte_stsz3c(&szs[i]);
            if (m->t) continue;
            SYNC; gte_ldv3c(&m->n[i]);
            gte_nct();
            gte_strgb3(&rgbs[i], &rgbs[i + 1], &rgbs[i + 2]);
        }
        if (m->t && !flat_tris(m->t + m->tfirst[b], m->t + m->tfirst[b + 1])) return;
    }
    for (; q < qe; q++) {
        uint32_t *p = (uint32_t *)pp;
        uint32_t a = *(uint32_t *)((uint8_t *)sxy + q->i[0]), bb = *(uint32_t *)((uint8_t *)sxy + q->i[1]);
        uint32_t c = *(uint32_t *)((uint8_t *)sxy + q->i[2]);
        int area, z;
        gte_ldsxy3(a, bb, c);
        gte_nclip();
        gte_stopz(&area);
        if (area <= 0) continue;
        z = (int)(*(uint32_t *)((uint8_t *)szs + q->i[0]) + *(uint32_t *)((uint8_t *)szs + q->i[1]) +
                  *(uint32_t *)((uint8_t *)szs + q->i[2]) + *(uint32_t *)((uint8_t *)szs + q->i[3])) >> 6;
        if (z < 12) continue;
        if (z > 1023) z = 1023;
        if (area < tiny) {   /* too small to show a gradient, whose setting up costs the GPU twice as much */
            p[1] = *(uint32_t *)((uint8_t *)rgbs + q->i[0]) - 0x10000000;
            p[2] = a; p[3] = q->uv[0] | t0;
            p[4] = bb; p[5] = q->uv[1] | t1;
            p[6] = c; p[7] = q->uv[2];
            p[8] = *(uint32_t *)((uint8_t *)sxy + q->i[3]); p[9] = q->uv[3];
            p[0] = 9u << 24 | (o[z] & 0xFFFFFF);
            o[z] = (uint32_t)p & 0xFFFFFF;
            pp += 40;
            continue;
        }
        p[1] = *(uint32_t *)((uint8_t *)rgbs + q->i[0]);
        p[2] = a;
        p[3] = q->uv[0] | t0;
        p[4] = *(uint32_t *)((uint8_t *)rgbs + q->i[1]);
        p[5] = bb;
        p[6] = q->uv[1] | t1;
        p[7] = *(uint32_t *)((uint8_t *)rgbs + q->i[2]);
        p[8] = c;
        p[9] = q->uv[2];
        p[10] = *(uint32_t *)((uint8_t *)rgbs + q->i[3]);
        p[11] = *(uint32_t *)((uint8_t *)sxy + q->i[3]);
        p[12] = q->uv[3];
        p[0] = 12u << 24 | (o[z] & 0xFFFFFF);
        o[z] = (uint32_t)p & 0xFFFFFF;
        pp += 52;
        if (pp > pend) return;
    }
    world_matrix();
}

/* the arena's flat quads are worked out once and kept in tables */
typedef struct { SVECTOR v[4]; uint32_t uv[4]; uint32_t code; uint16_t at; uint16_t kind; } Flat;
enum { K_PLAIN, K_CROWD0, K_CROWD1 };
static Flat flats[96 * 4];
static struct { int first, n; } group[4][3];      /* each side's apron, floor, and what stands behind it */
static int nflat;

static void flat(const SVECTOR *v, int u, int w_, int v0, int h_, uint16_t tp, uint16_t cl, int c, int at, int kind) {
    Flat *f = &flats[nflat++];
    int i;
    for (i = 0; i < 4; i++) f->v[i] = v[i];
    f->uv[0] = (uint32_t)cl << 16 | v0 << 8 | u;
    f->uv[1] = (uint32_t)tp << 16 | v0 << 8 | (u + w_);
    f->uv[2] = (v0 + h_) << 8 | u;
    f->uv[3] = (v0 + h_) << 8 | (u + w_);
    f->code = 0x2C000000 | c << 16 | c << 8 | c;
    f->at = at;
    f->kind = kind;
}

static void draw_flats(int first, int n, int phase, int bright) {
    const Flat *f = &flats[first], *e = f + n;
    for (; f < e; f++) {
        uint32_t *p = (uint32_t *)pp;
        uint32_t a, b, c, d, z0, z1, z2, z3, all, any, flip;
        int area;
        gte_ldv3c(f->v);
        gte_rtpt();
        gte_nclip();
        gte_stopz(&area);
        if (area <= 0) continue;
        __asm__ volatile("mfc2 %0, $12; mfc2 %1, $13; mfc2 %2, $14; mfc2 %3, $17; mfc2 %4, $18; mfc2 %5, $19; nop"
                         : "=r"(a), "=r"(b), "=r"(c), "=r"(z0), "=r"(z1), "=r"(z2));
        if (z0 < NEAR || z1 < NEAR || z2 < NEAR) continue;
        gte_ldv0(&f->v[3]);
        gte_rtps();
        __asm__ volatile("mfc2 %0, $14; mfc2 %1, $19; nop" : "=r"(d), "=r"(z3));
        if (z3 < NEAR) continue;
        /* all four off one edge: the sign bits of x and y, and of their distance past the far edges */
        all = a & b & c & d;
        any = ((a & 0xFFFF) + (0x8000 - W)) & ((b & 0xFFFF) + (0x8000 - W)) & ((c & 0xFFFF) + (0x8000 - W)) & ((d & 0xFFFF) + (0x8000 - W));
        if (all & 0x80008000) continue;
        if ((any & 0x8000) && !((a | b | c | d) & 0x8000)) continue;
        if ((int)a >> 16 >= H && (int)b >> 16 >= H && (int)c >> 16 >= H && (int)d >> 16 >= H) continue;
        flip = f->kind && ((phase + f->kind) & 1) ? 0x8000 : 0;
        p[0] = 9u << 24 | (o[f->at] & 0xFFFFFF);
        p[1] = f->code + (f->kind ? bright : 0);
        p[2] = a; p[3] = f->uv[0] + flip;
        p[4] = b; p[5] = f->uv[1] + flip;
        p[6] = c; p[7] = f->uv[2] + flip;
        p[8] = d; p[9] = f->uv[3] + flip;
        o[f->at] = (uint32_t)p & 0xFFFFFF;
        pp += 40;
        if (pp > pend) return;
    }
}

#define MATW 3380   /* half the canvas */
#define ROPE 2960   /* half the ring between the ropes */
#define FLOOR (-1050)
#define WALL 6000

/* side s of a square: a runs along it to the right as seen from the middle, d is how far out */
static void side(int s, int a, int d, int y, SVECTOR *v) {
    v->vx = s == 0 ? -a : s == 1 ? d : s == 2 ? a : -d;
    v->vz = s == 0 ? d : s == 1 ? a : s == 2 ? -d : -a;
    v->vy = y;
}

typedef struct { int16_t x, y; int z; } Pt;

static void project(const SVECTOR *a, Pt *p) {
    gte_ldv0(a); gte_rtps(); gte_stsxy(&p->x); gte_stsz(&p->z); SYNC;
}

static void line3(const Pt *a, const Pt *b, int wide, uint32_t top, uint32_t bot) {
    POLY_G4 *p = (POLY_G4 *)pp;
    int wa, wb, z;
    if (pp > pend || a->z < NEAR || b->z < NEAR) return;
    if ((a->x < 0 && b->x < 0) || (a->x >= W && b->x >= W)) return;
    wa = wide * geom_h / a->z; wb = wide * geom_h / b->z;
    if (wa < 1) wa = 1;
    if (wb < 1) wb = 1;
    setPolyG4(p);
    *(uint32_t *)&p->r0 = top | 0x38000000; *(uint32_t *)&p->r1 = top;
    *(uint32_t *)&p->r2 = bot; *(uint32_t *)&p->r3 = bot;
    setXY4(p, a->x, a->y - wa / 2, b->x, b->y - wb / 2, a->x, a->y - wa / 2 + wa, b->x, b->y - wb / 2 + wb);
    z = (a->z + b->z) >> 5;
    if (z > 1023) z = 1023;
    addPrim(o + z, p);
    pp += sizeof(*p);
}

void gfx_spark(int x, int y, int z, int size, int pal) {
    SVECTOR v;
    POLY_FT4 *p = (POLY_FT4 *)pp;
    int16_t s[2];
    int zz, r;
    if (pp > pend) return;
    setVector(&v, x, y, z);
    SYNC; gte_ldv0(&v); gte_rtps(); gte_stsxy(s); gte_stsz(&zz);
    if (zz < NEAR || s[0] < -200 || s[0] > W + 200 || s[1] < -200 || s[1] > H + 200) return;
    r = size * geom_h / zz;
    if (r < 1) return;
    setPolyFT4(p);
    setSemiTrans(p, 1);
    setRGB0(p, 128, 128, 128);
    setXYWH(p, s[0] - r, s[1] - r, r * 2, r * 2);
    setUVWH(p, pal == PAL_SPARK ? 128 : 0, 128, 63, 63);
    p->tpage = tp_hud[1];
    p->clut = cl_hud[pal];
    addPrim(o + (pal == PAL_SPARK ? 1 : FRONT + 60), p);
    pp += sizeof(*p);
}

static SVECTOR grid[9][9];

static void build_arena(void) {
    SVECTOR v[4];
    int i, j, s, k;
    for (i = 0; i < 9; i++)
        for (j = 0; j < 9; j++) setVector(&grid[j][i], i * (MATW / 4) - MATW, 0, j * (MATW / 4) - MATW);
    for (s = 0; s < 4; s++) {
        group[s][0].first = nflat;
        for (i = 0; i < 4; i++) {   /* the apron, seen from outside */
            int a = MATW - i * (MATW / 2), n = MATW / 2;
            side(s, a, MATW, 0, &v[0]); side(s, a - n, MATW, 0, &v[1]);
            side(s, a, MATW, FLOOR, &v[2]); side(s, a - n, MATW, FLOOR, &v[3]);
            flat(v, (i & 1) * 64, 63, 0, 47, tp_misc, cl_misc, 120, FRONT + 3, K_PLAIN);
        }
        group[s][0].n = nflat - group[s][0].first;
        group[s][1].first = nflat;
        for (i = 0; i < 6; i++)   /* the floor; its corners belong to two of the sides */
            for (j = 0; j < 2; j++) {
                int a = -WALL + i * 2000, d0 = j ? 4700 : MATW, d1 = j ? WALL : 4700;
                if (s & 1 && (i == 0 || i == 5)) continue;
                side(s, a, d1, FLOOR, &v[0]); side(s, a + 2000, d1, FLOOR, &v[1]);
                side(s, a, d0, FLOOR, &v[2]); side(s, a + 2000, d0, FLOOR, &v[3]);
                flat(v, (i & 1) * 64, 63, 80 + j * 32, 31, tp_misc, cl_misc, 96, FRONT + 8, K_PLAIN);
            }
        group[s][1].n = nflat - group[s][1].first;
        group[s][2].first = nflat;
        for (i = 0; i < 8; i++) {
            int a = -WALL + i * 1500;
            side(s, a, WALL, 40, &v[0]); side(s, a + 1500, WALL, 40, &v[1]);
            side(s, a, WALL, FLOOR, &v[2]); side(s, a + 1500, WALL, FLOOR, &v[3]);
            flat(v, (i & 1) * 64, 63, 48, 31, tp_misc, cl_misc, 128, FRONT + 9, K_PLAIN);
        }
        for (k = 0; k < 3; k++) {   /* three rows of people, each higher and further back, cut off where the next hides them */
            int d = 6700 + k * 1150, y = 700 + k * 880, w2 = 2700, cut = k ? 1080 : 960;
            for (i = 0; i < 6; i++) {
                int a = -8100 + i * w2 + (k == 1 ? 500 : 0), band = (k + i + s) & 1;
                side(s, a, d, y, &v[0]); side(s, a + w2, d, y, &v[1]);
                side(s, a, d, y - cut, &v[2]); side(s, a + w2, d, y - cut, &v[3]);
                flat(v, ((i + k) & 1) * 128, 127, band * 64, cut * 63 / 1500, tp_crowd, cl_crowd, 118 - k * 16, FRONT + 100 + (k << 6),
                     i & 1 ? K_CROWD1 : K_CROWD0);
            }
        }
        for (i = 0; i < 4; i++) {   /* drapes and the rig above */
            int a = -9600 + i * 4800;
            side(s, a, 9600, 6200, &v[0]); side(s, a + 4800, 9600, 6200, &v[1]);
            side(s, a, 9600, 2000, &v[2]); side(s, a + 4800, 9600, 2000, &v[3]);
            flat(v, 0, 127, 176, 66, tp_misc, cl_misc, 128, OTN - 2, K_PLAIN);
        }
        group[s][2].n = nflat - group[s][2].first;
    }
}

static void draw_mat(void) {
    uint32_t xy[9][9 + 3], z[9][9 + 3];
    int i, j;
    for (j = 0; j < 9; j++)
        for (i = 0; i < 9; i += 3) {
            gte_ldv3c(&grid[j][i]);
            gte_rtpt();
            gte_stsxy3c(&xy[j][i]);
            gte_stsz3c(&z[j][i]);
        }
    for (j = 0; j < 8; j++)
        for (i = 0; i < 8; i++) {
            uint32_t *p = (uint32_t *)pp, a = xy[j][i], b = xy[j][i + 1], c = xy[j + 1][i], d = xy[j + 1][i + 1], uv = j << 13 | i << 5;
            if (z[j][i] < NEAR || z[j][i + 1] < NEAR || z[j + 1][i] < NEAR || z[j + 1][i + 1] < NEAR) continue;
            if (a & b & c & d & 0x80008000) continue;
            if ((int16_t)a >= W && (int16_t)b >= W && (int16_t)c >= W && (int16_t)d >= W) continue;
            if ((int)a >> 16 >= H && (int)b >> 16 >= H && (int)c >> 16 >= H && (int)d >> 16 >= H) continue;
            p[0] = 9u << 24 | (o[FRONT + 2] & 0xFFFFFF);
            p[1] = 0x2C808080;
            p[2] = a; p[3] = uv | (uint32_t)cl_mat << 16;
            p[4] = b; p[5] = (uv + 31) | (uint32_t)tp_mat << 16;
            p[6] = c; p[7] = uv + (31 << 8);
            p[8] = d; p[9] = uv + (31 << 8) + 31;
            o[FRONT + 2] = (uint32_t)p & 0xFFFFFF;
            pp += 40;
        }
}

void gfx_ring(int phase, const int bulge[4][2], int flash) {
    static const int16_t rope_y[3] = {480, 880, 1290};
    static const uint32_t rope_c[3][2] = {{0x4040E0, 0x181860}, {0xE8E8F0, 0x606070}, {0xD06030, 0x501808}};
    int i, s, k;

    SYNC; world_matrix();
    draw_mat();
    for (s = 0; s < 4; s++) {
        int facing = s == 0 ? cam_pos[2] : s == 1 ? cam_pos[0] : s == 2 ? -cam_pos[2] : -cam_pos[0];
        /* a side wholly behind the camera's back needs no looking at */
        int ahead = s == 0 ? view.m[2][2] : s == 1 ? view.m[2][0] : s == 2 ? -view.m[2][2] : -view.m[2][0];
        if (facing > MATW) draw_flats(group[s][0].first, group[s][0].n, 0, 0);
        draw_flats(group[s][1].first, group[s][1].n, 0, 0);
        if (ahead < -2600 || facing > WALL - 300) continue;
        draw_flats(group[s][2].first, group[s][2].n, phase, flash ? 0x202020 : 0);
        for (i = 0; i < 5; i++) {
            SVECTOR v;
            side(s, -6400 + i * 3200, 9300, 5250, &v);
            gfx_spark(v.vx, v.vy, v.vz, 460, (i + s) & 1 ? PAL_LAMP : PAL_BLUELAMP);
        }
    }
    for (s = 0; s < 4; s++) {
        int amt = bulge[s][0], at = bulge[s][1];
        for (k = 0; k < 3; k++) {
            SVECTOR b;
            Pt a, c;
            int am = amt * (k == 0 ? 2 : 4) >> 2;
            side(s, -ROPE, ROPE, rope_y[k], &b);
            project(&b, &a);
            for (i = 1; i <= 6; i++) {
                int x = -ROPE + i * (ROPE / 3), d = x - at, f = 0;
                if (am && i < 6) {
                    d = d < 0 ? -d : d;
                    f = 4096 - d * 4096 / (ROPE + (at < 0 ? -at : at));
                    if (f < 0) f = 0;
                }
                side(s, x, ROPE + (am * f >> 12), rope_y[k] - (((i * (6 - i)) * 5)), &b);
                project(&b, &c);
                line3(&a, &c, 44, rope_c[k][0], rope_c[k][1]);
                a = c;
            }
        }
        {   /* the post, with a pad at each rope */
            SVECTOR p0, p1;
            int c = s & 1;
            side(s, ROPE + 170, ROPE + 170, -300, &p0);
            side(s, ROPE + 170, ROPE + 170, 1480, &p1);
            {
                POLY_FT4 *p = (POLY_FT4 *)pp;
                int16_t a0[2], a1[2];
                int z0, z1, w0, w1, z;
                if (pp > pend) return;
                SYNC; gte_ldv0(&p1); gte_rtps(); gte_stsxy(a1); gte_stsz(&z1);
                SYNC; gte_ldv0(&p0); gte_rtps(); gte_stsxy(a0); gte_stsz(&z0);
                if (z0 > 2300 && z1 > 2300) {   /* one right before the camera is left out */
                    w1 = 70 * geom_h / z1; w0 = 70 * geom_h / z0;
                    z = (z0 + z1) >> 5;
                    if (z > 1022) z = 1022;
                    setPolyFT4(p);
                    setRGB0(p, 128, 128, 128);
                    setXY4(p, a1[0] - w1, a1[1], a1[0] + w1, a1[1], a0[0] - w0, a0[1], a0[0] + w0, a0[1]);
                    setUVWH(p, 0, 144, 31, 31);
                    p->tpage = tp_misc; p->clut = cl_misc;
                    addPrim(o + z, p);
                    pp += sizeof(*p);
                    for (k = 0; k < 3; k++) {
                        int yy, ww, hh;
                        side(s, ROPE + 40, ROPE + 40, rope_y[k], &p0);
                        SYNC; gte_ldv0(&p0); gte_rtps(); gte_stsxy(a0); gte_stsz(&z0);
                        if (z0 < NEAR || pp > pend) continue;
                        yy = a0[1]; ww = 125 * geom_h / z0; hh = 110 * geom_h / z0;
                        p = (POLY_FT4 *)pp;
                        z = z0 >> 4;
                        if (z > 1023) z = 1023;
                        setPolyFT4(p);
                        setRGB0(p, 124, 124, 124);
                        setXYWH(p, a0[0] - ww, yy - hh, ww * 2, hh * 2);
                        setUVWH(p, c ? 32 : 80, 144, 47, 31);
                        p->tpage = tp_misc; p->clut = cl_misc;
                        addPrim(o + (z > 2 ? z - 2 : z), p);
                        pp += sizeof(*p);
                    }
                }
            }
        }
    }
}

/* text. What is added later is drawn first, so a panel goes in after the words on it. */
static void glyph(int x, int y, int u, int v, int w, int h, int sw, int sh, int pal) {
    POLY_FT4 *p = (POLY_FT4 *)pp;
    if (pp > pend + 200) return;
    setPolyFT4(p);
    setRGB0(p, 128, 128, 128);
    setXYWH(p, x, y, sw, sh);
    setUVWH(p, u, v, u + w > 255 ? 255 - u : w, h);
    p->tpage = tp_hud[0];
    p->clut = cl_hud[pal];
    addPrim(o, p);
    pp += sizeof(*p);
}

int gfx_text(int x, int y, const char *s, int pal) {
    int w = 0;
    const char *t;
    for (t = s; *t; t++) w += font_w[*t - 32];
    if (x < 0) x = -x - w / 2;
    for (; *s; s++) {
        int c = *s - 32;
        if (c) glyph(x, y, (c & 15) * 16, (c >> 4) * 16, 16, 16, 16, 16, pal);
        x += font_w[c];
    }
    return w;
}

void gfx_big(int x, int y, int k, int size, int pal) {
    glyph(x - size * 3 / 7, y - size / 2, k * 48, 64, 47, 55, size * 6 / 7, size, pal);
}

void gfx_bar(int x, int y, int w, int h, uint32_t l, uint32_t r, int semi) {
    POLY_G4 *p = (POLY_G4 *)pp;
    if (w <= 0) return;
    setPolyG4(p);
    *(uint32_t *)&p->r0 = l | 0x38000000 | (semi ? 0x02000000 : 0); *(uint32_t *)&p->r1 = r;
    *(uint32_t *)&p->r2 = (l >> 1) & 0x7F7F7F; *(uint32_t *)&p->r3 = (r >> 1) & 0x7F7F7F;
    setXYWH(p, x, y, w, h);
    addPrim(o, p);
    pp += sizeof(*p);
    if (semi) {   /* its blend is half and half: say so before it */
        DR_TPAGE *t = (DR_TPAGE *)pp;
        setDrawTPage(t, 0, 1, tp_hud[0]);
        addPrim(o, t);
        pp += sizeof(*t);
    }
}
