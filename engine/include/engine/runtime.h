#ifndef ENGINE_RUNTIME_H
#define ENGINE_RUNTIME_H
#include <stdbool.h>
#include <stdint.h>

enum { GFX_WIDTH = 320, GFX_HEIGHT = 240 };
typedef struct { uint32_t value; } GfxSprite;
typedef struct { int x, y, w, h; } GfxRect;
typedef struct { uint8_t key; bool down; } InputEvent;
enum {
  INPUT_ESC = 1, INPUT_ENTER = 28, INPUT_SPACE = 57,
  INPUT_UP = 72, INPUT_LEFT = 75, INPUT_RIGHT = 77, INPUT_DOWN = 80,
  INPUT_A = 30, INPUT_H = 35, INPUT_P = 25, INPUT_S = 31,
  INPUT_BACKSPACE = 14
};
typedef struct {
  int mouse_x, mouse_y, mouse_dx, mouse_dy;
  bool mouse_available, mouse_down, mouse_pressed, mouse_released;
  bool held[128];
  unsigned count;
  InputEvent event[64];
} EngineInput;

typedef struct {
  bool (*load)(const void *args, unsigned size);
  void (*update)(const EngineInput *input);
  void (*render)(uint16_t fraction);
  void (*unload)(void);
} EngineScene;
typedef struct {
  bool (*init)(void);
  void (*update)(const EngineInput *input);
  void (*render)(uint16_t fraction);
  void (*shutdown)(void);
  const EngineScene *scenes;
  unsigned scene_count, initial_scene;
  unsigned tick_hz, max_catchup;
  bool vsync, silent;
  unsigned mixer_channels;
  const char *profile_path;
} EngineGame;

/* The configuration and scene table must remain alive for the entire run. */
int engine_run(const EngineGame *game);
/* The first pending transition wins. Arguments are copied before returning. */
bool engine_transition(unsigned scene, const void *args, unsigned size);
void engine_quit(void);
void engine_fail(const char *message);
#define ENGINE_REQUIRE(condition) do { if (!(condition)) \
  engine_fail(__FILE__ ":" ENGINE_STRING(__LINE__) ": " #condition); \
} while (0)
#define ENGINE_STRING(x) ENGINE_STRING_EXPAND(x)
#define ENGINE_STRING_EXPAND(x) #x

/* Load the single global indexed sprite archive during initialization. */
bool asset_open(const char *path);
GfxSprite asset_sprite(unsigned id);
void asset_residency_hint(GfxSprite sprite, unsigned priority);
void gfx_clip(GfxRect rect);
void gfx_clear(uint8_t color);
void gfx_rect(int x, int y, int w, int h, uint8_t color);
void gfx_outline(int x, int y, int w, int h, uint8_t color);
void gfx_pixel(int x, int y, uint8_t color);
void gfx_line(int x1, int y1, int x2, int y2, uint8_t color);
void gfx_sprite(GfxSprite sprite, int x, int y, bool flip_x, bool flip_y);
/* A 256-entry palette remap applies only to visible source pixels. */
void gfx_sprite_remap(GfxSprite sprite, int x, int y, bool flip_x, bool flip_y,
                      const uint8_t *remap);
int gfx_text_width(const char *text, int scale);
void gfx_text(int x, int y, const char *text, uint8_t color, int scale);
/* Configured from updates and rendered after the game. Sprite 0 hides it. */
void input_cursor(GfxSprite sprite, int hotspot_x, int hotspot_y);
#endif
