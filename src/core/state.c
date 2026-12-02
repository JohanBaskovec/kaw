/*
 * The machine's state as portable bytes (snes.h: snes_state_write / read):
 * for save files, which must load in another build, on another platform
 * (desktop 64-bit, web 32-bit) and after the core changes. Unlike
 * snes_save_state (a copy of the C structure, for snapshots within a run),
 * every field is written by itself, little-endian, with fixed widths.
 *
 * Written: the CPU, DMA channels, the PPU's memories and registers, WRAM,
 * the CPU's I/O registers, the position in the frame, the SPC700 with its
 * RAM, timers and boot protocol, the DSP, the "music at normal speed" queue.
 * Not written (the host's): the ROM, buffers (picture, audio), the frame
 * count and master clock (times are kept relative to the master clock, so
 * the host's keeps counting on), what's plugged into the ports and the
 * buttons held, settings (widescreen, decoupled audio), natives, traces.
 *
 * Layout: "SNST", a version word, then the fields in the order below. A new
 * version may add fields at the end; reading checks the version.
 */
#include <stdlib.h>
#include <string.h>
#include "snes_internal.h"

#define STATE_MAGIC "SNST"
#define STATE_VERSION 1

/* ---- little-endian writer / reader ---- */
void st_put(StateW *w, const void *v, size_t n) {
  if (w->p && w->n + n <= w->cap) memcpy(w->p + w->n, v, n);
  w->n += n;
}
void st_u8(StateW *w, uint32_t v) { uint8_t b = (uint8_t)v; st_put(w, &b, 1); }
void st_u16(StateW *w, uint32_t v) { uint8_t b[2] = { (uint8_t)v, (uint8_t)(v >> 8) }; st_put(w, b, 2); }
void st_u32(StateW *w, uint32_t v) { st_u16(w, v & 0xFFFF); st_u16(w, v >> 16); }
void st_u64(StateW *w, uint64_t v) { st_u32(w, (uint32_t)v); st_u32(w, (uint32_t)(v >> 32)); }
static void st_w16s(StateW *w, const uint16_t *v, size_t n) { for (size_t i = 0; i < n; i++) st_u16(w, v[i]); }

void st_get(StateR *r, void *v, size_t n) {
  if (r->bad || r->n + n > r->len) { r->bad = true; memset(v, 0, n); return; }
  memcpy(v, r->p + r->n, n);
  r->n += n;
}
uint8_t st_g8(StateR *r) { uint8_t b; st_get(r, &b, 1); return b; }
uint16_t st_g16(StateR *r) { uint8_t b[2]; st_get(r, b, 2); return (uint16_t)(b[0] | (b[1] << 8)); }
uint32_t st_g32(StateR *r) { uint32_t lo = st_g16(r); return lo | ((uint32_t)st_g16(r) << 16); }
uint64_t st_g64(StateR *r) { uint64_t lo = st_g32(r); return lo | ((uint64_t)st_g32(r) << 32); }
static void st_r16s(StateR *r, uint16_t *v, size_t n) { for (size_t i = 0; i < n; i++) v[i] = st_g16(r); }

/* a time relative to the master clock (it can be a little in the past) */
static void st_rel(StateW *w, uint64_t t, uint64_t master) { st_u64(w, t - master); }
static uint64_t st_grel(StateR *r, uint64_t master) { return master + st_g64(r); }

static void write_machine(const Snes *s, const struct DspState *dsp, StateW *w) {
  st_put(w, STATE_MAGIC, 4);
  st_u16(w, STATE_VERSION);
  /* CPU */
  const Cpu *c = &s->cpu;
  st_u16(w, c->a); st_u16(w, c->x); st_u16(w, c->y); st_u16(w, c->s); st_u16(w, c->d); st_u16(w, c->pc);
  st_u8(w, c->db); st_u8(w, c->pb); st_u8(w, c->p);
  st_u8(w, c->e); st_u8(w, c->waiting); st_u8(w, c->stopped); st_u8(w, c->nmi_pending); st_u8(w, c->irq_line);
  /* DMA */
  for (int i = 0; i < 8; i++) {
    const DmaChannel *d = &s->dma[i];
    st_u8(w, d->ctrl); st_u8(w, d->bbad); st_u16(w, d->a1t); st_u8(w, d->a1b); st_u16(w, d->das);
    st_u8(w, d->dasb); st_u16(w, d->a2a); st_u8(w, d->ntrl); st_u8(w, d->unused);
    st_u8(w, d->hdma_do_transfer); st_u8(w, d->hdma_terminated);
  }
  /* PPU */
  const Ppu *p = &s->ppu;
  st_w16s(w, p->vram, 0x8000);
  st_w16s(w, p->cgram, 256);
  st_put(w, p->oam, sizeof p->oam);
  st_u8(w, p->inidisp); st_u8(w, p->obsel); st_u8(w, p->bgmode); st_u8(w, p->mosaic);
  st_put(w, p->bgsc, 4); st_put(w, p->bgnba, 2);
  st_w16s(w, p->bghofs, 4); st_w16s(w, p->bgvofs, 4);
  st_u8(w, p->bgofs_latch); st_u8(w, p->bghofs_latch); st_u8(w, p->vmain);
  st_u16(w, p->vmaddr); st_u16(w, p->vram_read_buf);
  st_u8(w, p->m7sel);
  st_u16(w, (uint16_t)p->m7a); st_u16(w, (uint16_t)p->m7b); st_u16(w, (uint16_t)p->m7c); st_u16(w, (uint16_t)p->m7d);
  st_u16(w, (uint16_t)p->m7x); st_u16(w, (uint16_t)p->m7y); st_u16(w, p->m7hofs); st_u16(w, p->m7vofs);
  st_u8(w, p->m7_latch); st_u8(w, p->cgadd_byte); st_u16(w, p->cgadd); st_u8(w, p->cg_latch);
  st_u16(w, p->oamadd); st_u16(w, p->oamadd_reload); st_u8(w, p->oam_latch);
  st_u8(w, p->w12sel); st_u8(w, p->w34sel); st_u8(w, p->wobjsel);
  st_u8(w, p->wh0); st_u8(w, p->wh1); st_u8(w, p->wh2); st_u8(w, p->wh3);
  st_u8(w, p->wbglog); st_u8(w, p->wobjlog);
  st_u8(w, p->tm); st_u8(w, p->ts); st_u8(w, p->tmw); st_u8(w, p->tsw);
  st_u8(w, p->cgwsel); st_u8(w, p->cgadsub);
  st_u8(w, p->fixed_r); st_u8(w, p->fixed_g); st_u8(w, p->fixed_b);
  st_u8(w, p->setini);
  st_u16(w, p->hcount); st_u16(w, p->vcount);
  st_u8(w, p->hv_latched); st_u8(w, p->hcount_flip); st_u8(w, p->vcount_flip);
  st_u8(w, p->ppu1_mdr); st_u8(w, p->ppu2_mdr);
  /* WRAM, CPU I/O */
  st_put(w, s->wram, sizeof s->wram);
  st_u32(w, s->wram_addr);
  st_u8(w, s->nmitimen); st_u8(w, s->wrio); st_u8(w, s->memsel); st_u8(w, s->hdmaen);
  st_u8(w, s->wrmpya); st_u8(w, s->wrmpyb);
  st_u16(w, s->wrdiv); st_u16(w, s->rddiv); st_u16(w, s->rdmpy);
  st_u16(w, s->htime); st_u16(w, s->vtime);
  st_u8(w, s->nmi_flag); st_u8(w, s->irq_flag);
  st_w16s(w, s->joy_auto, 4);
  st_rel(w, s->autojoy_busy_until, s->master);
  st_u8(w, s->joy_strobe);
  /* the position in the frame */
  st_rel(w, s->line_start, s->master);
  st_u16(w, s->line); st_u16(w, s->vblank_line);
  st_u8(w, s->mdr); st_u8(w, s->frame_done); st_u8(w, s->hdma_done_this_line);
  st_rel(w, s->apu_master, s->master);
  st_rel(w, s->apu_base_master, s->master);
  st_u64(w, s->apu_base_cycles);
  /* SPC700 */
  const Apu *a = &s->apu;
  st_put(w, a->ram, sizeof a->ram);
  st_u16(w, a->pc); st_u8(w, a->a); st_u8(w, a->x); st_u8(w, a->y); st_u8(w, a->sp); st_u8(w, a->psw);
  st_u8(w, a->stopped);
  st_put(w, a->in_ports, 4); st_put(w, a->out_ports, 4);
  st_u8(w, a->control); st_u8(w, a->dsp_addr);
  st_put(w, a->timer_target, 3); st_put(w, a->timer_div, 3); st_put(w, a->timer_out, 3);
  for (int i = 0; i < 3; i++) st_u8(w, a->timer_enabled[i]);
  st_u8(w, a->ipl_enabled); st_u8(w, a->ipl_state); st_u8(w, a->ipl_index); st_u16(w, a->ipl_addr);
  st_u64(w, a->cycles);
  dsp_state_write(dsp, w);
  /* "music at normal speed": the writes still queued for the APU */
  st_u32(w, (uint32_t)s->apu_coupled_frames);
  st_u8(w, s->apu_new_batch);
  uint32_t nq = (s->apu_q_tail - s->apu_q_head) & 511;
  st_u32(w, nq);
  for (uint32_t i = 0; i < nq; i++) {
    uint32_t k = (s->apu_q_head + i) & 511;
    st_u8(w, s->apu_queue[k].port); st_u8(w, s->apu_queue[k].value); st_u8(w, s->apu_queue[k].batch_start);
  }
  st_u64(w, s->apu_next_write);
}

static bool read_machine(Snes *s, struct DspState *dsp, StateR *r) {
  char magic[4];
  st_get(r, magic, 4);
  if (r->bad || memcmp(magic, STATE_MAGIC, 4) || st_g16(r) != STATE_VERSION) return false;
  Cpu *c = &s->cpu;
  c->a = st_g16(r); c->x = st_g16(r); c->y = st_g16(r); c->s = st_g16(r); c->d = st_g16(r); c->pc = st_g16(r);
  c->db = st_g8(r); c->pb = st_g8(r); c->p = st_g8(r);
  c->e = st_g8(r); c->waiting = st_g8(r); c->stopped = st_g8(r); c->nmi_pending = st_g8(r); c->irq_line = st_g8(r);
  for (int i = 0; i < 8; i++) {
    DmaChannel *d = &s->dma[i];
    d->ctrl = st_g8(r); d->bbad = st_g8(r); d->a1t = st_g16(r); d->a1b = st_g8(r); d->das = st_g16(r);
    d->dasb = st_g8(r); d->a2a = st_g16(r); d->ntrl = st_g8(r); d->unused = st_g8(r);
    d->hdma_do_transfer = st_g8(r); d->hdma_terminated = st_g8(r);
  }
  Ppu *p = &s->ppu;
  st_r16s(r, p->vram, 0x8000);
  st_r16s(r, p->cgram, 256);
  st_get(r, p->oam, sizeof p->oam);
  p->inidisp = st_g8(r); p->obsel = st_g8(r); p->bgmode = st_g8(r); p->mosaic = st_g8(r);
  st_get(r, p->bgsc, 4); st_get(r, p->bgnba, 2);
  st_r16s(r, p->bghofs, 4); st_r16s(r, p->bgvofs, 4);
  p->bgofs_latch = st_g8(r); p->bghofs_latch = st_g8(r); p->vmain = st_g8(r);
  p->vmaddr = st_g16(r); p->vram_read_buf = st_g16(r);
  p->m7sel = st_g8(r);
  p->m7a = (int16_t)st_g16(r); p->m7b = (int16_t)st_g16(r); p->m7c = (int16_t)st_g16(r); p->m7d = (int16_t)st_g16(r);
  p->m7x = (int16_t)st_g16(r); p->m7y = (int16_t)st_g16(r); p->m7hofs = st_g16(r); p->m7vofs = st_g16(r);
  p->m7_latch = st_g8(r); p->cgadd_byte = st_g8(r); p->cgadd = st_g16(r); p->cg_latch = st_g8(r);
  p->oamadd = st_g16(r); p->oamadd_reload = st_g16(r); p->oam_latch = st_g8(r);
  p->w12sel = st_g8(r); p->w34sel = st_g8(r); p->wobjsel = st_g8(r);
  p->wh0 = st_g8(r); p->wh1 = st_g8(r); p->wh2 = st_g8(r); p->wh3 = st_g8(r);
  p->wbglog = st_g8(r); p->wobjlog = st_g8(r);
  p->tm = st_g8(r); p->ts = st_g8(r); p->tmw = st_g8(r); p->tsw = st_g8(r);
  p->cgwsel = st_g8(r); p->cgadsub = st_g8(r);
  p->fixed_r = st_g8(r); p->fixed_g = st_g8(r); p->fixed_b = st_g8(r);
  p->setini = st_g8(r);
  p->hcount = st_g16(r); p->vcount = st_g16(r);
  p->hv_latched = st_g8(r); p->hcount_flip = st_g8(r); p->vcount_flip = st_g8(r);
  p->ppu1_mdr = st_g8(r); p->ppu2_mdr = st_g8(r);
  st_get(r, s->wram, sizeof s->wram);
  s->wram_addr = st_g32(r) & 0x1FFFF;
  s->nmitimen = st_g8(r); s->wrio = st_g8(r); s->memsel = st_g8(r); s->hdmaen = st_g8(r);
  s->wrmpya = st_g8(r); s->wrmpyb = st_g8(r);
  s->wrdiv = st_g16(r); s->rddiv = st_g16(r); s->rdmpy = st_g16(r);
  s->htime = st_g16(r); s->vtime = st_g16(r);
  s->nmi_flag = st_g8(r); s->irq_flag = st_g8(r);
  st_r16s(r, s->joy_auto, 4);
  s->autojoy_busy_until = st_grel(r, s->master);
  s->joy_strobe = st_g8(r);
  s->line_start = st_grel(r, s->master);
  s->line = st_g16(r); s->vblank_line = st_g16(r);
  s->mdr = st_g8(r); s->frame_done = st_g8(r); s->hdma_done_this_line = st_g8(r);
  s->apu_master = st_grel(r, s->master);
  s->apu_base_master = st_grel(r, s->master);
  s->apu_base_cycles = st_g64(r);
  Apu *a = &s->apu;
  st_get(r, a->ram, sizeof a->ram);
  a->pc = st_g16(r); a->a = st_g8(r); a->x = st_g8(r); a->y = st_g8(r); a->sp = st_g8(r); a->psw = st_g8(r);
  a->stopped = st_g8(r);
  st_get(r, a->in_ports, 4); st_get(r, a->out_ports, 4);
  a->control = st_g8(r); a->dsp_addr = st_g8(r);
  st_get(r, a->timer_target, 3); st_get(r, a->timer_div, 3); st_get(r, a->timer_out, 3);
  for (int i = 0; i < 3; i++) a->timer_enabled[i] = st_g8(r);
  a->ipl_enabled = st_g8(r); a->ipl_state = st_g8(r); a->ipl_index = st_g8(r); a->ipl_addr = st_g16(r);
  a->cycles = st_g64(r);
  dsp_state_read(dsp, r);
  s->apu_coupled_frames = (int)st_g32(r);
  s->apu_new_batch = st_g8(r);
  uint32_t nq = st_g32(r);
  if (nq > 511) { r->bad = true; return false; }
  s->apu_q_head = 0; s->apu_q_tail = nq;
  for (uint32_t i = 0; i < nq; i++) {
    s->apu_queue[i].port = st_g8(r); s->apu_queue[i].value = st_g8(r); s->apu_queue[i].batch_start = st_g8(r);
  }
  s->apu_next_write = st_g64(r);
  return !r->bad;
}

size_t snes_state_write(const Snes *s, uint8_t *out, size_t cap) {
  StateW w = { out, 0, cap };
  write_machine(s, s->apu.dsp, &w);
  return out && w.n > cap ? 0 : w.n;
}

/* from a snes_save_state snapshot (the machine as it was then) */
size_t snes_snapshot_write(const void *snap, uint8_t *out, size_t cap) {
  StateW w = { out, 0, cap };
  write_machine((const Snes *)snap, (const struct DspState *)((const uint8_t *)snap + sizeof(Snes)), &w);
  return out && w.n > cap ? 0 : w.n;
}

/* into the running machine: reads into a copy first, so a bad file changes nothing */
bool snes_state_read(Snes *s, const uint8_t *in, size_t len) {
  void *snap = malloc(snes_state_size());
  if (!snap) return false;
  snes_save_state(s, snap);
  bool ok = snes_snapshot_read(snap, in, len);
  if (ok) snes_load_state(s, snap);
  free(snap);
  return ok;
}

/* into a snes_save_state snapshot (its host fields stay) */
bool snes_snapshot_read(void *snap, const uint8_t *in, size_t len) {
  void *copy = malloc(snes_state_size());
  if (!copy) return false;
  memcpy(copy, snap, snes_state_size());
  StateR r = { in, 0, len, false };
  bool ok = read_machine((Snes *)copy, (struct DspState *)((uint8_t *)copy + sizeof(Snes)), &r);
  if (ok) memcpy(snap, copy, snes_state_size());
  free(copy);
  return ok;
}
