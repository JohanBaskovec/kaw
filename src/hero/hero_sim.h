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
  HERO_POWERS = 3,                     /* a mage's powers */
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
  HERO_ACT_BUILD,                      /* the builder hammering a piece together (build_col, build_row) */
  HERO_ACT_HAMMER,                     /* the builder knocking something down */
  HERO_ACT_PUT,                        /* the barrel man putting a barrel down or picking one up */
  HERO_ACT_THROW,                      /* the barrel man throwing a lit keg */
  HERO_ACT_CAST,                       /* a mage casting (spell: 0 his primary, 1-3 a power) */
  HERO_ACT_CHARGE,                     /* the knight winding up his lunge (held; let go when loaded: the lunge) */
} HeroAction;

typedef struct {
  uint8_t kind, team, role, facing_right;
  uint8_t on_ground, human, climbing, jumping;   /* jumping: rising from a jump (letting go cuts it short) */
  uint8_t coyote, jump_buf, drop_timer, piece;   /* steps left: a late jump off an edge, an early press, a drop through a plank; the builder's piece (HERO_PIECE_*) */
  uint16_t held, anim_time, anim_frame, aim_len;  /* held: last step's buttons; aim_len: how far the aim reaches, px (0: not given) */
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
  uint8_t next_role, barrels;          /* the role he comes back as; the barrel man's barrels (0-3) */
  int16_t build_col, build_row;        /* what the builder is building: its top-left tile */
  /* the mages */
  uint8_t power, spell;                /* the power chosen (0-2); the spell being cast (0: the primary, 1-3: a power) */
  uint16_t pcool[HERO_POWERS];         /* steps before each power again */
  int16_t cast_x, cast_y;              /* where the spell goes (map px) */
  uint16_t ward, rally, hex;           /* steps left: half damage taken; half as much again dealt; slowed, no actions */
  uint16_t pad_mage;
} HeroActor;

/* a tile on fire (a wooden tile of the map, or a builder's ladder or barrel) */
typedef struct {
  int16_t col, row;
  uint16_t time;                       /* steps it has burnt */
  uint8_t on, pad;
} HeroFire;

/* arrows in flight or stuck in a wall; kegs, fireballs, the mages' bolts, clouds and fire drops */
typedef struct {
  uint8_t kind, team, stuck, pad;      /* kind: HERO_SHOT_* (0: free) */
  int16_t damage;
  uint16_t life;                       /* steps left (stuck in a wall: then gone) */
  int32_t x, y, vx, vy;                /* the tip, 1/256 px */
} HeroShot;

/* what the builder and the barrel man put in the map: tiles over the map's
 * own (kept, to put back when it's knocked down) */
typedef struct {
  uint8_t kind, team, owner, hp;       /* kind: HERO_PIECE_* + 1 (0: free); owner: the actor */
  int16_t col, row;                    /* its top-left tile */
  uint16_t seq, pad;                   /* placed so many pieces into the match (the oldest of a builder's goes first) */
  uint16_t under[6];                   /* the map's tiles it covers, row by row */
} HeroPiece;

/* what happened in a step that the view plays: sounds and effects, at a map point */
typedef struct {
  uint8_t sound, fx;                   /* fx: HERO_FX_* */
  int16_t x, y;
} HeroEvent;

enum {
  HERO_EVENTS = 8,
  HERO_SHOTS = 48,
  HERO_SHOT_NONE = 0, HERO_SHOT_ARROW = 1, HERO_SHOT_KEG = 2,   /* (a keg: life is its fuse) */
  HERO_SHOT_FIREBALL = 3, HERO_SHOT_BOLT = 4, HERO_SHOT_CLOUD = 5, HERO_SHOT_FIRE = 6,   /* (a bolt: life is the wait before it strikes; a cloud's: how long it rains) */
  HERO_FIRES = 64,
  HERO_PIECES = 96,
  HERO_PIECE_WALL = 0, HERO_PIECE_LADDER = 1, HERO_PIECE_BARREL = 2, HERO_PIECE_KINDS = 3,
  HERO_FX_NONE = 0, HERO_FX_BUILT = 1, HERO_FX_BREAK = 2, HERO_FX_BURST = 3,   /* (puffs; puffs and embers) */
  HERO_FX_SPARKLE = 4, HERO_FX_BLINK = 5, HERO_FX_BOLT = 6, HERO_FX_BLAST = 7, HERO_FX_HEX = 8,   /* (sparkles; puffs; the bolt; a fireball's embers; dark puffs) */
  HERO_SOUND_CLASH = 0x04,             /* two units fight (0E:C93A) */
  HERO_SOUND_DEATH = 0x86,             /* a unit dies (0E:9DF6) */
  HERO_SOUND_ARROW = 0x98,             /* an archer shoots (0E:8E43) */
  HERO_SOUND_KNOCK = 0x20,             /* the ram knocking at a door (0E:DB9F): the builder's hammer */
  HERO_SOUND_BREAK = 0x9E,             /* something breaking into pieces (0E:9DE6): a piece knocked down */
  HERO_SOUND_BURST = 0x9C,             /* a keg bursting (0E:8797) */
  HERO_SOUND_FIRE = 0x1C,              /* the dark mage's shot and fire rain (the original's spells 10, 14) */
  HERO_SOUND_BOLT = 0x08,              /* his lightning (spell 16) */
  HERO_RESPAWN_STEPS = 5 * HERO_STEP_RATE,
  HERO_ROLE_ARCHER = 3,
  HERO_ROLE_SHIELD = 4,
  HERO_ROLE_BARREL = 0, HERO_ROLE_BUILDER = 1,
  HERO_BARRELS = 3,                    /* the barrel man carries so many */
  HERO_ROLE_WHITE = 5, HERO_ROLE_DARK = 6,
  HERO_MAGE_REACH = 96,                /* px from his middle a mage's powers reach */
  HERO_CAST_STEPS = 16,
  HERO_BUILD_MAX = 12,                 /* pieces a builder has up at once (more: his oldest crumbles) */
  HERO_BUILD_STEPS = 20,               /* hammering a piece together */
  HERO_BUILD_REACH = 40,               /* px from his middle a builder builds at, at most */
  HERO_PUT_REACH = 20,                 /* the barrel man's */
  HERO_SHIELD_UP = 4,                  /* steps of raising before the shield blocks */
  HERO_SLASH_STEPS = 18, HERO_SLASH_HIT = 6,   /* (the view draws the swing by them) */
  HERO_DRAW_FULL = 40,                 /* steps of drawing for a full shot */
  HERO_CHARGE_STEPS = 30,              /* steps the knight winds up before his lunge is loaded */
  HERO_TENT_REACH = 40,                /* px from his tent's middle: the role wheel opens */
};

typedef struct {
  uint32_t step, rng;
  int32_t tent_x[2];                   /* the tents' middles, px */
  int32_t ground_y;                    /* the flat ground's top, px */
  uint8_t winner;                      /* 0 while the match is on, else the winning team + 1 */
  uint8_t events, ai, pad;             /* ai: the heroes no human drives take inputs too (the AI's: hero_ai.c) */
  uint32_t over_steps;                 /* steps since a king died */
  HeroEvent event[HERO_EVENTS];        /* this step's (cleared each step) */
  HeroActor actor[HERO_ACTORS];
  HeroShot shot[HERO_SHOTS];
  HeroPiece piece[HERO_PIECES];
  uint16_t piece_seq, pad3;
  HeroFire fire[HERO_FIRES];
  uint16_t map[HERO_MAP_H][HERO_MAP_W];   /* tile words, as the original's map at 7E:2000 */
} HeroSim;

/* what the simulation needs from the assets, constant during a match */
typedef struct {
  const uint16_t *attr;                /* tile attribute per tile number (the original's 7E:E100) */
  const uint16_t *slope[2];            /* the slopes' height profiles, 8 x 8 words (7E:F100; flipped tiles 7E:F180) */
  uint16_t ladder[6];                  /* the builders' ladder, 2 x 3 tiles (the level's, DB $07DB) */
  uint16_t barrel;                     /* the builders' barrel tile (the level's, dp $33) */
} HeroWorld;

/* a piece's size in tiles, its tiles (row by row) */
void hero_piece_size(int kind, int *w, int *h);
uint16_t hero_piece_tile(const HeroWorld *w, int kind, int col, int row, int i);

/* where the builder's piece (or the barrel man's barrel) would go for his
 * aim: its top-left tile, and whether it can go there */
bool hero_piece_target(const HeroSim *s, const HeroWorld *w, const HeroActor *a, int kind, int *col, int *row);

/* a piece put straight into the map as actor `owner` builds it (tests'
 * set-ups); false if it doesn't fit there */
bool hero_sim_put_piece(HeroSim *s, const HeroWorld *w, int owner, int kind, int col, int row);
/* whether a piece fits at col, row (its top-left tile; the AI's builder) */
bool hero_piece_fits(const HeroSim *s, const HeroWorld *w, int kind, int col, int row);
/* a hero's role set straight away, full health (tests' set-ups) */
void hero_sim_set_role(HeroSim *s, int actor, int role);

/* a mage's powers: how long each takes to come back (steps); for the HUD */
int hero_power_cool(int role, int power);

/* where a mage's spell would go for his aim (map px) */
void hero_spell_target(const HeroActor *a, int *x, int *y);

/* the map's features, for tests and the AI later: tile rows of the ground
 * (high, in the valley) and of the planks */
enum {
  HERO_GROUND_ROW = 44, HERO_VALLEY_ROW = 47, HERO_WALK_ROW = 38, HERO_PLANK_ROW = 41,
};

/* for the AI's planner (hero_ai.c): the movement code on a body of its
 * own, as a hero is moved (buttons held, those new this step), with no
 * actions; false if the body died there (deadly ground, the map's bottom).
 * The surface (px) of the tile at `row` under pixel column px, -1 if it's
 * not ground; whether a pixel is in a wall; whether the feet would be on
 * deadly ground */
bool hero_sim_probe(const HeroSim *s, const HeroWorld *w, HeroActor *a, uint16_t in, uint16_t press);
int hero_sim_surface(const HeroSim *s, const HeroWorld *w, int px, int row);
bool hero_sim_wall(const HeroSim *s, const HeroWorld *w, int px, int py);
bool hero_sim_deadly(const HeroSim *s, const HeroWorld *w, int px, int feet);
enum { HERO_BODY_H = 20, HERO_RUN = 512 };   /* (the body's height, px; running speed) */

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
