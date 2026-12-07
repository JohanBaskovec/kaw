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
  HeroWorld world;
};

/* the view of a match from a camera centred on map point (cx, cy) */
void hero_game_render_at(HeroGame *g, uint32_t *fb, int w, int h, int stride, int cx, int cy);

#endif
