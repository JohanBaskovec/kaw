/*
 * Hero mode's engine: what its parts share (not for front ends: hero.h).
 */
#ifndef HERO_INTERNAL_H
#define HERO_INTERNAL_H

#include "hero.h"
#include "hero_gfx.h"
#include "hero_sim.h"
#include "hero_ai.h"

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
  HeroAnim puff;              /* a puff of smoke (template $0404, parts 16FA): a jump's take-off */
  HeroAnim keg;               /* a lit keg (template $0204, parts 09A3: 2 frames, the fuse sparking) */
  HeroAnim ember;             /* a burning piece flying from a burst (parts 0E75, 2 frames) */
  HeroAnim sparkle;           /* a sparkle (parts 12DA, 3 frames) */
  HeroAnim class_action;      /* the class's action (the part list at 00:9243, type slot 0): the shield man's shield coming round, the builder's hammer, the mages' casting */
};

/* a sound effect to the sound chip as the game sends one (0E:BFDC) */
void hero_sound(HeroAssets *as, uint8_t sound, uint8_t entry);

/* the simulation's state (tools, tests); the AI players (NULL: off) */
const HeroSim *hero_game_sim(const HeroGame *g);
HeroAi *hero_game_ai(HeroGame *g);

/* where the local hero's middle was in the last view rendered (view pixels) */
void hero_game_view_mid(const HeroGame *g, int *x, int *y);
/* sounds on (the matches played) or off (the set-up screen's backdrop) */
void hero_game_set_sound(HeroGame *g, bool on);

/* the view of a match from a camera centred on map point (cx, cy) */
void hero_game_render_at(HeroGame *g, uint32_t *fb, int w, int h, int stride, int cx, int cy);

/* a twin-stick's right stick read as attacks (hero_stick.c): a quick circle
 * slashes, a pull let go lunges the other way, the archer draws and shoots,
 * the shield man raises his shield, the builder and barrel man aim and put */
enum { HERO_STICK_WINDOW = 45 };     /* steps a circle must be done in (0.75 s) */
typedef struct {
  bool held, circled, drawing, pulling, steady;
  int steps;                  /* held so long */
  float last, total;          /* the angle last step; the turning since pushed */
  float turn[HERO_STICK_WINDOW];   /* each step's turning, the last ones */
  int ti;
  float ux, uy;               /* where it points (1 long) */
  float len;                  /* the builder's, the barrel man's: how far (px), pushed so far */
  int slash_left;             /* a slash asked for: its button held so many steps more */
  float slash_x, slash_y;
} HeroStick;
void hero_stick_reset(HeroStick *st);
/* x, y: the stick, -127..127 each (y down); `me` the local hero (NULL:
 * none); adds the gesture's buttons and aim to `in` */
void hero_stick_step(HeroStick *st, int x, int y, const HeroActor *me, HeroInput *in);
/* while a pull is held: the direction it will lunge or shoot (1 long) */
bool hero_stick_pull(const HeroStick *st, float *dx, float *dy);

#endif
