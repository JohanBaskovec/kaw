/*
 * Memory map (LoROM), access timing and CPU-side I/O registers ($42xx).
 */
#include <string.h>
#include "snes_internal.h"

/* master cycles per access */
enum { FAST = 6, SLOW = 8, XSLOW = 12 };

static inline uint32_t rom_offset(Snes *s, uint8_t bank, uint16_t lo) {
  return ((((uint32_t)bank & 0x7F) << 15) | (lo & 0x7FFF)) % s->rom_size;
}

static int access_cycles(Snes *s, uint32_t addr) {
  uint8_t bank = addr >> 16;
  uint16_t lo = addr & 0xFFFF;
  if ((bank & 0x40) == 0) {           /* 00-3F, 80-BF */
    if (lo < 0x2000) return SLOW;
    if (lo < 0x4000) return FAST;
    if (lo < 0x4200) return XSLOW;
    if (lo < 0x6000) return FAST;
    if (lo < 0x8000) return SLOW;
    return ((bank & 0x80) && (s->memsel & 1)) ? FAST : SLOW;
  }
  if (bank >= 0xC0) return (s->memsel & 1) ? FAST : SLOW;
  return SLOW;
}

void bus_advance(Snes *s, uint32_t cycles) { s->master += cycles; }
void bus_idle(Snes *s) { s->master += FAST; }

static uint8_t io_read(Snes *s, uint16_t lo) {
  uint32_t h = (uint32_t)(s->master - s->line_start);
  switch (lo) {
  case 0x4210: {                       /* RDNMI */
    uint8_t v = (s->nmi_flag ? 0x80 : 0) | 0x02 | (s->mdr & 0x70);
    s->nmi_flag = false;
    return v;
  }
  case 0x4211: {                       /* TIMEUP */
    uint8_t v = (s->irq_flag ? 0x80 : 0) | (s->mdr & 0x7F);
    s->irq_flag = false;
    s->cpu.irq_line = false;
    return v;
  }
  case 0x4212: {                       /* HVBJOY */
    uint8_t v = s->mdr & 0x3E;
    if (s->line >= s->vblank_line) v |= 0x80;
    if (h < 4 || h >= 1096) v |= 0x40;
    if (s->master < s->autojoy_busy_until) v |= 0x01;
    return v;
  }
  case 0x4213: return s->wrio;         /* RDIO: nothing connected, reads back WRIO */
  case 0x4214: return s->rddiv & 0xFF;
  case 0x4215: return s->rddiv >> 8;
  case 0x4216: return s->rdmpy & 0xFF;
  case 0x4217: return s->rdmpy >> 8;
  case 0x4218: case 0x421A: case 0x421C: case 0x421E:
    if (lo == 0x4218) s->pad_read = true;
    return s->joy_auto[(lo - 0x4218) >> 1] & 0xFF;
  case 0x4219: case 0x421B: case 0x421D: case 0x421F:
    if (lo == 0x4219) s->pad_read = true;
    return s->joy_auto[(lo - 0x4218) >> 1] >> 8;
  }
  if (lo >= 0x4300 && lo < 0x4380) return dma_read_reg(s, lo);
  return s->mdr;
}

static void io_write(Snes *s, uint16_t lo, uint8_t v) {
  switch (lo) {
  case 0x4200:                         /* NMITIMEN */
    /* enabling NMI during vblank, with the flag still set, fires it at once */
    if ((v & 0x80) && !(s->nmitimen & 0x80) && s->nmi_flag) s->cpu.nmi_pending = true;
    s->nmitimen = v;
    if (!(v & 0x30)) { s->irq_flag = false; s->cpu.irq_line = false; }
    return;
  case 0x4201: s->wrio = v; return;
  case 0x4202: s->wrmpya = v; return;
  case 0x4203: s->wrmpyb = v; s->rdmpy = (uint16_t)s->wrmpya * v; return;
  case 0x4204: s->wrdiv = (s->wrdiv & 0xFF00) | v; return;
  case 0x4205: s->wrdiv = (s->wrdiv & 0x00FF) | (v << 8); return;
  case 0x4206:
    if (v == 0) { s->rddiv = 0xFFFF; s->rdmpy = s->wrdiv; }
    else { s->rddiv = s->wrdiv / v; s->rdmpy = s->wrdiv % v; }
    return;
  case 0x4207: s->htime = (s->htime & 0x100) | v; return;
  case 0x4208: s->htime = (s->htime & 0xFF) | ((v & 1) << 8); return;
  case 0x4209: s->vtime = (s->vtime & 0x100) | v; return;
  case 0x420A: s->vtime = (s->vtime & 0xFF) | ((v & 1) << 8); return;
  case 0x420B: dma_start(s, v); return;
  case 0x420C: s->hdmaen = v; return;
  case 0x420D: s->memsel = v; return;
  }
  if (lo >= 0x4300 && lo < 0x4380) dma_write_reg(s, lo, v);
}

static uint8_t read_b(Snes *s, uint16_t lo) {   /* $21xx */
  if (lo >= 0x2140 && lo < 0x2180) return apu_cpu_read(s, lo & 3);
  if (lo == 0x2180) {
    uint8_t v = s->wram[s->wram_addr];
    s->wram_addr = (s->wram_addr + 1) & 0x1FFFF;
    return v;
  }
  if (lo < 0x2140) return ppu_read(s, lo);
  return s->mdr;
}

static void write_b(Snes *s, uint16_t lo, uint8_t v) {
  if (lo >= 0x2140 && lo < 0x2180) { apu_cpu_write(s, lo & 3, v); return; }
  switch (lo) {
  case 0x2180: s->wram[s->wram_addr] = v; s->wram_addr = (s->wram_addr + 1) & 0x1FFFF; return;
  case 0x2181: s->wram_addr = (s->wram_addr & 0x1FF00) | v; return;
  case 0x2182: s->wram_addr = (s->wram_addr & 0x100FF) | (v << 8); return;
  case 0x2183: s->wram_addr = (s->wram_addr & 0x0FFFF) | ((v & 1) << 16); return;
  }
  if (lo < 0x2140) ppu_write(s, lo, v);
}

/* B-bus access used by DMA (no CPU timing) */
uint8_t bus_read_b(Snes *s, uint8_t reg) { return read_b(s, 0x2100 | reg); }
void bus_write_b(Snes *s, uint8_t reg, uint8_t v) { write_b(s, 0x2100 | reg, v); }

/* A-bus access without timing (DMA, debugger) */
uint8_t bus_read_a(Snes *s, uint32_t addr, bool side_effects) {
  uint8_t bank = addr >> 16;
  uint16_t lo = addr & 0xFFFF;
  if (bank == 0x7E || bank == 0x7F) return s->wram[addr & 0x1FFFF];
  if ((bank & 0x40) == 0) {
    if (lo < 0x2000) return s->wram[lo];
    if (lo >= 0x8000) return s->rom[rom_offset(s, bank, lo)];
    if (!side_effects) return s->mdr;
    if (lo >= 0x2100 && lo < 0x2200) return read_b(s, lo);
    if (lo == 0x4016 || lo == 0x4017) return (s->mdr & 0xFC) | input_read_serial(s, lo & 1);
    if (lo >= 0x4200 && lo < 0x4400) return io_read(s, lo);
    return s->mdr;
  }
  if (lo >= 0x8000 && bank < 0x70) return s->rom[rom_offset(s, bank, lo)];
  if (lo >= 0x8000 && bank >= 0xC0) return s->rom[rom_offset(s, bank, lo)];
  return s->mdr;
}

void bus_write_a(Snes *s, uint32_t addr, uint8_t v) {
  uint8_t bank = addr >> 16;
  uint16_t lo = addr & 0xFFFF;
  if (bank == 0x7E || bank == 0x7F) { s->wram[addr & 0x1FFFF] = v; return; }
  if ((bank & 0x40) == 0) {
    if (lo < 0x2000) { s->wram[lo] = v; return; }
    if (lo >= 0x2100 && lo < 0x2200) { write_b(s, lo, v); return; }
    if (lo == 0x4016) { input_write_strobe(s, v); return; }
    if (lo >= 0x4200 && lo < 0x4400) { io_write(s, lo, v); return; }
  }
  /* ROM and unmapped: ignored */
}

uint8_t bus_read(Snes *s, uint32_t addr) {
  s->master += access_cycles(s, addr);
  uint8_t v = bus_read_a(s, addr, true);
  s->mdr = v;
  return v;
}

void bus_write(Snes *s, uint32_t addr, uint8_t v) {
  s->master += access_cycles(s, addr);
  s->mdr = v;
  bus_write_a(s, addr, v);
}

void bus_reset(Snes *s) {
  s->nmitimen = 0; s->wrio = 0xFF; s->memsel = 0; s->hdmaen = 0;
  s->nmi_flag = s->irq_flag = false;
  s->wram_addr = 0;
  s->rddiv = s->rdmpy = 0;
  s->htime = s->vtime = 0x1FF;
}
