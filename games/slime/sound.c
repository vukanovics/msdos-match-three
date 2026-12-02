#include "sound.h"

#include "engine/audio.h"
#include "sound_pcm.h"

#define PCM(name) {pcm_##name, sizeof pcm_##name}
static const AudioClip effects[] = {
  PCM(select), PCM(menu), PCM(snap), PCM(invalid), PCM(match),
  PCM(cascade_1), PCM(cascade_2), PCM(cascade_3), PCM(level), PCM(shuffle)
};
#undef PCM

/* Two tracker channels. A rest cuts the current note. Each row is 8 ticks. */
typedef struct { uint8_t lead, bass; } MusicRow;
static const MusicRow music[] = {
  {60,36},{64,0},{67,48},{0,0},{64,36},{62,0},{60,43},{0,0},
  {62,38},{65,0},{69,50},{0,0},{65,38},{64,0},{62,45},{0,0},
  {65,41},{69,0},{72,53},{0,0},{69,41},{67,0},{65,48},{0,0},
  {67,43},{64,0},{62,55},{0,0},{67,43},{65,0},{62,50},{0,0},
  {60,36},{0,0},{67,48},{64,0},{60,36},{0,0},{64,43},{67,0},
  {69,38},{65,0},{62,50},{0,0},{65,38},{69,0},{72,45},{0,0},
  {69,41},{67,0},{65,53},{60,0},{65,41},{0,0},{64,48},{60,0},
  {62,43},{64,0},{67,55},{0,0},{65,43},{62,0},{0,50},{0,0}
};

static unsigned row, tick, volume_music, volume_fx;
static AudioChannel lead, bass;

void sound_settings(const Settings *settings) {
  audio_master(settings->master * 255 / 10);
  volume_music = settings->music * 110 / 10;
  volume_fx = settings->effects * 255 / 10;
  audio_volume(lead,volume_music);
  audio_volume(bass,volume_music * 2 / 3);
}

void sound_effect(Effect effect) {
  if (volume_fx)
    audio_play(effects[effect], effect >= FX_MATCH ? 3 : 2, volume_fx, false);
}

void sound_tick(void) {
  if (tick++ % 8) return;
  MusicRow pattern = music[row++];
  if (row == sizeof music / sizeof *music) row = 0;
  audio_stop(lead);
  audio_stop(bass);
  lead = audio_play(instrument[pattern.lead],1,volume_music,true);
  bass = audio_play(instrument[pattern.bass],1,volume_music * 2 / 3,true);
}
