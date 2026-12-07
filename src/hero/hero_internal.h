/*
 * Hero mode's engine: what its parts share (not for front ends: hero.h).
 */
#ifndef HERO_INTERNAL_H
#define HERO_INTERNAL_H

#include "hero.h"
#include "hero_gfx.h"
#include "hero_sim.h"

struct HeroAssets {
  HeroCapture cap;
  HeroGfx *gfx;
  Snes *snd;                  /* the capture's machine: only its sound chip runs */
  uint16_t attr[1024];        /* tile attributes (the original's 7E:E100) */
  uint16_t slope[2][64];      /* slope profiles (7E:F100, F180) */
  HeroWorld world;
};

/* the simulation's state (tools, tests) */
const HeroSim *hero_game_sim(const HeroGame *g);

/* the view of a match from a camera centred on map point (cx, cy) */
void hero_game_render_at(HeroGame *g, uint32_t *fb, int w, int h, int stride, int cx, int cy);

#endif
