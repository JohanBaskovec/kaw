/*
 * Hero mode's assets and matches (hero.h).
 *
 * Assets: the capture of the base level (and the font, on the way), the
 * graphics built from it and the ROM, and the capture's machine, of which
 * only the sound chip goes on running, on real time (the core's decoupled
 * audio): the game's own sound program, with the level's music playing.
 * Effects are sent to it the way the game sends them (0E:BFDC;
 * src/game/effects.c): port 2 the volume and pan entry, port 1 the sound.
 *
 * A match: the simulation (hero_sim.c) and the view of it: the camera, the
 * sounds of what happened, the slash arcs, health bars and the HUD.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hero_internal.h"

enum { BASE_LEVEL = 2, SETTLE = 60, PUFF_LIST = 0x16FA, KEG_LIST = 0x09A3, EMBER_LIST = 0x0E75, SPARKLE_LIST = 0x12DA };

/* the jump's look (the view only: none of it is in the simulation) */
enum {
  TRAIL = 12,                 /* positions kept */
  GHOSTS = 4, GHOST_EVERY = 2,   /* the trail: copies 2, 4, 6, 8 steps behind */
  PUFFS = 24, PUFF_FRAME_STEPS = 4,
  EMBERS = 32, EMBER_STEPS = 40,
  SHAKE_STEPS = 12,
  SQUASH_STEPS = 9,
  SPARKS = 24, SPARK_FRAME_STEPS = 5,
  BOLTS = 4, BOLT_STEPS = 12,
};
/* the dark mage's fire (a single sprite, OAM attributes: the original's
 * template's tile and attribute words; his lightning's tiles are loaded
 * only when he casts it, so not in the capture: it's drawn as lines) */
enum {
  FIREBALL_SPRITE = 0x2A00 | 0x011C,   /* 8 x 8: the dark mage's shot (template 13B8) and fire (0744) */
};
typedef struct {
  bool was_ground, was_climb, seen;
  int32_t last_vy;
  uint8_t squash, squash_k;    /* steps left; strength out of 256 */
  uint8_t head;                /* the trail: a ring of where he was */
  struct { int16_t x, y; uint8_t air, facing; } at[TRAIL];
} HeroFx;
typedef struct { int16_t x, y; uint8_t t, on, dark, pad; } HeroPuff;   /* dark: a hex's (purple) */
typedef struct { int32_t x, y, vx, vy; uint8_t t, on; } HeroEmber;   /* 1/256 px */

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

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
  for (int i = 0; i < 6; i++) as->world.ladder[i] = (uint16_t)(as->cap.wram[0x07DB + i * 2] | as->cap.wram[0x07DC + i * 2] << 8);   /* (DB $07DB) */
  as->world.barrel = (uint16_t)(as->cap.wram[0x33] | as->cap.wram[0x34] << 8);                                                     /* (dp $33) */
  /* the sounds' volume and pan tables (00:8FC1 and 00:90C1, LoROM: file 0FC1, 10C1) */
  size_t base = size % 1024 == 512 ? 512 : 0;
  if (size < base + 0x11C1) { *why = "the ROM is too small"; hero_assets_free(as); return NULL; }
  memcpy(as->pan[0], rom + base + 0x0FC1, 256);
  memcpy(as->pan[1], rom + base + 0x10C1, 256);
  hero_gfx_load_list(as->gfx, (uint16_t)(rom[base + 0x1263] | rom[base + 0x1264] << 8), &as->archer_draw);
  hero_gfx_load_list(as->gfx, PUFF_LIST, &as->puff);
  hero_gfx_load_list(as->gfx, KEG_LIST, &as->keg);
  hero_gfx_load_list(as->gfx, EMBER_LIST, &as->ember);
  hero_gfx_load_list(as->gfx, SPARKLE_LIST, &as->sparkle);
  hero_gfx_load_list(as->gfx, (uint16_t)(rom[base + 0x1243] | rom[base + 0x1244] << 8), &as->class_action);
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

void hero_sound(HeroAssets *as, uint8_t sound, uint8_t entry) {
  as->snd_toggle ^= 1;
  snes_apu_port_write(as->snd, 2, entry, true);
  snes_apu_port_write(as->snd, 1, (uint8_t)(sound + as->snd_toggle), false);
}

/* ---- a match ---- */

struct HeroGame {
  HeroAssets *as;
  HeroAi *ai;                         /* the AI players (NULL: off) */
  HeroSettings set;
  HeroSim sim;
  HeroDraw draws[HERO_ACTORS * (1 + GHOSTS) + HERO_SHOTS * 3 + 2 * PUFFS + EMBERS + HERO_ROLES + SPARKS + HERO_FIRES];
  HeroFx fx[HERO_ACTORS];
  HeroPuff puff[PUFFS];
  HeroEmber ember[EMBERS];
  HeroPuff spark[SPARKS];
  struct { int16_t x, y; uint8_t t, on; } bolt[BOLTS];
  uint32_t fx_rng;
  int shake;                          /* steps left of a burst's shake */
  bool sound;
  /* the camera (not part of the simulation): eased toward the local hero,
   * looking ahead where he runs; it keeps to the height he last stood at
   * while he jumps, follows a fall at once, and jumps to him when he's far
   * (back at his tent) */
  int32_t cam_x, cam_y, ref_y;        /* 1/256 px; the view's centre at the feet */
  bool cam_valid;
  int view_x, view_y;                 /* the last view's top-left (map px) */
};

HeroGame *hero_game_create(HeroAssets *as, const HeroSettings *set) {
  HeroGame *g = calloc(1, sizeof *g);
  if (!g) return NULL;
  g->as = as;
  g->set = *set;
  g->sound = true;
  if (!hero_map_build(&g->sim, (const uint16_t *)(as->cap.wram + 0x2000))) { free(g); return NULL; }
  hero_sim_start(&g->sim, &as->world, &g->set);
  if (set->ai) {
    g->ai = malloc(sizeof *g->ai);
    if (!g->ai) { free(g); return NULL; }
    hero_ai_init(g->ai, &g->sim, &as->world, set->ai_level, set->seed);
  }
  return g;
}

void hero_game_destroy(HeroGame *g) { if (g) free(g->ai); free(g); }
void hero_game_set_sound(HeroGame *g, bool on) { g->sound = on; }

static void camera_step(HeroGame *g) {
  const HeroActor *me = &g->sim.actor[0];
  int32_t feet = me->y + 16 * HERO_FIX, mid = me->x + 8 * HERO_FIX;
  if (me->on_ground || me->climbing || !g->cam_valid) g->ref_y = feet;
  int32_t ty = g->ref_y;
  if (feet > ty) ty = feet;                         /* falling: at once */
  if (feet < ty - 56 * HERO_FIX) ty = feet + 56 * HERO_FIX;   /* high up a jump or ladder */
  int32_t tx = mid + (me->facing_right ? 1 : -1) * 28 * HERO_FIX + me->vx * 10;
  bool far = tx - g->cam_x > 320 * HERO_FIX || g->cam_x - tx > 320 * HERO_FIX;   /* (back at his tent: no long pan) */
  if (!g->cam_valid || far) { g->cam_x = tx; g->cam_y = ty; g->ref_y = feet; g->cam_valid = true; return; }
  g->cam_x += (tx - g->cam_x) / 12;
  g->cam_y += (ty - g->cam_y) / 6;
}

/* the step's sounds: one a step (the ports hold one), a death before a
 * clash, its volume and pan by where it is from the view's middle (0E:C005:
 * |dx| < 240, |dy| / 16 < 15, else not heard) */
static void play_events(HeroGame *g) {
  const HeroSim *s = &g->sim;
  const HeroEvent *e = NULL;
  for (int i = 0; i < s->events; i++) {
    const HeroEvent *c = &s->event[i];
    if (!c->sound) continue;
    if (!e || (c->sound == HERO_SOUND_DEATH && e->sound != HERO_SOUND_DEATH) || (c->sound == HERO_SOUND_BURST && e->sound != HERO_SOUND_DEATH)) e = c;
  }
  if (!e || !g->sound) return;
  int dx = (g->cam_x >> 8) - e->x, dy = (g->cam_y >> 8) - 16 - e->y;
  bool right = dx < 0;
  if (dx < 0) dx = -dx - 1;
  if (dy < 0) dy = -dy - 1;
  if (dx >= 0xF0 || dy >> 4 >= 15) return;
  hero_sound(g->as, e->sound, g->as->pan[right][(dx & 0xF0) | (dy >> 4)]);
}

static void puff_at(HeroGame *g, int x, int y, int t) {
  for (int k = 0; k < PUFFS; k++)
    if (!g->puff[k].on) { g->puff[k] = (HeroPuff){ (int16_t)x, (int16_t)y, (uint8_t)t, 1, 0, 0 }; return; }
}
static void dark_puff_at(HeroGame *g, int x, int y, int t) {
  for (int k = 0; k < PUFFS; k++)
    if (!g->puff[k].on) { g->puff[k] = (HeroPuff){ (int16_t)x, (int16_t)y, (uint8_t)t, 1, 1, 0 }; return; }
}
static void spark_at(HeroGame *g, int x, int y, int t) {
  for (int k = 0; k < SPARKS; k++)
    if (!g->spark[k].on) { g->spark[k] = (HeroPuff){ (int16_t)x, (int16_t)y, (uint8_t)t, 1, 0, 0 }; return; }
}
static uint32_t fx_rnd(HeroGame *g) {
  uint32_t x = g->fx_rng ? g->fx_rng : 0x9E3779B9u;
  x ^= x << 13; x ^= x >> 17; x ^= x << 5;
  return g->fx_rng = x;
}
static void ember_at(HeroGame *g, int x, int y, int speed) {
  for (int k = 0; k < EMBERS; k++)
    if (!g->ember[k].on) {
      int ang = (int)(fx_rnd(g) % 180), sp = speed / 2 + (int)(fx_rnd(g) % (uint32_t)(speed / 2 + 1));
      double a = (ang + 180) * 3.14159265 / 180.0;   /* (upward half) */
      g->ember[k] = (HeroEmber){ x * HERO_FIX, y * HERO_FIX, (int32_t)(cos(a) * sp), (int32_t)(sin(a) * sp), 0, 1 };
      return;
    }
}

/* the effects of what happened: puffs where a piece is built or breaks, a
 * burst's puffs, burning pieces flying and the view shaking */
static void events_fx(HeroGame *g) {
  const HeroSim *s = &g->sim;
  for (int i = 0; i < s->events; i++) {
    const HeroEvent *e = &s->event[i];
    if (e->fx == HERO_FX_BUILT) { puff_at(g, e->x, e->y + 6, 4); }
    else if (e->fx == HERO_FX_BREAK) {
      puff_at(g, e->x, e->y + 4, 0); puff_at(g, e->x, e->y - 4, 2);
      for (int k = 0; k < 3; k++) ember_at(g, e->x, e->y, 2 * HERO_FIX);
    } else if (e->fx == HERO_FX_BURST) {
      for (int k = 0; k < 4; k++) puff_at(g, e->x + (k & 1 ? 6 : -6) * (k / 2 + 1) / 2, e->y + 4 - k * 4, 0);
      for (int k = 0; k < 10; k++) ember_at(g, e->x, e->y, 4 * HERO_FIX);
      g->shake = SHAKE_STEPS;
    } else if (e->fx == HERO_FX_SPARKLE) {
      spark_at(g, e->x - 7, e->y - 10, 0); spark_at(g, e->x + 3, e->y - 4, 3); spark_at(g, e->x - 3, e->y + 2, 6);
    } else if (e->fx == HERO_FX_BLINK) {
      puff_at(g, e->x, e->y + 10, 0); puff_at(g, e->x, e->y + 2, 1); puff_at(g, e->x, e->y - 6, 2);
    } else if (e->fx == HERO_FX_HEX) {
      dark_puff_at(g, e->x, e->y + 8, 0); dark_puff_at(g, e->x, e->y - 2, 2);
    } else if (e->fx == HERO_FX_BLAST) {
      puff_at(g, e->x, e->y + 4, 1);
      for (int k = 0; k < (e->sound ? 6 : 2); k++) ember_at(g, e->x, e->y, 3 * HERO_FIX);
    } else if (e->fx == HERO_FX_BOLT) {
      for (int k = 0; k < BOLTS; k++)
        if (!g->bolt[k].on) { g->bolt[k].x = e->x; g->bolt[k].y = e->y; g->bolt[k].t = 0; g->bolt[k].on = 1; break; }
      puff_at(g, e->x, e->y - 2, 0);
      for (int k = 0; k < 6; k++) ember_at(g, e->x, e->y - 2, 3 * HERO_FIX);
      g->shake = SHAKE_STEPS / 2;
    }
  }
  for (int k = 0; k < SPARKS; k++)
    if (g->spark[k].on && ++g->spark[k].t >= (g->as->sparkle.frames ? g->as->sparkle.frames : 1) * SPARK_FRAME_STEPS + 6) g->spark[k].on = 0;
  for (int k = 0; k < BOLTS; k++)
    if (g->bolt[k].on && ++g->bolt[k].t >= BOLT_STEPS) g->bolt[k].on = 0;
  for (int k = 0; k < EMBERS; k++) {
    HeroEmber *m = &g->ember[k];
    if (!m->on) continue;
    m->x += m->vx; m->y += m->vy; m->vy += 40;
    if (++m->t >= EMBER_STEPS) m->on = 0;
  }
  if (g->shake) g->shake--;
}

/* the jump's look, from how the heroes moved this step: a puff where one
 * left the ground jumping, where each was (the trail), a squash where one
 * landed from a fall (stronger the faster) */
static void fx_step(HeroGame *g) {
  for (int i = 0; i < HERO_ACTORS; i++) {
    const HeroActor *a = &g->sim.actor[i];
    HeroFx *f = &g->fx[i];
    if (a->kind != HERO_ACTOR_HERO) continue;
    bool ground = a->on_ground && !a->dead, climb = a->climbing != 0;
    if (f->seen) {
      if (f->was_ground && !a->on_ground && a->jumping && a->vy < 0) {
        for (int k = 0; k < PUFFS; k++)
          if (!g->puff[k].on) { g->puff[k] = (HeroPuff){ (int16_t)hero_mid_x(a), (int16_t)((a->y >> 8) + 16), 0, 1, 0, 0 }; break; }
      }
      if (!f->was_ground && !f->was_climb && ground && !climb && f->last_vy > 2 * HERO_FIX) {
        int k = (f->last_vy - 2 * HERO_FIX) * 256 / (4 * HERO_FIX);
        f->squash_k = (uint8_t)clampi(96 + k, 96, 255);
        f->squash = SQUASH_STEPS;
      } else if (f->squash) f->squash--;
    }
    f->head = (uint8_t)((f->head + 1) % TRAIL);
    f->at[f->head].x = (int16_t)(a->x >> 8);
    f->at[f->head].y = (int16_t)(a->y >> 8);
    f->at[f->head].air = !a->on_ground && !climb && !a->dead && a->action != HERO_ACT_LUNGE ? 1 : a->action == HERO_ACT_LUNGE ? 2 : 0;
    f->at[f->head].facing = a->facing_right;
    f->was_ground = ground;
    f->was_climb = climb;
    f->last_vy = a->vy;
    f->seen = true;
  }
  for (int k = 0; k < PUFFS; k++)
    if (g->puff[k].on && ++g->puff[k].t >= g->as->puff.frames * PUFF_FRAME_STEPS) g->puff[k].on = 0;
}

void hero_game_step(HeroGame *g, const HeroInput *in, int n) {
  if (g->ai) {                        /* the AI's inputs for the heroes no human drives */
    HeroInput all[HERO_PLAYERS];
    memset(all, 0, sizeof all);
    memcpy(all, in, sizeof *in * (size_t)(n < HERO_PLAYERS ? n : HERO_PLAYERS));
    hero_ai_step(g->ai, &g->sim, &g->as->world, all);
    hero_sim_step(&g->sim, &g->as->world, all, HERO_PLAYERS);
  } else
    hero_sim_step(&g->sim, &g->as->world, in, n);
  camera_step(g);
  play_events(g);
  fx_step(g);
  events_fx(g);
}
const HeroSim *hero_game_sim(const HeroGame *g) { return &g->sim; }
HeroAi *hero_game_ai(HeroGame *g) { return g->ai; }
uint32_t hero_game_steps(const HeroGame *g) { return g->sim.step; }
uint64_t hero_game_hash(const HeroGame *g) { return hero_sim_hash(&g->sim); }

void hero_game_view_mid(const HeroGame *g, int *x, int *y) {
  *x = hero_mid_x(&g->sim.actor[0]) - g->view_x;
  *y = hero_mid_y(&g->sim.actor[0]) - g->view_y;
}

enum { SLASH_STEPS = HERO_SLASH_STEPS, SLASH_HIT = HERO_SLASH_HIT, DIE_FRAME_STEPS = 10 };

static void actor_draw(HeroGame *g, const HeroActor *a, HeroDraw *d) {
  const HeroGfx *gfx = g->as->gfx;
  memset(d, 0, sizeof *d);
  d->x = a->x >> 8;
  d->y = a->y >> 8;
  d->team = a->team;
  d->facing_right = a->facing_right;
  d->obj_attr = 0x2600;                /* palette 3, priority 2: the player's units' */
  d->anim = HERO_ANIM_WALK;
  d->frame = a->anim_frame;
  d->page = a->kind == HERO_ACTOR_KING ? HERO_KING : a->role;
  const HeroAnim *die = hero_gfx_anim(gfx, d->page, HERO_ANIM_DIE);
  const HeroAnim *hurt = hero_gfx_anim(gfx, d->page, HERO_ANIM_HURT);
  const HeroAnim *fight = hero_gfx_anim(gfx, d->page, HERO_ANIM_FIGHT);
  const HeroAnim *climb = hero_gfx_anim(gfx, d->page, HERO_ANIM_CLIMB);
  if (a->dead && die->frames) {
    int f = a->dead_time / DIE_FRAME_STEPS;
    d->anim = HERO_ANIM_DIE; d->frame = (uint16_t)(f < die->frames ? f : die->frames - 1);
  } else if (a->hurt && hurt->frames) {
    d->anim = HERO_ANIM_HURT; d->frame = 0;
  } else if (a->action == HERO_ACT_SLASH && fight->frames) {
    int f = a->action_time * fight->frames / SLASH_STEPS;
    d->anim = HERO_ANIM_FIGHT; d->frame = (uint16_t)(f < fight->frames ? f : fight->frames - 1);
  } else if (a->action == HERO_ACT_CHARGE && fight->frames) {
    d->anim = HERO_ANIM_FIGHT; d->frame = 0;   /* (winding up) */
  } else if (a->action == HERO_ACT_LUNGE && fight->frames) {
    d->anim = HERO_ANIM_FIGHT; d->frame = (uint16_t)(fight->frames - 1);   /* (the thrust) */
  } else if (a->action == HERO_ACT_DRAW && g->as->archer_draw.frames) {
    int n = g->as->archer_draw.frames, f = a->action_time * n / 16;    /* (the bow up in 16 steps, then held) */
    d->list = &g->as->archer_draw; d->frame = (uint16_t)(f < n ? f : n - 1);
  } else if (a->action == HERO_ACT_CAST && g->as->class_action.frames) {   /* (his arms up, the spell) */
    int n = g->as->class_action.frames, f = a->action_time * n / HERO_CAST_STEPS;
    d->list = &g->as->class_action; d->frame = (uint16_t)(f < n ? f : n - 1);
  } else if ((a->action == HERO_ACT_BUILD || a->action == HERO_ACT_HAMMER) && g->as->class_action.frames) {
    int n = g->as->class_action.frames, step = a->action == HERO_ACT_HAMMER ? 4 : 3;   /* (his hammer swinging) */
    d->list = &g->as->class_action; d->frame = (uint16_t)((a->action_time / step) % n);
  } else if ((a->action == HERO_ACT_PUT || a->action == HERO_ACT_THROW) && fight->frames) {
    int f = a->action_time * fight->frames / 10;
    d->anim = HERO_ANIM_FIGHT; d->frame = (uint16_t)(f < fight->frames ? f : fight->frames - 1);
  } else if ((a->action == HERO_ACT_SHIELD || a->action == HERO_ACT_BASH) && g->as->class_action.frames >= 3) {
    /* the shield coming round to face out (the action's frames 2, 1, 0: its back, its edge, its face), then held */
    int t = a->action == HERO_ACT_BASH ? 99 : a->action_time;
    d->list = &g->as->class_action; d->frame = (uint16_t)(t < 2 ? 2 : t < HERO_SHIELD_UP ? 1 : 0);
  } else if (a->kind == HERO_ACTOR_KING) {
    return;
  } else if (a->climbing && climb->frames) {
    d->anim = HERO_ANIM_CLIMB; d->frame = (uint16_t)(a->anim_frame % climb->frames);
  } else if (!a->on_ground) {
    d->frame = 0;                      /* in the air: standing (the trail and the landing's squash show the jump) */
  }
  /* the mages' spells on him: hexed purple, warded blue, rallied gold (pulsing) */
  if (!a->dead && (a->hex || a->ward || a->rally)) {
    int pulse = (int)((g->sim.step / 3) % 8), k = 70 + (pulse < 4 ? pulse : 8 - pulse) * 14;
    d->tint = a->hex ? 0xA040F0 : a->ward ? 0x50A0FF : 0xFFD040;
    d->tint_k = (uint16_t)(a->hex ? k + 30 : k);
  }
  /* the knight winding up his lunge: shaking faster and faster, red once loaded */
  if (a->action == HERO_ACT_CHARGE && !a->dead) {
    int t = a->action_time, full = HERO_CHARGE_STEPS;
    int phase = t >= full ? t : t * t / 60;          /* (a side every 60 / (2t + 1) steps: every 8 at first, every step when loaded) */
    d->x += phase & 1 ? 1 : -1;
    if (t >= full) {
      int pulse = (int)((g->sim.step / 2) % 6);
      d->tint = 0xFF2010;
      d->tint_k = (uint16_t)(95 + (pulse < 3 ? pulse : 6 - pulse) * 15);
    }
  }
  /* the landing's squash: flattened and a little wider, then back, a little past */
  const HeroFx *f = &g->fx[a - g->sim.actor];
  if (f->squash && !a->dead) {
    static const int8_t curve[SQUASH_STEPS] = { 0, -4, 3, 10, 20, 34, 52, 74, 100 };   /* by steps left: the share of the squash (negative: stretched) */
    int amt = curve[f->squash - 1] * f->squash_k / 100;   /* /256 of the full squash */
    d->scale_y = (uint16_t)(256 - amt * 72 / 256);
    d->scale_x = (uint16_t)(256 + amt * 36 / 256);
  }
}

/* the trail: fainter copies of him standing where he was 2, 4, 6, 8 steps ago, while in the air */
static int trail_draw(HeroGame *g, int i, HeroDraw *d) {
  const HeroActor *a = &g->sim.actor[i];
  const HeroFx *f = &g->fx[i];
  if (a->kind != HERO_ACTOR_HERO || !f->seen) return 0;
  static const uint8_t alpha[GHOSTS] = { 72, 52, 34, 18 };
  int n = 0;
  for (int k = GHOSTS; k >= 1; k--) {
    const int idx = (f->head + TRAIL - k * GHOST_EVERY) % TRAIL;
    if (!f->at[idx].air) continue;
    HeroDraw *e = &d[n++];
    memset(e, 0, sizeof *e);
    e->x = f->at[idx].x; e->y = f->at[idx].y;
    e->team = a->team; e->facing_right = f->at[idx].facing;
    e->obj_attr = 0x2600; e->anim = HERO_ANIM_WALK; e->frame = 0;
    e->page = a->role;
    e->alpha = alpha[k - 1];
    if (f->at[idx].air == 2) {         /* (a lunge: his thrust) */
      const HeroAnim *fight = hero_gfx_anim(g->as->gfx, e->page, HERO_ANIM_FIGHT);
      if (fight->frames) { e->anim = HERO_ANIM_FIGHT; e->frame = (uint16_t)(fight->frames - 1); }
    }
  }
  return n;
}

/* a take-off's puff: the game's (8 x 8, growing over 4 frames) on each side
 * of the feet, drifting out and a little up */
static int puff_draw(HeroGame *g, const HeroPuff *p, HeroDraw *d) {
  int out = p->t / 3, up = p->t / 6;
  for (int side = 0; side < 2; side++) {
    memset(&d[side], 0, sizeof d[side]);
    if (p->dark) { d[side].tint = 0x8030C0; d[side].tint_k = 150; }
    d[side].x = side ? p->x + 1 + out : p->x - 9 - out;
    d[side].y = p->y - 7 - up;
    d[side].page = HERO_KING;
    d[side].list = &g->as->puff;
    d[side].facing_right = (uint8_t)side;
    d[side].frame = (uint16_t)(p->t / PUFF_FRAME_STEPS);
    d[side].obj_attr = 0x2400;         /* (the game's: palette 2, priority 2; the parts have their own) */
  }
  return 2;
}

/* an arrow's picture (00:E0-E5, 8 x 8, palette 4) by its direction: the
 * six point down-left steeply, down-left, left, up-left, up-left steeply,
 * up; flipped across to point right, the last flipped down to point down */
static uint16_t arrow_sprite(int32_t vx, int32_t vy) {
  int32_t ax = vx < 0 ? -vx : vx, up = -vy;
  int t;
  bool down = false;
  if (up * 1000 >= ax * 3732) t = 5;           /* (tan 75, 45, 15 degrees) */
  else if (up >= ax) t = 4;
  else if (up * 1000 >= ax * 268) t = 3;
  else if (-up * 1000 < ax * 268) t = 2;
  else if (-up < ax) t = 1;
  else if (-up * 1000 < ax * 3732) t = 0;
  else { t = 5; down = true; }
  return (uint16_t)((0x28E0 + t) | (vx > 0 ? 0x4000 : 0) | (down ? 0x8000 : 0));
}

static void shot_draw(HeroGame *g, const HeroShot *sh, HeroDraw *d) {
  memset(d, 0, sizeof *d);
  if (sh->kind == HERO_SHOT_KEG) {     /* the keg, its fuse sparking (faster near the end) */
    d->x = (sh->x >> 8) - 8;
    d->y = (sh->y >> 8) - 13;
    d->page = HERO_KING;
    d->list = &g->as->keg;
    d->facing_right = sh->vx > 0;
    d->frame = (uint16_t)((sh->life / (sh->life < 30 ? 2 : 6)) % (g->as->keg.frames ? g->as->keg.frames : 1));
    d->obj_attr = 0x2600;
    return;
  }
  if (sh->kind == HERO_SHOT_FIREBALL) {   /* (flickering: flipped every 3 steps) */
    d->x = (sh->x >> 8) - 4;
    d->y = (sh->y >> 8) - 4;
    d->page = HERO_KING;
    d->single = true;
    d->sprite = (uint16_t)(FIREBALL_SPRITE | (sh->vx > 0 ? 0x4000 : 0) | ((sh->life / 3) & 1 ? 0x8000 : 0));
    return;
  }
  if (sh->kind == HERO_SHOT_FIRE) {    /* an ember falling */
    d->x = (sh->x >> 8) - 4;
    d->y = (sh->y >> 8) - 4;
    d->page = HERO_KING; d->list = &g->as->ember; d->obj_attr = 0x2600;
    d->frame = (uint16_t)(sh->life / 4 % (g->as->ember.frames ? g->as->ember.frames : 1));
    return;
  }
  if (sh->kind == HERO_SHOT_BOLT || sh->kind == HERO_SHOT_CLOUD) return;   /* (shots_extra) */
  d->x = (sh->x >> 8) - 4;
  d->y = (sh->y >> 8) - 4;
  d->page = HERO_ROLE_ARCHER;
  d->team = sh->team;
  d->single = true;
  d->sprite = arrow_sprite(sh->vx, sh->vy);
}

/* lightning about to strike: sparkles on the ground; the ember cloud: dark
 * puffs, rolling. Returns the draws used. */
static int shot_extra(HeroGame *g, const HeroShot *sh, HeroDraw *d) {
  int x = sh->x >> 8, y = sh->y >> 8;
  if (sh->kind == HERO_SHOT_BOLT && g->as->sparkle.frames) {
    for (int k = 0; k < 2; k++) {
      memset(&d[k], 0, sizeof d[k]);
      d[k].x = x - 8 + (k ? 4 : -4); d[k].y = y - 16 - (k ? 0 : 5);
      d[k].page = HERO_KING; d[k].list = &g->as->sparkle; d[k].obj_attr = 0x2600;
      d[k].frame = (uint16_t)((sh->life / 4 + k) % g->as->sparkle.frames);
      d[k].facing_right = (uint8_t)k;
    }
    return 2;
  }
  if (sh->kind == HERO_SHOT_CLOUD && g->as->puff.frames) {
    int n = g->as->puff.frames;
    for (int k = 0; k < 3; k++) {
      int t = (sh->life + k * 7) / 6;
      memset(&d[k], 0, sizeof d[k]);
      d[k].x = x - 4 + (k - 1) * 12 + (t % 2); d[k].y = y - 8 + (k == 1 ? -4 : 0);
      d[k].page = HERO_KING; d[k].list = &g->as->puff; d[k].obj_attr = 0x2400;
      d[k].frame = (uint16_t)(n - 1 - (t % 2));   /* (the big puffs, swelling) */
      d[k].facing_right = (uint8_t)(k & 1);
      d[k].scale_x = d[k].scale_y = 512;
      d[k].tint = 0x382028; d[k].tint_k = 110;
    }
    return 3;
  }
  return 0;
}

/* ---- overlays: drawn over the view ---- */

static void put_px(uint32_t *fb, int w, int h, int stride, int x, int y, uint32_t c) {
  if (x >= 0 && y >= 0 && x < w && y < h) fb[y * stride + x] = c;
}

static void fill_rect(uint32_t *fb, int w, int h, int stride, int x, int y, int rw, int rh, uint32_t c) {
  for (int yy = y < 0 ? 0 : y; yy < y + rh && yy < h; yy++)
    for (int xx = x < 0 ? 0 : x; xx < x + rw && xx < w; xx++) fb[yy * stride + xx] = c;
}

/* a bar: a dark frame, the share `v / max` filled */
static void bar(uint32_t *fb, int w, int h, int stride, int x, int y, int bw, int bh, int v, int max, uint32_t c, bool from_right) {
  fill_rect(fb, w, h, stride, x - 1, y - 1, bw + 2, bh + 2, 0x101010);
  fill_rect(fb, w, h, stride, x, y, bw, bh, 0x403838);
  int f = max > 0 ? (v > 0 ? v : 0) * bw / max : 0;
  if (v > 0 && f == 0) f = 1;
  fill_rect(fb, w, h, stride, from_right ? x + bw - f : x, y, f, bh, c);
  if (bh > 2) fill_rect(fb, w, h, stride, from_right ? x + bw - f : x, y, f, 1, (c & 0xFEFEFE) / 2 + 0x7F7F7F);   /* a highlight */
}

/* the slash's arc: a sweep across 90 degrees around the aim, from above to
 * below the aim, while the swing lands */
static void slash_arc(uint32_t *fb, int w, int h, int stride, const HeroActor *a, int camx, int camy) {
  int t = a->action_time - (SLASH_HIT - 3);
  if (a->action != HERO_ACT_SLASH || t < 0 || t > 7) return;
  double base = atan2(a->aim_y, a->aim_x), side = a->aim_x < 0 ? -1.0 : 1.0;
  double from = -0.785, to = -0.785 + 1.571 * (t + 1) / 5.0;
  if (to > 0.785) to = 0.785;
  double tail = to - 1.2 + 0.15 * t;
  if (tail < from) tail = from;
  int cx = hero_mid_x(a) - camx, cy = hero_mid_y(a) - camy;
  static const uint32_t ring[5] = { 0x8C7A40, 0xF8E8A0, 0xFFFFFF, 0xF8E8A0, 0x8C7A40 };
  for (double u = tail; u <= to; u += 0.03) {
    double ang = base + side * u;
    for (int r = 0; r < 5; r++) {
      double rad = 17 + r;
      put_px(fb, w, h, stride, cx + (int)lround(cos(ang) * rad), cy + (int)lround(sin(ang) * rad), ring[r]);
    }
  }
}

/* lightning: a jagged white line with a blue glow from above the view to
 * the ground, flickering, fading in its second half */
static void bolt_lines(HeroGame *g, uint32_t *fb, int w, int h, int stride, int camx, int camy) {
  for (int k = 0; k < BOLTS; k++) {
    if (!g->bolt[k].on) continue;
    int t = g->bolt[k].t, fade = t < BOLT_STEPS / 2 ? 256 : 256 - (t - BOLT_STEPS / 2) * 256 / (BOLT_STEPS / 2 + 1);
    if ((t & 3) == 2) fade /= 2;                       /* (a flicker) */
    uint32_t seed = (uint32_t)(g->bolt[k].x * 31 + (t / 3) * 977 + k * 7);
    int x = g->bolt[k].x - camx, y = g->bolt[k].y - camy;
    while (y > -16) {
      seed = seed * 1103515245u + 12345u;
      int nx = g->bolt[k].x - camx + (int)((seed >> 16) % 13) - 6, ny = y - 10 - (int)((seed >> 24) % 6);
      int steps = abs(ny - y);
      for (int i = 0; i <= steps; i++) {
        int px = x + (nx - x) * i / (steps ? steps : 1), py = y - i;
        if (py < 0 || py >= h) continue;
        for (int dx = -3; dx <= 3; dx++) {
          int qx = px + dx;
          if (qx < 0 || qx >= w) continue;
          int a = (abs(dx) <= 0 ? 256 : abs(dx) == 1 ? 200 : abs(dx) == 2 ? 110 : 50) * fade / 256;
          uint32_t c = abs(dx) <= 0 ? 0xFFFFFF : abs(dx) == 1 ? 0xE0F0FF : 0x80B0FF, o = fb[py * stride + qx];
          fb[py * stride + qx] = ((((c >> 16 & 255) * a + (o >> 16 & 255) * (256 - a)) >> 8) << 16) |
                                 ((((c >> 8 & 255) * a + (o >> 8 & 255) * (256 - a)) >> 8) << 8) | (((c & 255) * a + (o & 255) * (256 - a)) >> 8);
        }
      }
      x = nx; y = ny;
    }
  }
}

static void health_bars(HeroGame *g, uint32_t *fb, int w, int h, int stride, int camx, int camy) {
  const HeroSim *s = &g->sim;
  int mine = s->actor[0].team;
  for (int i = 0; i < HERO_ACTORS; i++) {
    const HeroActor *a = &s->actor[i];
    if (a->kind == HERO_ACTOR_NONE || a->dead || a->health >= a->max_health) continue;
    int bw = a->kind == HERO_ACTOR_KING ? 20 : 12;
    bar(fb, w, h, stride, hero_mid_x(a) - bw / 2 - camx, (a->y >> 8) - 8 - camy, bw, 2, a->health, a->max_health,
        a->team == mine ? 0x48D048 : 0xE04848, false);
  }
}

static const char *const ROLE_NAMES[HERO_ROLES] = {
  "Barrel man", "Builder", "Knight", "Archer", "Shield man", "White mage", "Dark mage",
};
static const char *const SECONDARY_NAMES[HERO_ROLES] = { "Keg", "Hammer", "Lunge", "Volley", "Bash", "Heal", "Fire" };   /* (the mages: their primary, which waits too) */
static const char *const POWER_NAMES[2][HERO_POWERS] = { { "Blink", "Ward", "Rally" }, { "Lightning", "Embers", "Hex" } };
static bool mage_role(int role) { return role == HERO_ROLE_WHITE || role == HERO_ROLE_DARK; }

/* where the local mage's spell goes: a small ring (while casting, where it's going) */
static void spell_marker(HeroGame *g, uint32_t *fb, int w, int h, int stride, int camx, int camy) {
  const HeroSim *s = &g->sim;
  const HeroActor *me = &s->actor[0];
  if (me->kind != HERO_ACTOR_HERO || me->dead || me->wheel || s->winner || !mage_role(me->role)) return;
  int x, y;
  if (me->action == HERO_ACT_CAST) { x = me->cast_x; y = me->cast_y; }
  else hero_spell_target(me, &x, &y);
  x -= camx; y -= camy;
  uint32_t c = me->role == HERO_ROLE_WHITE ? 0xA0D8FF : 0xFFA040;
  for (int k = 0; k < 24; k++) {
    double an = k * 6.2832 / 24 + s->step * 0.05;
    if (k % 6 < 4) put_px(fb, w, h, stride, x + (int)lround(cos(an) * 5), y + (int)lround(sin(an) * 5), c);
  }
  put_px(fb, w, h, stride, x, y, 0xFFFFFF);
}

/* the local builder's piece (the barrel man's barrel) where it would go:
 * its tiles faint, green where it can go, red where it can't; while
 * building, the piece coming together */
static void ghost(HeroGame *g, uint32_t *fb, int w, int h, int stride, int camx, int camy) {
  const HeroSim *s = &g->sim;
  const HeroActor *me = &s->actor[0];
  if (me->kind != HERO_ACTOR_HERO || me->dead || me->wheel || s->winner) return;
  int kind, col, row, alpha = 150;
  bool ok;
  if (me->role == HERO_ROLE_BUILDER && me->action == HERO_ACT_BUILD) {
    kind = me->piece; col = me->build_col; row = me->build_row; ok = true;
    alpha = 60 + 196 * me->action_time / HERO_BUILD_STEPS;
  } else if (me->role == HERO_ROLE_BUILDER && !me->action) {
    kind = me->piece;
    ok = hero_piece_target(s, &g->as->world, me, kind, &col, &row);
  } else if (me->role == HERO_ROLE_BARREL && !me->action && me->barrels) {
    kind = HERO_PIECE_BARREL;
    ok = hero_piece_target(s, &g->as->world, me, kind, &col, &row);
  } else return;
  int pw, ph;
  hero_piece_size(kind, &pw, &ph);
  for (int r = 0; r < ph; r++)
    for (int c = 0; c < pw; c++)
      hero_gfx_draw_tile(g->as->gfx, fb, w, h, stride, (col + c) * 8 - camx, (row + r) * 8 - camy,
                         hero_piece_tile(&g->as->world, kind, col + c, row + r, r * pw + c), alpha,
                         me->action ? 0 : ok ? 0x60F060 : 0xF04040);
}

/* the role wheel round the local hero: the seven roles' figures in a ring
 * (from the top, clockwise: the simulation's order), the one picked in a
 * gold ring, how many of his team have each under it, its name above */
static const int16_t WHEEL_DIR[HERO_ROLES][2] = {
  { 0, -256 }, { 200, -160 }, { 250, 57 }, { 111, 231 }, { -111, 231 }, { -250, 57 }, { -200, -160 },
};
static void role_wheel(HeroGame *g, uint32_t *fb, int w, int h, int stride, int camx, int camy) {
  const HeroSim *s = &g->sim;
  const HeroActor *me = &s->actor[0];
  if (!me->wheel) return;
  const HeroGfx *gfx = g->as->gfx;
  enum { R = 40 };
  int cx = hero_mid_x(me) - camx, cy = hero_mid_y(me) - camy;
  if (cx < R + 12) cx = R + 12;                      /* (all of it on screen) */
  if (cx > w - R - 12) cx = w - R - 12;
  if (cy < R + 24) cy = R + 24;
  if (cy > h - R - 20) cy = h - R - 20;
  hero_shade_rect(fb, w, h, stride, cx - R - 14, cy - R - 24, 2 * R + 28, 2 * R + 44, 120);
  int count[HERO_ROLES] = { 0 };
  for (int i = 0; i < HERO_PLAYERS; i++)
    if (s->actor[i].kind == HERO_ACTOR_HERO && s->actor[i].team == me->team) count[s->actor[i].dead ? s->actor[i].next_role : s->actor[i].role]++;
  HeroDraw *d = &g->draws[0];
  int n = 0;
  for (int r = 0; r < HERO_ROLES; r++) {
    int x = cx + WHEEL_DIR[r][0] * R / 256, y = cy + WHEEL_DIR[r][1] * R / 256;
    if (r == me->wheel_sel) {
      for (int k = 0; k < 64; k++) {                 /* a gold ring */
        double an = k * 6.2832 / 64;
        for (int rr = 11; rr <= 12; rr++) put_px(fb, w, h, stride, x + (int)lround(cos(an) * rr), y + (int)lround(sin(an) * rr), 0xF8D040);
      }
    }
    memset(&d[n], 0, sizeof d[n]);
    d[n].x = x - 8 + camx; d[n].y = y - 9 + camy;
    d[n].page = (uint8_t)r; d[n].team = me->team; d[n].facing_right = 1;
    d[n].obj_attr = 0x2600; d[n].anim = HERO_ANIM_WALK;
    n++;
    char c[4];
    snprintf(c, sizeof c, "%d", count[r]);
    hero_text_draw(gfx, fb, w, h, stride, x - hero_text_width(gfx, c, 1) / 2, y + 9, c, 1, count[r] ? HERO_TEXT_NORMAL : HERO_TEXT_DIM);
  }
  hero_gfx_render_sprites(g->as->gfx, fb, w, h, stride, camx, camy, d, n);
  const char *name = ROLE_NAMES[me->wheel_sel % HERO_ROLES];
  hero_text_draw(gfx, fb, w, h, stride, cx - hero_text_width(gfx, name, 1) / 2, cy - R - 20, name, 1, HERO_TEXT_GOLD);
}

static void text_center(const HeroGfx *gfx, uint32_t *fb, int w, int h, int stride, int y, const char *t, int sc, HeroTextStyle st) {
  hero_text_draw(gfx, fb, w, h, stride, (w - hero_text_width(gfx, t, sc)) / 2, y, t, sc, st);
}

/* the HUD: both kings' health at the top (the left tent's blue, the right
 * one's red), the local hero's at the bottom, the respawn countdown, the
 * match's end */
static void hud(HeroGame *g, uint32_t *fb, int w, int h, int stride) {
  const HeroSim *s = &g->sim;
  const HeroGfx *gfx = g->as->gfx;
  int sc = w >= 640 && h >= 448 ? 2 : 1;
  int bw = clampi(w / 4, 48 * sc, 120 * sc), bh = 4 * sc, pad = 8 * sc;
  if (bw > w / 3) bw = w / 3;
  static const uint32_t TEAM_COL[2] = { 0x4878F0, 0xE04040 };
  static const char *const KING[2] = { "Blue king", "Red king" };
  for (int t = 0; t < 2; t++) {
    const HeroActor *k = &s->actor[HERO_PLAYERS + t];
    int x = t == 0 ? pad : w - pad - bw;
    HeroTextStyle st = t == s->actor[0].team ? HERO_TEXT_GOLD : HERO_TEXT_NORMAL;
    int tw = hero_text_width(gfx, KING[t], sc);
    hero_text_draw(gfx, fb, w, h, stride, t == 0 ? x : x + bw - tw, 4 * sc, KING[t], sc, st);
    bar(fb, w, h, stride, x, 14 * sc, bw, bh, k->health, k->max_health, TEAM_COL[t], t == 1);
  }
  const HeroActor *me = &s->actor[0];
  if (me->kind == HERO_ACTOR_HERO) {
    hero_text_draw(gfx, fb, w, h, stride, pad, h - 22 * sc, ROLE_NAMES[me->role % HERO_ROLES], sc, HERO_TEXT_NORMAL);
    bar(fb, w, h, stride, pad, h - 11 * sc, 64 * sc, bh, me->health, me->max_health, 0x48D048, false);
    const char *sec = SECONDARY_NAMES[me->role % HERO_ROLES];
    if (*sec) {                        /* the secondary action, filling up while it can't be used */
      enum { COOL_MAX = 180 };
      int x = pad + 72 * sc, nw = pad + hero_text_width(gfx, ROLE_NAMES[me->role % HERO_ROLES], sc) + 8 * sc;
      if (x < nw) x = nw;
      hero_text_draw(gfx, fb, w, h, stride, x, h - 22 * sc, sec, sc, me->cool2 ? HERO_TEXT_DIM : HERO_TEXT_NORMAL);
      bar(fb, w, h, stride, x, h - 11 * sc, 40 * sc, 2 * sc, me->cool2 ? COOL_MAX - (me->cool2 > COOL_MAX ? COOL_MAX : me->cool2) : COOL_MAX, COOL_MAX,
          me->cool2 ? 0x807050 : 0xF8D040, false);
    }
    if (mage_role(me->role)) {          /* the power chosen, its wait, and the three (1 2 3: the keys) */
      int x = pad + 72 * sc, nw = pad + hero_text_width(gfx, ROLE_NAMES[me->role % HERO_ROLES], sc) + 8 * sc;
      if (x < nw) x = nw;
      int sw = hero_text_width(gfx, SECONDARY_NAMES[me->role % HERO_ROLES], sc);
      x += (sw > 40 * sc ? sw : 40 * sc) + 8 * sc;   /* (after the primary's bar) */
      int p = me->power % HERO_POWERS, max = hero_power_cool(me->role, p);
      const char *t = POWER_NAMES[me->role == HERO_ROLE_DARK][p];
      int tw = hero_text_width(gfx, t, sc);
      hero_text_draw(gfx, fb, w, h, stride, x, h - 22 * sc, t, sc, me->pcool[p] ? HERO_TEXT_DIM : HERO_TEXT_GOLD);
      bar(fb, w, h, stride, x, h - 11 * sc, tw > 40 * sc ? tw : 40 * sc, 2 * sc, max - me->pcool[p], max, me->pcool[p] ? 0x807050 : 0xF8D040, false);
      x += (tw > 40 * sc ? tw : 40 * sc) + 8 * sc;
      for (int k = 0; k < HERO_POWERS; k++) {
        char d[2] = { (char)('1' + k), 0 };
        hero_text_draw(gfx, fb, w, h, stride, x, h - 22 * sc, d, sc, me->pcool[k] ? HERO_TEXT_DIM : k == p ? HERO_TEXT_GOLD : HERO_TEXT_NORMAL);
        x += hero_text_width(gfx, d, sc) + 3 * sc;
      }
    }
    if (me->role == HERO_ROLE_BUILDER || me->role == HERO_ROLE_BARREL) {   /* his piece and how many / his barrels */
      char t[32];
      if (me->role == HERO_ROLE_BUILDER) {
        int up = 0;
        for (int i = 0; i < HERO_PIECES; i++) up += s->piece[i].kind && s->piece[i].kind - 1 != HERO_PIECE_BARREL && s->piece[i].owner == 0;
        snprintf(t, sizeof t, "%s %d of %d", me->piece == HERO_PIECE_LADDER ? "Ladder" : "Wall", up, HERO_BUILD_MAX);
      } else snprintf(t, sizeof t, "Barrels %d of %d", me->barrels, HERO_BARRELS);   /* (the font has no slash) */
      int x = pad + 72 * sc, nw = pad + hero_text_width(gfx, ROLE_NAMES[me->role % HERO_ROLES], sc) + 8 * sc;
      if (x < nw) x = nw;                  /* (after the secondary's label, as placed above) */
      x += hero_text_width(gfx, SECONDARY_NAMES[me->role % HERO_ROLES], sc) + 10 * sc;
      hero_text_draw(gfx, fb, w, h, stride, x, h - 22 * sc, t, sc, HERO_TEXT_NORMAL);
    }
    bool at_tent = !me->dead && hero_mid_x(me) >= s->tent_x[me->team] - HERO_TENT_REACH && hero_mid_x(me) <= s->tent_x[me->team] + HERO_TENT_REACH;
    if (!me->wheel && !s->winner && (at_tent || me->dead)) {
      const char *t = me->dead ? "Press E to choose your next role" : "Press E to change role";
      text_center(gfx, fb, w, h, stride, me->dead ? h / 3 + 18 * sc : h - 36 * sc, t, sc, HERO_TEXT_DIM);
    }
  }
  char line[48];
  if (s->winner) {
    bool won = s->winner - 1 == me->team;
    hero_shade_rect(fb, w, h, stride, 0, h / 3 - 10 * sc, w, 44 * sc, 110);
    text_center(gfx, fb, w, h, stride, h / 3 - 4 * sc, won ? "Victory!" : "Defeat", 2 * sc, HERO_TEXT_GOLD);
    snprintf(line, sizeof line, "The %s king is dead", s->winner == 1 ? "red" : "blue");
    text_center(gfx, fb, w, h, stride, h / 3 + 16 * sc, line, sc, HERO_TEXT_NORMAL);
    if (s->over_steps > HERO_STEP_RATE) text_center(gfx, fb, w, h, stride, h / 3 + 40 * sc, "Esc to go back", sc, HERO_TEXT_DIM);
  } else if (me->dead) {
    int left = (HERO_RESPAWN_STEPS - me->dead_time + HERO_STEP_RATE - 1) / HERO_STEP_RATE;
    snprintf(line, sizeof line, "Back in %d", left < 1 ? 1 : left);
    hero_shade_rect(fb, w, h, stride, 0, h / 3 - 6 * sc, w, 20 * sc, 140);
    text_center(gfx, fb, w, h, stride, h / 3, line, sc, HERO_TEXT_GOLD);
  }
}

void hero_game_render_at(HeroGame *g, uint32_t *fb, int w, int h, int stride, int cx, int cy) {
  const HeroSim *s = &g->sim;
  int mapw = HERO_MAP_W * 8, maph = HERO_MAP_H * 8;
  if (g->shake) { cx += (g->shake & 2) ? 2 : -2; cy += (g->shake & 4) ? 1 : -1; }   /* (a burst) */
  int camx = cx - w / 2, camy = cy - h * 5 / 8;
  camx = w >= mapw ? (mapw - w) / 2 : clampi(camx, 0, mapw - w);
  camy = h >= maph ? maph - h : clampi(camy, 0, maph - h);
  g->view_x = camx; g->view_y = camy;
  int n = 0;
  for (int i = 0; i < HERO_ACTORS; i++) n += trail_draw(g, i, &g->draws[n]);   /* (the trails behind everything) */
  for (int k = 0; k < PUFFS; k++)
    if (g->puff[k].on && g->as->puff.frames) n += puff_draw(g, &g->puff[k], &g->draws[n]);
  for (int f = 0; f < HERO_FIRES; f++)          /* tiles on fire: the fire sprite, flickering */
    if (s->fire[f].on) {
      HeroDraw *d = &g->draws[n++];
      memset(d, 0, sizeof *d);
      d->x = s->fire[f].col * 8; d->y = s->fire[f].row * 8 - 2 - (int)((s->fire[f].time / 6 + f) % 3);
      d->page = HERO_KING; d->single = true;
      d->sprite = (uint16_t)(FIREBALL_SPRITE | (((s->fire[f].time + f * 3) / 4) & 1 ? 0x4000 : 0));
      d->alpha = (uint8_t)(s->fire[f].time < 16 ? 80 + s->fire[f].time * 8 : 210);
    }
  for (int i = 0; i < HERO_SHOTS; i++)           /* (arrows behind the characters) */
    if (s->shot[i].kind) {
      if (s->shot[i].kind == HERO_SHOT_BOLT || s->shot[i].kind == HERO_SHOT_CLOUD) n += shot_extra(g, &s->shot[i], &g->draws[n]);
      else shot_draw(g, &s->shot[i], &g->draws[n++]);
    }
  for (int k = 0; k < SPARKS; k++)
    if (g->spark[k].on && g->as->sparkle.frames && g->spark[k].t >= 6) {
      HeroDraw *d = &g->draws[n++];
      memset(d, 0, sizeof *d);
      d->x = g->spark[k].x; d->y = g->spark[k].y - (g->spark[k].t - 6) / 3;
      d->page = HERO_KING; d->list = &g->as->sparkle; d->obj_attr = 0x2600;
      d->frame = (uint16_t)((g->spark[k].t - 6) / SPARK_FRAME_STEPS % g->as->sparkle.frames);
    }
  for (int k = 0; k < EMBERS; k++)
    if (g->ember[k].on && g->as->ember.frames) {
      HeroDraw *d = &g->draws[n++];
      memset(d, 0, sizeof *d);
      d->x = (g->ember[k].x >> 8) - 4; d->y = (g->ember[k].y >> 8) - 4;
      d->page = HERO_KING; d->list = &g->as->ember; d->obj_attr = 0x2600;
      d->frame = (uint16_t)(g->ember[k].t / 8 % g->as->ember.frames);
    }
  for (int i = HERO_ACTORS - 1; i >= 1; i--)   /* (the dead behind, the local player last: in front) */
    if (s->actor[i].kind != HERO_ACTOR_NONE && s->actor[i].dead) actor_draw(g, &s->actor[i], &g->draws[n++]);
  for (int i = HERO_ACTORS - 1; i >= 1; i--)
    if (s->actor[i].kind != HERO_ACTOR_NONE && !s->actor[i].dead) actor_draw(g, &s->actor[i], &g->draws[n++]);
  if (s->actor[0].kind != HERO_ACTOR_NONE) actor_draw(g, &s->actor[0], &g->draws[n++]);
  hero_gfx_render(g->as->gfx, fb, w, h, stride, camx, camy, &s->map[0][0], g->draws, n);
  ghost(g, fb, w, h, stride, camx, camy);
  for (int i = 0; i < HERO_ACTORS; i++) slash_arc(fb, w, h, stride, &s->actor[i], camx, camy);
  bolt_lines(g, fb, w, h, stride, camx, camy);
  spell_marker(g, fb, w, h, stride, camx, camy);
  health_bars(g, fb, w, h, stride, camx, camy);
  role_wheel(g, fb, w, h, stride, camx, camy);
}

void hero_game_render(HeroGame *g, uint32_t *fb, int w, int h, int stride) {
  if (!g->cam_valid) camera_step(g);
  hero_game_render_at(g, fb, w, h, stride, g->cam_x >> 8, g->cam_y >> 8);
  hud(g, fb, w, h, stride);
}
