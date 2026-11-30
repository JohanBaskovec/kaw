/* General-purpose DMA and HDMA. */
#include "snes_internal.h"

uint8_t bus_read_a(Snes *s, uint32_t addr, bool side_effects);
uint8_t bus_read_b(Snes *s, uint8_t reg);
void bus_write_b(Snes *s, uint8_t reg, uint8_t v);
static void dma_write_a(Snes *s, uint32_t addr, uint8_t v);

/* B-bus register offsets for each byte of a transfer unit, per mode */
static const uint8_t unit_offsets[8][4] = {
  {0, 0, 0, 0}, {0, 1, 0, 1}, {0, 0, 0, 0}, {0, 0, 1, 1},
  {0, 1, 2, 3}, {0, 1, 0, 1}, {0, 0, 0, 0}, {0, 0, 1, 1},
};
static const uint8_t unit_len[8] = {1, 2, 2, 4, 4, 4, 2, 4};

/* A-bus access by DMA can't target the $21xx/$43xx registers */
static bool a_bus_blocked(uint32_t addr) {
  uint8_t bank = addr >> 16;
  uint16_t lo = addr & 0xFFFF;
  if ((bank & 0x40) || bank >= 0x7E) return false;
  return (lo >= 0x2100 && lo < 0x2200) || (lo >= 0x4300 && lo < 0x4380) || lo == 0x420B || lo == 0x420C;
}

static void transfer_byte(Snes *s, DmaChannel *c, uint32_t a_addr, uint8_t b_reg) {
  if (c->ctrl & 0x80) {        /* B -> A */
    uint8_t v = bus_read_b(s, b_reg);
    if (!a_bus_blocked(a_addr)) dma_write_a(s, a_addr, v);
  } else {                     /* A -> B */
    uint8_t v = a_bus_blocked(a_addr) ? s->mdr : bus_read_a(s, a_addr, false);
    bus_write_b(s, b_reg, v);
  }
}

static void dma_write_a(Snes *s, uint32_t addr, uint8_t v) {
  uint8_t bank = addr >> 16;
  uint16_t lo = addr & 0xFFFF;
  if (bank == 0x7E || bank == 0x7F) s->wram[addr & 0x1FFFF] = v;
  else if (!(bank & 0x40) && lo < 0x2000) s->wram[lo] = v;
}

void dma_start(Snes *s, uint8_t mask) {
  if (!mask) return;
  uint64_t m0 = s->master;
  bus_advance(s, 8);                   /* DMA setup */
  for (int ch = 0; ch < 8; ch++) {
    if (!(mask & (1 << ch))) continue;
    DmaChannel *c = &s->dma[ch];
    bus_advance(s, 8);
    int mode = c->ctrl & 7;
    uint32_t count = c->das ? c->das : 0x10000;
    int i = 0;
    while (count) {
      uint32_t a = ((uint32_t)c->a1b << 16) | c->a1t;
      transfer_byte(s, c, a, c->bbad + unit_offsets[mode][i & 3]);
      if (!(c->ctrl & 0x08)) c->a1t += (c->ctrl & 0x10) ? -1 : 1;
      bus_advance(s, 8);
      i++;
      count--;
    }
    c->das = 0;
  }
  if (s->profile) {                    /* profiling: DMA time apart from the instruction (or native) */
    s->profile_dma += s->master - m0;
    s->profile_nested += s->master - m0;
  }
}

/* ---- HDMA ---- */
static uint8_t hdma_fetch(Snes *s, DmaChannel *c) {
  uint8_t v = bus_read_a(s, ((uint32_t)c->a1b << 16) | c->a2a, false);
  c->a2a++;
  bus_advance(s, 8);
  return v;
}

static void hdma_load_entry(Snes *s, DmaChannel *c) {
  c->ntrl = hdma_fetch(s, c);
  if (c->ctrl & 0x40) {               /* indirect */
    uint16_t lo = hdma_fetch(s, c);
    c->das = lo | (hdma_fetch(s, c) << 8);
  }
  if (c->ntrl == 0) c->hdma_terminated = true;
  c->hdma_do_transfer = true;
}

void hdma_init(Snes *s) {
  for (int ch = 0; ch < 8; ch++) {
    DmaChannel *c = &s->dma[ch];
    c->hdma_terminated = false;
    c->hdma_do_transfer = false;
    if (!(s->hdmaen & (1 << ch))) continue;
    c->a2a = c->a1t;
    hdma_load_entry(s, c);
  }
}

void hdma_run_line(Snes *s) {
  if (!s->hdmaen) return;
  bus_advance(s, 18);
  for (int ch = 0; ch < 8; ch++) {
    DmaChannel *c = &s->dma[ch];
    if (!(s->hdmaen & (1 << ch)) || c->hdma_terminated) continue;
    if (c->hdma_do_transfer) {
      int mode = c->ctrl & 7;
      for (int i = 0; i < unit_len[mode]; i++) {
        uint32_t a;
        if (c->ctrl & 0x40) { a = ((uint32_t)c->dasb << 16) | c->das; c->das++; }
        else { a = ((uint32_t)c->a1b << 16) | c->a2a; c->a2a++; }
        transfer_byte(s, c, a, c->bbad + unit_offsets[mode][i]);
        bus_advance(s, 8);
      }
    }
    c->ntrl--;
    c->hdma_do_transfer = c->ntrl & 0x80;
    if ((c->ntrl & 0x7F) == 0) hdma_load_entry(s, c);
  }
}

uint8_t dma_read_reg(Snes *s, uint16_t addr) {
  DmaChannel *c = &s->dma[(addr >> 4) & 7];
  switch (addr & 0xF) {
  case 0x0: return c->ctrl;
  case 0x1: return c->bbad;
  case 0x2: return c->a1t & 0xFF;
  case 0x3: return c->a1t >> 8;
  case 0x4: return c->a1b;
  case 0x5: return c->das & 0xFF;
  case 0x6: return c->das >> 8;
  case 0x7: return c->dasb;
  case 0x8: return c->a2a & 0xFF;
  case 0x9: return c->a2a >> 8;
  case 0xA: return c->ntrl;
  case 0xB: case 0xF: return c->unused;
  }
  return s->mdr;
}

void dma_write_reg(Snes *s, uint16_t addr, uint8_t v) {
  DmaChannel *c = &s->dma[(addr >> 4) & 7];
  switch (addr & 0xF) {
  case 0x0: c->ctrl = v; break;
  case 0x1: c->bbad = v; break;
  case 0x2: c->a1t = (c->a1t & 0xFF00) | v; break;
  case 0x3: c->a1t = (c->a1t & 0x00FF) | (v << 8); break;
  case 0x4: c->a1b = v; break;
  case 0x5: c->das = (c->das & 0xFF00) | v; break;
  case 0x6: c->das = (c->das & 0x00FF) | (v << 8); break;
  case 0x7: c->dasb = v; break;
  case 0x8: c->a2a = (c->a2a & 0xFF00) | v; break;
  case 0x9: c->a2a = (c->a2a & 0x00FF) | (v << 8); break;
  case 0xA: c->ntrl = v; break;
  case 0xB: case 0xF: c->unused = v; break;
  }
}
