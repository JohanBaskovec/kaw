/*
 * Hero mode's graphics (docs/MODES.md): the game's pictures, rebuilt from
 * the base level's capture and the ROM, and a renderer for any frame size.
 *
 * Sprite pages: one per role, a copy of the captured sprite VRAM with that
 * class's graphics in type slot 0's place, as the game uploads them when a
 * troop comes out (04:CBC1 states 1-5, ROM bank 03); its 6-frame walk cycle
 * (03:98AC + class * $400) sits in row 0-1's eight 16 x 16 cells, frame f at
 * tile 2f. The king's page is the capture itself, his walk cycle taken from
 * the level's ring of animated cells (7F:3A68, cell 6).
 *
 * Animations are the game's part lists (bank 00, 9-byte records at $93B3
 * facing right, $BE66 facing left; see src/game/sprites.c) and the walk
 * cycle.
 */
#ifndef HERO_GFX_H
#define HERO_GFX_H

#include "hero_assets.h"

enum {
  HERO_CLASSES = 7,          /* the troop classes 0-6 */
  HERO_KING = 7,             /* the king's page and animations */
  HERO_PAGES = 8,
  HERO_TEAMS = 2,
  HERO_WALK_FRAMES = 6,
  HERO_MAX_FRAMES = 48,
  HERO_MAX_PARTS = 2048,
};

/* the animations every class has (0 frames = none for that class) */
typedef enum {
  HERO_ANIM_FIGHT,           /* 7E:F228: the swing */
  HERO_ANIM_CLIMB,           /* F250 */
  HERO_ANIM_FALL,            /* F278 */
  HERO_ANIM_DIE,             /* F2A0 */
  HERO_ANIM_HURT,            /* F2C8 */
  HERO_ANIM_WALK,            /* the streamed 16 x 16 walk cycle */
  HERO_ANIMS
} HeroAnimKind;

/* one sprite of a frame, relative to the object's position */
typedef struct {
  int16_t dx, dy;
  uint16_t attr;             /* OAM tile and attributes (vhoopppc cccccccc) */
  uint8_t large;             /* 16 x 16 (else 8 x 8) */
  uint8_t own_palette;       /* 0: palette and priority come from the object */
} HeroPart;

typedef struct {
  uint16_t first, count;     /* parts in HeroGfx's pool */
} HeroFrame;

typedef struct HeroAnim {
  HeroFrame frame[2][HERO_MAX_FRAMES];   /* [facing right][n] */
  int frames;
  bool loops;                /* the list ends in a jump (bit 7 of its last record) */
} HeroAnim;

/* a sprite to draw: an object's frame at a map position */
typedef struct {
  int x, y;                  /* map pixels */
  uint8_t page;              /* HERO_CLASSES / HERO_KING: whose graphics */
  uint8_t team;              /* 0 or 1: the palette used for the object's parts */
  uint8_t anim, facing_right;
  uint16_t frame;
  uint16_t obj_attr;         /* palette / priority bits for parts that take the object's ($2600 for the player's units) */
  const struct HeroAnim *list;   /* if set, drawn instead of `anim` (a list from hero_gfx_load_list: the tent, effects) */
  bool single;               /* one sprite instead: OAM attributes `sprite` (tile, palette, priority, flips), team colours */
  bool single_large;
  uint16_t sprite;
  uint8_t alpha;             /* 0: opaque; else its opacity out of 256 (trails) */
  uint16_t scale_x, scale_y; /* 0: none; else 1/256 (256 = as is), around the feet's middle (x + 8, y + 16) */
  uint32_t tint;             /* a colour (0xRRGGBB) mixed in, tint_k out of 256 of it (0: none): a mage's spell on him */
  uint16_t tint_k;
} HeroDraw;

typedef struct HeroGfx HeroGfx;

/* `rom` is the user's ROM (a copier header is skipped); `cap` the base
 * level. Returns NULL on a ROM that doesn't fit. */
HeroGfx *hero_gfx_create(const uint8_t *rom, size_t size, const HeroCapture *cap);
void hero_gfx_destroy(HeroGfx *g);

const HeroAnim *hero_gfx_anim(const HeroGfx *g, int page, HeroAnimKind kind);
const HeroPart *hero_gfx_parts(const HeroGfx *g);
int hero_gfx_class_health(const HeroGfx *g, int page);    /* the original's (04:9EE0) */
int hero_gfx_class_strength(const HeroGfx *g, int page);  /* (04:9EE2) */

/* a part list's frames (for animations beyond the standard ones: the class
 * actions); `list` is an offset into the part tables */
bool hero_gfx_load_list(HeroGfx *g, uint16_t list, HeroAnim *out);

/* render the level and the sprites into `fb` (w x h XRGB8888, row length
 * `stride` pixels) with the view's top-left at map (camx, camy); `map` is the
 * level's 256 x 64 tile words (NULL: the captured map) */
void hero_gfx_render(HeroGfx *g, uint32_t *fb, int w, int h, int stride, int camx, int camy,
                     const uint16_t *map, const HeroDraw *draws, int ndraws);

/* only the sprites, over what `fb` holds (sheets, overlays) */
void hero_gfx_render_sprites(HeroGfx *g, uint32_t *fb, int w, int h, int stride, int camx, int camy,
                             const HeroDraw *draws, int ndraws);

/* background palette `to` (4bpp, one the level doesn't use) becomes a copy
 * of `from` with its blues turned red: the right team's tent */
void hero_gfx_bg_team_palette(HeroGfx *g, int from, int to);

/* ---- text, in the game's font (from the main menu; hero_assets.h) ---- */

typedef enum {
  HERO_TEXT_NORMAL,          /* the game's colours */
  HERO_TEXT_DIM,             /* greyed: not selected */
  HERO_TEXT_GOLD,            /* highlighted: the selected item */
} HeroTextStyle;

bool hero_gfx_has_font(const HeroGfx *g);
/* a line's width in pixels at `scale` (the font is proportional) */
int hero_text_width(const HeroGfx *g, const char *s, int scale);
/* draw `s` with its top-left at (x, y), each font pixel `scale` x `scale`;
 * returns the x after it */
int hero_text_draw(const HeroGfx *g, uint32_t *fb, int w, int h, int stride, int x, int y,
                   const char *s, int scale, HeroTextStyle style);
/* a small triangle the font lacks (< and >): pointing left if dir < 0 */
void hero_arrow(const HeroGfx *g, uint32_t *fb, int w, int h, int stride, int x, int y, int dir, int scale, HeroTextStyle style);
/* darken a rectangle (panels behind text); `keep` 0-256 of the colour kept */
void hero_shade_rect(uint32_t *fb, int w, int h, int stride, int x, int y, int rw, int rh, int keep);

/* one of the level's 8 x 8 tiles (a map word: tile, palette, flips) with
 * its top-left at view pixel (x, y), `alpha` /256 over what's there, half
 * way to `tint` if not 0 (ghosts of what the builder will build) */
void hero_gfx_draw_tile(const HeroGfx *g, uint32_t *fb, int w, int h, int stride, int x, int y,
                        uint16_t tile, int alpha, uint32_t tint);

/* the captured map (256 x 64 words) and tile attributes (a word per tile number) */
const uint16_t *hero_gfx_map(const HeroGfx *g);
uint16_t hero_gfx_tile_attr(const HeroGfx *g, uint16_t tile_word);

#endif
