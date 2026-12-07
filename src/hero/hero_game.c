/*
 * Hero mode's game (hero.h): the assets, the simulation, the view and the
 * sound together.
 *
 * Sound: the machine that loaded the base level is kept, and only its sound
 * chip goes on running, on real time (the core's decoupled audio): the
 * game's own sound program, with the level's music already playing. Effects
 * are sent to it the way the game sends them (0E:BFDC; src/game/effects.c).
 */
#include <stdlib.h>
#include <string.h>
#include "hero.h"
#include "hero_gfx.h"
#include "hero_sim.h"

enum { BASE_LEVEL = 2, SETTLE = 60 };

struct HeroGame {
  HeroCapture cap;
  HeroGfx *gfx;
  Snes *snd;
  HeroSettings set;
  HeroWorld world;
  uint16_t attr[1024];
  HeroSim sim;
  HeroDraw draws[HERO_ACTORS];
};

HeroGame *hero_game_create(const uint8_t *rom, size_t size, const HeroSettings *set, const char **why) {
  HeroGame *g = calloc(1, sizeof *g);
  if (!g) { *why = "out of memory"; return NULL; }
  g->set = *set;
  if (!hero_capture(rom, size, BASE_LEVEL, SETTLE, &g->cap, &g->snd, why)) { free(g); return NULL; }
  g->gfx = hero_gfx_create(rom, size, &g->cap);
  if (!g->gfx) { *why = "the ROM's graphics aren't where they should be"; hero_game_destroy(g); return NULL; }
  hero_gfx_bg_team_palette(g->gfx, HERO_TENT_PAL, HERO_TENT_RED_PAL);
  for (int t = 0; t < 1024; t++) g->attr[t] = (uint16_t)(g->cap.wram[0xE100 + t * 2] | g->cap.wram[0xE101 + t * 2] << 8);
  g->world.attr = g->attr;
  if (!hero_map_build(&g->sim, (const uint16_t *)(g->cap.wram + 0x2000))) {
    *why = "the base level isn't as expected";
    hero_game_destroy(g);
    return NULL;
  }
  hero_sim_start(&g->sim, &g->world, &g->set);
  /* the sound chip from now on runs on real time, the CPU never again */
  snes_set_audio_decoupled(g->snd, true);
  int16_t drop[512 * 2];
  while (snes_audio_read(g->snd, drop, 512) > 0) {}
  return g;
}

void hero_game_destroy(HeroGame *g) {
  if (!g) return;
  hero_gfx_destroy(g->gfx);
  if (g->snd) snes_destroy(g->snd);
  free(g);
}

void hero_game_step(HeroGame *g, const HeroInput *in, int n) { hero_sim_step(&g->sim, &g->world, in, n); }
uint32_t hero_game_steps(const HeroGame *g) { return g->sim.step; }
uint64_t hero_game_hash(const HeroGame *g) { return hero_sim_hash(&g->sim); }

/* ---- the view ---- */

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
  if (!a->on_ground && hero_gfx_anim(g->gfx, a->role, HERO_ANIM_FALL)->frames) { d->anim = HERO_ANIM_FALL; d->frame = 0; }
  else if (!a->on_ground) d->frame = 1;
}

void hero_game_render(HeroGame *g, uint32_t *fb, int w, int h, int stride) {
  const HeroSim *s = &g->sim;
  const HeroActor *me = &s->actor[0];
  int mapw = HERO_MAP_W * 8, maph = HERO_MAP_H * 8;
  int camx = (me->x >> 8) + 8 - w / 2;
  int camy = (me->y >> 8) + 16 - h * 5 / 8;
  camx = w >= mapw ? (mapw - w) / 2 : clampi(camx, 0, mapw - w);
  camy = h >= maph ? maph - h : clampi(camy, 0, maph - h);
  int n = 0;
  for (int i = HERO_ACTORS - 1; i >= 1; i--)   /* (the local player last: in front) */
    if (s->actor[i].kind != HERO_ACTOR_NONE) actor_draw(g, &s->actor[i], &g->draws[n++]);
  actor_draw(g, me, &g->draws[n++]);
  hero_gfx_render(g->gfx, fb, w, h, stride, camx, camy, &s->map[0][0], g->draws, n);
}

/* ---- sound ---- */

void hero_game_audio_run(HeroGame *g, int samples) { snes_audio_run(g->snd, samples); }
int hero_game_audio_read(HeroGame *g, int16_t *out, int max_frames) { return snes_audio_read(g->snd, out, max_frames); }
