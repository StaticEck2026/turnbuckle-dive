/* The match: two wrestlers, the referee, the holds between them, the count and the camera. */
#pragma once
#include "data.h"

enum { ST_IDLE, ST_ANIM, ST_RUN, ST_PAIR, ST_DOWN, ST_GROGGY, ST_OVER };
enum { B_STRIKE = 1, B_GRAPPLE = 2, B_RUN = 4, B_TAUNT = 8, B_BLOCK = 16, B_REVERSE = 32 };

typedef struct {
    int mv;                 /* where to go: a heading, or -1 */
    int ud, lr;             /* the pad's cross as it is */
    int press, tap, hold;   /* just pressed; pressed and let go at once; held for a moment */
    int mash;               /* buttons pressed in this step */
} Input;

typedef struct {
    int id, model;
    int x, z, yaw;          /* metres * 1024; 0 faces +z */
    int st, an, t, ev;      /* what it does, which animation, for how long, which of its events comes next */
    int flags;
    int wait;               /* how long it stays down or groggy */
    int face;               /* lying: 1 on the back, 2 on the front */
    int hurt;               /* 0 fresh .. 1000 spent */
    int heat, special;      /* momentum to 1000; the time left when it is full */
    int combo, comboat, lock, legs;
    int blend;
    Pose pose;
    Input in;
} Man;

#define F_WHIPPED 1
#define F_BOUNCED 2
#define F_SHOW 4
#define F_HITDONE 8

typedef struct { int on, i, a, v, t, ev, x, z, yaw, dx, dz, slide, esc; } Hold;

extern Man man[3];
extern Hold hold;
extern int phase, phase_t, count, clock_t, winner, how, you, pad2;
enum { PH_INTRO, PH_FIGHT, PH_END };

void match_start(void);
void match_step(void);                  /* a sixtieth of a second */
void match_draw(int dt);
int match_heading(void);                /* the way the camera looks */
void ai_think(Man *m, Man *o);
int rnd(int n);
int dist_to(const Man *a, const Man *b);
int head_to(const Man *a, const Man *b);
int turn(int a);                        /* an angle as -2048..2047 */
