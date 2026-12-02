#include "persist.h"

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#ifndef O_BINARY
#define O_BINARY 0
#endif

enum { FILE_VERSION = 1, OVERHEAD = 12, PAYLOAD_MAX = 90, RUN_BYTES = 55,
       SCORE_BYTES = 9 };
typedef struct {
  const char *file, *temp, *backup;
  uint8_t type;
} Storage;

static const Storage runs[] = {
  {"CLASSIC.SAV", "CLASSIC.TMP", "CLASSIC.BAK", 1},
  {"ENDLESS.SAV", "ENDLESS.TMP", "ENDLESS.BAK", 2}
};
static const Storage scores[] = {
  {"CSCORES.DAT", "CSCORES.TMP", "CSCORES.BAK", 3},
  {"ESCORES.DAT", "ESCORES.TMP", "ESCORES.BAK", 4}
};
static const Storage prefs = {"OPTIONS.DAT", "OPTIONS.TMP", "OPTIONS.BAK", 5};

static void put(uint8_t *bytes, uint32_t value, unsigned size) {
  for (unsigned i = 0; i < size; ++i) bytes[i] = value >> (8 * i);
}

static uint32_t get(const uint8_t *bytes, unsigned size) {
  uint32_t value = 0;
  for (unsigned i = 0; i < size; ++i) value |= (uint32_t)bytes[i] << (8 * i);
  return value;
}

static uint32_t checksum(const uint8_t *bytes, unsigned size) {
  uint32_t hash = UINT32_C(2166136261);
  for (unsigned i = 0; i < size; ++i) hash = (hash ^ bytes[i]) * UINT32_C(16777619);
  return hash;
}

static bool read_file(const char *path, uint8_t type, uint8_t *payload,
                      unsigned size) {
  uint8_t bytes[OVERHEAD + PAYLOAD_MAX + 1];
  int fd = open(path, O_RDONLY | O_BINARY);
  if (fd < 0) return false;
  int n = read(fd, bytes, size + OVERHEAD + 1);
  close(fd);
  if (n != (int)(size + OVERHEAD) || memcmp(bytes, "SLIM", 4) ||
      bytes[4] != FILE_VERSION || bytes[5] != type || get(bytes + 6, 2) != size ||
      get(bytes + 8 + size, 4) != checksum(bytes, 8 + size)) return false;
  memcpy(payload, bytes + 8, size);
  return true;
}

static bool read_record(const Storage *storage, uint8_t *payload, unsigned size) {
  return read_file(storage->file, storage->type, payload, size) ||
         read_file(storage->backup, storage->type, payload, size);
}

static bool write_record(const Storage *storage, const uint8_t *payload,
                         unsigned size) {
  uint8_t bytes[OVERHEAD + PAYLOAD_MAX], validated[PAYLOAD_MAX];
  memcpy(bytes, "SLIM", 4);
  bytes[4] = FILE_VERSION;
  bytes[5] = storage->type;
  put(bytes + 6, size, 2);
  memcpy(bytes + 8, payload, size);
  put(bytes + 8 + size, checksum(bytes, size + 8), 4);
  int fd = open(storage->temp, O_WRONLY | O_CREAT | O_TRUNC | O_BINARY, 0666);
  if (fd < 0) return false;
  bool written = write(fd, bytes, size + OVERHEAD) == (int)(size + OVERHEAD);
  if (close(fd) || !written ||
      !read_file(storage->temp, storage->type, validated, size)) return false;
  bool current_valid = read_file(storage->file, storage->type, validated, size);
  if (current_valid) {
    remove(storage->backup);
    if (rename(storage->file, storage->backup)) return false;
  } else {
    remove(storage->file);
  }
  if (rename(storage->temp, storage->file) == 0) return true;
  if (current_valid) rename(storage->backup, storage->file);
  return false;
}

bool run_write(Mode mode, const Run *run) {
  uint8_t data[RUN_BYTES] = {0};
  if (run) {
    data[0] = 1;
    data[1] = mode;
    memcpy(data + 2, run->board.cell, CELLS);
    put(data + 38, run->score, 4);
    put(data + 42, run->removed, 4);
    put(data + 46, run->random, 4);
    put(data + 50, run->level, 4);
    data[54] = run->reshuffles;
  }
  return write_record(&runs[mode], data, sizeof data);
}

bool run_read(Mode mode, Run *run) {
  uint8_t data[RUN_BYTES];
  if (!read_record(&runs[mode], data, sizeof data) || data[0] != 1 ||
      data[1] != mode || data[54] > 3) return false;
  Run result = {.board = {.width = SIDE, .height = SIDE}};
  for (int i = 0; i < CELLS; ++i) {
    uint8_t tile = data[2 + i];
    if ((tile & ~LOCK) >= TYPES || (mode == ENDLESS && (tile & LOCK))) return false;
    result.board.cell[i] = tile;
  }
  result.score = get(data + 38, 4);
  result.removed = get(data + 42, 4);
  result.random = get(data + 46, 4);
  result.level = get(data + 50, 4);
  result.reshuffles = data[54];
  uint8_t marked[BOARD_CAPACITY];
  if (!result.random || result.level != 1 + result.removed / REMOVALS_PER_LEVEL ||
      board_match(&result.board, marked).removed || !board_hint(&result.board, 0))
    return false;
  *run = result;
  return true;
}

void settings_read(Settings *settings) {
  uint8_t data[5];
  *settings = (Settings){8, 6, 8, 0, 5};
  if (!read_record(&prefs, data, sizeof data) || data[0] > SETTINGS_MAX ||
      data[1] > SETTINGS_MAX || data[2] > SETTINGS_MAX || data[3] > 1 ||
      !data[4] || data[4] > SETTINGS_MAX) return;
  *settings = (Settings){data[0], data[1], data[2], data[3], data[4]};
}

bool settings_write(const Settings *settings) {
  uint8_t data[] = {settings->master, settings->music, settings->effects,
                    settings->fast, settings->sensitivity};
  return write_record(&prefs, data, sizeof data);
}

void scores_read(Mode mode, Score list[MAX_SCORES]) {
  uint8_t data[MAX_SCORES * SCORE_BYTES];
  memset(list, 0, sizeof(Score) * MAX_SCORES);
  if (!read_record(&scores[mode], data, sizeof data)) return;
  for (int i = 0; i < MAX_SCORES; ++i) {
    const uint8_t *entry = data + SCORE_BYTES * i;
    list[i].score = get(entry, 4);
    list[i].level = get(entry + 4, 2);
    for (int j = 0; j < 3; ++j) {
      unsigned c = entry[6 + j];
      list[i].initials[j] = c >= 'A' && c <= 'Z' ? c : '-';
    }
    if (!list[i].score || !list[i].level) {
      memset(list + i, 0, sizeof(Score) * (MAX_SCORES - i));
      break;
    }
  }
}

bool scores_write(Mode mode, const Score list[MAX_SCORES]) {
  uint8_t data[MAX_SCORES * SCORE_BYTES];
  for (int i = 0; i < MAX_SCORES; ++i) {
    uint8_t *entry = data + SCORE_BYTES * i;
    put(entry, list[i].score, 4);
    put(entry + 4, list[i].level > 65535 ? 65535 : list[i].level, 2);
    memcpy(entry + 6, list[i].initials, 3);
  }
  return write_record(&scores[mode], data, sizeof data);
}

int scores_rank(const Score list[MAX_SCORES], uint32_t score) {
  for (int i = 0; i < MAX_SCORES; ++i)
    if (score > list[i].score) return i;
  return -1;
}

void scores_insert(Score list[MAX_SCORES], int rank, const Score *entry) {
  for (int i = MAX_SCORES - 1; i > rank; --i) list[i] = list[i - 1];
  list[rank] = *entry;
}
