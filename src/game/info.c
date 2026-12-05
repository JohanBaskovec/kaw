/*
 * Unit info over the picture (an enhancement, not in faithful mode; drawn by
 * the front end like the blood, docs/ARCHITECTURE.md):
 *   - a minimap: the level's map one pixel a cell, coloured with each cell's
 *     own tile (its picture's average colour, worked out once per level from
 *     the PPU state the zoom uses), the units as dots (the player's green,
 *     the king white, enemies red) and the tent; the front end draws it at
 *     the top right with the view's frame, and a click on it moves the camera
 *     there (mouse & keyboard, touch: kaw_rts_look_at);
 *   - health bars over the units (both sides): the health ($36) against the
 *     most it has had since the unit appeared;
 *   - each troop's size over its head, "3/5": units now (07:29) against the
 *     most it has had since it was formed; not for a troop that has only
 *     ever had one (the king, mages, barrel men).
 * It only reads the game's memory.
 */
#include <stdlib.h>
#include <string.h>
#include "kaw_util.h"
#include "kaw_editor.h"

#define MAP_COLS 256
#define MAP_ROWS 64
#define SLOTS 256                 /* object slots ($40 bytes from W_OBJ_POOL) */
#define TILE_WORDS 0x2000         /* tile + palette (+ priority bit masked off) */

static struct {
  bool installed, minimap, unit_info;
  uint32_t avg[TILE_WORDS];       /* each tile word's average colour (alpha: how much of it is opaque) */
  uint8_t have[TILE_WORDS];       /* 1 worked out */
  uint32_t img[MAP_COLS * MAP_ROWS];
  int16_t max_hp[SLOTS]; uint16_t id[SLOTS]; uint32_t seen[SLOTS];
  int troop_max[4]; uint16_t troop_class[4];
  uint32_t step;
} I = { .minimap = true, .unit_info = true };

static int16_t sx16(uint16_t v) { return (int16_t)v; }
static uint16_t map_word(Snes *s, int c, int r) { return wram_get(s, W_LEVEL_MAP + (uint32_t)(r * MAP_COLS + c) * 2); }

void kaw_info_install(void) { I.installed = true; }
void kaw_info_reset(void) {
  memset(I.have, 0, sizeof I.have);
  memset(I.id, 0, sizeof I.id);
  memset(I.troop_max, 0, sizeof I.troop_max);
  memset(I.troop_class, 0, sizeof I.troop_class);
}
void kaw_info_set(bool minimap, bool unit_info) { I.minimap = minimap; I.unit_info = unit_info; }
bool kaw_info_minimap_on(void) { return I.minimap; }
bool kaw_info_units_on(void) { return I.unit_info; }

static bool shown(Snes *s) {
  return I.installed && kaw_in_level(s) && kaw_zoom_ready(s) && kaw_menu_screen(s) == -1 && kaw_editor_mode() != KAW_EDITOR_EDITING;
}

/* ---- each game step: the most health / units seen ---- */

static int slot_of(uint16_t o) { return (o - W_OBJ_POOL) / 0x40; }
static bool is_unit(Snes *s, uint16_t o) { return obj_get(s, o, OBJ_KIND) == 1 && !kaw_unit_ghost(s, o); }
static bool players(Snes *s, uint16_t o) { uint16_t id = obj_get(s, o, OBJ_UNIT); return id != 0xFFFF && (id & 0xFF) < 8; }

void kaw_info_step(Snes *s) {
  if (!I.installed) return;
  I.step++;
  uint16_t n = dp_get(s, DP_ACTIVE_COUNT2);
  for (uint16_t i = 2; i < n && i < 0x100; i += 2) {
    uint16_t o = wram_get(s, W_ACTIVE_LIST + i);
    if (o < W_OBJ_POOL || o >= W_OBJ_POOL + SLOTS * 0x40 || !is_unit(s, o)) continue;
    int k = slot_of(o);
    int16_t hp = sx16(obj_get(s, o, OBJ_HEALTH));
    uint16_t id = obj_get(s, o, OBJ_UNIT);
    if (I.id[k] != id || I.seen[k] + 2 < I.step) { I.id[k] = id; I.max_hp[k] = hp; }   /* (a new unit in that slot) */
    if (hp > I.max_hp[k]) I.max_hp[k] = hp;
    I.seen[k] = I.step;
  }
  for (int t = 0; t < 3; t++) {                               /* troops 0, 2, 4 (the king's 6 is alone) */
    uint16_t g = (uint16_t)(t * 2), cls = wram_get(s, W_TROOP_CLASS + g), cnt = wram_get(s, W_TROOP_COUNT + g);
    if (cnt == 0 || cls != I.troop_class[t]) { I.troop_max[t] = 0; I.troop_class[t] = cls; }
    if ((int)cnt > I.troop_max[t]) I.troop_max[t] = cnt;
  }
}

/* ---- health bars and troop sizes ---- */

/* over the units (game screen coordinates: object position minus
 * kaw_picture_camera, like the blood): a health bar per unit (kind 0: a =
 * health out of 255, b = 1 the player's), a troop's size over its head
 * (kind 1: a units now, b the most it has had) */
int kaw_info_marks(Snes *s, KawMark *out, int max) {
  if (!I.unit_info || !shown(s)) return 0;
  int m = 0, cx, cy;
  kaw_picture_camera(s, &cx, &cy);
  uint16_t n = dp_get(s, DP_ACTIVE_COUNT2);
  for (uint16_t i = 2; i < n && i < 0x100 && m < max; i += 2) {
    uint16_t o = wram_get(s, W_ACTIVE_LIST + i);
    if (o < W_OBJ_POOL || o >= W_OBJ_POOL + SLOTS * 0x40 || !is_unit(s, o)) continue;
    int k = slot_of(o);
    int16_t hp = sx16(obj_get(s, o, OBJ_HEALTH));
    if (I.seen[k] != I.step || I.max_hp[k] <= 0 || hp <= 0) continue;
    KawMark *e = &out[m++];
    e->x = (int16_t)(sx16(obj_get(s, o, OBJ_X)) - cx); e->y = (int16_t)(sx16(obj_get(s, o, OBJ_Y)) - cy);
    e->kind = 0; e->a = (uint8_t)(hp >= I.max_hp[k] ? 255 : hp * 255 / I.max_hp[k]); e->b = players(s, o);
  }
  for (int t = 0; t < 3 && m < max; t++) {
    uint16_t g = (uint16_t)(t * 2), cnt = wram_get(s, W_TROOP_COUNT + g);
    if (!cnt || I.troop_max[t] <= 1) continue;               /* (alone: the king, a mage, a barrel man) */
    for (int y = 0; y <= 0x2E; y += 2) {                     /* its head: the unit that follows no one */
      uint16_t u = wram_get(s, W_UNIT_GROUPS + y);
      if (u & 0x8000 || u < W_OBJ_POOL || u >= 0x2000 || (obj_get(s, u, OBJ_UNIT) & 0xFF) != g || obj_get(s, u, OBJ_TARGET)) continue;
      KawMark *e = &out[m++];
      e->x = (int16_t)(sx16(obj_get(s, u, OBJ_X)) - cx); e->y = (int16_t)(sx16(obj_get(s, u, OBJ_Y)) - cy);
      e->kind = 1; e->a = (uint8_t)cnt; e->b = (uint8_t)I.troop_max[t];
      break;
    }
  }
  return m;
}

/* ---- the minimap ---- */

/* the average colour of tile words not worked out yet, 64 x 64 at a time
 * (one render of them side by side) */
static void work_out(Snes *s, const uint16_t *words, int n) {
  static uint16_t cells[64 * 64];
  static uint32_t px[512 * 512];
  for (int base = 0; base < n; base += 64 * 64) {
    int k = n - base < 64 * 64 ? n - base : 64 * 64;
    int cw = k < 64 ? k : 64, ch = (k + 63) / 64;
    for (int i = 0; i < cw * ch; i++) cells[i] = i < k ? words[base + i] : 0;
    memset(px, 0, (size_t)cw * 8 * (size_t)ch * 8 * 4);
    kaw_render_tiles(s, cells, cw, ch, px, cw * 8);
    for (int i = 0; i < k; i++) {
      int x0 = (i % 64) * 8, y0 = (i / 64) * 8, cnt = 0;
      unsigned r = 0, g = 0, b = 0;
      for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++) {
          uint32_t c = px[(y0 + y) * cw * 8 + x0 + x];
          if (!(c >> 24)) continue;
          r += (c >> 16) & 255; g += (c >> 8) & 255; b += c & 255; cnt++;
        }
      uint16_t w = words[base + i];
      I.avg[w] = cnt ? (uint32_t)(cnt * 255 / 64) << 24 | (r / cnt) << 16 | (g / cnt) << 8 | (b / cnt) : 0;
      I.have[w] = 1;
    }
  }
}

/* a block of w x h cells from cell (c, r) */
static void block(KawMinimap *m, int c, int r, int w, int h, uint32_t col) {
  for (int y = r; y < r + h; y++)
    for (int x = c; x < c + w; x++)
      if (x >= m->c0 && y >= m->r0 && x < m->c0 + m->w && y < m->r0 + m->h) I.img[(y - m->r0) * m->w + (x - m->c0)] = col;
}
/* a unit (object position x, y): 2 x 2 cells at its middle */
static void dot(KawMinimap *m, int x, int y, uint32_t c) { block(m, ((x + 4) >> 3) - 1, ((y + 8) >> 3), 2, 2, c); }

/* the level's map, a pixel a cell (columns c0.., rows r0..; a cell's map
 * pixel is 8 x its column, objects' x 4 to the right of that), with the
 * units and the tent on it */
/* the minimap's cells: the level's columns, every row */
static bool minimap_cells(Snes *s, KawMinimap *m) {
  if (!I.minimap || !shown(s)) return false;
  int x0, x1, y0, y1;
  kaw_zoom_bounds(s, &x0, &x1, &y0, &y1);
  m->c0 = x0 < 0 ? 0 : x0 >> 3; m->r0 = 0;
  int c1 = (x1 + 7) >> 3;
  if (c1 > MAP_COLS) c1 = MAP_COLS;
  m->w = c1 - m->c0; m->h = MAP_ROWS;
  return m->w > 0;
}

/* (the front end draws it at the frame's top right, this wide, a gap of 4
 * and a border of 2 around it) */
double kaw_info_minimap_width(double fw) {
  double w = fw * 0.36;
  return w < 90 ? 90 : w > 160 ? 160 : w;
}

static int mm_w, mm_h;                  /* the last minimap's size, at frame mm_frame */
static uint64_t mm_frame;

double kaw_info_minimap_cover(Snes *s, double fw) {
  KawMinimap m;
  if (!minimap_cells(s, &m)) return 0;
  uint64_t f = snes_frame_count(s);
  if (mm_w <= 0 || mm_frame + 2 < f || mm_frame > f) { if (!kaw_info_minimap(s, &m)) return 0; }
  return 4 + kaw_info_minimap_width(fw) * mm_h / mm_w + 2 + 4;   /* (and 4 more below it) */
}

bool kaw_info_minimap(Snes *s, KawMinimap *m) {
  if (!minimap_cells(s, m)) return false;
  /* the tiles' colours: worked out once the picture is fully bright */
  static uint16_t todo[TILE_WORDS];
  int n = 0;
  for (int r = 0; r < m->h; r++)
    for (int c = m->c0; c < m->c0 + m->w; c++) {
      uint16_t w = map_word(s, c, r) & 0x1FFF;
      if (!I.have[w] && n < TILE_WORDS) { todo[n++] = w; I.have[w] = 2; }
    }
  if (n) {
    if ((dp_get(s, DP_BRIGHTNESS) & 0x0F) != 0x0F) { for (int i = 0; i < n; i++) I.have[todo[i]] = 0; return false; }
    work_out(s, todo, n);
  }
  /* only the rows with something in them (and one either side) */
  int top = MAP_ROWS, bottom = -1;
  for (int r = 0; r < MAP_ROWS; r++)
    for (int c = m->c0; c < m->c0 + m->w; c++)
      if ((I.avg[map_word(s, c, r) & 0x1FFF] >> 24) >= 96) { if (r < top) top = r; bottom = r; break; }
  if (bottom < 0) return false;
  m->r0 = top > 0 ? top - 1 : 0;
  m->h = (bottom < MAP_ROWS - 1 ? bottom + 2 : MAP_ROWS) - m->r0;
  for (int r = 0; r < m->h; r++)
    for (int c = m->c0; c < m->c0 + m->w; c++) {
      uint32_t a = I.avg[map_word(s, c, m->r0 + r) & 0x1FFF];
      I.img[r * m->w + (c - m->c0)] = (a >> 24) >= 96 ? (0xF0000000u | (a & 0xFFFFFF)) : 0xB0101820u;
    }
  /* the tent, the units */
  int ex = sx16(dp_get(s, 0xE6)), ey = sx16(dp_get(s, 0xE8));
  block(m, ((ex + 4) >> 3) - 1, (ey >> 3) - 1, 4, 3, 0xFFE0B040u);
  uint16_t na = dp_get(s, DP_ACTIVE_COUNT2), leader = dp_get(s, DP_LEADER);
  for (uint16_t i = 2; i < na && i < 0x100; i += 2) {
    uint16_t o = wram_get(s, W_ACTIVE_LIST + i);
    if (o < W_OBJ_POOL || o >= 0x2000 || !is_unit(s, o) || sx16(obj_get(s, o, OBJ_HEALTH)) <= 0) continue;
    uint16_t id = obj_get(s, o, OBJ_UNIT);
    uint32_t c = !players(s, o) ? 0xFFFF4030u : (id & 0xFF) == 6 ? 0xFFFFFFFFu : o == leader ? 0xFFC0FF60u : 0xFF40E040u;
    dot(m, sx16(obj_get(s, o, OBJ_X)), sx16(obj_get(s, o, OBJ_Y)), c);
  }
  m->px = I.img;
  mm_w = m->w; mm_h = m->h; mm_frame = snes_frame_count(s);
  return true;
}
