/* test_fastfloat.c: checks src/psx/fastfloat.c's __mulsf3, __addsf3, sqrtf and psx_mtx_mul against the host's FPU, bit for bit,
 * its sine and cosine to within 2e-7, its arc tangent to within 1e-7, its fixed-point matrix to the bit, and its light for a vertex to within one step in 255.
 *
 *     cc -O2 -fno-builtin -o test_fastfloat tools/psx/test_fastfloat.c -lm && ./test_fastfloat
 *
 * The slow routines the PS1 takes from compiler-rt are the host's own float operations here. A NaN's bits are not
 * compared: any NaN is as good as another. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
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
uint32_t psx_frames(void) { return 0; }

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
    {
        /* the arc tangent, and the matrix as fixed point against the game's loop */
        double worst = 0;
        int t, k;

        for (t = -1000000; t <= 1000000; t++) {
            float x = (float)t / 1000000.0f;
            double e = fabs((double)f(psx_atan_unit(u(x))) - atan((double)x));

            if (e > worst) worst = e;
        }
        printf("arc tangent: worst error %.3g\n", worst);
        if (worst > 1e-7) bad++;
        for (t = 0; t < 200000; t++) {
            uint32_t in[16], out[16];

            for (k = 0; k < 16; k++) in[k] = rnd() % 5 == 0 ? 0 : (rnd() & 0x807FFFFF) | ((108 + rnd() % 33) << 23);
            psx_mtx_f2l(in, out);
            for (k = 0; k < 16; k++) {
                volatile float v = f(in[k]) * 65536.0f;
                int32_t want = (int32_t)v;
                int32_t got = (int32_t)((out[k / 2] << ((k & 1) ? 16 : 0) & 0xFFFF0000u) |
                                        ((out[8 + k / 2] >> ((k & 1) ? 0 : 16)) & 0xFFFFu));

                if (got != want) { printf("f2l %08X: %08X, not %08X\n", in[k], got, want); bad++; break; }
            }
            if (bad) break;
        }
    }
    {
        /* the rotation matrix of three angles against the game's sums in doubles */
        double worst = 0;
        int t, k;

        for (t = 0; t < 300000; t++) {
            float ax = ((float)(rnd() % 2000001) - 1000000.0f) * (t % 3 == 0 ? 1e-9f : 1e-5f);
            float ay = ((float)(rnd() % 2000001) - 1000000.0f) * 1e-5f, az = ((float)(rnd() % 2000001) - 1000000.0f) * 1e-5f;
            double sx = sin(ax), cx = cos(ax), sy = sin(ay), cy = cos(ay), sz = sin(az), cz = cos(az), want[16];
            uint32_t got[16];

            want[0] = cz * cy; want[1] = sz * cx + cz * sy * sx; want[2] = sz * sx - cz * sy * cx; want[3] = 0;
            want[4] = -sz * cy; want[5] = cz * cx - sz * sy * sx; want[6] = cz * sx + sz * sy * cx; want[7] = 0;
            want[8] = sy; want[9] = -cy * sx; want[10] = cy * cx; want[11] = 0;
            want[12] = want[13] = want[14] = 0; want[15] = 1;
            psx_euler(got, u(ax), u(ay), u(az));
            for (k = 0; k < 16; k++) {
                double e = fabs((double)f(got[k]) - want[k]);

                if (e > worst) worst = e;
            }
        }
        printf("rotation matrix: worst error %.3g\n", worst);
        if (worst > 1e-7) bad++;
    }
    {
        /* an object's view matrix in fixed point against the true product, and its point through it */
        double worst = 0, worstp = 0;
        int t, k, i2, j2;
        static uint32_t dsts[64][16];

        for (t = 0; t < 200000; t++) {
            float w[16], c[16], ax = (float)(rnd() % 6283) * 0.001f, ay = (float)(rnd() % 6283) * 0.001f;
            float sc = t % 4 == 0 ? 1.0f : 0.05f + (float)(rnd() % 300) * 0.01f, pt[3];
            uint32_t wu[16], cu[16], s0[11], out[16], *dst = dsts[t % 64];
            double truth[16], px[3];

            memset(w, 0, sizeof(w));
            w[0] = cosf(ay) * sc; w[2] = -sinf(ay) * sc;
            w[4] = sinf(ax) * sinf(ay) * sc; w[5] = cosf(ax) * sc; w[6] = sinf(ax) * cosf(ay) * sc;
            w[8] = cosf(ax) * sinf(ay) * sc; w[9] = -sinf(ax) * sc; w[10] = cosf(ax) * cosf(ay) * sc;
            w[12] = (float)(int)(rnd() % 1200) - 600; w[13] = (float)(rnd() % 300); w[14] = (float)(int)(rnd() % 1200) - 600;
            w[15] = 1;
            if (t % 5 == 0) { w[0] = 1; w[2] = 0; w[4] = 0; w[5] = 1; w[6] = 0; w[8] = 0; w[9] = 0; w[10] = 1; }
            c[0] = -2.532f; c[1] = 0; c[2] = 0; c[3] = 0; c[4] = 0; c[5] = 3.124f; c[6] = -0.3982f; c[7] = -0.3788f;
            c[8] = 0; c[9] = 1.279f; c[10] = 0.9729f; c[11] = 0.9255f;
            c[12] = 438.7f + (float)(t / 2000); c[13] = -405.1f; c[14] = 541.3f; c[15] = 710.0f;
            pt[0] = t % 3 == 0 ? 0 : (float)(int)(rnd() % 100) - 50; pt[1] = t % 3 == 0 ? 0 : (float)(int)(rnd() % 100) - 50;
            pt[2] = t % 3 == 0 ? 0 : (float)(int)(rnd() % 100) - 50;
            for (k = 0; k < 16; k++) { wu[k] = u(w[k]); cu[k] = u(c[k]); }
            for (i2 = 0; i2 < 4; i2++) for (j2 = 0; j2 < 4; j2++) {
                truth[i2 * 4 + j2] = 0;
                for (k = 0; k < 4; k++) truth[i2 * 4 + j2] += (double)w[i2 * 4 + k] * (double)c[k * 4 + j2];
            }
            memset(s0, 0, sizeof(s0));
            s0[3] = u(pt[0]); s0[4] = u(pt[1]); s0[5] = u(pt[2]);
            psx_scene_depth(dst, wu, cu, s0);
            psx_mtx_f2l(dst, out);
            for (k = 0; k < 16; k++) {
                int32_t got = (int32_t)((out[k / 2] << ((k & 1) ? 16 : 0) & 0xFFFF0000u) |
                                        ((out[8 + k / 2] >> ((k & 1) ? 0 : 16)) & 0xFFFFu));
                double e = fabs((double)got / 65536.0 - truth[k]);

                if (e > worst) worst = e;
            }
            for (k = 0; k < 3; k++) {
                px[k] = pt[0] * truth[k] + pt[1] * truth[4 + k] + pt[2] * truth[8 + k] + truth[12 + k];
                if (fabs((double)f(s0[6 + k]) - px[k]) > worstp) worstp = fabs((double)f(s0[6 + k]) - px[k]);
            }
            {
                double dd = px[2] * 1024.0 + sqrt(px[0] * px[0] + px[1] * px[1]);

                if (fabs((double)f(s0[10]) - dd) > 4.0 + fabs(dd) * 1e-6) { /* z to a 500th, times 1024 */ printf("depth %g, not %g\n", (double)f(s0[10]), dd); bad++; break; }
            }
        }
        printf("view matrix: worst error %.3g, its point %.3g\n", worst, worstp);
        if (worst > 2e-4 || worstp > 2e-2) bad++; /* the point is for the sort alone */
    }
    {
        /* the models' light against the game's loop in floats: a rotation and a scale, a unit light */
        int worst = 0, t, k;

        for (t = 0; t < 200000; t++) {
            float m[16], d[3], scale = 0.01f + (float)(rnd() % 4000) * 0.01f, len;
            float ax = (float)(rnd() % 6283) * 0.001f, ay = (float)(rnd() % 6283) * 0.001f;
            float amb = (float)(rnd() % 120), sc = (float)(rnd() % 300);
            uint32_t mu[16], du[3];
            LitVtx v;
            float tx, ty, tz, dot, value;
            int want, diff;

            memset(m, 0, sizeof(m));
            m[0] = cosf(ay) * scale; m[1] = 0; m[2] = -sinf(ay) * scale;
            m[4] = sinf(ax) * sinf(ay) * scale; m[5] = cosf(ax) * scale; m[6] = sinf(ax) * cosf(ay) * scale;
            m[8] = cosf(ax) * sinf(ay) * scale; m[9] = -sinf(ax) * scale; m[10] = cosf(ax) * cosf(ay) * scale;
            m[12] = 100; m[13] = -50; m[14] = 25; m[15] = 1;
            d[0] = (float)(int)(rnd() % 201) - 100; d[1] = (float)(int)(rnd() % 201) - 100; d[2] = (float)(rnd() % 100) + 1;
            len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            for (k = 0; k < 3; k++) { d[k] /= len; du[k] = u(d[k]); }
            for (k = 0; k < 16; k++) mu[k] = u(m[k]);
            v.nx = (int8_t)(rnd() % 255 - 127); v.ny = (int8_t)(rnd() % 255 - 127); v.nz = (int8_t)(rnd() % 255 - 127);
            if (v.nx * v.nx + v.ny * v.ny + v.nz * v.nz < 400) continue; /* the game's normals are long */
            tx = v.nx * m[0] + v.ny * m[4] + v.nz * m[8];
            ty = v.nx * m[1] + v.ny * m[5] + v.nz * m[9];
            tz = v.nx * m[2] + v.ny * m[6] + v.nz * m[10];
            len = sqrtf(tx * tx + ty * ty + tz * tz);
            dot = (d[0] * tx + d[1] * ty + d[2] * tz) / len;
            value = amb;
            if (dot > 0.0f) { value += sc * dot; if (255.0 < value) value = 255.0f; }
            want = (int)value;
            psx_light_vertices(mu, &v, 1, du, u(amb), u(sc), 255);
            diff = abs((int)v.alpha - want);
            if (diff > worst) worst = diff;
        }
        printf("light: worst difference %d of 255\n", worst);
        if (worst > 1) bad++;
    }
    printf("%ld pairs and 2000000 matrix products, %ld wrong\n", n, bad);
    return bad != 0;
}
