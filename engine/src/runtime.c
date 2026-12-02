#include "engine/runtime.h"

#include <dos.h>
#include <dpmi.h>
#include <go32.h>
#include <pc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/nearptr.h>

#include "engine/audio.h"
#include "engine/clock.h"
#include "vga/vga.h"

enum { PITCH = GFX_WIDTH / 4, PAGE = PITCH * GFX_HEIGHT,
       ASSET_BYTES = 65536, ASSET_COUNT = 64 };

typedef struct {
  unsigned width, height, offset, priority, vga_offset;
} Sprite;
typedef struct {
  uint32_t frames, ticks, update_us, render_us, retrace_us, mix_us;
  unsigned sprites_vga, sprites_ram;
} Profile;
typedef struct {
  uint8_t queue[64], held[128], head, count, extended, skip;
  uint32_t dropped;
} Keyboard;

static volatile Keyboard keyboard;
static _go32_dpmi_seginfo old_irq, irq;
static bool irq_installed, near_enabled, video, game_initialized, mouse;
static bool rendering, initializing, quitting, pending, loaded, debug_overlay;
static unsigned active, destination, argument_size;
static uint32_t dropped_ticks;
static union { uint8_t bytes[32]; uint32_t align; } arguments;
static uint8_t original_speaker, original_mode;
static unsigned planes;
static Profile profile;
static uint32_t started;
static const EngineGame *game;
static EngineInput input;
static GfxSprite cursor;
static int hotspot_x, hotspot_y;
static GfxRect clip;
static uint8_t *page;
static uint8_t assets[ASSET_BYTES];
static Sprite sprites[ASSET_COUNT];
static uint8_t palette[768];
static unsigned sprite_count, generation;

static inline uint8_t port_read(uint16_t port) {
  uint8_t value;
  __asm__ volatile ("inb %w1,%0" : "=a"(value) : "Nd"(port));
  return value;
}

static inline void port_write(uint16_t port, uint8_t value) {
  __asm__ volatile ("outb %0,%w1" : : "a"(value), "Nd"(port));
}

static void __attribute__((noinline, no_reorder)) keyboard_irq(void) {
  uint8_t scan = port_read(0x60);
  uint8_t control = port_read(0x61);
  port_write(0x61, control | 0x80);
  port_write(0x61, control);
  if (keyboard.skip) {
    --keyboard.skip;
  } else if (scan == 0xe1) {
    keyboard.skip = 5;
    keyboard.extended = 0;
  } else if (scan == 0xe0) {
    keyboard.extended = 1;
  } else {
    unsigned key = scan & 127;
    bool down = !(scan & 128);
    bool supported = !keyboard.extended || key == INPUT_UP || key == INPUT_DOWN ||
                     key == INPUT_LEFT || key == INPUT_RIGHT || key == INPUT_ENTER;
    keyboard.extended = 0;
    if (supported && keyboard.held[key] != down) {
      keyboard.held[key] = down;
      if (keyboard.count == 64) {
        keyboard.head = (keyboard.head + 1) & 63;
        --keyboard.count;
        ++keyboard.dropped;
      }
      keyboard.queue[(keyboard.head + keyboard.count) & 63] = scan;
      ++keyboard.count;
    }
  }
  port_write(0x20, 0x20);
}

static void __attribute__((noinline, no_reorder, used)) keyboard_end(void) {}

static bool keyboard_start(void) {
  unsigned long bytes = (uintptr_t)keyboard_end - (uintptr_t)keyboard_irq;
  if (_go32_dpmi_lock_code(keyboard_irq, bytes) ||
      _go32_dpmi_lock_data((void *)&keyboard, sizeof keyboard)) return false;
  _go32_dpmi_get_protected_mode_interrupt_vector(9, &old_irq);
  irq.pm_offset = (uintptr_t)keyboard_irq;
  irq.pm_selector = _go32_my_cs();
  if (_go32_dpmi_allocate_iret_wrapper(&irq)) return false;
  if (_go32_dpmi_set_protected_mode_interrupt_vector(9, &irq)) {
    _go32_dpmi_free_iret_wrapper(&irq);
    return false;
  }
  irq_installed = true;
  return true;
}

static __dpmi_regs mouse_call(int ax, int cx, int dx) {
  __dpmi_regs regs = {0};
  regs.x.ax = ax;
  regs.x.cx = cx;
  regs.x.dx = dx;
  __dpmi_int(0x33, &regs);
  return regs;
}

static void read_input(void) {
  __asm__ volatile("cli" ::: "memory");
  input.count = keyboard.count;
  for (unsigned i = 0; i < input.count; ++i) {
    uint8_t scan = keyboard.queue[(keyboard.head + i) & 63];
    input.event[i] = (InputEvent){scan & 127, !(scan & 128)};
  }
  keyboard.head = keyboard.count = 0;
  for (unsigned i = 0; i < 128; ++i) input.held[i] = keyboard.held[i];
  __asm__ volatile("sti" ::: "memory");
  if (!mouse) return;
  __dpmi_regs regs = mouse_call(3, 0, 0);
  __dpmi_regs pressed = {0}, released = {0};
  pressed.x.ax = 5;
  released.x.ax = 6;
  __dpmi_int(0x33, &pressed);
  __dpmi_int(0x33, &released);
  input.mouse_x = regs.x.cx / 2;
  input.mouse_y = regs.x.dx;
  if (input.mouse_x >= GFX_WIDTH) input.mouse_x = GFX_WIDTH - 1;
  if (input.mouse_y >= GFX_HEIGHT) input.mouse_y = GFX_HEIGHT - 1;
  input.mouse_down = (regs.x.bx & 1) != 0;
  input.mouse_pressed = pressed.x.bx != 0;
  input.mouse_released = released.x.bx != 0;
  regs = mouse_call(11, 0, 0);
  input.mouse_dx = (int16_t)regs.x.cx;
  input.mouse_dy = (int16_t)regs.x.dx;
}

static void restore(void) {
  audio_shutdown();
  if (irq_installed) {
    _go32_dpmi_set_protected_mode_interrupt_vector(9, &old_irq);
    _go32_dpmi_free_iret_wrapper(&irq);
    irq_installed = false;
    /* The BIOS did not see releases while IRQ1 was owned by the engine. */
  }
  if (video) {
    port_write(0x61, original_speaker);
    __dpmi_regs regs = {0};
    regs.h.al = original_mode;
    __dpmi_int(0x10, &regs);
    video = false;
  }
  if (near_enabled) {
    __djgpp_nearptr_disable();
    near_enabled = false;
  }
}

static void unload(void) {
  if (!loaded) return;
  loaded = false;
  if (game->scenes[active].unload) game->scenes[active].unload();
}

static void shutdown(void) {
  unload();
  if (game_initialized) {
    game_initialized = false;
    if (game->shutdown) game->shutdown();
  }
  restore();
}

void engine_fail(const char *message) {
  shutdown();
  fprintf(stderr, "Engine: %s\n", message);
  exit(EXIT_FAILURE);
}

void engine_quit(void) { quitting = true; }

bool engine_transition(unsigned scene, const void *args, unsigned size) {
  ENGINE_REQUIRE(game && scene < game->scene_count && (!size || args));
  if (pending || quitting || size > sizeof arguments.bytes) return false;
  if (size) memcpy(arguments.bytes, args, size);
  argument_size = size;
  destination = scene;
  pending = true;
  return true;
}

void input_cursor(GfxSprite sprite, int x, int y) {
  cursor = sprite;
  hotspot_x = x;
  hotspot_y = y;
}

static unsigned decode16(const uint8_t *bytes) {
  return bytes[0] | (unsigned)bytes[1] << 8;
}

bool asset_open(const char *path) {
  ENGINE_REQUIRE(initializing && !sprite_count);
  FILE *file = fopen(path, "rb");
  if (!file) return false;
  size_t size = fread(assets, 1, sizeof assets, file);
  bool ok = !ferror(file) && fgetc(file) == EOF;
  fclose(file);
  if (!ok || size < 774 || memcmp(assets, "SSP1", 4)) return false;
  unsigned count = decode16(assets + 4);
  if (!count || count > ASSET_COUNT || size < 774 + 8 * count) return false;
  for (unsigned i = 0; i < count; ++i) {
    const uint8_t *entry = assets + 774 + 8 * i;
    unsigned id = decode16(entry);
    unsigned offset = decode16(entry + 2);
    unsigned length = decode16(entry + 4);
    unsigned w = entry[6], h = entry[7];
    if (id != i + 1 || !w || !h || length != 4 * ((w + 3) / 4) * h ||
        offset < 774 + 8 * count || offset + length > size) return false;
    sprites[i] = (Sprite){.width=w, .height=h, .offset=offset};
  }
  memcpy(palette, assets + 6, sizeof palette);
  sprite_count = count;
  if (!(++generation & 0xffff)) ++generation;
  set_palette(palette, 256);
  return true;
}

GfxSprite asset_sprite(unsigned id) {
  ENGINE_REQUIRE(id && id <= sprite_count);
  return (GfxSprite){(generation & 0xffff) << 16 | id};
}

static int max(int a, int b) { return a > b ? a : b; }
static int min(int a, int b) { return a < b ? a : b; }

static int limit(int64_t n, int bound) {
  return n < 0 ? 0 : n > bound ? bound : (int)n;
}

void gfx_clip(GfxRect rect) {
  ENGINE_REQUIRE(rendering);
  int x = limit(rect.x, GFX_WIDTH), y = limit(rect.y, GFX_HEIGHT);
  int right = limit((int64_t)rect.x + max(0, rect.w), GFX_WIDTH);
  int bottom = limit((int64_t)rect.y + max(0, rect.h), GFX_HEIGHT);
  clip = (GfxRect){x, y, right - x, bottom - y};
}

static void select_planes(unsigned mask) {
  if (planes == mask) return;
  planes = mask;
  port_write(0x3c5, mask);
}

static Sprite *sprite_for(GfxSprite handle) {
  unsigned id = handle.value & 65535;
  ENGINE_REQUIRE(id && id <= sprite_count &&
                 handle.value >> 16 == (generation & 65535));
  return &sprites[id - 1];
}

void asset_residency_hint(GfxSprite handle, unsigned priority) {
  ENGINE_REQUIRE(initializing);
  sprite_for(handle)->priority = priority;
}

static void upload_sprites(void) {
  uint8_t *vga = (uint8_t *)(__djgpp_conventional_base + 0xa0000);
  unsigned used = 2 * PAGE;
  port_write(0x3c4, 2);
  planes = 0;
  for (;;) {
    Sprite *best = NULL;
    for (unsigned i = 0; i < sprite_count; ++i) {
      Sprite *sprite = &sprites[i];
      if (sprite->priority && !sprite->vga_offset &&
          (!best || sprite->priority > best->priority)) best = sprite;
    }
    if (!best) break;
    unsigned bytes = ((best->width + 3) / 4) * best->height;
    if (bytes > 65536 - used) {
      best->priority = 0;
      continue;
    }
    best->vga_offset = used;
    for (int p = 0; p < 4; ++p) {
      select_planes(1u << p);
      memcpy(vga + used, assets + best->offset + p * bytes, bytes);
    }
    used += bytes;
  }
}

void gfx_clear(uint8_t color) {
  ENGINE_REQUIRE(rendering);
  select_planes(15);
  memset(page, color, PAGE);
}

void gfx_rect(int x, int y, int w, int h, uint8_t color) {
  ENGINE_REQUIRE(rendering);
  if (w <= 0 || h <= 0) return;
  int right = clip.x + clip.w, bottom = clip.y + clip.h;
  if (x <= right - w) right = x + w;
  if (y <= bottom - h) bottom = y + h;
  x = max(x, clip.x);
  y = max(y, clip.y);
  if (x >= right || y >= bottom) return;
  int first = x / 4, last = (right - 1) / 4;
  unsigned left_mask = (15u << (x & 3)) & 15;
  unsigned right_mask = 15u >> (3 - ((right - 1) & 3));
  uint8_t *row = page + y * PITCH;
  if (first == last) {
    select_planes(left_mask & right_mask);
    for (; y < bottom; ++y, row += PITCH) row[first] = color;
    return;
  }
  select_planes(left_mask);
  for (int j = y; j < bottom; ++j) row[(j - y) * PITCH + first] = color;
  select_planes(right_mask);
  for (int j = y; j < bottom; ++j) row[(j - y) * PITCH + last] = color;
  if (last - first > 1) {
    select_planes(15);
    for (; y < bottom; ++y, row += PITCH)
      memset(row + first + 1, color, last - first - 1);
  }
}

void gfx_pixel(int x, int y, uint8_t color) { gfx_rect(x, y, 1, 1, color); }

void gfx_outline(int x, int y, int w, int h, uint8_t color) {
  if (w <= 0 || h <= 0) return;
  gfx_rect(x, y, w, 1, color);
  gfx_rect(x, y + h - 1, w, 1, color);
  gfx_rect(x, y + 1, 1, h - 2, color);
  gfx_rect(x + w - 1, y + 1, 1, h - 2, color);
}

void gfx_line(int x1, int y1, int x2, int y2, uint8_t color) {
  int dx = abs(x2 - x1), sx = x1 < x2 ? 1 : -1;
  int dy = -abs(y2 - y1), sy = y1 < y2 ? 1 : -1;
  int error = dx + dy;
  for (;;) {
    gfx_pixel(x1, y1, color);
    if (x1 == x2 && y1 == y2) break;
    int twice = 2 * error;
    if (twice >= dy) { error += dy; x1 += sx; }
    if (twice <= dx) { error += dx; y1 += sy; }
  }
}

static void resident_sprite(const Sprite *sprite, int x, int y,
                            int left, int right, int top, int bottom) {
  int stride = (sprite->width + 3) / 4;
  int bytes = stride * sprite->height;
  const uint8_t *ram = assets + sprite->offset;
  volatile uint8_t *vga =
      (volatile uint8_t *)(__djgpp_conventional_base + 0xa0000 + sprite->vga_offset);
  port_write(0x3ce, 5);
  uint8_t mode = port_read(0x3cf);
  port_write(0x3cf, (mode & ~3) | 1);
  for (int row = top; row < bottom; ++row) {
    int sy = (row - y) * stride;
    int first = (left - x) / 4, last = (right - x + 3) / 4;
    volatile uint8_t *dest = page + row * PITCH + (x / 4 + first);
    for (int cx = first; cx < last; ++cx) {
      unsigned mask = 0;
      int sx = x + cx * 4;
      const uint8_t *colors = ram + sy + cx;
      for (int p = 0; p < 4; ++p)
        if (sx + p >= left && sx + p < right && colors[p * bytes]) mask |= 1u << p;
      if (!mask) continue;
      select_planes(mask);
      /* A read loads all four latches, then VGA write mode 1 copies them. */
      dest[cx - first] = vga[sy + cx];
    }
  }
  port_write(0x3cf, mode);
}

void gfx_sprite_remap(GfxSprite handle, int x, int y, bool flip_x, bool flip_y,
                      const uint8_t *remap) {
  ENGINE_REQUIRE(rendering);
  const Sprite *sprite = sprite_for(handle);
  int w = sprite->width, h = sprite->height;
  if (x <= clip.x - w || x >= clip.x + clip.w ||
      y <= clip.y - h || y >= clip.y + clip.h) return;
  int left = max(x, clip.x), right = min(x + w, clip.x + clip.w);
  int top = max(y, clip.y), bottom = min(y + h, clip.y + clip.h);
  if (sprite->vga_offset && !flip_x && !flip_y && !(x & 3) && !remap) {
    resident_sprite(sprite, x, y, left, right, top, bottom);
    if (game->profile_path) ++profile.sprites_vga;
    return;
  }
  if (game->profile_path) ++profile.sprites_ram;
  int stride = (w + 3) / 4;
  for (int plane = 0; plane < 4; ++plane) {
    int start = left + ((plane - left) & 3);
    if (start >= right) continue;
    int local = start - x;
    if (flip_x) local = w - 1 - local;
    const uint8_t *src = assets + sprite->offset + (local & 3) * stride * h;
    select_planes(1u << plane);
    for (int row = top; row < bottom; ++row) {
      int sy = flip_y ? h - 1 - (row - y) : row - y;
      const uint8_t *from = src + sy * stride + local / 4;
      uint8_t *to = page + row * PITCH + start / 4;
      int count = (right - start + 3) / 4;
      for (int i = 0; i < count; ++i) {
        uint8_t color = from[flip_x ? -i : i];
        if (color) to[i] = remap ? remap[color] : color;
      }
    }
  }
}

void gfx_sprite(GfxSprite handle, int x, int y, bool flip_x, bool flip_y) {
  gfx_sprite_remap(handle, x, y, flip_x, flip_y, NULL);
}

static void load_scene(const void *args, unsigned size) {
  loaded = true;
  if (game->scenes[active].load && !game->scenes[active].load(args, size))
    engine_fail("scene load failed");
}

static void profile_write(void) {
  if (!game->profile_path) return;
  uint32_t elapsed = clock_us() - started;
  FILE *report = fopen(game->profile_path, "w");
  if (!report) return;
  fprintf(report, "elapsed_us=%lu frames=%lu ticks=%lu dropped_ticks=%lu "
          "update_us=%lu render_us=%lu retrace_us=%lu mix_us=%lu "
          "sprites_ram=%u sprites_vga=%u keyboard_dropped=%lu "
          "sound_blaster=%u audio_underruns=%lu\n",
          (unsigned long)elapsed, (unsigned long)profile.frames, (unsigned long)profile.ticks,
          (unsigned long)dropped_ticks, (unsigned long)profile.update_us,
          (unsigned long)profile.render_us, (unsigned long)profile.retrace_us,
          (unsigned long)profile.mix_us, profile.sprites_ram, profile.sprites_vga,
          (unsigned long)keyboard.dropped, audio_available(), (unsigned long)audio_underruns());
  fclose(report);
}

static void service_audio(unsigned ticks, unsigned hz) {
  uint32_t started_at = game->profile_path ? clock_us() : 0;
  audio_service(ticks, hz);
  if (game->profile_path) profile.mix_us += clock_us() - started_at;
}

int engine_run(const EngineGame *config) {
  ENGINE_REQUIRE(!game && config && config->scenes &&
                 config->initial_scene < config->scene_count &&
                 config->tick_hz <= 1000);
  game = config;
  if (!__djgpp_nearptr_enable()) engine_fail("DPMI near pointers unavailable");
  near_enabled = true;
  __dpmi_regs regs = {0};
  regs.h.ah = 0x0f;
  __dpmi_int(0x10, &regs);
  original_mode = regs.h.al;
  original_speaker = port_read(0x61);
  switch_to_mode_x();
  video = true;
  clock_init();
  if (!keyboard_start()) engine_fail("could not install keyboard IRQ");
  mouse = mouse_call(0, 0, 0).x.ax == 0xffff;
  input.mouse_available = mouse;
  if (mouse) {
    mouse_call(7, 0, 639);
    mouse_call(8, 0, 239);
    mouse_call(4, 320, 120);
  }
  if (!config->silent) audio_start(config->mixer_channels);
  initializing = true;
  game_initialized = true;
  if (config->init && !config->init()) engine_fail("game initialization failed");
  initializing = false;
  upload_sprites();
  active = config->initial_scene;
  load_scene(NULL, 0);
  started = clock_us();
  uint32_t previous = started, accumulator = 1000000;
  unsigned hz = config->tick_hz ? config->tick_hz : 60;
  unsigned maximum = config->max_catchup ? config->max_catchup : 5;
  unsigned page_index = 1;
  while (!quitting) {
    uint32_t now = clock_us();
    uint32_t elapsed = now - previous;
    previous = now;
    accumulator += (elapsed > 250000 ? 250000 : elapsed) * hz;
    unsigned updates = 0;
    while (accumulator >= 1000000 && updates < maximum && !quitting && !pending) {
      accumulator -= 1000000;
      ++updates;
      read_input();
      service_audio(1, hz);
      uint32_t update_started = config->profile_path ? clock_us() : 0;
      if (config->profile_path) {
        for (unsigned i = 0; i < input.count; ++i)
          if (input.event[i].key == 59 && input.event[i].down)
            debug_overlay = !debug_overlay;
      }
      if (config->update) config->update(&input);
      if (!quitting && !pending && config->scenes[active].update)
        config->scenes[active].update(&input);
      if (config->profile_path) {
        ++profile.ticks;
        profile.update_us += clock_us() - update_started;
      }
    }
    service_audio(0, hz);
    if (quitting) break;
    if (pending) {
      unload();
      active = destination;
      if (!quitting) load_scene(arguments.bytes, argument_size);
      pending = false;
      previous = clock_us();
      accumulator = 0;
      if (quitting) break;
    }
    if (accumulator >= 1000000) {
      dropped_ticks += accumulator / 1000000;
      accumulator %= 1000000;
    }
    unsigned offset = page_index * PAGE;
    page = (uint8_t *)(__djgpp_conventional_base + 0xa0000 + offset);
    port_write(0x3c4, 2);
    planes = 0;
    uint32_t render_started = config->profile_path ? clock_us() : 0;
    rendering = true;
    clip = (GfxRect){0, 0, GFX_WIDTH, GFX_HEIGHT};
    uint16_t fraction = accumulator * UINT64_C(65536) / 1000000;
    if (config->render) config->render(fraction);
    if (!quitting && !pending && config->scenes[active].render)
      config->scenes[active].render(fraction);
    if (debug_overlay) {
      uint32_t elapsed_ms = (clock_us() - started) / 1000 + 1;
      char summary[43];
      snprintf(summary, sizeof summary, "%lu FPS / %lu US / %lu AUDIO",
               (unsigned long)((uint64_t)profile.frames * 1000 / elapsed_ms),
               (unsigned long)(profile.render_us / (profile.frames + 1)),
               (unsigned long)audio_underruns());
      clip = (GfxRect){0, 0, GFX_WIDTH, GFX_HEIGHT};
      gfx_rect(0, 0, 320, 10, 0);
      gfx_text(4, 1, summary, 8, 1);
    }
    if (mouse && cursor.value && !quitting) {
      clip = (GfxRect){0, 0, GFX_WIDTH, GFX_HEIGHT};
      gfx_sprite(cursor, input.mouse_x - hotspot_x, input.mouse_y - hotspot_y,
                 false, false);
    }
    rendering = false;
    if (config->profile_path) profile.render_us += clock_us() - render_started;
    service_audio(0, hz);
    uint32_t flip_started = config->profile_path ? clock_us() : 0;
    if (config->vsync) set_display_start(offset);
    else set_crtc(&CRTC_START_ADDRESS_HIGH, offset >> 8);
    page_index ^= 1;
    if (config->profile_path) {
      ++profile.frames;
      profile.retrace_us += clock_us() - flip_started;
    }
  }
  profile_write();
  shutdown();
  game = NULL;
  return 0;
}

typedef struct { char letter; uint8_t row[7]; } Glyph;
static const Glyph font[] = {
  {'A',{14,17,17,31,17,17,17}}, {'B',{30,17,17,30,17,17,30}},
  {'C',{14,17,16,16,16,17,14}}, {'D',{30,17,17,17,17,17,30}},
  {'E',{31,16,16,30,16,16,31}}, {'F',{31,16,16,30,16,16,16}},
  {'G',{14,17,16,23,17,17,15}}, {'H',{17,17,17,31,17,17,17}},
  {'I',{7,2,2,2,2,2,7}},       {'J',{7,1,1,1,17,17,14}},
  {'K',{17,18,20,24,20,18,17}}, {'L',{16,16,16,16,16,16,31}},
  {'M',{17,27,21,21,17,17,17}}, {'N',{17,25,21,19,17,17,17}},
  {'O',{14,17,17,17,17,17,14}}, {'P',{30,17,17,30,16,16,16}},
  {'Q',{14,17,17,17,21,18,13}}, {'R',{30,17,17,30,20,18,17}},
  {'S',{15,16,16,14,1,1,30}},   {'T',{31,4,4,4,4,4,4}},
  {'U',{17,17,17,17,17,17,14}}, {'V',{17,17,17,17,17,10,4}},
  {'W',{17,17,17,21,21,21,10}}, {'X',{17,17,10,4,10,17,17}},
  {'Y',{17,17,10,4,4,4,4}},     {'Z',{31,1,2,4,8,16,31}},
  {'0',{14,17,19,21,25,17,14}}, {'1',{4,12,4,4,4,4,14}},
  {'2',{14,17,1,2,4,8,31}},     {'3',{30,1,1,14,1,1,30}},
  {'4',{2,6,10,18,31,2,2}},     {'5',{31,16,16,30,1,1,30}},
  {'6',{14,16,16,30,17,17,14}}, {'7',{31,1,2,4,8,8,8}},
  {'8',{14,17,17,14,17,17,14}}, {'9',{14,17,17,15,1,1,14}},
  {'-',{0,0,0,7,0,0,0}},       {'+',{0,2,2,7,2,2,0}},
  {'.',{0,0,0,0,0,0,1}},       {':',{0,0,1,0,0,1,0}},
  {'/',{1,1,2,4,8,16,16}},     {'?',{14,17,1,2,4,0,4}},
  {'<',{1,2,4,8,4,2,1}},       {'>',{16,8,4,2,4,8,16}},
  {'=',{0,7,0,7,0,0,0}},       {'_',{0,0,0,0,0,0,7}}
};

static const Glyph *glyph(char c) {
  if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
  if (c >= 'A' && c <= 'Z') return &font[c - 'A'];
  if (c >= '0' && c <= '9') return &font[26 + c - '0'];
  for (unsigned i = 36; i < sizeof font / sizeof *font; ++i)
    if (font[i].letter == c) return &font[i];
  return NULL;
}

static int glyph_width(const Glyph *g) {
  if (!g) return 3;
  if (g->letter == '.' || g->letter == ':') return 1;
  if (g->letter == 'I' || g->letter == '+' || g->letter == '-' ||
      g->letter == '=' || g->letter == '_') return 3;
  return 5;
}

int gfx_text_width(const char *text, int scale) {
  int width = 0;
  for (; *text; ++text) width += glyph_width(glyph(*text)) + 1;
  return width ? (width - 1) * scale : 0;
}

void gfx_text(int x, int y, const char *text, uint8_t color, int scale) {
  ENGINE_REQUIRE(rendering && scale > 0);
  for (; *text; ++text) {
    const Glyph *g = glyph(*text);
    int width = glyph_width(g);
    if (g) {
      for (int row = 0; row < 7; ++row) {
        unsigned bits = g->row[row];
        for (int col = 0; col < width;) {
          if (!(bits & (1u << (width - col - 1)))) { ++col; continue; }
          int start = col++;
          while (col < width && (bits & (1u << (width - col - 1)))) ++col;
          gfx_rect(x + start * scale, y + row * scale,
                   (col - start) * scale, scale, color);
        }
      }
    }
    x += (width + 1) * scale;
  }
}
