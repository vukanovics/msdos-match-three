#ifndef SLIME_PERSIST_H
#define SLIME_PERSIST_H
#include "board.h"

typedef enum { CLASSIC, ENDLESS, MODE_COUNT } Mode;
enum { MAX_SCORES = 10, SETTINGS_MAX = 10, REMOVALS_PER_LEVEL = 50 };
typedef struct {
  Board board;
  uint32_t score, removed, random;
  unsigned level, reshuffles;
} Run;
typedef struct {
  uint8_t master, music, effects, fast, sensitivity;
} Settings;
typedef struct {
  uint32_t score;
  unsigned level;
  char initials[4];
} Score;

bool run_read(Mode mode, Run *run);
bool run_write(Mode mode, const Run *run); /* NULL closes the run. */
void settings_read(Settings *settings);
bool settings_write(const Settings *settings);
void scores_read(Mode mode, Score scores[MAX_SCORES]);
bool scores_write(Mode mode, const Score scores[MAX_SCORES]);
int scores_rank(const Score scores[MAX_SCORES], uint32_t score);
void scores_insert(Score scores[MAX_SCORES], int rank, const Score *entry);
#endif
