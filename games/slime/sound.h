#ifndef SLIME_SOUND_H
#define SLIME_SOUND_H
#include "persist.h"
typedef enum {
  FX_SELECT, FX_MENU, FX_SNAP, FX_INVALID, FX_MATCH,
  FX_CASCADE_1, FX_CASCADE_2, FX_CASCADE_3, FX_LEVEL, FX_SHUFFLE
} Effect;
void sound_effect(Effect effect);
void sound_settings(const Settings *settings);
void sound_tick(void);
#endif
