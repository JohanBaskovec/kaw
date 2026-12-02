/*
 * PPU: registers and a scanline renderer (the "faithful" renderer).
 *
 * Each visible line is rendered at the start of that line with the register
 * state at that moment, so HDMA and mid-frame register changes take effect
 * line by line. Hi-res modes 5/6 are rendered at 256 pixels (even columns),
 * interlace is ignored; King Arthur's World uses neither.
 */
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "snes_internal.h"

#define P (&s->ppu)

void ppu_reset(Ppu *p) {
  memset(p, 0, sizeof *p);
  p->inidisp = 0x80;
  p->vmain = 0x80;
  p->m7a = p->m7d = 0x100;
}

/* ---- VRAM port ---- */
static uint16_t vram_remap(Ppu *p) {
  uint16_t a = p->vmaddr;
  switch ((p->vmain >> 2) & 3) {
  case 1: return (a & 0xFF00) | ((a & 0x00E0) >> 5) | ((a & 0x001F) << 3);
  case 2: return (a & 0xFE00) | ((a & 0x01C0) >> 6) | ((a & 0x003F) << 3);
  case 3: return (a & 0xFC00) | ((a & 0x0380) >> 7) | ((a & 0x007F) << 3);
  }
  return a;
}
static int vram_step(Ppu *p) { static const int st[4] = {1, 32, 128, 128}; return st[p->vmain & 3]; }

static void latch_hv(Snes *s) {
  uint32_t h = (uint32_t)(s->master - s->line_start);
  P->hcount = (h >> 2) & 0x1FF;
  P->vcount = s->line;
  P->hv_latched = true;
}
void ppu_latch_hv(Snes *s) { latch_hv(s); }

uint8_t ppu_read(Snes *s, uint16_t addr) {
  Ppu *p = P;
  switch (addr) {
  case 0x2134: case 0x2135: case 0x2136: {
    int32_t r = (int32_t)p->m7a * (int8_t)(p->m7b >> 8);
    p->ppu1_mdr = (r >> ((addr - 0x2134) * 8)) & 0xFF;
    return p->ppu1_mdr;
  }
  case 0x2137:
    if (s->wrio & 0x80) latch_hv(s);
    return s->mdr;
  case 0x2138: {
    uint16_t a = p->oamadd;
    uint8_t v = (a >= 0x200) ? p->oam[0x200 + (a & 0x1F)] : p->oam[a];
    p->oamadd = (a + 1) & 0x3FF;
    return p->ppu1_mdr = v;
  }
  case 0x2139: case 0x213A: {
    uint8_t v = (addr == 0x2139) ? (p->vram_read_buf & 0xFF) : (p->vram_read_buf >> 8);
    bool inc_on_high = p->vmain & 0x80;
    if ((addr == 0x213A) == inc_on_high) {
      p->vram_read_buf = p->vram[vram_remap(p) & 0x7FFF];
      p->vmaddr += vram_step(p);
    }
    return p->ppu1_mdr = v;
  }
  case 0x213B: {
    uint16_t c = p->cgram[p->cgadd & 0xFF];
    uint8_t v;
    if (!p->cg_latch) v = c & 0xFF;
    else { v = (c >> 8) | (p->ppu2_mdr & 0x80); p->cgadd++; }
    p->cg_latch ^= 1;
    return p->ppu2_mdr = v;
  }
  case 0x213C: {
    uint8_t v = p->hcount_flip ? ((p->hcount >> 8) & 1) | (p->ppu2_mdr & 0xFE) : (p->hcount & 0xFF);
    p->hcount_flip = !p->hcount_flip;
    return p->ppu2_mdr = v;
  }
  case 0x213D: {
    uint8_t v = p->vcount_flip ? ((p->vcount >> 8) & 1) | (p->ppu2_mdr & 0xFE) : (p->vcount & 0xFF);
    p->vcount_flip = !p->vcount_flip;
    return p->ppu2_mdr = v;
  }
  case 0x213E: return p->ppu1_mdr = (p->ppu1_mdr & 0x10) | 0x01;
  case 0x213F: {
    uint8_t v = (p->hv_latched ? 0x40 : 0) | (p->ppu2_mdr & 0x20) | 0x03;
    p->hv_latched = false;
    p->hcount_flip = p->vcount_flip = false;
    return p->ppu2_mdr = v;
  }
  }
  /* write-only registers read as the PPU1 open bus */
  if ((addr >= 0x2104 && addr <= 0x2106) || (addr >= 0x2108 && addr <= 0x210A) ||
      (addr >= 0x2114 && addr <= 0x2116) || (addr >= 0x2118 && addr <= 0x211A) ||
      (addr >= 0x2124 && addr <= 0x2126) || (addr >= 0x2128 && addr <= 0x212A))
    return p->ppu1_mdr;
  return s->mdr;
}

void ppu_write(Snes *s, uint16_t addr, uint8_t v) {
  Ppu *p = P;
  switch (addr) {
  case 0x2100:
    if ((p->inidisp & 0x80) && !(v & 0x80) && s->line == s->vblank_line) p->oamadd = p->oamadd_reload;
    p->inidisp = v;
    break;
  case 0x2101: p->obsel = v; break;
  case 0x2102: p->oamadd_reload = (p->oamadd_reload & 0x200) | (v << 1); p->oamadd = p->oamadd_reload; break;
  case 0x2103:
    p->oamadd_reload = (p->oamadd_reload & 0x1FE) | ((v & 1) << 9);
    p->oamadd = p->oamadd_reload;
    /* bit 7: OBJ priority rotation, kept in oam_latch bit 7 */
    p->oam_latch = (p->oam_latch & 0x7F) | (v & 0x80);
    break;
  case 0x2104: {
    uint16_t a = p->oamadd;
    if (a >= 0x200) {
      p->oam[0x200 + (a & 0x1F)] = v;
    } else if (!(a & 1)) {
      p->ppu1_mdr = v;            /* low byte latched until the high byte arrives */
    } else {
      p->oam[a - 1] = p->ppu1_mdr;
      p->oam[a] = v;
    }
    p->oamadd = (a + 1) & 0x3FF;
    break;
  }
  case 0x2105: p->bgmode = v; break;
  case 0x2106: p->mosaic = v; break;
  case 0x2107: case 0x2108: case 0x2109: case 0x210A: p->bgsc[addr - 0x2107] = v; break;
  case 0x210B: case 0x210C: p->bgnba[addr - 0x210B] = v; break;
  case 0x210D: case 0x210F: case 0x2111: case 0x2113: {
    int n = (addr - 0x210D) >> 1;
    p->bghofs[n] = ((v << 8) | (p->bgofs_latch & ~7) | (p->bghofs_latch & 7)) & 0x3FF;
    p->bgofs_latch = v;
    p->bghofs_latch = v;
    if (addr == 0x210D) { p->m7hofs = ((v << 8) | p->m7_latch) & 0x1FFF; p->m7_latch = v; }
    break;
  }
  case 0x210E: case 0x2110: case 0x2112: case 0x2114: {
    int n = (addr - 0x210E) >> 1;
    p->bgvofs[n] = ((v << 8) | p->bgofs_latch) & 0x3FF;
    p->bgofs_latch = v;
    if (addr == 0x210E) { p->m7vofs = ((v << 8) | p->m7_latch) & 0x1FFF; p->m7_latch = v; }
    break;
  }
  case 0x2115: p->vmain = v; break;
  case 0x2116: p->vmaddr = (p->vmaddr & 0xFF00) | v; p->vram_read_buf = p->vram[vram_remap(p) & 0x7FFF]; break;
  case 0x2117: p->vmaddr = (p->vmaddr & 0x00FF) | (v << 8); p->vram_read_buf = p->vram[vram_remap(p) & 0x7FFF]; break;
  case 0x2118: case 0x2119: {
    uint16_t a = vram_remap(p) & 0x7FFF;
    if (addr == 0x2118) p->vram[a] = (p->vram[a] & 0xFF00) | v;
    else p->vram[a] = (p->vram[a] & 0x00FF) | (v << 8);
    if ((addr == 0x2119) == ((p->vmain & 0x80) != 0)) p->vmaddr += vram_step(p);
    break;
  }
  case 0x211A: p->m7sel = v; break;
  case 0x211B: p->m7a = (int16_t)((v << 8) | p->m7_latch); p->m7_latch = v; break;
  case 0x211C: p->m7b = (int16_t)((v << 8) | p->m7_latch); p->m7_latch = v; break;
  case 0x211D: p->m7c = (int16_t)((v << 8) | p->m7_latch); p->m7_latch = v; break;
  case 0x211E: p->m7d = (int16_t)((v << 8) | p->m7_latch); p->m7_latch = v; break;
  case 0x211F: p->m7x = (int16_t)((((v << 8) | p->m7_latch) & 0x1FFF) << 3) >> 3; p->m7_latch = v; break;
  case 0x2120: p->m7y = (int16_t)((((v << 8) | p->m7_latch) & 0x1FFF) << 3) >> 3; p->m7_latch = v; break;
  case 0x2121: p->cgadd = v; p->cg_latch = 0; break;
  case 0x2122:
    if (!p->cg_latch) { p->cgadd_byte = v; }
    else { p->cgram[p->cgadd & 0xFF] = ((v & 0x7F) << 8) | p->cgadd_byte; p->cgadd++; }
    p->cg_latch ^= 1;
    break;
  case 0x2123: p->w12sel = v; break;
  case 0x2124: p->w34sel = v; break;
  case 0x2125: p->wobjsel = v; break;
  case 0x2126: p->wh0 = v; break;
  case 0x2127: p->wh1 = v; break;
  case 0x2128: p->wh2 = v; break;
  case 0x2129: p->wh3 = v; break;
  case 0x212A: p->wbglog = v; break;
  case 0x212B: p->wobjlog = v; break;
  case 0x212C: p->tm = v; break;
  case 0x212D: p->ts = v; break;
  case 0x212E: p->tmw = v; break;
  case 0x212F: p->tsw = v; break;
  case 0x2130: p->cgwsel = v; break;
  case 0x2131: p->cgadsub = v; break;
  case 0x2132:
    if (v & 0x20) p->fixed_r = v & 0x1F;
    if (v & 0x40) p->fixed_g = v & 0x1F;
    if (v & 0x80) p->fixed_b = v & 0x1F;
    break;
  case 0x2133: p->setini = v; break;
  }
}

/* ================= rendering ================= */

/* Line buffers hold the columns being drawn: index x + OFS for x = -OFS ..
 * -OFS + CW - 1. Faithful lines draw x 0..255, widescreen lines -wide..255+wide
 * and view renders (snes_render_view) any range up to LW columns. */
enum { LW = SNES_VIEW_MAX_W };
static int OFS, CW;
enum { L_BG1, L_BG2, L_BG3, L_BG4, L_OBJ, L_BACK, NLAYERS = 5 };

typedef struct {
  uint16_t color[LW];
  uint8_t prio[LW];      /* 0/1 for BGs, 0-3 for OBJ */
  uint8_t opaque[LW];
  uint8_t objpal[LW];    /* OBJ palette 0-7 (color math only for 4-7) */
} LayerLine;

static const uint8_t bg_bpp[8][4] = {
  {2, 2, 2, 2}, {4, 4, 2, 0}, {4, 4, 0, 0}, {8, 4, 0, 0},
  {8, 2, 0, 0}, {4, 2, 0, 0}, {4, 0, 0, 0}, {8, 0, 0, 0},
};

/* x0..x1: screen columns to draw; src: the margins' tiles (NULL: VRAM) */
/* a bit plane's byte as 8 pixels: bit 7 (the leftmost pixel) to byte 0's bit 0 */
static uint64_t spread8(uint8_t b) {
  static uint64_t t[256];
  static bool done;
  if (!done) {
    for (int v = 0; v < 256; v++) { uint64_t x = 0; for (int i = 0; i < 8; i++) if (v & (0x80 >> i)) x |= 1ull << (i * 8); t[v] = x; }
    done = true;
  }
  return t[b];
}

/* one BG layer's line: a run of pixels at a time, each run within one 8-pixel
 * tile row (the map entry, flips, palette and the row's colours are worked
 * out once per run); mosaic (unused by this game) goes a pixel at a time */
static void render_bg(Ppu *p, int layer, int line, LayerLine *out, int x0, int x1, const SnesBgSource *src) {
  int mode = p->bgmode & 7;
  int bpp = bg_bpp[mode][layer];
  memset(out->opaque, 0, CW);
  if (!bpp) return;
  int big = (p->bgmode >> (4 + layer)) & 1;
  int ts = big ? 16 : 8;
  uint16_t sc = p->bgsc[layer];
  uint16_t map_base = (sc & 0xFC) << 8;
  int sc_size = sc & 3;
  uint16_t chr_base = ((p->bgnba[layer >> 1] >> ((layer & 1) * 4)) & 0x0F) << 12;
  int hofs = p->bghofs[layer], vofs = p->bgvofs[layer];
  int mos = (p->mosaic & (1 << layer)) ? ((p->mosaic >> 4) + 1) : 1;
  int mline = line;
  if (mos > 1) mline = line - ((line - 1) % mos);
  int y = (mline + vofs) & 0x3FF;
  int words_per_tile = bpp * 4;
  int pal_base = (mode == 0) ? layer * 32 : 0;
  int cached_tile = -1, cached_fy = -1;           /* one decoded tile row, reused across runs */
  uint8_t row8[8];

  for (int x = x0; x < x1; ) {
    uint16_t e;
    int fx, fy, run, step;                         /* step: +1, or -1 for a flipped tile */
    if (src && (src->view || x < 0 || x >= SNES_WIDTH || (src->middle && src->map))) {
      /* margin, from the game's own map */
      int lim = src->view ? x1 : x < 0 ? (x1 < 0 ? x1 : 0) : x >= SNES_WIDTH ? x1 : (x1 < SNES_WIDTH ? x1 : SNES_WIDTH);
      int mx = src->x + x, my = src->y;
      run = 8 - (mx & 7);
      if (x + run > lim) run = lim - x;
      if (!src->map || mx < 0 || my < 0 || mx >= src->w * 8 || my >= src->h * 8) { x += run > 0 ? run : 1; continue; }
      const uint8_t *m = src->map + 2 * ((my >> 3) * src->stride + (mx >> 3));
      e = (uint16_t)(m[0] | (m[1] << 8));
      fx = mx & 7; fy = my & 7;
      step = 1;
      if (e & 0x4000) { fx = 7 - fx; step = -1; }
      if (e & 0x8000) fy = 7 - fy;
    } else {
      int lim = x1;
      if (src && x < SNES_WIDTH && lim > SNES_WIDTH) lim = SNES_WIDTH;   /* (the margin after: from the map) */
      int mx = (mos > 1) ? (x - (((x % mos) + mos) % mos)) : x;
      int px = (mx + hofs) & 0x3FF;
      int tx = px / ts, ty = y / ts;
      uint16_t addr = map_base + ((ty & 31) << 5) + (tx & 31);
      if ((tx & 32) && (sc_size & 1)) addr += 0x400;
      if ((ty & 32) && (sc_size & 2)) addr += (sc_size & 1) ? 0x800 : 0x400;
      e = p->vram[addr & 0x7FFF];
      run = mos > 1 ? 1 : 8 - (px & 7);            /* (to the next 8-pixel boundary: a large tile is two rows of 8) */
      if (x + run > lim) run = lim - x;
      if (src) {
        bool hidden = false;
        for (int h = 0; h < src->nhide; h++) hidden |= e == src->hide[h];
        if (hidden) { x += run; continue; }
      }
      fx = px & (ts - 1); fy = y & (ts - 1);
      step = 1;
      if (e & 0x4000) { fx = ts - 1 - fx; step = -1; }
      if (e & 0x8000) fy = ts - 1 - fy;
    }
    int tile = e & 0x3FF;
    if (big) { tile += (fx >> 3) + ((fy >> 3) << 4); fx &= 7; fy &= 7; }
    if (tile != cached_tile || fy != cached_fy) {
      uint16_t base = (chr_base + tile * words_per_tile) & 0x7FFF;
      uint64_t r = 0;
      for (int plane = 0; plane < bpp; plane += 2) {
        uint16_t w = p->vram[(base + plane * 4 + fy) & 0x7FFF];
        r |= (spread8(w & 0xFF) << plane) | (spread8(w >> 8) << (plane + 1));
      }
      for (int i = 0; i < 8; i++) row8[i] = (uint8_t)(r >> (i * 8));
      cached_tile = tile; cached_fy = fy;
    }
    int pal = (e >> 10) & 7;
    int cbase = (bpp == 8) ? 0 : pal_base + pal * (1 << bpp);
    uint8_t prio = (e >> 13) & 1;
    uint16_t *col = &out->color[x + OFS];
    uint8_t *pr = &out->prio[x + OFS], *op = &out->opaque[x + OFS];
    for (int k = 0; k < run; k++, fx += step) {
      int c = row8[fx & 7];
      if (!c) continue;
      col[k] = p->cgram[(cbase + c) & 0xFF];
      pr[k] = prio;
      op[k] = 1;
    }
    x += run;
  }
}

/* mode 7 is drawn in the middle 256 columns only */
static void render_mode7(Ppu *p, int line, LayerLine *out, LayerLine *bg2) {
  memset(out->opaque, 0, CW);
  memset(bg2->opaque, 0, CW);
  int hofs = (int16_t)(p->m7hofs << 3) >> 3, vofs = (int16_t)(p->m7vofs << 3) >> 3;
  int cx = p->m7x, cy = p->m7y;
  int y = (p->m7sel & 2) ? 255 - line : line;
  int dx = hofs - cx, dy = vofs - cy;
  dx = (dx & 0x2000) ? (dx | ~0x3FF) : (dx & 0x3FF);
  dy = (dy & 0x2000) ? (dy | ~0x3FF) : (dy & 0x3FF);
  int x0 = ((p->m7a * dx) & ~63) + ((p->m7b * (y + dy)) & ~63) + (cx << 8);
  int y0 = ((p->m7c * dx) & ~63) + ((p->m7d * (y + dy)) & ~63) + (cy << 8);
  bool extbg = p->setini & 0x40;
  for (int sx = 0; sx < 256; sx++) {
    int x = (p->m7sel & 1) ? 255 - sx : sx;
    int px = (x0 + p->m7a * x) >> 8, py = (y0 + p->m7c * x) >> 8;
    int tile;
    bool outside = (px | py) & ~0x3FF;
    if (outside) {
      int over = p->m7sel >> 6;
      if (over == 2) continue;
      tile = (over == 3) ? 0 : (p->vram[((py & 0x3FF) >> 3) * 128 + ((px & 0x3FF) >> 3)] & 0xFF);
    } else {
      tile = p->vram[(py >> 3) * 128 + (px >> 3)] & 0xFF;
    }
    uint8_t c = p->vram[(tile * 64 + (py & 7) * 8 + (px & 7)) & 0x7FFF] >> 8;
    if (c) {
      out->color[sx + OFS] = p->cgram[c];
      out->prio[sx + OFS] = 0;
      out->opaque[sx + OFS] = 1;
    }
    if (extbg && (c & 0x7F)) {
      bg2->color[sx + OFS] = p->cgram[c & 0x7F];
      bg2->prio[sx + OFS] = c >> 7;
      bg2->opaque[sx + OFS] = 1;
    }
  }
}

static const uint8_t obj_sizes[8][2][2] = {   /* [obsel size][small/large][w,h] */
  {{8, 8}, {16, 16}}, {{8, 8}, {32, 32}}, {{8, 8}, {64, 64}}, {{16, 16}, {32, 32}},
  {{16, 16}, {64, 64}}, {{32, 32}, {64, 64}}, {{16, 32}, {32, 64}}, {{16, 32}, {32, 32}},
};

/* one sprite's pixels on this line (row sy within the sprite) */
static void draw_sprite_row(Ppu *p, LayerLine *out, int x, int w, int h, int sy, uint8_t tile, uint8_t attr, int x0, int x1) {
  uint16_t name_base = (p->obsel & 7) << 13;
  uint16_t name_sel = (((p->obsel >> 3) & 3) + 1) << 12;
  if (attr & 0x80) sy = h - 1 - sy;
  int pal = (attr >> 1) & 7, prio = (attr >> 4) & 3;
  uint16_t base = name_base + ((attr & 1) ? name_sel : 0);
  for (int sx = 0; sx < w; sx++) {
    int px = x + sx;
    if (px < x0 || px >= x1) continue;
    int fx = (attr & 0x40) ? (w - 1 - sx) : sx;
    int t = (tile & 0xF0) | ((tile + (fx >> 3)) & 0x0F);
    t = (t + ((sy >> 3) << 4)) & 0xFF;
    uint16_t a = (base + t * 16 + (sy & 7)) & 0x7FFF;
    int shift = 7 - (fx & 7);
    uint16_t w0 = p->vram[a], w1 = p->vram[(a + 8) & 0x7FFF];
    int c = ((w0 >> shift) & 1) | (((w0 >> (8 + shift)) & 1) << 1) |
            (((w1 >> shift) & 1) << 2) | (((w1 >> (8 + shift)) & 1) << 3);
    if (!c) continue;
    out->color[px + OFS] = p->cgram[128 + pal * 16 + c];
    out->prio[px + OFS] = prio;
    out->objpal[px + OFS] = pal;
    out->opaque[px + OFS] = 1;
  }
}

static void render_obj(Ppu *p, int line, LayerLine *out, int x0, int x1, bool extra) {
  memset(out->opaque, 0, CW);
  int row = line - 1;
  int size_sel = p->obsel >> 5;
  /* widescreen extra sprites first: the OAM sprites end on top of them */
  if (extra && p->w) {
    for (int k = p->w->nspr - 1; k >= 0; k--) {
      const SnesSprite *e = &p->w->spr[k];
      int w = obj_sizes[size_sel][e->large & 1][0], h = obj_sizes[size_sel][e->large & 1][1];
      int sy = (row - e->y) & 0xFF;
      if (sy >= h || e->x + w <= x0 || e->x >= x1) continue;
      draw_sprite_row(p, out, e->x, w, h, sy, e->attr & 0xFF, e->attr >> 8, x0, x1);
    }
  }
  int first = (p->oam_latch & 0x80) ? ((p->oamadd_reload >> 2) & 0x7F) : 0;
  int count = 0;
  int list[32];
  for (int i = 0; i < 128 && count < 32; i++) {
    int n = (first + i) & 0x7F;
    uint8_t hi = p->oam[0x200 + (n >> 2)] >> ((n & 3) * 2);
    int large = (hi >> 1) & 1;
    int w = obj_sizes[size_sel][large][0], h = obj_sizes[size_sel][large][1];
    int y = p->oam[n * 4 + 1];
    int x = p->oam[n * 4] | ((hi & 1) << 8);
    if (x >= 256) x -= 512;
    if (x <= -w) continue;
    if (((row - y) & 0xFF) >= h) continue;
    list[count++] = n;
  }
  /* earlier entries have priority: draw backwards so they end on top */
  for (int k = count - 1; k >= 0; k--) {
    int n = list[k];
    uint8_t hi = p->oam[0x200 + (n >> 2)] >> ((n & 3) * 2);
    int large = (hi >> 1) & 1;
    int w = obj_sizes[size_sel][large][0], h = obj_sizes[size_sel][large][1];
    int x = p->oam[n * 4] | ((hi & 1) << 8);
    if (x >= 256) x -= 512;
    int y = p->oam[n * 4 + 1];
    draw_sprite_row(p, out, x, w, h, (row - y) & 0xFF, p->oam[n * 4 + 2], p->oam[n * 4 + 3], x0, x1);
  }
}

/* view renders: sprites only from the given list (16-bit positions, no
 * per-line limits); earlier entries end on top */
static void render_obj_view(Ppu *p, int line, LayerLine *out, int x0, int x1, const SnesViewSprite *spr, int n) {
  memset(out->opaque, 0, CW);
  int row = line - 1;
  int size_sel = p->obsel >> 5;
  for (int k = n - 1; k >= 0; k--) {
    const SnesViewSprite *e = &spr[k];
    int w = obj_sizes[size_sel][e->large & 1][0], h = obj_sizes[size_sel][e->large & 1][1];
    int sy = row - e->y;
    if (sy < 0 || sy >= h || e->x + w <= x0 || e->x >= x1) continue;
    draw_sprite_row(p, out, e->x, w, h, sy, e->attr & 0xFF, e->attr >> 8, x0, x1);
  }
}

/* window masks: 1 = inside the (combined) window for this layer */
static void window_mask(Ppu *p, int layer, uint8_t *mask, int x0, int x1) {
  uint8_t sel;
  int logic;
  if (layer < 4) { sel = ((layer < 2 ? p->w12sel : p->w34sel) >> ((layer & 1) * 4)) & 0xF; logic = (p->wbglog >> (layer * 2)) & 3; }
  else if (layer == 4) { sel = p->wobjsel & 0xF; logic = p->wobjlog & 3; }
  else { sel = (p->wobjsel >> 4) & 0xF; logic = (p->wobjlog >> 2) & 3; }
  bool e1 = sel & 2, i1 = sel & 1, e2 = sel & 8, i2 = sel & 4;
  if (!e1 && !e2) { memset(mask + x0 + OFS, 0, (size_t)(x1 - x0)); return; }   /* no window */
  for (int x = x0; x < x1; x++) {
    bool w1 = (x >= p->wh0 && x <= p->wh1) != i1;
    bool w2 = (x >= p->wh2 && x <= p->wh3) != i2;
    bool r;
    if (e1 && e2) {
      switch (logic) {
      case 0: r = w1 || w2; break;
      case 1: r = w1 && w2; break;
      case 2: r = w1 != w2; break;
      default: r = w1 == w2; break;
      }
    } else if (e1) r = w1;
    else if (e2) r = w2;
    else r = false;
    mask[x + OFS] = r;
  }
}

typedef struct { int layer, prio; } Slot;

static int priority_order(int mode, bool bg3hi, Slot *o) {
  int n = 0;
#define S(l, pr) (o[n].layer = (l), o[n].prio = (pr), n++)
  switch (mode) {
  case 0:
    S(L_OBJ, 3); S(L_BG1, 1); S(L_BG2, 1); S(L_OBJ, 2); S(L_BG1, 0); S(L_BG2, 0);
    S(L_OBJ, 1); S(L_BG3, 1); S(L_BG4, 1); S(L_OBJ, 0); S(L_BG3, 0); S(L_BG4, 0);
    break;
  case 1:
    if (bg3hi) S(L_BG3, 1);
    S(L_OBJ, 3); S(L_BG1, 1); S(L_BG2, 1); S(L_OBJ, 2); S(L_BG1, 0); S(L_BG2, 0);
    S(L_OBJ, 1); if (!bg3hi) S(L_BG3, 1); S(L_OBJ, 0); S(L_BG3, 0);
    break;
  case 7:
    S(L_OBJ, 3); S(L_OBJ, 2); S(L_BG2, 1); S(L_OBJ, 1); S(L_BG1, 0); S(L_OBJ, 0); S(L_BG2, 0);
    break;
  default:
    S(L_OBJ, 3); S(L_BG1, 1); S(L_OBJ, 2); S(L_BG2, 1); S(L_OBJ, 1); S(L_BG1, 0); S(L_OBJ, 0); S(L_BG2, 0);
    break;
  }
#undef S
  return n;
}

static inline uint32_t to_rgb(uint16_t c, int bright) {
  int r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
  r = r * bright / 15; g = g * bright / 15; b = b * bright / 15;
  r = (r << 3) | (r >> 2); g = (g << 3) | (g >> 2); b = (b << 3) | (b >> 2);
  return 0xFF000000u | (r << 16) | (g << 8) | b;
}

/* XRGB for a 15-bit colour at a brightness, from a table per brightness */
static uint32_t *rgb_lut[16];
static const uint32_t *rgb_table(int bright) {
  if (!rgb_lut[bright]) {
    uint32_t *t = malloc(32768 * sizeof *t);
    if (!t) return NULL;
    for (int c = 0; c < 32768; c++) t[c] = to_rgb((uint16_t)c, bright);
    rgb_lut[bright] = t;
  }
  return rgb_lut[bright];
}

/* Combines the layers of one line (main / sub screen, priorities, windows,
 * colour math) into XRGB pixels out[0 .. x1-x0-1]. Without the backdrop,
 * pixels no layer covers are 0 (alpha 0). The main screen (and the sub
 * screen, where colour math can use it) are painted layer by layer from the
 * lowest priority to the highest, the highest opaque one winning: the same
 * result as looking for the first opaque layer in priority order, without
 * that search for every pixel. Window masks are made only when used. */
static void compose(Ppu *p, LayerLine *L, int x0, int x1, uint16_t backdrop, bool with_backdrop, uint32_t *out) {
  int mode = p->bgmode & 7;
  int bright = p->inidisp & 0x0F;
  const uint32_t *lut = rgb_table(bright);
  static uint8_t win[6][LW];
  bool win_on[6];
  int clip = (p->cgwsel >> 6) & 3, prevent = (p->cgwsel >> 4) & 3;
  for (int l = 0; l < 6; l++) {
    uint8_t sel = l < 4 ? ((l < 2 ? p->w12sel : p->w34sel) >> ((l & 1) * 4)) & 0xF :
                  l == 4 ? (p->wobjsel & 0xF) : ((p->wobjsel >> 4) & 0xF);
    win_on[l] = sel & 0x0A;                        /* window 1 or 2 enabled */
    bool used = l < 5 ? ((p->tmw | p->tsw) & (1 << l)) : (clip == 1 || clip == 2 || prevent == 1 || prevent == 2);
    if (win_on[l] && used) window_mask(p, l, win[l], x0, x1);
    else win_on[l] = false;                        /* (not used: no mask needed) */
  }

  Slot order[16];
  int norder = priority_order(mode, p->bgmode & 8, order);
  int n = x1 - x0;
  static uint16_t mc[LW], sc[LW];
  static uint8_t ml[LW], mp[LW], sl[LW];
  /* each layer's priorities as ranks in the priority order (0 first; 255:
   * not on that screen) */
  uint8_t mrank[5][4], srank[5][4];
  memset(mrank, 255, sizeof mrank); memset(srank, 255, sizeof srank);
  for (int k = 0; k < norder; k++) {
    int l = order[k].layer, pr = order[k].prio & 3;
    if (p->tm & (1 << l)) mrank[l][pr] = (uint8_t)k;
    if (p->ts & (1 << l)) srank[l][pr] = (uint8_t)k;
  }
  int lay[5], nl = 0;                              /* the layers on the main screen */
  for (int l = 0; l < 5; l++) if (p->tm & (1 << l)) lay[nl++] = l;
  /* the main screen: the opaque layer of the lowest rank */
  for (int i = 0; i < n; i++) {
    int i0 = x0 + i + OFS, best = 255, bl = L_BACK;
    for (int j = 0; j < nl; j++) {
      int l = lay[j];
      if (!L[l].opaque[i0]) continue;
      int r = mrank[l][L[l].prio[i0] & 3];
      if (r < best && !((p->tmw & (1 << l)) && win_on[l] && win[l][i0])) { best = r; bl = l; }
    }
    if (bl == L_BACK) { mc[i] = backdrop; ml[i] = L_BACK; mp[i] = 0; }
    else { mc[i] = L[bl].color[i0]; ml[i] = (uint8_t)bl; mp[i] = L[bl].objpal[i0]; }
  }
  uint16_t fixed = p->fixed_r | (p->fixed_g << 5) | (p->fixed_b << 10);
  bool cwin_on = win_on[5];
  bool any_math = (p->cgadsub & 0x3F) && prevent != 3;
  /* the sub screen, if colour math can use it */
  bool use_sub = p->cgwsel & 2;
  if (any_math && use_sub) {
    for (int i = 0; i < n; i++) {
      int i0 = x0 + i + OFS, best = 255, bl = L_BACK;
      for (int l = 0; l < 5; l++) {
        if (!(p->ts & (1 << l)) || !L[l].opaque[i0]) continue;
        int r = srank[l][L[l].prio[i0] & 3];
        if (r < best && !((p->tsw & (1 << l)) && win_on[l] && win[l][i0])) { best = r; bl = l; }
      }
      if (bl == L_BACK) { sc[i] = fixed; sl[i] = L_BACK; }
      else { sc[i] = L[bl].color[i0]; sl[i] = (uint8_t)bl; }
    }
  }

  if (!any_math && clip == 0) {                    /* (no colour math, no clipping: the common case) */
    for (int i = 0; i < n; i++)
      out[i] = (ml[i] == L_BACK && !with_backdrop) ? 0 : lut ? lut[mc[i] & 0x7FFF] : to_rgb(mc[i], bright);
    return;
  }
  for (int i = 0; i < n; i++) {
    int i0 = x0 + i + OFS;
    uint16_t c = mc[i];
    int mlayer = ml[i];
    bool cwin = cwin_on && win[5][i0];
    bool black = clip == 3 || (clip == 1 && !cwin) || (clip == 2 && cwin);
    bool nomath = prevent == 3 || (prevent == 1 && !cwin) || (prevent == 2 && cwin);
    if (black) c = 0;
    int en_bit = (mlayer == L_BACK) ? 5 : mlayer;
    bool math = (p->cgadsub & (1 << en_bit)) && !nomath;
    if (mlayer == L_OBJ && mp[i] < 4) math = false;
    if (math) {
      int slayer = use_sub ? sl[i] : L_BACK;
      uint16_t add = use_sub ? sc[i] : fixed;
      bool half = (p->cgadsub & 0x40) && !black && !(use_sub && slayer == L_BACK);
      int r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
      int ar = add & 31, ag = (add >> 5) & 31, ab = (add >> 10) & 31;
      if (p->cgadsub & 0x80) { r -= ar; g -= ag; b -= ab; if (r < 0) r = 0; if (g < 0) g = 0; if (b < 0) b = 0; }
      else { r += ar; g += ag; b += ab; }
      if (half) { r >>= 1; g >>= 1; b >>= 1; }
      if (r > 31) r = 31;
      if (g > 31) g = 31;
      if (b > 31) b = 31;
      c = (uint16_t)(r | (g << 5) | (b << 10));
    }
    out[i] = (mlayer == L_BACK && !with_backdrop) ? 0 : lut ? lut[c & 0x7FFF] : to_rgb(c, bright);
  }
}

void ppu_render_line(Snes *s, int line) {
  Ppu *p = P;
  if (p->w) {                                      /* for view renders */
    p->w->backdrop[line] = p->cgram[0];
    if (line == p->w->cap_line && p->w->cap) {
      memcpy(p->w->cap, p, offsetof(Ppu, framebuffer));
      p->w->cap_valid = true;
    }
  }
  if (line < s->draw_first || line > s->draw_last) return;   /* (not drawn: snes_set_draw_lines) */
  int extra = p->wide;
  uint32_t *dst = &p->framebuffer[(line - 1) * SNES_WIDTH];
  uint32_t *wdst = NULL;                           /* widescreen row, index x + extra */
  if (extra) {
    int ww = SNES_WIDTH + 2 * extra;
    wdst = &p->w->fb[(line - 1) * ww];
  }
  if (p->inidisp & 0x80) {
    memset(dst, 0, SNES_WIDTH * 4);
    if (wdst) memset(wdst, 0, (SNES_WIDTH + 2 * extra) * 4);
    return;
  }
  /* which columns this line covers */
  const SnesWideHooks *hk = (extra && p->w) ? &p->w->hooks : NULL;
  bool wide = extra && (!hk || !hk->line_wide || hk->line_wide(hk->user, line));
  int x0 = wide ? -extra : 0, x1 = wide ? SNES_WIDTH + extra : SNES_WIDTH;
  OFS = extra; CW = SNES_WIDTH + 2 * extra;

  static LayerLine L[NLAYERS];
  int mode = p->bgmode & 7;
  uint8_t used = p->tm | p->ts;
  if (mode == 7) {
    render_mode7(p, line, &L[L_BG1], &L[L_BG2]);
    memset(L[L_BG3].opaque, 0, CW); memset(L[L_BG4].opaque, 0, CW);
  } else {
    for (int l = 0; l < 4; l++) {
      SnesBgSource src, *srcp = NULL;
      memset(&src, 0, sizeof src);
      if (wide && hk && hk->bg_source && hk->bg_source(hk->user, l, line, &src)) { srcp = &src; src.view = false; }
      if (used & (1 << l)) render_bg(p, l, line, &L[l], x0, x1, srcp);
      else memset(L[l].opaque, 0, CW);
    }
  }
  if (used & 0x10) render_obj(p, line, &L[L_OBJ], x0, x1, wide);
  else memset(L[L_OBJ].opaque, 0, CW);

  static uint32_t row[LW];
  compose(p, L, x0, x1, p->cgram[0], true, row);
  for (int x = x0; x < x1; x++) {
    if (x >= 0 && x < SNES_WIDTH) dst[x] = row[x - x0];
    if (wdst) wdst[x + extra] = row[x - x0];
  }
  if (wdst && !wide) {                              /* narrow line: black margins */
    memset(wdst, 0, extra * 4);
    memset(wdst + extra + SNES_WIDTH, 0, extra * 4);
  }
}

/* snes_sprite_opaque (snes.h): whether a sprite (as snes_render_view takes
 * them) has a pixel at column col, row row of itself (0, 0 = its top-left as
 * drawn, flips applied), from the captured PPU state, else the live one */
bool ppu_sprite_opaque(Snes *s, const SnesViewSprite *e, int col, int row) {
  const Ppu *c = (P->w && P->w->cap_valid) ? P->w->cap : P;
  int size_sel = c->obsel >> 5;
  int w = obj_sizes[size_sel][e->large & 1][0], h = obj_sizes[size_sel][e->large & 1][1];
  if (col < 0 || row < 0 || col >= w || row >= h) return false;
  uint8_t tile = e->attr & 0xFF, attr = e->attr >> 8;
  uint16_t name_base = (c->obsel & 7) << 13;
  uint16_t name_sel = (((c->obsel >> 3) & 3) + 1) << 12;
  int sy = (attr & 0x80) ? h - 1 - row : row;
  int fx = (attr & 0x40) ? w - 1 - col : col;
  uint16_t base = name_base + ((attr & 1) ? name_sel : 0);
  int t = (tile & 0xF0) | ((tile + (fx >> 3)) & 0x0F);
  t = (t + ((sy >> 3) << 4)) & 0xFF;
  uint16_t a = (base + t * 16 + (sy & 7)) & 0x7FFF;
  int shift = 7 - (fx & 7);
  uint16_t w0 = c->vram[a], w1 = c->vram[(a + 8) & 0x7FFF];
  return ((w0 >> shift) & 1) | ((w0 >> (8 + shift)) & 1) | ((w1 >> shift) & 1) | ((w1 >> (8 + shift)) & 1);
}
/* snes_bg_opaque (snes.h): whether a BG layer's 8 x 8 tile (a tilemap entry)
 * has a pixel at fx, fy of itself (flips applied), with the captured PPU
 * state (else the live one) */
bool ppu_bg_opaque(Snes *s, int layer, uint16_t e, int fx, int fy) {
  const Ppu *c = (P->w && P->w->cap_valid) ? P->w->cap : P;
  int bpp = bg_bpp[c->bgmode & 7][layer & 3];
  if (!bpp || fx < 0 || fy < 0 || fx > 7 || fy > 7) return false;
  if (e & 0x4000) fx = 7 - fx;
  if (e & 0x8000) fy = 7 - fy;
  uint16_t chr_base = ((c->bgnba[(layer & 3) >> 1] >> ((layer & 1) * 4)) & 0x0F) << 12;
  uint16_t base = (uint16_t)((chr_base + (e & 0x3FF) * bpp * 4) & 0x7FFF);
  for (int plane = 0; plane < bpp; plane += 2) {
    uint16_t w = c->vram[(base + plane * 4 + fy) & 0x7FFF];
    if ((w >> (7 - fx)) & 0x0101) return true;
  }
  return false;
}
int ppu_sprite_size(Snes *s, const SnesViewSprite *e, int *h) {
  const Ppu *c = (P->w && P->w->cap_valid) ? P->w->cap : P;
  int size_sel = c->obsel >> 5;
  *h = obj_sizes[size_sel][e->large & 1][1];
  return obj_sizes[size_sel][e->large & 1][0];
}

/* snes_render_view (snes.h) */
void ppu_render_view(Snes *s, int x0, int y0, int w, int h, unsigned layers,
                     const SnesViewSprite *spr, int nspr, int back_last, uint32_t *out, int stride) {
  PpuWide *pw = P->w;
  if (!pw || !pw->cap_valid || w <= 0 || h <= 0) return;
  if (w > LW) w = LW;
  Ppu *c = pw->cap;
  const SnesWideHooks *hk = &pw->hooks;
  static LayerLine L[NLAYERS];
  OFS = -x0; CW = w;
  if (back_last < 1) back_last = 1;
  if (back_last > SNES_HEIGHT_MAX) back_last = SNES_HEIGHT_MAX;
  for (int r = 0; r < h; r++) {
    int line = y0 + r;
    for (int l = 0; l < 4; l++) {
      if (!(layers & (1u << l)) || (c->bgmode & 7) == 7) { memset(L[l].opaque, 0, CW); continue; }
      SnesBgSource src;
      memset(&src, 0, sizeof src);
      src.view = true;
      bool use = hk->bg_source && hk->bg_source(hk->user, l, line, &src);
      src.view = true;
      render_bg(c, l, line, &L[l], x0, x0 + w, use ? &src : NULL);
    }
    if (layers & 0x10) render_obj_view(c, line, &L[L_OBJ], x0, x0 + w, spr, nspr);
    else memset(L[L_OBJ].opaque, 0, CW);
    int bl = line < 1 ? 1 : line > back_last ? back_last : line;
    compose(c, L, x0, x0 + w, pw->backdrop[bl], layers & 0x20, out + (size_t)r * stride);
  }
}

void ppu_end_frame(Snes *s) {
  Ppu *p = P;
  int h = s->vblank_line - 1;                      /* 224 or 239 lines drawn */
  if (h > SNES_HEIGHT_MAX) h = SNES_HEIGHT_MAX;
  p->front_height = h;
  memcpy(p->front, p->framebuffer, (size_t)SNES_WIDTH * h * 4);
  memset(p->front + SNES_WIDTH * h, 0, (size_t)SNES_WIDTH * (SNES_HEIGHT_MAX - h) * 4);   /* (black below) */
  if (p->w) {
    p->w->front_extra = p->wide;
    int ww = SNES_WIDTH + 2 * p->wide;
    if (p->wide) {
      memcpy(p->w->front, p->w->fb, (size_t)ww * h * 4);
      memset(p->w->front + (size_t)ww * h, 0, (size_t)ww * (SNES_HEIGHT_MAX - h) * 4);
    }
  }
  p->wide = p->wide_next;                          /* a new width starts with a frame */
  if (!(p->inidisp & 0x80)) p->oamadd = p->oamadd_reload;
}
