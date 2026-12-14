/* The PS1 port's own declarations (docs/PS1.md). The game's port functions are declared by the decompilation's
 * include/port.h, which the PS1 files do not include (it needs the game's headers); the ones these files define are
 * declared here again with standard C types, as the PC port's src/game.h does. */
#ifndef TD_PSX_H
#define TD_PSX_H

#include <stdint.h>

#define PSX_RES_COUNT 0x1DE9u /* resource ids run from 1 to this (port.h's RES_COUNT) */

/* platform.c */
_Noreturn void port_fatal(const char *fmt, ...);
uint32_t port_ptr_to_slot(void *p);
void *port_slot_to_ptr(uint32_t slot);
void *port_heap_alloc(uint32_t bytes);
void port_heap_free(void *block);
void port_rom_read(void *dst, uint32_t src, uint32_t size);
void port_res_loaded(uint32_t id, void *buf, int32_t size);
int32_t port_res_read(uint32_t id, void *buf, int32_t size);

typedef struct {
    void *start;
    void *end;
} PsxRange;
void psx_heap_init(const PsxRange *ranges, int count);
void psx_heap_stats(uint32_t *total, uint32_t *used, uint32_t *peak);
void psx_rom_open(void);
void psx_read_file(const char *name, void *dst, uint32_t size);
void psx_load_section(int overlay);
int psx_overlay(void);

/* sdk.c */
void psx_pads_init(void);
uint32_t psx_frames(void);

/* gfx.c: the picture. psx_gfx_init sets up the GPU; psx_gfx_submit takes one graphics task of the game's (its N64
 * display list, 8-byte commands); psx_gfx_frame draws the frame's tasks and shows it; psx_gfx_show_message puts a
void psx_clear_framebuffers(void);
void psx_log_status(void);
 * message on the screen and returns (port_fatal then stops). */
void psx_gfx_init(void);
void psx_gfx_begin_frame(void);
void psx_gfx_submit(const void *list, uint32_t count);
void psx_gfx_end_frame(void);
void psx_gfx_show_message(const char *title, const char *text);
void psx_clear_framebuffers(void);
void psx_log_status(void);

/* The game's functions the port calls. */
void func_80013108(void); /* the boot loop */
void port_render_frame(void);

#endif
