#pragma once
#include "data.h"

#define W 320
#define H 240
enum { PAL_WHITE, PAL_GOLD, PAL_BLUE, PAL_RED, PAL_LAMP, PAL_SHADE, PAL_SPARK, PAL_BLUELAMP };

extern int cam_pos[3];                      /* where the camera is */
void gfx_init(void);
void gfx_begin(void);
int gfx_end(void);                          /* shows the frame; the retraces it took */
void gfx_camera(int ex, int ey, int ez, int tx, int ty, int tz, int h);
void gfx_body(int model, const Pose *p);
void gfx_ring(int crowd_phase, const int bulge[4][2], int flash);
void gfx_spark(int x, int y, int z, int size, int pal);
int gfx_text(int x, int y, const char *s, int pal);  /* the width; x < 0: centred on -x */
void gfx_big(int x, int y, int k, int size, int pal);
void gfx_bar(int x, int y, int w, int h, uint32_t left, uint32_t right, int semi);

int isq(uint32_t v);
int iatan2(int y, int x);
extern int gfx_cpu, gfx_gpu, gfx_prims;      /* what the last frame cost, in lines of the picture */
