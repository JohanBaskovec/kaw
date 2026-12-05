/*
 * Blood (an enhancement; docs/ARCHITECTURE.md, "Blood"): when a unit (the
 * player's troops and king, enemy soldiers and creatures, the bosses but the
 * Steam Hammer) is hit, and more when it dies, drops of blood fly out, fall, and
 * stay where they land: on the ground and walls (map tiles) for the rest of
 * the level, or on a unit they hit, which carries them.
 *
 * It only reads the game's memory (each game step, from home.c's step hook):
 * a unit's (kind 1) health ($36) going down is a hit, its handler becoming the death
 * one (0E:9E04) its death. The drops are outside the game, drawn by the front
 * end over the picture (kaw_blood_dots), so the game plays exactly the same.
 * A stain on the map goes when its tile changes (a bridge burnt, a door
 * broken); one on a unit when that unit is gone. Forgotten when a level loads.
 */
#include <math.h>
#include <string.h>
#include "kaw_util.h"

#define MAX_DROPS 400
#define MAX_STAINS 1600
#define MAX_UNIT_STAINS 600
#define PER_UNIT 14                  /* stains a unit carries at most */
#define SLOTS 256
#define H_DYING 0x9E04               /* the death handler (0E:9DF6 sets it) */
#define MAP_COLS 256
#define MAP_ROWS 64
#define A_SOLID 0x0107               /* ground (bits 0, 2, 8) or wall (bit 1) */
#define GRAVITY 0.22f
#define LIFE 150                     /* steps a drop flies at most */

typedef struct { float x, y, vx, vy; uint16_t victim; uint8_t shade, size; int16_t life; } Drop;
typedef struct { int16_t x, y; uint16_t cell, tile; uint8_t shade, size; } Stain;
typedef struct { uint16_t obj, unit; int8_t dx, dy; uint8_t shade, size; bool right; } UnitStain;

static struct {
  bool installed, on;
  uint32_t rng;
  Drop d[MAX_DROPS]; int nd;
  Stain st[MAX_STAINS]; int nst, st_next;
  UnitStain us[MAX_UNIT_STAINS]; int nus;
  int16_t hp[SLOTS]; uint16_t id[SLOTS]; uint32_t seen[SLOTS]; bool dead[SLOTS];
  uint32_t step;
} B = { .on = true, .rng = 0x9E3779B9u };

static uint32_t rnd(void) { B.rng ^= B.rng << 13; B.rng ^= B.rng >> 17; B.rng ^= B.rng << 5; return B.rng; }
static float frand(float a, float b) { return a + (b - a) * (float)(rnd() & 0xFFFF) / 65535.0f; }

static uint16_t tile_at(Snes *s, int c, int r) { return wram_get(s, W_LEVEL_MAP + (uint32_t)(r * MAP_COLS + c) * 2); }
/* the ground or a wall at a point: a solid tile's cell, on a pixel its
 * picture has (a slope's cell is solid all over, its ground only below the
 * slope's line); the level's map is BG2. (Drops are in objects'
 * coordinates: the map pixel at the same point is 4 to the left.) */
static bool solid(Snes *s, int x, int y) {
  x -= 4;
  if (x < 0 || y < 0 || x >= MAP_COLS * 8 || y >= MAP_ROWS * 8) return false;
  uint16_t t = tile_at(s, x >> 3, y >> 3);
  if (!(wram_get(s, W_TILE_ATTR + ((t & 0x03FF) << 1)) & A_SOLID)) return false;
  return snes_bg_opaque(s, 1, t, x & 7, y & 7);
}

static bool is_unit(Snes *s, uint16_t o) { return obj_get(s, o, OBJ_KIND) == 1; }
/* the units bleed: all of kind 1 (the player's, enemies, the bosses' bodies,
 * whose unit is $FFFF), but level 11's boss, the Steam Hammer: a machine */
static bool bleeds(Snes *s, uint16_t o) {
  return is_unit(s, o) && !(obj_get(s, o, OBJ_UNIT) == 0xFFFF && dp_get(s, 0xFE) == 11);
}
/* the player's side: types 0-6 (the king 6), troops sent home too */
static bool players(Snes *s, uint16_t o) {
  uint16_t id = obj_get(s, o, OBJ_UNIT);
  return id != 0xFFFF && (id & 0xFF) < 8;
}
static bool facing_right(Snes *s, uint16_t o) { return obj_get(s, o, OBJ_ATTR) & 0x4000; }
static bool active(Snes *s, uint16_t o) {
  uint16_t n = dp_get(s, DP_ACTIVE_COUNT2);
  for (uint16_t i = 2; i < n && i < 0x100; i += 2) if (wram_get(s, W_ACTIVE_LIST + i) == o) return true;
  return false;
}

/* drops out of a unit: away from the nearest unit of the other side (who hit
 * it, most likely), up and out */
static void spray(Snes *s, uint16_t o, int n, float force) {
  float x = (float)(int16_t)obj_get(s, o, OBJ_X) + 8, y = (float)(int16_t)obj_get(s, o, OBJ_Y) + 6;
  float side = 0;
  int best = 1 << 30;
  bool mine = players(s, o);
  uint16_t cnt = dp_get(s, DP_ACTIVE_COUNT2);
  for (uint16_t i = 2; i < cnt && i < 0x100; i += 2) {
    uint16_t u = wram_get(s, W_ACTIVE_LIST + i);
    if (u < W_OBJ_POOL || u >= 0x1C7D || u == o || !is_unit(s, u) || players(s, u) == mine) continue;
    int dx = (int16_t)obj_get(s, u, OBJ_X) + 8 - (int)x, d = dx < 0 ? -dx : dx;
    if (d < best) { best = d; side = dx > 0 ? -1.0f : 1.0f; }
  }
  if (best > 64) side = 0;
  for (int k = 0; k < n && B.nd < MAX_DROPS; k++) {
    Drop *p = &B.d[B.nd++];
    p->x = x + frand(-3, 3); p->y = y + frand(-4, 4);
    p->vx = (side * frand(0.3f, 1.6f) + frand(-1.0f, 1.0f)) * force;
    p->vy = frand(-2.6f, -0.4f) * force;
    p->victim = o;
    p->shade = (uint8_t)(rnd() & 3);
    p->size = (rnd() % 3) == 0 ? 2 : 1;
    p->life = LIFE;
  }
}

static void stain_map(Snes *s, float x, float y, int cx, int cy, const Drop *p) {
  Stain *t;
  if (B.nst < MAX_STAINS) t = &B.st[B.nst++];
  else { t = &B.st[B.st_next]; B.st_next = (B.st_next + 1) % MAX_STAINS; }   /* (the oldest goes) */
  t->x = (int16_t)x; t->y = (int16_t)y;
  cx -= 4;                                                     /* (the map pixel) */
  if (cx < 0) cx = 0;
  t->cell = (uint16_t)((cy >> 3) * MAP_COLS + (cx >> 3));
  t->tile = tile_at(s, cx >> 3, cy >> 3);
  t->shade = p->shade; t->size = (uint8_t)(p->size + (rnd() % 3 == 0));   /* (a drop spreads a little where it lands) */
}

static void stain_unit(Snes *s, uint16_t o, float x, float y, const Drop *p) {
  int n = 0, oldest = -1;
  for (int i = 0; i < B.nus; i++) if (B.us[i].obj == o) { n++; if (oldest < 0) oldest = i; }
  UnitStain *u;
  if (n >= PER_UNIT) u = &B.us[oldest];
  else if (B.nus < MAX_UNIT_STAINS) u = &B.us[B.nus++];
  else return;
  int ox = (int16_t)obj_get(s, o, OBJ_X), oy = (int16_t)obj_get(s, o, OBJ_Y);
  u->obj = o; u->unit = obj_get(s, o, OBJ_UNIT);
  u->dx = (int8_t)((int)x - ox); u->dy = (int8_t)((int)y - oy);
  u->right = facing_right(s, o);
  u->shade = p->shade; u->size = p->size;
}

/* a unit under the point, not the victim: on a visible pixel of its sprites
 * as they're on screen (kaw_object_pixel); one not drawn (off screen), in its
 * body's box (12 x 16 from 2 right of its position) */
static uint16_t unit_hit(Snes *s, float x, float y, uint16_t victim) {
  uint16_t n = dp_get(s, DP_ACTIVE_COUNT2);
  int pcx, pcy;
  kaw_picture_camera(s, &pcx, &pcy);
  for (uint16_t i = 2; i < n && i < 0x100; i += 2) {
    uint16_t o = wram_get(s, W_ACTIVE_LIST + i);
    if (o == victim || o < W_OBJ_POOL || o >= 0x1C7D || !is_unit(s, o) || obj_get(s, o, OBJ_HANDLER) == H_DYING) continue;
    float ox = (float)(int16_t)obj_get(s, o, OBJ_X), oy = (float)(int16_t)obj_get(s, o, OBJ_Y);
    if (x < ox - 24 || x >= ox + 40 || y < oy - 24 || y >= oy + 40) continue;   /* (far from it) */
    int px = kaw_object_pixel(s, o, (int)x - pcx, (int)y - pcy);
    if (px == 1) return o;
    if (px < 0 && x >= ox + 2 && x < ox + 14 && y >= oy + 1 && y < oy + 16) return o;
  }
  return 0;
}

void kaw_blood_step(Snes *s) {
  if (!B.installed) return;
  B.step++;
  /* hits and deaths */
  uint16_t n = dp_get(s, DP_ACTIVE_COUNT2);
  for (uint16_t i = 2; i < n && i < 0x100; i += 2) {
    uint16_t o = wram_get(s, W_ACTIVE_LIST + i);
    if (o < W_OBJ_POOL || o >= 0x1C7D) continue;
    int slot = (o - W_OBJ_POOL) / OBJ_SIZE;
    if (slot >= SLOTS) continue;
    uint16_t id = obj_get(s, o, OBJ_UNIT);
    int16_t hp = (int16_t)obj_get(s, o, OBJ_HEALTH);
    bool dying = obj_get(s, o, OBJ_HANDLER) == H_DYING;
    if (B.seen[slot] != B.step - 1 || B.id[slot] != id) {   /* (a new object in that slot) */
      B.id[slot] = id; B.hp[slot] = hp; B.dead[slot] = dying;
    } else if (B.on && bleeds(s, o)) {
      if (hp < B.hp[slot]) { int k = 9 + 3 * (B.hp[slot] - hp); spray(s, o, k > 26 ? 26 : k, 1.0f); }
      if (dying && !B.dead[slot]) spray(s, o, 56, 1.3f);
    }
    B.seen[slot] = B.step;
    B.hp[slot] = hp;
    B.dead[slot] = dying;
  }
  /* the drops fly */
  for (int k = 0; k < B.nd; ) {
    Drop *p = &B.d[k];
    float px = p->x, py = p->y;
    p->vy += GRAVITY;
    if (p->vy > 5) p->vy = 5;
    /* a pixel at a time (a thin ledge isn't jumped over): it stops on the
     * first pixel of the ground or a wall, the stain on the free one before
     * it, so it follows a slope's line */
    int steps = (int)ceilf(fmaxf(fabsf(p->vx), fabsf(p->vy)));
    if (steps < 1) steps = 1;
    float fx = px, fy = py;
    bool hit = false;
    for (int i = 1; i <= steps && !hit; i++) {
      float qx = px + p->vx * (float)i / (float)steps, qy = py + p->vy * (float)i / (float)steps;
      if (solid(s, (int)qx, (int)qy)) { hit = true; p->x = qx; p->y = qy; }
      else { fx = qx; fy = qy; }
    }
    if (!hit) { p->x = px + p->vx; p->y = py + p->vy; }
    bool gone = --p->life <= 0 || p->x < 0 || p->x >= MAP_COLS * 8 || p->y >= MAP_ROWS * 8;
    if (!gone && hit) {                                        /* the ground or a wall: a stain beside it */
      if (B.on) stain_map(s, fx, fy, (int)p->x, (int)p->y, p);
      gone = true;
    } else if (!gone) {
      uint16_t u = unit_hit(s, p->x, p->y, p->victim);
      if (u) { if (B.on) stain_unit(s, u, p->x, p->y, p); gone = true; }
    }
    if (gone) { B.d[k] = B.d[--B.nd]; continue; }
    k++;
  }
  /* stains on units that are gone */
  for (int k = 0; k < B.nus; ) {
    UnitStain *u = &B.us[k];
    if (!active(s, u->obj) || obj_get(s, u->obj, OBJ_UNIT) != u->unit || obj_get(s, u->obj, OBJ_HANDLER) == H_DYING) {
      memmove(u, u + 1, (size_t)(B.nus - k - 1) * sizeof *u);   /* (kept in order: the oldest first) */
      B.nus--;
      continue;
    }
    k++;
  }
}

void kaw_blood_reset(void) { B.nd = B.nst = B.st_next = B.nus = 0; memset(B.seen, 0, sizeof B.seen); }
void kaw_blood_install(void) { B.installed = true; kaw_blood_reset(); }
void kaw_blood_set(bool on) { B.on = on; if (!on) kaw_blood_reset(); }
bool kaw_blood_on(void) { return B.on; }

/* the drops and stains, in the game's screen coordinates (map position minus
 * the camera), above the status bar's top only; returns how many */
int kaw_blood_dots(Snes *s, KawBloodDot *out, int max) {
  if (!B.installed || !B.on || !kaw_in_level(s) || !kaw_zoom_ready(s)) return 0;   /* (only over the level's picture: not the screens after it) */
  int cx, cy, n = 0;
  kaw_picture_camera(s, &cx, &cy);                          /* (the picture's camera, not where it's heading) */
  for (int i = 0; i < B.nst && n < max; i++) {
    const Stain *t = &B.st[i];
    if (tile_at(s, t->cell % MAP_COLS, t->cell / MAP_COLS) != t->tile) continue;   /* (the tile changed: gone with it) */
    out[n++] = (KawBloodDot){ (int16_t)(t->x - cx), (int16_t)(t->y - cy), t->size, t->shade };
  }
  for (int i = 0; i < B.nus && n < max; i++) {
    const UnitStain *u = &B.us[i];
    int ox = (int16_t)obj_get(s, u->obj, OBJ_X), oy = (int16_t)obj_get(s, u->obj, OBJ_Y);
    int dx = facing_right(s, u->obj) == u->right ? u->dx : 15 - u->dx;   /* (it turned: the stain with it) */
    int sx = ox + dx - cx, sy = oy + u->dy - cy;
    if (kaw_object_pixel(s, u->obj, sx, sy) == 0) continue;   /* (only on the unit's visible pixels, as it's drawn now) */
    out[n++] = (KawBloodDot){ (int16_t)sx, (int16_t)sy, 1, u->shade };   /* (a pixel: a bigger one would stick out of it) */
  }
  for (int i = 0; i < B.nd && n < max; i++)
    out[n++] = (KawBloodDot){ (int16_t)((int)B.d[i].x - cx), (int16_t)((int)B.d[i].y - cy), B.d[i].size, B.d[i].shade };
  return n;
}

/* (tests: a death's spray from that unit, whoever it is) */
void kaw_blood_test_spray(Snes *s, uint16_t o) { if (B.installed && B.on && o >= W_OBJ_POOL && o < 0x1C7D) spray(s, o, 56, 1.3f); }

void kaw_blood_counts(int *drops, int *stains, int *on_units) { *drops = B.nd; *stains = B.nst; *on_units = B.nus; }
