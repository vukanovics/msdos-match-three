#include "board.h"

#include <string.h>

uint32_t random_below(uint32_t *state, uint32_t limit) {
  uint32_t x = *state ? *state : UINT32_C(0x6d2b79f5);
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  *state = x;
  return x % limit;
}

static int wrap(int position, int length) {
  position %= length;
  return position < 0 ? position + length : position;
}

static int line_cell(const Board *board, Shift shift, int position) {
  return shift.column ? position * board->width + shift.line
                      : shift.line * board->width + position;
}

bool board_can_shift(const Board *board, Shift shift) {
  int length = shift.column ? board->height : board->width;
  int lines = shift.column ? board->width : board->height;
  if (shift.line < 0 || shift.line >= lines) return false;
  for (int i = 0; i < length; ++i)
    if (board->cell[line_cell(board, shift, i)] & LOCK) return false;
  return true;
}

void board_shift(Board *board, Shift shift) {
  if (!board_can_shift(board, shift)) return;
  int length = shift.column ? board->height : board->width;
  uint8_t rotated[BOARD_MAX_SIDE];
  int delta = wrap(shift.delta, length);
  for (int i = 0; i < length; ++i)
    rotated[wrap(i + delta, length)] = board->cell[line_cell(board, shift, i)];
  for (int i = 0; i < length; ++i)
    board->cell[line_cell(board, shift, i)] = rotated[i];
}

Match board_match(const Board *board, uint8_t marked[BOARD_CAPACITY]) {
  Match match = {0};
  uint8_t visited[BOARD_CAPACITY] = {0};
  uint8_t queue[BOARD_CAPACITY];
  memset(marked, 0, BOARD_CAPACITY);
  int width = board->width;
  int count = width * board->height;
  for (int i = 0; i < count; ++i) {
    if (visited[i]) continue;
    unsigned size = 1;
    int type = board->cell[i] & ~LOCK;
    queue[0] = i;
    visited[i] = 1;
    for (unsigned head = 0; head < size; ++head) {
      int cell = queue[head];
      int neighbors[] = {
        cell % width ? cell - 1 : -1,
        cell % width < width - 1 ? cell + 1 : -1,
        cell >= width ? cell - width : -1,
        cell + width < count ? cell + width : -1
      };
      for (unsigned d = 0; d < 4; ++d) {
        int next = neighbors[d];
        if (next >= 0 && !visited[next] && (board->cell[next] & ~LOCK) == type) {
          visited[next] = 1;
          queue[size++] = next;
        }
      }
    }
    if (size < 3) continue;
    match.removed += size;
    match.points += 10 * size * (size - 2);
    for (unsigned j = 0; j < size; ++j) marked[queue[j]] = 1;
  }
  return match;
}

void board_drop(Board *board, const uint8_t marked[BOARD_CAPACITY],
                int distance[BOARD_CAPACITY], uint32_t *random) {
  int width = board->width;
  for (int x = 0; x < width; ++x) {
    int to = board->height - 1;
    for (int from = to; from >= 0; --from) {
      if (marked[from * width + x]) continue;
      board->cell[to * width + x] = board->cell[from * width + x];
      distance[to * width + x] = to - from;
      --to;
    }
    int gap = to + 1;
    for (; to >= 0; --to) {
      board->cell[to * width + x] = random_below(random, TYPES);
      distance[to * width + x] = gap;
    }
  }
}

bool board_hint(const Board *board, Shift *result) {
  uint8_t marked[BOARD_CAPACITY];
  for (int axis = 0; axis < 2; ++axis) {
    int lines = axis ? board->width : board->height;
    int length = axis ? board->height : board->width;
    for (int line = 0; line < lines; ++line) {
      Shift shift = {axis != 0, line, 0};
      if (!board_can_shift(board, shift)) continue;
      for (int delta = 1; delta < length; ++delta) {
        Board moved = *board;
        shift.delta = delta > length / 2 ? delta - length : delta;
        board_shift(&moved, shift);
        if (!board_match(&moved, marked).removed) continue;
        if (result) *result = shift;
        return true;
      }
    }
  }
  return false;
}

static bool playable(const Board *board) {
  uint8_t marked[BOARD_CAPACITY];
  return !board_match(board, marked).removed && board_hint(board, 0);
}

void board_new(Board *board, uint32_t *random) {
  Board next = {.width = SIDE, .height = SIDE};
  do {
    for (int i = 0; i < CELLS; ++i) next.cell[i] = random_below(random, TYPES);
  } while (!playable(&next));
  *board = next;
}

void board_shuffle(Board *board, uint32_t *random) {
  Board next = *board;
  int count = next.width * next.height;
  for (int i = 0; i < count; ++i) next.cell[i] &= ~LOCK;
  for (unsigned attempt = 0; attempt < 512; ++attempt) {
    for (int i = count - 1; i > 0; --i) {
      int j = random_below(random, i + 1);
      uint8_t swap = next.cell[i];
      next.cell[i] = next.cell[j];
      next.cell[j] = swap;
    }
    if (playable(&next)) {
      *board = next;
      return;
    }
  }
  board_new(board, random);
}

bool board_add_lock(Board *board, uint32_t *random) {
  int count = board->width * board->height;
  int start = random_below(random, count);
  for (int i = 0; i < count; ++i) {
    int index = (start + i) % count;
    if (board->cell[index] & LOCK) continue;
    board->cell[index] |= LOCK;
    if (board_hint(board, 0)) return true;
    board->cell[index] &= ~LOCK;
  }
  return false;
}
