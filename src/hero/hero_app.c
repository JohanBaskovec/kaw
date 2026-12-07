/*
 * Hero mode as a game of its own (hero.h, docs/MODES.md): its set-up screen
 * and matches. The set-up screen is drawn over the battlefield, the camera
 * panning slowly across it, in the game's font.
 *
 * The set-up screen: players a team (1-8), your tent (left or right), the
 * computer players' level, Start, and Quit where the front end can quit.
 * Keys, a gamepad, the mouse or a finger: up / down choose a line, left /
 * right change its value, OK starts; the pointer selects the line it's
 * over, and a click on a value's left half lowers it, on its right half
 * raises it.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hero_internal.h"

enum { ROW_TEAM, ROW_SIDE, ROW_AI, ROW_START, ROW_QUIT, ROWS };
enum { ROW_H = 14, PANEL_W = 200, PAN_SPEED = 1 };

struct HeroApp {
  HeroAssets *as;
  HeroGame *game;             /* the match on, or NULL: the set-up screen */
  HeroGame *backdrop;         /* the battlefield behind the set-up screen */
  bool can_quit, quit;
  HeroSettings set;
  int row;
  uint8_t held;               /* last step's menu keys */
  bool was_down;              /* the pointer's button last step */
  int down_row;               /* the line the pointer went down on */
  int16_t last_px, last_py;
  uint32_t ticks;             /* steps since created (the backdrop's pan, seeds) */
  int view_w, view_h;         /* as last rendered (pointer hits) */
};

static const char *const AI_NAMES[3] = { "Easy", "Normal", "Hard" };

HeroApp *hero_app_create(const uint8_t *rom, size_t size, bool can_quit, const char **why) {
  HeroApp *a = calloc(1, sizeof *a);
  if (!a) { *why = "out of memory"; return NULL; }
  a->as = hero_assets_load(rom, size, why);
  if (!a->as) { free(a); return NULL; }
  a->can_quit = can_quit;
  a->set = (HeroSettings){ 4, 0, 1, 1 };
  a->row = ROW_START;
  a->down_row = -1;
  a->view_w = 256; a->view_h = 224;
  HeroSettings demo = { HERO_TEAM_MAX, 0, 1, 7 };
  a->backdrop = hero_game_create(a->as, &demo);
  if (!a->backdrop) { *why = "the base level's map isn't as expected"; hero_assets_free(a->as); free(a); return NULL; }
  return a;
}

void hero_app_destroy(HeroApp *a) {
  if (!a) return;
  hero_game_destroy(a->game);
  hero_game_destroy(a->backdrop);
  hero_assets_free(a->as);
  free(a);
}

HeroScreen hero_app_screen(const HeroApp *a) { return a->game ? HERO_SCREEN_MATCH : HERO_SCREEN_SETUP; }
uint32_t hero_app_match_steps(const HeroApp *a) { return a->game ? hero_game_steps(a->game) : 0; }
bool hero_app_quit(const HeroApp *a) { return a->quit; }
void hero_app_audio_run(HeroApp *a, int samples) { hero_audio_run(a->as, samples); }
int hero_app_audio_read(HeroApp *a, int16_t *out, int max_frames) { return hero_audio_read(a->as, out, max_frames); }

/* ---- the set-up screen's layout (shared by drawing and the pointer) ---- */

typedef struct { int x, y, w, h; } Rect;

static int rows_shown(const HeroApp *a) { return a->can_quit ? ROWS : ROW_QUIT; }

static int scale_for(int w, int h) { return w >= 640 && h >= 448 ? 2 : 1; }

static Rect panel_rect(const HeroApp *a, int w, int h) {
  int sc = scale_for(w, h);
  Rect r;
  r.w = PANEL_W * sc;
  r.h = (rows_shown(a) * ROW_H + 16) * sc;
  r.x = (w - r.w) / 2;
  r.y = h * 2 / 5;
  if (r.y + r.h > h - 4) r.y = h - 4 - r.h;
  return r;
}

static Rect row_rect(const HeroApp *a, int w, int h, int row) {
  int sc = scale_for(w, h);
  Rect p = panel_rect(a, w, h);
  return (Rect){ p.x, p.y + (8 + row * ROW_H) * sc, p.w, ROW_H * sc };
}

static int row_at(const HeroApp *a, int x, int y) {
  for (int r = 0; r < rows_shown(a); r++) {
    Rect q = row_rect(a, a->view_w, a->view_h, r);
    if (x >= q.x && x < q.x + q.w && y >= q.y && y < q.y + q.h) return r;
  }
  return -1;
}

/* ---- the set-up screen's logic ---- */

static void change(HeroApp *a, int row, int d) {
  switch (row) {
  case ROW_TEAM: a->set.team_size = a->set.team_size + d < 1 ? 1 : a->set.team_size + d > HERO_TEAM_MAX ? HERO_TEAM_MAX : a->set.team_size + d; break;
  case ROW_SIDE: a->set.player_team ^= 1; break;
  case ROW_AI: a->set.ai_level = a->set.ai_level + d < 0 ? 0 : a->set.ai_level + d > 2 ? 2 : a->set.ai_level + d; break;
  default: break;
  }
}

static void start_match(HeroApp *a) {
  HeroSettings s = a->set;
  s.seed = a->ticks * 2654435761u + 1;
  a->game = hero_game_create(a->as, &s);
}

static void activate(HeroApp *a, int row) {
  if (row == ROW_START) start_match(a);
  else if (row == ROW_QUIT) a->quit = true;
  else change(a, row, 1);
}

static void setup_step(HeroApp *a, const HeroAppInput *in, uint8_t press) {
  int n = rows_shown(a);
  if (press & HERO_MENU_UP) a->row = (a->row + n - 1) % n;
  if (press & HERO_MENU_DOWN) a->row = (a->row + 1) % n;
  if (press & HERO_MENU_LEFT) change(a, a->row, -1);
  if (press & HERO_MENU_RIGHT) change(a, a->row, 1);
  if (press & HERO_MENU_OK) { activate(a, a->row); return; }
  if ((press & HERO_MENU_BACK) && a->can_quit) { a->quit = true; return; }
  /* the pointer: hovering selects (when it moves), a click acts on release */
  if (in->pointer_on) {
    int r = row_at(a, in->pointer_x, in->pointer_y);
    bool moved = in->pointer_x != a->last_px || in->pointer_y != a->last_py;
    if (r >= 0 && (moved || in->pointer_down)) a->row = r;
    if (in->pointer_down && !a->was_down) a->down_row = r;
    if (!in->pointer_down && a->was_down) {
      if (r >= 0 && r == a->down_row) {
        if (r == ROW_START || r == ROW_QUIT) activate(a, r);
        else {
          Rect q = row_rect(a, a->view_w, a->view_h, r);
          int vx = q.x + q.w * 5 / 8;            /* the value's middle */
          change(a, r, in->pointer_x < vx ? -1 : 1);
        }
      }
      a->down_row = -1;
    }
    a->last_px = in->pointer_x; a->last_py = in->pointer_y;
  }
  a->was_down = in->pointer_on && in->pointer_down;
}

void hero_app_step(HeroApp *a, const HeroAppInput *in) {
  uint8_t press = (uint8_t)(in->menu & ~a->held);
  a->held = in->menu;
  a->ticks++;
  if (a->game) {
    if (press & HERO_MENU_BACK) {
      hero_game_destroy(a->game);
      a->game = NULL;
      a->was_down = in->pointer_on && in->pointer_down;   /* (no click carried over) */
      return;
    }
    HeroInput pin[HERO_PLAYERS];
    memset(pin, 0, sizeof pin);
    pin[0] = in->player;
    hero_game_step(a->game, pin, HERO_PLAYERS);
    return;
  }
  HeroInput none[1] = { { 0, 0, 0 } };
  hero_game_step(a->backdrop, none, 1);
  setup_step(a, in, press);
}

/* ---- drawing ---- */

static void text_center(const HeroGfx *g, uint32_t *fb, int w, int h, int stride, int cx, int y, const char *s, int sc, HeroTextStyle st) {
  hero_text_draw(g, fb, w, h, stride, cx - hero_text_width(g, s, sc) / 2, y, s, sc, st);
}

static void render_setup(HeroApp *a, uint32_t *fb, int w, int h, int stride) {
  const HeroGfx *g = a->as->gfx;
  /* the battlefield, panning from tent to tent and back */
  int mapw = HERO_MAP_W * 8, span = mapw - w > 0 ? mapw - w : 1;
  int t = (int)(a->ticks * PAN_SPEED / 2 % (uint32_t)(2 * span));
  int camx = t < span ? t : 2 * span - t;
  hero_game_render_at(a->backdrop, fb, w, h, stride, camx + w / 2, 44 * 8 - 16 - h / 8 + h * 5 / 8);
  int sc = scale_for(w, h);
  Rect p = panel_rect(a, w, h);
  /* the title */
  int ty = p.y / 2 - 8 * sc;
  if (ty < 4) ty = 4;
  hero_shade_rect(fb, w, h, stride, 0, ty - 6 * sc, w, 28 * sc, 120);
  text_center(g, fb, w, h, stride, w / 2, ty, "HERO MODE", 2 * sc, HERO_TEXT_GOLD);
  hero_shade_rect(fb, w, h, stride, p.x, p.y, p.w, p.h, 90);
  char val[32];
  for (int r = 0; r < rows_shown(a); r++) {
    Rect q = row_rect(a, w, h, r);
    HeroTextStyle st = r == a->row ? HERO_TEXT_GOLD : HERO_TEXT_NORMAL;
    int ty2 = q.y + (ROW_H * sc - 8 * sc) / 2;
    if (r == ROW_START || r == ROW_QUIT) {
      text_center(g, fb, w, h, stride, w / 2, ty2, r == ROW_START ? "Start" : "Quit", sc, st);
      continue;
    }
    const char *label = r == ROW_TEAM ? "Players a team" : r == ROW_SIDE ? "Your tent" : "Computer";
    if (r == ROW_TEAM) snprintf(val, sizeof val, "%d", a->set.team_size);
    else if (r == ROW_SIDE) snprintf(val, sizeof val, "%s", a->set.player_team ? "Right" : "Left");
    else snprintf(val, sizeof val, "%s", AI_NAMES[a->set.ai_level]);
    hero_text_draw(g, fb, w, h, stride, q.x + 10 * sc, ty2, label, sc, st);
    int vx = q.x + q.w * 5 / 8, half = 34 * sc;
    hero_text_draw(g, fb, w, h, stride, vx - half, ty2, "<", sc, st);
    hero_text_draw(g, fb, w, h, stride, vx + half - hero_text_width(g, ">", sc), ty2, ">", sc, st);
    text_center(g, fb, w, h, stride, vx, ty2, val, sc, st);
  }
}

void hero_app_render(HeroApp *a, uint32_t *fb, int w, int h, int stride) {
  a->view_w = w; a->view_h = h;
  if (a->game) {
    hero_game_render(a->game, fb, w, h, stride);
    if (hero_game_steps(a->game) < 4 * HERO_STEP_RATE) {   /* how to get out, for the first seconds */
      int sc = scale_for(w, h);
      hero_text_draw(a->as->gfx, fb, w, h, stride, 6 * sc, 6 * sc, "Esc: back", sc, HERO_TEXT_DIM);
    }
    return;
  }
  render_setup(a, fb, w, h, stride);
}
