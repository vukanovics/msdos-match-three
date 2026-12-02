#include "art_ids.h"
#include "board.h"
#include "engine/clock.h"
#include "engine/runtime.h"
#include "persist.h"
#include "sound.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

enum { MENU, PLAY, SCORES, OVER };
enum { BG = 1, PANEL, RAISED, BORDER, EDGE, FAINT, MUTED, INK, MINT, GOLD,
       ROSE, SHADOW, WELL, LIGHT_GOLD, SKY };
enum { X = 24, Y = 51, TILE = 24, SPAN = SIDE * TILE };
enum { READY, SNAP, REVERSE, POP, FALL, SHUFFLE, LEVEL };
enum { MODAL_NONE, MODAL_OPTIONS, MODAL_PAUSE, MODAL_REPLACE };
enum { RESUME, NEW_GAME };
typedef struct { Mode mode; int action; } PlayArgs;
typedef struct { GfxRect box; const char *label; bool enabled; } Button;
typedef struct { int x, y, dx, dy, age, color; } Particle;

static Settings settings;
static Run run, saves[MODE_COUNT];
static bool saved[MODE_COUNT], io_error;
static Mode mode;
static GfxSprite art[TYPES][5], lock_art;
static uint32_t cosmetic = 0x51d3ab91, time_ticks;
static int menu_focus, score_focus, modal_focus, over_focus, modal;
static int mouse_x, mouse_y;
static int phase, age, duration, row, col, drag_x, drag_y;
static bool dragging, keyboard_drag, axis, paused_from_game;
static Shift move, hint;
static int offset, start_offset, target_offset, repeat_key, repeat_age;
static int hint_ticks, cascade, drop[BOARD_CAPACITY];
static unsigned old_level, popup;
static uint8_t marked[BOARD_CAPACITY];
static Particle particles[80];
static Score records[MAX_SCORES];
static int rank, initial_pos;
static char initials[4];
static bool score_recorded;

static bool inside(GfxRect r, int x, int y) {
  return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static int clamp(int n, int lo, int hi) {
  return n < lo ? lo : n > hi ? hi : n;
}

static void center(int x, int y, const char *text, int color, int scale) {
  gfx_text(x - gfx_text_width(text, scale) / 2, y, text, color, scale);
}

static void shadow_text(int x, int y, const char *text, int color, int scale) {
  center(x + scale, y + scale, text, SHADOW, scale);
  center(x, y, text, color, scale);
}

static void box(GfxRect r, int fill, int border) {
  gfx_rect(r.x, r.y, r.w, r.h, fill);
  gfx_outline(r.x, r.y, r.w, r.h, border);
}

static void plate(GfxRect r) {
  gfx_rect(r.x + 3, r.y + 4, r.w, r.h, SHADOW);
  box(r, PANEL, BORDER);
  gfx_rect(r.x + 1, r.y + 1, r.w - 2, 1, EDGE);
}

static void button(const Button *b, bool selected) {
  GfxRect r = b->box;
  gfx_rect(r.x + 2, r.y + 2, r.w, r.h, SHADOW);
  box(r, !b->enabled ? PANEL : selected ? BORDER : RAISED,
      selected && b->enabled ? MINT : EDGE);
  center(r.x + r.w / 2, r.y + (r.h - 7) / 2,
         b->label, !b->enabled ? FAINT : selected ? INK : MUTED, 1);
}

static void buttons(const Button *items, int count, int focus) {
  for (int i = 0; i < count; ++i) button(&items[i], focus == i);
}

static bool key_pressed(const EngineInput *input, int key) {
  for (unsigned i = 0; i < input->count; ++i)
    if (input->event[i].down && input->event[i].key == key) return true;
  return false;
}

static int choose(const EngineInput *input, const Button *items, int count,
                  int *focus) {
  if (input->mouse_dx || input->mouse_dy || input->mouse_pressed) {
    for (int i = 0; i < count; ++i)
      if (items[i].enabled && inside(items[i].box, mouse_x, mouse_y)) {
        *focus = i;
        if (input->mouse_pressed) { sound_effect(FX_MENU); return i; }
      }
  }
  int step = key_pressed(input, INPUT_UP) || key_pressed(input, INPUT_LEFT) ? -1 :
             key_pressed(input, INPUT_DOWN) || key_pressed(input, INPUT_RIGHT) ? 1 : 0;
  if (step) {
    for (int i = 0; i < count; ++i) {
      *focus = (*focus + step + count) % count;
      if (items[*focus].enabled) { sound_effect(FX_SELECT); break; }
    }
  }
  if ((key_pressed(input, INPUT_ENTER) || key_pressed(input, INPUT_SPACE)) &&
      items[*focus].enabled) { sound_effect(FX_MENU); return *focus; }
  return -1;
}

static void wallpaper(void) {
  gfx_clear(BG);
  for (int y = 8; y < 240; y += 12)
    for (int x = 8 + (y % 24) / 2; x < 320; x += 12)
      gfx_rect(x, y, 2, 1, PANEL);
  gfx_rect(0, 232, 320, 8, SHADOW);
}

static void scene_title(const char *title, const char *detail) {
  wallpaper();
  shadow_text(160, 16, title, MINT, 2);
  center(160, 38, detail, MUTED, 1);
}

static void refresh_saves(void) {
  for (int i = 0; i < MODE_COUNT; ++i) saved[i] = run_read(i, &saves[i]);
}

static void store_run(void) {
  if (run_write(mode, &run)) {
    saves[mode] = run;
    saved[mode] = true;
    io_error = false;
  } else {
    io_error = true;
  }
}

static void begin_game(int action) {
  PlayArgs args = {mode, action};
  engine_transition(PLAY, &args, sizeof args);
}

static void title_menu(void) { engine_transition(MENU, NULL, 0); }

static const char *mode_name(Mode value) {
  return value == CLASSIC ? "CLASSIC" : "ENDLESS";
}

static void menu_items(Button items[5]) {
  items[0] = (Button){{83,115,154,16}, saved[mode] ? "CONTINUE RUN" : "START RUN",
                       true};
  items[1] = (Button){{83,134,154,16}, "NEW RUN", saved[mode]};
  items[2] = (Button){{83,153,154,16}, "HIGH SCORES", true};
  items[3] = (Button){{83,172,154,16}, "SETTINGS", true};
  items[4] = (Button){{83,191,154,16}, "EXIT TO DOS", true};
}

static const Button mode_items[] = {
  {{83, 87, 75, 19}, "CLASSIC", true},
  {{162, 87, 75, 19}, "ENDLESS", true}
};

static void options_open(bool gameplay) {
  modal = MODAL_OPTIONS;
  modal_focus = 0;
  paused_from_game = gameplay;
}

static int options_value(int index) {
  switch (index) {
    case 0: return settings.master;
    case 1: return settings.music;
    case 2: return settings.effects;
    case 3: return settings.fast;
    default: return settings.sensitivity;
  }
}

static void options_set(int index, int value) {
  switch (index) {
    case 0: settings.master = clamp(value, 0, SETTINGS_MAX); break;
    case 1: settings.music = clamp(value, 0, SETTINGS_MAX); break;
    case 2: settings.effects = clamp(value, 0, SETTINGS_MAX); break;
    case 3: settings.fast = clamp(value, 0, 1); break;
    case 4: settings.sensitivity = clamp(value, 1, SETTINGS_MAX); break;
  }
  sound_settings(&settings);
}

static void options_update(const EngineInput *input) {
  if (key_pressed(input, INPUT_ESC) ||
      (modal_focus == 5 && key_pressed(input, INPUT_ENTER)) ||
      (input->mouse_pressed && inside((GfxRect){115,174,90,17}, mouse_x, mouse_y))) {
    io_error = !settings_write(&settings);
    modal = paused_from_game ? MODAL_PAUSE : MODAL_NONE;
    modal_focus = 0;
    return;
  }
  if (key_pressed(input, INPUT_UP)) modal_focus = (modal_focus + 5) % 6;
  if (key_pressed(input, INPUT_DOWN)) modal_focus = (modal_focus + 1) % 6;
  if (input->mouse_pressed) {
    for (int i = 0; i < 5; ++i) {
      int y = 83 + i * 17;
      if (!inside((GfxRect){75,y,170,15}, mouse_x, mouse_y)) continue;
      modal_focus = i;
      if (mouse_x >= 174)
        options_set(i, i == 3 ? !settings.fast :
                    clamp((mouse_x - 174 + 3) / 6, 0, 10));
    }
  }
  if (modal_focus == 5) return;
  int direction = key_pressed(input, INPUT_RIGHT) ? 1 :
                  key_pressed(input, INPUT_LEFT) ? -1 : 0;
  if (direction) options_set(modal_focus, options_value(modal_focus) + direction);
}

static void options_render(void) {
  static const char *labels[] = {"MASTER VOLUME","MUSIC VOLUME","EFFECTS VOLUME",
                                 "ANIMATION","MOUSE SPEED"};
  plate((GfxRect){67,54,186,147});
  center(160,66,"SETTINGS",MINT,1);
  for (int i = 0; i < 5; ++i) {
    int y = 83 + i * 17;
    bool focus = modal_focus == i;
    if (focus) gfx_rect(74,y,172,15,BORDER);
    gfx_text(80,y + 4,labels[i],focus ? INK : MUTED,1);
    if (i == 3) gfx_text(175,y + 4,settings.fast ? "FAST" : "NORMAL",MINT,1);
    else {
      for (int k = 0; k < 10; ++k)
        gfx_rect(175 + k * 6,y + 4,4,7,k < options_value(i) ? MINT : EDGE);
    }
  }
  const Button back = {{115,174,90,17},"DONE",true};
  button(&back,modal_focus == 5);
}

static const Button replace_items[] = {
  {{84,132,71,18},"KEEP RUN",true},
  {{165,132,71,18},"REPLACE",true}
};
static bool menu_load(const void *args, unsigned size) {
  (void)args;
  (void)size;
  refresh_saves();
  menu_focus = -1;
  modal = MODAL_NONE;
  return true;
}

static void menu_update(const EngineInput *input) {
  if (modal == MODAL_OPTIONS) {
    options_update(input);
    return;
  }
  if (modal == MODAL_REPLACE) {
    int selected = choose(input, replace_items, 2, &modal_focus);
    if (selected == 0 || key_pressed(input, INPUT_ESC)) modal = MODAL_NONE;
    if (selected == 1) begin_game(NEW_GAME);
    return;
  }
  for (int i = 0; i < MODE_COUNT; ++i) {
    if (input->mouse_pressed && inside(mode_items[i].box, mouse_x, mouse_y)) {
      mode = i;
      menu_focus = -1;
      return;
    }
  }
  if (key_pressed(input, INPUT_ESC)) {
    engine_quit();
    return;
  }
  if (key_pressed(input, INPUT_LEFT) || key_pressed(input, INPUT_RIGHT)) {
    mode = mode == CLASSIC ? ENDLESS : CLASSIC;
    if (menu_focus == 1 && !saved[mode]) menu_focus = 0;
    return;
  }
  Button items[5];
  menu_items(items);
  if (menu_focus < 0) menu_focus = 0;
  switch (choose(input, items, 5, &menu_focus)) {
    case 0: begin_game(saved[mode] ? RESUME : NEW_GAME); break;
    case 1: modal = MODAL_REPLACE; modal_focus = 0; break;
    case 2: engine_transition(SCORES, NULL, 0); break;
    case 3: options_open(false); break;
    case 4: engine_quit(); break;
  }
}

static void menu_render(uint16_t fraction) {
  (void)fraction;
  wallpaper();
  shadow_text(160,17,"SLIME SHIFT",MINT,3);
  for (int i = 0; i < TYPES; ++i) {
    int hop = (time_ticks / 6 + i * 3) % 33;
    int y = 52 - (hop < 6 ? 5 - (hop > 2 ? hop - 2 : 2 - hop) : 0);
    gfx_sprite(art[i][hop == 0 ? 1 : 0],78 + i * 28,y,false,false);
  }
  buttons(mode_items,2,mode);
  Button items[5];
  menu_items(items);
  buttons(items,5,menu_focus < 0 ? 0 : menu_focus);
  center(160,219,io_error ? "COULD NOT WRITE DATA" :
         mode == CLASSIC ? "LOCKS AND LIMITED RESHUFFLES" : "UNLIMITED RESHUFFLES",
         io_error ? ROSE : MUTED,1);
  if (modal == MODAL_OPTIONS) options_render();
  if (modal == MODAL_REPLACE) {
    plate((GfxRect){70,92,180,67});
    center(160,104,"REPLACE SAVED RUN?",GOLD,1);
    center(160,118,"THE CURRENT RUN WILL BE LOST.",MUTED,1);
    buttons(replace_items,2,modal_focus);
  }
}

static void enter_phase(int next, int ticks) {
  phase = next;
  age = 0;
  duration = settings.fast ? (ticks + 1) / 2 : ticks;
}

static int rounded_shift(int pixels) {
  return pixels < 0 ? -((-pixels + TILE / 2) / TILE)
                    : (pixels + TILE / 2) / TILE;
}

static void cancel_move(void) {
  dragging = keyboard_drag = false;
  axis = false;
  hint_ticks = 0;
  if (!offset) return;
  start_offset = offset;
  target_offset = 0;
  enter_phase(REVERSE, 9);
}

static void confirm_move(void) {
  dragging = keyboard_drag = axis = false;
  if (!offset) return;
  move.delta = rounded_shift(offset);
  start_offset = offset;
  target_offset = move.delta * TILE;
  sound_effect(FX_SNAP);
  enter_phase(SNAP, 7);
}

static void hint_show(void) {
  if (board_hint(&run.board, &hint)) {
    hint_ticks = 115;
    sound_effect(FX_SELECT);
  }
}

static void emit(int index) {
  int spawned = 0;
  for (unsigned i = 0; i < sizeof particles / sizeof *particles && spawned < 5; ++i) {
    Particle *p = &particles[i];
    if (p->age) continue;
    *p = (Particle){
      (X + index % SIDE * TILE + 12) * 16,
      (Y + index / SIDE * TILE + 12) * 16,
      (int)random_below(&cosmetic,65) - 32,
      -(int)random_below(&cosmetic,37) - 12, 18,
      18 + (run.board.cell[index] & ~LOCK) * 5
    };
    ++spawned;
  }
}

static bool match_start(void) {
  Match match = board_match(&run.board, marked);
  if (!match.removed) return false;
  ++cascade;
  sound_effect(FX_MATCH + clamp(cascade - 1, 0, 3));
  uint64_t sum = (uint64_t)match.points * cascade + run.score;
  run.score = sum > UINT32_MAX ? UINT32_MAX : sum;
  popup = match.points * cascade;
  unsigned room = UINT32_MAX - run.removed;
  run.removed += room < match.removed ? room : match.removed;
  for (int i = 0; i < CELLS; ++i) if (marked[i]) emit(i);
  enter_phase(POP, 15);
  return true;
}

static void stable(void) {
  if (!board_hint(&run.board, NULL)) {
    if (mode == CLASSIC && !run.reshuffles) {
      io_error = !run_write(mode, NULL);
      saved[mode] = false;
      engine_transition(OVER, NULL, 0);
      return;
    }
    if (mode == CLASSIC) --run.reshuffles;
    board_shuffle(&run.board, &run.random);
    store_run();
    sound_effect(FX_SHUFFLE);
    enter_phase(SHUFFLE, 16);
  } else {
    store_run();
    if (old_level != run.level) {
      sound_effect(FX_LEVEL);
      enter_phase(LEVEL, 44);
    }
    else enter_phase(READY, 0);
  }
}

static void finish_cascade(void) {
  run.level = 1 + run.removed / REMOVALS_PER_LEVEL;
  if (mode == CLASSIC && run.level > old_level) {
    unsigned extra = run.level / 5 - old_level / 5;
    run.reshuffles = clamp(run.reshuffles + extra, 0, 3);
    unsigned additions = run.level / 2 - old_level / 2;
    for (unsigned i = 0; i < additions; ++i)
      if (!board_add_lock(&run.board, &run.random)) break;
  }
  stable();
}

static void animation_tick(void) {
  for (unsigned i = 0; i < sizeof particles / sizeof *particles; ++i) {
    Particle *p = &particles[i];
    if (!p->age) continue;
    p->x += p->dx;
    p->y += p->dy;
    p->dy += 4;
    --p->age;
  }
  if (hint_ticks) --hint_ticks;
  if (phase == READY || ++age < duration) return;
  switch (phase) {
    case SNAP: {
      Board previous = run.board;
      offset = target_offset;
      if (move.delta % SIDE && board_can_shift(&run.board, move)) {
        board_shift(&run.board, move);
        old_level = run.level;
        cascade = 0;
        if (match_start()) {
          offset = 0;
          return;
        }
        run.board = previous;
      }
      start_offset = offset;
      target_offset = 0;
      sound_effect(FX_INVALID);
      enter_phase(REVERSE, 11);
      break;
    }
    case REVERSE: offset = 0; enter_phase(READY, 0); break;
    case POP: board_drop(&run.board, marked, drop, &run.random);
              enter_phase(FALL, 16); break;
    case FALL: if (!match_start()) finish_cascade(); break;
    case SHUFFLE:
      if (old_level != run.level) sound_effect(FX_LEVEL);
      enter_phase(old_level == run.level ? READY : LEVEL, 44);
      break;
    case LEVEL: enter_phase(READY, 0); break;
  }
}

static void arrow(int key) {
  int dx = (key == INPUT_RIGHT) - (key == INPUT_LEFT);
  int dy = (key == INPUT_DOWN) - (key == INPUT_UP);
  if (keyboard_drag) {
    if (!axis || (!!dy == move.column)) {
      Shift candidate = {dy != 0, dy ? col : row, 0};
      if (!board_can_shift(&run.board,candidate)) { sound_effect(FX_INVALID); return; }
      move = candidate;
      axis = true;
      offset += (dx + dy) * TILE;
      if (offset >= SPAN || offset <= -SPAN) offset %= SPAN;
    }
  } else {
    col = (col + dx + SIDE) % SIDE;
    row = (row + dy + SIDE) % SIDE;
  }
  hint_ticks = 0;
  sound_effect(FX_SELECT);
}

static bool arrow_key(int key) {
  return key == INPUT_LEFT || key == INPUT_RIGHT ||
         key == INPUT_UP || key == INPUT_DOWN;
}

static void mouse_board(const EngineInput *input) {
  if (!input->mouse_available || keyboard_drag) return;
  if (input->mouse_pressed && inside((GfxRect){X,Y,SPAN,SPAN},mouse_x,mouse_y)) {
    col = (mouse_x - X) / TILE;
    row = (mouse_y - Y) / TILE;
    drag_x = mouse_x;
    drag_y = mouse_y;
    dragging = true;
    sound_effect(FX_SELECT);
    axis = false;
    hint_ticks = 0;
  }
  if (!dragging) return;
  int dx = mouse_x - drag_x, dy = mouse_y - drag_y;
  int abs_x = dx < 0 ? -dx : dx;
  int abs_y = dy < 0 ? -dy : dy;
  if (!axis && (abs_x >= 4 || abs_y >= 4)) {
    axis = true;
    move = (Shift){abs_y > abs_x, abs_y > abs_x ? col : row, 0};
  }
  if (axis && board_can_shift(&run.board,move)) {
    offset = ((move.column ? dy : dx) * settings.sensitivity / 5) % SPAN;
  }
  if (input->mouse_released || !input->mouse_down) confirm_move();
}

static const Button play_items[] = {
  {{190,165,106,16},"HINT",true},
  {{190,186,106,16},"PAUSE",true}
};
static const Button pause_items[] = {
  {{101,98,118,18},"RESUME",true},
  {{101,120,118,18},"SETTINGS",true},
  {{101,142,118,18},"MAIN MENU",true}
};

static bool play_load(const void *args, unsigned size) {
  if (size != sizeof(PlayArgs)) return false;
  PlayArgs request;
  memcpy(&request,args,size);
  mode = request.mode;
  if (request.action == RESUME && saved[mode]) run = saves[mode];
  else {
    run = (Run){.level = 1, .reshuffles = mode == CLASSIC ? 3 : 0};
    run.random = (uint32_t)time(NULL) ^ clock_us() ^ random_below(&cosmetic,UINT32_MAX);
    board_new(&run.board,&run.random);
    store_run();
  }
  row = col = 2;
  age = offset = hint_ticks = repeat_key = 0;
  dragging = keyboard_drag = axis = false;
  memset(particles,0,sizeof particles);
  modal = MODAL_NONE;
  enter_phase(READY,0);
  return true;
}

static void play_update(const EngineInput *input) {
  if (modal == MODAL_OPTIONS) {
    options_update(input);
    return;
  }
  if (modal == MODAL_PAUSE) {
    int item = choose(input,pause_items,3,&modal_focus);
    if (item == 0 || key_pressed(input,INPUT_ESC) || key_pressed(input,INPUT_P))
      modal = MODAL_NONE;
    if (item == 1) options_open(true);
    if (item == 2) title_menu();
    return;
  }
  if (key_pressed(input,INPUT_ESC)) {
    if (dragging || keyboard_drag) {
      cancel_move();
      return;
    }
    modal = MODAL_PAUSE;
    modal_focus = 0;
    return;
  }
  if (key_pressed(input,INPUT_P) ||
      (input->mouse_pressed && inside(play_items[1].box,mouse_x,mouse_y))) {
    if (dragging || keyboard_drag) cancel_move();
    modal = MODAL_PAUSE;
    modal_focus = 0;
    return;
  }
  animation_tick();
  if (phase != READY) return;
  if (!dragging && !keyboard_drag &&
      (key_pressed(input,INPUT_H) ||
       (input->mouse_pressed && inside(play_items[0].box,mouse_x,mouse_y))))
    hint_show();
  mouse_board(input);
  if (dragging || phase != READY) return;
  bool pressed_arrow = false;
  for (unsigned i = 0; i < input->count; ++i) {
    InputEvent event = input->event[i];
    if (event.key == INPUT_SPACE) {
      if (event.down) {
        keyboard_drag = true;
        axis = false;
      } else if (keyboard_drag) {
        confirm_move();
        if (phase != READY) break;
      }
    } else if (arrow_key(event.key) && event.down) {
      arrow(event.key);
      repeat_key = event.key;
      repeat_age = 0;
      pressed_arrow = true;
    }
  }
  if (keyboard_drag && !input->held[INPUT_SPACE]) confirm_move();
  if (phase == READY && repeat_key && input->held[repeat_key] && !pressed_arrow) {
    if (++repeat_age >= 16 && (repeat_age - 16) % 5 == 0) arrow(repeat_key);
  }
}

static int tween(int from, int to, int tick) {
  return from + (to - from) * tick / 256;
}

static void tile_draw(int value, int x, int y, int index, bool moving, bool pop) {
  int kind = value & ~LOCK;
  unsigned blink = (time_ticks + index * 13 + kind * 11) % (91 + kind * 12);
  int face = moving || pop ? 4 : blink < 6 ? 1 : 0;
  if (!face && mouse_y > y - 20 && mouse_y < y + 44) {
    if (mouse_x > x + 21 && mouse_x < x + 62) face = 3;
    else if (mouse_x < x + 3 && mouse_x > x - 38) face = 2;
  }
  if (pop && age * 2 >= duration && (age & 2)) return;
  if (pop && age * 2 >= duration) y -= 3;
  gfx_sprite(art[kind][face],x,y,false,false);
  if (value & LOCK) gfx_sprite(lock_art,x + 16,y + 1,false,false);
}

static void hint_render(void) {
  if (!hint_ticks) return;
  int x = hint.column ? X + hint.line * TILE : X;
  int y = hint.column ? Y : Y + hint.line * TILE;
  int color = (hint_ticks / 8) & 1 ? GOLD : LIGHT_GOLD;
  gfx_outline(x,y,hint.column ? TILE : SPAN,hint.column ? SPAN : TILE,color);
  char text[20];
  snprintf(text,sizeof text,"%s %d",
           hint.column ? (hint.delta < 0 ? "UP" : "DOWN") :
                         (hint.delta < 0 ? "LEFT" : "RIGHT"),
           hint.delta < 0 ? -hint.delta : hint.delta);
  center(96,209,text,color,1);
}

static void board_render(uint16_t fraction) {
  plate((GfxRect){17,44,158,158});
  gfx_rect(X,Y,SPAN,SPAN,WELL);
  for (int r = 0; r < SIDE; ++r) {
    for (int c = 0; c < SIDE; ++c) {
      gfx_rect(X+c*TILE,Y+r*TILE,TILE-1,TILE-1,(c+r)&1 ? PANEL : RAISED);
    }
  }
  bool moving = offset || phase == REVERSE || phase == SNAP;
  int slide = offset, progress = 0;
  if (duration) progress = clamp((age * 256 + (fraction >> 8)) / duration,0,256);
  if (phase == REVERSE || phase == SNAP) slide = tween(start_offset,target_offset,progress);
  gfx_clip((GfxRect){X,Y,SPAN,SPAN});
  for (int i = 0; i < CELLS; ++i) {
    int r = i / SIDE, c = i % SIDE;
    int x = c * TILE, y = r * TILE;
    bool shifted = moving && (move.column ? c == move.line : r == move.line);
    if (shifted) {
      int *pos = move.column ? &y : &x;
      *pos = (*pos + slide + SPAN) % SPAN;
    }
    if (phase == FALL) y -= drop[i] * TILE * (256 - progress * progress / 256) / 256;
    if (phase == SHUFFLE && (progress < 72 || (i + age) % 8 >= progress / 32))
      continue;
    bool pop = phase == POP && marked[i];
    tile_draw(run.board.cell[i],X+x,Y+y,i,shifted,pop);
    if (shifted && (move.column ? y : x) > SPAN - TILE)
      tile_draw(run.board.cell[i],X+x-(move.column ? 0 : SPAN),
                Y+y-(move.column ? SPAN : 0),i,true,false);
  }
  for (unsigned i = 0; i < sizeof particles / sizeof *particles; ++i) {
    const Particle *p = &particles[i];
    if (p->age) gfx_rect(p->x / 16,p->y / 16,p->age > 7 ? 2 : 1,2,p->color);
  }
  gfx_clip((GfxRect){0,0,320,240});
  if (phase == READY && !dragging) {
    bool selecting_lock = keyboard_drag && run.board.cell[row*SIDE+col] & LOCK;
    gfx_outline(X+col*TILE,Y+row*TILE,TILE,TILE,selecting_lock ? ROSE : MINT);
  }
  if (phase == POP || phase == FALL) {
    char value[30];
    snprintf(value,sizeof value,"+%u  X%d",popup,cascade);
    center(96,208,value,GOLD,1);
  } else if (phase == SHUFFLE) center(96,208,"RESHUFFLING",GOLD,1);
  else if (phase == LEVEL) {
    box((GfxRect){38,111,116,23},PANEL,GOLD);
    center(96,119,"LEVEL UP",GOLD,1);
  } else hint_render();
}

static void stat(int y, const char *label, uint32_t value) {
  char text[16];
  snprintf(text,sizeof text,"%lu",(unsigned long)value);
  gfx_text(198,y,label,MUTED,1);
  gfx_text(198,y+11,text,INK,strlen(text) > 8 ? 1 : 2);
}

static void play_render(uint16_t fraction) {
  wallpaper();
  gfx_text(18,17,"SLIME SHIFT",MINT,2);
  gfx_text(295-gfx_text_width(mode_name(mode),1),22,mode_name(mode),GOLD,1);
  gfx_rect(18,36,278,1,EDGE);
  board_render(fraction);
  plate((GfxRect){190,44,106,111});
  stat(52,"SCORE",run.score);
  stat(84,"LEVEL",run.level);
  int filled = (run.removed % REMOVALS_PER_LEVEL) * 90 / REMOVALS_PER_LEVEL;
  gfx_rect(198,113,90,4,SHADOW);
  gfx_rect(198,113,filled,4,MINT);
  gfx_text(198,126,"RESHUFFLES",MUTED,1);
  if (mode == ENDLESS) gfx_text(198,139,"UNLIMITED",MINT,1);
  else {
    for (unsigned i = 0; i < 3; ++i)
      gfx_rect(198 + i*13,137,9,7,i < run.reshuffles ? GOLD : EDGE);
  }
  buttons(play_items,2,inside(play_items[0].box,mouse_x,mouse_y) ? 0 :
                       inside(play_items[1].box,mouse_x,mouse_y) ? 1 : -1);
  center(160,221,io_error ? "COULD NOT WRITE DATA" :
         "DRAG OR HOLD SPACE + ARROWS   H HINT   P PAUSE",io_error ? ROSE : MUTED,1);
  if (modal == MODAL_OPTIONS) options_render();
  if (modal == MODAL_PAUSE) {
    plate((GfxRect){85,67,150,105});
    center(160,80,"PAUSED",MINT,1);
    buttons(pause_items,3,modal_focus);
  }
}

static const Button score_items[] = {
  {{72,51,85,16},"CLASSIC",true},
  {{163,51,85,16},"ENDLESS",true},
  {{108,203,104,16},"MAIN MENU",true}
};

static bool scores_load(const void *args, unsigned size) {
  (void)args;
  (void)size;
  scores_read(mode,records);
  score_focus = mode;
  return true;
}

static void scores_update(const EngineInput *input) {
  int item = choose(input,score_items,3,&score_focus);
  if (item == 2 || key_pressed(input,INPUT_ESC)) title_menu();
  if (item == CLASSIC || item == ENDLESS) {
    mode = item;
    scores_read(mode,records);
  }
}

static void scores_render(uint16_t fraction) {
  (void)fraction;
  scene_title("HIGH SCORES",mode_name(mode));
  buttons(score_items,3,score_focus);
  plate((GfxRect){65,75,190,120});
  gfx_text(76,82,"RANK   NAME         SCORE  LV",MINT,1);
  for (int i = 0; i < MAX_SCORES; ++i) {
    int y = 94 + i*9;
    char text[18];
    snprintf(text,sizeof text,"%2d",i+1);
    if (i % 2 == 0) gfx_rect(72,y-1,176,9,RAISED);
    gfx_text(78,y,text,i == 0 ? GOLD : MUTED,1);
    if (!records[i].score) continue;
    gfx_text(115,y,records[i].initials,INK,1);
    snprintf(text,sizeof text,"%lu",(unsigned long)records[i].score);
    gfx_text(204-gfx_text_width(text,1),y,text,INK,1);
    snprintf(text,sizeof text,"%u",records[i].level);
    gfx_text(243-gfx_text_width(text,1),y,text,MUTED,1);
  }
}

static const Button over_items[] = {
  {{84,179,71,17},"SCORES",true},{{165,179,71,17},"MAIN MENU",true}
};
static const Button record_button = {{115,157,90,17},"SAVE SCORE",true};
static const uint8_t letter_keys[] = {
  30,48,46,32,18,33,34,35,23,36,37,38,50,49,24,25,16,19,31,20,22,47,17,45,21,44
};

static bool over_load(const void *args, unsigned size) {
  (void)args;
  (void)size;
  scores_read(mode,records);
  rank = scores_rank(records,run.score);
  memcpy(initials,"AAA",4);
  initial_pos = over_focus = 0;
  score_recorded = rank < 0;
  return true;
}

static void over_update(const EngineInput *input) {
  if (!score_recorded) {
    bool click = input->mouse_pressed && inside(record_button.box,mouse_x,mouse_y);
    if (key_pressed(input,INPUT_ENTER) || click) {
      Score entry = {.score=run.score,.level=run.level};
      memcpy(entry.initials,initials,4);
      Score next[MAX_SCORES];
      memcpy(next,records,sizeof next);
      scores_insert(next,rank,&entry);
      if (scores_write(mode,next)) {
        memcpy(records,next,sizeof records);
        score_recorded = true;
        io_error = false;
      } else io_error = true;
      return;
    }
    if (key_pressed(input,INPUT_ESC)) { score_recorded = true; return; }
    if (key_pressed(input,INPUT_LEFT) || key_pressed(input,INPUT_BACKSPACE))
      initial_pos = (initial_pos + 2) % 3;
    if (key_pressed(input,INPUT_RIGHT)) initial_pos = (initial_pos + 1) % 3;
    int change = (int)key_pressed(input,INPUT_UP) - key_pressed(input,INPUT_DOWN);
    for (int i = 0; i < 3; ++i) {
      if (input->mouse_pressed && inside((GfxRect){123 + i*25,116,23,34},mouse_x,mouse_y)) {
        initial_pos = i;
        change = mouse_y < 133 ? 1 : -1;
      }
    }
    initials[initial_pos] = 'A' + (initials[initial_pos] - 'A' + change + 26) % 26;
    for (unsigned j = 0; j < input->count; ++j) {
      if (!input->event[j].down) continue;
      for (int i = 0; i < 26; ++i)
        if (letter_keys[i] == input->event[j].key) {
          initials[initial_pos] = 'A' + i;
          initial_pos = (initial_pos + 1) % 3;
        }
    }
    return;
  }
  int action = choose(input,over_items,2,&over_focus);
  if (action == 0) engine_transition(SCORES,NULL,0);
  if (action == 1 || key_pressed(input,INPUT_ESC)) title_menu();
}

static void over_render(uint16_t fraction) {
  (void)fraction;
  scene_title("RUN COMPLETE","NO RESHUFFLES LEFT");
  plate((GfxRect){72,57,176,152});
  char text[38];
  snprintf(text,sizeof text,"SCORE %lu   LEVEL %u",(unsigned long)run.score,run.level);
  center(160,71,text,INK,1);
  if (!score_recorded) {
    center(160,94,"ENTER YOUR INITIALS",GOLD,1);
    for (int i = 0; i < 3; ++i) {
      char letter[] = {initials[i],0};
      box((GfxRect){123+i*25,115,23,35},RAISED,
          i == initial_pos ? MINT : BORDER);
      center(134+i*25,126,letter,INK,2);
    }
    button(&record_button,true);
  } else {
    for (int i = 0; i < TYPES; ++i) gfx_sprite(art[i][1],88+i*24,111,false,false);
    buttons(over_items,2,over_focus);
  }
  if (io_error) center(160,218,"COULD NOT WRITE DATA",ROSE,1);
}

static bool game_init(void) {
  if (!asset_open("SLIME.DAT")) engine_fail("could not load SLIME.DAT");
  static const unsigned ids[TYPES][5] = {
    {ART_MOSS_IDLE,ART_MOSS_BLINK,ART_MOSS_LEFT,ART_MOSS_RIGHT,ART_MOSS_DRAG},
    {ART_DOZE_IDLE,ART_DOZE_BLINK,ART_DOZE_LEFT,ART_DOZE_RIGHT,ART_DOZE_DRAG},
    {ART_EMBER_IDLE,ART_EMBER_BLINK,ART_EMBER_LEFT,ART_EMBER_RIGHT,ART_EMBER_DRAG},
    {ART_ZEST_IDLE,ART_ZEST_BLINK,ART_ZEST_LEFT,ART_ZEST_RIGHT,ART_ZEST_DRAG},
    {ART_WISP_IDLE,ART_WISP_BLINK,ART_WISP_LEFT,ART_WISP_RIGHT,ART_WISP_DRAG},
    {ART_BUBBLE_IDLE,ART_BUBBLE_BLINK,ART_BUBBLE_LEFT,ART_BUBBLE_RIGHT,ART_BUBBLE_DRAG}
  };
  for (int kind = 0; kind < TYPES; ++kind)
    for (int i = 0; i < 5; ++i) art[kind][i] = asset_sprite(ids[kind][i]);
  lock_art = asset_sprite(ART_LOCK);
  asset_residency_hint(lock_art, 1);
  input_cursor(asset_sprite(ART_CURSOR),1,1);
  settings_read(&settings);
  sound_settings(&settings);
  return true;
}

static void game_update(const EngineInput *input) {
  ++time_ticks;
  sound_tick();
  mouse_x = input->mouse_available ? input->mouse_x : -1;
  mouse_y = input->mouse_available ? input->mouse_y : -1;
}

int main(int argc, char **argv) {
  static const EngineScene scenes[] = {
    {menu_load,menu_update,menu_render,NULL}, {play_load,play_update,play_render,NULL},
    {scores_load,scores_update,scores_render,NULL}, {over_load,over_update,over_render,NULL}
  };
  EngineGame game = {
    .init=game_init,.update=game_update,.scenes=scenes,
    .scene_count=sizeof scenes / sizeof *scenes,.initial_scene=MENU,.vsync=true
  };
  for (int i = 1; i < argc; ++i) {
    if (!strcmp(argv[i], "--silent")) game.silent = true;
    else if (!strcmp(argv[i], "--profile")) game.profile_path = "SLIME.LOG";
    else if (!strcmp(argv[i], "--no-vsync")) game.vsync = false;
    else {
      puts("Usage: SLIME [--silent] [--profile] [--no-vsync]");
      return 1;
    }
  }
  return engine_run(&game);
}
