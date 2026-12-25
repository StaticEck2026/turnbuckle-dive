/* fastfloat.c: single-precision multiply and add for the PS1, which has no FPU.
 *
 * The game does its geometry in floats: a 4x4 matrix product for every scene object every frame, among much else.
 * Compiled for the PS1 each float operation is a call (-msoft-float), and compiler-rt's routines (psx/CMakeLists.txt,
 * td_psx_softfp) are written for any machine: a profile of the menus had four fifths of the CPU's time in them.
 *
 * These are __mulsf3 and __addsf3 for the common case, two normal numbers with a normal result, and for zeros. They
 * give the same bits as IEEE 754 round-to-nearest-even, which is what compiler-rt gives and what the N64's FPU gave
 * (tools/psx/test_fastfloat.c checks them against the host's FPU). Every other case (a denormal, an infinity, a NaN,
 * a result that overflows or goes denormal) goes to compiler-rt's routine, which psx/CMakeLists.txt compiles under
 * the names psx_slow_mulsf3 and psx_slow_addsf3. __subsf3 stays compiler-rt's: it negates and calls __addsf3.
 *
 * With -msoft-float a float argument travels in an integer register, so the functions take and give uint32_t. */
#include <stddef.h>

#include "fastfloat.h"

uint32_t __mulsf3(uint32_t a, uint32_t b) {
    /* one times a number is the number: a point's fourth coordinate, a matrix's corner */
    if (a == 0x3F800000u) {
        return b;
    }
    if (b == 0x3F800000u) {
        return a;
    }
    return ff_mul(a, b);
}

uint32_t __addsf3(uint32_t a, uint32_t b) {
    return ff_add(a, b);
}

/* The C library's sqrtf, which the game calls for every scene object every frame (func_80001EA8): the square root of
 * the fraction as a 48-bit integer, bit by bit, rounded to nearest as IEEE 754 asks, with no float operation at all.
 * Zeros, negatives, denormals, infinities and NaNs go to psx_slow_sqrtf (src/psx/sdk.c). */
uint32_t psx_slow_sqrtf(uint32_t x);

uint32_t sqrtf(uint32_t x) {
    uint32_t e = x >> 23, m, root;
    uint64_t rem, r, bit;
    int32_t exp;

    if (e - 1 >= 254u) { /* the sign is in e: a negative number comes here too */
        return psx_slow_sqrtf(x);
    }
    /* x = m * 2^exp with exp odd, so that m * 2^23 is in [2^46, 2^48) and takes an even power of two with it */
    m = (x & FRACTION) | IMPLICIT;
    exp = (int32_t)e - 127 - 23;
    if (!(exp & 1)) {
        m <<= 1;
        exp--;
    }
    rem = (uint64_t)m << 23;
    r = 0;
    for (bit = (uint64_t)1 << 46; bit != 0; bit >>= 2) {
        if (rem >= r + bit) {
            rem -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
    }
    root = (uint32_t)r;        /* in [2^23, 2^24) */
    root += rem > r;           /* past the half way: (root + 1/2)^2 = root^2 + root + 1/4 */
    return (((uint32_t)((exp - 23) / 2 + 23 + 127)) << 23) + (root - IMPLICIT);
}

/* The game's sinf and cosf (patch 0010). libultra's are polynomials in double precision, which cost the PS1 some ten
 * thousand cycles a call; a scene with a moving model calls them for every joint. These work in integers: the angle as
 * a fraction of a turn in 32 bits, then sin(pi/2 * y) for the quarter's y as a polynomial in 2.30 fixed point. They are
 * within 2e-7 of the true value (tools/psx/test_fastfloat.c), not libultra's bits: the PS1 port does not have to
 * replay the N64's arithmetic, only to move a joint to the same place. */
#define Q30(c) ((int32_t)((c) * 1073741824.0 + 0.5))

static inline int32_t mulq(int32_t a, int32_t b) {
    return (int32_t)(((int64_t)a * b) >> 30);
}

/* the angle x as a fraction of a turn times 2^32, plus add; 0 with *tiny set for an angle under 2^-12 */
static uint32_t turn_of(uint32_t x, uint32_t add, int *tiny) {
    uint32_t e = (x >> 23) & 0xFF, m = (x & FRACTION) | IMPLICIT, t;
    uint64_t p;

    *tiny = e < 127 - 12;
    if (*tiny || e >= 150 + 32) {
        return add; /* so large that a float no longer says where in the turn it is */
    }
    /* m * 2^(e - 150) / (2 pi), with 1 / (2 pi) to 64 bits: 0x28BE60DB9391054A / 2^64 */
    p = (uint64_t)m * 0x28BE60DBu + (((uint64_t)m * 0x9391054Au) >> 32);
    if (e >= 150) {
        t = (uint32_t)(p << (e - 150));
    } else {
        t = (150 - e) >= 64 ? 0 : (uint32_t)(p >> (150 - e));
    }
    return ((x & SIGN) ? 0u - t : t) + add;
}

/* sin of the turn fraction t, as a float */
static uint32_t sin_turn(uint32_t t) {
    uint32_t sign = (t & 0x80000000u) ? SIGN : 0;
    int32_t y = (int32_t)(t & 0x3FFFFFFFu), z, p;
    uint32_t s, top;

    if (t & 0x40000000u) {
        y = 0x40000000 - y; /* the second and fourth quarters run back */
    }
    z = mulq(y, y);
    p = Q30(5.692172921967926e-08);
    p = Q30(3.598843235212085e-06) - mulq(p, z);
    p = Q30(0.00016044118478735982) - mulq(p, z);
    p = Q30(0.004681754135318688) - mulq(p, z);
    p = Q30(0.07969262624616704) - mulq(p, z);
    p = Q30(0.6459640975062462) - mulq(p, z);
    p = Q30(1.5707963267948966) - mulq(p, z);
    s = (uint32_t)mulq(y, p); /* 2.30, 0 to 1 */
    if (s == 0) {
        return sign;
    }
    if (s >= 0x40000000u) {
        return sign | 0x3F800000u;
    }
    for (top = 29; !(s & (1u << top)); top--) {
    }
    /* the leading one to bit 23, rounded; the exponent is top - 30 */
    if (top > 23) {
        s = (s + (1u << (top - 24))) >> (top - 23);
    } else {
        s <<= 23 - top;
    }
    return sign | (((top + 127 - 30) << 23) + (s - IMPLICIT));
}

uint32_t psx_sinf(uint32_t x) {
    int tiny;
    uint32_t t = turn_of(x, 0, &tiny);

    if (((x >> 23) & 0xFF) == 0xFF) {
        return 0x7FC00000u; /* an infinity or a NaN */
    }
    return tiny ? x : sin_turn(t); /* sin x is x to a float's precision for a tiny x */
}

uint32_t psx_cosf(uint32_t x) {
    int tiny;
    uint32_t t = turn_of(x, 0x40000000u, &tiny);

    if (((x >> 23) & 0xFF) == 0xFF) {
        return 0x7FC00000u;
    }
    return sin_turn(t); /* cos x = sin(x + a quarter turn); a tiny x gives the quarter turn itself, 1 */
}

/* dst = a times b, 4x4 matrices of floats in rows, as the game's own loops compute it (func_80001DC4, func_80001EA8,
 * multiplyMatrix4x4: each element is a sum that starts at 0 and takes the four products in order), and to the same
 * bits. The game multiplies two such matrices for every scene object every frame, 344 of them in the menus.
 *
 * - Most objects do not move from one frame to the next. g_seen remembers, for each dst, a 64-bit digest of a, b and
 *   the dst that came of them. When all three are as they were, dst already holds the product and nothing is done.
 *   (Two different sets of 48 words with one digest would leave a product a frame old: with 64 bits, never in
 *   practice.)
 * - A product with a zero adds nothing to the sum, so it is skipped: a rotation with a translation has a zero column.
 *   The rest are done here without a call for each. A matrix with an infinity or a NaN in it takes every product, as
 *   the game's loops do. */
#define SEEN 1024 /* a power of two, more than twice the objects a scene has */
static struct {
    const uint32_t *dst;
    uint32_t h1, h2;
} g_seen[SEEN];
static uint32_t g_mtx_done, g_mtx_skipped;

static inline void digest(const uint32_t *m, uint32_t *h1, uint32_t *h2) {
    uint32_t x = *h1, y = *h2;
    int i;

    for (i = 0; i < 16; i += 4) {
        x = ((x << 5) | (x >> 27)) ^ m[i];
        y += x;
        x = ((x << 5) | (x >> 27)) ^ m[i + 1];
        y += x;
        x = ((x << 5) | (x >> 27)) ^ m[i + 2];
        y += x;
        x = ((x << 5) | (x >> 27)) ^ m[i + 3];
        y = y + x + (y << 3);
    }
    *h1 = x;
    *h2 = y;
}

void psx_mtx_stats(uint32_t *done, uint32_t *skipped) {
    *done = g_mtx_done;
    *skipped = g_mtx_skipped;
    g_mtx_done = 0;
    g_mtx_skipped = 0;
}

/* the product; gives dst's slot in g_seen, and 1 when dst already held it */
static int mtx_mul(uint32_t *dst, const uint32_t *a, const uint32_t *b, uint32_t *at) {
    uint32_t all = 0, h1 = 0x9E3779B9u, h2 = 0x7F4A7C15u, in1, in2;
    uint32_t slot = (((uintptr_t)dst >> 2) ^ ((uintptr_t)dst >> 12)) & (SEEN - 1);
    int i, j, k;

    digest(a, &h1, &h2);
    digest(b, &h1, &h2);
    in1 = h1;
    in2 = h2;
    for (i = 0; i < 8 && g_seen[slot].dst != dst && g_seen[slot].dst != NULL; i++) {
        slot = (slot + 1) & (SEEN - 1);
    }
    if (g_seen[slot].dst == dst) {
        digest(dst, &h1, &h2);
        if (g_seen[slot].h1 == h1 && g_seen[slot].h2 == h2) {
            g_mtx_skipped++;
            *at = slot;
            return 1;
        }
    }
    g_mtx_done++;
    for (i = 0; i < 16; i++) {
        all |= ((a[i] >> 23) & 0xFF) == 0xFF;
        all |= ((b[i] >> 23) & 0xFF) == 0xFF;
    }
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            uint32_t sum = 0;

            for (k = 0; k < 4; k++) {
                uint32_t x = a[i * 4 + k], y = b[k * 4 + j];

                if (all || ((x << 1) != 0 && (y << 1) != 0)) {
                    /* one times a number is the number, and zero plus a number is the number (plus zero for a zero
                     * of either sign): a scene matrix's products are mostly these */
                    uint32_t t = x == 0x3F800000u ? y : y == 0x3F800000u ? x : ff_mul(x, y);

                    if (sum == 0) {
                        sum = (t << 1) == 0 ? 0 : t;
                    } else {
                        sum = ff_add(sum, t);
                    }
                }
            }
            dst[i * 4 + j] = sum;
        }
    }
    /* remember the product, in dst's slot or, after 8 taken ones, over another's */
    h1 = in1;
    h2 = in2;
    digest(dst, &h1, &h2);
    g_seen[slot].dst = dst;
    g_seen[slot].h1 = h1;
    g_seen[slot].h2 = h2;
    *at = slot;
    return 0;
}

void psx_mtx_mul(uint32_t *dst, const uint32_t *a, const uint32_t *b) {
    uint32_t slot;

    mtx_mul(dst, a, b, &slot);
}

/* func_80001EA8's work for one scene object (patch 0009): dst = src times cam; the object's point s0[3..5] through dst
 * into s0[6..8] (guMtxXFMF); and its depth for the sort, s0[10] += s0[8] * 1024 + sqrt(s0[6]^2 + s0[7]^2). The same
 * operations in the same order as the game's, so the same bits. The game does this for every object every frame into
 * a record that it makes anew each frame, so the results of an object that has not moved are kept here: when dst is
 * as it was and the point and the depth's start are too, they are copied back. */
static void scene_depth_float(uint32_t *dst, const uint32_t *src, const uint32_t *cam, uint32_t *s0);
static struct {
    const uint32_t *dst;
    uint32_t in[4], out[4];
    uint16_t fx; /* 1: its matrix is in g_view */
} g_depth[SEEN];

static uint32_t isqrt32(uint32_t v);
static int scene_depth_fixed(uint32_t *dst, const uint32_t *src, const uint32_t *cam, uint32_t *s0);

void psx_scene_depth(uint32_t *dst, const uint32_t *src, const uint32_t *cam, uint32_t *s0) {
    if (scene_depth_fixed(dst, src, cam, s0)) {
        return;
    }
    scene_depth_float(dst, src, cam, s0);
}

/* The same in the game's float operations, to the bit: for a matrix that the fixed-point one below does not take. */
static void scene_depth_float(uint32_t *dst, const uint32_t *src, const uint32_t *cam, uint32_t *s0) {
    uint32_t slot, x = s0[3], y = s0[4], z = s0[5], d = s0[10];
    int same = mtx_mul(dst, src, cam, &slot);

    if (same && g_depth[slot].dst == dst && g_depth[slot].in[0] == x && g_depth[slot].in[1] == y &&
        g_depth[slot].in[2] == z && g_depth[slot].in[3] == d) {
        s0[6] = g_depth[slot].out[0];
        s0[7] = g_depth[slot].out[1];
        s0[8] = g_depth[slot].out[2];
        s0[10] = g_depth[slot].out[3];
        return;
    }
    g_depth[slot].dst = dst;
    g_depth[slot].fx = 0;
    g_depth[slot].in[0] = x;
    g_depth[slot].in[1] = y;
    g_depth[slot].in[2] = z;
    g_depth[slot].in[3] = d;
    s0[6] = ff_add(ff_add(ff_add(ff_mul(dst[0], x), ff_mul(dst[4], y)), ff_mul(dst[8], z)), dst[12]);
    s0[7] = ff_add(ff_add(ff_add(ff_mul(dst[1], x), ff_mul(dst[5], y)), ff_mul(dst[9], z)), dst[13]);
    s0[8] = ff_add(ff_add(ff_add(ff_mul(dst[2], x), ff_mul(dst[6], y)), ff_mul(dst[10], z)), dst[14]);
    d = ff_add(d, ff_mul(s0[8], 0x44800000u)); /* 1024.0f */
    d = ff_add(d, sqrtf(ff_add(ff_mul(s0[6], s0[6]), ff_mul(s0[7], s0[7]))));
    s0[10] = d;
    g_depth[slot].out[0] = s0[6];
    g_depth[slot].out[1] = s0[7];
    g_depth[slot].out[2] = s0[8];
    g_depth[slot].out[3] = d;
}

/* ---------------------------------------------------------------------------------------------------------------
 * The models' light (patch 0012). The game lights its models itself: for every vertex of every lit model, every
 * frame, func_80001930 turns the vertex's normal by the model's matrix, normalizes it, takes its dot product with the
 * direction of the light and writes ambient + scale * dot into the vertex's alpha. That is some forty float
 * operations, a square root and a division a vertex. The result is a byte, so this does the sum in integers. */

/* the float f times 2^frac as an integer (toward zero); 0 for a NaN or an infinity */
static int32_t fx_of(uint32_t f, int frac) {
    uint32_t e = (f >> 23) & 0xFF, m = (f & FRACTION) | IMPLICIT;
    int sh = 150 - (int)e - frac;
    int32_t v;

    if (e == 0 || e == 255 || sh >= 24) {
        return 0;
    }
    if (sh >= 0) {
        v = (int32_t)(m >> sh);
    } else {
        v = sh < -7 ? 0x7FFFFFFF : (int32_t)(m << -sh);
    }
    return (f & SIGN) ? -v : v;
}

static uint32_t isqrt32(uint32_t v) {
    uint32_t r = 0, bit = 0x40000000u;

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
    return r;
}

typedef struct {
    uint8_t pad[12];
    int8_t nx, ny, nz;
    uint8_t alpha;
} LitVtx;

/* world: the model's matrix (floats, row vectors); dir: the unit vector toward the light; a vertex's light is
 * ambient + scale * dot when the dot product is positive, 255 when that is over limit, else ambient. */
void psx_light_vertices(const uint32_t *world, LitVtx *v, uint32_t count, const uint32_t *dir, uint32_t ambient,
                        uint32_t scale, int32_t limit) {
    int32_t m[3][3], l[3];
    int32_t amb = fx_of(ambient, 8), sc = fx_of(scale, 8), lim = limit << 8;
    uint32_t emax = 0;
    int base, i, j;

    /* the matrix's nine as integers with the largest in [2^14, 2^15): their scale falls out with the normalizing */
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            uint32_t e = (world[i * 4 + j] >> 23) & 0xFF;

            if (e != 255 && e > emax) {
                emax = e;
            }
        }
    }
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            m[i][j] = fx_of(world[i * 4 + j], 14 + 127 - (int)emax);
        }
        l[i] = fx_of(dir[i], 14);
    }
    base = amb < 0 ? 0 : amb > 0xFFFF ? 255 : amb >> 8;
    for (; count != 0; count--, v++) {
        int32_t nx = v->nx, ny = v->ny, nz = v->nz;
        /* under 3 * 127 * 2^15, then under 2^15 */
        int32_t tx = (nx * m[0][0] + ny * m[1][0] + nz * m[2][0]) >> 9;
        int32_t ty = (nx * m[0][1] + ny * m[1][1] + nz * m[2][1]) >> 9;
        int32_t tz = (nx * m[0][2] + ny * m[1][2] + nz * m[2][2]) >> 9;
        int32_t dot = l[0] * tx + l[1] * ty + l[2] * tz; /* under 2^14 times the length */
        int32_t value = base;

        if (dot > 0) {
            uint32_t len = isqrt32((uint32_t)(tx * tx) + (uint32_t)(ty * ty) + (uint32_t)(tz * tz));

            if (len != 0) {
                int32_t dn = dot / (int32_t)len; /* 1.14 */
                int64_t val = amb + (((int64_t)sc * dn) >> 14);

                value = val > lim ? 255 : val < 0 ? 0 : (int32_t)(val >> 8);
                if (value > 255) {
                    value = 255;
                }
            }
        }
        v->alpha = (uint8_t)value;
    }
}

/* ---------------------------------------------------------------------------------------------------------------
 * An object's view matrix in fixed point. The camera moves in a match, so every object's product with it is worked
 * out every frame, and nothing reads the result but the two that want it as fixed point anyway: the depth for the
 * sort (here) and guMtxF2L for the display list (psx_mtx_f2l below). So the product is taken in 16.16 integers,
 * with the camera's rotation rows in 8.24, and kept in g_view; the object's float matrix gets only a mark in its
 * first word (a NaN that says which slot), which anything the game writes there itself replaces. What is lost against
 * the float product is under a thousandth of a pixel. Matrices with an entry of 16384 or more, an infinity or a NaN,
 * and an object
 * whose slot another has, take the float path. */
#define VIEW_MARK 0x7FDA5000u /* | the slot */
static int32_t g_view[SEEN][16];
static uint32_t g_cam_bits[16];
static int32_t g_cam_fx[16];
static int8_t g_cam_sh[4]; /* each row's fraction bits; 0: the camera is not one for this path */

static int fx_matrix(int32_t *o, const uint32_t *m, int frac, int rows) {
    int i;

    for (i = 0; i < rows * 4; i++) {
        uint32_t e = (m[i] >> 23) & 0xFF;

        if (e >= (uint32_t)(127 + 30 - frac)) {
            return 0;
        }
        o[i] = fx_of(m[i], frac);
    }
    return 1;
}

/* a 16.16 number as a float */
static uint32_t fx16_float(int32_t v) {
    uint32_t sign = v < 0 ? SIGN : 0, s = v < 0 ? (uint32_t)-v : (uint32_t)v, top;

    if (s == 0) {
        return 0;
    }
    for (top = 31; !(s & (1u << top)); top--) {
    }
    if (top > 23) {
        s = (s + (1u << (top - 24))) >> (top - 23);
        if (s >> 24) {
            s >>= 1;
            top++;
        }
    } else {
        s <<= 23 - top;
    }
    return sign | (((top + 127 - 16) << 23) + (s - IMPLICIT));
}

static int scene_depth_fixed(uint32_t *dst, const uint32_t *src, const uint32_t *cam, uint32_t *s0) {
    uint32_t h1 = 0x9E3779B9u, h2 = 0x7F4A7C15u, x = s0[3], y = s0[4], z = s0[5], d = s0[10], mark;
    uint32_t slot = (((uintptr_t)dst >> 2) ^ ((uintptr_t)dst >> 12)) & (SEEN - 1);
    int32_t w[16], p[3], t[3];
    int32_t *v;
    int i, j, k;

    /* the camera's fixed point, once for all the objects of a frame */
    for (i = 0; i < 16 && cam[i] == g_cam_bits[i]; i++) {
    }
    if (i < 16 || g_cam_sh[3] == 0) {
        for (i = 0; i < 16; i++) {
            g_cam_bits[i] = cam[i];
        }
        g_cam_sh[0] = g_cam_sh[1] = g_cam_sh[2] = 24;
        g_cam_sh[3] = 16;
        if (!fx_matrix(g_cam_fx, cam, 24, 3)) {
            g_cam_sh[0] = g_cam_sh[1] = g_cam_sh[2] = 16;
            if (!fx_matrix(g_cam_fx, cam, 16, 3)) {
                g_cam_sh[3] = 0;
            }
        }
        if (g_cam_sh[3] != 0 && !fx_matrix(g_cam_fx + 12, cam + 12, 16, 1)) {
            g_cam_sh[3] = 0;
        }
        for (i = 0; i < 16; i++) {
            if (((cam[i] >> 23) & 0xFF) == 0xFF) {
                g_cam_sh[3] = 0;
            }
        }
    }
    if (g_cam_sh[3] == 0) {
        return 0;
    }
    for (i = 0; i < 8 && g_seen[slot].dst != dst && g_seen[slot].dst != NULL; i++) {
        slot = (slot + 1) & (SEEN - 1);
    }
    if (g_seen[slot].dst != dst && g_seen[slot].dst != NULL) {
        return 0; /* no slot free near its own: the float path takes another's, and writes floats */
    }
    mark = VIEW_MARK | slot;
    digest(src, &h1, &h2);
    digest(cam, &h1, &h2);
    h2 ^= 0x5F1D0000u; /* not a float product's digest */
    if (g_seen[slot].dst == dst && g_depth[slot].dst == dst && g_depth[slot].fx != 0 && dst[0] == mark &&
        g_seen[slot].h1 == h1 && g_seen[slot].h2 == h2) {
        g_mtx_skipped++;
        if (g_depth[slot].in[0] == x && g_depth[slot].in[1] == y && g_depth[slot].in[2] == z &&
            g_depth[slot].in[3] == d) {
            s0[6] = g_depth[slot].out[0];
            s0[7] = g_depth[slot].out[1];
            s0[8] = g_depth[slot].out[2];
            s0[10] = g_depth[slot].out[3];
            return 1;
        }
        v = g_view[slot];
    } else {
        if (!fx_matrix(w, src, 16, 4)) {
            return 0;
        }
        for (i = 0; i < 16; i++) {
            if (((src[i] >> 23) & 0xFF) == 0xFF) {
                return 0;
            }
        }
        g_depth[slot].fx = 1;
        g_mtx_done++;
        v = g_view[slot];
        for (i = 0; i < 4; i++) {
            int32_t sum[4] = {0, 0, 0, 0};

            for (k = 0; k < 4; k++) {
                int32_t a = w[i * 4 + k];
                const int32_t *c = g_cam_fx + k * 4;
                int sh = g_cam_sh[k];

                if (a == 0) {
                    continue;
                }
                if (a == 0x10000) {
                    for (j = 0; j < 4; j++) {
                        sum[j] += c[j] >> (sh - 16);
                    }
                } else {
                    for (j = 0; j < 4; j++) {
                        sum[j] += (int32_t)(((int64_t)a * c[j]) >> sh);
                    }
                }
            }
            v[i * 4] = sum[0];
            v[i * 4 + 1] = sum[1];
            v[i * 4 + 2] = sum[2];
            v[i * 4 + 3] = sum[3];
        }
        g_seen[slot].dst = dst;
        g_seen[slot].h1 = h1;
        g_seen[slot].h2 = h2;
        dst[0] = mark;
    }
    /* the object's point through the matrix, and its depth for the sort: as the float path's, from the fixed sums */
    g_depth[slot].dst = dst;
    g_depth[slot].in[0] = x;
    g_depth[slot].in[1] = y;
    g_depth[slot].in[2] = z;
    g_depth[slot].in[3] = d;
    if (((x | y | z) << 1) == 0) {
        t[0] = v[12];
        t[1] = v[13];
        t[2] = v[14];
    } else {
        uint32_t big = 0;

        for (i = 0; i < 3; i++) {
            uint32_t e = (s0[3 + i] >> 23) & 0xFF;

            if (e > big) {
                big = e;
            }
        }
        if (big >= 127 + 14) {
            /* a point too far out for 16.16: the float sums, from the matrix as floats */
            uint32_t f[12];

            for (i = 0; i < 4; i++) {
                for (j = 0; j < 3; j++) {
                    f[i * 3 + j] = fx16_float(v[i * 4 + j]);
                }
            }
            for (j = 0; j < 3; j++) {
                s0[6 + j] = ff_add(ff_add(ff_add(ff_mul(f[j], x), ff_mul(f[3 + j], y)), ff_mul(f[6 + j], z)), f[9 + j]);
            }
            goto depth;
        }
        p[0] = fx_of(x, 16);
        p[1] = fx_of(y, 16);
        p[2] = fx_of(z, 16);
        for (j = 0; j < 3; j++) {
            t[j] = (int32_t)(((int64_t)p[0] * v[j] + (int64_t)p[1] * v[4 + j] + (int64_t)p[2] * v[8 + j]) >> 16) +
                   v[12 + j];
        }
    }
    s0[6] = fx16_float(t[0]);
    s0[7] = fx16_float(t[1]);
    s0[8] = fx16_float(t[2]);
    {
        /* the depth is for the sort: z * 1024 plus the distance from the middle, for which an integer root's 15 bits
         * do */
        uint32_t ax = (uint32_t)(t[0] < 0 ? -t[0] : t[0]), ay = (uint32_t)(t[1] < 0 ? -t[1] : t[1]);
        uint32_t big = ax > ay ? ax : ay;
        int sh = 0;

        while ((big >> sh) >= 0x8000u) {
            sh++;
        }
        ax >>= sh;
        ay >>= sh;
        d = ff_add(d, ff_mul(s0[8], 0x44800000u)); /* 1024.0f */
        d = ff_add(d, fx16_float((int32_t)(isqrt32(ax * ax + ay * ay) << sh)));
        goto done;
    }
depth:
    d = ff_add(d, ff_mul(s0[8], 0x44800000u)); /* 1024.0f */
    d = ff_add(d, sqrtf(ff_add(ff_mul(s0[6], s0[6]), ff_mul(s0[7], s0[7]))));
done:
    s0[10] = d;
    g_depth[slot].out[0] = s0[6];
    g_depth[slot].out[1] = s0[7];
    g_depth[slot].out[2] = s0[8];
    g_depth[slot].out[3] = d;
    return 1;
}

/* ---------------------------------------------------------------------------------------------------------------
 * guMtxF2L (patch 0013): a matrix of floats as the N64's fixed point, sixteen high halves and then sixteen low ones.
 * The game's is sixteen float products with 65536 and sixteen conversions, for every object drawn; a float times
 * 65536 toward zero is its bits moved, so this gives the same words. */
void psx_mtx_f2l(const uint32_t *in, uint32_t *out) {
    int i;

    if ((in[0] & ~(uint32_t)(SEEN - 1)) == VIEW_MARK) {
        /* an object's view matrix that scene_depth_fixed worked out: it is fixed point already */
        uint32_t slot = in[0] & (SEEN - 1);

        if (g_depth[slot].dst == in && g_depth[slot].fx != 0) {
            const int32_t *m = g_view[slot];

            for (i = 0; i < 8; i++) {
                uint32_t v0 = (uint32_t)m[i * 2], v1 = (uint32_t)m[i * 2 + 1];

                out[i] = (v0 & 0xFFFF0000u) | (v1 >> 16);
                out[8 + i] = (v0 << 16) | (v1 & 0xFFFFu);
            }
            return;
        }
    }

    for (i = 0; i < 8; i++) {
        uint32_t v0 = (uint32_t)fx_of(in[i * 2], 16), v1 = (uint32_t)fx_of(in[i * 2 + 1], 16);

        out[i] = (v0 & 0xFFFF0000u) | (v1 >> 16);
        out[8 + i] = (v0 << 16) | (v1 & 0xFFFFu);
    }
}

/* ---------------------------------------------------------------------------------------------------------------
 * The arc tangent of x for |x| <= 1 (patch 0013). The game's func_80003A3C, its atan2, takes it as a continued fraction
 * of eight steps, each two products, a division and two conversions, and a match asks for some dozens a frame. This
 * is Abramowitz and Stegun's polynomial 4.4.49 (within 2e-8) in 2.30 fixed point. */
uint32_t psx_atan_unit(uint32_t x) {
    uint32_t e = (x >> 23) & 0xFF, m = (x & FRACTION) | IMPLICIT, sign = x & SIGN, s, top;
    int32_t y, z, p;

    if (e < 127 - 12 || e == 255) {
        return x; /* atan x is x to a float's precision for a tiny x */
    }
    y = e >= 127 ? 0x40000000 : (int32_t)(e >= 120 ? m << (e - 120) : m >> (120 - e));
    z = mulq(y, y);
    p = Q30(0.0028662257);
    p = mulq(p, z) - Q30(0.0161657367);
    p = mulq(p, z) + Q30(0.0429096138);
    p = mulq(p, z) - Q30(0.0752896400);
    p = mulq(p, z) + Q30(0.1065626393);
    p = mulq(p, z) - Q30(0.1420889944);
    p = mulq(p, z) + Q30(0.1999355085);
    p = mulq(p, z) - Q30(0.3333314528);
    p = mulq(p, z) + 0x40000000;
    s = (uint32_t)mulq(y, p); /* 2.30, 0 to pi / 4 */
    if (s == 0) {
        return sign;
    }
    for (top = 29; !(s & (1u << top)); top--) {
    }
    if (top > 23) {
        s = (s + (1u << (top - 24))) >> (top - 23);
    } else {
        s <<= 23 - top;
    }
    return sign | (((top + 127 - 30) << 23) + (s - IMPLICIT));
}

/* ---------------------------------------------------------------------------------------------------------------
 * buildEulerRotationMatrixDegrees (patch 0014): the rotation matrix of three angles (in radians here), which the game
 * builds for every joint of every model, every frame: three sines, three cosines and sixteen products. Here the
 * sines are taken as 2.30 fixed point and stay so through the products; only the nine results become floats. An
 * entry is within 1e-7 of the game's. */
static int32_t sin_q30(uint32_t x, uint32_t add) {
    uint32_t e = (x >> 23) & 0xFF, m = (x & FRACTION) | IMPLICIT, t;
    int32_t y, z, p, s;
    uint64_t q;

    if (e >= 150 + 32 || e < 150 - 63) {
        t = 0;
    } else {
        /* the angle as a fraction of a turn times 2^32, as turn_of's, but for the smallest angles too */
        q = (uint64_t)m * 0x28BE60DBu + (((uint64_t)m * 0x9391054Au) >> 32);
        t = e >= 150 ? (uint32_t)(q << (e - 150)) : (uint32_t)(q >> (150 - e));
        if (x & SIGN) {
            t = 0u - t;
        }
    }
    t += add;
    y = (int32_t)(t & 0x3FFFFFFFu);
    if (t & 0x40000000u) {
        y = 0x40000000 - y;
    }
    z = mulq(y, y);
    p = Q30(5.692172921967926e-08);
    p = Q30(3.598843235212085e-06) - mulq(p, z);
    p = Q30(0.00016044118478735982) - mulq(p, z);
    p = Q30(0.004681754135318688) - mulq(p, z);
    p = Q30(0.07969262624616704) - mulq(p, z);
    p = Q30(0.6459640975062462) - mulq(p, z);
    p = Q30(1.5707963267948966) - mulq(p, z);
    s = mulq(y, p);
    if (s > 0x40000000) {
        s = 0x40000000;
    }
    return (t & 0x80000000u) ? -s : s;
}

static uint32_t q30_float(int32_t v) {
    uint32_t sign = v < 0 ? SIGN : 0, s = v < 0 ? (uint32_t)-v : (uint32_t)v, top;

    if (s == 0) {
        return 0;
    }
    for (top = 30; !(s & (1u << top)); top--) {
    }
    if (top > 23) {
        s = (s + (1u << (top - 24))) >> (top - 23);
        if (s >> 24) {
            s >>= 1;
            top++;
        }
    } else {
        s <<= 23 - top;
    }
    return sign | (((top + 127 - 30) << 23) + (s - IMPLICIT));
}

void psx_euler(uint32_t *m, uint32_t x, uint32_t y, uint32_t z) {
    int32_t sx = sin_q30(x, 0), cx = sin_q30(x, 0x40000000u);
    int32_t sy = sin_q30(y, 0), cy = sin_q30(y, 0x40000000u);
    int32_t sz = sin_q30(z, 0), cz = sin_q30(z, 0x40000000u);
    int32_t czsy = mulq(cz, sy), szsy = mulq(sz, sy);

    m[0] = q30_float(mulq(cz, cy));
    m[1] = q30_float(mulq(sz, cx) + mulq(czsy, sx));
    m[2] = q30_float(mulq(sz, sx) - mulq(czsy, cx));
    m[3] = 0;
    m[4] = q30_float(-mulq(sz, cy));
    m[5] = q30_float(mulq(cz, cx) - mulq(szsy, sx));
    m[6] = q30_float(mulq(cz, sx) + mulq(szsy, cx));
    m[7] = 0;
    m[8] = q30_float(sy);
    m[9] = q30_float(-mulq(cy, sx));
    m[10] = q30_float(mulq(cy, cx));
    m[11] = 0;
    m[12] = 0;
    m[13] = 0;
    m[14] = 0;
    m[15] = 0x3F800000u;
}
