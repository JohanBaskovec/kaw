/*
 * Widescreen for King Arthur's World: the game-specific half of the core's
 * widescreen layer (snes.h, "Widescreen"). The game itself is unchanged: it
 * still runs its 256-pixel view, and the extra columns are drawn from its
 * own data, so faithful mode and verification are unaffected.
 *
 * What the game shows (found while building this; see docs/WIDESCREEN.md):
 *   BG1  status bar frame (lines 181-224); transparent above it
 *   BG2  the level, lines 1-180: the VBlank handler copies map rows straight
 *        from the WRAM map (7E:2000, 256 x 64 tiles, word per 8x8 tile, SNES
 *        tilemap format) into a 32x32 tilemap, and scrolls it with HDMA.
 *        Screen pixel (x, line) is map pixel (A0 - 4 + x, A4 + line), with
 *        dp $A0/$A4 as they are at that VBlank (00:80E2). Tilemap rows 23+
 *        hold status bar tiles.
 *   BG3  parallax background, 512 px wide, wraps seamlessly
 *   OBJ  units and effects, culled by 0F:F400 to -18..253 around the camera
 *
 * So, in the margins of lines 1-180: BG2 comes from a copy of the map taken
 * at that VBlank, BG1 is left out, BG3 wraps as on the SNES, and the units
 * the game culled are drawn from their object records (same geometry as
 * 0F:F400, read-only). Lines 181-224 (status bar) stay 256 wide. Before the
 * game reaches gameplay (menus, map screens) every line stays 256 wide.
 */
#include <stdlib.h>
#include <string.h>
#include "kaw_game.h"

#define PLAY_LINES     180      /* lines 1-180 show the level */
#define HUD_ROW        23       /* BG2 tilemap rows from here on hold the status bar */
#define MAP_W          256      /* level map, in tiles */
#define MAP_H          64
#define BG1_HUD_LINE   168      /* BG1 status bar frame from this line on (rows 20+ with its scroll) */
#define BG2_MAP        0x7C00   /* BG2 tilemap in VRAM */

typedef struct {
  Snes *s;
  int extra;                    /* requested margin, pixels per side */
  bool valid;                   /* in gameplay, with a snapshot of this session */
  bool checked;                 /* VRAM's BG2 window matched the snapshot */
  int a0, a4;                   /* dp $A0/$A4 at that upload */
  uint8_t map[MAP_W * MAP_H * 2];
  SnesSprite pending[SNES_WIDE_SPRITES_MAX];  /* collected after the sprite pass */
  int npending;
} Wide;

static Wide *g_wide;            /* one machine per process (the front ends run one) */

static uint16_t wr16(Snes *s, uint32_t a) { const uint8_t *w = snes_wram(s); return (uint16_t)(w[a & 0x1FFFF] | (w[(a + 1) & 0x1FFFF] << 8)); }
static uint16_t rom16(Snes *s, uint32_t a) { return (uint16_t)(snes_peek(s, a) | (snes_peek(s, a + 1) << 8)); }

/* the game's VBlank handlers during gameplay (pause included): dp $00 =
 * 00:8045, dp $02 = 00:80DB (level intros, menus and map screens use others) */
static bool in_gameplay(Snes *s) { return wr16(s, 0x00) == 0x8045 && wr16(s, 0x02) == 0x80DB; }

/* ---- hooks into the game ---- */

/* 00:80E2: the VBlank handler is about to upload the BG2 window */
static void on_bg_upload(Snes *s, void *user) {
  Wide *k = user;
  k->a0 = (int16_t)wr16(s, 0xA0);
  k->a4 = (int16_t)wr16(s, 0xA4);
  memcpy(k->map, snes_wram(s) + 0x2000, sizeof k->map);
  k->valid = in_gameplay(s);
}

/* one sprite into the pending list */
static void add(Wide *k, int x, int y, uint16_t tile, int large) {
  if (k->npending >= SNES_WIDE_SPRITES_MAX) return;
  SnesSprite *e = &k->pending[k->npending++];
  e->x = (int16_t)x;
  e->y = (uint8_t)y;
  e->attr = tile;
  e->large = (uint8_t)(large & 1);
}

/* the game draws x in -18..253 (0F:F40F / F4DF); the margins get the rest */
static bool in_margin(Wide *k, int x) {
  return (x < -18 && x >= -k->extra - 64) || (x > 253 && x < SNES_WIDTH + k->extra);
}

static void collect_object(Wide *k, uint16_t obj) {
  Snes *s = k->s;
  int camx = (int16_t)wr16(s, 0x9E), camy = (int16_t)wr16(s, 0xA2);
  uint16_t list = wr16(s, obj + 0x2E);
  int ox = (int16_t)wr16(s, obj + 0x00), oy = (int16_t)wr16(s, obj + 0x04);
  bool own = !list;
  if (list) {
    uint32_t base = (wr16(s, obj + 0x22) & 0x4000) ? 0x0093B3 : 0x00BE66;
    bool fixed = wr16(s, obj + 0x32) & 0x0040;   /* screen-fixed parts: the game draws them */
    for (uint16_t x = list;; x = (uint16_t)(x + 9)) {
      uint16_t flags = rom16(s, base + x) & 0x1F;
      if (!flags) { own = rom16(s, 0x0093B3 + x) & 0x0040; break; }
      if (fixed) continue;
      int sx = (int16_t)(uint16_t)(rom16(s, base + 1 + x) + ox - camx);
      if (!in_margin(k, sx)) continue;
      uint16_t sy = (uint16_t)(rom16(s, base + 3 + x) + oy - camy - 1);
      if (sy >= 0x00AA) continue;
      uint16_t tile = rom16(s, base + 5 + x);
      if (flags & 0x0002) tile = (tile & 0xF1FF) | wr16(s, obj + 0x22);
      add(k, sx, sy, tile, rom16(s, base + 7 + x));
    }
  }
  if (own) {
    int sx = (int16_t)(uint16_t)(ox - camx);
    uint16_t sy = (uint16_t)(oy - camy - 1);
    if (in_margin(k, sx) && sy < 0x00AA)
      add(k, sx, sy, wr16(s, obj + 0x10) | wr16(s, obj + 0x22), wr16(s, obj + 0x3C));
  }
}

/* right after the sprite pass (0F:ECAD returns): sprites for the objects it
 * culled, in the same order */
static void on_sprites_built(Snes *s, void *user) {
  Wide *k = user;
  k->npending = 0;
  if (!k->extra) return;
  uint16_t end = wr16(s, 0x5F);
  for (uint16_t i = 2; i < end && i < 0x100; i += 2) {
    uint16_t obj = wr16(s, 0x0665 + i);
    if (obj) collect_object(k, obj);
  }
}

/* 00:827D: the VBlank handler uploads the sprite buffer to OAM; the margin
 * sprites change with it */
static void on_oam_upload(Snes *s, void *user) {
  Wide *k = user;
  if (!in_gameplay(s)) k->valid = false;
  if (k->valid && k->extra) {
    /* the BG2 rows were just uploaded: check that they are the map window we
     * expect (rows 0-21; row 22 can already be cut by the status bar) */
    const uint16_t *v = snes_vram(s);
    int r0 = k->a4 >> 3, c0 = k->a0 >> 3, same = 0, total = 0;
    for (int r = 0; r < 22; r++)
      for (int c = 0; c < 32; c++) {
        int mr = r0 + r, mc = c0 + c;
        if (mr < 0 || mc < 0 || mr >= MAP_H || mc >= MAP_W) continue;
        const uint8_t *m = k->map + 2 * (mr * MAP_W + mc);
        same += v[(BG2_MAP + r * 32 + c) & 0x7FFF] == (uint16_t)(m[0] | (m[1] << 8));
        total++;
      }
    k->checked = total && same * 100 >= total * 98;
  }
  snes_set_wide_sprites(s, k->pending, k->extra ? k->npending : 0);
}

/* ---- the core's widescreen hooks ---- */

static bool line_wide(void *user, int line) {
  Wide *k = user;
  return line <= PLAY_LINES && k->valid && k->checked;
}

static bool bg_source(void *user, int layer, int line, SnesBgSource *src) {
  Wide *k = user;
  memset(src, 0, sizeof *src);
  if (layer == 0) {
    /* BG1: nothing in the margins; above the status bar, the black frame that
     * hides the scroll edges on the SNES is left out */
    if (line < BG1_HUD_LINE) {
      src->hide[0] = 0x3455; src->hide[1] = 0x3456; src->hide[2] = 0x7456;
      src->nhide = 3;
    }
    return true;
  }
  if (layer != 1) return false;                              /* BG3: wraps, as on the SNES */
  int my = k->a4 + line;
  if ((my >> 3) >= (k->a4 >> 3) + HUD_ROW) return true;      /* status bar rows: nothing */
  src->map = k->map;
  src->middle = true;                                        /* seamless (the SNES leaves a gap at x 0-3) */
  src->stride = MAP_W;
  src->w = MAP_W;
  src->h = MAP_H;
  src->x = k->a0 - 4;
  src->y = my;
  return true;
}

void kaw_wide_install(Snes *s) {
  if (g_wide) return;
  Wide *k = calloc(1, sizeof *k);
  if (!k) return;
  k->s = s;
  g_wide = k;
  snes_set_exec_hook(s, 0x0080E2, on_bg_upload, k);
  snes_set_exec_hook(s, 0x00827D, on_oam_upload, k);
  snes_set_exec_hook(s, 0x0E8269, on_sprites_built, k);
  snes_set_exec_hook(s, 0x0EE526, on_sprites_built, k);
  snes_set_exec_hook(s, 0x0EE95B, on_sprites_built, k);
  SnesWideHooks h = { k, line_wide, bg_source };
  snes_set_wide_hooks(s, &h);
}

void kaw_wide_set(Snes *s, int extra) {
  kaw_wide_install(s);
  if (!g_wide) return;
  if (extra < 0) extra = 0;
  if (extra > SNES_WIDE_MAX) extra = SNES_WIDE_MAX;
  g_wide->extra = extra;
  snes_set_wide(s, extra);
}
