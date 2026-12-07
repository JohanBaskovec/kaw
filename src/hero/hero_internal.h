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
  uint8_t pan[2][256];        /* a sound's volume and pan entry by distance from the view's middle (00:8FC1, 00:90C1) */
  uint8_t snd_toggle;         /* + 1 every other sound, so the same sound twice is new (the game's dp $10) */
  HeroAnim archer_draw;       /* the archer drawing his bow (the part list at 00:9263, his type slot 0) */
};

/* a sound effect to the sound chip as the game sends one (0E:BFDC) */
void hero_sound(HeroAssets *as, uint8_t sound, uint8_t entry);

/* the simulation's state (tools, tests) */
const HeroSim *hero_game_sim(const HeroGame *g);

/* where the local hero's middle was in the last view rendered (view pixels) */
void hero_game_view_mid(const HeroGame *g, int *x, int *y);
/* sounds on (the matches played) or off (the set-up screen's backdrop) */
void hero_game_set_sound(HeroGame *g, bool on);

/* the view of a match from a camera centred on map point (cx, cy) */
void hero_game_render_at(HeroGame *g, uint32_t *fb, int w, int h, int stride, int cx, int cy);

#endif
