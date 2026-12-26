/* The other wrestler's mind. It plays by pressing the same buttons a person has. */
#include "gfx.h"
#include "match.h"

static int iabs_(int a) { return a < 0 ? -a : a; }
static int pinned[2];      /* when it last tried a pin */
static int next_[2], plan[2], plan_t[2];

void ai_think(Man *m, Man *o) {
    Input *in = &m->in;
    int d = dist_to(m, o), to = head_to(m, o), i = m->id, r;
    in->mv = -1; in->ud = in->lr = 0; in->press = in->tap = in->hold = in->mash = 0;
    if (phase != PH_FIGHT) return;

    if (hold.on) {
        if (hold.v == i) {
            /* fresh: gets out often. Spent: hardly */
            int fresh = 1000 - m->hurt;
            if (hold.i == P_PIN || hold.i == P_CHINLOCK || hold.i == P_LEGLOCK) { if (rnd(1000) < 88 + fresh / 8) in->mash = 1; }
            else if (hold.i == P_HOLD) { if (hold.t == 18 && rnd(100) < 14 + m->heat / 60) in->press = B_REVERSE; if (rnd(100) < 5) in->mash = 1; }
            else if (hold.t == 10 && rnd(100) < 6 + m->heat / 70 + (m->special ? 8 : 0)) in->press = B_REVERSE;
        } else if (hold.i == P_HOLD && hold.t == 22 + (plan_t[i] & 15)) {
            r = rnd(100);
            if (m->special) in->press = B_TAUNT;
            else if (r < 16) in->press = B_RUN;
            else if (r < 34) { in->press = B_STRIKE; in->lr = rnd(2); }
            else { in->press = B_GRAPPLE; r = rnd(o->hurt > 300 ? 4 : 3); if (r == 1) in->lr = 1; if (r == 2) in->ud = -1; if (r == 3) in->ud = 1; }
        }
        return;
    }
    plan_t[i]++;
    if (m->st == ST_DOWN) { if (rnd(100) < 5) in->mash = 1; return; }
    if (m->st == ST_GROGGY) { if (rnd(100) < 4) in->mash = 1; return; }
    if (m->st == ST_RUN) {
        if (m->flags & F_WHIPPED && !(m->flags & F_BOUNCED)) return;
        if (d < 820 && d > 500) { if (m->flags & F_WHIPPED) { if (rnd(100) < 8) in->press = B_STRIKE; } else in->press = rnd(3) ? B_STRIKE : B_GRAPPLE; }
        return;
    }
    if (m->st != ST_IDLE) return;
    if (o->st == ST_RUN) {
        if (d < 1250 && iabs_(turn(head_to(o, m) - o->yaw)) < 420) {
            r = rnd(100);
            if (r < 12) { in->press = B_GRAPPLE; if (rnd(2)) in->mv = to; }
            else if (r < 15) in->press = B_BLOCK;
        }
        return;
    }
    if (o->st == ST_ANIM && d < 800 && o->t == 4 && (o->an == A_HOOK || o->an == A_ELBOW || o->an == A_CHOP || o->an == A_GUTKICK || o->an == A_JAB)) {
        if (rnd(100) < 26) { in->press = B_BLOCK; return; }
    }
    if (--next_[i] > 0) {   /* carrying on with what was decided */
        if (plan[i] == 1 && d > 640) in->mv = to;
        if (plan[i] == 2) { in->mv = (to + 1024) & 4095; if (d > 1500) in->mv = to; }
        if (plan[i] == 3) in->mv = (to + 2048) & 4095;
        return;
    }
    next_[i] = 10 + rnd(16);
    if (o->st == ST_DOWN) {
        if (d > 760) { plan[i] = 1; in->mv = to; next_[i] = 8; return; }
        r = rnd(100);
        if (clock_t < pinned[i]) pinned[i] = 0;
        if ((o->hurt > 330 + rnd(420) || o->wait > 200) && clock_t - pinned[i] > 420) { in->tap = B_GRAPPLE; pinned[i] = clock_t; }
        else if (i == 1 && (m->heat > 500 || m->special) && o->wait > 60 && r < 40) in->press = B_TAUNT;
        else if (r < 30) in->tap = B_STRIKE;
        else if (r < 50) in->hold = B_STRIKE;
        else if (r < 62) in->hold = B_GRAPPLE;
        else if (r < 74) in->press = B_RUN;
        else { plan[i] = 3; next_[i] = 26; }
        return;
    }
    if (d > 1700) {
        r = rnd(100);
        if (r < 10) in->press = B_TAUNT;
        else if (r < 22) in->press = B_RUN;
        else { plan[i] = r < 88 ? 1 : 2; next_[i] = 24; }
        return;
    }
    if (d > 780) { plan[i] = rnd(5) ? 1 : 2; next_[i] = 8 + rnd(12); if (plan[i] == 1 && d < 1000 && rnd(3) == 0) in->press = B_GRAPPLE; else if (rnd(100) < 7) in->press = B_RUN; return; }
    if (m->special && o->st == ST_GROGGY) { in->press = B_TAUNT; return; }
    r = rnd(100);
    if (o->st == ST_GROGGY) { if (r < 66) in->press = B_GRAPPLE; else if (r < 90) in->hold = B_STRIKE; else in->press = B_TAUNT; return; }
    if (r < 34) in->tap = B_STRIKE;
    else if (r < 46) in->hold = B_STRIKE;
    else if (r < 54) { in->tap = B_STRIKE; in->ud = 1; }
    else if (r < 86) in->press = B_GRAPPLE;
    else { plan[i] = r < 93 ? 3 : 2; next_[i] = 20 + rnd(20); }
}
