#include "engine/render.h"

#include <stdio.h>
#include <string.h>
#include <sys/nearptr.h>

#include "engine/clock.h"
#include "vga/vga.h"

// Per-plane bytes for one screen page.
#define PAGE_SIZE ((SCREEN_WIDTH * SCREEN_HEIGHT) / 4)

// The flip writes only the start address high byte, which is safe only while
// every page base is a multiple of 256 (see set_display_start). Fail the build
// rather than the display if the mode or page layout ever changes.
typedef char page_size_must_be_a_multiple_of_256[(PAGE_SIZE % 256 == 0) ? 1 : -1];

// Bytes per scanline in one plane.
#define ROW_BYTES (SCREEN_WIDTH / 4)

// Eight-pixel cells align with VGA plane bytes and bound dirty bookkeeping.
#define DAMAGE_SHIFT 3
#define DAMAGE_SIZE (1 << DAMAGE_SHIFT)
#define DAMAGE_COLUMNS (SCREEN_WIDTH / DAMAGE_SIZE)
#define DAMAGE_ROWS (SCREEN_HEIGHT / DAMAGE_SIZE)
#define DAMAGE_WORDS ((DAMAGE_COLUMNS + 31) / 32)

typedef struct {
  uint32_t row[DAMAGE_ROWS][DAMAGE_WORDS];
} damage_map;

typedef struct {
  int16_t x, y;
  int16_t cel;  // -1 for hidden or offscreen
  uint8_t layer;
} draw_item;

typedef struct {
  bool initialized;
  draw_item item[SCENE_MAX_ENTITIES];
  damage_map particles;
} page_state;

static page_state pages[2];
static draw_item current[SCENE_MAX_ENTITIES];

static render_stats last_stats;

void render_last_stats(render_stats *stats) { *stats = last_stats; }

static uint8_t *video_memory(void) {
  return (uint8_t *)(0xa0000 + __djgpp_conventional_base);
}

size_t render_page_size(void) { return PAGE_SIZE; }

bool render_init(const scene *scene, const sprite_set *source, char *error,
                 size_t error_size) {
  if (!source || source->count <= 0) {
    snprintf(error, error_size, "scene '%s' has no sprites", scene->name);
    return false;
  }

  memset(pages, 0, sizeof(pages));
  set_palette(source->palette, 256);
  set_gc(&GC_BIT_MASK, 0xff);
  return true;
}

// Write the same background index to all four planes in one pass.
static void clear_page(uint8_t *vram, size_t base, uint8_t colour) {
  set_sc(&SC_MAP_MASK, 0x0f);
  memset(vram + base, colour, PAGE_SIZE);
}

// Set or test all damage cells touched by a clipped screen rectangle.
static bool damage_rect(damage_map *map, int x, int y, int width, int height,
                        bool mark) {
  int right = x + width;
  int bottom = y + height;
  if (right <= 0 || bottom <= 0 || x >= SCREEN_WIDTH || y >= SCREEN_HEIGHT) {
    return false;
  }
  int first = (x < 0 ? 0 : x) >> DAMAGE_SHIFT;
  int last = ((right > SCREEN_WIDTH ? SCREEN_WIDTH : right) - 1) >> DAMAGE_SHIFT;
  int top = (y < 0 ? 0 : y) >> DAMAGE_SHIFT;
  int end = ((bottom > SCREEN_HEIGHT ? SCREEN_HEIGHT : bottom) - 1) >> DAMAGE_SHIFT;
  for (int word = first >> 5; word <= last >> 5; word++) {
    unsigned low = word == (first >> 5) ? (first & 31) : 0;
    unsigned high = word == (last >> 5) ? (last & 31) : 31;
    uint32_t mask = (UINT32_MAX << low) & (UINT32_MAX >> (31 - high));
    for (int row = top; row <= end; row++) {
      if (mark) {
        map->row[row][word] |= mask;
      } else if (map->row[row][word] & mask) {
        return true;
      }
    }
  }
  return false;
}

static bool damage_sprite(damage_map *map, const sprite_set *source,
                          draw_item item, bool mark) {
  if (item.cel < 0) {
    return false;
  }
  const sprite_image *image = &source->image[item.cel];
  return damage_rect(map, item.x, item.y, image->width, image->height, mark);
}

static bool dirty_cell(const damage_map *map, int row, int column) {
  return (map->row[row][column >> 5] & (1u << (column & 31))) != 0;
}

static void clear_damage(uint8_t *vram, const damage_map *map, uint8_t colour) {
  bool mask_set = false;
  for (int row = 0; row < DAMAGE_ROWS; row++) {
    uint32_t dirty = 0;
    for (int word = 0; word < DAMAGE_WORDS; word++) {
      dirty |= map->row[row][word];
    }
    if (!dirty) {
      continue;
    }
    if (!mask_set) {
      set_sc(&SC_MAP_MASK, 0x0f);
      mask_set = true;
    }
    for (int column = 0; column < DAMAGE_COLUMNS;) {
      if (!dirty_cell(map, row, column)) {
        column++;
        continue;
      }
      int first = column++;
      while (column < DAMAGE_COLUMNS && dirty_cell(map, row, column)) {
        column++;
      }
      uint8_t *line = vram + row * DAMAGE_SIZE * ROW_BYTES
                      + first * (DAMAGE_SIZE / 4);
      for (int y = 0; y < DAMAGE_SIZE; y++) {
        memset(line, colour, (column - first) * (DAMAGE_SIZE / 4));
        line += ROW_BYTES;
      }
    }
  }
}

// Mode X writes are gated by the sequencer map mask, and changing that mask is
// by far the most expensive part of a blit. Grouping the work by plane means
// four mask changes per sprite rather than one per scanline.
//
// The cel is pre-shifted, so the phase is just the low two bits of x; an
// opaque cel copies whole rows, and a cel with holes writes only the bytes that
// hold one of its pixels.
// One row of a cel that does not fill its plane's extent: it starts or ends
// short, or has a hole. Only the rounded corners of a shape land here.
static inline __attribute__((always_inline)) void
blit_narrow_row(uint8_t *vram, size_t page_base, int y,
                            const sprite_plane *source, int stride, int column,
                            int left, int right, int row) {
  int first = source->first + source->row_left[row];
  int last = source->last - source->row_right[row];
  if (first < left) {
    first = left;
  }
  if (last > right) {
    last = right;
  }
  if (first > last) {
    return;
  }

  const uint8_t *source_row = source->data + (size_t)row * (size_t)stride;
  uint8_t *destination = vram + page_base +
                         (size_t)(y + row) * ROW_BYTES + (size_t)column;
  if (source->row_masked[row]) {
    const uint8_t *mask = source->present + (size_t)row * (size_t)stride;
    for (int i = first; i <= last; i++) {
      if (mask[i]) {
        destination[i] = source_row[i];
      }
    }
    return;
  }
  for (int i = first; i <= last; i++) {
    destination[i] = source_row[i];
  }
}

// Mode X writes are gated by the sequencer map mask, and changing that mask is
// by far the most expensive part of a blit. Grouping the work by plane means
// four mask changes per sprite rather than one per scanline.
//
// The cel is decoded for one alignment, and the middle of it is a plain run of
// bytes per row, so that part copies with no per-row bookkeeping at all.
static void blit(const sprite_cel *cel, int x, int y, size_t page_base) {
  if (x <= -cel->width || x >= SCREEN_WIDTH) {
    return;
  }
  if (y <= -cel->height || y >= SCREEN_HEIGHT) {
    return;
  }

  // Floor division, so that x == 4 * column + (x & 3) holds for negative x too.
  int column = x >= 0 ? (x >> 2) : -((-x + 3) >> 2);

  int first_row = y < 0 ? -y : 0;
  int last_row = cel->height - 1;
  if (y + last_row >= SCREEN_HEIGHT) {
    last_row = SCREEN_HEIGHT - 1 - y;
  }
  int left = -column;
  if (left < 0) {
    left = 0;
  }
  int right = ROW_BYTES - 1 - column;

  uint8_t *vram = video_memory();
  int stride = cel->bytes_per_row;

  for (int plane = 0; plane < 4; plane++) {
    const sprite_plane *source = &cel->plane[plane];
    int first = source->first;
    int last = source->last;
    if (first > last) {
      continue;
    }
    if (first < left) {
      first = left;
    }
    if (last > right) {
      last = right;
    }
    if (first > last) {
      continue;
    }
    int count = last - first + 1;

    int band_first = source->band_first;
    int band_last = source->band_last;
    if (band_first < first_row) {
      band_first = first_row;
    }
    if (band_last > last_row) {
      band_last = last_row;
    }

    set_sc(&SC_MAP_MASK, (uint8_t)(1 << plane));

    for (int row = first_row; row < band_first && row <= last_row; row++) {
      blit_narrow_row(vram, page_base, y, source, stride, column, left, right,
                      row);
    }

    if (band_first <= band_last) {
      const uint8_t *from = source->data + (size_t)band_first * (size_t)stride +
                            (size_t)first;
      uint8_t *to = vram + page_base +
                    (size_t)(y + band_first) * ROW_BYTES +
                    (size_t)(column + first);
      if (count == 6) {
        // Six plane bytes cover a 24-pixel row. On x86 these compile to a
        // dword and a word store, including at unaligned VGA addresses.
        for (int row = band_first; row <= band_last; row++) {
          __builtin_memcpy(to, from, 4);
          __builtin_memcpy(to + 4, from + 4, 2);
          from += stride;
          to += ROW_BYTES;
        }
      } else {
        for (int row = band_first; row <= band_last; row++) {
          for (int i = 0; i < count; i++) {
            to[i] = from[i];
          }
          from += stride;
          to += ROW_BYTES;
        }
      }
    }

    int tail = band_last < first_row ? first_row : band_last + 1;
    for (int row = tail; row <= last_row; row++) {
      blit_narrow_row(vram, page_base, y, source, stride, column, left, right,
                      row);
    }
  }
}

// Entities are drawn layer by layer, lowest first, and within a layer in index
// order. Counting sort rather than a comparison sort because the keys are small
// and bounded: one pass to count, one to place, and the order is stable for
// free, which is what keeps the within-layer ordering the same every frame.
static int order[SCENE_MAX_ENTITIES];

static draw_item sprite_item(const sprite_set *source, const int32_t *slots) {
  draw_item item = {.cel = -1};
  int handle = slots[ENTITY_ANIMATION];
  if (!(slots[ENTITY_FLAGS] & ENTITY_VISIBLE) ||
      handle < 0 || handle >= source->anim_count) {
    return item;
  }

  const sprite_anim *animation = &source->anim[handle];
  int frame = slots[ENTITY_FRAME];
  if (frame < 0) {
    frame = 0;
  } else if (frame >= animation->frames) {
    frame = animation->frames - 1;
  }
  int cel = animation->first_cel + frame;
  const sprite_image *image = &source->image[cel];
  int x = slots[ENTITY_X] >> ENTITY_FIXED_SHIFT;
  int y = slots[ENTITY_Y] >> ENTITY_FIXED_SHIFT;
  if (x <= -image->width || x >= SCREEN_WIDTH ||
      y <= -image->height || y >= SCREEN_HEIGHT) {
    return item;
  }

  int layer = slots[ENTITY_LAYER];
  if (layer < 0) {
    layer = 0;
  } else if (layer >= SCENE_MAX_LAYERS) {
    layer = SCENE_MAX_LAYERS - 1;
  }
  return (draw_item){.x = x, .y = y, .cel = cel, .layer = layer};
}

static int build_draw_order(int entity_count) {
  int offsets[SCENE_MAX_LAYERS] = {0};
  for (int entity = 0; entity < entity_count; entity++) {
    if (current[entity].cel >= 0) {
      offsets[current[entity].layer]++;
    }
  }
  int total = 0;
  for (int layer = 0; layer < SCENE_MAX_LAYERS; layer++) {
    int count = offsets[layer];
    offsets[layer] = total;
    total += count;
  }
  for (int entity = 0; entity < entity_count; entity++) {
    if (current[entity].cel >= 0) {
      order[offsets[current[entity].layer]++] = entity;
    }
  }
  return total;
}

// Batch the overlay by plane so even a full pool needs only four VGA mask writes.
static void draw_particles(uint8_t *vram, const particle_system *particles) {
  if (!particles->count) {
    return;
  }
  for (int plane = 0; plane < 4; plane++) {
    set_sc(&SC_MAP_MASK, (uint8_t)(1 << plane));
    for (unsigned i = 0; i < particles->count; i++) {
      const particle *item = &particles->items[i];
      int x = item->x >> PARTICLE_SUBPIXEL_SHIFT;
      int y = item->y >> PARTICLE_SUBPIXEL_SHIFT;
      int right = x + item->size;
      int bottom = y + item->size;
      if (right <= 0 || x >= SCREEN_WIDTH || bottom <= 0 || y >= SCREEN_HEIGHT) {
        continue;
      }
      if (x < 0) {
        x = 0;
      }
      if (right > SCREEN_WIDTH) {
        right = SCREEN_WIDTH;
      }
      if (y < 0) {
        y = 0;
      }
      if (bottom > SCREEN_HEIGHT) {
        bottom = SCREEN_HEIGHT;
      }
      // A particle wider than four pixels can touch this plane twice.
      for (int column = x + ((plane - x) & 3); column < right; column += 4) {
        for (int row = y; row < bottom; row++) {
          vram[row * ROW_BYTES + (column >> 2)] = item->colour;
        }
      }
    }
  }
}

static bool covers_old_sprite(const sprite_set *source, draw_item item,
                              draw_item old) {
  if (item.cel < 0 || old.cel < 0 || item.x != old.x || item.y != old.y) {
    return false;
  }
  const sprite_image *image = &source->image[item.cel];
  const sprite_image *previous = &source->image[old.cel];
  return image->opaque && image->width >= previous->width &&
         image->height >= previous->height;
}

void render_frame(const scene *scene, sprite_set *source,
                  const world_state *state, const particle_system *particles,
                  size_t page_base) {
  uint8_t *vram = video_memory();
  uint32_t start = clock_us();
  page_state *previous = &pages[page_base / PAGE_SIZE];
  damage_map erase = previous->particles;
  damage_map damage = erase;

  for (int entity = 0; entity < scene->entity_count; entity++) {
    draw_item item = sprite_item(source, &state->slot[entity * ENTITY_STRIDE]);
    current[entity] = item;
    if (previous->initialized) {
      draw_item old = previous->item[entity];
      if (old.cel != item.cel || old.x != item.x || old.y != item.y ||
          old.layer != item.layer) {
        if (!covers_old_sprite(source, item, old)) {
          damage_sprite(&erase, source, old, true);
          damage_sprite(&damage, source, old, true);
        }
        damage_sprite(&damage, source, item, true);
      }
    }
    previous->item[entity] = item;
  }

  if (previous->initialized) {
    clear_damage(vram + page_base, &erase, scene->background);
  } else {
    clear_page(vram, page_base, scene->background);
  }
  uint32_t after_clear = clock_us();

  bool decode_failed = false;
  int drawn = build_draw_order(scene->entity_count);
  last_stats.sprites_drawn = 0;
  for (int at = 0; at < drawn; at++) {
    draw_item item = current[order[at]];
    if (previous->initialized && !damage_sprite(&damage, source, item, false)) {
      continue;
    }
    const sprite_cel *decoded = sprite_cel_at(source, item.cel, item.x & 3);
    if (decoded) {
      blit(decoded, item.x, item.y, page_base);
      last_stats.sprites_drawn++;
      // This whole sprite was redrawn. Its higher neighbours must now
      // repaint any overlap, even outside the damage that started the draw.
      if (previous->initialized) {
        damage_sprite(&damage, source, item, true);
      }
    } else {
      // A transient decode failure must be retried on the next use of the page.
      decode_failed = true;
    }
  }

  draw_particles(vram + page_base, particles);
  memset(&previous->particles, 0, sizeof(previous->particles));
  for (unsigned i = 0; i < particles->count; i++) {
    const particle *item = &particles->items[i];
    damage_rect(&previous->particles, item->x >> PARTICLE_SUBPIXEL_SHIFT,
                item->y >> PARTICLE_SUBPIXEL_SHIFT, item->size, item->size, true);
  }
  previous->initialized = !decode_failed;

  last_stats.clear_us = after_clear - start;
  last_stats.sprites_us = clock_us() - after_clear;
  last_stats.decodes = source->decodes;
  source->decodes = 0;
}
