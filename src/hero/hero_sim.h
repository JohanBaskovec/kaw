/*
 * Hero mode's simulation (docs/MODES.md, "The engine"): the whole state of a
 * match as plain data (no pointers), so that a copy is a snapshot (rollback,
 * later) and its bytes hash the same everywhere. Fixed point: positions and
 * speeds in 1/256 pixel. 60 steps a second.
 *
 * Positions follow the original's convention so that its part lists line
 * up: an actor's x, y is its 16 x 16 body's top-left; its feet are at y + 16.
 */
#ifndef HERO_SIM_H
#define HERO_SIM_H

#include "hero.h"

enum {
  HERO_MAP_W = 256, HERO_MAP_H = 64,   /* tiles of 8 px: 2048 x 512 px, as the original's maps */
  HERO_ACTORS = HERO_PLAYERS + 2,      /* the heroes, then the two kings */
  HERO_FIX = 256,                      /* 1 px */
  HERO_ROLES = 7,                      /* the original's classes 0-6 (hero_gfx.h) */
  HERO_ROLE_KNIGHT = 2,
  HERO_TENT_PAL = 6,                   /* the tent's cone: background palette 6 ... */
  HERO_TENT_RED_PAL = 5,               /* ... the right team's, 5 (level 2's map never uses it: hero_gfx_bg_team_palette) */
};

typedef enum { HERO_ACTOR_NONE, HERO_ACTOR_HERO, HERO_ACTOR_KING } HeroActorKind;
typedef enum {
  HERO_ACT_NONE,
  HERO_ACT_SLASH,                      /* the knight's (and the kings') swing */
  HERO_ACT_DRAW,                       /* the archer drawing his bow (held) */
  HERO_ACT_LUNGE,                      /* the knight's dash along the aim, ending in a stab */
  HERO_ACT_SHIELD,                     /* the shield man kneeling behind his shield (held) */
  HERO_ACT_BASH,                       /* the shield man's push forward */
} HeroAction;

typedef struct {
  uint8_t kind, team, role, facing_right;
  uint8_t on_ground, human, climbing, jumping;   /* jumping: rising from a jump (letting go cuts it short) */
  uint8_t coyote, jump_buf, drop_timer, pad;   /* steps left: a late jump off an edge, an early press, a drop through a plank */
  uint16_t held, anim_time, anim_frame, pad2;  /* held: last step's buttons */
  int32_t x, y, vx, vy;                /* 1/256 px */
  int16_t health, drop_row;            /* drop_row: the plank row being dropped through */
  /* combat */
  int16_t max_health;
  int16_t aim_x, aim_y;                /* the aim, a direction 256 long (the facing side without one) */
  uint8_t action, action_time;         /* HeroAction and steps into it */
  uint8_t cool, hurt;                  /* steps left: before the next action, thrown back (no control) */
  uint8_t dead, cool2;                 /* cool2: steps before the secondary action again */
  uint16_t dead_time;                  /* steps since dying (respawn at HERO_RESPAWN_STEPS) */
  uint16_t calm;                       /* steps since last hit (the kings heal) */
  uint32_t hit_mask;                   /* the actors this action has hit already */
  /* the role wheel (at his tent, or while dead) */
  uint8_t wheel, wheel_sel;            /* open; the role under the aim */
  uint8_t next_role, pad4;             /* the role he comes back as */
} HeroActor;

/* arrows in flight or stuck in a wall */
typedef struct {
  uint8_t kind, team, stuck, pad;      /* kind: HERO_SHOT_* (0: free) */
  int16_t damage;
  uint16_t life;                       /* steps left (stuck in a wall: then gone) */
  int32_t x, y, vx, vy;                /* the tip, 1/256 px */
} HeroShot;

/* what happened in a step that the view plays: sounds, at a map point */
typedef struct {
  uint8_t sound, pad;
  int16_t x, y;
} HeroEvent;

enum {
  HERO_EVENTS = 8,
  HERO_SHOTS = 48,
  HERO_SHOT_NONE = 0, HERO_SHOT_ARROW = 1,
  HERO_SOUND_CLASH = 0x04,             /* two units fight (0E:C93A) */
  HERO_SOUND_DEATH = 0x86,             /* a unit dies (0E:9DF6) */
  HERO_SOUND_ARROW = 0x98,             /* an archer shoots (0E:8E43) */
  HERO_RESPAWN_STEPS = 5 * HERO_STEP_RATE,
  HERO_ROLE_ARCHER = 3,
  HERO_ROLE_SHIELD = 4,
  HERO_SHIELD_UP = 4,                  /* steps of raising before the shield blocks */
  HERO_SLASH_STEPS = 18, HERO_SLASH_HIT = 6,   /* (the view draws the swing by them) */
  HERO_DRAW_FULL = 40,                 /* steps of drawing for a full shot */
  HERO_TENT_REACH = 40,                /* px from his tent's middle: the role wheel opens */
};

typedef struct {
  uint32_t step, rng;
  int32_t tent_x[2];                   /* the tents' middles, px */
  int32_t ground_y;                    /* the flat ground's top, px */
  uint8_t winner;                      /* 0 while the match is on, else the winning team + 1 */
  uint8_t events, pad[2];
  uint32_t over_steps;                 /* steps since a king died */
  HeroEvent event[HERO_EVENTS];        /* this step's (cleared each step) */
  HeroActor actor[HERO_ACTORS];
  HeroShot shot[HERO_SHOTS];
  uint16_t map[HERO_MAP_H][HERO_MAP_W];   /* tile words, as the original's map at 7E:2000 */
} HeroSim;

/* what the simulation needs from the assets, constant during a match */
typedef struct {
  const uint16_t *attr;                /* tile attribute per tile number (the original's 7E:E100) */
  const uint16_t *slope[2];            /* the slopes' height profiles, 8 x 8 words (7E:F100; flipped tiles 7E:F180) */
} HeroWorld;

/* the map's features, for tests and the AI later: tile rows of the ground
 * (high, in the valley) and of the planks */
enum {
  HERO_GROUND_ROW = 44, HERO_VALLEY_ROW = 47, HERO_WALK_ROW = 38, HERO_PLANK_ROW = 41,
};

/* the middle of an actor's body (px), what aim and hits are measured from */
static inline int hero_mid_x(const HeroActor *a) { return (a->x >> 8) + 8; }
static inline int hero_mid_y(const HeroActor *a) { return (a->y >> 8) + 6; }

/* a new match: `map` filled already (hero_map_build) */
void hero_sim_start(HeroSim *s, const HeroWorld *w, const HeroSettings *set);
void hero_sim_step(HeroSim *s, const HeroWorld *w, const HeroInput *in, int n);
uint64_t hero_sim_hash(const HeroSim *s);

/* the flat map, from the base level's tiles (columns that repeat, and its
 * tent, mirrored for the left team); returns false if the level doesn't
 * have them where level 2 does */
bool hero_map_build(HeroSim *s, const uint16_t *level_map);

#endif
