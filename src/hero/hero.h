/*
 * Hero mode (docs/MODES.md): a game of its own on a new engine, made from
 * King Arthur's World's graphics and sounds. The front ends see only this.
 *
 * Everything comes from the user's ROM at run time: the assets are loaded
 * once (our core boots the game headless into its main menu and level 2,
 * copies what the game decoded, and keeps only its sound chip running).
 * Then the game advances one step at a time (60 a second) from the
 * players' inputs: no threads, no clock of its own (rules 3 and 4). The same
 * inputs always give the same match (hero_game_hash), which online play
 * will rely on.
 *
 * Two levels:
 * - HeroApp: the whole game as the front end runs it (its set-up screen,
 *   matches, back to the set-up screen);
 * - HeroAssets + HeroGame: one match, for tools and tests.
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
  HERO_AUDIO_RATE = 32000,    /* sound: stereo, 16-bit */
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
  HERO_IN_WHEEL = 1 << 8,       /* the role wheel (at the tent, or while dead) */
  HERO_IN_DROP = 1 << 9,        /* drop through the plank he stands on (a stick pushed down; the keys: down + jump) */
  HERO_IN_SWITCH = 1 << 10,     /* the builder: the other piece (wall block, ladder); a mage: his next power */
  HERO_IN_POWER1 = 1 << 11,     /* a mage: cast his first power (and choose it) */
  HERO_IN_POWER2 = 1 << 12,
  HERO_IN_POWER3 = 1 << 13,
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
  uint32_t humans;            /* more actors driven by inputs (bit i: actor i; the local player, actor 0, always is): tests, online later */
  bool ai;                    /* AI players drive the others (hero_ai.c); off: they stand (tests) */
} HeroSettings;

/* ---- the game, as a front end runs it ---- */

/* menu keys (held; the app sees the presses) */
enum {
  HERO_MENU_UP = 1 << 0, HERO_MENU_DOWN = 1 << 1, HERO_MENU_LEFT = 1 << 2, HERO_MENU_RIGHT = 1 << 3,
  HERO_MENU_OK = 1 << 4,      /* Enter, Space, a gamepad's A or Start */
  HERO_MENU_BACK = 1 << 5,    /* Esc, a gamepad's B or Back: out of a match, or quit from the set-up screen */
};
typedef struct {
  HeroInput player;           /* the local player in a match */
  uint8_t menu;               /* HERO_MENU_*, held */
  bool pointer_on;            /* the mouse or a finger over the view ... */
  int16_t pointer_x, pointer_y;   /* ... here, in the view's pixels (as last rendered) */
  bool pointer_down;          /* its button held / finger down */
  bool pointer_right;         /* the right button held (a match: the secondary action) */
  int8_t stick_x, stick_y;    /* a twin-stick's right stick (a gamepad's, the touch screen's), -127..127, y down:
                               * its gestures attack (a circle slashes, a pull let go lunges; hero_stick.c) */
} HeroAppInput;

typedef enum { HERO_SCREEN_SETUP, HERO_SCREEN_MATCH } HeroScreen;

typedef struct HeroApp HeroApp;
/* NULL and `*why` set if the ROM can't be used; `can_quit`: the set-up
 * screen offers Quit (desktop; the web page has its own way back) */
HeroApp *hero_app_create(const uint8_t *rom, size_t size, bool can_quit, const char **why);
void hero_app_destroy(HeroApp *a);
void hero_app_step(HeroApp *a, const HeroAppInput *in);   /* 60 a second */
void hero_app_render(HeroApp *a, uint32_t *fb, int w, int h, int stride);   /* w x h game pixels, XRGB8888 */
HeroScreen hero_app_screen(const HeroApp *a);
uint32_t hero_app_match_steps(const HeroApp *a);  /* steps of the match on (tests) */
bool hero_app_quit(const HeroApp *a);              /* Quit was chosen */
/* the local hero in the match on (tests): his aim (a direction 256 long),
 * action (1 slashing, 2 drawing, 3 lunging), health and x (map pixels);
 * false on the set-up screen */
bool hero_app_local(const HeroApp *a, int *aim_x, int *aim_y, int *action, int *health, int *x);
/* actor i's x (map pixels; 0-7 the local player's team, 8-15 the other), -1 out of a match (tests: the AI moves them) */
int hero_app_actor_x(const HeroApp *a, int i);
/* the local hero's role (HERO_ROLE_*), -1 out of a match (a touch screen's buttons follow it) */
int hero_app_local_role(const HeroApp *a);
void hero_app_audio_run(HeroApp *a, int samples);  /* the sound chip on real time (32 kHz samples) */
int hero_app_audio_read(HeroApp *a, int16_t *out, int max_frames);   /* interleaved stereo */

/* ---- one match (tools, tests) ---- */

typedef struct HeroAssets HeroAssets;
HeroAssets *hero_assets_load(const uint8_t *rom, size_t size, const char **why);
void hero_assets_free(HeroAssets *as);
void hero_audio_run(HeroAssets *as, int samples);
int hero_audio_read(HeroAssets *as, int16_t *out, int max_frames);

typedef struct HeroGame HeroGame;
HeroGame *hero_game_create(HeroAssets *as, const HeroSettings *set);
void hero_game_destroy(HeroGame *g);
/* one step; `in[i]` is player i's input (the local player is 0), `n` of them */
void hero_game_step(HeroGame *g, const HeroInput *in, int n);
uint32_t hero_game_steps(const HeroGame *g);
uint64_t hero_game_hash(const HeroGame *g);      /* the simulation's whole state */
/* the view of the local player, w x h game pixels (a game pixel is square) */
void hero_game_render(HeroGame *g, uint32_t *fb, int w, int h, int stride);

#endif
