/*
 * Custom levels (docs/EDITOR.md): the level file, and playing a custom level
 * by swapping its parts in as its base level loads.
 *
 * The file stores only what the author made (no game data: project rule 6):
 * the base level's number, the map cells the author set, which of the base
 * level's list entries are kept, the new entries, and a few settings.
 *
 * Playing: the translated loaders read their ROM tables through
 * kaw_level_tbl16, which serves the custom level's version of the tables
 * below while one is playing; the map is replaced right after it's
 * decompressed (0D:E407), before anything reads it, and the troops are set
 * there too (01:FE97 has run by then, on a retry as well).
 */
#include <stdio.h>
#include <string.h>
#include "kaw_game.h"
#include "kaw_level.h"

/* the ROM tables a custom level replaces */
#define T_WAVES 0x0BAA82u        /* 6 bytes: level, template, count; 0 ends */
#define T_MAX_OUT 0x0BA9C2u      /* per level: enemies out at once */
#define T_UNITS 0x0BB670u        /* $C bytes: level, x, y, goal x, goal y, template; 0 ends */
#define T_POLES 0x0BB288u        /* 6 bytes: level, x, y; 0 ends */
#define T_ENTRY_X 0x0BB208u      /* per level: the tent */
#define T_ENTRY_Y 0x0BB248u
#define T_CAM_X 0x03F50Cu        /* per level: the camera's start */
#define T_CAM_Y 0x03F54Cu
#define T_CAM_MIN 0x0BD528u      /* per level: the camera's x limits */
#define T_CAM_MAX 0x0BD568u
#define T_TROOPS 0x0BA142u       /* 16 bytes per level: troops per unit type (by 01:FE97) */
#define W_TROOPS_LEFT W7F(0xFF0D)
#define CODE_MAP_LOADED 0x0DE407u   /* right after the map's decompression (jsr $F79D) */

static uint16_t rom16(Snes *s, uint32_t a) { return (uint16_t)(snes_peek(s, a) | (snes_peek(s, a + 1) << 8)); }
static uint16_t per_level(Snes *s, uint32_t table, int level) { return rom16(s, table + (uint32_t)((level - 1) * 2)); }

uint16_t kaw_level_empty_cell(int base) {
  return (base >= 5 && base <= 11) ? 0x0805 : 0x0000;   /* Goblin Underworld: the cave backdrop */
}

/* the pole's picture, as the game's own poles are drawn in its maps (the
 * same in all levels of a world: levels 1, 5, 12 read): the flag (three
 * animated tiles) in the row above the pole's top, the top, then 6 tiles
 * down to the ground's row - 1; column x / 8, the top at row y / 8 - 5.
 * Tile numbers by the level's kind (03:FDF6: 1 Real, 2 Goblin, 3 Cloud). */
static const uint16_t pole_picture[3][10] = {
  /* flag x3, top, body x6 */
  { 0x2CEF, 0x2CF1, 0x2CF3, 0x2554, 0x2563, 0x2563, 0x2563, 0x2563, 0x2563, 0x2563 },
  { 0x0D75, 0x0D77, 0x0D7A, 0x0D8C, 0x0D9D, 0x0D9D, 0x0D9D, 0x0D9D, 0x0D9D, 0x0D9D },
  { 0x07D9, 0x07DC, 0x07DB, 0xBDB8, 0x7DB8, 0xBDB8, 0x7DB8, 0xBDB8, 0x7DB8, 0x3DB9 },
};

int kaw_level_pole_cells(Snes *s, int base, int x, int y, KawLevelCell *out) {
  uint16_t kind = per_level(s, 0x03FDF6u, base);
  if (kind < 1 || kind > 3) kind = 1;
  const uint16_t *p = pole_picture[kind - 1];
  int c = x / 8, top = y / 8 - 5, n = 0;
  for (int i = 0; i < 3; i++) out[n++] = (KawLevelCell){ c - 2 + i, top - 1, p[i] };
  for (int i = 0; i < 7; i++) out[n++] = (KawLevelCell){ c, top + i, p[3 + i] };
  return n;
}

bool kaw_level_add_pole(Snes *s, KawLevel *lv, int x, int y) {
  if (lv->npole >= KAW_LEVEL_MAX_POLES) return false;
  lv->pole[lv->npole++] = (KawLevelPole){ (uint16_t)x, (uint16_t)y, -1 };
  KawLevelCell cell[10];
  int n = kaw_level_pole_cells(s, lv->base, x, y, cell);
  for (int i = 0; i < n; i++)
    if (cell[i].col >= 0 && cell[i].col < KAW_LEVEL_COLS && cell[i].row >= 0 && cell[i].row < KAW_LEVEL_ROWS) {
      int k = cell[i].row * KAW_LEVEL_COLS + cell[i].col;
      lv->map[k] = cell[i].tile; lv->set[k] = 1;
    }
  return true;
}

void kaw_level_new(Snes *s, KawLevel *lv, int base, bool empty) {
  memset(lv, 0, sizeof *lv);
  lv->base = (uint8_t)base;
  lv->empty = empty;
  snprintf(lv->name, sizeof lv->name, "Custom level");
  int n = 0;
  for (uint32_t x = 0; rom16(s, T_UNITS + x); x += 12) {
    if (rom16(s, T_UNITS + x) != base) continue;
    if (lv->nobj < KAW_LEVEL_MAX_OBJS) {
      KawLevelObj *o = &lv->obj[lv->nobj++];
      o->x = rom16(s, T_UNITS + x + 2); o->y = rom16(s, T_UNITS + x + 4);
      o->gx = rom16(s, T_UNITS + x + 6); o->gy = rom16(s, T_UNITS + x + 8);
      o->tmpl = rom16(s, T_UNITS + x + 10); o->base = (int16_t)n;
    }
    n++;
  }
  lv->nbase_obj = n;
  n = 0;
  for (uint32_t x = 0; rom16(s, T_WAVES + x); x += 6) {
    if (rom16(s, T_WAVES + x) != base) continue;
    if (lv->nwave < KAW_LEVEL_MAX_WAVES) {
      KawLevelWave *w = &lv->wave[lv->nwave++];
      w->tmpl = rom16(s, T_WAVES + x + 2); w->count = rom16(s, T_WAVES + x + 4); w->base = (int16_t)n;
    }
    n++;
  }
  lv->nbase_wave = n;
  n = 0;
  for (uint32_t x = 0; rom16(s, T_POLES + x); x += 6) {
    if (rom16(s, T_POLES + x) != base) continue;
    if (lv->npole < KAW_LEVEL_MAX_POLES) {
      KawLevelPole *p = &lv->pole[lv->npole++];
      p->x = rom16(s, T_POLES + x + 2); p->y = rom16(s, T_POLES + x + 4); p->base = (int16_t)n;
    }
    n++;
  }
  lv->nbase_pole = n;
  lv->entry_x = per_level(s, T_ENTRY_X, base);
  lv->entry_y = per_level(s, T_ENTRY_Y, base);
  for (int i = 0; i < KAW_LEVEL_TYPES; i++) lv->troops[i] = rom16(s, T_TROOPS + (uint32_t)((base - 1) * 16 + i * 2));
  lv->cam_min_x = per_level(s, T_CAM_MIN, base);
  lv->cam_max_x = per_level(s, T_CAM_MAX, base);
  lv->max_at_once = per_level(s, T_MAX_OUT, base);
  if (empty) lv->nobj = lv->nwave = lv->npole = 0;          /* (an empty level: none of the base level's) */
}

/* ---- the file ---- */
#define MAGIC "KAWLEVEL"
#define VERSION 1

typedef struct { uint8_t *p; size_t n, max; bool full; } Out;
static void put8(Out *o, unsigned v) { if (o->n < o->max) o->p[o->n] = (uint8_t)v; else o->full = true; o->n++; }
static void put16(Out *o, unsigned v) { put8(o, v & 0xFF); put8(o, (v >> 8) & 0xFF); }
static void put32(Out *o, uint32_t v) { put16(o, v & 0xFFFF); put16(o, v >> 16); }
static size_t chunk_begin(Out *o, const char *id) { for (int i = 0; i < 4; i++) put8(o, (uint8_t)id[i]); put32(o, 0); return o->n; }
static void chunk_end(Out *o, size_t start) {
  uint32_t len = (uint32_t)(o->n - start);
  if (start >= 4 && start <= o->max) for (int i = 0; i < 4; i++) o->p[start - 4 + i] = (uint8_t)(len >> (8 * i));
}
static void put_bits(Out *o, int nbase, const int16_t *bases, int n, int stride) {
  put8(o, (unsigned)nbase);
  for (int b = 0; b < (nbase + 7) / 8; b++) {
    unsigned byte = 0;
    for (int k = 0; k < 8; k++) {
      int i = b * 8 + k;
      for (int j = 0; j < n; j++) if (*(const int16_t *)((const uint8_t *)bases + (size_t)j * (size_t)stride) == i) byte |= 1u << k;
    }
    put8(o, byte);
  }
}

size_t kaw_level_save(const KawLevel *lv, uint8_t *out, size_t max) {
  Out o = { out, 0, max, false };
  for (int i = 0; i < 8; i++) put8(&o, (uint8_t)MAGIC[i]);
  put16(&o, VERSION);
  size_t c = chunk_begin(&o, "INFO");
  put8(&o, lv->base); put8(&o, lv->empty);
  for (int i = 0; i < 31 && lv->name[i]; i++) put8(&o, (uint8_t)lv->name[i]);
  put8(&o, 0);
  chunk_end(&o, c);
  c = chunk_begin(&o, "MAPD");                   /* runs of set cells */
  for (int i = 0; i < KAW_LEVEL_CELLS; ) {
    if (!lv->set[i]) { i++; continue; }
    int j = i;
    while (j < KAW_LEVEL_CELLS && lv->set[j] && j - i < 0xFFFF) j++;
    put16(&o, (unsigned)i); put16(&o, (unsigned)(j - i));
    for (int k = i; k < j; k++) put16(&o, lv->map[k]);
    i = j;
  }
  chunk_end(&o, c);
  c = chunk_begin(&o, "OBJS");
  put_bits(&o, lv->nbase_obj, &lv->obj[0].base, lv->nobj, sizeof lv->obj[0]);
  int n = 0;
  for (int i = 0; i < lv->nobj; i++) n += lv->obj[i].base < 0;
  put16(&o, (unsigned)n);
  for (int i = 0; i < lv->nobj; i++) {
    const KawLevelObj *b = &lv->obj[i];
    if (b->base >= 0) continue;
    put16(&o, b->x); put16(&o, b->y); put16(&o, b->gx); put16(&o, b->gy); put16(&o, b->tmpl);
  }
  chunk_end(&o, c);
  c = chunk_begin(&o, "WAVE");
  put_bits(&o, lv->nbase_wave, &lv->wave[0].base, lv->nwave, sizeof lv->wave[0]);
  n = 0;
  for (int i = 0; i < lv->nwave; i++) n += lv->wave[i].base < 0;
  put16(&o, (unsigned)n);
  for (int i = 0; i < lv->nwave; i++) if (lv->wave[i].base < 0) { put16(&o, lv->wave[i].tmpl); put16(&o, lv->wave[i].count); }
  put16(&o, lv->max_at_once);
  chunk_end(&o, c);
  c = chunk_begin(&o, "POLE");
  put_bits(&o, lv->nbase_pole, &lv->pole[0].base, lv->npole, sizeof lv->pole[0]);
  n = 0;
  for (int i = 0; i < lv->npole; i++) n += lv->pole[i].base < 0;
  put16(&o, (unsigned)n);
  for (int i = 0; i < lv->npole; i++) if (lv->pole[i].base < 0) { put16(&o, lv->pole[i].x); put16(&o, lv->pole[i].y); }
  chunk_end(&o, c);
  c = chunk_begin(&o, "ENTR"); put16(&o, lv->entry_x); put16(&o, lv->entry_y); chunk_end(&o, c);
  c = chunk_begin(&o, "TROO");
  for (int i = 0; i < KAW_LEVEL_TYPES; i++) put16(&o, lv->troops[i]);
  chunk_end(&o, c);
  c = chunk_begin(&o, "CAMR"); put16(&o, lv->cam_min_x); put16(&o, lv->cam_max_x); chunk_end(&o, c);
  return o.full ? 0 : o.n;
}

typedef struct { const uint8_t *p; size_t n, at; bool bad; } In;
static unsigned get8(In *i) { if (i->at >= i->n) { i->bad = true; return 0; } return i->p[i->at++]; }
static unsigned get16(In *i) { unsigned lo = get8(i); return lo | (get8(i) << 8); }
static uint32_t get32(In *i) { uint32_t lo = get16(i); return lo | ((uint32_t)get16(i) << 16); }
/* the kept bits: entries of the base list whose bit is 0 go */
static void keep_only(In *in, int nbase, int16_t *base0, int *n, size_t stride, void *list) {
  unsigned count = get8(in);
  size_t bits = in->at;                          /* (the bit bytes, read in place) */
  unsigned nb = (count + 7) / 8;
  if (bits + nb > in->n) { in->bad = true; return; }
  in->at += nb;
  (void)nbase;
  int w = 0;
  for (int r = 0; r < *n; r++) {
    int16_t bi = *(int16_t *)((uint8_t *)base0 + (size_t)r * stride);
    bool kept = bi < 0 || ((unsigned)bi < count && (in->p[bits + (unsigned)bi / 8] >> (bi % 8) & 1));
    if (!kept) continue;
    if (w != r) memcpy((uint8_t *)list + (size_t)w * stride, (uint8_t *)list + (size_t)r * stride, stride);
    w++;
  }
  *n = w;
}

bool kaw_level_load(Snes *s, KawLevel *lv, const uint8_t *data, size_t size, const char **why) {
  static const char *dummy;
  if (!why) why = &dummy;
  *why = NULL;
  if (size < 10 || memcmp(data, MAGIC, 8)) { *why = "not a level file"; return false; }
  In in = { data, size, 8, false };
  unsigned version = get16(&in);
  if (version > VERSION) { *why = "a level file from a newer version"; return false; }
  /* INFO first: the base level gives the lists the rest changes */
  int base = 0; bool empty = false; char name[32] = "";
  for (size_t at = 10; at + 8 <= size; ) {
    In h = { data, size, at, false };
    char id[4]; for (int i = 0; i < 4; i++) id[i] = (char)get8(&h);
    uint32_t len = get32(&h);
    if (h.at + len > size) break;
    if (!memcmp(id, "INFO", 4) && len >= 2) {
      base = data[h.at]; empty = data[h.at + 1];
      size_t k = 0;
      for (; k < 31 && 2 + k < len && data[h.at + 2 + k]; k++) name[k] = (char)data[h.at + 2 + k];
      name[k] = 0;
    }
    at = h.at + len;
  }
  if (base < 1 || base > 32) { *why = "no base level"; return false; }
  kaw_level_new(s, lv, base, empty);
  if (name[0]) snprintf(lv->name, sizeof lv->name, "%s", name);
  for (size_t at = 10; at + 8 <= size; ) {
    In h = { data, size, at, false };
    char id[4]; for (int i = 0; i < 4; i++) id[i] = (char)get8(&h);
    uint32_t len = get32(&h);
    if (h.at + len > size) { *why = "a cut-off file"; return false; }
    In c = { data, h.at + len, h.at, false };
    if (!memcmp(id, "MAPD", 4)) {
      while (c.at + 4 <= c.n) {
        unsigned first = get16(&c), count = get16(&c);
        for (unsigned k = 0; k < count && !c.bad; k++) {
          unsigned v = get16(&c);
          if (first + k < KAW_LEVEL_CELLS) { lv->map[first + k] = (uint16_t)v; lv->set[first + k] = 1; }
        }
      }
    } else if (!memcmp(id, "OBJS", 4)) {
      keep_only(&c, lv->nbase_obj, &lv->obj[0].base, &lv->nobj, sizeof lv->obj[0], lv->obj);
      unsigned n = get16(&c);
      for (unsigned k = 0; k < n && !c.bad; k++) {
        KawLevelObj o = { 0 };
        o.x = (uint16_t)get16(&c); o.y = (uint16_t)get16(&c); o.gx = (uint16_t)get16(&c); o.gy = (uint16_t)get16(&c);
        o.tmpl = (uint16_t)get16(&c); o.base = -1;
        if (!c.bad && lv->nobj < KAW_LEVEL_MAX_OBJS) lv->obj[lv->nobj++] = o;
      }
    } else if (!memcmp(id, "WAVE", 4)) {
      keep_only(&c, lv->nbase_wave, &lv->wave[0].base, &lv->nwave, sizeof lv->wave[0], lv->wave);
      unsigned n = get16(&c);
      for (unsigned k = 0; k < n && !c.bad; k++) {
        KawLevelWave w = { (uint16_t)get16(&c), 0, -1 };
        w.count = (uint16_t)get16(&c);
        if (!c.bad && lv->nwave < KAW_LEVEL_MAX_WAVES) lv->wave[lv->nwave++] = w;
      }
      if (c.at + 2 <= c.n) lv->max_at_once = (uint16_t)get16(&c);
    } else if (!memcmp(id, "POLE", 4)) {
      keep_only(&c, lv->nbase_pole, &lv->pole[0].base, &lv->npole, sizeof lv->pole[0], lv->pole);
      unsigned n = get16(&c);
      for (unsigned k = 0; k < n && !c.bad; k++) {
        KawLevelPole p = { (uint16_t)get16(&c), 0, -1 };
        p.y = (uint16_t)get16(&c);
        if (!c.bad && lv->npole < KAW_LEVEL_MAX_POLES) lv->pole[lv->npole++] = p;
      }
    } else if (!memcmp(id, "ENTR", 4) && len >= 4) {
      lv->entry_x = (uint16_t)get16(&c); lv->entry_y = (uint16_t)get16(&c);
    } else if (!memcmp(id, "TROO", 4)) {
      for (int i = 0; i < KAW_LEVEL_TYPES && c.at + 2 <= c.n; i++) lv->troops[i] = (uint16_t)get16(&c);
    } else if (!memcmp(id, "CAMR", 4) && len >= 4) {
      lv->cam_min_x = (uint16_t)get16(&c); lv->cam_max_x = (uint16_t)get16(&c);
    }
    if (c.bad) { *why = "a damaged file"; return false; }
    at = h.at + len;
  }
  return true;
}

/* ---- playing ---- */
static KawLevel g_play;
static bool g_playing;
static uint16_t g_base_map[KAW_LEVEL_CELLS];
static int g_base_level;
/* the custom tables, in the ROM's record formats */
static uint8_t t_units[KAW_LEVEL_MAX_OBJS * 12 + 2], t_waves[KAW_LEVEL_MAX_WAVES * 6 + 2], t_poles[KAW_LEVEL_MAX_POLES * 6 + 2];

static void w16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

static void build_tables(void) {
  const KawLevel *lv = &g_play;
  memset(t_units, 0, sizeof t_units); memset(t_waves, 0, sizeof t_waves); memset(t_poles, 0, sizeof t_poles);
  for (int i = 0; i < lv->nobj; i++) {
    uint8_t *p = t_units + i * 12;
    w16(p, lv->base); w16(p + 2, lv->obj[i].x); w16(p + 4, lv->obj[i].y);
    w16(p + 6, lv->obj[i].gx); w16(p + 8, lv->obj[i].gy); w16(p + 10, lv->obj[i].tmpl);
  }
  for (int i = 0; i < lv->nwave; i++) {
    uint8_t *p = t_waves + i * 6;
    w16(p, lv->base); w16(p + 2, lv->wave[i].tmpl); w16(p + 4, lv->wave[i].count);
  }
  for (int i = 0; i < lv->npole; i++) {
    uint8_t *p = t_poles + i * 6;
    w16(p, lv->base); w16(p + 2, lv->pole[i].x); w16(p + 4, lv->pole[i].y);
  }
}

void kaw_level_play(Snes *s, const KawLevel *lv) {
  (void)s;
  g_playing = lv != NULL;
  if (lv) { if (lv != &g_play) g_play = *lv; build_tables(); }
}
const KawLevel *kaw_level_playing(void) { return g_playing ? &g_play : NULL; }
const uint16_t *kaw_level_base_map(int *level) { if (level) *level = g_base_level; return g_base_map; }

static bool active(Snes *s) { return g_playing && wram_get(s, DP_LEVEL) == g_play.base; }

uint16_t kaw_level_tbl16(Snes *s, uint32_t table, uint16_t off) {
  s->mdr = (uint8_t)(table >> 16);                         /* (open bus: as rd_long) */
  if (!active(s)) return nat_r16(s, (table + off) & 0xFFFFFF);   /* (as the loaders read it) */
  const KawLevel *lv = &g_play;
  bool here = off == (uint16_t)((lv->base - 1) * 2);     /* (per-level tables: the base level's word) */
  int cx = lv->entry_x - 128 + 22, cy = lv->entry_y - 128;   /* (the camera on the king, by the tent) */
  if (cx < lv->cam_min_x) cx = lv->cam_min_x;
  if (cx > lv->cam_max_x) cx = lv->cam_max_x;
  if (cy < -16) cy = -16;
  if (cy > 0x14C) cy = 0x14C;
  switch (table) {
  case T_UNITS: return off + 1u < sizeof t_units ? (uint16_t)(t_units[off] | t_units[off + 1] << 8) : 0;
  case T_WAVES: return off + 1u < sizeof t_waves ? (uint16_t)(t_waves[off] | t_waves[off + 1] << 8) : 0;
  case T_POLES: return off + 1u < sizeof t_poles ? (uint16_t)(t_poles[off] | t_poles[off + 1] << 8) : 0;
  case T_MAX_OUT: if (here) return lv->nwave ? lv->max_at_once : 0; break;   /* (no waves: none come out; the
                                                                           spawner would look for one forever) */
  case T_ENTRY_X: if (here) return lv->entry_x; break;
  case T_ENTRY_Y: if (here) return lv->entry_y; break;
  case T_CAM_MIN: if (here) return lv->cam_min_x; break;
  case T_CAM_MAX: if (here) return lv->cam_max_x; break;
  case T_CAM_X: if (here) return (uint16_t)cx; break;
  case T_CAM_Y: if (here) return (uint16_t)cy; break;
  }
  return nat_r16(s, (table + off) & 0xFFFFFF);
}

/* the map has just been decompressed into 7E:2000 */
static void on_map_loaded(Snes *s, void *user) {
  (void)user;
  g_base_level = wram_get(s, DP_LEVEL);
  for (int i = 0; i < KAW_LEVEL_CELLS; i++) g_base_map[i] = wram_get(s, W_LEVEL_MAP + (uint32_t)i * 2);
  if (!g_playing) return;
  if (!active(s)) { g_playing = false; return; }           /* (another level now: the game's own) */
  const KawLevel *lv = &g_play;
  uint16_t empty = kaw_level_empty_cell(lv->base);
  for (int i = 0; i < KAW_LEVEL_CELLS; i++) {
    uint16_t v = lv->set[i] ? lv->map[i] : lv->empty ? empty : g_base_map[i];
    wram_set(s, W_LEVEL_MAP + (uint32_t)i * 2, v);
  }
  for (int i = 0; i < KAW_LEVEL_TYPES; i++) wram_set(s, W_TROOPS_LEFT + (uint32_t)i * 2, lv->troops[i]);
}

void kaw_level_install(Snes *s) {
  snes_set_exec_hook(s, CODE_MAP_LOADED, on_map_loaded, NULL);
}
