/*
 * Hero mode's graphics: sprite pages, animations and the renderer
 * (hero_gfx.h, docs/MODES.md).
 *
 * What the game does, and what this copies:
 * - A troop class's graphics are uploaded from ROM bank 03 to its type
 *   slot's places in VRAM when a troop comes out (04:CBC1 states 1-5,
 *   src/game/units.c): $400 bytes from class * $400 + $B4AC to word $400 +
 *   slot * $100; $80 from 00:85B6[class] + $D0AC / $D2AC to word
 *   85B6[slot] / 2 + $C00 / $D00; $40 from class * $400 + $9A2C / $9C2C to
 *   word 85B6[slot] / 4 + $200 / $300. Here the slot is always 0.
 * - Its walk cycle, 6 frames of 16 x 16, is copied from 03:98AC + class *
 *   $400 (each frame's top row of two tiles at + f * $40, bottom at + $200
 *   more) into a ring at 7F:3A68 that's streamed to VRAM 0 (04:C87A,
 *   00:82D0): a walking unit is the single 16 x 16 sprite of its slot's
 *   cell.
 * - Its animations: 00:9273 + 8 x slot (fight, climb, fall, die, hurt),
 *   each overridden by 04:9ED6 + its template (00:F31E[class]) when that
 *   isn't negative; health and strength at 04:9EE0 / 9EE2 + template.
 * - Part lists: 9-byte records from table $93B3 (facing right) or $BE66
 *   (left), at the list's offset: +0 flags (0 = the frame's end; bit 1 =
 *   palette from the object), +1 dx, +3 dy, +5 OAM tile word, +7 size. A
 *   frame's end record is read in $93B3: bit 6 = the object's own sprite
 *   too, bit 7 = the list's end (its word at +1 = where it loops), else the
 *   next frame starts right after it (src/game/sprites.c).
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "hero_gfx.h"

enum { SPR_WORDS = 0x2000 };           /* sprite VRAM: two name tables of 256 tiles */

struct HeroGfx {
  const uint8_t *rom;
  size_t rom_size;
  HeroCapture cap;
  uint16_t page[HERO_PAGES][SPR_WORDS];
  uint32_t color[HERO_TEAMS][256];       /* XRGB8888; team 1 differs in the sprite palettes */
  HeroAnim anim[HERO_PAGES][HERO_ANIMS];
  int health[HERO_PAGES], strength[HERO_PAGES];
  HeroPart parts[HERO_MAX_PARTS];
  int nparts;
  uint8_t glyph_w[128], glyph_l[128];    /* the font's widths and left edges (proportional spacing) */
  uint32_t font_color[3][16];            /* per HeroTextStyle */
  uint32_t sky[256];                     /* the backdrop's colour per screen line (the game changes it by HDMA) */
  int sky_lines;
};

/* ---- the ROM (LoROM) ---- */

static uint8_t rom8(const HeroGfx *g, uint32_t a) {
  size_t o = ((a >> 16) & 0x7F) * 0x8000u + (a & 0x7FFF);
  return o < g->rom_size ? g->rom[o] : 0;
}
static uint16_t rom16(const HeroGfx *g, uint32_t a) { return (uint16_t)(rom8(g, a) | rom8(g, a + 1) << 8); }

static void rom_words(const HeroGfx *g, uint16_t *dst, uint32_t src, int words) {
  for (int i = 0; i < words; i++) dst[i] = rom16(g, src + 2u * (uint32_t)i);
}

/* ---- colours ---- */

static uint32_t rgb(uint16_t c) {
  uint32_t r = c & 31, gg = (c >> 5) & 31, b = (c >> 10) & 31;
  r = r << 3 | r >> 2; gg = gg << 3 | gg >> 2; b = b << 3 | b >> 2;
  return r << 16 | gg << 8 | b;
}

/* a colour's hue turned by `delta` degrees if it's in lo..hi and saturated
 * enough (palette swaps computed here, not new art) */
static uint32_t hue_shift(uint32_t c, double lo, double hi, double delta) {
  double r = ((c >> 16) & 255) / 255.0, gg = ((c >> 8) & 255) / 255.0, b = (c & 255) / 255.0;
  double mx = fmax(r, fmax(gg, b)), mn = fmin(r, fmin(gg, b)), d = mx - mn;
  if (mx <= 0 || d / mx < 0.25) return c;
  double h;
  if (mx == r) h = fmod((gg - b) / d, 6.0);
  else if (mx == gg) h = (b - r) / d + 2;
  else h = (r - gg) / d + 4;
  h *= 60;
  if (h < 0) h += 360;
  if (h < lo || h > hi) return c;
  h = fmod(h + delta + 360, 360);
  double s = d / mx, v = mx, cc = v * s, x = cc * (1 - fabs(fmod(h / 60, 2) - 1)), m = v - cc;
  double rr, g2, bb;
  if (h < 60) { rr = cc; g2 = x; bb = 0; } else if (h < 120) { rr = x; g2 = cc; bb = 0; }
  else if (h < 180) { rr = 0; g2 = cc; bb = x; } else if (h < 240) { rr = 0; g2 = x; bb = cc; }
  else if (h < 300) { rr = x; g2 = 0; bb = cc; } else { rr = cc; g2 = 0; bb = x; }
  return (uint32_t)lround((rr + m) * 255) << 16 | (uint32_t)lround((g2 + m) * 255) << 8 | (uint32_t)lround((bb + m) * 255);
}

/* team 1: the greens and cyans of the sprite palettes turned red */
static uint32_t team_shift(uint32_t c) { return hue_shift(c, 70, 200, -120); }

void hero_gfx_bg_team_palette(HeroGfx *g, int from, int to) {
  for (int i = 0; i < 16; i++) g->color[0][to * 16 + i] = hue_shift(g->color[0][from * 16 + i], 180, 300, 125);   /* blues: red */
}

/* ---- part lists ---- */

bool hero_gfx_load_list(HeroGfx *g, uint16_t list, HeroAnim *out) {
  memset(out, 0, sizeof *out);
  if (!list) return true;
  for (int right = 0; right < 2; right++) {
    uint32_t base = right ? 0x0093B3 : 0x00BE66;
    uint16_t x = list;
    int n = 0;
    for (;;) {
      if (n == HERO_MAX_FRAMES) break;
      HeroFrame *f = &out->frame[right][n];
      f->first = (uint16_t)g->nparts;
      f->count = 0;
      int guard = 0;
      while ((rom8(g, base + x) & 0x1F) && guard++ < 64) {
        if (g->nparts == HERO_MAX_PARTS) return false;
        HeroPart *p = &g->parts[g->nparts++];
        p->dx = (int16_t)rom16(g, base + 1 + x);
        p->dy = (int16_t)rom16(g, base + 3 + x);
        p->attr = rom16(g, base + 5 + x);
        p->large = rom16(g, base + 7 + x) & 1;
        p->own_palette = !(rom8(g, base + x) & 0x02);
        f->count++;
        x = (uint16_t)(x + 9);
      }
      n++;
      uint8_t end = rom8(g, 0x0093B3 + x);
      if (end & 0x80) { out->loops = true; break; }
      x = (uint16_t)(x + 1);
    }
    out->frames = n;
  }
  return true;
}

/* the walk cycle: frame f is the 16 x 16 cell at tile 2f, its palette the object's */
static void walk_anim(HeroGfx *g, HeroAnim *a) {
  memset(a, 0, sizeof *a);
  for (int right = 0; right < 2; right++)
    for (int f = 0; f < HERO_WALK_FRAMES; f++) {
      HeroFrame *fr = &a->frame[right][f];
      fr->first = (uint16_t)g->nparts;
      fr->count = 1;
      HeroPart *p = &g->parts[g->nparts++];
      memset(p, 0, sizeof *p);
      p->attr = (uint16_t)(2 * f);
      p->large = 1;
    }
  a->frames = HERO_WALK_FRAMES;
  a->loops = true;
}

/* ---- setup ---- */

static void draw_parallax_at(HeroGfx *g, uint32_t *fb, int w, int h, int camx, int camy);
static void draw_level_at(HeroGfx *g, uint32_t *fb, int w, int h, int camx, int camy);

/* The sky: the game changes the backdrop colour line by line (HDMA), which
 * the capture doesn't hold. Its picture of the frame does: our render of
 * the same view (the play area: the game's screen pixel (x, line) is map
 * pixel ($A0 - 4 + x, $A4 + line)), and on each line the game's commonest
 * colour where ours shows only the backdrop. Lines with none (the black
 * frame at the top, the ground) take the nearest line's. */
static void sky_from_frame(HeroGfx *g) {
  const HeroCapture *c = &g->cap;
  enum { W = 256, H = 168 };              /* the play area (the status bar below) */
  static uint32_t fb[W * H];
  const uint32_t none = 0xFF000000u;
  for (int i = 0; i < W * H; i++) fb[i] = none;
  int camx = (int16_t)(c->wram[0xA0] | c->wram[0xA1] << 8) - 4, camy = (int16_t)(c->wram[0xA4] | c->wram[0xA5] << 8);
  draw_parallax_at(g, fb, W, H, camx, camy);
  draw_level_at(g, fb, W, H, camx, camy);
  int have = 0;
  for (int y = 0; y < H; y++) {
    uint32_t best = none;
    int best_n = 0;
    for (int x = 0; x < W; x++) {
      if (fb[y * W + x] != none) continue;
      uint32_t col = c->frame[y * W + x] & 0xFFFFFF;
      if (!col) continue;                 /* the frame's black border */
      int n = 0;
      for (int k = 0; k < W; k++) n += fb[y * W + k] == none && (c->frame[y * W + k] & 0xFFFFFF) == col;
      if (n > best_n) { best_n = n; best = col; }
    }
    g->sky[y] = best;
    if (best != none) have++;
  }
  if (!have) return;                      /* no sky seen: the plain backdrop */
  for (int y = 0; y < H; y++)             /* the gaps: the nearest line's colour */
    if (g->sky[y] == none) {
      for (int d = 1; d < H; d++) {
        if (y - d >= 0 && g->sky[y - d] != none) { g->sky[y] = g->sky[y - d]; break; }
        if (y + d < H && g->sky[y + d] != none && !(g->sky[y + d] & 0xFF000000u)) { g->sky[y] = g->sky[y + d]; break; }
      }
    }
  g->sky_lines = H;
}

/* ---- the font ---- */

static void font_setup(HeroGfx *g) {
  if (!g->cap.has_font) return;
  for (int ch = 0; ch < 128; ch++) {
    int right = -1, left = 8;
    for (int y = 0; y < 8; y++)
      for (int x = 0; x < 8; x++)
        if (g->cap.font[ch][y * 8 + x]) { if (x > right) right = x; if (x < left) left = x; }
    g->glyph_l[ch] = (uint8_t)(right < 0 ? 0 : left);
    g->glyph_w[ch] = (uint8_t)(right < 0 ? 4 : right - left + 2);
  }
  for (int i = 0; i < 16; i++) {
    uint32_t c = rgb(g->cap.font_pal[i]);
    int r = c >> 16 & 255, gg = c >> 8 & 255, b = c & 255;
    int l = (r * 77 + gg * 151 + b * 28) >> 8;
    g->font_color[HERO_TEXT_NORMAL][i] = c;
    /* (the game's text is gold already: the plain style is a pale grey) */
    int p = 60 + l * 3 / 4, d = l * 5 / 8;
    g->font_color[HERO_TEXT_NORMAL][i] = (uint32_t)(p << 16 | p << 8 | p);
    g->font_color[HERO_TEXT_DIM][i] = (uint32_t)(d << 16 | d << 8 | d);
    g->font_color[HERO_TEXT_GOLD][i] = c;
  }
}

bool hero_gfx_has_font(const HeroGfx *g) { return g->cap.has_font; }

int hero_text_width(const HeroGfx *g, const char *s, int scale) {
  int n = 0;
  for (; *s; s++) n += g->cap.has_font ? g->glyph_w[*s & 127] : 8;
  return n * scale;
}

int hero_text_draw(const HeroGfx *g, uint32_t *fb, int w, int h, int stride, int x, int y,
                   const char *s, int scale, HeroTextStyle style) {
  const uint32_t *col = g->font_color[style];
  for (; *s; s++) {
    int ch = *s & 127;
    if (!g->cap.has_font) { x += 8 * scale; continue; }
    const uint8_t *gl = g->cap.font[ch];
    x -= g->glyph_l[ch] * scale;
    for (int py = 0; py < 8 * scale; py++) {
      int yy = y + py;
      if (yy < 0 || yy >= h) continue;
      uint32_t *row = fb + (size_t)yy * (size_t)stride;
      for (int px = 0; px < 8 * scale; px++) {
        int xx = x + px;
        if (xx < 0 || xx >= w) continue;
        uint8_t ci = gl[(py / scale) * 8 + px / scale];
        if (ci) row[xx] = col[ci];
      }
    }
    x += (g->glyph_l[ch] + g->glyph_w[ch]) * scale;
  }
  return x;
}

void hero_arrow(const HeroGfx *g, uint32_t *fb, int w, int h, int stride, int x, int y, int dir, int scale, HeroTextStyle style) {
  uint32_t c = g->font_color[style][g->cap.has_font ? 1 : 0], edge = g->font_color[style][g->cap.has_font ? 15 : 0];
  if (g->cap.has_font) {  /* the font's brightest and darkest colours */
    int best = -1, worst = 1 << 30;
    for (int i = 1; i < 16; i++) {
      uint32_t k = g->font_color[style][i];
      int l = (int)((k >> 16 & 255) + (k >> 8 & 255) + (k & 255));
      if (l > best) { best = l; c = k; }
      if (l < worst) { worst = l; edge = k; }
    }
  }
  /* a 5 x 7 triangle pointing left (dir < 0) or right, with a dark edge */
  for (int py = 0; py < 7 * scale; py++)
    for (int px = 0; px < 6 * scale; px++) {
      int ry = py / scale, rx = px / scale;
      int span = 3 - (ry < 3 ? 3 - ry : ry - 3);   /* 0..3 */
      int col = dir < 0 ? 4 - rx : rx;
      if (col > span + 1) continue;
      int xx = x + px, yy = y + py;
      if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
      fb[(size_t)yy * (size_t)stride + (size_t)xx] = col == span + 1 || ry == 0 || ry == 6 ? edge : c;
    }
}

void hero_shade_rect(uint32_t *fb, int w, int h, int stride, int x, int y, int rw, int rh, int keep) {
  int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y, x1 = x + rw > w ? w : x + rw, y1 = y + rh > h ? h : y + rh;
  for (int yy = y0; yy < y1; yy++) {
    uint32_t *row = fb + (size_t)yy * (size_t)stride;
    for (int xx = x0; xx < x1; xx++) {
      uint32_t c = row[xx];
      row[xx] = (((c >> 16 & 255) * (uint32_t)keep >> 8) << 16) | (((c >> 8 & 255) * (uint32_t)keep >> 8) << 8) | ((c & 255) * (uint32_t)keep >> 8);
    }
  }
}

HeroGfx *hero_gfx_create(const uint8_t *rom, size_t size, const HeroCapture *cap) {
  if (size % 0x8000 == 512) { rom += 512; size -= 512; }   /* copier header */
  if (size < 0x80000) return NULL;
  HeroGfx *g = calloc(1, sizeof *g);
  if (!g) return NULL;
  g->rom = rom;
  g->rom_size = size;
  g->cap = *cap;
  for (int i = 0; i < 256; i++) {
    g->color[0][i] = g->color[1][i] = rgb(cap->cgram[i]);
    if (i >= 128) g->color[1][i] = team_shift(g->color[0][i]);
  }
  const uint8_t *ring = cap->wram + 0x13A68;   /* 7F:3A68: 6 frames of 1 KB */
  for (int c = 0; c < HERO_PAGES; c++) {
    uint16_t *p = g->page[c];
    memcpy(p, cap->vram, sizeof g->page[c]);
    if (c < HERO_CLASSES) {
      uint32_t k = 0x030000u + (uint32_t)c * 0x400;
      uint16_t by_class = rom16(g, 0x0085B6 + 2u * (uint32_t)c);
      rom_words(g, p + 0x400, k + 0xB4AC, 0x200);
      rom_words(g, p + 0xC00, 0x030000u + (uint16_t)(by_class + 0xD0AC), 0x40);
      rom_words(g, p + 0xD00, 0x030000u + (uint16_t)(by_class + 0xD2AC), 0x40);
      rom_words(g, p + 0x200, k + 0x9A2C, 0x20);
      rom_words(g, p + 0x300, k + 0x9C2C, 0x20);
      for (int f = 0; f < HERO_WALK_FRAMES; f++) {
        rom_words(g, p + 0x20 * f, k + 0x98AC + 0x40u * (uint32_t)f, 0x20);
        rom_words(g, p + 0x100 + 0x20 * f, k + 0x98AC + 0x200 + 0x40u * (uint32_t)f, 0x20);
      }
    } else {                                     /* the king: cell 6 of the level's ring */
      for (int f = 0; f < HERO_WALK_FRAMES; f++)
        for (int i = 0; i < 0x20; i++) {
          const uint8_t *top = ring + f * 0x400 + 6 * 32, *bot = top + 0x200;
          p[0x20 * f + i] = (uint16_t)(top[2 * i] | top[2 * i + 1] << 8);
          p[0x100 + 0x20 * f + i] = (uint16_t)(bot[2 * i] | bot[2 * i + 1] << 8);
        }
    }
    /* animations: the slot's lists (slot 0; the king's slot 6), the class's overrides */
    uint16_t slot = c < HERO_CLASSES ? 0 : 6;
    uint16_t rec = c < HERO_CLASSES ? rom16(g, 0x00F31E + 2u * (uint32_t)c) : 0x0304;
    for (int i = 0; i < 5; i++) {
      uint16_t list = rom16(g, 0x009273 + 8u * slot + 2u * (uint32_t)i);
      uint16_t v = rom16(g, 0x049ED6 + rec + 2u * (uint32_t)i);
      if (c < HERO_CLASSES && !(v & 0x8000)) list = v;
      if (!hero_gfx_load_list(g, list, &g->anim[c][i])) { free(g); return NULL; }
    }
    walk_anim(g, &g->anim[c][HERO_ANIM_WALK]);
    g->health[c] = rom16(g, 0x049EE0 + rec);
    g->strength[c] = rom16(g, 0x049EE2 + rec);
  }
  sky_from_frame(g);
  font_setup(g);
  return g;
}

void hero_gfx_destroy(HeroGfx *g) { free(g); }

const HeroAnim *hero_gfx_anim(const HeroGfx *g, int page, HeroAnimKind kind) { return &g->anim[page][kind]; }
const HeroPart *hero_gfx_parts(const HeroGfx *g) { return g->parts; }
int hero_gfx_class_health(const HeroGfx *g, int page) { return g->health[page]; }
int hero_gfx_class_strength(const HeroGfx *g, int page) { return g->strength[page]; }
const uint16_t *hero_gfx_map(const HeroGfx *g) { return (const uint16_t *)(g->cap.wram + 0x2000); }
uint16_t hero_gfx_tile_attr(const HeroGfx *g, uint16_t w) {
  uint32_t a = 0xE100u + 2u * (w & 0x3FF);
  return (uint16_t)(g->cap.wram[a] | g->cap.wram[a + 1] << 8);
}

/* ---- rendering ---- */

typedef struct {
  HeroGfx *g;
  uint32_t *fb;
  int w, h, stride, camx, camy;
} View;

/* a 4bpp / 2bpp pixel of the 8 x 8 tile at word address `base` */
static int pix4(const uint16_t *vram, uint32_t base, int x, int y) {
  uint16_t lo = vram[(base + (uint32_t)y) & 0x7FFF], hi = vram[(base + 8 + (uint32_t)y) & 0x7FFF];
  int s = 7 - x;
  return ((lo >> s) & 1) | ((lo >> (s + 8)) & 1) << 1 | ((hi >> s) & 1) << 2 | ((hi >> (s + 8)) & 1) << 3;
}
static int pix2(const uint16_t *vram, uint32_t base, int x, int y) {
  uint16_t lo = vram[(base + (uint32_t)y) & 0x7FFF];
  int s = 7 - x;
  return ((lo >> s) & 1) | ((lo >> (s + 8)) & 1) << 1;
}

/* the level (BG2): 8 x 8 tiles from the map, 4bpp, this priority */
static void draw_level(View *v, const uint16_t *map, int prio) {
  const HeroCapture *c = &v->g->cap;
  uint32_t chr = (uint32_t)((c->ppu.bgnba[0] >> 4) & 0xF) << 12;
  for (int y = 0; y < v->h; y++) {
    int my = v->camy + y;
    if (my < 0 || my >= 64 * 8) continue;
    uint32_t *row = v->fb + (size_t)y * (size_t)v->stride;
    for (int x = 0; x < v->w; x++) {
      int mx = v->camx + x;
      if (mx < 0 || mx >= 256 * 8) continue;
      uint16_t e = map[(my >> 3) * 256 + (mx >> 3)];
      if (((e >> 13) & 1) != prio) continue;
      int px = mx & 7, py = my & 7;
      if (e & 0x4000) px = 7 - px;
      if (e & 0x8000) py = 7 - py;
      int ci = pix4(c->vram, chr + (uint32_t)(e & 0x3FF) * 16, px, py);
      if (ci) row[x] = v->g->color[0][((e >> 10) & 7) * 16 + ci];
    }
  }
}

/* the parallax background (BG3): 16 x 16 tiles, 2bpp, scrolled a quarter of
 * the camera (00:8478: x / 4, y / 4 - $38) */
static void draw_parallax(View *v, int prio) {
  const HeroCapture *c = &v->g->cap;
  uint32_t map = (uint32_t)(c->ppu.bgsc[2] & 0xFC) << 8, chr = (uint32_t)(c->ppu.bgnba[1] & 0xF) << 12;
  int big = (c->ppu.bgmode >> 6) & 1, ts = big ? 16 : 8;
  int mw = (c->ppu.bgsc[2] & 1) ? 64 : 32, mh = (c->ppu.bgsc[2] & 2) ? 64 : 32;
  int hofs = v->camx >> 2, vofs = (v->camy >> 2) - 0x38;
  for (int y = 0; y < v->h; y++) {
    uint32_t *row = v->fb + (size_t)y * (size_t)v->stride;
    int by = (y + vofs) & (mh * ts - 1);
    for (int x = 0; x < v->w; x++) {
      int bx = (x + hofs) & (mw * ts - 1);
      int tx = bx / ts, ty = by / ts;
      uint32_t at = map + (uint32_t)((ty & 31) * 32 + (tx & 31)) + (uint32_t)((tx >> 5) * 0x400) + (uint32_t)((ty >> 5) * (mw > 32 ? 0x800 : 0x400));
      uint16_t e = c->vram[at & 0x7FFF];
      if (((e >> 13) & 1) != prio) continue;
      int px = bx % ts, py = by % ts;
      if (e & 0x4000) px = ts - 1 - px;
      if (e & 0x8000) py = ts - 1 - py;
      uint32_t t = (uint32_t)(e & 0x3FF) + (uint32_t)(px >> 3) + (uint32_t)(py >> 3) * 16;
      int ci = pix2(c->vram, chr + t * 8, px & 7, py & 7);
      if (ci) row[x] = v->g->color[0][((e >> 10) & 7) * 4 + ci];
    }
  }
}

/* how a sprite is drawn beyond OAM's: translucent, squashed around a point */
typedef struct {
  int alpha;                 /* 0 or 256: opaque */
  int kx, ky;                /* 1/256 */
  int pivx, pivy;            /* screen px */
  uint32_t tint;             /* a colour mixed in, tint_k out of 256 of it */
  int tint_k;
} Xform;
static const Xform PLAIN = { 0, 256, 256, 0, 0, 0, 0 };

static inline uint32_t mix(uint32_t c, uint32_t t, int k) {
  uint32_t rb = ((c & 0xFF00FF) * (uint32_t)(256 - k) + (t & 0xFF00FF) * (uint32_t)k) >> 8;
  uint32_t g = ((c & 0x00FF00) * (uint32_t)(256 - k) + (t & 0x00FF00) * (uint32_t)k) >> 8;
  return (rb & 0xFF00FF) | (g & 0x00FF00);
}

static inline void put(View *v, int xx, int yy, uint32_t c, int alpha) {
  uint32_t *d = &v->fb[(size_t)yy * (size_t)v->stride + (size_t)xx];
  if (alpha <= 0 || alpha >= 256) { *d = c; return; }
  uint32_t o = *d, rb = ((c & 0xFF00FF) * (uint32_t)alpha + (o & 0xFF00FF) * (uint32_t)(256 - alpha)) >> 8;
  uint32_t g = ((c & 0x00FF00) * (uint32_t)alpha + (o & 0x00FF00) * (uint32_t)(256 - alpha)) >> 8;
  *d = (rb & 0xFF00FF) | (g & 0x00FF00);
}

/* one OAM-style sprite from a page at screen (sx, sy) */
static void draw_sprite_x(View *v, const uint16_t *page, int sx, int sy, uint16_t attr, int large, const uint32_t *colors, const Xform *xf) {
  int size = large ? 16 : 8;
  const HeroCapture *c = &v->g->cap;
  uint32_t name_sel = (uint32_t)(((c->ppu.obsel >> 3) & 3) + 1) << 12;
  int pal = 128 + ((attr >> 9) & 7) * 16;
  int tile = attr & 0x1FF;
  /* the screen rectangle it covers; each screen pixel's source pixel */
  int x0 = sx, y0 = sy, x1 = sx + size, y1 = sy + size;
  bool scaled = xf->kx != 256 || xf->ky != 256;
  if (scaled) {
    x0 = xf->pivx + (int)floorf((float)(sx - xf->pivx) * (float)xf->kx / 256.0f);
    x1 = xf->pivx + (int)ceilf((float)(sx + size - xf->pivx) * (float)xf->kx / 256.0f);
    y0 = xf->pivy + (int)floorf((float)(sy - xf->pivy) * (float)xf->ky / 256.0f);
    y1 = xf->pivy + (int)ceilf((float)(sy + size - xf->pivy) * (float)xf->ky / 256.0f);
  }
  for (int yy = y0; yy < y1; yy++) {
    if (yy < 0 || yy >= v->h) continue;
    int y = scaled ? xf->pivy + (int)floorf(((float)yy + 0.5f - (float)xf->pivy) * 256.0f / (float)xf->ky) - sy : yy - sy;
    if (y < 0 || y >= size) continue;
    int py = (attr & 0x8000) ? size - 1 - y : y;
    for (int xx = x0; xx < x1; xx++) {
      if (xx < 0 || xx >= v->w) continue;
      int x = scaled ? xf->pivx + (int)floorf(((float)xx + 0.5f - (float)xf->pivx) * 256.0f / (float)xf->kx) - sx : xx - sx;
      if (x < 0 || x >= size) continue;
      int px = (attr & 0x4000) ? size - 1 - x : x;
      int t = (tile & 0x100) | ((((tile >> 4) + (py >> 3)) & 0xF) << 4) | ((tile + (px >> 3)) & 0xF);
      uint32_t base = (t & 0x100 ? name_sel : 0) + (uint32_t)(t & 0xFF) * 16;
      int ci = pix4(page, base & (SPR_WORDS - 1), px & 7, py & 7);
      if (ci) put(v, xx, yy, xf->tint_k ? mix(colors[pal + ci], xf->tint, xf->tint_k) : colors[pal + ci], xf->alpha);
    }
  }
}

static void draw_sprites(View *v, const HeroDraw *d, int n, int prio) {
  HeroGfx *g = v->g;
  for (int i = 0; i < n; i++) {
    if (d[i].single) {
      if (((d[i].sprite >> 12) & 3) == prio) {
        Xform xf = PLAIN;
        xf.alpha = d[i].alpha; xf.tint = d[i].tint; xf.tint_k = d[i].tint_k;
        draw_sprite_x(v, g->page[d[i].page], d[i].x - v->camx, d[i].y - v->camy - 1, d[i].sprite, d[i].single_large, g->color[d[i].team & 1], &xf);
      }
      continue;
    }
    const HeroAnim *a = d[i].list ? d[i].list : &g->anim[d[i].page][d[i].anim];
    if (!a->frames) continue;
    Xform xf = { d[i].alpha, d[i].scale_x ? d[i].scale_x : 256, d[i].scale_y ? d[i].scale_y : 256,
                 d[i].x + 8 - v->camx, d[i].y + 16 - v->camy - 1, d[i].tint, d[i].tint_k };
    const HeroFrame *f = &a->frame[d[i].facing_right ? 1 : 0][d[i].frame % a->frames];
    uint16_t obj_attr = (uint16_t)(d[i].obj_attr | (d[i].facing_right ? 0x4000 : 0));
    for (int k = 0; k < f->count; k++) {
      const HeroPart *p = &g->parts[f->first + k];
      uint16_t attr = p->attr;
      const uint32_t *colors = g->color[0];
      if (!p->own_palette) {
        attr = (uint16_t)((attr & 0xF1FF) | obj_attr);
        colors = g->color[d[i].team & 1];
      }
      if (((attr >> 12) & 3) != prio) continue;
      draw_sprite_x(v, g->page[d[i].page], d[i].x + p->dx - v->camx, d[i].y + p->dy - v->camy - 1, attr, p->large, colors, &xf);
    }
  }
}

void hero_gfx_render(HeroGfx *g, uint32_t *fb, int w, int h, int stride, int camx, int camy,
                     const uint16_t *map, const HeroDraw *draws, int ndraws) {
  View v = { g, fb, w, h, stride, camx, camy };
  if (!map) map = hero_gfx_map(g);
  for (int y = 0; y < h; y++) {
    uint32_t back = g->sky_lines ? g->sky[(int64_t)y * g->sky_lines / h] : g->color[0][0];
    for (int x = 0; x < w; x++) fb[(size_t)y * (size_t)stride + (size_t)x] = back;
  }
  /* mode 1, back to front: BG3.0, S0, BG3.1, S1, BG2.0, S2, BG2.1, S3 (BG1 is the status bar: left out) */
  draw_parallax(&v, 0);
  draw_sprites(&v, draws, ndraws, 0);
  draw_parallax(&v, 1);
  draw_sprites(&v, draws, ndraws, 1);
  draw_level(&v, map, 0);
  draw_sprites(&v, draws, ndraws, 2);
  draw_level(&v, map, 1);
  draw_sprites(&v, draws, ndraws, 3);
}

void hero_gfx_render_sprites(HeroGfx *g, uint32_t *fb, int w, int h, int stride, int camx, int camy,
                             const HeroDraw *draws, int ndraws) {
  View v = { g, fb, w, h, stride, camx, camy };
  for (int prio = 0; prio < 4; prio++) draw_sprites(&v, draws, ndraws, prio);
}

static void draw_parallax_at(HeroGfx *g, uint32_t *fb, int w, int h, int camx, int camy) {
  View v = { g, fb, w, h, w, camx, camy };
  draw_parallax(&v, 0);
  draw_parallax(&v, 1);
}
static void draw_level_at(HeroGfx *g, uint32_t *fb, int w, int h, int camx, int camy) {
  View v = { g, fb, w, h, w, camx, camy };
  draw_level(&v, hero_gfx_map(g), 0);
  draw_level(&v, hero_gfx_map(g), 1);
}

void hero_gfx_draw_tile(const HeroGfx *g, uint32_t *fb, int w, int h, int stride, int x, int y,
                        uint16_t e, int alpha, uint32_t tint) {
  const HeroCapture *c = &g->cap;
  uint32_t chr = (uint32_t)((c->ppu.bgnba[0] >> 4) & 0xF) << 12;
  for (int py = 0; py < 8; py++) {
    int yy = y + py;
    if (yy < 0 || yy >= h) continue;
    for (int px = 0; px < 8; px++) {
      int xx = x + px;
      if (xx < 0 || xx >= w) continue;
      int sx = (e & 0x4000) ? 7 - px : px, sy = (e & 0x8000) ? 7 - py : py;
      int ci = pix4(c->vram, chr + (uint32_t)(e & 0x3FF) * 16, sx, sy);
      if (!ci) continue;
      uint32_t col = g->color[0][((e >> 10) & 7) * 16 + ci];
      if (tint) {                      /* half way to the tint */
        col = (((col >> 16 & 255) + (tint >> 16 & 255)) / 2) << 16 | (((col >> 8 & 255) + (tint >> 8 & 255)) / 2) << 8 |
              ((col & 255) + (tint & 255)) / 2;
      }
      uint32_t *d = &fb[(size_t)yy * (size_t)stride + (size_t)xx];
      if (alpha >= 256) { *d = col; continue; }
      uint32_t o = *d;
      *d = ((((col >> 16 & 255) * alpha + (o >> 16 & 255) * (256 - alpha)) >> 8) << 16) |
           ((((col >> 8 & 255) * alpha + (o >> 8 & 255) * (256 - alpha)) >> 8) << 8) |
           (((col & 255) * alpha + (o & 255) * (256 - alpha)) >> 8);
    }
  }
}
