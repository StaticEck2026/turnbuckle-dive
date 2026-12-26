/* RINGSIDE: one match for a PlayStation as it was sold. */
#include <psxapi.h>
#include <psxetc.h>
#include <psxgpu.h>
#include <psxpad.h>
#include "gfx.h"
#include "match.h"
#include "snd.h"

static uint8_t padbuf[2][34];
volatile struct { uint32_t frames, retraces, worst, prims; int32_t crowd; } dbg = {0, 0, 0, 0, 0};

#define TAP 9           /* a button held for longer than this many sixtieths is held */
static int was[2], since[2][2], cam_heading;

static int buttons(int p) {
    const PADTYPE *b = (const PADTYPE *)padbuf[p];
    if (b->stat) return 0;
    return ~b->btn & 0xFFFF;
}

static void read_pad(int p, Input *in, int step) {
    static const uint16_t map[6][2] = {{PAD_CROSS, B_STRIKE}, {PAD_CIRCLE, B_GRAPPLE}, {PAD_TRIANGLE, B_RUN}, {PAD_SQUARE, B_TAUNT},
                                       {PAD_L1, B_BLOCK}, {PAD_R1, B_REVERSE}};
    int b = buttons(p), now = b & ~was[p], i, u = !!(b & PAD_DOWN) - !!(b & PAD_UP), l = !!(b & PAD_RIGHT) - !!(b & PAD_LEFT);
    in->press = in->tap = in->hold = in->mash = 0;
    in->ud = u; in->lr = l;
    in->mv = u || l ? (cam_heading + iatan2(-l, -u)) & 4095 : -1;
    for (i = 0; i < 6; i++) if (now & map[i][0]) { in->press |= map[i][1]; in->mash = 1; }
    for (i = 0; i < 2; i++) {
        int k = map[i][0], *s = &since[p][i];
        if (now & k) *s = 1;
        else if (*s > 0) {
            if (!(b & k)) { in->tap |= map[i][1]; *s = 0; }
            else if (++*s > TAP) { in->hold |= map[i][1]; *s = 0; }
        }
    }
    was[p] = b;
    (void)step;
}

int main(void) {
    int dt = 2, i, old = 0;
    gfx_init();
    snd_init();
    InitPAD(padbuf[0], 34, padbuf[1], 34);
    StartPAD();
    for (i = 0; i < 68; i++) padbuf[i / 34][i % 34] = 0xFF;   /* nobody there until one answers */
    ChangeClearPAD(0);
    match_start();
    for (;;) {
        int b = buttons(0), now = b & ~old;
        old = b;
        if (now & PAD_SELECT) you = you == 0 ? 1 : you == 1 ? 2 : 0;    /* one, the other, or sit back and watch */
        if (buttons(1) & PAD_START) pad2 = 1;
        if (now & PAD_START && phase == PH_END && phase_t > 90) match_start();
        cam_heading = match_heading();
        if (dt > 6) dt = 6;
        for (i = 0; i < dt; i++) {
            Man *m;
            int k;
            for (k = 0; k < 2; k++) {
                m = &man[k];
                if (you == k) read_pad(0, &m->in, i);
                else if (pad2 && you < 2) read_pad(1, &m->in, i);
                else ai_think(m, &man[1 - k]);
            }
            match_step();
        }
        gfx_begin();
        match_draw(dt);
        dt = gfx_end();
        dbg.frames++; dbg.retraces += dt; dbg.prims = gfx_prims; dbg.crowd = snd_level();
        if ((uint32_t)dt > dbg.worst && dbg.frames > 5) dbg.worst = dt;
        rnd(2);
    }
    return 0;
}
