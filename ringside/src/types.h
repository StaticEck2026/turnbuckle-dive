/* The baked data's shapes (tools/bake.py). Lengths are 1024 to the metre, angles 4096 to the turn, fractions 4096 to one. */
#pragma once
#include <stdint.h>
#include <psxgte.h>

typedef struct { uint16_t i[4]; uint16_t uv[4]; } Quad;             /* i: vertex number * 4; strip order */
typedef struct { uint16_t i[3], up; int16_t n[3], pad; uint32_t rgb; } Tri;   /* flat; i as above; up: steps nearer in the drawing order */
/* a model is textured quads (q, with a normal to each vertex) or flat triangles (t, those of bone b from tfirst[b]) */
typedef struct { const SVECTOR *v, *n; const Quad *q; const Tri *t; int nq; int16_t first[14], tfirst[14]; } Model;
typedef struct { int parent; int16_t off[3]; } Bone;
typedef struct { uint32_t at; uint16_t end; uint8_t loop; uint8_t from; int16_t p0[2]; int16_t yaw0; int16_t p1[2]; int16_t yaw1; } Track;
typedef struct { Track t; uint16_t ev, nev; } Single;
typedef struct { Track a, v; uint16_t ev, nev; uint8_t aend, vend; int16_t lo[2], hi[2]; const char *title; } PairDef;
typedef struct { uint16_t t; uint8_t kind, arg; } Event;

#define BONES 13
typedef struct { int32_t p[3]; int16_t q[BONES][4]; } Pose;
