/* The sounds: one voice each in turn, and one that never stops for the crowd. */
#include <psxspu.h>
#include <hwregs_c.h>
#include "data.h"
#include "snd.h"

#define BASE 0x1100
static int next_voice;

void snd_init(void) {
    int i;
    SpuInit();
    SpuSetTransferMode(SPU_TRANSFER_BY_DMA);
    SpuSetTransferStartAddr(BASE);
    SpuWrite((const uint32_t *)snd_data, SND_DATA_SIZE);
    SpuIsTransferCompleted(SPU_TRANSFER_WAIT);
    for (i = 0; i < 24; i++) {
        SpuSetVoiceADSR(i, 0, 0, 127, 10, 15);
        SpuSetVoiceVolume(i, 0, 0);
    }
    SpuSetCommonMasterVolume(0x3FFF, 0x3FFF);
    SpuSetVoiceStartAddr(23, BASE + snd_at[S_CROWD]);
    SpuSetVoicePitch(23, 2048);
    SpuSetKey(1, 1 << 23);
}

void snd_play(int s, int vol, int pitch) {
    int v = next_voice;
    next_voice = (next_voice + 1) % 20;
    SpuSetKey(0, 1 << v);
    SpuSetVoiceStartAddr(v, BASE + snd_at[s]);
    SpuSetVoicePitch(v, pitch >> 1);
    SpuSetVoiceVolume(v, vol, vol);
    SpuSetKey(1, 1 << v);
}

void snd_crowd(int vol) {
    SpuSetVoiceVolume(23, vol, vol);
}

int snd_level(void) { return SPU_CH_ADSR_VOL(23); }
