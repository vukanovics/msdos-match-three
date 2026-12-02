#include "engine/audio.h"

#include <ctype.h>
#include <dpmi.h>
#include <go32.h>
#include <pc.h>
#include <stdlib.h>
#include <string.h>
#include <sys/nearptr.h>

#include "engine/clock.h"

enum { BLOCK = 1024, BUFFER = BLOCK * 2, MAX_CHANNELS = 16 };
typedef struct {
  AudioClip clip;
  unsigned position, priority, volume;
  uint32_t started;
  uint16_t generation;
  bool loop, live;
} Voice;

static Voice voices[MAX_CHANNELS];
static unsigned channels = 8, master = 255, serial, silent_fraction;
static unsigned base, irq_number, dma_channel, vector, original_mask;
static unsigned selector, physical;
static uint8_t *dma_buffer;
static _go32_dpmi_seginfo irq, old_irq;
static bool installed, playing, dsp_ready;
static volatile uint32_t completed;
static uint32_t processed, underruns;

static inline uint8_t port_read(uint16_t port) {
  uint8_t value;
  __asm__ volatile ("inb %w1,%0" : "=a"(value) : "Nd"(port));
  return value;
}

static inline void port_write(uint16_t port, uint8_t value) {
  __asm__ volatile ("outb %0,%w1" : : "a"(value), "Nd"(port));
}

static void __attribute__((noinline,no_reorder)) sb_interrupt(void) {
  (void)port_read(base + 0x0e);
  ++completed;
  if (irq_number >= 8) port_write(0xa0,0x20);
  port_write(0x20,0x20);
}
static void __attribute__((used,noinline,no_reorder)) sb_interrupt_end(void) {}

static bool parse_blaster(void) {
  const char *p = getenv("BLASTER");
  if (!p) return false;
  unsigned address = 0, line = 0, dma = 9;
  while (*p) {
    if (isspace((unsigned char)*p)) { ++p; continue; }
    char item = toupper((unsigned char)*p++);
    char *end;
    unsigned long n = strtoul(p,&end,item == 'A' ? 16 : 10);
    if (end == p || (*end && !isspace((unsigned char)*end))) return false;
    if (item == 'A') address = n;
    if (item == 'I') line = n;
    if (item == 'D') dma = n;
    p = end;
  }
  if (address < 0x210 || address > 0x280 || (address & 15) ||
      (line != 2 && line != 5 && line != 7 && line != 9 && line != 10) ||
      (dma != 0 && dma != 1 && dma != 3)) return false;
  base = address;
  irq_number = line == 2 ? 9 : line;
  dma_channel = dma;
  return true;
}

static bool dsp_write(uint8_t value) {
  for (unsigned i = 0; i < 8192; ++i) {
    if (port_read(base + 0x0c) & 0x80) continue;
    port_write(base + 0x0c,value);
    return true;
  }
  return false;
}

static int dsp_read(void) {
  for (unsigned i = 0; i < 8192; ++i)
    if (port_read(base + 0x0e) & 0x80) return port_read(base + 0x0a);
  return -1;
}

void audio_shutdown(void) {
  if (dsp_ready) {
    dsp_write(0xd0);
    dsp_write(0xda);
    dsp_write(0xd3);
    port_write(0x0a,4 | dma_channel);
    (void)port_read(base + 0x0e);
  }
  if (installed) {
    unsigned port = irq_number >= 8 ? 0xa1 : 0x21;
    port_write(port,port_read(port) | (1u << (irq_number & 7)));
    _go32_dpmi_set_protected_mode_interrupt_vector(vector,&old_irq);
    _go32_dpmi_free_iret_wrapper(&irq);
    port_write(port,original_mask);
  }
  if (selector) __dpmi_free_dos_memory(selector);
  selector = 0;
  installed = dsp_ready = playing = false;
}

void audio_start(unsigned count) {
  channels = count ? count : 8;
  if (channels > MAX_CHANNELS) channels = MAX_CHANNELS;
  master = 255;
  memset(voices,0,sizeof voices);
  processed = completed = underruns = silent_fraction = serial = 0;
  if (!parse_blaster()) return;
  port_write(base + 6,1);
  uint32_t start = clock_us();
  while (clock_us() - start < 4) {}
  port_write(base + 6,0);
  if (dsp_read() != 0xaa || !dsp_write(0xe1)) return;
  int major = dsp_read(), minor = dsp_read();
  if (major < 2 || minor < 0) return;
  int dos_selector;
  int segment = __dpmi_allocate_dos_memory(2 * BUFFER / 16,&dos_selector);
  if (segment < 0) return;
  selector = dos_selector;
  physical = segment * 16;
  if ((physical & 65535) + BUFFER > 65536)
    physical = (physical + 65535) & ~65535u;
  dma_buffer = (uint8_t *)(__djgpp_conventional_base + physical);
  memset(dma_buffer,128,BUFFER);

  vector = irq_number >= 8 ? 0x70 + irq_number - 8 : 8 + irq_number;
  _go32_dpmi_get_protected_mode_interrupt_vector(vector,&old_irq);
  irq.pm_selector = _go32_my_cs();
  irq.pm_offset = (uintptr_t)sb_interrupt;
  if (_go32_dpmi_lock_code(sb_interrupt,
                           (uintptr_t)sb_interrupt_end - (uintptr_t)sb_interrupt) ||
      _go32_dpmi_lock_data((void *)&completed,sizeof completed) ||
      _go32_dpmi_lock_data(&base,sizeof base) ||
      _go32_dpmi_lock_data(&irq_number,sizeof irq_number) ||
      _go32_dpmi_allocate_iret_wrapper(&irq)) {
    audio_shutdown();
    return;
  }
  if (_go32_dpmi_set_protected_mode_interrupt_vector(vector,&irq)) {
    _go32_dpmi_free_iret_wrapper(&irq);
    audio_shutdown();
    return;
  }
  installed = dsp_ready = true;
  unsigned pic = irq_number >= 8 ? 0xa1 : 0x21;
  original_mask = port_read(pic);
  port_write(pic,original_mask & ~(1u << (irq_number & 7)));

  static const uint8_t pages[] = {0x87,0x83,0x81,0x82};
  port_write(0x0a,4 | dma_channel);
  port_write(0x0c,0);
  port_write(0x0b,0x58 | dma_channel);
  port_write(2 * dma_channel,physical);
  port_write(2 * dma_channel,physical >> 8);
  port_write(pages[dma_channel],physical >> 16);
  port_write(2 * dma_channel + 1,(BUFFER - 1) & 255);
  port_write(2 * dma_channel + 1,(BUFFER - 1) >> 8);
  port_write(0x0a,dma_channel);
  playing = dsp_write(0xd1) && dsp_write(0x40) && dsp_write(211) &&
            dsp_write(0x48) && dsp_write((BLOCK - 1) & 255) &&
            dsp_write((BLOCK - 1) >> 8) && dsp_write(0x1c);
  if (!playing) audio_shutdown();
}

static Voice *lookup(AudioChannel channel) {
  unsigned slot = channel.value & 65535;
  if (!slot || slot > channels) return NULL;
  Voice *v = &voices[slot - 1];
  return v->live && channel.value >> 16 == v->generation ? v : NULL;
}

AudioChannel audio_play(AudioClip clip, unsigned priority, unsigned volume, bool loop) {
  if (!clip.pcm || !clip.samples || volume > 255) return (AudioChannel){0};
  Voice *candidate = NULL;
  for (unsigned i = 0; i < channels; ++i) {
    Voice *v = &voices[i];
    if (!v->live) { candidate = v; break; }
    if (v->priority >= priority) continue;
    if (!candidate || v->priority < candidate->priority ||
        (v->priority == candidate->priority &&
         (int32_t)(v->started - candidate->started) < 0)) candidate = v;
  }
  if (!candidate) return (AudioChannel){0};
  uint16_t generation = candidate->generation + 1;
  if (!generation) ++generation;
  *candidate = (Voice){clip,0,priority,volume,++serial,generation,loop,true};
  return (AudioChannel){(uint32_t)generation << 16 |
                        (unsigned)(candidate - voices + 1)};
}

bool audio_stop(AudioChannel channel) {
  Voice *voice = lookup(channel);
  if (voice) voice->live = false;
  return voice != NULL;
}

bool audio_volume(AudioChannel channel, unsigned volume) {
  Voice *voice = lookup(channel);
  if (!voice || volume > 255) return false;
  voice->volume = volume;
  return true;
}

void audio_master(unsigned volume) { master = volume > 255 ? 255 : volume; }
bool audio_available(void) { return playing; }
uint32_t audio_underruns(void) { return underruns; }

static void mix(unsigned half) {
  static int16_t mixed[BLOCK];
  memset(mixed,0,sizeof mixed);
  for (unsigned i = 0; i < channels; ++i) {
    Voice *v = &voices[i];
    if (!v->live) continue;
    unsigned gain = master * v->volume / 255;
    for (unsigned n = 0; n < BLOCK; ++n) {
      mixed[n] += ((int)v->clip.pcm[v->position++] - 128) * (int)gain / 256;
      if (v->position != v->clip.samples) continue;
      if (v->loop) v->position = 0;
      else { v->live = false; break; }
    }
  }
  uint8_t *out = (uint8_t *)(__djgpp_conventional_base + physical + half * BLOCK);
  for (unsigned i = 0; i < BLOCK; ++i) {
    int sample = mixed[i] + 128;
    out[i] = sample < 0 ? 0 : sample > 255 ? 255 : sample;
  }
}

void audio_service(unsigned ticks, unsigned hz) {
  if (playing) {
    uint32_t next = completed;
    if (next == processed) return;
    underruns += next - processed - 1;
    mix((next - 1) & 1);
    processed = next;
  } else {
    silent_fraction += ticks * 22050;
    unsigned count = silent_fraction / hz;
    silent_fraction %= hz;
    for (unsigned i = 0; i < channels; ++i) {
      Voice *v = &voices[i];
      if (!v->live) continue;
      v->position += count;
      if (v->position < v->clip.samples) continue;
      if (v->loop) v->position %= v->clip.samples;
      else v->live = false;
    }
  }
}
