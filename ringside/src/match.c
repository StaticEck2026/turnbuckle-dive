#include <psxgte.h>
#include "gfx.h"
#include "match.h"
#include "snd.h"

#define EDGE 2700       /* how far a pelvis gets from the middle */
#define NEARBY 760      /* a hold or a blow reaches this far */
#define STAND 560       /* and is given from this far */

Man man[3];
Hold hold;
int phase, phase_t, count, clock_t, winner, how, you = 1, pad2;
static int count_t, ref_task, excite, shake, title_t, note_t, seed = 1234567;
static const char *title, *note;
static struct { int x, y, z, t, pal; } spark[6];
static int bulge[4][2], bulge_v[4];
static int cyaw = 0, cx, cz, cd = 5200, cy = 1000, ch = 260;

static const char *const NAME[2] = {"BUCK HOLLORAN", "ADRIAN VALE"};

/* each wrestler's own repertoire */
typedef struct {
    uint8_t idle, light[3], heavy, gut, runs, runs2, ground, drop, taunt[2], win;
    uint8_t g_mid, g_up, g_down, g_side, k_mid, k_dir, behind, in_run, in_run2, sub, fin;
} Style;
static const Style style[2] = {
    {A_IDLE_B, {A_JAB, A_JAB, A_HOOK}, A_HOOK, A_GUTKICK, A_LARIAT, 0, A_STOMP, A_FISTDROP, {A_TAUNT_B1, A_TAUNT_B2}, A_WIN_B,
     P_SUPLEX, P_BREAKER, P_DRIVER, P_SLAM, P_FISTS, P_BUST, P_GERMAN, P_BUST_RUN, P_BACKDROP, P_CHINLOCK, P_FIN_B},
    {A_IDLE_S, {A_JAB, A_CHOP, A_ELBOW}, A_ELBOW, A_GUTKICK, A_BIGBOOT, A_LARIAT, A_STOMP, A_ELBOWDROP, {A_TAUNT_S1, A_TAUNT_S2}, A_WIN_S,
     P_SLAM, P_DDT, P_BELLY, P_SWEEP, P_SUPLEX, P_SAMOAN, P_GERMAN, P_BACKDROP, P_BUST_RUN, P_LEGLOCK, P_FIN_S},
};

/* ------------------------------------------------------------------ small things */
int rnd(int n) { seed = seed * 1103515245 + 12345; return ((seed >> 16) & 0x7FFF) % n; }
int turn(int a) { a &= 4095; return a > 2047 ? a - 4096 : a; }
static int iabs(int a) { return a < 0 ? -a : a; }
static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
int dist_to(const Man *a, const Man *b) { int x = b->x - a->x, z = b->z - a->z; return isq(x * x + z * z); }
int head_to(const Man *a, const Man *b) { return iatan2(b->x - a->x, b->z - a->z); }
static void turn_to(int *yaw, int to, int by) { int d = turn(to - *yaw); *yaw = (*yaw + clamp(d, -by, by)) & 4095; }
static void say(const char *s, int t) { title = s; title_t = t; }
static void tell(const char *s, int t) { note = s; note_t = t; }
static Man *other(Man *m) { return &man[1 - m->id]; }

static void heat(Man *m, int by) {
    if (m->special) return;
    m->heat = clamp(m->heat + by, 0, 1000);
    if (m->heat == 1000) {
        m->special = 900;
        excite = 100;
        snd_play(S_POP, 0x3000, 4096);
        tell(m->id ? "VALE IS ON FIRE!" : "HOLLORAN IS ON FIRE!", 100);
    }
}

static void hurt(Man *m, int by) {
    Man *o = other(m);
    by = o->special ? by : by * 4 / 5;
    m->hurt = clamp(m->hurt + by, 0, 1000);
    heat(o, by * 3 / 2);
    if (!m->special) m->heat = clamp(m->heat - by / 3, 0, 1000);
    excite = clamp(excite + by / 3, 0, 100);
}

static void sparkle(int x, int y, int z, int pal) {
    static int n;
    n = (n + 1) % 6;
    spark[n].x = x; spark[n].y = y; spark[n].z = z; spark[n].t = 9; spark[n].pal = pal;
}

/* ------------------------------------------------------------------ poses */
static void normal(int16_t *q) {
    int l = (q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]) >> 12, k;
    if (l > 3600 && l < 4600) k = (12288 - l) >> 1;
    else { int r = isq(l << 12); if (r < 64) { q[0] = 4096; q[1] = q[2] = q[3] = 0; return; } k = (4096 << 12) / r; }
    q[0] = q[0] * k >> 12; q[1] = q[1] * k >> 12; q[2] = q[2] * k >> 12; q[3] = q[3] * k >> 12;
}

static void mix(int16_t *d, const int16_t *a, const int16_t *b, int u) {
    int dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3], i;
    for (i = 0; i < 4; i++) {
        int to = dot < 0 ? -b[i] : b[i];
        d[i] = a[i] + ((to - a[i]) * u >> 12);
    }
    normal(d);
}

static void sample(const Track *tr, int t, int x, int z, int yaw, Pose *p) {
    const int16_t *a, *b;
    int f, i, c = icos(yaw), s = isin(yaw), px, pz, hc, hs, qw, qx, qy, qz;
    if (tr->loop) while (t >= tr->end) t -= tr->end - tr->from;
    if (t > tr->end) t = tr->end;
    a = (const int16_t *)anim_data + tr->at + (t / ANIM_STEP) * (3 + BONES * 4);
    f = (t % ANIM_STEP) * 4096 / ANIM_STEP;
    b = f ? a + 3 + BONES * 4 : a;
    px = a[0] + ((b[0] - a[0]) * f >> 12);
    pz = a[2] + ((b[2] - a[2]) * f >> 12);
    p->p[0] = x + ((px * c + pz * s) >> 12);
    p->p[1] = a[1] + ((b[1] - a[1]) * f >> 12);
    p->p[2] = z + ((pz * c - px * s) >> 12);
    for (i = 0; i < BONES; i++) mix(p->q[i], a + 3 + i * 4, b + 3 + i * 4, f);
    hc = icos(yaw >> 1); hs = isin(yaw >> 1);
    qw = p->q[0][0]; qx = p->q[0][1]; qy = p->q[0][2]; qz = p->q[0][3];
    p->q[0][0] = (hc * qw - hs * qy) >> 12; p->q[0][1] = (hc * qx + hs * qz) >> 12;
    p->q[0][2] = (hc * qy + hs * qw) >> 12; p->q[0][3] = (hc * qz - hs * qx) >> 12;
}

static void pose_man(Man *m, int dt) {
    Pose p;
    int i, u;
    if (m->st == ST_PAIR) {
        const PairDef *d = &pairs[hold.i];
        sample(hold.a == m->id ? &d->a : &d->v, hold.t, hold.x, hold.z, hold.yaw, &p);
    } else
        sample(&singles[m->an].t, m->t, m->x, m->z, m->yaw, &p);
    if (m->blend <= dt) { m->pose = p; m->blend = 0; return; }
    u = dt * 4096 / m->blend;
    m->blend -= dt;
    for (i = 0; i < 3; i++) m->pose.p[i] += (p.p[i] - m->pose.p[i]) * u >> 12;
    for (i = 0; i < BONES; i++) {
        int16_t q[4], *d = m->pose.q[i];
        mix(q, d, p.q[i], u);
        d[0] = q[0]; d[1] = q[1]; d[2] = q[2]; d[3] = q[3];
    }
}

/* ------------------------------------------------------------------ changing what someone does */
static void set_anim(Man *m, int an, int blend) {
    m->an = an; m->t = 0; m->ev = 0; m->blend = blend;
}

/* the place an animation has carried it to */
static void settle(Man *m, const int16_t *p, int yaw, int bx, int bz, int by) {
    int c = icos(by), s = isin(by);
    m->x = clamp(bx + ((p[0] * c + p[1] * s) >> 12), -EDGE, EDGE);
    m->z = clamp(bz + ((p[1] * c - p[0] * s) >> 12), -EDGE, EDGE);
    m->yaw = (by + yaw) & 4095;
}

static void act(Man *m, int an, int blend) { m->st = ST_ANIM; m->flags = 0; set_anim(m, an, blend); }
static int still(const Man *m) { return m->model == 2 ? A_REF_IDLE : style[m->id].idle; }
static void idle(Man *m) { m->st = ST_IDLE; m->flags = 0; m->legs = 0; set_anim(m, still(m), 8); }

static void down(Man *m, int face, int wait) {
    m->st = ST_DOWN; m->face = face; m->wait = wait; m->flags = 0;
    set_anim(m, face == 2 ? A_LIE_F : A_LIE_B, 6);
}

static void groggy(Man *m, int t) { m->st = ST_GROGGY; m->wait = t; m->flags = 0; set_anim(m, A_GROGGY, 10); }
static int down_time(const Man *m) { return 70 + m->hurt / 4; }

static void where_it_is(Man *m) { m->x = clamp(m->pose.p[0], -EDGE, EDGE); m->z = clamp(m->pose.p[2], -EDGE, EDGE); }

/* two bodies in one move. On the feet they meet halfway; on the mat the one who lies there stays where he is. */
static void start_pair(int i, Man *a, Man *v, int blend) {
    const PairDef *d = &pairs[i];
    int c, s, k, x0 = d->v.p0[0] - d->a.p0[0], z0 = d->v.p0[1] - d->a.p0[1], again = hold.on;
    int ground = i == P_PIN || i == P_LEGLOCK || i == P_CHINLOCK || i == P_KICKOUT;
    if (again) { where_it_is(a); where_it_is(v); }
    if (ground)
        hold.yaw = (again ? hold.yaw : v->face == 2 ? v->yaw + 2048 : v->yaw) & 4095;
    else
        hold.yaw = (head_to(a, v) - iatan2(x0, z0)) & 4095;
    c = icos(hold.yaw); s = isin(hold.yaw);
    if (ground) {
        hold.x = v->x - ((d->v.p0[0] * c + d->v.p0[1] * s) >> 12);
        hold.z = v->z - ((d->v.p0[1] * c - d->v.p0[0] * s) >> 12);
    } else {
        int mx = (d->v.p0[0] + d->a.p0[0]) / 2, mz = (d->v.p0[1] + d->a.p0[1]) / 2;
        hold.x = (a->x + v->x) / 2 - ((mx * c + mz * s) >> 12);
        hold.z = (a->z + v->z) / 2 - ((mz * c - mx * s) >> 12);
    }
    hold.dx = hold.dz = 0;
    if (!ground) {   /* room for the whole move inside the ropes */
        int lx = 0, hx = 0, lz = 0, hz = 0;
        for (k = 0; k < 4; k++) {
            int px = k & 1 ? d->hi[0] : d->lo[0], pz = k & 2 ? d->hi[1] : d->lo[1];
            int x = hold.x + ((px * c + pz * s) >> 12), z = hold.z + ((pz * c - px * s) >> 12);
            if (-2450 - x > lx) lx = -2450 - x;
            if (x - 2450 > hx) hx = x - 2450;
            if (-2450 - z > lz) lz = -2450 - z;
            if (z - 2450 > hz) hz = z - 2450;
        }
        hold.dx = lx - hx; hold.dz = lz - hz;
    }
    hold.slide = 26;
    hold.on = 1; hold.i = i; hold.a = a->id; hold.v = v->id; hold.t = 0; hold.ev = 0; hold.esc = 0;
    a->st = v->st = ST_PAIR;
    a->flags = v->flags = 0;
    a->blend = v->blend = blend;
    if (d->title && i != P_CHINLOCK && i != P_LEGLOCK) say(d->title, 110);
    if (d->title && (i == P_CHINLOCK || i == P_LEGLOCK)) say(d->title, 200);
}

static void finisher(Man *a, Man *v) {
    a->special = 0; a->heat = 0;
    excite = 100;
    snd_play(S_POP, 0x3FFF, 4000);
    start_pair(style[a->id].fin, a, v, 9);
}

static void end_pair(void) {
    const PairDef *d = &pairs[hold.i];
    Man *a = &man[hold.a], *v = &man[hold.v];
    hold.on = 0;
    settle(a, d->a.p1, d->a.yaw1, hold.x, hold.z, hold.yaw);
    settle(v, d->v.p1, d->v.yaw1, hold.x, hold.z, hold.yaw);
    if (d->aend == 1) down(a, 1, 14); else idle(a);
    if (d->vend == 0) idle(v);
    else if (d->vend == 3) groggy(v, 90 + v->hurt / 6);
    else if (d->vend == 4) { v->st = ST_RUN; v->flags = F_WHIPPED; v->wait = 220; set_anim(v, A_RUN, 6); }
    else down(v, d->vend, hold.i == P_KICKOUT ? 40 : hold.i == style[a->id].fin ? 260 + v->hurt / 4 : down_time(v));
}

static void let_go(int an) {   /* a hold on the mat is broken */
    Man *a = &man[hold.a], *v = &man[hold.v];
    int face = pairs[hold.i].vend;
    if (an == P_KICKOUT) { start_pair(P_KICKOUT, a, v, 6); return; }
    hold.on = 0;
    settle(a, pairs[hold.i].a.p1, pairs[hold.i].a.yaw1, hold.x, hold.z, hold.yaw);
    settle(v, pairs[hold.i].v.p1, pairs[hold.i].v.yaw1, hold.x, hold.z, hold.yaw);
    idle(a);
    a->blend = 16;
    down(v, face == 2 ? 2 : 1, 50);
    v->blend = 14;
}

/* ------------------------------------------------------------------ blows */
static void swing(Man *m, int an) { act(m, an, 4); }

static void land_blow(Man *m, int kind, int ground) {
    static const int16_t dmg[4] = {12, 26, 20, 38};
    Man *o = other(m);
    int d = dist_to(m, o), off = iabs(turn(head_to(m, o) - m->yaw)), lying = o->st == ST_DOWN;
    int hx = o->pose.p[0], hz = o->pose.p[2], behind;
    if (m->flags & F_HITDONE) return;
    if (ground) {
        if (!lying || d > 900) return;
        snd_play(kind == 2 ? S_THUD : S_STOMP, 0x3800, 4096 + rnd(300));
        hurt(o, m->flags & F_SHOW ? 110 : kind == 2 ? 44 : kind == 1 ? 32 : 16);
        o->wait = clamp(o->wait + (kind ? 24 : 6), 0, 200 + o->hurt / 4);
        set_anim(o, o->face == 2 ? A_GHIT_F : A_GHIT_B, 2);
        sparkle(hx, 160, hz, PAL_SPARK);
        shake = m->flags & F_SHOW ? 16 : kind * 4;
        if (m->flags & F_SHOW) { snd_play(S_POP, 0x3FFF, 4096); say("THE ENCORE ELBOW", 110); o->wait += 130; m->flags &= ~F_SHOW; excite = 100; }
        return;
    }
    if (lying || o->st == ST_PAIR || o->st == ST_OVER || d > (kind == 3 ? 900 : NEARBY + 60) || off > 600) return;
    if (o->st == ST_ANIM && (o->an == A_UP_B || o->an == A_UP_F) && o->t < 24) return;
    m->flags |= F_HITDONE;
    if (o->st == ST_ANIM && o->an == A_BLOCK && o->t < 24) {
        snd_play(S_STOMP, 0x2800, 6000);
        sparkle((m->x + o->x) / 2, 1330, (m->z + o->z) / 2, PAL_BLUELAMP);
        heat(o, 60);
        if (o->t < 11) { act(m, A_HIT_HI, 3); m->yaw = head_to(m, o); idle(o); o->lock = 0; tell("BLOCKED!", 40); }   /* well timed: he is open */
        return;
    }
    snd_play(S_SMACK, kind ? 0x3FFF : 0x3000, (kind == 2 ? 3000 : 3900) + rnd(500));
    hurt(o, dmg[kind]);
    sparkle(hx + (m->x - hx) / 3, kind == 2 ? 1000 : 1560, hz + (m->z - hz) / 3, PAL_SPARK);
    shake = kind * 2;
    behind = iabs(turn(head_to(o, m) - o->yaw)) > 1300;
    if (!behind) o->yaw = head_to(o, m);
    o->combo = o->comboat ? o->combo + (kind ? 2 : 1) : (kind ? 2 : 1);
    o->comboat = 80;
    if (kind == 3 || o->combo >= 7 || (o->st == ST_RUN && kind)) {
        o->combo = 0;
        excite = clamp(excite + 20, 0, 100);
        snd_play(S_OOH, 0x2C00, 4096);
        act(o, behind ? A_FALL_F : kind == 3 && m->an == A_LARIAT ? A_FLIP_B : A_FALL_B, 3);
    } else if ((o->combo >= 4 && kind) || (o->st == ST_GROGGY && kind == 0)) {
        int t = o->st == ST_GROGGY ? o->wait : 70 + o->hurt / 8;
        groggy(o, t < 30 ? 30 : t);
    } else
        act(o, kind == 2 ? A_HIT_LO : A_HIT_HI, 3);
}

static int side_of(int x, int z) { return iabs(z) > iabs(x) ? (z > 0 ? 0 : 2) : (x > 0 ? 1 : 3); }

static void push_rope(int x, int z, int by) {
    int s = side_of(x, z);
    bulge[s][1] = s == 0 ? -x : s == 1 ? z : s == 2 ? x : -z;
    bulge_v[s] = by;
}

static void event(const Event *e, Man *m, int paired) {
    Man *v = paired ? &man[hold.v] : m;
    int x = v->pose.p[0], z = v->pose.p[2];
    switch (e->kind) {
    case EV_HIT: land_blow(m, e->arg, 0); break;
    case EV_GHIT: land_blow(m, e->arg, 1); if (e->arg == 2) { snd_play(S_THUD, 0x3000, 4300); shake = 8; } break;
    case EV_STRIKE:
        if (!e->arg) { snd_play(S_WHOOSH, 0x3000, 4096); break; }
        snd_play(S_SMACK, 0x3C00, 3700 + rnd(600));
        sparkle(x + rnd(80) - 40, hold.i == P_PRESS ? 300 : hold.i == P_FIN_B ? 950 : 1300, z + rnd(80) - 40, PAL_SPARK);
        hurt(v, e->arg);
        break;
    case EV_SLAM:
        snd_play(S_THUD, 0x3FFF, 4096 - e->arg * 4);
        if (e->arg >= 80) snd_play(e->arg >= 150 ? S_POP : S_OOH, 0x3400, 4096);
        sparkle(x, 200, z, PAL_SPARK);
        shake = 8 + e->arg / 8;
        hurt(v, e->arg);
        break;
    case EV_THUD: snd_play(S_THUD, e->arg ? 0x3400 : 0x2400, 4400); shake = 4 + e->arg * 3; break;
    case EV_SLAP: snd_play(e->arg == 2 ? S_STOMP : S_SMACK, 0x3000, 4096); break;
    case EV_WHOOSH: snd_play(S_WHOOSH, 0x2400, 4096); break;
    case EV_ROPE: snd_play(S_ROPE, 0x3400, 3800 + rnd(500)); break;
    case EV_POP: snd_play(S_POP, e->arg ? 0x3000 : 0x1C00, 4096); excite = clamp(excite + 25, 0, 100); if (m->id < 2) heat(m, e->arg ? 110 : 30); break;
    }
}

/* ------------------------------------------------------------------ one wrestler's step */
static void free_man(Man *m) {
    Man *o = other(m);
    const Style *s = &style[m->id];
    Input *in = &m->in;
    int d = dist_to(m, o), to = head_to(m, o), front = iabs(turn(to - m->yaw)) < 900, near_ = d < NEARBY + 120;
    int lying = o->st == ST_DOWN || (o->st == ST_ANIM && (o->an == A_FALL_B || o->an == A_FALL_F || o->an == A_FLIP_B));
    int open_ = o->st == ST_IDLE || o->st == ST_GROGGY || o->st == ST_ANIM || o->st == ST_RUN;
    int want, back_;

    if (in->press & B_BLOCK && !m->lock) { m->yaw = to; act(m, A_BLOCK, 3); m->lock = 34; return; }
    if (lying && d < 1000) {
        if (in->tap & B_GRAPPLE && o->st == ST_DOWN) { start_pair(P_PIN, m, o, 14); hold.esc = 0; count = 0; count_t = 0; ref_task = 1; return; }
        if (in->hold & B_GRAPPLE && o->st == ST_DOWN) { start_pair(s->sub, m, o, 18); return; }
        if (in->tap & B_STRIKE) { m->yaw = to; act(m, s->ground, 6); return; }
        if (in->hold & B_STRIKE) { m->yaw = to; act(m, s->drop, 6); return; }
        if (in->press & B_TAUNT && m->id == 1 && (m->heat > 350 || m->special) && o->st == ST_DOWN) {   /* the long way round to an elbow */
            m->yaw = to; act(m, A_SHOWTIME, 8); m->flags = F_SHOW; o->wait += 230; return;
        }
        if (in->press & B_RUN && o->st == ST_DOWN && in->mv < 0) {   /* up you get */
            act(o, o->face == 2 ? A_UP_F : A_UP_B, 8); o->flags = F_WHIPPED; act(m, A_REACH, 6); m->yaw = to; return;
        }
    } else {
        if (in->press & B_TAUNT) {
            if (m->special && near_ && front && open_ && (o->st == ST_GROGGY || m->id == 0)) { m->yaw = to; finisher(m, o); return; }
            act(m, s->taunt[rnd(2)], 8);
            return;
        }
        if (in->press & B_GRAPPLE) {
            if (o->st == ST_RUN && d < 1700 && front) {   /* he is running in */
                m->yaw = to;
                start_pair(in->mv >= 0 ? s->in_run2 : s->in_run, m, o, 6);
                return;
            }
            m->yaw = to; act(m, A_REACH, 4); return;
        }
        if (in->tap & B_STRIKE) {
            if (near_ && m->comboat == 0) m->combo = 0;
            m->yaw = to;
            if (in->ud > 0) swing(m, s->gut);
            else { m->lock = (m->lock & ~0xFF00) | ((((m->lock >> 8) + 1) % 3) << 8); swing(m, s->light[(m->lock >> 8) % 3]); }
            return;
        }
        if (in->hold & B_STRIKE) { m->yaw = to; swing(m, in->ud > 0 ? s->gut : s->heavy); return; }
    }
    if (in->press & B_RUN) {
        m->st = ST_RUN; m->flags = 0; m->wait = 260;
        if (in->mv >= 0) m->yaw = in->mv; else m->yaw = to;
        set_anim(m, A_RUN, 6);
        return;
    }
    if (in->mv >= 0) {
        int sp = m->model == 2 ? 26 : 22, c;
        want = d < 1900 && !lying ? to : in->mv;
        turn_to(&m->yaw, want, 140);
        c = turn(in->mv - m->yaw);
        back_ = iabs(c) > 1200;
        if (back_) sp = 15;
        m->x = clamp(m->x + (isin(in->mv) * sp >> 12), -EDGE, EDGE);
        m->z = clamp(m->z + (icos(in->mv) * sp >> 12), -EDGE, EDGE);
        want = back_ ? A_BACK : A_WALK;
        if (m->an != want) set_anim(m, want, 8);
    } else {
        if (!lying || d > 700) turn_to(&m->yaw, to, 90);
        if (m->an != s->idle) set_anim(m, s->idle, 10);
    }
}

static void run_man(Man *m) {
    Man *o = other(m);
    const Style *s = &style[m->id];
    Input *in = &m->in;
    int d = dist_to(m, o), to = head_to(m, o), front = iabs(turn(to - m->yaw)) < 420, i;
    int sp = 52;
    if (!(m->flags & (F_WHIPPED | F_SHOW)) && in->mv >= 0) turn_to(&m->yaw, in->mv, 40);
    if (m->flags & F_BOUNCED && front) turn_to(&m->yaw, to, 30);
    m->x += isin(m->yaw) * sp >> 12;
    m->z += icos(m->yaw) * sp >> 12;
    if (iabs(m->x) > EDGE || iabs(m->z) > EDGE) {   /* into the ropes and off them */
        m->x = clamp(m->x, -EDGE, EDGE); m->z = clamp(m->z, -EDGE, EDGE);
        i = side_of(m->x, m->z);
        push_rope(m->x, m->z, 90);
        /* come back the other way; one sent there comes back at whoever sent him */
        m->yaw = (m->flags & (F_WHIPPED | F_SHOW) || iabs(turn(to - (i == 0 ? 2048 : i == 1 ? 3072 : i == 2 ? 0 : 1024))) < 700) ? to
                 : i & 1 ? (4096 - m->yaw) & 4095 : (2048 - m->yaw) & 4095;
        m->st = ST_ANIM;
        m->flags = (m->flags & (F_WHIPPED | F_SHOW)) | F_BOUNCED;
        set_anim(m, A_ROPES, 5);
        return;
    }
    if (m->flags & F_SHOW) {
        if (m->flags & F_BOUNCED && d < 620) {
            if (o->st == ST_DOWN) { act(m, A_ELBOWDROP, 5); m->flags = F_SHOW; m->yaw = to; } else idle(m);
        }
        return;
    }
    if (d < 1300 && front && (in->press & B_STRIKE || in->tap & B_STRIKE)) { m->yaw = to; act(m, s->runs, 4); m->flags = 0; return; }
    if (d < 1300 && front && in->press & B_GRAPPLE && (o->st == ST_IDLE || o->st == ST_GROGGY || o->st == ST_ANIM)) {
        m->yaw = to;
        if (m->id == 0) { if (d < 900) start_pair(P_PRESS, m, o, 6); }
        else act(m, s->runs2, 4);
        return;
    }
    if (--m->wait <= 0 || (m->flags & F_BOUNCED && m->flags & F_WHIPPED && d < 560 && front) ||
        (!(m->flags & F_WHIPPED) && in->press & B_RUN && m->t > 12))
        idle(m);
}

static void do_hold(void) {
    Man *a = &man[hold.a], *v = &man[hold.v];
    const PairDef *d = &pairs[hold.i];
    const Style *s = &style[a->id];
    int i, power = v->in.mash;

    if (hold.slide) {
        int k = hold.dx / hold.slide, l = hold.dz / hold.slide;
        hold.x += k; hold.dx -= k; hold.z += l; hold.dz -= l; hold.slide--;
    }
    hold.t++;
    while (hold.ev < d->nev && events[d->ev + hold.ev].t <= hold.t) event(&events[d->ev + hold.ev++], a, 1);
    switch (hold.i) {
    case P_HOLD:
        hold.esc += power;
        if (v->in.press & B_REVERSE && !v->lock) {
            v->lock = 26;
            if (hold.t < 24 || rnd(100) < 40) { tell("REVERSAL!", 50); heat(v, 80); snd_play(S_WHOOSH, 0x3000, 4096); start_pair(P_HOLD, v, a, 12); return; }
        }
        if (hold.t < 14) return;
        i = -1;
        if (a->in.press & B_TAUNT) { if (a->special) { finisher(a, v); return; } }
        else if (a->in.press & B_RUN) i = P_WHIP;
        else if (a->in.press & B_GRAPPLE) i = a->in.ud < 0 ? s->g_up : a->in.ud > 0 ? s->g_down : a->in.lr ? s->g_side : s->g_mid;
        else if (a->in.press & B_STRIKE) i = a->in.ud || a->in.lr ? s->k_dir : s->k_mid;
        if (i >= 0) { start_pair(i, a, v, 7); return; }
        if (hold.esc > 12 + v->hurt / 60 || hold.t > 200) { start_pair(P_SHOVE, a, v, 7); heat(v, 40); }
        return;
    case P_PIN:
        hold.esc += power * 100;
        if (count < 3 && hold.esc > 400 + v->hurt * 9 / 4 + (v->hurt > 750 ? (v->hurt - 750) * 5 : 0) && (count || hold.t > 26)) {
            if (count == 2) { tell("SO CLOSE!", 60); snd_play(S_POP, 0x3FFF, 4096); excite = 100; heat(v, 160); } else snd_play(S_OOH, 0x2800, 4096);
            ref_task = 3; count = 0;
            let_go(P_KICKOUT);
        }
        return;
    case P_CHINLOCK: case P_LEGLOCK:
        if (hold.t > 44) {
            hold.esc += power * 100;
            if (hold.t % 20 == 0) { hurt(v, 9); if (rnd(3) == 0) snd_play(S_OOH, 0x1800, 4096); }
            if (iabs(v->pose.p[0]) > 2350 || iabs(v->pose.p[2]) > 2350) { if (hold.t > 110) { tell("ROPE BREAK", 60); let_go(0); return; } }
            if (v->hurt >= 960 && hold.t > 200 && hold.esc < 1500) { winner = a->id; how = 1; phase = PH_END; phase_t = 0; let_go(0); return; }
            if (hold.esc > 900 + v->hurt * 2 || hold.t > 420) { tell("BROKEN!", 40); let_go(0); }
        }
        return;
    }
    /* a throw can be stopped before the feet leave the mat */
    if (v->in.press & B_REVERSE && !v->lock && hold.i != P_SHOVE && hold.i != P_KICKOUT && hold.i != P_WHIP) {
        v->lock = 30;
        if (hold.t >= 3 && hold.t <= 15) {
            tell("REVERSAL!", 50); heat(v, 130); snd_play(S_WHOOSH, 0x3000, 4096);
            title_t = 0;
            if (rnd(2)) start_pair(P_HOLD, v, a, 12); else start_pair(P_SHOVE, a, v, 8);
            return;
        }
    }
    if (hold.t >= d->a.end) end_pair();
}

static void step_man(Man *m) {
    Man *o = other(m);
    const Single *s;
    int i = m->id;
    if (m->lock & 0xFF) m->lock--;
    if (m->comboat) m->comboat--;
    if (m->special && !--m->special) m->heat = 300;
    if (m->hurt && phase == PH_FIGHT && clock_t % 50 == i) m->hurt--;   /* he gets his breath back, slowly */
    if (m->st == ST_PAIR) return;
    m->t++;
    s = &singles[m->an];
    while (m->ev < s->nev && events[s->ev + m->ev].t <= m->t) event(&events[s->ev + m->ev++], m, 0);
    if (m->st == ST_PAIR || (m->st == ST_ANIM && m->an != s - singles)) return;
    s = &singles[m->an];
    switch (m->st) {
    case ST_IDLE: if (phase == PH_FIGHT) free_man(m); break;
    case ST_RUN: run_man(m); break;
    case ST_GROGGY:
        m->wait -= 1 + m->in.mash * 4;
        if (m->wait <= 0) idle(m);
        break;
    case ST_DOWN:
        if (s->t.loop == 0 && m->t >= s->t.end) set_anim(m, m->face == 2 ? A_LIE_F : A_LIE_B, 6);
        if (phase == PH_END && i != winner) break;
        m->wait -= 1 + m->in.mash * 5;
        if (m->wait <= 0) act(m, m->face == 2 ? A_UP_F : A_UP_B, 8);
        break;
    case ST_ANIM:
        if ((m->an == A_JAB || m->an == A_HOOK || m->an == A_CHOP || m->an == A_ELBOW || m->an == A_GUTKICK) && m->t < 14 && o->st != ST_DOWN) {
            int d = dist_to(m, o);   /* a step in, to where the blow is right */
            if (d > STAND && d < 1150) { m->x += isin(m->yaw) * 20 >> 12; m->z += icos(m->yaw) * 20 >> 12; }
        }
        if ((m->an == A_LARIAT || m->an == A_BIGBOOT) && m->t < (m->an == A_LARIAT ? 24 : 12) && dist_to(m, o) > (m->an == A_LARIAT ? 200 : STAND)) {
            m->x = clamp(m->x + (isin(m->yaw) * 46 >> 12), -EDGE, EDGE); m->z = clamp(m->z + (icos(m->yaw) * 46 >> 12), -EDGE, EDGE);
        }
        if ((m->an == A_STOMP || m->an == A_FISTDROP || m->an == A_ELBOWDROP) && m->t < 14) {
            int d = dist_to(m, o), want = m->an == A_STOMP ? 170 : 300;
            if (iabs(d - want) > 24) { int k = d > want ? 28 : -28; m->x += isin(m->yaw) * k >> 12; m->z += icos(m->yaw) * k >> 12; }
        }
        if (m->an == A_REACH && m->t >= 5 && m->t <= 13) {
            int d = dist_to(m, o);
            if (d > STAND + 40 && d < 1300) { m->x += isin(m->yaw) * 34 >> 12; m->z += icos(m->yaw) * 34 >> 12; }
            if (d < NEARBY && (o->st == ST_IDLE || o->st == ST_GROGGY || (o->st == ST_ANIM && o->an != A_FALL_B && o->an != A_FALL_F && o->an != A_FLIP_B && o->an != A_UP_B && o->an != A_UP_F))) {
                if (o->st == ST_ANIM && o->an == A_REACH && rnd(2)) { start_pair(P_HOLD, o, m, 12); }
                else if (iabs(turn(head_to(o, m) - o->yaw)) > 1350) start_pair(style[i].behind, m, o, 9);
                else start_pair(P_HOLD, m, o, 12);
                snd_play(S_SMACK, 0x1C00, 3000);
                break;
            }
        }
        if (m->t >= s->t.end && !s->t.loop) {
            int an = m->an, fl = m->flags;
            settle(m, s->t.p1, s->t.yaw1, m->x, m->z, m->yaw);
            if (an == A_FALL_B || an == A_FLIP_B) down(m, 1, down_time(m));
            else if (an == A_FALL_F) down(m, 2, down_time(m));
            else if (an == A_ROPES) { m->st = ST_RUN; m->wait = 120; m->flags = fl | F_BOUNCED; set_anim(m, A_RUN, 4); }
            else if (an == A_SHOWTIME && o->st == ST_DOWN) {
                m->st = ST_RUN; m->flags = F_SHOW; m->wait = 300; m->yaw = (m->yaw + 2048) & 4095; set_anim(m, A_RUN, 10);
            }
            else if ((an == A_UP_B || an == A_UP_F) && ((fl & F_WHIPPED) || m->hurt > 350 + rnd(500))) groggy(m, 70 + m->hurt / 10);
            else idle(m);
            m->blend = 6;
        }
        break;
    }
}

/* ------------------------------------------------------------------ the referee */
static void step_ref(void) {
    Man *r = &man[2];
    int tx, tz, d, face, sp = 24, near_ = 0;
    r->t++;
    if (hold.on && hold.i == P_PIN && ref_task >= 1 && ref_task <= 2) {
        /* down beside their shoulders, on the side the other man is not */
        int c = icos(hold.yaw), s = isin(hold.yaw), px = 620, pz = -330;
        tx = hold.x + ((px * c + pz * s) >> 12); tz = hold.z + ((pz * c - px * s) >> 12);
        tx = clamp(tx, -EDGE, EDGE); tz = clamp(tz, -EDGE, EDGE);
        face = (hold.yaw + 3072) & 4095;
        near_ = 1; sp = 46;
    } else {
        int mx = (man[0].pose.p[0] + man[1].pose.p[0]) / 2, mz = (man[0].pose.p[2] + man[1].pose.p[2]) / 2;
        int a = (cyaw + 300) & 4095;   /* the far side from the camera */
        tx = clamp(mx + (isin(a) * 1750 >> 12), -2300, 2300); tz = clamp(mz + (icos(a) * 1750 >> 12), -2300, 2300);
        if (phase == PH_INTRO) { tx = 0; tz = -2300; }
        face = iatan2(mx - r->x, mz - r->z);
        if (ref_task == 2) { ref_task = 3; }
    }
    if (r->st == ST_ANIM) {
        const Single *s = &singles[r->an];
        while (r->ev < s->nev && events[s->ev + r->ev].t <= r->t) {
            event(&events[s->ev + r->ev++], r, 0);
            if (r->an == A_REF_SLAP && hold.on && hold.i == P_PIN) {
                count++; count_t = 50; shake = 3;
                snd_play(S_OOH, 0x1400 + count * 0x800, 4096 + count * 200);
                if (count == 3) { winner = hold.a; how = 0; phase = PH_END; phase_t = 0; let_go(0); man[1 - winner].wait = 9999; }
            }
        }
        if (r->t >= s->t.end) {
            if (r->an == A_REF_DOWN || r->an == A_REF_SLAP) {
                if (hold.on && hold.i == P_PIN && phase == PH_FIGHT) set_anim(r, A_REF_SLAP, 3);
                else set_anim(r, A_REF_UP, 5);
            } else if (r->an == A_REF_UP) {
                if (phase == PH_END) set_anim(r, A_REF_BELL, 6);
                else if (ref_task == 3) { set_anim(r, A_REF_NO, 6); }
                else idle(r);
                ref_task = 0;
            } else idle(r);
        }
        return;
    }
    d = isq((tx - r->x) * (tx - r->x) + (tz - r->z) * (tz - r->z));
    if (near_ && d < 60) {
        r->x = tx; r->z = tz; r->yaw = face; r->st = ST_ANIM; ref_task = 2;
        set_anim(r, A_REF_DOWN, 8);
        return;
    }
    if (d > (near_ ? 50 : r->an == A_REF_IDLE ? 700 : 120)) {
        int h = iatan2(tx - r->x, tz - r->z);
        turn_to(&r->yaw, h, 200);
        if (sp > d) sp = d;
        r->x += isin(h) * sp >> 12; r->z += icos(h) * sp >> 12;
        if (r->an != (near_ ? A_RUN : A_WALK)) set_anim(r, near_ ? A_RUN : A_WALK, 8);
    } else {
        turn_to(&r->yaw, face, 80);
        if (r->an != A_REF_IDLE) set_anim(r, A_REF_IDLE, 10);
    }
}

/* ------------------------------------------------------------------ the whole */
void match_start(void) {
    int i;
    for (i = 0; i < 3; i++) {
        Man *m = &man[i];
        int k;
        char *b = (char *)m;
        for (k = 0; k < (int)sizeof(*m); k++) b[k] = 0;
        m->id = i; m->model = i; m->in.mv = -1;
    }
    man[0].x = -1300; man[0].yaw = 1024;
    man[1].x = 1300; man[1].yaw = 3072;
    man[2].z = -2000;
    for (i = 0; i < 3; i++) { idle(&man[i]); man[i].blend = 0; pose_man(&man[i], 1); }
    hold.on = 0; count = 0; ref_task = 0; clock_t = 0; winner = -1; title_t = note_t = 0;
    phase = PH_INTRO; phase_t = 0; excite = 60;
    cyaw = 2048; cx = cz = 0; cd = 5600;
}

void match_step(void) {
    int i, d;
    Man *a = &man[0], *b = &man[1];
    phase_t++;
    if (title_t) title_t--;
    if (note_t) note_t--;
    if (count_t) count_t--;
    if (shake) shake--;
    if (excite > 30 && phase_t % 12 == 0) excite--;
    snd_crowd(0x700 + excite * 60);
    for (i = 0; i < 6; i++) if (spark[i].t) spark[i].t--;
    for (i = 0; i < 4; i++) { bulge_v[i] -= (bulge[i][0] * 5 >> 5) + (bulge_v[i] >> 4); bulge[i][0] += bulge_v[i]; if (iabs(bulge_v[i]) < 3 && iabs(bulge[i][0]) < 7) bulge[i][0] = bulge_v[i] = 0; }

    if (phase == PH_INTRO) {
        if (phase_t == 40) act(a, A_TAUNT_B1, 8);
        if (phase_t == 170) act(b, A_TAUNT_S1, 8);
        if (phase_t == 300) { snd_play(S_BELL, 0x3FFF, 4096); man[2].st = ST_ANIM; set_anim(&man[2], A_REF_BELL, 6); }
        if (phase_t == 318) snd_play(S_BELL, 0x3FFF, 4096);
        if (phase_t == 336) { snd_play(S_BELL, 0x3FFF, 4096); snd_play(S_POP, 0x3000, 4096); }
        if (phase_t >= 340 || (phase_t > 20 && (a->in.press | b->in.press) && phase_t < 296)) {
            if (phase_t < 340) { phase_t = 296; idle(a); idle(b); } else { phase = PH_FIGHT; a->heat = b->heat = 200; }
        }
    } else if (phase == PH_FIGHT) clock_t++;
    else {
        if (phase_t == 1) { snd_play(S_BELL, 0x3FFF, 4096); snd_play(S_POP, 0x3FFF, 4096); excite = 100; }
        if (phase_t == 22 || phase_t == 44) snd_play(S_BELL, 0x3FFF, 4096);
        if (phase_t == 300) snd_play(S_POP, 0x3000, 3900);
        if (phase_t > 40 && man[winner].st == ST_IDLE) { act(&man[winner], style[winner].win, 14); man[winner].st = ST_OVER; }
    }
    if (hold.on) do_hold();
    step_man(a);
    step_man(b);
    if (man[0].st == ST_OVER || man[1].st == ST_OVER) { Man *w = &man[winner]; if (w->t >= singles[w->an].t.end) w->t = 24; else if (w->t < 0) w->t = 0; }
    step_ref();
    /* two bodies, two places */
    d = dist_to(a, b);
    if (a->st != ST_PAIR && a->st != ST_DOWN && b->st != ST_DOWN && d < 540 && phase != PH_END && a->an != A_LARIAT && b->an != A_LARIAT) {
        int h = head_to(a, b), k = (540 - d) / 4 + 1;
        a->x = clamp(a->x - (isin(h) * k >> 12), -EDGE, EDGE); a->z = clamp(a->z - (icos(h) * k >> 12), -EDGE, EDGE);
        b->x = clamp(b->x + (isin(h) * k >> 12), -EDGE, EDGE); b->z = clamp(b->z + (icos(h) * k >> 12), -EDGE, EDGE);
    }
}

static void camera(int dt) {
    const int32_t *a = man[0].pose.p, *b = man[1].pose.p;
    int mx = (a[0] + b[0]) / 2, mz = (a[2] + b[2]) / 2, dx = b[0] - a[0], dz = b[2] - a[2], sep = isq(dx * dx + dz * dz);
    int want_d = 3750 + sep * 3 / 4, want_y = 880, line = iatan2(dx, dz), off, high = (a[1] > b[1] ? a[1] : b[1]), e, sh, y, h = 262;
    int big = hold.on && (hold.i == P_FIN_B || hold.i == P_FIN_S), k = dt * 4096 / (dt + 14);
    if (hold.on && hold.i != P_WHIP) want_d = (big ? 3300 : 3650) + (high > 1150 ? 700 : 0);
    if (high < 420) want_y = 560;
    if (high > 1150) want_y = 1180;   /* room for a man held overhead */
    if (phase == PH_INTRO && phase_t < 296) {
        const Man *m = phase_t < 165 ? &man[0] : &man[1];
        mx = m->x; mz = m->z; want_d = 3300; want_y = 1050; sep = 0;
        turn_to(&cyaw, m->yaw + 2048 + (phase_t < 165 ? 330 : -330), dt * 22);
    } else if (phase == PH_END && phase_t > 40) {
        mx = man[winner].pose.p[0]; mz = man[winner].pose.p[2]; want_d = 3600; want_y = 950;
        turn_to(&cyaw, man[winner].yaw + 2048 + 200, dt * 14);
    } else {
        if (phase == PH_INTRO && phase_t < 304) { cyaw = 2048; cx = mx; cz = mz; cd = want_d; }   /* a cut to the ring */
        /* stay side on: turn when they come to stand one behind the other */
        off = turn(line + 1024 - cyaw);
        if (off > 1024) off -= 2048;
        if (off < -1024) off += 2048;
        e = big ? 100 : hold.on ? 420 : sep < 900 ? 560 : 440;
        if (sep > 300 && iabs(off) > e) turn_to(&cyaw, cyaw + (off > 0 ? off - e : off + e), dt * (iabs(off) - e > 260 ? 10 : 4));
        if (big) cyaw = (cyaw + dt * 3) & 4095;
    }
    cx += (mx - cx) * k >> 12; cz += (mz - cz) * k >> 12; cd += (want_d - cd) * k >> 13; cy += (want_y - cy) * k >> 13;
    ch = h;
    sh = shake ? (shake * 5 * (phase_t & 2 ? 1 : -1)) : 0;
    y = 1750 + cd / 14;
    gfx_camera(cx - (isin(cyaw) * cd >> 12), y + sh, cz - (icos(cyaw) * cd >> 12), cx, cy + sh, cz, ch * 1);
}

int match_heading(void) { return cyaw; }

static void num2(char *s, int v) { s[0] = '0' + v / 10 % 10; s[1] = '0' + v % 10; }

static void hud(void) {
    static const uint32_t good = 0x30C040, mid = 0x20B0D0, bad = 0x2030D0;
    int i;
    char s[8];
#ifdef STATS
    {
        char q[16];
        num2(q, gfx_cpu / 100); num2(q + 2, gfx_cpu); q[4] = ' '; num2(q + 5, gfx_gpu / 100); num2(q + 7, gfx_gpu); q[9] = 0;
        gfx_text(-160, 120, q, PAL_RED);
    }
#endif
    if (count_t && count) gfx_big(160, 96, count - 1, 60 + (count_t > 40 ? (count_t - 40) * 7 : 0), count == 3 ? PAL_RED : PAL_GOLD);
    if (note_t) gfx_text(-160, 56, note, PAL_GOLD);
    if (phase == PH_END && phase_t > 70) {
        gfx_text(-160, 180, NAME[winner], PAL_GOLD);
        gfx_text(-160, 196, how ? "WINS BY SUBMISSION" : "WINS BY PINFALL", PAL_WHITE);
        if (phase_t > 200 && phase_t / 24 % 2) gfx_text(-160, 214, "START: REMATCH", PAL_BLUE);
        gfx_bar(60, 176, 200, 38, 0x401808, 0x401808, 1);
        return;
    }
    if (phase == PH_INTRO && phase_t < 296) {
        gfx_text(-160, 190, NAME[phase_t >= 165], phase_t < 165 ? PAL_GOLD : PAL_BLUE);
        gfx_text(-160, 206, phase_t < 165 ? "THE WRECKING CREW, BUTTE MT" : "THE REGENT, BATH ENGLAND", PAL_WHITE);
        gfx_bar(40, 186, 240, 38, 0x401808, 0x401808, 1);
        return;
    }
    if (title_t) { gfx_text(-160, 206, title, PAL_WHITE); gfx_bar(50, 205, 220, 18, 0x602008, 0x602008, 1); }
    for (i = 0; i < 2; i++) {
        const Man *m = &man[i];
        int x = i ? 200 : 16, w = (1000 - m->hurt) * 100 / 1000, h = m->special ? 100 : m->heat / 10;
        uint32_t c = m->hurt < 450 ? good : m->hurt < 750 ? mid : bad;
        gfx_text(x - 1, 9, NAME[i], (you == i || (you < 2 && pad2)) ? PAL_GOLD : PAL_WHITE);
        gfx_bar(i ? x + 102 - w : x + 2, 26, w, 5, c, c, 0);
        c = m->special && phase_t & 8 ? 0x60F0FF : 0x1090F0;
        gfx_bar(i ? x + 102 - h : x + 2, 33, h, 3, c, c, 0);
        gfx_bar(x, 24, 104, 14, 0x181010, 0x181010, 0);
        if (m->special) gfx_text(x + 26, 38, "SPECIAL!", phase_t & 8 ? PAL_GOLD : PAL_RED);
    }
    i = clock_t / 60;
    s[0] = '0' + i / 60 % 10; s[1] = ':'; num2(s + 2, i % 60); s[4] = 0;
    gfx_text(-160, 22, s, PAL_WHITE);
}

void match_draw(int dt) {
    int i, fl = 0;
    for (i = 0; i < 3; i++) pose_man(&man[i], dt);
    camera(dt);
    hud();
    for (i = 0; i < 6; i++) if (spark[i].t) gfx_spark(spark[i].x, spark[i].y, spark[i].z, 90 + (9 - spark[i].t) * 34, spark[i].pal);
    for (i = 0; i < 3; i++) gfx_body(man[i].model, &man[i].pose);
    if (rnd(130) < excite) {   /* cameras going off in the seats */
        int a = -5000 + rnd(10000), y = 100 + rnd(2300), d = 6600 + rnd(2000);
        i = rnd(4);
        gfx_spark(i == 0 ? a : i == 1 ? d : i == 2 ? a : -d, y, i == 0 ? d : i == 1 ? a : i == 2 ? -d : a, 150 + rnd(260), PAL_LAMP);
        fl = excite > 90 && !rnd(6);
    }
    gfx_ring(phase_t / (excite > 70 ? 10 : 22), (const int (*)[2])bulge, fl);
}
