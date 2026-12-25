/* test_fastfloat.c: checks src/psx/fastfloat.c's __mulsf3, __addsf3, sqrtf and psx_mtx_mul against the host's FPU, bit for bit,
 * and its sine and cosine to within 2e-7.
 *
 *     cc -O2 -fno-builtin -o test_fastfloat tools/psx/test_fastfloat.c -lm && ./test_fastfloat
 *
 * The slow routines the PS1 takes from compiler-rt are the host's own float operations here. A NaN's bits are not
 * compared: any NaN is as good as another. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define __mulsf3 fast_mulsf3
#define __addsf3 fast_addsf3
#define sqrtf fast_sqrtf
#include "../../src/psx/fastfloat.c"

static float f(uint32_t u) { float x; memcpy(&x, &u, 4); return x; }
static uint32_t u(float x) { uint32_t v; memcpy(&v, &x, 4); return v; }
uint32_t psx_slow_mulsf3(uint32_t a, uint32_t b) { volatile float x = f(a), y = f(b); return u(x * y); }
uint32_t psx_slow_addsf3(uint32_t a, uint32_t b) { volatile float x = f(a), y = f(b); return u(x + y); }
#undef sqrtf
uint32_t psx_slow_sqrtf(uint32_t a) { return u(sqrtf(f(a))); }
static uint32_t host_sqrtf(uint32_t a) { return u(sqrtf(f(a))); }

static uint32_t g_seed = 12345;
static uint32_t rnd(void) {
    g_seed ^= g_seed << 13; g_seed ^= g_seed >> 17; g_seed ^= g_seed << 5;
    return g_seed;
}
static int is_nan(uint32_t v) { return (v & 0x7FFFFFFF) > 0x7F800000; }

void psx_mtx_mul(uint32_t *dst, const uint32_t *a, const uint32_t *b);

/* a matrix product against the game's loop, with the zeros, ones and small numbers that scene matrices have */
static long check_mtx(void) {
    static const uint32_t common[] = { 0, 0, 0, 0x80000000, 0x3F800000, 0xBF800000, 0x7F800000, 1 };
    volatile float a[4][4], b[4][4], want[4][4];
    uint32_t ua[16], ub[16], got[16];
    int i, j, k;
    long bad = 0;

    for (i = 0; i < 16; i++) {
        uint32_t r = rnd();

        ua[i] = r % 3 == 0 ? common[(r >> 8) % 8] : (rnd() & 0x807FFFFF) | ((120 + (r >> 8) % 16) << 23);
        r = rnd();
        ub[i] = r % 3 == 0 ? common[(r >> 8) % 8] : (rnd() & 0x807FFFFF) | ((120 + (r >> 8) % 16) << 23);
        a[i / 4][i % 4] = f(ua[i]);
        b[i / 4][i % 4] = f(ub[i]);
    }
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            volatile float sum = 0;

            for (k = 0; k < 4; k++) {
                sum += a[i][k] * b[k][j];
            }
            want[i][j] = sum;
        }
    }
    psx_mtx_mul(got, ua, ub);
    for (i = 0; i < 16; i++) {
        uint32_t w = u(want[i / 4][i % 4]);

        if (got[i] != w && !(is_nan(got[i]) && is_nan(w))) {
            printf("mtx element %d: %08X, not %08X\n", i, got[i], w);
            bad++;
        }
    }
    return bad;
}

static long check(uint32_t a, uint32_t b) {
    volatile float x = f(a), y = f(b);
    uint32_t m = u(x * y), s = u(x + y), fm = fast_mulsf3(a, b), fs = fast_addsf3(a, b);
    long bad = 0;

    if (fm != m && !(is_nan(fm) && is_nan(m))) { if (bad < 5) printf("mul %08X %08X: %08X, not %08X\n", a, b, fm, m); bad++; }
    {
        uint32_t q = fast_sqrtf(a), hq = host_sqrtf(a);

        if (q != hq && !(is_nan(q) && is_nan(hq))) { printf("sqrt %08X: %08X, not %08X\n", a, q, hq); bad++; }
    }
    if (fs != s && !(is_nan(fs) && is_nan(s))) { printf("add %08X %08X: %08X, not %08X\n", a, b, fs, s); bad++; }
    return bad;
}

int main(void) {
    static const uint32_t edge[] = { 0, 0x80000000, 1, 0x007FFFFF, 0x00800000, 0x00800001, 0x3F800000, 0xBF800000,
        0x3F7FFFFF, 0x3F800001, 0x7F7FFFFF, 0x7F800000, 0xFF800000, 0x7FC00000, 0x40000000, 0x3F000000, 0x4B800000,
        0x33800000, 0x80800000, 0xFF7FFFFF, 0x00FFFFFF, 0x34000000, 0x3EAAAAAB };
    long bad = 0, n = 0;
    unsigned i, j;

    for (i = 0; i < sizeof(edge) / 4; i++) {
        for (j = 0; j < sizeof(edge) / 4; j++) { bad += check(edge[i], edge[j]); n++; }
    }
    for (i = 0; i < 40000000 && bad < 20; i++) {
        uint32_t a = rnd(), b = rnd();

        switch (i & 3) { /* any bits; near exponents, where additions cancel and round; near the edges */
        case 1: b = (b & 0x807FFFFF) | ((((a >> 23) + (rnd() % 7) - 3) & 0xFF) << 23); break;
        case 2: a = (a & 0x807FFFFF) | ((rnd() % 60) << 23); b = (b & 0x807FFFFF) | ((rnd() % 200) << 23); break;
        case 3: a = (a & 0x807FFFFF) | ((200 + rnd() % 56) << 23); b = (b & 0x807FFFFF) | ((100 + rnd() % 156) << 23); break;
        }
        bad += check(a, b); n++;
    }
    for (i = 0; i < 2000000 && bad < 20; i++) {
        bad += check_mtx();
    }
    {
        /* sine and cosine: within 2e-7 of the host's, over the angles a game uses and a few it does not */
        double worst = 0;
        float x;

        for (i = 0; i < 4000000; i++) {
            uint32_t r = rnd();
            double es, ec;

            x = (i & 1) ? (float)((int32_t)r) / 16777216.0f : (float)((int32_t)r) / 2147483648.0f * 6.5f;
            if (i % 1000 == 0) x = f((r & 0x807FFFFF) | ((100 + rnd() % 30) << 23));
            es = fabs((double)f(psx_sinf(u(x))) - sin((double)x));
            ec = fabs((double)f(psx_cosf(u(x))) - cos((double)x));
            if (es > worst) worst = es;
            if (ec > worst) worst = ec;
        }
        printf("sine and cosine: worst error %.3g\n", worst);
        if (worst > 2e-7) bad++;
        if (psx_sinf(0) != 0 || psx_sinf(0x80000000) != 0x80000000 || psx_cosf(0) != 0x3F800000) { printf("sin 0 or cos 0\n"); bad++; }
    }
    printf("%ld pairs and 2000000 matrix products, %ld wrong\n", n, bad);
    return bad != 0;
}
