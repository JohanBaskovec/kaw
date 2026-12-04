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
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "kaw_game.h"

#define PLAY_LINES     180      /* lines 1-180 show the level */
#define HUD_ROW        23       /* BG2 tilemap rows from here on hold the status bar */
#define MAP_W          256      /* level map, in tiles */
#define MAP_H          64
#define BG1_HUD_LINE   168      /* BG1 status bar frame from this line on (rows 20+ with its scroll) */
#define BG2_MAP        0x7C00   /* BG2 tilemap in VRAM */

#define CAPTURE_LINE   100      /* a play line: the PPU state zoom renders use */
#define HUD_SPRITE_Y   160      /* screen-fixed sprites from here down belong to the status bar */
#define MAX_SPRITES    512

/* one sprite of the frame, as 0F:F400 would make it (16-bit screen position) */
typedef struct {
  int16_t x, y;
  uint16_t attr;
  uint8_t large;
  uint8_t fixed;                /* screen-fixed (status bar, cursor), not part of the world */
  uint8_t drawn;                /* the game drew it (inside its -18..253 x 0..169 window) */
  uint8_t place;                /* 0 by its y, 1 the world, 2 the status bar (the mouse pointer) */
  uint16_t obj;                 /* the object it belongs to */
} Spr;

typedef struct {
  Snes *s;
  int extra;                    /* requested margin, pixels per side */
  bool valid;                   /* in gameplay, with a snapshot of this session */
  bool checked;                 /* VRAM's BG2 window matched the snapshot */
  bool hud_render;              /* drawing the status bar top for zoom */
  int a0, a4;                   /* dp $A0/$A4 at that upload */
  int left, right;              /* the level's horizontal extent (camera limits $55, $57 + 256) */
  double lift;                  /* the view raised above the camera's top limit (kaw_zoom_lift) */
  double view_fw, view_zoom;    /* the last view's frame width and zoom (kaw_zoom_view) */
  bool anchor_valid;            /* the zoom's anchor (kaw_zoom_view): relative to the camera, */
  double anchor_x, anchor_y;    /* taken when the zoom changes and kept while it holds */
  double anchor_zoom;
  uint8_t map[MAP_W * MAP_H * 2];
  Spr pending[MAX_SPRITES];     /* collected after the sprite pass */
  int npending;
  /* lists in use since the last OAM upload */
  SnesViewSprite world[MAX_SPRITES], hud[64];
  uint16_t world_obj[MAX_SPRITES];       /* each world sprite's object */
  uint16_t cur_obj;                      /* (the object collect_object is at) */
  int nworld, nhud;
  /* the mouse pointer kept out of the game's own sprites (until the upload) */
  uint16_t hidden, hidden_x, hidden_draw;
  /* a small tile array drawn instead of the map (kaw_render_tiles) */
  const uint8_t *tiles;
  int tiles_w, tiles_h;
} Wide;

static Wide *g_wide;            /* one machine per process (the front ends run one) */

static uint16_t wr16(Snes *s, uint32_t a) { const uint8_t *w = snes_wram(s); return (uint16_t)(w[a & 0x1FFFF] | (w[(a + 1) & 0x1FFFF] << 8)); }
static uint16_t rom16(Snes *s, uint32_t a) { return (uint16_t)(snes_peek(s, a) | (snes_peek(s, a + 1) << 8)); }

/* the game's VBlank handlers during gameplay (pause included): dp $00 =
 * 00:8045, dp $02 = 00:80DB (level intros, menus and map screens use others) */
static bool in_gameplay(Snes *s) { return wr16(s, DP_VBLANK) == 0x8045 && wr16(s, DP_VBLANK2) == 0x80DB; }

/* ---- hooks into the game ---- */

/* 00:80E2: the VBlank handler is about to upload the BG2 window */
static void on_bg_upload(Snes *s, void *user) {
  Wide *k = user;
  k->a0 = (int16_t)wr16(s, DP_MAP_SCROLL_X);
  k->a4 = (int16_t)wr16(s, DP_MAP_SCROLL_Y);
  k->left = (int16_t)wr16(s, DP_LEVEL_MIN_X);
  k->right = (int16_t)wr16(s, DP_LEVEL_MAX_X) + SNES_WIDTH;
  memcpy(k->map, snes_wram(s) + W_LEVEL_MAP, sizeof k->map);
  k->valid = in_gameplay(s);
}

/* one sprite into the pending list */
static void add(Wide *k, int x, int y, uint16_t tile, int large, bool fixed, bool drawn) {
  if (k->npending >= MAX_SPRITES) return;
  Spr *e = &k->pending[k->npending++];
  e->x = (int16_t)x;
  e->y = (int16_t)y;
  e->attr = tile;
  e->large = (uint8_t)(large & 1);
  e->fixed = fixed;
  e->drawn = drawn;
  e->place = 0;
  e->obj = k->cur_obj;
}

/* the window 0F:F400 draws (relative to the camera) */
static bool game_draws(int x, int y) { return x >= -18 && x <= 253 && y >= 0 && y < 0xAA; }

/* every sprite of an object, as 0F:F400 builds them (without its culling or
 * its side effects on the animation) */
static void collect_object(Wide *k, uint16_t obj) {
  Snes *s = k->s;
  k->cur_obj = obj;
  int camx = (int16_t)wr16(s, DP_CAMERA_X), camy = (int16_t)wr16(s, DP_CAMERA_Y);
  uint16_t list = wr16(s, obj + OBJ_PARTS);
  int ox = (int16_t)wr16(s, obj + OBJ_X), oy = (int16_t)wr16(s, obj + OBJ_Y);
  bool own = !list;
  if (list) {
    uint32_t base = (wr16(s, obj + OBJ_ATTR) & ATTR_PART_TABLE) ? 0x0093B3 : 0x00BE66;
    bool fixed = wr16(s, obj + OBJ_DRAW) & 0x0040;
    if (fixed && obj == wr16(s, W_MOUSE_POINTER) && kaw_rts_hide_pointer(s)) return;   /* (rts.c) */
    bool hud, pointer = fixed && obj == wr16(s, W_MOUSE_POINTER) && kaw_mouse_wide(s, &hud);
    for (uint16_t x = list;; x = (uint16_t)(x + 9)) {
      uint16_t flags = rom16(s, base + x) & 0x1F;
      if (!flags) { own = rom16(s, 0x0093B3 + x) & 0x0040; break; }
      int large = rom16(s, base + 7 + x);
      if (pointer) {
        /* the mouse pointer over the whole window (mouse.c): its full
         * position, in the play view or on the status bar */
        int sx = ox + (int8_t)snes_peek(s, 0x00BE67 + x), sy = oy + (int8_t)snes_peek(s, 0x00BE69 + x);
        add(k, sx, sy, rom16(s, 0x00BE6B + x), large, true, true);
        k->pending[k->npending - 1].place = hud ? 2 : 1;
        continue;
      }
      if (fixed) {
        /* F55F: screen position, 8 bits, offsets always from $BE66 */
        int sx = (uint8_t)(rom16(s, 0x00BE67 + x) + ox), sy = (uint8_t)(rom16(s, 0x00BE69 + x) + oy);
        add(k, sx, sy, rom16(s, 0x00BE6B + x), large, true, true);
        continue;
      }
      int sx = (int16_t)(uint16_t)(rom16(s, base + 1 + x) + ox - camx);
      int sy = (int16_t)(uint16_t)(rom16(s, base + 3 + x) + oy - camy - 1);
      uint16_t tile = rom16(s, base + 5 + x);
      if (flags & 0x0002) tile = (tile & 0xF1FF) | wr16(s, obj + OBJ_ATTR);
      add(k, sx, sy, tile, large, false, game_draws(sx, (uint16_t)sy));
    }
  }
  if (own) {
    int sx = (int16_t)(uint16_t)(ox - camx);
    int sy = (int16_t)(uint16_t)(oy - camy - 1);
    add(k, sx, sy, wr16(s, obj + OBJ_TILE) | wr16(s, obj + OBJ_ATTR), wr16(s, obj + OBJ_LAYER), false, game_draws(sx, (uint16_t)sy));
  }
}

/* as the sprite pass starts (0F:ECAD, or its second entry 0F:ECA7): every
 * object's sprites, in the order it draws them (it alternates between two
 * orders). Before it, not after: drawing advances the animation ($2E). */
static void on_sprites_built(Snes *s, void *user) {
  Wide *k = user;
  k->npending = 0;
  uint16_t end = wr16(s, DP_ACTIVE_COUNT2);
  if (end > 0x100) return;
  bool alt = wr16(s, W_DRAW_ORDER) != 0;
  if (alt) {
    for (uint16_t i = 0x0C; i < end; i += 2) collect_object(k, wr16(s, W_ACTIVE_LIST + i));
    for (uint16_t i = 0x0A; i >= 2; i -= 2) collect_object(k, wr16(s, W_ACTIVE_LIST + i));
  } else {
    for (uint16_t i = 0x0A; i >= 2; i -= 2) collect_object(k, wr16(s, W_ACTIVE_LIST + i));
    for (uint16_t i = (uint16_t)(end - 2); i >= 0x0C && i < end; i -= 2) collect_object(k, wr16(s, W_ACTIVE_LIST + i));
  }
  /* the mouse pointer over the play view is drawn from the list above; the
   * game's own sprites of it (8-bit positions) would land on the status bar
   * (whose lower part comes from the game's frame): until the sprites are
   * uploaded, it's made an ordinary object far to the right, which the
   * sprite pass culls */
  bool hud;
  uint16_t p = wr16(s, W_MOUSE_POINTER);
  if (((kaw_mouse_wide(s, &hud) && !hud) || kaw_rts_hide_pointer(s)) && p >= W_OBJ_POOL && p < 0x2000 && !k->hidden) {
    uint8_t *w = snes_wram(s);
    k->hidden = p;
    k->hidden_x = wr16(s, p + OBJ_X);
    k->hidden_draw = wr16(s, p + OBJ_DRAW);
    uint16_t x = (uint16_t)(wr16(s, DP_CAMERA_X) + 0x4000), d = (uint16_t)(k->hidden_draw & ~0x0040);
    w[p + OBJ_X] = x & 0xFF; w[p + OBJ_X + 1] = x >> 8;
    w[p + OBJ_DRAW] = d & 0xFF; w[p + OBJ_DRAW + 1] = d >> 8;
  }
}

/* the game draws x in -18..253 (0F:F40F / F4DF); the margins get the rest */
static bool in_margin(Wide *k, int x) {
  return (x < -18 && x >= -k->extra - 64) || (x > 253 && x < SNES_WIDTH + k->extra);
}

/* 00:827D: the VBlank handler uploads the sprite buffer to OAM; the sprite
 * lists change with it */
static void on_oam_upload(Snes *s, void *user) {
  Wide *k = user;
  if (k->hidden) {                               /* the mouse pointer back as it was */
    uint8_t *w = snes_wram(s);
    uint16_t p = k->hidden;
    w[p + OBJ_X] = k->hidden_x & 0xFF; w[p + OBJ_X + 1] = k->hidden_x >> 8;
    w[p + OBJ_DRAW] = k->hidden_draw & 0xFF; w[p + OBJ_DRAW + 1] = k->hidden_draw >> 8;
    k->hidden = 0;
  }
  if (!in_gameplay(s)) k->valid = false;
  if (k->valid) {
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
  /* widescreen: the world sprites the game culled that fall in the margins
   * (8-bit y, as OAM) */
  static SnesSprite margin[SNES_WIDE_SPRITES_MAX];
  int nm = 0;
  k->nworld = k->nhud = 0;
  for (int i = 0; i < k->npending; i++) {
    const Spr *e = &k->pending[i];
    SnesViewSprite v = { e->x, e->y, e->attr, e->large };
    if (e->place == 2 || (!e->place && e->fixed && e->y >= HUD_SPRITE_Y)) { if (k->nhud < 64) k->hud[k->nhud++] = v; continue; }
    k->world_obj[k->nworld] = e->obj;
    k->world[k->nworld++] = v;
    if (!e->fixed && !e->drawn && in_margin(k, e->x) && (uint16_t)e->y < 0xAA && nm < SNES_WIDE_SPRITES_MAX)
      margin[nm++] = (SnesSprite){ e->x, (uint8_t)e->y, e->attr, e->large };
  }
  snes_set_wide_sprites(s, margin, k->extra ? nm : 0);
}

/* ---- the core's widescreen hooks ---- */

static bool line_wide(void *user, int line) {
  Wide *k = user;
  return line <= PLAY_LINES && k->valid && k->checked;
}

static bool bg_source(void *user, int layer, int line, SnesBgSource *src) {
  Wide *k = user;
  bool view = src->view;
  memset(src, 0, sizeof *src);
  if (view) {
    /* zoom: BG1 is the status bar (drawn on its own); BG2 the map anywhere */
    if (layer == 0) return !k->hud_render;
    if (layer != 1) return false;
    if (k->tiles) {                                          /* (kaw_render_tiles) */
      src->map = k->tiles;
      src->stride = k->tiles_w; src->w = k->tiles_w; src->h = k->tiles_h;
      src->x = 0; src->y = line;
      return true;
    }
    src->map = k->map;
    src->stride = MAP_W; src->w = MAP_W; src->h = MAP_H;
    src->x = k->a0 - 4;
    src->y = k->a4 + line;
    /* below the map (beside the status bar when zoomed): its last four tile
     * rows again and again, so the ground goes on */
    if (src->y >= MAP_H * 8) src->y = (MAP_H - 4) * 8 + ((src->y - MAP_H * 8) & 31);
    return true;
  }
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
  snes_set_exec_hook(s, 0x0FECAD, on_sprites_built, k);
  snes_set_exec_hook(s, 0x0FECA7, on_sprites_built, k);
  SnesWideHooks h = { k, line_wide, bg_source };
  snes_set_wide_hooks(s, &h);
  snes_set_view_capture_line(s, CAPTURE_LINE);
}

/* ---- zoom ---- */

bool kaw_zoom_ready(Snes *s) {
  (void)s;
  return g_wide && g_wide->valid && g_wide->checked && snes_view_ready(g_wide->s);
}

void kaw_zoom_render_world(Snes *s, int x0, int y0, int w, int h, uint32_t *out, int stride) {
  if (!kaw_zoom_ready(s)) return;
  g_wide->hud_render = false;
  snes_render_view(s, x0, y0, w, h, 0x3F, g_wide->world, g_wide->nworld, PLAY_LINES, out, stride);
}

/* map cells (tilemap entries, w x h) drawn with the level's graphics, as the
 * map is (BG2): pixels with nothing get alpha 0. For the editor's pieces */
void kaw_render_tiles(Snes *s, const uint16_t *cells, int w, int h, uint32_t *out, int stride) {
  if (!kaw_zoom_ready(s) || w <= 0 || h <= 0 || w * h > 64 * 64) return;
  static uint8_t buf[64 * 64 * 2];
  for (int i = 0; i < w * h; i++) { buf[i * 2] = (uint8_t)cells[i]; buf[i * 2 + 1] = (uint8_t)(cells[i] >> 8); }
  g_wide->tiles = buf; g_wide->tiles_w = w; g_wide->tiles_h = h;
  g_wide->hud_render = false;
  snes_render_view(s, 0, 0, w * 8, h * 8, 0x02, NULL, 0, PLAY_LINES, out, stride);
  g_wide->tiles = NULL;
}

/* an object's picture from its part list (as collect_object reads it), drawn
 * by itself with the PPU state the zoom uses (its first `parts` parts; 0 =
 * all): *x0, *y0 = its top-left from the object's position; transparent
 * where no sprite covers */
bool kaw_render_parts(Snes *s, uint16_t list, int parts, uint16_t attr, int *x0, int *y0, int *w, int *h, uint32_t *out, int max_w, int max_h) {
  if (!kaw_zoom_ready(s) || !list) return false;
  enum { N = 64 };
  SnesViewSprite spr[N];
  int n = 0, lx = 1 << 20, ly = 1 << 20, hx = -(1 << 20), hy = -(1 << 20);
  uint32_t base = (attr & ATTR_PART_TABLE) ? 0x0093B3 : 0x00BE66;
  if (parts <= 0 || parts > N) parts = N;
  for (uint16_t x = list; n < parts; x = (uint16_t)(x + 9)) {
    uint16_t flags = rom16(s, base + x) & 0x1F;
    if (!flags) break;
    uint16_t tile = rom16(s, base + 5 + x);
    if (flags & 0x0002) tile = (tile & 0xF1FF) | attr;
    SnesViewSprite *e = &spr[n++];
    e->x = (int16_t)rom16(s, base + 1 + x); e->y = (int16_t)rom16(s, base + 3 + x);
    e->attr = tile; e->large = (uint8_t)(rom16(s, base + 7 + x) & 1);
    int sh, sw = snes_sprite_size(s, e, &sh);
    if (e->x < lx) lx = e->x;
    if (e->y < ly) ly = e->y;
    if (e->x + sw > hx) hx = e->x + sw;
    if (e->y + sh > hy) hy = e->y + sh;
  }
  if (!n || hx - lx > max_w || hy - ly > max_h) return false;
  for (int i = 0; i < n; i++) { spr[i].x = (int16_t)(spr[i].x - lx); spr[i].y = (int16_t)(spr[i].y - ly); }
  *x0 = lx; *y0 = ly;                        /* (0F:F40F puts the sprite at y - 1, the PPU draws it a line lower) */
  *w = hx - lx; *h = hy - ly;
  memset(out, 0, (size_t)*w * (size_t)*h * 4);
  snes_render_view(s, 0, 1, *w, *h, 0x10, spr, n, PLAY_LINES, out, *w);
  return true;
}

void kaw_zoom_render_hud_top(Snes *s, uint32_t *out, int stride) {
  if (!kaw_zoom_ready(s)) return;
  g_wide->hud_render = true;
  snes_render_view(s, 0, KAW_HUD_TOP, SNES_WIDTH, KAW_HUD_SPLIT - KAW_HUD_TOP, 0x11,
                   g_wide->hud, g_wide->nhud, PLAY_LINES, out, stride);
  g_wide->hud_render = false;
}

void kaw_zoom_bounds(Snes *s, int *x0, int *x1, int *y0, int *y1) {
  (void)s;
  *x0 = g_wide ? g_wide->left : 0;
  *x1 = g_wide ? g_wide->right : MAP_W * 8;
  *y0 = -16;                                 /* the camera's top limit (0F:EC7A) */
  *y1 = MAP_H * 8;
}

/* the minimap's room above the level: from the camera's top limit (16 rows
 * above the map), as far up as the minimap reaches down at this zoom */
static double top_room(Snes *s, double fw, double zoom) {
  double room = kaw_info_minimap_cover(s, fw) / zoom - 16;
  return room < 0 ? 0 : room;
}

void kaw_zoom_lift(Snes *s, double lift) {
  if (!g_wide) return;
  double room = top_room(s, g_wide->view_fw > 0 ? g_wide->view_fw : SNES_WIDTH, g_wide->view_zoom > 0 ? g_wide->view_zoom : 1);
  g_wide->lift = lift < 0 ? 0 : lift > room ? room : lift;
}

double kaw_zoom_lifted(Snes *s) { (void)s; return g_wide ? g_wide->lift : 0; }

void kaw_zoom_camera(Snes *s, int *x, int *y) {
  (void)s;
  if (x) *x = g_wide ? g_wide->a0 - 4 : 0;
  if (y) *y = g_wide ? g_wide->a4 : 0;
}

/* the camera of the picture on screen, for objects' positions (screen = an
 * object's x, y minus this; a map pixel is 4 left of the object x at the
 * same point): the map scroll the frame was drawn with (dp $A0 / $A4 at the
 * BG upload; kaw_zoom_camera is the same 4 pixels left, for map pixels), not
 * the camera dp $9E / $A2. They're the same at rest, but the scroll stays
 * within the level's camera limits where the free camera (rts.c) can take
 * dp $9E / $A2 further, and catches up with it later: what's drawn over the
 * picture, and the pointer's map point, go by the picture. */
void kaw_picture_camera(Snes *s, int *x, int *y) {
  if (g_wide && g_wide->valid) { *x = g_wide->a0; *y = g_wide->a4; return; }
  *x = (int16_t)wr16(s, DP_CAMERA_X);
  *y = (int16_t)wr16(s, DP_CAMERA_Y);
}

/* whether the point (x, y) of the picture (an object's coordinates minus
 * kaw_picture_camera) is on a visible pixel of that object's sprites as they
 * are on screen: 1 yes, 0 no, -1 not known (none drawn: off screen, or no
 * picture) */
int kaw_object_pixel(Snes *s, uint16_t obj, int x, int y) {
  if (!g_wide || !g_wide->valid) return -1;
  bool any = false;
  for (int i = 0; i < g_wide->nworld; i++) {
    if (g_wide->world_obj[i] != obj) continue;
    const SnesViewSprite *e = &g_wide->world[i];
    any = true;
    int h, w = snes_sprite_size(s, e, &h), col = x - e->x, row = y - e->y;
    if (col >= 0 && row >= 0 && col < w && row < h && snes_sprite_opaque(s, e, col, row)) return 1;
  }
  return any ? 0 : -1;
}

void kaw_wide_set(Snes *s, int extra) {
  kaw_wide_install(s);
  if (!g_wide) return;
  if (extra < 0) extra = 0;
  if (extra > SNES_WIDE_MAX) extra = SNES_WIDE_MAX;
  g_wide->extra = extra;
  snes_set_wide(s, extra);
}

void kaw_zoom_view(Snes *s, double zoom, double camx, double camy, double fw, double *gx0, double *gy0) {
  int cx, cy, bx0, bx1, by0, by1;
  kaw_zoom_camera(s, &cx, &cy);
  kaw_zoom_bounds(s, &bx0, &bx1, &by0, &by1);
  /* zoom about the leader (dp $FC): the point under it stays where it is at
   * zoom 1; without one on screen, or with the camera held (mode 7: the
   * free camera), about the middle of the play area. The anchor is taken
   * relative to the camera when the zoom changes and kept while it holds,
   * so the view moves only with the camera (not with the leader walking) */
  double ax = SNES_WIDTH / 2.0, ay = 89;
  if (g_wide && !in_gameplay(s)) g_wide->anchor_valid = false;   /* (a new level: taken afresh) */
  bool hold = g_wide && g_wide->anchor_valid && fabs(zoom - g_wide->anchor_zoom) < 1e-9;
  if (hold) { ax = g_wide->anchor_x; ay = g_wide->anchor_y; }
  else {
    uint16_t leader = wr16(s, DP_LEADER);
    if (wr16(s, 0x1646F) != 7 && leader != 0xFFFF && leader >= W_OBJ_POOL && leader < 0x2000) {
      double lx = (int16_t)wr16(s, leader), ly = (int16_t)wr16(s, leader + 4) - 8;
      if (lx >= camx - (fw - SNES_WIDTH) / 2 && lx < camx + SNES_WIDTH + (fw - SNES_WIDTH) / 2 &&
          ly >= camy && ly < camy + KAW_HUD_TOP - 1) { ax = lx - camx; ay = ly - camy; }
    }
    if (g_wide) { g_wide->anchor_valid = true; g_wide->anchor_x = ax; g_wide->anchor_y = ay; g_wide->anchor_zoom = zoom; }
  }
  ax += camx; ay += camy;
  double w = fw / zoom;                                   /* view size in game pixels */
  double hud = (KAW_HUD_TOP - 1) / zoom;                  /* rows above the status bar */
  double room = top_room(s, fw, zoom), lift = 0;
  if (g_wide) {
    g_wide->view_fw = fw; g_wide->view_zoom = zoom;
    if ((int16_t)wr16(s, DP_CAMERA_Y) > by0) g_wide->lift = 0;   /* (the camera left its top limit) */
    if (g_wide->lift > room) g_wide->lift = room;
    lift = g_wide->lift;
  }
  /* at zoom 1 the frame's left edge is (fw - 256) / 2 left of the game's column 0 */
  double left1 = camx - (fw - SNES_WIDTH) / 2;
  double mx0 = ax - (ax - left1) / zoom, my0 = ay - (ay - camy) / zoom;
  if (w >= bx1 - bx0) mx0 = (bx0 + bx1) / 2.0 - w / 2;
  else if (mx0 < bx0) mx0 = bx0;
  else if (mx0 + w > bx1) mx0 = bx1 - w;
  double top = by0 - room;
  if (hud >= by1 - top) my0 = (top + by1) / 2.0 - hud / 2;
  else if (my0 < top) my0 = top;
  else if (my0 + hud > by1) my0 = by1 - hud;
  if (lift > 0) { my0 -= lift; if (my0 < top) my0 = top; }
  *gx0 = mx0 - cx;
  *gy0 = my0 - cy;
}
