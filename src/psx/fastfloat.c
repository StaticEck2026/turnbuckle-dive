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

    for (i = 0; i < 16; i++) {
        uint32_t w = m[i];

        x = ((x << 5) | (x >> 27)) ^ w;
        y = y + w + (y << 3) + (x >> 7);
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

void psx_mtx_mul(uint32_t *dst, const uint32_t *a, const uint32_t *b) {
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
            return;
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
                    sum = ff_add(sum, ff_mul(x, y));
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
}
