#include "art_ids.h"
#include "engine/audio.h"
#include "engine/runtime.h"
#include "vga/vga.h"

#include <stdio.h>
#include <string.h>

static GfxSprite slime;
static unsigned stage;
static bool audio_expected;

static bool init(void) {
  if (!asset_open("SLIME.DAT")) return false;
  slime = asset_sprite(ART_MOSS_IDLE);
  asset_residency_hint(slime,1);
  ENGINE_REQUIRE(audio_available() == audio_expected);
  return true;
}

static bool load(const void *args, unsigned size) {
  ENGINE_REQUIRE(stage == 2 && size == 1 && *(const char *)args == 'X');
  stage = 3;
  return true;
}

static void render(uint16_t fraction) {
  (void)fraction;
  uint8_t identity[256];
  for (unsigned i = 0; i < 256; ++i) identity[i] = i;
  gfx_clear(1);
  for (int i = 0; i < 4; ++i) gfx_sprite(slime,16 + i*32 + i,16,false,false);
  gfx_clip((GfxRect){8,58,16,16});
  gfx_sprite(slime,4,54,false,false);
  gfx_clip((GfxRect){40,58,16,16});
  gfx_sprite_remap(slime,36,54,false,false,identity);
  gfx_clip((GfxRect){0,0,320,240});
  gfx_sprite(slime,80,54,true,true);
  gfx_outline(10,100,10,10,11);
  gfx_line(70,100,77,107,12);
  gfx_text(110,100,"A",8,1);
  stage = 1;
}

static void update(const EngineInput *input) {
  (void)input;
  if (stage != 1) return;
  set_draw_page(19200);
  ENGINE_REQUIRE(read_pixel(0,0) == 1 && read_pixel(10,100) == 11);
  ENGINE_REQUIRE(read_pixel(11,101) == 1 && read_pixel(74,104) == 12);
  ENGINE_REQUIRE(read_pixel(111,100) == 8);
  for (int y = 0; y < 24; ++y) for (int x = 0; x < 24; ++x) {
    uint8_t expected = read_pixel(16+x,16+y);
    for (int i = 1; i < 4; ++i)
      ENGINE_REQUIRE(read_pixel(16+i*33+x,16+y) == expected);
    ENGINE_REQUIRE(read_pixel(80+23-x,54+23-y) == expected);
    ENGINE_REQUIRE(read_pixel(4+x,54+y) == read_pixel(36+x,54+y));
    if (x < 4 || x >= 20 || y < 4 || y >= 20)
      ENGINE_REQUIRE(read_pixel(4+x,54+y) == 1);
  }
  char arg = 'X';
  ENGINE_REQUIRE(engine_transition(1,&arg,1));
  arg = 'Y';
  ENGINE_REQUIRE(!engine_transition(0,NULL,0));
  stage = 2;
}

static void next(const EngineInput *input) {
  (void)input;
  static unsigned ticks;
  if (++ticks == 1) {
    static const uint8_t wave[] = {128,148,128,108};
    AudioChannel channel = audio_play((AudioClip){wave,sizeof wave},1,64,true);
    ENGINE_REQUIRE(channel.value && audio_volume(channel,50));
  }
  if (ticks == 30) engine_quit();
}

int main(int argc, char **argv) {
  audio_expected = argc > 1 && !strcmp(argv[1],"audio");
  static const EngineScene scenes[] = {
    {.update=update,.render=render}, {.load=load,.update=next}
  };
  const EngineGame game = {
    .init=init,.scenes=scenes,.scene_count=2,.vsync=true,.profile_path="VERIFY.LOG"
  };
  int result = engine_run(&game);
  if (result || stage != 3) return 1;
  FILE *passed = fopen("PASSED.TXT","w");
  if (!passed) return 1;
  fputs("Slime DOS renderer, scene lifecycle and audio: passed\n",passed);
  return fclose(passed) != 0;
}
