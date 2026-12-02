#ifndef ENGINE_AUDIO_H
#define ENGINE_AUDIO_H
#include <stdbool.h>
#include <stdint.h>

typedef struct { uint32_t value; } AudioChannel;
typedef struct { const uint8_t *pcm; unsigned samples; } AudioClip;

/* U8 mono PCM at 22050 Hz. The clip data must outlive its playback. */
AudioChannel audio_play(AudioClip clip, unsigned priority, unsigned volume, bool loop);
bool audio_stop(AudioChannel channel);
bool audio_volume(AudioChannel channel, unsigned volume);
void audio_master(unsigned volume);
bool audio_available(void);
uint32_t audio_underruns(void);

/* Runtime lifecycle. An invalid BLASTER value selects silent playback. */
void audio_start(unsigned channels);
void audio_service(unsigned simulated_ticks, unsigned tick_hz);
void audio_shutdown(void);
#endif
