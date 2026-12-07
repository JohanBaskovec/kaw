/*
 * Hero mode (docs/MODES.md): the engine's public API, for the front ends and
 * tools. Everything else in src/hero is the engine's own.
 *
 * A game is made from the user's ROM (the base level is loaded once on our
 * core, its graphics and sound machine kept, the rest thrown away), then
 * advances one step at a time (60 a second) from the players' inputs: no
 * threads, no clock of its own (rules 3 and 4). The same inputs always give
 * the same game (hero_game_hash), which online play will rely on.
 */
#ifndef HERO_H
#define HERO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
  HERO_TEAM_MAX = 8,          /* players a team */
  HERO_PLAYERS = 2 * HERO_TEAM_MAX,
  HERO_STEP_RATE = 60,        /* steps a second */
};

/* a player's buttons for one step */
enum {
  HERO_IN_LEFT = 1 << 0,
  HERO_IN_RIGHT = 1 << 1,
  HERO_IN_UP = 1 << 2,
  HERO_IN_DOWN = 1 << 3,
  HERO_IN_JUMP = 1 << 4,
  HERO_IN_ATTACK = 1 << 5,      /* the role's main action, toward the aim */
  HERO_IN_SPECIAL = 1 << 6,     /* the role's second action */
  HERO_IN_AIM = 1 << 7,         /* aim_x / aim_y are set (mouse, touch, right stick) */
};
typedef struct {
  uint16_t buttons;
  int16_t aim_x, aim_y;       /* a direction (any length) from the hero's middle */
} HeroInput;

typedef struct {
  int team_size;              /* 1-8 a team, AI filling the places no human has */
  int player_team;            /* the local player's team: 0 (left tent) or 1 (right tent) */
  int ai_level;               /* 0 easy, 1 normal, 2 hard */
  uint32_t seed;
} HeroSettings;

typedef struct HeroGame HeroGame;

/* `rom`: the user's ROM; NULL and `*why` set if it can't be used */
HeroGame *hero_game_create(const uint8_t *rom, size_t size, const HeroSettings *set, const char **why);
void hero_game_destroy(HeroGame *g);

/* one step; `in[i]` is player i's input (the local player is 0), `n` of them */
void hero_game_step(HeroGame *g, const HeroInput *in, int n);
uint32_t hero_game_steps(const HeroGame *g);
uint64_t hero_game_hash(const HeroGame *g);      /* the simulation's whole state */

/* the view of the local player, w x h game pixels (XRGB8888, `stride`
 * pixels a row); a game pixel is square here, the front end scales it */
void hero_game_render(HeroGame *g, uint32_t *fb, int w, int h, int stride);

/* sound: the front end runs the sound chip on real time (32 kHz samples)
 * and reads what it made (interleaved stereo) */
void hero_game_audio_run(HeroGame *g, int samples);
int hero_game_audio_read(HeroGame *g, int16_t *out, int max_frames);

#endif
