/* Top level: frame scheduler and public API. */
#include <stdlib.h>
#include <string.h>
#include "snes_internal.h"

Snes *snes_create(void) {
  Snes *s = calloc(1, sizeof *s);
  if (!s) return NULL;
  s->apu.dsp = dsp_create();
  s->port[0].device = SNES_DEVICE_JOYPAD;
  s->port[1].device = SNES_DEVICE_NONE;
  s->draw_first = 1; s->draw_last = SNES_HEIGHT_MAX;   /* every line */
  return s;
}

void snes_destroy(Snes *s) {
  if (!s) return;
  dsp_destroy(s->apu.dsp);
  native_free(s);
  if (s->ppu.w) free(s->ppu.w->cap);
  free(s->ppu.w);
  free(s->rom);
  free(s);
}

SnesRomStatus snes_load_rom(Snes *s, const uint8_t *data, size_t size) {
  if (size % 1024 == 512) { data += 512; size -= 512; }   /* copier header */
  if (size < 0x8000 || size > 0x400000) return SNES_ROM_BAD_SIZE;
  /* LoROM header at $7FC0: map mode $20/$30, cartridge type 0-2 (no coprocessor) */
  uint8_t map = data[0x7FD5], type = data[0x7FD6];
  if ((map & 0xEF) != 0x20 || type > 2) return SNES_ROM_UNSUPPORTED;
  free(s->rom);
  s->rom = malloc(size);
  memcpy(s->rom, data, size);
  s->rom_size = (uint32_t)size;
  snes_reset(s);
  return SNES_ROM_OK;
}

void snes_reset(Snes *s) {
  /* power-on WRAM isn't cleared on the console; the game reads some of it
   * before writing it (e.g. an object's grid cell in the levels that end a
   * world, entered straight from a new game). $55 as MAME (the reference)
   * and snes9x fill it: with zeros, 04:B8FB clears $0000 there. */
  memset(s->wram, 0x55, sizeof s->wram);
  memset(s->dma, 0, sizeof s->dma);
  bus_reset(s);
  ppu_reset(&s->ppu);
  apu_reset(&s->apu);
  dsp_reset(s->apu.dsp);
  s->master = 0;
  s->line_start = 0;
  s->line = 0;
  s->vblank_line = VBLANK_LINE;
  s->apu_master = 0;
  s->apu_base_master = s->apu_base_cycles = 0;
  s->apu_coupled_frames = 0;
  s->apu_q_head = s->apu_q_tail = 0;
  s->apu_next_write = 0;
  s->hdma_done_this_line = false;
  s->audio_wr = s->audio_rd = 0;
  memset(&s->cpu, 0, sizeof s->cpu);
  if (s->rom) cpu_reset(s);
}

/* Processes the line/frame events the CPU has run past. */
static void scheduler(Snes *s) {
  for (;;) {
    uint32_t h = (uint32_t)(s->master - s->line_start);
    if (!s->hdma_done_this_line && h >= HDMA_HPOS) {
      s->hdma_done_this_line = true;
      if (s->line < s->vblank_line) hdma_run_line(s);
    }
    /* H/V timer IRQ (checked once per line at the programmed position) */
    if (h < MASTER_PER_LINE) break;

    s->line_start += MASTER_PER_LINE;
    s->line++;
    s->hdma_done_this_line = false;
    apu_run_until(s, s->line_start);

    if (s->line == LINES_PER_FRAME) {
      s->line = 0;
      s->nmi_flag = false;
      /* overscan ($2133 bit 2) as the frame starts: 239 lines shown,
       * vertical blank from line 240 */
      s->vblank_line = (s->ppu.setini & 0x04) ? 240 : VBLANK_LINE;
      hdma_init(s);
    }
    if (s->line >= 1 && s->line < s->vblank_line) ppu_render_line(s, s->line);
    if (s->line == s->vblank_line) {
      ppu_end_frame(s);
      s->frames++;
      s->frame_done = true;
      s->nmi_flag = true;
      if (s->nmitimen & 0x80) s->cpu.nmi_pending = true;
      if (s->nmitimen & 0x01) {
        input_autojoy(s);
        s->autojoy_busy_until = s->master + 4224;
      }
    }
    uint8_t irqmode = (s->nmitimen >> 4) & 3;
    if (irqmode == 2 && s->line == s->vtime) { s->irq_flag = true; s->cpu.irq_line = true; }
  }
}

/* One instruction (or interrupt entry) and the line events it reaches. */
void snes_step(Snes *s) {
  cpu_step(s);
  scheduler(s);
}

void snes_run_frame(Snes *s) {
  if (!s->rom) return;
  s->frame_done = false;
  s->apu_new_batch = true;
  while (!s->frame_done) {
    cpu_step(s);
    scheduler(s);
  }
  if (s->apu_coupled_frames > 0) s->apu_coupled_frames--;
}

void snes_set_audio_decoupled(Snes *s, bool on) {
  if (on == s->apu_decoupled) return;
  if (!on) apu_recouple(s);          /* back to the CPU clock, from now */
  s->apu_decoupled = on;
  s->apu_coupled_frames = 0;
}

bool snes_audio_decoupled_active(Snes *s) { return apu_is_decoupled(s); }

void snes_apu_port_write(Snes *s, int port, uint8_t v, bool new_batch) {
  if (new_batch) s->apu_new_batch = true;
  apu_cpu_write(s, (uint8_t)(port & 3), v);
}

void snes_audio_run(Snes *s, int samples) {
  if (!apu_is_decoupled(s) || samples <= 0) return;
  apu_run_cycles(s, (uint64_t)samples * 32);   /* one DSP sample every 32 SPC700 cycles */
}

const uint32_t *snes_framebuffer(const Snes *s) { return s->ppu.front; }
int snes_frame_height(const Snes *s) { return s->ppu.front_height ? s->ppu.front_height : SNES_HEIGHT; }
const uint16_t *snes_vram(const Snes *s) { return s->ppu.vram; }
const uint16_t *snes_cgram(const Snes *s) { return s->ppu.cgram; }
const uint8_t *snes_oam(const Snes *s) { return s->ppu.oam; }
static void setup_of(const Ppu *p, SnesPpuSetup *out) {
  out->obsel = p->obsel; out->bgmode = p->bgmode; out->tm = p->tm;
  for (int i = 0; i < 4; i++) { out->bgsc[i] = p->bgsc[i]; out->hofs[i] = p->bghofs[i]; out->vofs[i] = p->bgvofs[i]; }
  out->bgnba[0] = p->bgnba[0]; out->bgnba[1] = p->bgnba[1];
}
void snes_ppu_setup(const Snes *s, SnesPpuSetup *out) { setup_of(&s->ppu, out); }
bool snes_view_setup(const Snes *s, SnesPpuSetup *out, const uint16_t **vram, const uint16_t **cgram) {
  const PpuWide *w = s->ppu.w;
  if (!w || !w->cap || !w->cap_valid) return false;
  setup_of(w->cap, out);
  if (vram) *vram = w->cap->vram;
  if (cgram) *cgram = w->cap->cgram;
  return true;
}

/* ---- widescreen ---- */
static PpuWide *wide_state(Snes *s) {
  if (!s->ppu.w) s->ppu.w = calloc(1, sizeof(PpuWide));
  return s->ppu.w;
}
void snes_set_wide(Snes *s, int extra) {
  if (extra < 0) extra = 0;
  if (extra > SNES_WIDE_MAX) extra = SNES_WIDE_MAX;
  if (extra && !wide_state(s)) extra = 0;
  s->ppu.wide_next = extra;
}
int snes_wide(const Snes *s) { return s->ppu.wide_next; }
const uint32_t *snes_wide_framebuffer(const Snes *s, int *width) {
  const PpuWide *w = s->ppu.w;
  if (!w || !w->front_extra) { if (width) *width = SNES_WIDTH; return s->ppu.front; }
  if (width) *width = SNES_WIDTH + 2 * w->front_extra;
  return w->front;
}
void snes_set_wide_hooks(Snes *s, const SnesWideHooks *hooks) {
  PpuWide *w = wide_state(s);
  if (!w) return;
  if (hooks) w->hooks = *hooks;
  else memset(&w->hooks, 0, sizeof w->hooks);
}
void snes_set_view_capture_line(Snes *s, int line) {
  PpuWide *w = wide_state(s);
  if (!w) return;
  if (line && !w->cap) w->cap = calloc(1, sizeof(Ppu));
  w->cap_line = w->cap ? line : 0;
  if (!line) w->cap_valid = false;
}
bool snes_view_ready(const Snes *s) { return s->ppu.w && s->ppu.w->cap_valid; }
void snes_render_view(Snes *s, int x0, int y0, int w, int h, unsigned layers,
                      const SnesViewSprite *spr, int nspr, int back_last, uint32_t *out, int stride) {
  ppu_render_view(s, x0, y0, w, h, layers, spr, nspr, back_last, out, stride);
}
void snes_set_draw_lines(Snes *s, int first, int last) { s->draw_first = first; s->draw_last = last; }
bool snes_bg_opaque(Snes *s, int layer, uint16_t entry, int fx, int fy) { return ppu_bg_opaque(s, layer, entry, fx, fy); }
bool snes_sprite_opaque(Snes *s, const SnesViewSprite *e, int col, int row) { return ppu_sprite_opaque(s, e, col, row); }
int snes_sprite_size(Snes *s, const SnesViewSprite *e, int *h) { return ppu_sprite_size(s, e, h); }
void snes_set_wide_sprites(Snes *s, const SnesSprite *spr, int n) {
  PpuWide *w = wide_state(s);
  if (!w) return;
  if (n > SNES_WIDE_SPRITES_MAX) n = SNES_WIDE_SPRITES_MAX;
  if (n < 0) n = 0;
  memcpy(w->spr, spr, (size_t)n * sizeof *spr);
  w->nspr = n;
}

void audio_push(Snes *s, int16_t l, int16_t r) {
  uint32_t cap = sizeof s->audio / sizeof s->audio[0] / 2;
  if (s->audio_wr - s->audio_rd >= cap) s->audio_rd++;   /* drop the oldest */
  uint32_t i = (s->audio_wr % cap) * 2;
  s->audio[i] = l;
  s->audio[i + 1] = r;
  s->audio_wr++;
}

int snes_audio_read(Snes *s, int16_t *out, int max_frames) {
  uint32_t cap = sizeof s->audio / sizeof s->audio[0] / 2;
  int n = 0;
  while (n < max_frames && s->audio_rd != s->audio_wr) {
    uint32_t i = (s->audio_rd % cap) * 2;
    out[n * 2] = s->audio[i];
    out[n * 2 + 1] = s->audio[i + 1];
    s->audio_rd++;
    n++;
  }
  return n;
}

void snes_set_device(Snes *s, int port, SnesDevice dev) { if (port >= 0 && port < 2) s->port[port].device = dev; }
void snes_set_joypad(Snes *s, int port, uint16_t buttons) { if (port >= 0 && port < 2) s->port[port].buttons = buttons; }
void snes_set_mouse(Snes *s, int port, int dx, int dy, int buttons) {
  if (port < 0 || port >= 2) return;
  s->port[port].mouse_dx += dx;
  s->port[port].mouse_dy += dy;
  s->port[port].mouse_buttons = buttons;
}

uint8_t bus_read_a(Snes *s, uint32_t addr, bool side_effects);
uint8_t snes_peek(Snes *s, uint32_t addr) { return bus_read_a(s, addr, false); }
uint8_t *snes_wram(Snes *s) { return s->wram; }
uint64_t snes_frame_count(const Snes *s) { return s->frames; }
uint32_t snes_pad_polls(const Snes *s) { return s->pad_polls; }
uint32_t snes_cpu_pc(const Snes *s) { return (uint32_t)s->cpu.pb << 16 | s->cpu.pc; }
uint16_t snes_cpu_x(const Snes *s) { return s->cpu.x; }
void snes_set_pad_source(Snes *s, uint16_t (*fn)(void *user, uint32_t poll), void *user) { s->pad_source = fn; s->pad_source_user = user; }
void snes_set_trace(Snes *s, SnesTraceFn fn, void *user) { s->trace = fn; s->trace_user = user; }
void snes_set_profile(Snes *s, uint32_t *counts, size_t len) { s->profile = counts; s->profile_len = len; }
uint64_t snes_profile_dma(const Snes *s) { return s->profile_dma; }

/* ---- machine state ---- */
size_t snes_state_size(void) { return sizeof(Snes) + dsp_state_size(); }

void snes_save_state(const Snes *s, void *buf) {
  memcpy(buf, s, sizeof(Snes));
  memcpy((uint8_t *)buf + sizeof(Snes), s->apu.dsp, dsp_state_size());
}

void snes_load_state(Snes *s, const void *buf) {
  /* host-side fields to keep */
  Snes keep;
  memcpy(&keep, s, sizeof keep);
  memcpy(s, buf, sizeof(Snes));
  s->rom = keep.rom; s->rom_size = keep.rom_size;
  s->apu.dsp = keep.apu.dsp;
  memcpy(s->audio, keep.audio, sizeof s->audio);
  s->audio_wr = keep.audio_wr; s->audio_rd = keep.audio_rd;
  s->trace = keep.trace; s->trace_user = keep.trace_user;
  s->pad_source = keep.pad_source; s->pad_source_user = keep.pad_source_user;
  s->natives = keep.natives; s->native_mode = keep.native_mode; s->in_shadow = keep.in_shadow;
  s->profile = keep.profile; s->profile_len = keep.profile_len; s->profile_nested = keep.profile_nested; s->profile_dma = keep.profile_dma;
  s->ppu.w = keep.ppu.w; s->ppu.wide = keep.ppu.wide; s->ppu.wide_next = keep.ppu.wide_next;
  s->draw_first = keep.draw_first; s->draw_last = keep.draw_last;
  s->apu_decoupled = keep.apu_decoupled;
  memcpy(s->apu.dsp, (const uint8_t *)buf + sizeof(Snes), dsp_state_size());
}
