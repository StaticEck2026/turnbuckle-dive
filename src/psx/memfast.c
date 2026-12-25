/* memfast.c: memcpy for the PS1 program.
 *
 * PSn00bSDK's memcpy copies a byte at a time, and the compiler calls memcpy for every structure it copies: a profile
 * had 7% of a scene's time in it. The linker gives every call to this one (-Wl,--wrap=memcpy in psx/CMakeLists.txt),
 * which copies words when the two addresses allow it. The file is compiled with
 * -fno-tree-loop-distribute-patterns, or the compiler would turn these loops into a call to memcpy. */
#include <stddef.h>
#include <stdint.h>

void *__wrap_memcpy(void *dest, const void *src, size_t count) {
    uint8_t *d = dest;
    const uint8_t *s = src;

    if ((((uintptr_t)d ^ (uintptr_t)s) & 3) == 0 && count >= 8) {
        uint32_t *dw;
        const uint32_t *sw;

        while ((uintptr_t)d & 3) { /* up to the first whole word */
            *d++ = *s++;
            count--;
        }
        dw = (uint32_t *)d;
        sw = (const uint32_t *)s;
        while (count >= 16) {
            uint32_t a = sw[0], b = sw[1], c = sw[2], e = sw[3];

            dw[0] = a;
            dw[1] = b;
            dw[2] = c;
            dw[3] = e;
            dw += 4;
            sw += 4;
            count -= 16;
        }
        while (count >= 4) {
            *dw++ = *sw++;
            count -= 4;
        }
        d = (uint8_t *)dw;
        s = (const uint8_t *)sw;
    }
    while (count > 0) {
        *d++ = *s++;
        count--;
    }
    return dest;
}
