/* fastfloat.h: single-precision multiply and add for the PS1, inline: see fastfloat.c, which gives them to the compiler
 * as __mulsf3 and __addsf3, and psx_mtx_mul, which uses them without a call for each. */
#ifndef PSX_FASTFLOAT_H
#define PSX_FASTFLOAT_H
#include <stdint.h>

uint32_t psx_slow_mulsf3(uint32_t a, uint32_t b);
uint32_t psx_slow_addsf3(uint32_t a, uint32_t b);

#define SIGN 0x80000000u
#define IMPLICIT 0x00800000u
#define FRACTION 0x007FFFFFu

static inline uint32_t ff_mul(uint32_t a, uint32_t b) {
    uint32_t ea = (a >> 23) & 0xFF, eb = (b >> 23) & 0xFF;
    uint32_t sign = (a ^ b) & SIGN;
    uint32_t hi, lo;
    int32_t e;
    uint64_t p;

    if (ea - 1 >= 254u || eb - 1 >= 254u) {
        /* a zero times a finite number is a zero; the rest (denormals, infinities, NaNs) is rare */
        if (((a << 1) == 0 && eb != 255) || ((b << 1) == 0 && ea != 255)) {
            return sign;
        }
        return psx_slow_mulsf3(a, b);
    }
    /* 24 bits times 24 bits moved up 8: the product's top 24 bits land in hi, the rest in lo */
    p = (uint64_t)((a & FRACTION) | IMPLICIT) * (((b & FRACTION) | IMPLICIT) << 8);
    hi = (uint32_t)(p >> 32);
    lo = (uint32_t)p;
    e = (int32_t)(ea + eb) - 127;
    if (hi & IMPLICIT) {
        e++;
    } else {
        hi = (hi << 1) | (lo >> 31);
        lo <<= 1;
    }
    if ((uint32_t)(e - 1) >= 254u) {
        return psx_slow_mulsf3(a, b); /* overflows, or is denormal or zero */
    }
    /* round to nearest, ties to even; a carry out of the fraction goes into the exponent, as it should */
    hi += (lo > SIGN) || (lo == SIGN && (hi & 1));
    return sign | (((uint32_t)e << 23) + (hi - IMPLICIT));
}

static inline uint32_t ff_add(uint32_t a, uint32_t b) {
    uint32_t ea, eb, ma, mb, d, low;

    if ((a & ~SIGN) < (b & ~SIGN)) { /* a is the one of larger magnitude */
        uint32_t t = a;

        a = b;
        b = t;
    }
    ea = (a >> 23) & 0xFF;
    eb = (b >> 23) & 0xFF;
    if (ea - 1 >= 254u || eb - 1 >= 254u) {
        if ((b << 1) == 0 && ea != 255) {
            /* a number plus a zero is the number; two zeros give -0 only when both are -0 */
            return (a << 1) == 0 ? a & b : a;
        }
        return psx_slow_addsf3(a, b);
    }
    /* three more bits below each: guard, round and sticky */
    ma = ((a & FRACTION) | IMPLICIT) << 3;
    mb = ((b & FRACTION) | IMPLICIT) << 3;
    d = ea - eb;
    if (d != 0) {
        if (d < 27) {
            mb = (mb >> d) | ((mb << (32 - d)) != 0);
        } else {
            mb = 1;
        }
    }
    if (((a ^ b) & SIGN) == 0) {
        ma += mb;
        if (ma & (IMPLICIT << 4)) {
            ma = (ma >> 1) | (ma & 1);
            ea++; /* 255 gives an infinity below: the fraction is then zero */
            if (ea == 255) {
                return (a & SIGN) | 0x7F800000u;
            }
        }
    } else {
        ma -= mb;
        if (ma == 0) {
            return 0; /* x - x is +0 when rounding to nearest */
        }
        while (!(ma & (IMPLICIT << 3))) {
            ma <<= 1;
            ea--;
        }
        if ((int32_t)ea <= 0) {
            return psx_slow_addsf3(a, b); /* a denormal */
        }
    }
    low = ma & 7;
    ma >>= 3;
    ma += (low > 4) || (low == 4 && (ma & 1));
    return (a & SIGN) | ((ea << 23) + (ma - IMPLICIT));
}

#endif
