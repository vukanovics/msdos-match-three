#ifndef SLIME_BOARD_H
#define SLIME_BOARD_H
#include <stdbool.h>
#include <stdint.h>

enum { SIDE = 6, BOARD_MAX_SIDE = 8, CELLS = SIDE * SIDE,
       BOARD_CAPACITY = BOARD_MAX_SIDE * BOARD_MAX_SIDE, TYPES = 6, LOCK = 128 };
typedef struct {
  uint8_t width, height;
  uint8_t cell[BOARD_CAPACITY];
} Board;
typedef struct { bool column; int line, delta; } Shift;
typedef struct { unsigned removed, points; } Match;

uint32_t random_below(uint32_t *state, uint32_t limit);
bool board_can_shift(const Board *board, Shift shift);
void board_shift(Board *board, Shift shift);
Match board_match(const Board *board, uint8_t marked[BOARD_CAPACITY]);
void board_drop(Board *board, const uint8_t marked[BOARD_CAPACITY],
                int distance[BOARD_CAPACITY], uint32_t *random);
bool board_hint(const Board *board, Shift *result);
void board_new(Board *board, uint32_t *random);
void board_shuffle(Board *board, uint32_t *random);
bool board_add_lock(Board *board, uint32_t *random);
#endif
