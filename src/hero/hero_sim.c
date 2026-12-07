/*
 * Hero mode's simulation (hero_sim.h). Phase 2 (docs/MODES.md, "Build
 * plan"): the match's set-up (the map, both tents and kings, the teams at
 * their tents) and the first movement: running, gravity, landing, a jump.
 * Phase 3 does movement properly (ladders, slopes, edges, the feel).
 */
#include <string.h>
#include "hero_sim.h"

/* ---- the map ---- */

/* Level 2's tiles (the base level): its flat ground at the right end (row 44
 * down, columns 236-255) repeats every 6 columns from column 240; its tent
 * (background tiles, the flag over the pole in front) is columns 247-251,
 * rows 36-43. */
enum {
  GROUND_ROW = 44, PERIOD_COL = 240, PERIOD = 6,
  TENT_COL = 247, TENT_W = 5, TENT_ROW = 36, TENT_H = 8,
  LEFT_TENT_COL = 4,                   /* the left team's tent: columns 4-8, mirrored */
  TENT_TO_KING = 18,                   /* the king stands 18 px out from the tent's middle (his x; as on level 2) */
};

bool hero_map_build(HeroSim *s, const uint16_t *lm) {
  memset(s->map, 0, sizeof s->map);
  if (!lm[GROUND_ROW * HERO_MAP_W + PERIOD_COL]) return false;
  for (int r = GROUND_ROW; r < HERO_MAP_H; r++)
    for (int c = 0; c < HERO_MAP_W; c++)
      s->map[r][c] = lm[r * HERO_MAP_W + PERIOD_COL + c % PERIOD];
  for (int r = TENT_ROW; r < TENT_ROW + TENT_H; r++)
    for (int k = 0; k < TENT_W; k++) {
      uint16_t t = lm[r * HERO_MAP_W + TENT_COL + k];
      if (!t) continue;
      s->map[r][LEFT_TENT_COL + TENT_W - 1 - k] = (uint16_t)(t ^ 0x4000);   /* mirrored: flip each tile too */
      if (((t >> 10) & 7) == HERO_TENT_PAL) t = (uint16_t)((t & ~0x1C00) | HERO_TENT_RED_PAL << 10);   /* the right team's: red */
      s->map[r][TENT_COL + k] = t;
    }
  s->tent_x[0] = LEFT_TENT_COL * 8 + TENT_W * 4;
  s->tent_x[1] = TENT_COL * 8 + TENT_W * 4;
  s->ground_y = GROUND_ROW * 8;
  return true;
}

/* ---- set-up ---- */

/* the roles the AI's places start with, in order (the local player: the knight) */
static const uint8_t AI_ROLES[HERO_TEAM_MAX] = { 2, 3, 1, 4, 0, 5, 6, 2 };

static uint32_t rnd(HeroSim *s) {
  uint32_t x = s->rng;
  x ^= x << 13; x ^= x >> 17; x ^= x << 5;
  return s->rng = x;
}

void hero_sim_start(HeroSim *s, const HeroWorld *w, const HeroSettings *set) {
  (void)w;
  s->step = 0;
  s->rng = set->seed | 1;
  memset(s->actor, 0, sizeof s->actor);
  int size = set->team_size < 1 ? 1 : set->team_size > HERO_TEAM_MAX ? HERO_TEAM_MAX : set->team_size;
  int mine = set->player_team & 1;
  int32_t foot = (s->ground_y - 16) * HERO_FIX;
  /* players 0-7: the local player's team; 8-15: the other team */
  for (int side = 0; side < 2; side++)
    for (int k = 0; k < size; k++) {
      HeroActor *a = &s->actor[side * HERO_TEAM_MAX + k];
      int team = side == 0 ? mine : !mine;
      int inward = team == 0 ? 1 : -1;  /* toward the middle of the map */
      a->kind = HERO_ACTOR_HERO;
      a->team = (uint8_t)team;
      a->role = side == 0 && k == 0 ? HERO_ROLE_KNIGHT : AI_ROLES[k];
      a->human = side == 0 && k == 0;
      a->facing_right = inward > 0;
      a->x = (s->tent_x[team] - 8 + inward * (24 + k * 14)) * HERO_FIX;
      a->y = foot;
      a->on_ground = 1;
      a->health = 18;
      a->anim_time = (uint16_t)(rnd(s) & 31);   /* (not all in step) */
    }
  for (int team = 0; team < 2; team++) {
    HeroActor *k = &s->actor[HERO_PLAYERS + team];
    k->kind = HERO_ACTOR_KING;
    k->team = (uint8_t)team;
    k->facing_right = team == 0;
    k->x = (team == 1 ? s->tent_x[1] + TENT_TO_KING : s->tent_x[0] - TENT_TO_KING - 16) * HERO_FIX;
    k->y = foot;
    k->on_ground = 1;
    k->health = 40;
  }
}

/* ---- movement ---- */

enum {
  RUN = 384,                           /* 1.5 px a step: 90 px a second (the original walks 17) */
  GRAVITY = 40,                        /* 1/256 px a step, each step */
  JUMP = 1100,                         /* about 4.3 px a step up: some 60 px high */
  FALL_MAX = 6 * HERO_FIX,
  WALK_FRAME_STEPS = 5,                /* the 6-frame walk cycle: 30 steps */
};

static bool ground_at(const HeroSim *s, const HeroWorld *w, int px, int py) {
  if (px < 0 || px >= HERO_MAP_W * 8 || py < 0) return false;
  if (py >= HERO_MAP_H * 8) return true;   /* (the bottom: phase 3 makes it deadly) */
  uint16_t t = s->map[py >> 3][px >> 3];
  return (w->attr[t & 0x3FF] & 0x0105) != 0;
}

static void move_actor(HeroSim *s, const HeroWorld *w, HeroActor *a, uint16_t in) {
  int dir = (in & HERO_IN_RIGHT ? 1 : 0) - (in & HERO_IN_LEFT ? 1 : 0);
  a->vx = dir * RUN;
  if (dir) a->facing_right = dir > 0;
  if ((in & HERO_IN_JUMP) && a->on_ground) { a->vy = -JUMP; a->on_ground = 0; }
  a->x += a->vx;
  int32_t xmax = (HERO_MAP_W * 8 - 16) * HERO_FIX;
  if (a->x < 0) a->x = 0;
  if (a->x > xmax) a->x = xmax;
  int foot_x = (a->x >> 8) + 8;
  if (a->on_ground && !ground_at(s, w, foot_x, (a->y >> 8) + 16)) a->on_ground = 0;   /* walked off */
  if (!a->on_ground) {
    a->vy += GRAVITY;
    if (a->vy > FALL_MAX) a->vy = FALL_MAX;
    int32_t ny = a->y + a->vy;
    if (a->vy >= 0) {
      /* landing: the first ground row the feet reach this step */
      int from = ((a->y >> 8) + 16) >> 3, to = ((ny >> 8) + 16) >> 3;
      for (int r = from; r <= to; r++)
        if (ground_at(s, w, foot_x, r * 8)) {
          ny = (r * 8 - 16) * HERO_FIX;
          a->vy = 0;
          a->on_ground = 1;
          break;
        }
    }
    a->y = ny;
  }
  /* the walk cycle while running on the ground; standing: its first frame */
  if (a->on_ground && dir) {
    if (++a->anim_time >= WALK_FRAME_STEPS) { a->anim_time = 0; a->anim_frame = (uint16_t)((a->anim_frame + 1) % 6); }
  } else if (a->on_ground) {
    a->anim_frame = 0;
  }
}

void hero_sim_step(HeroSim *s, const HeroWorld *w, const HeroInput *in, int n) {
  s->step++;
  for (int i = 0; i < HERO_ACTORS; i++) {
    HeroActor *a = &s->actor[i];
    if (a->kind == HERO_ACTOR_NONE) continue;
    uint16_t b = (i < HERO_PLAYERS && i < n && a->human) ? in[i].buttons : 0;
    move_actor(s, w, a, b);
  }
}

uint64_t hero_sim_hash(const HeroSim *s) {
  const uint8_t *p = (const uint8_t *)s;
  uint64_t h = 0xCBF29CE484222325ull;
  for (size_t i = 0; i < sizeof *s; i++) { h ^= p[i]; h *= 0x100000001B3ull; }
  return h;
}
