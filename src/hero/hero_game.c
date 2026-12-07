/*
 * Hero mode's assets and matches (hero.h).
 *
 * Assets: the capture of the base level (and the font, on the way), the
 * graphics built from it and the ROM, and the capture's machine, of which
 * only the sound chip goes on running, on real time (the core's decoupled
 * audio): the game's own sound program, with the level's music playing.
 * Effects will be sent to it the way the game sends them (0E:BFDC;
 * src/game/effects.c).
 *
 * A match: the simulation (hero_sim.c) and the view of it.
 */
#include <stdlib.h>
#include <string.h>
#include "hero_internal.h"

enum { BASE_LEVEL = 2, SETTLE = 60 };

/* ---- assets ---- */

HeroAssets *hero_assets_load(const uint8_t *rom, size_t size, const char **why) {
  HeroAssets *as = calloc(1, sizeof *as);
  if (!as) { *why = "out of memory"; return NULL; }
  if (!hero_capture(rom, size, BASE_LEVEL, SETTLE, &as->cap, &as->snd, why)) { free(as); return NULL; }
  as->gfx = hero_gfx_create(rom, size, &as->cap);
  if (!as->gfx) { *why = "the ROM's graphics aren't where they should be"; hero_assets_free(as); return NULL; }
  hero_gfx_bg_team_palette(as->gfx, HERO_TENT_PAL, HERO_TENT_RED_PAL);
  for (int t = 0; t < 1024; t++) as->attr[t] = (uint16_t)(as->cap.wram[0xE100 + t * 2] | as->cap.wram[0xE101 + t * 2] << 8);
  for (int k = 0; k < 2; k++)
    for (int i = 0; i < 64; i++)
      as->slope[k][i] = (uint16_t)(as->cap.wram[0xF100 + k * 0x80 + i * 2] | as->cap.wram[0xF101 + k * 0x80 + i * 2] << 8);
  as->world.attr = as->attr;
  as->world.slope[0] = as->slope[0];
  as->world.slope[1] = as->slope[1];
  /* the sound chip from now on runs on real time, the CPU never again */
  snes_set_audio_decoupled(as->snd, true);
  int16_t drop[512 * 2];
  while (snes_audio_read(as->snd, drop, 512) > 0) {}
  return as;
}

void hero_assets_free(HeroAssets *as) {
  if (!as) return;
  hero_gfx_destroy(as->gfx);
  if (as->snd) snes_destroy(as->snd);
  free(as);
}

void hero_audio_run(HeroAssets *as, int samples) { snes_audio_run(as->snd, samples); }
int hero_audio_read(HeroAssets *as, int16_t *out, int max_frames) { return snes_audio_read(as->snd, out, max_frames); }

/* ---- a match ---- */

struct HeroGame {
  HeroAssets *as;
  HeroSettings set;
  HeroSim sim;
  HeroDraw draws[HERO_ACTORS];
  /* the camera (not part of the simulation): eased toward the local hero,
   * looking ahead where he runs; it keeps to the height he last stood at
   * while he jumps, and follows a fall at once */
  int32_t cam_x, cam_y, ref_y;        /* 1/256 px; the view's centre at the feet */
  bool cam_valid;
};

HeroGame *hero_game_create(HeroAssets *as, const HeroSettings *set) {
  HeroGame *g = calloc(1, sizeof *g);
  if (!g) return NULL;
  g->as = as;
  g->set = *set;
  if (!hero_map_build(&g->sim, (const uint16_t *)(as->cap.wram + 0x2000))) { free(g); return NULL; }
  hero_sim_start(&g->sim, &as->world, &g->set);
  return g;
}

void hero_game_destroy(HeroGame *g) { free(g); }
static void camera_step(HeroGame *g) {
  const HeroActor *me = &g->sim.actor[0];
  int32_t feet = me->y + 16 * HERO_FIX, mid = me->x + 8 * HERO_FIX;
  if (me->on_ground || me->climbing || !g->cam_valid) g->ref_y = feet;
  int32_t ty = g->ref_y;
  if (feet > ty) ty = feet;                         /* falling: at once */
  if (feet < ty - 56 * HERO_FIX) ty = feet + 56 * HERO_FIX;   /* high up a jump or ladder */
  int32_t tx = mid + (me->facing_right ? 1 : -1) * 28 * HERO_FIX + me->vx * 10;
  if (!g->cam_valid) { g->cam_x = tx; g->cam_y = ty; g->cam_valid = true; return; }
  g->cam_x += (tx - g->cam_x) / 12;
  g->cam_y += (ty - g->cam_y) / 6;
}

void hero_game_step(HeroGame *g, const HeroInput *in, int n) {
  hero_sim_step(&g->sim, &g->as->world, in, n);
  camera_step(g);
}
const HeroSim *hero_game_sim(const HeroGame *g) { return &g->sim; }
uint32_t hero_game_steps(const HeroGame *g) { return g->sim.step; }
uint64_t hero_game_hash(const HeroGame *g) { return hero_sim_hash(&g->sim); }

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void actor_draw(HeroGame *g, const HeroActor *a, HeroDraw *d) {
  memset(d, 0, sizeof *d);
  d->x = a->x >> 8;
  d->y = a->y >> 8;
  d->team = a->team;
  d->facing_right = a->facing_right;
  d->obj_attr = 0x2600;                /* palette 3, priority 2: the player's units' */
  d->anim = HERO_ANIM_WALK;
  d->frame = a->anim_frame;
  if (a->kind == HERO_ACTOR_KING) { d->page = HERO_KING; return; }
  d->page = a->role;
  const HeroAnim *climb = hero_gfx_anim(g->as->gfx, a->role, HERO_ANIM_CLIMB);
  if (a->climbing && climb->frames) { d->anim = HERO_ANIM_CLIMB; d->frame = (uint16_t)(a->anim_frame % climb->frames); }
  else if (!a->on_ground && !a->climbing && hero_gfx_anim(g->as->gfx, a->role, HERO_ANIM_FALL)->frames) { d->anim = HERO_ANIM_FALL; d->frame = 0; }
  else if (!a->on_ground) d->frame = 1;
}

void hero_game_render_at(HeroGame *g, uint32_t *fb, int w, int h, int stride, int cx, int cy) {
  const HeroSim *s = &g->sim;
  int mapw = HERO_MAP_W * 8, maph = HERO_MAP_H * 8;
  int camx = cx - w / 2, camy = cy - h * 5 / 8;
  camx = w >= mapw ? (mapw - w) / 2 : clampi(camx, 0, mapw - w);
  camy = h >= maph ? maph - h : clampi(camy, 0, maph - h);
  int n = 0;
  for (int i = HERO_ACTORS - 1; i >= 1; i--)   /* (the local player last: in front) */
    if (s->actor[i].kind != HERO_ACTOR_NONE) actor_draw(g, &s->actor[i], &g->draws[n++]);
  if (s->actor[0].kind != HERO_ACTOR_NONE) actor_draw(g, &s->actor[0], &g->draws[n++]);
  hero_gfx_render(g->as->gfx, fb, w, h, stride, camx, camy, &s->map[0][0], g->draws, n);
}

void hero_game_render(HeroGame *g, uint32_t *fb, int w, int h, int stride) {
  if (!g->cam_valid) camera_step(g);
  hero_game_render_at(g, fb, w, h, stride, g->cam_x >> 8, g->cam_y >> 8);
}
