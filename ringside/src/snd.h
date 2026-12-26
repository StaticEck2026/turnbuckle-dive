#pragma once
void snd_init(void);
void snd_play(int sound, int volume, int pitch);  /* volume to 0x3FFF; pitch 4096: as recorded */
void snd_crowd(int volume);
int snd_level(void);                              /* how loud the crowd's voice is: 0 if nothing plays */
