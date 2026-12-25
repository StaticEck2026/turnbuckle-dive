/* The N64 system library's stand-ins on the PS1: the frame hand-off, message queues, the controllers, cartridge and
 * save reads, video, threads and caches, and libmus (music and sound effects). They follow the PC port's
 * src/game_sdk.c, which says in full why each does what it does; this file says where the PS1 differs.
 *
 * The game runs on one thread here too: port_present, which the game calls at each frame hand-off, runs the N64 render
 * thread's work (port_render_frame, game code), and the graphics tasks it builds come back through port_gfx_submit. */
#include <stdint.h>
#include <string.h>

#include <psxapi.h>
#include <psxgpu.h>
#include <psxpad.h>

#include "psx.h"

/* ---- The frame hand-off ---- */
#define PRESENT_FRAME 0
#define PRESENT_IDLE 1
#define PRESENT_SYNC 2

static uint32_t g_frames;

uint32_t psx_frames(void) {
    return g_frames;
}

void port_gfx_submit(const void *list, uint32_t count, int32_t last) {
    const uint32_t *w = list;

    (void)last;
    if (count == 0 || (w[2 * (count - 1)] >> 24) != 0xDF) {
        port_fatal("port_gfx_submit: a task's list of %u commands does not end with G_ENDDL", (unsigned)count);
    }
    psx_gfx_submit(list, count - 1);
}

void port_present(int32_t kind) {
    if (kind == PRESENT_FRAME) {
        g_frames++;
        psx_gfx_begin_frame();
        port_render_frame();
        psx_gfx_end_frame(); /* draws and waits for the retrace: the game's 30 frames a second come from its own */
        if (g_frames % 60 == 1) {
            psx_log_status();
        }
    } else if (kind == PRESENT_SYNC) {
        VSync(0);
    }
}

/* ---- Message queues (src/game_sdk.c, "Message queues") ---- */
typedef struct {
    uint32_t mtqueue;
    uint32_t fullqueue;
    int32_t valid;
    int32_t first;
    int32_t count;
    uint32_t msgs;
} Queue;

void port_osCreateMesgQueue(void *mq, void *msgs, int32_t count) {
    Queue q = { 0, 0, 0, 0, count, (uint32_t)msgs };

    if (mq == NULL || msgs == NULL || count <= 0) {
        port_fatal("osCreateMesgQueue: queue %p, messages %p, count %d", mq, msgs, (int)count);
    }
    memcpy(mq, &q, sizeof(q));
}

int32_t port_osSendMesg(void *mq, uint32_t msg, int32_t flag) {
    Queue q;

    memcpy(&q, mq, sizeof(q));
    if (q.valid >= q.count) {
        if (flag != 0) {
            port_fatal("osSendMesg: queue %p is full (%d messages) and nothing else runs to empty it", mq,
                       (int)q.count);
        }
        return -1;
    }
    memcpy((uint8_t *)q.msgs + 4 * ((q.first + q.valid) % q.count), &msg, 4);
    q.valid++;
    memcpy(mq, &q, sizeof(q));
    return 0;
}

int32_t port_osRecvMesg(void *mq, uint32_t *msg, int32_t flag) {
    Queue q;

    memcpy(&q, mq, sizeof(q));
    if (q.valid == 0) {
        if (flag == 0) {
            return -1;
        }
        port_fatal("osRecvMesg: the game waits on queue %p, which is empty, and nothing else runs to fill it", mq);
    }
    if (msg != NULL) {
        memcpy(msg, (uint8_t *)q.msgs + 4 * q.first, 4);
    }
    q.first = (q.first + 1) % q.count;
    q.valid--;
    memcpy(mq, &q, sizeof(q));
    return 0;
}

#define EVENT_SI 5
static struct {
    void *mq;
    uint32_t msg;
} g_events[16];

void port_osSetEventMesg(uint32_t event, void *mq, uint32_t msg) {
    if (event >= 16) {
        port_fatal("osSetEventMesg: event %u", (unsigned)event);
    }
    g_events[event].mq = mq;
    g_events[event].msg = msg;
}

static void si_done(void) {
    if (g_events[EVENT_SI].mq != NULL) {
        port_osSendMesg(g_events[EVENT_SI].mq, g_events[EVENT_SI].msg, 0);
    }
}

/* ---- The controllers ----
 * The BIOS polls the PS1's two controller ports at each retrace into these buffers. Each becomes an N64 controller:
 * port 1 controller 1, port 2 controller 2. The PS1 pad's buttons are active low.
 *
 *   N64          PS1 pad
 *   A, B         Cross, Square
 *   C up, down   Triangle, Circle
 *   C left, right L1, R1
 *   L, R, Z      L2, R2, Select
 *   Start        Start
 *   d-pad        d-pad, and a DualShock's left stick
 *   stick        a DualShock's right stick */
static uint8_t g_pad_buf[2][34];

void psx_pads_init(void) {
    InitPAD(g_pad_buf[0], 34, g_pad_buf[1], 34);
    StartPAD();
    ChangeClearPAD(0);
}

static int pad_present(int port) {
    const PADTYPE *pad = (const PADTYPE *)g_pad_buf[port];

    return pad->stat == 0 && (pad->type == PAD_ID_DIGITAL || pad->type == PAD_ID_ANALOG_STICK ||
                              pad->type == PAD_ID_ANALOG);
}

static uint32_t plugged(void) {
    return 1u | (pad_present(1) ? 2u : 0u); /* controller 1 always, as the PC port does */
}

static void write_status(uint8_t *status) {
    uint32_t p = plugged();
    int i;

    for (i = 0; i < 4; i++) {
        uint16_t type = (p >> i) & 1 ? 0x0005 : 0;

        memcpy(status + 4 * i, &type, 2);
        status[4 * i + 2] = 0;
        status[4 * i + 3] = (p >> i) & 1 ? 0 : 8;
    }
}

int32_t port_osContInit(void *mq, uint8_t *bitpattern, uint8_t *status) {
    (void)mq;
    *bitpattern = (uint8_t)plugged();
    write_status(status);
    return 0;
}

int32_t port_osContStartQuery(void *mq) {
    (void)mq;
    si_done();
    return 0;
}

void port_osContGetQuery(uint8_t *status) {
    write_status(status);
}

int32_t port_osContStartReadData(void *mq) {
    (void)mq;
    si_done();
    return 0;
}

static int8_t stick_axis(uint8_t v) {
    int d = (int)v - 128;

    if (d > -24 && d < 24) {
        return 0; /* the dead zone */
    }
    d = d * 80 / 128; /* the N64's stick reaches about 80 */
    return (int8_t)d;
}

static void read_pad(int port, uint16_t *buttons, int8_t *x, int8_t *y) {
    const PADTYPE *pad = (const PADTYPE *)g_pad_buf[port];
    uint16_t b = (uint16_t)~pad->btn;
    uint16_t n = 0;

    *x = 0;
    *y = 0;
    if (pad->stat != 0) {
        *buttons = 0;
        return;
    }
    if (b & PAD_CROSS) n |= 0x8000;    /* A */
    if (b & PAD_SQUARE) n |= 0x4000;   /* B */
    if (b & PAD_SELECT) n |= 0x2000;   /* Z */
    if (b & PAD_START) n |= 0x1000;    /* Start */
    if (b & PAD_UP) n |= 0x0800;       /* d-pad */
    if (b & PAD_DOWN) n |= 0x0400;
    if (b & PAD_LEFT) n |= 0x0200;
    if (b & PAD_RIGHT) n |= 0x0100;
    if (b & PAD_L2) n |= 0x0020;       /* L */
    if (b & PAD_R2) n |= 0x0010;       /* R */
    if (b & PAD_TRIANGLE) n |= 0x0008; /* C up */
    if (b & PAD_CIRCLE) n |= 0x0004;   /* C down */
    if (b & PAD_L1) n |= 0x0002;       /* C left */
    if (b & PAD_R1) n |= 0x0001;       /* C right */
    if (pad->type == PAD_ID_ANALOG_STICK || pad->type == PAD_ID_ANALOG) {
        int8_t lx = stick_axis(pad->ls_x), ly = stick_axis(pad->ls_y);

        if (lx < 0) n |= 0x0200;
        if (lx > 0) n |= 0x0100;
        if (ly < 0) n |= 0x0800;
        if (ly > 0) n |= 0x0400;
        *x = stick_axis(pad->rs_x);
        *y = (int8_t)-stick_axis(pad->rs_y); /* the N64's stick is positive up */
    }
    *buttons = n;
}

void port_osContGetReadData(uint8_t *pads) {
    uint32_t p = plugged();
    int i;

    for (i = 0; i < 4; i++) {
        uint8_t *out = pads + 6 * i;

        if ((p >> i) & 1) {
            uint16_t buttons;
            int8_t x, y;

            read_pad(i, &buttons, &x, &y);
            memcpy(out, &buttons, 2);
            out[2] = (uint8_t)x;
            out[3] = (uint8_t)y;
            out[4] = 0;
        } else {
            memset(out, 0, 4);
            out[4] = 8; /* CONT_NO_RESPONSE_ERROR */
        }
        out[5] = 0;
    }
}

int32_t port_osContSetCh(uint8_t channels) {
    (void)channels;
    return 0;
}

/* No Controller Pak and no Rumble Pak (src/game_sdk.c says what the answers mean). */
int32_t osPfsInitPak(void *mq, void *pfs, int32_t channel) {
    (void)mq;
    (void)pfs;
    (void)channel;
    return 1;
}

int32_t osPfsFindFile(void *pfs, uint16_t company, uint32_t game, uint8_t *name, uint8_t *ext, int32_t *file) {
    (void)pfs;
    (void)company;
    (void)game;
    (void)name;
    (void)ext;
    (void)file;
    return 1;
}

int32_t port_osMotorInit(void *mq, void *pfs, int32_t channel) {
    (void)mq;
    (void)pfs;
    (void)channel;
    return 1;
}

int32_t port_osMotorAccess(void *pfs, int32_t flag) {
    (void)pfs;
    (void)flag;
    return 1;
}

/* ---- Cartridge and save reads (src/game_sdk.c, "Cartridge reads") ----
 * The cartridge is the disc's ASSETS.BIN, which keeps what the game reads of the ROM as it is (platform.c,
 * port_rom_read). The save memory is 32 KiB of RAM for now: the game
 * keeps its saves for as long as the console is on. A memory card is to come (docs/PS1.md, "What is left"). */
typedef struct {
    uint16_t type;
    uint8_t pri;
    uint8_t status;
    void *retQueue;
    void *dramAddr;
    uint32_t devAddr;
    uint32_t size;
    void *piHandle;
} PortIoMesg;

#define SRAM_SIZE 0x8000u
static uint8_t g_cart_handle[0x74];
static uint8_t g_sram[SRAM_SIZE];
static void *g_sram_handle;

void osEPiLinkHandle(void *handle) {
    if (((const uint8_t *)handle)[4] != 3) {
        port_fatal("osEPiLinkHandle: a handle of device type %u; the game links only its SRAM's (3)",
                   ((const uint8_t *)handle)[4]);
    }
    g_sram_handle = handle;
}

void *osCartRomInit(void) {
    return g_cart_handle;
}

int32_t port_osEPiStartDma(void *handle, PortIoMesg *mb, int32_t direction) {
    if (handle != NULL && handle == g_sram_handle) {
        if (mb->devAddr > SRAM_SIZE || mb->size > SRAM_SIZE - mb->devAddr) {
            port_fatal("osEPiStartDma: 0x%X bytes at 0x%X of the SRAM", (unsigned)mb->size, (unsigned)mb->devAddr);
        }
        if (direction == 0) {
            memcpy(mb->dramAddr, g_sram + mb->devAddr, mb->size);
        } else {
            memcpy(g_sram + mb->devAddr, mb->dramAddr, mb->size);
        }
    } else if (direction != 0) {
        port_fatal("osEPiStartDma: a write to the cartridge (direction %d)", (int)direction);
    } else {
        port_rom_read(mb->dramAddr, mb->devAddr, mb->size);
    }
    mb->piHandle = handle;
    if (mb->retQueue != NULL) {
        port_osSendMesg(mb->retQueue, (uint32_t)mb, 0);
    }
    return 0;
}

/* ---- Video, the scheduler, threads, interrupts and caches (src/game_sdk.c) ---- */
void osViSetMode(void *mode) {
    (void)mode;
}

void osViSetSpecialFeatures(uint32_t features) {
    (void)features;
}

void osViSetYScale(float scale) {
    (void)scale;
}

void osViBlack(uint8_t black) {
    (void)black;
}

void osScAddClient(void *sc, void *client, uint32_t queue) {
    (void)sc;
    (void)client;
    (void)queue;
}

void osCreateThread(void *thread, int32_t id, void (*entry)(void *), void *arg, void *stack, int32_t pri) {
    (void)thread;
    (void)id;
    (void)entry;
    (void)arg;
    (void)stack;
    (void)pri;
}

void osStartThread(void *thread) {
    (void)thread;
}

static uint32_t g_int_mask = 0x3FFFFF;

uint32_t osSetIntMask(uint32_t mask) {
    uint32_t old = g_int_mask;

    g_int_mask = mask;
    return old;
}

int32_t osAfterPreNMI(void) {
    return 0;
}

/* The PS1's CPU has no data cache to keep in step with the GPU or the CD (its scratchpad is not a cache). */
void osInvalDCache(void *p, int32_t size) {
    (void)p;
    (void)size;
}

void osWritebackDCache(void *p, int32_t size) {
    (void)p;
    (void)size;
}

void osWritebackDCacheAll(void) {
}

/* ---- Music and sound effects (libmus) ----
 * Silent for now: a song or an effect gets handle 0, and every question about what plays answers 0 (nothing), as the
 * PC port does without a sound device. The PS1's sound (the SPU playing the game's samples, converted to the PS1's
 * ADPCM when the disc is built) is to come (docs/PS1.md, "What is left"). */
uint32_t MusStartSong(void *song) {
    (void)song;
    return 0;
}

void MusStop(int32_t flags, int32_t speed) {
    (void)flags;
    (void)speed;
}

int32_t MusAsk(int32_t flags) {
    (void)flags;
    return 0;
}

void MusSetMasterVolume(int32_t flags, int32_t volume) {
    (void)flags;
    (void)volume;
}

uint32_t MusBankStartEffect(void *bank, int32_t number) {
    (void)bank;
    (void)number;
    return 0;
}

uint32_t MusBankStartEffect2(void *bank, int32_t number, int32_t volume, int32_t pan, int32_t restart, int32_t pri) {
    (void)bank;
    (void)number;
    (void)volume;
    (void)pan;
    (void)restart;
    (void)pri;
    return 0;
}

int32_t MusHandleAsk(uint32_t handle) {
    (void)handle;
    return 0;
}

int32_t MusHandleStop(uint32_t handle, int32_t speed) {
    (void)handle;
    (void)speed;
    return 0;
}

int32_t MusHandleSetReverb(uint32_t handle, int32_t reverb) {
    (void)handle;
    (void)reverb;
    return 0;
}

int32_t MusHandleSetVolume(uint32_t handle, int32_t volume) {
    (void)handle;
    (void)volume;
    return 0;
}

void func_8001613C(int32_t mode) {
    (void)mode;
}

/* ---- The C library's sqrtf is src/psx/fastfloat.c's; this takes the cases it leaves: zeros, negatives, denormals,
 * infinities and NaNs. ---- */
float psx_slow_sqrtf(float x) {
    union {
        float f;
        uint32_t u;
    } v = { x };
    float r;
    int i;

    if (!(x > 0.0f)) {
        return x == 0.0f ? x : (x - x) / (x - x); /* 0, -0, or NaN for a negative */
    }
    if (v.u >= 0x7F800000u) {
        return x; /* infinity, NaN */
    }
    v.u = (v.u >> 1) + 0x1FC00000u; /* a first guess from the exponent */
    r = v.f;
    for (i = 0; i < 4; i++) {
        r = 0.5f * (r + x / r); /* Newton's steps: four give a float's precision from that guess */
    }
    return r;
}
