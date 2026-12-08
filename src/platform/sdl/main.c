/*
 * SDL3 front end (desktop and web).
 *
 * Uses SDL's main-callback model: SDL calls kaw_init / iterate / event, so the
 * program never owns an infinite loop (required for the web build).
 *
 * Controls (keyboard, by default; Options > Keys in the game changes them):
 * arrows = D-pad, Z = B, X = A, A = Y, S = X, Q = L, W = R, Enter = Start,
 * Right Shift = Select. In a level, Start opens the pause menu.
 * F11 or Alt+Enter = fullscreen, F2 = plug the SNES Mouse in / out (as on the
 * console: it replaces the joypad in port 1; the game notices at once), F3 =
 * toggle 4:3 / square pixels, F4 = speed (x1, x1.5, x2,
 * x3, x5, x8), hold Tab = fast-forward (x3); with mouse & keyboard or touch,
 * the x3 / x5 / x8 buttons at the top left run the game at that speed while
 * held, F5 = music at normal speed / everything
 * sped up, F6 = widescreen on / off, F7 = blood on / off, F8 = the minimap on / off (a click
 * on it looks there), F9 = health bars and troop sizes on / off, mouse wheel or = / - = zoom in / out,
 * 0 = zoom back to normal, F10 = save a recording (faithful mode), Esc = quit (desktop).
 * Widescreen (on by default) widens the view to the window's shape;
 * KAW_WIDE=off | fit | <pixels per side> sets it from the environment, and
 * KAW_ZOOM=<zoom> the starting zoom.
 * SNES Mouse: while it's plugged in, the computer's mouse drives it (left /
 * right button); the pointer is captured: click the game to capture it, Esc
 * releases it. The game's pointer follows the mouse 1:1 with the picture as
 * shown; KAW_MOUSE_SPEED=<factor> scales that, KAW_MOUSE=1 starts with it in.
 * Gamepads work automatically (SNES layout: south = B, east = A, west = Y,
 * north = X).
 * The game's main menu has Options (widescreen, zoom, full screen, input,
 * music speed, keys); settings are saved (desktop: settings.txt in the
 * user's preferences folder; web: the browser's storage).
 * --faithful (before the ROM path) runs the original game only: no
 * translated code, widescreen, zoom or new menus. It records joypad 1 from
 * power-on; F10 saves the recording as a kaw-headless input file (in the
 * preferences folder; web: a download), which `kaw-headless ROM -N off -I
 * FILE` replays exactly (docs/EXPLORE.md).
 * --hero (before the ROM path) runs hero mode instead (docs/MODES.md): a game
 * of its own on a new engine, made from the game's graphics and sound; its
 * set-up screen first (arrows, Enter, the mouse), then a match (arrows or
 * A / D run, W / up or Space jump, W / S climb ladders, down + Space drops
 * through a plank, Esc back to the set-up screen; Esc there quits).
 */
#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sha256.h"
#include "snes.h"
#include "kaw_game.h"
#include "kaw_editor.h"
#include "hero.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/html5.h>
#endif

#define FRAME_RATE 60.0988   /* NTSC SNES */
#define TEX_W (SNES_WIDTH + 2 * SNES_WIDE_MAX)
#define ZOOM_MIN 0.5f
#define ZOOM_MAX 4.0f
#define VIEW_W 2048           /* largest view render, game pixels */
#define VIEW_H 1024
#define HUD_H (SNES_HEIGHT_MAX - KAW_HUD_TOP + 1)    /* status bar lines KAW_HUD_TOP..239 (overscan: the game shows 239 lines) */
enum { WIDE_OFF = 0, WIDE_FIT = -1 };   /* app.wide: or a fixed number of pixels per side */

typedef struct {
  SDL_Window *window;
  SDL_Renderer *renderer;
  SDL_Texture *texture;
  SDL_AudioStream *audio;
  SDL_Gamepad *pad;
  Snes *snes;
  bool running;            /* a ROM is loaded */
  bool square_pixels;
  bool mouse_mode;         /* the SNES Mouse is plugged in (port 1) */
  bool touch;              /* a touch device (the web page says so): "Touch" instead of the keyboard hints,
                              and no SNES Mouse (it needs the pointer captured) */
  bool rts;                /* mouse & keyboard controls (src/game/rts.c): the
                              SNES Mouse plugged in, driven by the window's pointer */
  int start_input;         /* the input chosen before the game starts (0, 1, 2) */
  SDL_FRect frame;         /* where the game's frame was last drawn (output pixels) */
  float frame_par;         /* its pixel aspect */
  float rts_x, rts_y;      /* the pointer (output pixels), the web page's */
  int rts_buttons;         /* 1 left, 2 right, 4 middle (web) */
  bool rts_inside;
  bool view_on;            /* the zoomed view was drawn this frame ... */
  double view_gx0, view_gy0; /* ... with its top-left here (game screen), at the zoom */
  int rts_key_latch, rts_button_latch;   /* pressed in events since last passed on (the
                                            polled state can already show them released) */
  float mouse_fx, mouse_fy; /* motion not yet sent (fractions of a count) */
  float mouse_speed;       /* user factor */
  double mouse_sent;       /* motion counts sent to the game so far (tests) */
  int mouse_events;        /* motion events seen while plugged in (tests) */
  float game_px_x, game_px_y;   /* screen pixels per game pixel, as last drawn */
  char message[96];        /* on-screen message ... */
  uint64_t message_until;  /* ... shown until (ns) */
  uint64_t start_ticks;    /* ns, when emulation (re)started */
  uint64_t frames_run;
  char status[256];
  /* speed */
  double speed;            /* chosen speed (1, 1.5, 2, 3, 5, 8) */
  bool fast_forward;       /* Tab / touch fast-forward held */
  int hold_speed;          /* a speed button held (mouse & keyboard, touch): that speed; 0 none */
  int speed_btn;           /* the speed button the mouse holds (1-3), 0 none */
  bool prev_left;          /* the left button at the last input (a new press on a button) */
  bool minimap_shown;      /* the minimap was drawn, here (window pixels), its cells from (c0, r0), w x h: */
  SDL_FRect minimap_rect; int minimap_c0, minimap_r0, minimap_w, minimap_h;
  bool minimap_held;       /* the left button went down on it: the camera follows the pointer over it */
  bool speed_shown;        /* the speed buttons were drawn, here: */
  SDL_FRect speed_rect[3];
  bool music_normal;       /* keep music at normal speed when sped up */
  double applied_speed;
  bool applied_music_normal;
  uint64_t last_ticks;
  double frame_acc, sample_acc;
  uint64_t notice_until;   /* show the speed notice until (ns) */
  uint16_t touch_buttons;  /* from the web page's on-screen pad */
  int wide;                /* WIDE_OFF, WIDE_FIT or pixels per side */
  int wide_applied;        /* margin currently asked of the core */
  /* zoom */
  float zoom, zoom_target; /* 1 = normal; eased towards the target */
  double cam_x, cam_y;     /* smoothed view centre, map pixels */
  bool cam_valid;
  SDL_Texture *world, *world_big, *hud;
  int world_big_w, world_big_h;
  uint32_t *view;          /* VIEW_W x VIEW_H */
  uint32_t hud_px[SNES_WIDTH * HUD_H];
  /* in-game menus, keys */
  bool faithful;           /* original game only (chosen before it starts) */
  SDL_Scancode keys[KAW_KEY_COUNT];
  int capture_key;         /* -1, or the key row waiting for a key press */
  /* hero mode (src/hero, docs/MODES.md): a game of its own, chosen before starting */
  bool hero_mode;
  uint8_t *rom; size_t rom_size;   /* (a copy: hero mode's assets come from it) */
  HeroApp *hero;
  SDL_Texture *hero_tex;
  int hero_tw, hero_th;
  uint32_t *hero_px;
  double hero_acc;
  SDL_FRect hero_dst;              /* where the view is in the window (output pixels) */
  int hero_ptr_x, hero_ptr_y;      /* the pointer in the view's pixels */
  bool hero_ptr_on, hero_ptr_down, hero_ptr_clicked;
  bool hero_ptr_right, hero_ptr_rclicked;   /* the right button (a match: the secondary action) */
  bool hero_ptr_leave;             /* gone (a finger lifted): off once a step has seen it let go */
  uint8_t hero_menu_latch;         /* menu keys pressed since the last step (a tap shorter than a step) */
  uint16_t hero_btn_latch;         /* the same for the hero's buttons */
  int8_t hero_touch[2][2];         /* the touch screen's sticks (the web page's: kaw_web_hero_stick), -127..127: 0 moves, 1 attacks */
  uint8_t hero_touch_btn;          /* its buttons held: 1 the role wheel, 2 back */
} App;

static App app;

static double current_speed(void) { return app.hold_speed ? app.hold_speed : app.fast_forward ? 3.0 : app.speed; }

/* the speed buttons (mouse & keyboard, touch): x3, x5, x8 at the frame's top
 * left, in a level; held, the game runs at that speed */
static const int SPEED_HOLD[3] = { 3, 5, 8 };
static int speed_button_at(float x, float y) {      /* window pixels -> 1-3, 0 none */
  if (!app.speed_shown) return 0;
  for (int i = 0; i < 3; i++) {
    const SDL_FRect *r = &app.speed_rect[i];
    if (x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h) return i + 1;
  }
  return 0;
}

/* the minimap (info.c) at window pixels x, y: true, and the map point
 * (objects' coordinates) there */
static bool minimap_at(float x, float y, int *mx, int *my) {
  const SDL_FRect *r = &app.minimap_rect;
  if (!app.minimap_shown || x < r->x || y < r->y || x >= r->x + r->w || y >= r->y + r->h) return false;
  double u = (x - r->x) / r->w, v = (y - r->y) / r->h;
  *mx = (int)((app.minimap_c0 + u * app.minimap_w) * 8) + 4;
  *my = (int)((app.minimap_r0 + v * app.minimap_h) * 8);
  return true;
}

/* ---- ROM loading ---- */

static void set_mouse_mode(bool on);
static void set_input(int v);
static void install_menus(void);
static void rec_reset(void);
static bool hero_start(const uint8_t *data, size_t size);
static bool start_rom(const uint8_t *data, size_t size) {
  KawRomCheck c = kaw_check_rom(data, size);
  if (c != KAW_ROM_OK) {
    snprintf(app.status, sizeof app.status, "%s", kaw_rom_message(c));
#ifndef __EMSCRIPTEN__
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "King Arthur's World", kaw_rom_message(c), app.window);
#endif
    return false;
  }
  if (app.hero_mode) return hero_start(data, size);   /* (the game's machine stays off) */
  if (snes_load_rom(app.snes, data, size) != SNES_ROM_OK) {
    snprintf(app.status, sizeof app.status, "Couldn't load this ROM.");
    return false;
  }
  if (app.faithful) {
    /* the original game only: interpreted code, original picture */
    snes_set_native_mode(app.snes, SNES_NATIVE_OFF);
    app.wide = WIDE_OFF;
    app.zoom = app.zoom_target = 1.0f;
  } else if (snes_native_mode(app.snes) != SNES_NATIVE_VERIFY) {
    install_menus();
  }
  app.running = true;
  app.frames_run = 0;
  rec_reset();
  app.start_ticks = SDL_GetTicksNS();
  app.last_ticks = app.start_ticks;
  app.frame_acc = app.sample_acc = 0;
  app.applied_speed = 0;   /* re-apply speed settings to the new core state */
  app.status[0] = 0;
  if (!app.faithful) kaw_wide_install(app.snes);   /* (also hides the game's pointer for rts.c) */
  if (SDL_getenv("KAW_MOUSE")) app.start_input = SDL_atoi(SDL_getenv("KAW_MOUSE"));
  app.mouse_mode = app.rts = false;
  snes_set_device(app.snes, 0, SNES_DEVICE_JOYPAD);
  set_input(app.start_input);
  return true;
}

#ifndef __EMSCRIPTEN__
static bool load_rom_file(const char *path) {
  size_t size = 0;
  void *data = SDL_LoadFile(path, &size);
  if (!data) {
    snprintf(app.status, sizeof app.status, "Couldn't read %s", path);
    return false;
  }
  bool ok = start_rom(data, size);
  SDL_free(data);
  return ok;
}
#endif

#ifdef __EMSCRIPTEN__
/* Called from index.html with a ROM the user picked (read locally, never uploaded). */
EMSCRIPTEN_KEEPALIVE int kaw_web_load_rom(const uint8_t *data, int size) {
  if (!app.snes) return 2;
  if (!start_rom(data, (size_t)size)) return (int)kaw_check_rom(data, (size_t)size) == KAW_ROM_OTHER_VERSION ? 1 : 2;
  return 0;
}
/* On-screen pad (index.html): SNES button mask, speed in tenths, music mode. */
EMSCRIPTEN_KEEPALIVE void kaw_web_set_buttons(int mask) { app.touch_buttons = (uint16_t)mask; }
EMSCRIPTEN_KEEPALIVE void kaw_web_set_speed(int tenths) { app.speed = tenths / 10.0; app.notice_until = SDL_GetTicksNS() + 2000000000ull; }
/* the speed buttons for a finger (the page's touch handling: a tap only
 * reaches the game when the finger lifts): which one is at a point of the
 * canvas, and one held (1-3) or let go (0). The mouse's go through
 * kaw_web_rts_mouse. */
EMSCRIPTEN_KEEPALIVE int kaw_web_speed_button_at(int x, int y) { return speed_button_at((float)x, (float)y); }
EMSCRIPTEN_KEEPALIVE void kaw_web_speed_hold(int k) {
  app.hold_speed = k >= 1 && k <= 3 ? SPEED_HOLD[k - 1] : 0;
  if (!k) app.notice_until = SDL_GetTicksNS() + 1000000000ull;
}
EMSCRIPTEN_KEEPALIVE void kaw_web_set_fast_forward(int on) { app.fast_forward = on != 0; }
EMSCRIPTEN_KEEPALIVE void kaw_web_set_music_normal(int on) { app.music_normal = on != 0; }
EMSCRIPTEN_KEEPALIVE double kaw_web_frame_count(void) { return (double)app.frames_run; }   /* tests */
EMSCRIPTEN_KEEPALIVE void kaw_web_set_blood(int on) { kaw_blood_set(on != 0); }
EMSCRIPTEN_KEEPALIVE void kaw_web_set_info(int minimap, int unit_info) { kaw_info_set(minimap != 0, unit_info != 0); }
EMSCRIPTEN_KEEPALIVE int kaw_web_minimap_at(int x, int y) { int mx, my; return minimap_at((float)x, (float)y, &mx, &my); }   /* tests */
EMSCRIPTEN_KEEPALIVE void kaw_web_poke16(int a, int v) {                                                       /* tests: a WRAM word */
  if (!app.running || a < 0 || a > 0x1FFFE) return;
  uint8_t *w = snes_wram(app.snes);
  w[a] = (uint8_t)v; w[a + 1] = (uint8_t)(v >> 8);
}
EMSCRIPTEN_KEEPALIVE int kaw_web_build_ghosts(void) {   /* tests: ghosts shown x 10 + the first one's state */
  KawGhost g[5];
  int n = app.running ? kaw_build_ghosts(app.snes, g, 5) : 0;
  return n * 10 + (n ? g[0].state : 0);
}
EMSCRIPTEN_KEEPALIVE void kaw_web_test_blood(int obj) { if (app.running) kaw_blood_test_spray(app.snes, (uint16_t)obj); }   /* tests */
EMSCRIPTEN_KEEPALIVE void kaw_web_set_wide(int on) { if (!app.faithful) app.wide = on ? WIDE_FIT : WIDE_OFF; }
/* before the game starts: the original game only (no extras) */
EMSCRIPTEN_KEEPALIVE void kaw_web_set_faithful(int on) { if (!app.running && !app.hero) { app.faithful = on != 0; if (on) app.hero_mode = false; } }
static void rec_save(void);
EMSCRIPTEN_KEEPALIVE void kaw_web_save_recording(void) { rec_save(); }
EMSCRIPTEN_KEEPALIVE int kaw_web_menu_screen(void) { return app.running ? kaw_menu_screen(app.snes) : -1; }   /* tests */
EMSCRIPTEN_KEEPALIVE int kaw_web_capturing_key(void) { return app.capture_key; }                            /* tests */
EMSCRIPTEN_KEEPALIVE int kaw_web_menu_pointer_y(void) { int x = 0, y = 0; if (app.running) kaw_menu_pointer(app.snes, &x, &y); return y; }   /* tests */
EMSCRIPTEN_KEEPALIVE int kaw_web_in_level(void) { return app.running && kaw_in_level(app.snes); }          /* tests */
EMSCRIPTEN_KEEPALIVE int kaw_web_peek16(int a) {                                                               /* tests: a WRAM word */
  if (!app.running || a < 0 || a > 0x1FFFE) return -1;
  const uint8_t *w = snes_wram(app.snes);
  return w[a] | w[a + 1] << 8;
}
static void set_mouse_mode(bool on);
/* the SNES Mouse in / out. Before the game starts it's only noted:
 * start_rom plugs it in. */
EMSCRIPTEN_KEEPALIVE void kaw_web_set_mouse(int on) {
  if (!app.running) { app.start_input = on ? 1 : 0; return; }
  set_input(on ? 1 : 0);
}
/* the SNES Mouse (1) captures the pointer; mouse & keyboard (2) doesn't */
EMSCRIPTEN_KEEPALIVE int kaw_web_mouse(void) { return app.mouse_mode && !app.rts; }
EMSCRIPTEN_KEEPALIVE void kaw_web_set_touch(int on) { app.touch = on != 0; }
/* the input: 0 joypad, 1 SNES Mouse, 2 mouse & keyboard. Before the game
 * starts it's only noted: start_rom applies it. */
EMSCRIPTEN_KEEPALIVE void kaw_web_set_input(int v) {
  if (!app.running) { app.start_input = v; return; }
  set_input(v);
}
EMSCRIPTEN_KEEPALIVE int kaw_web_input(void) { return app.rts ? 2 : app.mouse_mode ? 1 : 0; }
/* mouse & keyboard: the pointer over the canvas, in canvas pixels (the
 * page scales CSS pixels), its buttons (1 left, 2 right, 4 middle) and
 * whether it's over the canvas */
static void rts_frame_input(void);
EMSCRIPTEN_KEEPALIVE void kaw_web_rts_mouse(int x, int y, int buttons, int inside) {
  app.rts_x = (float)x; app.rts_y = (float)y; app.rts_buttons = buttons; app.rts_inside = inside != 0;
  if (app.running) rts_frame_input();          /* (at once: a click shorter than a frame counts) */
}
EMSCRIPTEN_KEEPALIVE double kaw_web_mouse_sent(void) { return app.mouse_sent; }      /* tests */
EMSCRIPTEN_KEEPALIVE int kaw_web_mouse_events(void) { return app.mouse_events; }    /* tests */
EMSCRIPTEN_KEEPALIVE double kaw_web_game_px(void) { return app.game_px_y; }           /* tests: window pixels per game pixel */
static void mouse_motion(float xrel, float yrel, int buttons);
/* tests: motion as if from the mouse (headless browsers don't give real
 * relative motion under pointer lock) */
EMSCRIPTEN_KEEPALIVE void kaw_web_test_mouse(int dx, int dy, int buttons) { if (app.mouse_mode) mouse_motion((float)dx, (float)dy, buttons); }
/* The page captures the pointer (a click on the game asks for pointer
 * lock, inside that click, as browsers require) and sends the motion
 * (movementX / Y, CSS pixels) and buttons (1 left, 2 right) while it holds
 * the lock. SDL's relative mouse mode isn't used on the web: it can be on
 * without the browser's lock, and then SDL drops the motion. */
EMSCRIPTEN_KEEPALIVE void kaw_web_mouse_input(int dx, int dy, int buttons) {
  if (!app.mouse_mode || app.rts || !app.running) return;
  app.mouse_events++;
  mouse_motion((float)dx, (float)dy, buttons);
}
static void zoom_by(float f);
/* zoom: dir -1 out, +1 in, 0 back to normal; or a pinch ratio in thousandths */
EMSCRIPTEN_KEEPALIVE void kaw_web_zoom(int dir) { if (app.faithful) return; if (dir) zoom_by(dir > 0 ? 1.25f : 0.8f); else app.zoom_target = 1.0f; }
EMSCRIPTEN_KEEPALIVE void kaw_web_zoom_scale(int milli) { zoom_by(milli / 1000.0f); }
EMSCRIPTEN_KEEPALIVE double kaw_web_zoom_level(void) { return app.zoom; }
EMSCRIPTEN_KEEPALIVE double kaw_web_view_top(void) { int cx, cy; kaw_zoom_camera(app.snes, &cx, &cy); return app.view_on ? app.view_gy0 + cy : cy; }   /* (tests: the view's top map row, pixels) */
#else
static void SDLCALL on_file_chosen(void *user, const char *const *files, int filter) {
  (void)user; (void)filter;
  if (files && files[0]) load_rom_file(files[0]);
}
#endif

/* ---- input ---- */

static const SDL_Scancode DEFAULT_KEYS[KAW_KEY_COUNT] = {
  SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_RETURN,
  SDL_SCANCODE_RSHIFT, SDL_SCANCODE_X, SDL_SCANCODE_Z, SDL_SCANCODE_S, SDL_SCANCODE_A, SDL_SCANCODE_Q,
  SDL_SCANCODE_W,
};

static uint16_t keyboard_buttons(void) {
  if (app.capture_key >= 0) return 0;          /* waiting for a key to map */
  const bool *k = SDL_GetKeyboardState(NULL);
  bool alt = SDL_GetModState() & SDL_KMOD_ALT;  /* Alt+Enter = full screen */
  uint16_t b = 0;
  for (int i = 0; i < KAW_KEY_COUNT; i++)
    if (k[app.keys[i]] && !(alt && app.keys[i] == SDL_SCANCODE_RETURN)) b |= KAW_SNES_BUTTON[i];
  return b;
}

static bool key_mapped(SDL_Scancode sc) {
  for (int i = 0; i < KAW_KEY_COUNT; i++) if (app.keys[i] == sc) return true;
  return false;
}

static uint16_t gamepad_buttons(void) {
  SDL_Gamepad *g = app.pad;
  if (!g) return 0;
  uint16_t b = 0;
  if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_UP)) b |= SNES_PAD_UP;
  if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_DOWN)) b |= SNES_PAD_DOWN;
  if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_LEFT)) b |= SNES_PAD_LEFT;
  if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) b |= SNES_PAD_RIGHT;
  if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_SOUTH)) b |= SNES_PAD_B;
  if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_EAST)) b |= SNES_PAD_A;
  if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_WEST)) b |= SNES_PAD_Y;
  if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_NORTH)) b |= SNES_PAD_X;
  if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER)) b |= SNES_PAD_L;
  if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)) b |= SNES_PAD_R;
  if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_START)) b |= SNES_PAD_START;
  if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_BACK)) b |= SNES_PAD_SELECT;
  /* left stick as D-pad */
  int x = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX), y = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY);
  if (x < -16000) b |= SNES_PAD_LEFT;
  if (x > 16000) b |= SNES_PAD_RIGHT;
  if (y < -16000) b |= SNES_PAD_UP;
  if (y > 16000) b |= SNES_PAD_DOWN;
  return b;
}

static void show_message(const char *m, double seconds) {
  SDL_strlcpy(app.message, m, sizeof app.message);
  app.message_until = SDL_GetTicksNS() + (uint64_t)(seconds * 1e9);
}

/* ---- recordings (faithful mode) ----
 * In faithful mode joypad 1 is recorded from power-on, keyed by the game's
 * joypad reads (snes_pad_polls), and F10 (web: the page's button) saves it as
 * a kaw-headless input file (docs/EXPLORE.md): `kaw-headless ROM -N off -I
 * FILE -S` replays it exactly and prints the WRAM hash written in the file.
 * Only button presses: no ROM data, so recordings can be shared. Faithful
 * mode keeps the sound processor in step when sped up (no "music at normal
 * speed"), or the replay would drift. */
typedef struct { uint32_t poll; uint16_t b; } RecEvent;
static struct {
  RecEvent *ev; size_t n, cap;
  uint16_t last;
  bool started, mouse;     /* a frame recorded; the SNES Mouse was used (not recorded) */
} rec;

static void rec_reset(void) { rec.n = 0; rec.started = false; rec.mouse = false; }

static void rec_frame(uint16_t b) {      /* after each frame: what joypad 1 held */
  if (!app.faithful) return;
  if (app.mouse_mode) rec.mouse = true;
  if (rec.started && b == rec.last) return;
  if (rec.n == rec.cap) {
    size_t cap = rec.cap ? rec.cap * 2 : 4096;
    RecEvent *ev = SDL_realloc(rec.ev, cap * sizeof *ev);
    if (!ev) return;
    rec.ev = ev; rec.cap = cap;
  }
  rec.ev[rec.n++] = (RecEvent){ snes_pad_polls(app.snes), b };   /* (keyed by the reads at the latch that took it) */
  rec.last = b;
  rec.started = true;
}

static void rec_buttons(uint16_t b, char *out) {     /* kaw-headless's letters */
  static const struct { uint16_t bit; char c; } m[] = {
    { SNES_PAD_B, 'B' }, { SNES_PAD_Y, 'Y' }, { SNES_PAD_SELECT, 's' }, { SNES_PAD_START, 'S' },
    { SNES_PAD_UP, 'U' }, { SNES_PAD_DOWN, 'D' }, { SNES_PAD_LEFT, 'L' }, { SNES_PAD_RIGHT, 'R' },
    { SNES_PAD_A, 'A' }, { SNES_PAD_X, 'X' }, { SNES_PAD_L, 'l' }, { SNES_PAD_R, 'r' } };
  int n = 0;
  for (size_t k = 0; k < SDL_arraysize(m); k++) if (b & m[k].bit) out[n++] = m[k].c;
  if (!n) out[n++] = '-';
  out[n] = 0;
}

/* the recording so far as text (SDL_free it), and a file name for it */
static char *rec_text(size_t *len, char *name, size_t name_size) {
  SDL_Time t = 0;
  SDL_DateTime d;
  SDL_GetCurrentTime(&t);
  if (!SDL_TimeToDateTime(t, &d, true)) SDL_zero(d);
  snprintf(name, name_size, "kaw-%04d%02d%02d-%02d%02d%02d.inp", d.year, d.month, d.day, d.hour, d.minute, d.second);
  uint64_t h = 1469598103934665603ull;               /* FNV-1a of WRAM, as kaw-headless -S */
  const uint8_t *w = snes_wram(app.snes);
  for (int i = 0; i < 0x20000; i++) h = (h ^ w[i]) * 1099511628211ull;
  size_t cap = 512 + rec.n * 16;
  char *s = SDL_malloc(cap);
  if (!s) return NULL;
  size_t n = (size_t)snprintf(s, cap,
    "# King Arthur's World: a recording of the original game (joypad 1 from power-on)\n"
    "# replay: kaw-headless ROM -N off -I %s -S (prints the wram hash below)\n"
    "%s"
    "# wram %016llx\n"
    "frames %llu\npolls %u\n", name,
    rec.mouse ? "# the SNES Mouse was used: it isn't recorded, so the replay drifts from there\n" : "",
    (unsigned long long)h, (unsigned long long)app.frames_run, snes_pad_polls(app.snes));
  for (size_t i = 0; i < rec.n; i++) {
    char b[16];
    rec_buttons(rec.ev[i].b, b);
    n += (size_t)snprintf(s + n, cap - n, "p%u:%s\n", rec.ev[i].poll, b);
  }
  *len = n;
  return s;
}

#ifdef __EMSCRIPTEN__
EM_JS(void, web_text_download, (const char *name, const char *data, int n), {
  const blob = new Blob([HEAPU8.slice(data, data + n)], { type: "text/plain" });
  const a = document.createElement("a");
  a.href = URL.createObjectURL(blob); a.download = UTF8ToString(name);
  document.body.appendChild(a); a.click(); a.remove();
  setTimeout(() => URL.revokeObjectURL(a.href), 10000);
  if (Module.kawRecordingSaved) Module.kawRecordingSaved(UTF8ToString(name), UTF8ToString(data, n));
});
#endif

static void rec_save(void) {
  if (!app.running) return;
  if (!app.faithful) {
#ifdef __EMSCRIPTEN__
    show_message("To record, choose Faithful on the start screen", 4);
#else
    show_message("To record, start the game with --faithful", 4);
#endif
    return;
  }
  char name[64], msg[160];
  size_t n = 0;
  char *s = rec_text(&n, name, sizeof name);
  if (!s) return;
#ifdef __EMSCRIPTEN__
  web_text_download(name, s, (int)n);
  snprintf(msg, sizeof msg, "Recording saved (downloaded): %s", name);
#else
  char *dir = SDL_GetPrefPath("kaw", "King Arthur's World");
  char *path = NULL;
  if (dir) SDL_asprintf(&path, "%s%s", dir, name);
  SDL_IOStream *io = path ? SDL_IOFromFile(path, "wb") : NULL;
  bool ok = io && SDL_WriteIO(io, s, n) == n;
  if (io && !SDL_CloseIO(io)) ok = false;
  if (ok) {
    SDL_Log("recording saved: %s", path);
    snprintf(msg, sizeof msg, "Recording saved: %s (settings folder)", name);
  } else {
    snprintf(msg, sizeof msg, "Couldn't save the recording");
  }
  SDL_free(path);
  SDL_free(dir);
#endif
  SDL_free(s);
  show_message(msg, 5);
}

/* the computer's pointer drives the SNES Mouse while captured */
static void capture_mouse(bool on) {
#ifdef __EMSCRIPTEN__
  if (!on) emscripten_exit_pointerlock();     /* the page captures it again on a click */
#else
  SDL_SetWindowRelativeMouseMode(app.window, on);
#endif
  app.mouse_fx = app.mouse_fy = 0;
}

/* Plugs the SNES Mouse in (instead of the joypad) or out. The game checks
 * for it every frame, so this works at any time, as on the console. */
static void set_mouse_mode(bool on) {
  app.mouse_mode = on;
  snes_set_device(app.snes, 0, on ? SNES_DEVICE_MOUSE : SNES_DEVICE_JOYPAD);
  capture_mouse(on);
#ifdef __EMSCRIPTEN__
  show_message(on ? "SNES Mouse in: click the game to use it, Esc releases it" : "Joypad in", 4);
#else
  show_message(on ? "SNES Mouse in: Esc releases the pointer, F2 unplugs" : "Joypad in", 4);
#endif
}

/* The input: 0 the joypad, 1 the SNES Mouse (captures the pointer), 2 mouse
 * & keyboard (rts.c: the SNES Mouse plugged in for the status bar and the
 * menus, the window's pointer placed where it is; not in faithful mode,
 * which runs the original code only). */
static void update_cursor(void);
static void set_input(int v) {
  if (v < 0 || v > 2) v = 0;
  if (v == 1 && app.touch) v = 2;             /* (no SNES Mouse on a touch device) */
  if (v == 2 && app.faithful) v = app.touch ? 0 : 1;
  bool rts = v == 2;
  if (rts != app.rts) {
    app.rts = rts;
    if (!rts) { kaw_rts_input(app.snes, false, 0, 0, 0, false, 0, 0); update_cursor(); }
  }
  if (rts) {
    app.mouse_mode = true;
    snes_set_device(app.snes, 0, SNES_DEVICE_MOUSE);
    capture_mouse(false);
    snes_set_mouse(app.snes, 0, 0, 0, 0);
    show_message(app.touch ? "Touch: tap selects, long press moves, drag scrolls, pinch zooms"
                           : "Mouse & keyboard: left click selects, right click moves, WASD scrolls", 5);
  } else if ((v == 1) != app.mouse_mode || v == 1) {
    set_mouse_mode(v == 1);
  }
}

/* Mouse & keyboard: the computer's cursor is hidden where the game draws its
 * own pointer (menus, status bar), so there's one cursor, and shown over
 * the play area, where the game draws none. Applied when it changes. */
static bool editing(void) { return app.running && kaw_editor_mode() == KAW_EDITOR_EDITING; }

static void update_cursor(void) {
  static int hidden = -1;
  int want = app.running && app.rts && !editing() && kaw_rts_game_cursor(app.snes);
  if (want == hidden) return;
  hidden = want;
#ifdef __EMSCRIPTEN__
  EM_ASM({ const c = Module.canvas || document.getElementById("canvas"); if (c) c.style.cursor = $0 ? "none" : ""; }, want);
#else
  if (want) SDL_HideCursor(); else SDL_ShowCursor();
#endif
}

/* mouse & keyboard: before each frame and on each mouse or key event, the
 * pointer in the frame, the buttons and the keys */
static void rts_frame_input(void) {
  if (!app.rts && !editing()) return;
  float px, py;
  int b;
  bool inside;
#ifdef __EMSCRIPTEN__
  px = app.rts_x; py = app.rts_y; b = app.rts_buttons; inside = app.rts_inside;
#else
  float density = SDL_GetWindowPixelDensity(app.window);
  if (density <= 0) density = 1;
  SDL_MouseButtonFlags m;
  if (SDL_GetMouseFocus() == app.window) {
    m = SDL_GetMouseState(&px, &py);
    inside = true;
  } else {
    /* just past the window's edge (the pointer reaching the very last pixel
     * counts as leaving): where it really is, so the edge scrolling goes on;
     * further away, the pointer isn't over the game */
    float gx, gy;
    int wx, wy, ww, wh;
    m = SDL_GetGlobalMouseState(&gx, &gy);
    SDL_GetWindowPosition(app.window, &wx, &wy);
    SDL_GetWindowSize(app.window, &ww, &wh);
    px = gx - wx; py = gy - wy;
    inside = px > -6 && py > -6 && px < ww + 6 && py < wh + 6;
  }
  px *= density; py *= density;
  b = ((m & SDL_BUTTON_LMASK) ? KAW_RTS_LEFT : 0) | ((m & SDL_BUTTON_RMASK) ? KAW_RTS_RIGHT : 0) |
      ((m & SDL_BUTTON_MMASK) ? KAW_RTS_MIDDLE : 0);
#endif
  /* the speed buttons: a new left press on one holds that speed until the
   * button is let go; the game doesn't get that press, nor edge scrolling
   * under them */
  bool left = (b | app.rts_button_latch) & KAW_RTS_LEFT;
  int mmx, mmy;
  bool over_map = minimap_at(px, py, &mmx, &mmy);
  if (app.minimap_held) {                             /* (the minimap: a left press on it looks there, held it follows) */
    if (!(b & KAW_RTS_LEFT)) app.minimap_held = false;
    else if (over_map) kaw_rts_look_at(app.snes, mmx, mmy);
    b &= ~KAW_RTS_LEFT; app.rts_button_latch &= ~KAW_RTS_LEFT;
  } else if (left && !app.prev_left && over_map) {
    kaw_rts_look_at(app.snes, mmx, mmy);
    app.minimap_held = (b & KAW_RTS_LEFT) != 0;
    b &= ~KAW_RTS_LEFT; app.rts_button_latch &= ~KAW_RTS_LEFT;
  }
  if (over_map) inside = false;                       /* (no edge scrolling, no ghost under it) */
  if (app.speed_btn) {
    if (!(b & KAW_RTS_LEFT)) { app.speed_btn = 0; app.hold_speed = 0; app.notice_until = SDL_GetTicksNS() + 1000000000ull; }
    b &= ~KAW_RTS_LEFT; app.rts_button_latch &= ~KAW_RTS_LEFT;
  } else if (left && !app.prev_left) {
    int sb = speed_button_at(px, py);
    if (sb) {
      app.speed_btn = sb; app.hold_speed = SPEED_HOLD[sb - 1];
      if (!(b & KAW_RTS_LEFT)) { app.speed_btn = 0; app.hold_speed = 0; }   /* (a click shorter than a frame) */
      b &= ~KAW_RTS_LEFT; app.rts_button_latch &= ~KAW_RTS_LEFT;
    }
  }
  app.prev_left = left;
  if (speed_button_at(px, py)) inside = false;
  float s1 = app.frame.h > 0 ? app.frame.h / SNES_HEIGHT_MAX : 1, par = app.frame_par > 0 ? app.frame_par : 1;
  double fx = (px - app.frame.x) / (s1 * par), fy = (py - app.frame.y) / s1;
  double fw = app.frame.w > 0 ? app.frame.w / (s1 * par) : SNES_WIDTH;
  int k = 0;
  if (app.capture_key < 0) {
    const bool *ks = SDL_GetKeyboardState(NULL);
    if (ks[SDL_SCANCODE_W]) k |= KAW_RTS_KEY_UP;
    if (ks[SDL_SCANCODE_S]) k |= KAW_RTS_KEY_DOWN;
    if (ks[SDL_SCANCODE_A]) k |= KAW_RTS_KEY_LEFT;
    if (ks[SDL_SCANCODE_D]) k |= KAW_RTS_KEY_RIGHT;
    if (ks[SDL_SCANCODE_SPACE]) k |= KAW_RTS_KEY_CENTER;
    if (ks[SDL_SCANCODE_ESCAPE] || (ks[SDL_SCANCODE_RETURN] && !(SDL_GetModState() & SDL_KMOD_ALT))) k |= KAW_RTS_KEY_PAUSE;
  }
  if (!(SDL_GetWindowFlags(app.window) & SDL_WINDOW_INPUT_FOCUS)) { b = 0; k = 0; app.rts_button_latch = app.rts_key_latch = 0; }
  if (editing()) {                                    /* the level editor has the pointer and the keys */
    const bool *ks = SDL_GetKeyboardState(NULL);
    int ek = 0;
    if (app.capture_key < 0 && (SDL_GetWindowFlags(app.window) & SDL_WINDOW_INPUT_FOCUS)) {
      if (ks[SDL_SCANCODE_A] || ks[SDL_SCANCODE_LEFT]) ek |= KAW_EDITOR_KEY_LEFT;
      if (ks[SDL_SCANCODE_D] || ks[SDL_SCANCODE_RIGHT]) ek |= KAW_EDITOR_KEY_RIGHT;
      if (ks[SDL_SCANCODE_W] || ks[SDL_SCANCODE_UP]) ek |= KAW_EDITOR_KEY_UP;
      if (ks[SDL_SCANCODE_S] || ks[SDL_SCANCODE_DOWN]) ek |= KAW_EDITOR_KEY_DOWN;
    }
    kaw_editor_keys(app.snes, ek);
    if (app.rts_button_latch) kaw_editor_pointer(app.snes, fx, fy, b | app.rts_button_latch, inside);
    app.rts_button_latch = app.rts_key_latch = 0;
    kaw_editor_pointer(app.snes, fx, fy, b, inside);
    return;
  }
  if (app.rts_button_latch | app.rts_key_latch)       /* presses seen in events (kept by rts.c until a frame runs) */
    kaw_rts_input(app.snes, true, fx, fy, fw, inside, b | app.rts_button_latch, k | app.rts_key_latch);
  app.rts_button_latch = app.rts_key_latch = 0;
  kaw_rts_input(app.snes, true, fx, fy, fw, inside, b, k);   /* then as they are now */
}

#ifndef __EMSCRIPTEN__
static int mouse_buttons(SDL_MouseButtonFlags m) {
  return ((m & SDL_BUTTON_LMASK) ? 1 : 0) | ((m & SDL_BUTTON_RMASK) ? 2 : 0);
}
#endif

/* Relative motion of the computer's mouse (screen pixels) to SNES Mouse
 * counts. A count moves the game's pointer one game pixel, so dividing by
 * the size of a game pixel on screen makes the pointer follow the mouse 1:1
 * with the picture; fractions carry over to the next motion. */
static void mouse_motion(float xrel, float yrel, int buttons) {
#ifdef __EMSCRIPTEN__
  /* some browsers send one large jump as the pointer gets captured */
  if (SDL_fabsf(xrel) > 300 || SDL_fabsf(yrel) > 300) return;
#endif
  /* motion comes in window coordinates, the picture's size in pixels */
  float density = SDL_GetWindowPixelDensity(app.window);
  if (density <= 0) density = 1;
  float gx = app.game_px_x > 0 ? app.game_px_x : 1, gy = app.game_px_y > 0 ? app.game_px_y : 1;
  app.mouse_fx += xrel * density * app.mouse_speed / gx;
  app.mouse_fy += yrel * density * app.mouse_speed / gy;
  int dx = (int)app.mouse_fx, dy = (int)app.mouse_fy;
  app.mouse_fx -= dx; app.mouse_fy -= dy;
  app.mouse_sent += SDL_abs(dx) + SDL_abs(dy);
  snes_set_mouse(app.snes, 0, dx, dy, buttons);
}

/* ---- settings (saved) ---- */

#ifdef __EMSCRIPTEN__
/* the page keeps widescreen, music and mouse (its toolbar shows them); the
 * keys are kept here, in the browser's storage */
static void settings_save(void) {
  char t[256] = "";
  for (int i = 0; i < KAW_KEY_COUNT; i++) SDL_snprintf(t + SDL_strlen(t), sizeof t - SDL_strlen(t), "%s%d", i ? "," : "", (int)app.keys[i]);
  EM_ASM({ try { localStorage.setItem("kaw.keys", UTF8ToString($0)); } catch (e) {} }, t);
}
static void settings_load(void) {
  char t[256];
  EM_ASM({
    let v = ""; try { v = localStorage.getItem("kaw.keys") || ""; } catch (e) {}
    stringToUTF8(v, $0, $1);
  }, t, (int)sizeof t);
  const char *p = t;
  for (int i = 0; i < KAW_KEY_COUNT && *p; i++) {
    int v = SDL_atoi(p);
    if (v > 0 && v < SDL_SCANCODE_COUNT) app.keys[i] = (SDL_Scancode)v;
    while (*p && *p != ',') p++;
    if (*p == ',') p++;
  }
}
/* tells the page an option changed in the game (it updates its toolbar) */
static void page_option(const char *name, int v) {
  EM_ASM({ if (Module.kawOption) Module.kawOption(UTF8ToString($0), $1); }, name, v);
}
#else
static char *settings_path(void) {
  char *dir = SDL_GetPrefPath("kaw", "King Arthur's World");
  if (!dir) return NULL;
  char *path = NULL;
  SDL_asprintf(&path, "%ssettings.txt", dir);
  SDL_free(dir);
  return path;
}
static void settings_save(void) {
  char *path = settings_path();
  if (!path) return;
  FILE *f = fopen(path, "w");
  SDL_free(path);
  if (!f) return;
  fprintf(f, "widescreen=%d\nmusic_speeds_up=%d\nmouse=%d\nfullscreen=%d\nkeys=",
          app.wide != WIDE_OFF, !app.music_normal, app.running ? (app.rts ? 2 : app.mouse_mode ? 1 : 0) : app.start_input,
          (SDL_GetWindowFlags(app.window) & SDL_WINDOW_FULLSCREEN) != 0);
  for (int i = 0; i < KAW_KEY_COUNT; i++) fprintf(f, "%s%d", i ? "," : "", (int)app.keys[i]);
  fprintf(f, "\nblood=%d\nminimap=%d\nunit_info=%d\n", kaw_blood_on(), kaw_info_minimap_on(), kaw_info_units_on());
  fclose(f);
}
static bool start_fullscreen;
static void settings_load(void) {
  char *path = settings_path();
  if (!path) return;
  FILE *f = fopen(path, "r");
  SDL_free(path);
  if (!f) return;
  char line[512];
  while (fgets(line, sizeof line, f)) {
    char *eq = SDL_strchr(line, '=');
    if (!eq) continue;
    *eq = 0;
    const char *v = eq + 1;
    if (!SDL_strcmp(line, "widescreen")) app.wide = SDL_atoi(v) ? WIDE_FIT : WIDE_OFF;
    else if (!SDL_strcmp(line, "music_speeds_up")) app.music_normal = !SDL_atoi(v);
    else if (!SDL_strcmp(line, "blood")) kaw_blood_set(SDL_atoi(v) != 0);
    else if (!SDL_strcmp(line, "minimap")) kaw_info_set(SDL_atoi(v) != 0, kaw_info_units_on());
    else if (!SDL_strcmp(line, "unit_info")) kaw_info_set(kaw_info_minimap_on(), SDL_atoi(v) != 0);
    else if (!SDL_strcmp(line, "mouse")) app.start_input = SDL_atoi(v);   /* the input: 0, 1, 2 */
    else if (!SDL_strcmp(line, "fullscreen")) start_fullscreen = SDL_atoi(v) != 0;
    else if (!SDL_strcmp(line, "keys")) {
      for (int i = 0; i < KAW_KEY_COUNT && *v; i++) {
        int k = SDL_atoi(v);
        if (k > 0 && k < SDL_SCANCODE_COUNT) app.keys[i] = (SDL_Scancode)k;
        while (*v && *v != ',') v++;
        if (*v == ',') v++;
      }
    }
  }
  fclose(f);
}
static void page_option(const char *name, int v) { (void)name; (void)v; }
#endif

static bool fullscreen(void) {
#ifdef __EMSCRIPTEN__
  return EM_ASM_INT({ return document.fullscreenElement ? 1 : 0; });
#else
  return (SDL_GetWindowFlags(app.window) & SDL_WINDOW_FULLSCREEN) != 0;
#endif
}

static void set_fullscreen(bool on) {
#ifdef __EMSCRIPTEN__
  page_option("fullscreen", on);               /* the page does it (the stage element) */
#else
  SDL_SetWindowFullscreen(app.window, on);
#endif
}

/* ---- in-game menus: the settings they show ---- */

static int fe_get(void *u, KawOption o) {
  (void)u;
  switch (o) {
  case KAW_OPT_WIDESCREEN: return app.wide != WIDE_OFF;
  case KAW_OPT_ZOOM: return (int)SDL_lroundf(app.zoom_target * 100);
  case KAW_OPT_FULLSCREEN: return fullscreen();
  case KAW_OPT_INPUT: return app.rts ? 2 : app.mouse_mode ? 1 : 0;
  case KAW_OPT_MUSIC_SPEED: return !app.music_normal;
  default: return 0;
  }
}

static void fe_set(void *u, KawOption o, int v) {
  (void)u;
  switch (o) {
  case KAW_OPT_WIDESCREEN: app.wide = v ? WIDE_FIT : WIDE_OFF; page_option("wide", v); break;
  case KAW_OPT_ZOOM: app.zoom_target = v / 100.0f; break;
  case KAW_OPT_FULLSCREEN: set_fullscreen(v != 0); break;
  case KAW_OPT_INPUT: set_input(v); page_option("input", v); break;
  case KAW_OPT_MUSIC_SPEED: app.music_normal = !v; page_option("music", !v); break;
  default: break;
  }
  settings_save();
}

/* short key names, for the Keys screen (6 characters) */
static const char *fe_key_name(void *u, int k) {
  (void)u;
  static char out[KAW_KEY_COUNT][16];
  const char *n = SDL_GetScancodeName(app.keys[k]);
  char t[64] = "";
  if (!n || !*n) n = "?";
  if (!SDL_strcmp(n, "Return")) n = "Enter";
  else if (!SDL_strcmp(n, "Backspace")) n = "Bksp";
  else if (!SDL_strncmp(n, "Left ", 5)) { SDL_snprintf(t, sizeof t, "L%s", n + 5); n = t; }
  else if (!SDL_strncmp(n, "Right ", 6)) { SDL_snprintf(t, sizeof t, "R%s", n + 6); n = t; }
  else if (!SDL_strncmp(n, "Keypad ", 7)) { SDL_snprintf(t, sizeof t, "KP%s", n + 7); n = t; }
  int j = 0;
  for (int i = 0; n[i] && j < 6; i++) if (n[i] != ' ') out[k][j++] = n[i];
  out[k][j] = 0;
  return out[k];
}
static void fe_capture(void *u, int k) { (void)u; app.capture_key = k; }
static bool fe_capturing(void *u) { (void)u; return app.capture_key >= 0; }
static void fe_reset_keys(void *u) {
  (void)u;
  SDL_memcpy(app.keys, DEFAULT_KEYS, sizeof app.keys);
  settings_save();
}
/* ---- the level editor's host (docs/EDITOR.md): saved levels, files ---- */
#ifdef __EMSCRIPTEN__
/* saved levels in the browser's storage (synchronous: the menus list them) */
EM_JS(int, web_level_store, (int slot, const uint8_t *data, int n), {
  try {
    let s = ""; const b = HEAPU8.subarray(data, data + n);
    for (let i = 0; i < b.length; i += 0x8000) s += String.fromCharCode.apply(null, b.subarray(i, i + 0x8000));
    localStorage.setItem("kaw-level-" + slot, btoa(s));
    return 1;
  } catch (e) { return 0; }
});
EM_JS(int, web_level_fetch, (int slot, uint8_t *data, int max), {
  try {
    const v = localStorage.getItem("kaw-level-" + slot);
    if (!v) return 0;
    const s = atob(v);
    if (s.length > max) return 0;
    for (let i = 0; i < s.length; i++) HEAPU8[data + i] = s.charCodeAt(i);
    return s.length;
  } catch (e) { return 0; }
});
EM_JS(void, web_level_download, (const char *name, const uint8_t *data, int n), {
  const blob = new Blob([HEAPU8.slice(data, data + n)], { type: "application/octet-stream" });
  const a = document.createElement("a");
  a.href = URL.createObjectURL(blob); a.download = UTF8ToString(name);
  document.body.appendChild(a); a.click(); a.remove();
  setTimeout(() => URL.revokeObjectURL(a.href), 10000);
  if (Module.kawLevelDownloaded) Module.kawLevelDownloaded(UTF8ToString(name), n);
});
EM_JS(void, web_level_upload, (void), { if (Module.kawLevelUpload) Module.kawLevelUpload(); });
static bool host_store(void *u, int slot, const uint8_t *d, size_t n) { (void)u; return web_level_store(slot, d, (int)n) != 0; }
static size_t host_fetch(void *u, int slot, uint8_t *d, size_t max) { (void)u; return (size_t)web_level_fetch(slot, d, (int)max); }
static void host_download(void *u, const char *name, const uint8_t *d, size_t n) { (void)u; web_level_download(name, d, (int)n); }
static void host_upload(void *u) { (void)u; web_level_upload(); }
/* the page has read the file the player chose */
EMSCRIPTEN_KEEPALIVE int kaw_web_open_level(const uint8_t *data, int size) {
  const char *why = NULL;
  if (!app.running) return 0;
  if (kaw_editor_open_file(app.snes, data, (size_t)size, &why)) return 1;
  show_message(why ? why : "Not a level file", 3);
  return 0;
}
EMSCRIPTEN_KEEPALIVE int kaw_web_editing(void) { return app.running && kaw_editor_mode() == KAW_EDITOR_EDITING; }
EMSCRIPTEN_KEEPALIVE int kaw_web_editor_mode(void) { return kaw_editor_mode(); }   /* tests */
#else
/* saved levels: files beside the settings */
static char *level_path(int slot) {
  char *dir = SDL_GetPrefPath("kaw", "King Arthur's World");
  if (!dir) return NULL;
  char *path = NULL;
  SDL_asprintf(&path, "%slevel-%d.kawlevel", dir, slot + 1);
  SDL_free(dir);
  return path;
}
static bool host_store(void *u, int slot, const uint8_t *d, size_t n) {
  (void)u;
  char *p = level_path(slot);
  FILE *f = p ? fopen(p, "wb") : NULL;
  SDL_free(p);
  if (!f) return false;
  bool ok = fwrite(d, 1, n, f) == n;
  fclose(f);
  return ok;
}
static size_t host_fetch(void *u, int slot, uint8_t *d, size_t max) {
  (void)u;
  char *p = level_path(slot);
  FILE *f = p ? fopen(p, "rb") : NULL;
  SDL_free(p);
  if (!f) return 0;
  size_t n = fread(d, 1, max, f);
  fclose(f);
  return n;
}
/* "Open a level file": the system's file dialog (its callback can come on
 * another thread: the file is read and opened in the next frame) */
static char *pending_level;
static SDL_Mutex *pending_lock;
static void SDLCALL on_level_chosen(void *user, const char *const *files, int filter) {
  (void)user; (void)filter;
  if (!files || !files[0]) return;
  SDL_LockMutex(pending_lock);
  SDL_free(pending_level);
  pending_level = SDL_strdup(files[0]);
  SDL_UnlockMutex(pending_lock);
}
static void host_upload(void *u) {
  (void)u;
  static const SDL_DialogFileFilter filters[] = { { "Level files", "kawlevel" } };
  SDL_ShowOpenFileDialog(on_level_chosen, NULL, app.window, filters, 1, NULL, false);
}
static void open_pending_level(void) {
  if (!pending_lock) return;
  SDL_LockMutex(pending_lock);
  char *p = pending_level;
  pending_level = NULL;
  SDL_UnlockMutex(pending_lock);
  if (!p) return;
  size_t n = 0;
  void *data = SDL_LoadFile(p, &n);
  SDL_free(p);
  const char *why = "Couldn't read the file";
  if (!data || !kaw_editor_open_file(app.snes, data, n, &why)) show_message(why ? why : "Not a level file", 3);
  SDL_free(data);
}
#endif

/* ---- saves (src/game/save.c): slot 0 = the autosave, 1-6 the player's ---- */
#ifdef __EMSCRIPTEN__
/* in the browser's storage, as the saved levels (synchronous: the menus list them) */
EM_JS(int, web_save_store, (int slot, const uint8_t *data, int n), {
  try {
    let s = ""; const b = HEAPU8.subarray(data, data + n);
    for (let i = 0; i < b.length; i += 0x8000) s += String.fromCharCode.apply(null, b.subarray(i, i + 0x8000));
    localStorage.setItem("kaw-save-" + slot, btoa(s));
    return 1;
  } catch (e) { return 0; }
});
EM_JS(int, web_save_fetch, (int slot, uint8_t *data, int max), {
  try {
    const v = localStorage.getItem("kaw-save-" + slot);
    if (!v) return 0;
    const s = atob(v);
    if (s.length > max) return 0;
    for (let i = 0; i < s.length; i++) HEAPU8[data + i] = s.charCodeAt(i);
    return s.length;
  } catch (e) { return 0; }
});
static bool save_store(void *u, int slot, const uint8_t *d, size_t n) {
  (void)u;
  if (web_save_store(slot, d, (int)n)) return true;
  show_message("The browser's storage is full: the game wasn't saved", 4);
  return false;
}
static size_t save_fetch(void *u, int slot, uint8_t *d, size_t max) { (void)u; return (size_t)web_save_fetch(slot, d, (int)max); }
#else
/* files beside the settings: autosave.kawsave, save-1.kawsave ... */
static char *save_path(int slot) {
  char *dir = SDL_GetPrefPath("kaw", "King Arthur's World");
  if (!dir) return NULL;
  char *path = NULL;
  if (slot == 0) SDL_asprintf(&path, "%sautosave.kawsave", dir);
  else SDL_asprintf(&path, "%ssave-%d.kawsave", dir, slot);
  SDL_free(dir);
  return path;
}
static bool save_store(void *u, int slot, const uint8_t *d, size_t n) {
  (void)u;
  char *p = save_path(slot);
  bool ok = p && SDL_SaveFile(p, d, n);
  SDL_free(p);
  if (!ok) show_message("Couldn't write the save file", 4);
  return ok;
}
static size_t save_fetch(void *u, int slot, uint8_t *d, size_t max) {
  (void)u;
  char *p = save_path(slot);
  size_t n = 0;
  void *data = p ? SDL_LoadFile(p, &n) : NULL;
  SDL_free(p);
  if (!data) return 0;
  if (n > max) n = 0;
  else SDL_memcpy(d, data, n);
  SDL_free(data);
  return n;
}
#endif

/* ---- hero mode (src/hero/hero.h, docs/MODES.md) ----
 * A game of its own, chosen before starting (--hero; the web page's third
 * choice): the game's machine never runs, the HeroApp has the window, the
 * input and the sound. A game pixel is square and the view fills the
 * window's height (224 game lines at zoom 1); the zoom keys and the wheel
 * zoom it. */
static void zoom_by(float f);
static bool zoom_step(double dt);
static bool hero_start(const uint8_t *data, size_t size) {
  const char *why = "Hero mode couldn't start";
#ifdef __EMSCRIPTEN__
  bool can_quit = false;                         /* (the page has its own way back) */
#else
  bool can_quit = true;
#endif
  uint8_t *copy = malloc(size);
  if (!copy) return false;
  memcpy(copy, data, size);                      /* (the assets read the ROM while they load) */
  free(app.rom); app.rom = copy; app.rom_size = size;
  hero_app_destroy(app.hero);
  app.hero = hero_app_create(app.rom, app.rom_size, can_quit, &why);
  if (!app.hero) {
    snprintf(app.status, sizeof app.status, "%s", why);
    return false;
  }
  app.status[0] = 0;
  app.hero_acc = app.sample_acc = 0;
  app.last_ticks = SDL_GetTicksNS();
  if (app.audio) SDL_SetAudioStreamFrequencyRatio(app.audio, 1.0f);
  return true;
}

/* a key's menu bit / hero button (for the taps between two steps) */
static uint8_t hero_key_menu(SDL_Scancode sc) {
  switch (sc) {
  case SDL_SCANCODE_UP: case SDL_SCANCODE_W: return HERO_MENU_UP;
  case SDL_SCANCODE_DOWN: case SDL_SCANCODE_S: return HERO_MENU_DOWN;
  case SDL_SCANCODE_LEFT: case SDL_SCANCODE_A: return HERO_MENU_LEFT;
  case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_D: return HERO_MENU_RIGHT;
  case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_SPACE: return HERO_MENU_OK;
  case SDL_SCANCODE_ESCAPE: return HERO_MENU_BACK;
  default: return 0;
  }
}

/* the hero's buttons: arrows or A / D run; W or the up arrow jump and climb
 * (they send up and jump: the simulation climbs where there's a ladder),
 * S or down climbs down (down + jump drops through a plank); Space or the
 * joypad's B (Z) jumps; J attacks, K is the secondary action (the mouse's
 * buttons do the same, aimed: hero_app.c). A gamepad: the d-pad and left
 * stick run and climb (they never jump), the south button jumps, the right
 * trigger or west button attacks, the left trigger or east button is the
 * secondary action, the north button (or E) opens the role wheel, the right
 * stick attacks with gestures (hero_stick.c: hero_stick_xy). (The keyboard's
 * joypad keys don't attack: its Y is the A key, which runs.) The touch
 * screen's left stick runs, climbs, jumps (up) and drops through planks
 * (down). */
static HeroInput hero_input(void) {
  HeroInput in = { 0, 0, 0 };
  uint16_t kb = keyboard_buttons(), pad = gamepad_buttons() | app.touch_buttons, p = kb | pad;
  const bool *k = SDL_GetKeyboardState(NULL);
  if ((p & SNES_PAD_LEFT) || k[SDL_SCANCODE_A]) in.buttons |= HERO_IN_LEFT;
  if ((p & SNES_PAD_RIGHT) || k[SDL_SCANCODE_D]) in.buttons |= HERO_IN_RIGHT;
  if ((kb & SNES_PAD_UP) || k[SDL_SCANCODE_W]) in.buttons |= HERO_IN_UP | HERO_IN_JUMP;
  if (p & SNES_PAD_UP) in.buttons |= HERO_IN_UP;
  if ((p & SNES_PAD_DOWN) || k[SDL_SCANCODE_S]) in.buttons |= HERO_IN_DOWN;
  if ((p & SNES_PAD_B) || k[SDL_SCANCODE_SPACE]) in.buttons |= HERO_IN_JUMP;
  if ((pad & SNES_PAD_Y) || k[SDL_SCANCODE_J]) in.buttons |= HERO_IN_ATTACK;
  if ((pad & SNES_PAD_A) || k[SDL_SCANCODE_K]) in.buttons |= HERO_IN_SPECIAL;
  if ((pad & SNES_PAD_X) || k[SDL_SCANCODE_E] || (app.hero_touch_btn & 1)) in.buttons |= HERO_IN_WHEEL;
  if ((pad & (SNES_PAD_L | SNES_PAD_R)) || k[SDL_SCANCODE_Q] || (app.hero_touch_btn & 4)) in.buttons |= HERO_IN_SWITCH;   /* (the builder's other piece, a mage's next power) */
  if (k[SDL_SCANCODE_1]) in.buttons |= HERO_IN_POWER1;   /* (a mage's powers) */
  if (k[SDL_SCANCODE_2]) in.buttons |= HERO_IN_POWER2;
  if (k[SDL_SCANCODE_3]) in.buttons |= HERO_IN_POWER3;
  if (app.pad) {
    if (SDL_GetGamepadAxis(app.pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 12000) in.buttons |= HERO_IN_ATTACK;
    if (SDL_GetGamepadAxis(app.pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 12000) in.buttons |= HERO_IN_SPECIAL;
  }
  int tx = app.hero_touch[0][0], ty = app.hero_touch[0][1];   /* the touch screen's left stick */
  if (tx < -40) in.buttons |= HERO_IN_LEFT;
  if (tx > 40) in.buttons |= HERO_IN_RIGHT;
  if (ty < -64) in.buttons |= HERO_IN_UP | HERO_IN_JUMP;
  if (ty > 64) in.buttons |= HERO_IN_DOWN | HERO_IN_DROP;
  in.buttons |= app.hero_btn_latch;
  return in;
}

/* the right stick read as gestures: the touch screen's while a finger is on
 * it, else a gamepad's */
static void hero_stick_xy(int8_t *x, int8_t *y) {
  *x = app.hero_touch[1][0]; *y = app.hero_touch[1][1];
  if ((*x || *y) || !app.pad) return;
  int ax = SDL_GetGamepadAxis(app.pad, SDL_GAMEPAD_AXIS_RIGHTX) / 256, ay = SDL_GetGamepadAxis(app.pad, SDL_GAMEPAD_AXIS_RIGHTY) / 256;
  *x = (int8_t)(ax < -127 ? -127 : ax > 127 ? 127 : ax);
  *y = (int8_t)(ay < -127 ? -127 : ay > 127 ? 127 : ay);
}

/* the menu keys, held: arrows / WASD / the d-pad; Enter, Space, the pad's
 * south button or Start = OK; Esc or the pad's Back (and, on the set-up
 * screen, its east button) = back. In a match only back counts (not Start:
 * held from starting the match, it would end it at once). */
static uint8_t hero_menu_keys(void) {
  const bool *k = SDL_GetKeyboardState(NULL);
  uint16_t p = gamepad_buttons() | app.touch_buttons;
  bool match = hero_app_screen(app.hero) == HERO_SCREEN_MATCH;
  bool pad_back = app.pad && SDL_GetGamepadButton(app.pad, SDL_GAMEPAD_BUTTON_BACK);
  uint8_t m = app.hero_menu_latch;
  if (k[SDL_SCANCODE_ESCAPE] || pad_back || (app.hero_touch_btn & 2) || (!match && (p & SNES_PAD_A))) m |= HERO_MENU_BACK;
  if (match) return m & HERO_MENU_BACK;
  if (k[SDL_SCANCODE_UP] || k[SDL_SCANCODE_W] || (p & SNES_PAD_UP)) m |= HERO_MENU_UP;
  if (k[SDL_SCANCODE_DOWN] || k[SDL_SCANCODE_S] || (p & SNES_PAD_DOWN)) m |= HERO_MENU_DOWN;
  if (k[SDL_SCANCODE_LEFT] || k[SDL_SCANCODE_A] || (p & SNES_PAD_LEFT)) m |= HERO_MENU_LEFT;
  if (k[SDL_SCANCODE_RIGHT] || k[SDL_SCANCODE_D] || (p & SNES_PAD_RIGHT)) m |= HERO_MENU_RIGHT;
  if ((k[SDL_SCANCODE_RETURN] && !(SDL_GetModState() & SDL_KMOD_ALT)) || k[SDL_SCANCODE_KP_ENTER] || k[SDL_SCANCODE_SPACE] ||
      (p & (SNES_PAD_B | SNES_PAD_START)))
    m |= HERO_MENU_OK;
  return m;
}

/* steps at 60 a second, and the sound on real time; false: Quit was chosen */
static bool hero_iterate(void) {
  uint64_t now = SDL_GetTicksNS();
  double dt = (now - app.last_ticks) / 1e9;
  app.last_ticks = now;
  if (dt > 0.1) dt = 0.1;
  app.hero_acc += dt * HERO_STEP_RATE;
  int steps = (int)app.hero_acc;
  app.hero_acc -= steps;
  if (steps > 6) steps = 6;
  for (int i = 0; i < steps; i++) {
    HeroAppInput in;
    memset(&in, 0, sizeof in);
    in.player = hero_input();
    in.menu = hero_menu_keys();
    in.pointer_on = app.hero_ptr_on;
    in.pointer_x = (int16_t)app.hero_ptr_x;
    in.pointer_y = (int16_t)app.hero_ptr_y;
    in.pointer_down = app.hero_ptr_down || app.hero_ptr_clicked;
    in.pointer_right = app.hero_ptr_right || app.hero_ptr_rclicked;
    hero_stick_xy(&in.stick_x, &in.stick_y);
    /* (a finger lifted goes away at once, the page sending its leave with its
     * release: the pointer stays until a step has seen it up, or a tap would
     * never count) */
    if (app.hero_ptr_leave && !in.pointer_down && !in.pointer_right) app.hero_ptr_on = app.hero_ptr_leave = false;
    app.hero_ptr_clicked = app.hero_ptr_rclicked = false;   /* (a click shorter than a step still counts) */
    app.hero_menu_latch = 0;
    app.hero_btn_latch = 0;
    hero_app_step(app.hero, &in);
    if (hero_app_quit(app.hero)) return false;
  }
  app.sample_acc += dt * HERO_AUDIO_RATE;
  int n = (int)app.sample_acc;
  app.sample_acc -= n;
  hero_app_audio_run(app.hero, n);
  int16_t buf[2048 * 2];
  int got;
  while ((got = hero_app_audio_read(app.hero, buf, 2048)) > 0)
    if (app.audio && SDL_GetAudioStreamQueued(app.audio) < HERO_AUDIO_RATE * 4 / 10) SDL_PutAudioStreamData(app.audio, buf, got * 4);
  return true;
}

/* the pointer at output pixels (the canvas's on the web) -> the view's */
static void hero_pointer_at(float px, float py) {
  const SDL_FRect *d = &app.hero_dst;
  if (d->w <= 0 || d->h <= 0) return;
  app.hero_ptr_x = (int)SDL_floorf((px - d->x) * (float)app.hero_tw / d->w);
  app.hero_ptr_y = (int)SDL_floorf((py - d->y) * (float)app.hero_th / d->h);
  app.hero_ptr_on = app.hero_ptr_x >= 0 && app.hero_ptr_y >= 0 && app.hero_ptr_x < app.hero_tw && app.hero_ptr_y < app.hero_th;
}

#ifndef __EMSCRIPTEN__
/* window pixels (events) -> output pixels */
static void hero_pointer(float wx, float wy) {
  int ww = 0, wh = 0, ow = 0, oh = 0;
  SDL_GetWindowSize(app.window, &ww, &wh);
  SDL_GetRenderOutputSize(app.renderer, &ow, &oh);
  hero_pointer_at(ww > 0 ? wx * (float)ow / (float)ww : wx, wh > 0 ? wy * (float)oh / (float)wh : wy);
}
#endif

static void hero_draw(void) {
#ifndef __EMSCRIPTEN__
  {                                    /* the crosshair stands in for the system cursor in a match */
    bool hide = app.hero_ptr_on && hero_app_screen(app.hero) == HERO_SCREEN_MATCH;
    if (hide != !SDL_CursorVisible()) { if (hide) SDL_HideCursor(); else SDL_ShowCursor(); }
  }
#endif
  int w, h;
  SDL_GetRenderOutputSize(app.renderer, &w, &h);
  if (w <= 0 || h <= 0) return;
  zoom_step(0.016);
  int vh = (int)SDL_lroundf(224.0f / (app.zoom > 0.1f ? app.zoom : 1.0f));
  if (vh < 64) vh = 64;
  if (vh > 512) vh = 512;
  int vw = (int)SDL_lroundf((float)vh * (float)w / (float)h);
  if (vw > 2048) vw = 2048;
  if (vw != app.hero_tw || vh != app.hero_th || !app.hero_tex) {
    if (app.hero_tex) SDL_DestroyTexture(app.hero_tex);
    free(app.hero_px);
    app.hero_tex = SDL_CreateTexture(app.renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, vw, vh);
    app.hero_px = malloc((size_t)vw * (size_t)vh * 4);
    if (!app.hero_tex || !app.hero_px) return;
    SDL_SetTextureScaleMode(app.hero_tex, SDL_SCALEMODE_NEAREST);
    app.hero_tw = vw; app.hero_th = vh;
  }
  hero_app_render(app.hero, app.hero_px, vw, vh, vw);
  SDL_UpdateTexture(app.hero_tex, NULL, app.hero_px, vw * 4);
  float sc = (float)h / (float)vh;
  app.hero_dst = (SDL_FRect){ ((float)w - (float)vw * sc) / 2, 0, (float)vw * sc, (float)h };
  SDL_RenderTexture(app.renderer, app.hero_tex, NULL, &app.hero_dst);
}

/* hero mode's events (the window's own, quitting, below) */
static void hero_event(const SDL_Event *e) {
  switch (e->type) {
  case SDL_EVENT_KEY_DOWN:
    if (e->key.repeat) break;
    if (e->key.scancode == SDL_SCANCODE_F11 || (e->key.scancode == SDL_SCANCODE_RETURN && (e->key.mod & SDL_KMOD_ALT))) {
      SDL_SetWindowFullscreen(app.window, !(SDL_GetWindowFlags(app.window) & SDL_WINDOW_FULLSCREEN));
      settings_save();
      break;
    }
    app.hero_menu_latch |= hero_key_menu(e->key.scancode);
    if (e->key.scancode == SDL_SCANCODE_SPACE) app.hero_btn_latch |= HERO_IN_JUMP;
    if (e->key.scancode == SDL_SCANCODE_W || e->key.scancode == SDL_SCANCODE_UP) app.hero_btn_latch |= HERO_IN_UP | HERO_IN_JUMP;
    if (e->key.scancode == SDL_SCANCODE_J) app.hero_btn_latch |= HERO_IN_ATTACK;
    if (e->key.scancode == SDL_SCANCODE_K) app.hero_btn_latch |= HERO_IN_SPECIAL;
    if (e->key.scancode == SDL_SCANCODE_E) app.hero_btn_latch |= HERO_IN_WHEEL;
    if (e->key.scancode == SDL_SCANCODE_Q) app.hero_btn_latch |= HERO_IN_SWITCH;
    if (e->key.scancode == SDL_SCANCODE_1) app.hero_btn_latch |= HERO_IN_POWER1;
    if (e->key.scancode == SDL_SCANCODE_2) app.hero_btn_latch |= HERO_IN_POWER2;
    if (e->key.scancode == SDL_SCANCODE_3) app.hero_btn_latch |= HERO_IN_POWER3;
    if (e->key.scancode == SDL_SCANCODE_EQUALS || e->key.scancode == SDL_SCANCODE_KP_PLUS) zoom_by(1.25f);
    if (e->key.scancode == SDL_SCANCODE_MINUS || e->key.scancode == SDL_SCANCODE_KP_MINUS) zoom_by(0.8f);
    if (e->key.scancode == SDL_SCANCODE_0 || e->key.scancode == SDL_SCANCODE_KP_0) app.zoom_target = 1.0f;
    break;
  case SDL_EVENT_MOUSE_WHEEL:
    if (e->wheel.y != 0) zoom_by(SDL_powf(1.15f, e->wheel.y));
    break;
#ifndef __EMSCRIPTEN__                           /* (the page sends the pointer: kaw_web_hero_pointer) */
  case SDL_EVENT_MOUSE_MOTION:
    hero_pointer(e->motion.x, e->motion.y);
    break;
  case SDL_EVENT_MOUSE_BUTTON_DOWN:
    hero_pointer(e->button.x, e->button.y);
    if (e->button.button == SDL_BUTTON_LEFT) app.hero_ptr_down = app.hero_ptr_clicked = true;
    if (e->button.button == SDL_BUTTON_RIGHT) app.hero_ptr_right = app.hero_ptr_rclicked = true;
    if (e->button.button == SDL_BUTTON_MIDDLE) app.hero_btn_latch |= HERO_IN_SWITCH;
    break;
  case SDL_EVENT_MOUSE_BUTTON_UP:
    hero_pointer(e->button.x, e->button.y);
    if (e->button.button == SDL_BUTTON_LEFT) app.hero_ptr_down = false;
    if (e->button.button == SDL_BUTTON_RIGHT) app.hero_ptr_right = false;
    break;
  case SDL_EVENT_WINDOW_MOUSE_LEAVE:
    app.hero_ptr_on = app.hero_ptr_down = app.hero_ptr_right = false;
    break;
#endif
  default: break;
  }
}

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE int kaw_web_hero_screen(void) { return app.hero ? (int)hero_app_screen(app.hero) : -1; }   /* tests */
EMSCRIPTEN_KEEPALIVE int kaw_web_hero_steps(void) { return app.hero && hero_app_screen(app.hero) == HERO_SCREEN_MATCH ? (int)hero_app_match_steps(app.hero) : -1; }
/* the local hero (tests, the touch screen's buttons): k = 0 his aim's x, 1 its y (256 long), 2 his action (1
 * slashing, 2 drawing his bow, 3 lunging, ...), 3 his health, 4 his x (map pixels), 5 his role; -9999 out of a match */
EMSCRIPTEN_KEEPALIVE int kaw_web_hero_local(int k) {
  int v[6];
  if (!app.hero || !hero_app_local(app.hero, &v[0], &v[1], &v[2], &v[3], &v[4]) || k < 0 || k > 5) return -9999;
  v[5] = hero_app_local_role(app.hero);
  return v[k];
}
EMSCRIPTEN_KEEPALIVE int kaw_web_hero_actor_x(int i) { return app.hero ? hero_app_actor_x(app.hero, i) : -1; }   /* tests: the AI players move */
/* the touch screen's sticks (the page draws them): which 0 moves, 1 attacks; x, y -127..127 (y down), 0, 0 let go.
 * which 2: its buttons held, x = 1 the role wheel | 2 back | 4 the builder's other piece */
EMSCRIPTEN_KEEPALIVE void kaw_web_hero_stick(int which, int x, int y) {
  if (which == 2) {
    uint8_t press = (uint8_t)(x & ~app.hero_touch_btn);
    if (press & 1) app.hero_btn_latch |= HERO_IN_WHEEL;     /* (a tap shorter than a step) */
    if (press & 2) app.hero_menu_latch |= HERO_MENU_BACK;
    if (press & 4) app.hero_btn_latch |= HERO_IN_SWITCH;
    app.hero_touch_btn = (uint8_t)(x & 7);
    return;
  }
  if (which < 0 || which > 1) return;
  app.hero_touch[which][0] = (int8_t)(x < -127 ? -127 : x > 127 ? 127 : x);
  app.hero_touch[which][1] = (int8_t)(y < -127 ? -127 : y > 127 ? 127 : y);
}
/* the pointer over the canvas (canvas pixels): state 0 moved, 1 pressed, 2 released, 3 gone (a finger lifted off),
 * 4 the right button pressed, 5 released */
EMSCRIPTEN_KEEPALIVE void kaw_web_hero_pointer(int x, int y, int state) {
  if (!app.hero) return;
  hero_pointer_at((float)x, (float)y);
  if (state != 3) app.hero_ptr_leave = false;
  if (state == 1) app.hero_ptr_down = app.hero_ptr_clicked = true;
  if (state == 2 || state == 3) app.hero_ptr_down = false;
  if (state == 3) { app.hero_ptr_right = false; app.hero_ptr_leave = true; }   /* (off after the next step) */
  if (state == 4) app.hero_ptr_right = app.hero_ptr_rclicked = true;
  if (state == 5) app.hero_ptr_right = false;
  if (state == 6) app.hero_btn_latch |= HERO_IN_SWITCH;   /* (the middle button: the builder's other piece, a mage's next power) */
}
/* the game to run, before starting: 0 the enhanced game, 1 faithful, 2 hero mode */
EMSCRIPTEN_KEEPALIVE void kaw_web_set_mode(int m) { if (!app.running && !app.hero) { app.faithful = m == 1; app.hero_mode = m == 2; } }
#endif

static void install_menus(void) {
  static const KawFrontend fe = { NULL, fe_get, fe_set, fe_key_name, fe_capture, fe_capturing, fe_reset_keys };
  static const KawSaveHost saves = { NULL, save_store, save_fetch, NULL };
  kaw_save_set_host(&saves);
  kaw_menus_install(app.snes, &fe);
#ifdef __EMSCRIPTEN__
  static const KawEditorHost host = { NULL, host_store, host_fetch, host_download, host_upload };
#else
  if (!pending_lock) pending_lock = SDL_CreateMutex();
  static const KawEditorHost host = { NULL, host_store, host_fetch, NULL, host_upload };
#endif
  kaw_editor_install(app.snes, &host);
}

/* a key pressed while the Keys screen waits for one */
static void capture_key(SDL_Scancode sc) {
  if (sc == SDL_SCANCODE_ESCAPE) { app.capture_key = -1; return; }
  /* keys the front end uses itself can't be mapped */
  if ((sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F12) || sc == SDL_SCANCODE_TAB) return;
  int k = app.capture_key;
  for (int i = 0; i < KAW_KEY_COUNT; i++)
    if (i != k && app.keys[i] == sc) app.keys[i] = app.keys[k];   /* swap with the row that had it */
  app.keys[k] = sc;
  app.capture_key = -1;
  settings_save();
}

/* ---- SDL callbacks ---- */

SDL_AppResult SDL_AppInit(void **appstate, int argc, char *argv[]) {
  (void)appstate;
  SDL_SetAppMetadata("King Arthur's World", "0.2", "kaw");
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
    SDL_Log("SDL_Init failed: %s", SDL_GetError());
    return SDL_APP_FAILURE;
  }
  if (!SDL_CreateWindowAndRenderer("King Arthur's World", 256 * 3 * 8 / 7, SNES_HEIGHT_MAX * 3,
                                   SDL_WINDOW_RESIZABLE, &app.window, &app.renderer)) {
    SDL_Log("window failed: %s", SDL_GetError());
    return SDL_APP_FAILURE;
  }
  SDL_SetRenderVSync(app.renderer, 1);
  app.texture = SDL_CreateTexture(app.renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING,
                                  TEX_W, SNES_HEIGHT_MAX);
  SDL_SetTextureScaleMode(app.texture, SDL_SCALEMODE_NEAREST);

  SDL_AudioSpec spec = { SDL_AUDIO_S16, 2, SNES_AUDIO_RATE };
  app.audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
  if (app.audio) SDL_ResumeAudioStreamDevice(app.audio);
  else SDL_Log("no audio: %s", SDL_GetError());

  app.snes = snes_create();
  /* translated game code: on by default; KAW_NATIVE=off runs only the original
   * code (faithful reference), KAW_NATIVE=verify checks every call */
  kaw_install_natives(app.snes);
  {
    const char *m = SDL_getenv("KAW_NATIVE");
    snes_set_native_mode(app.snes, (m && !SDL_strcmp(m, "off")) ? SNES_NATIVE_OFF :
                                   (m && !SDL_strcmp(m, "verify")) ? SNES_NATIVE_VERIFY : SNES_NATIVE_ON);
  }
  app.speed = 1.0;
  app.music_normal = true;
  app.wide = WIDE_FIT;
  app.zoom = app.zoom_target = 1.0f;
  app.capture_key = -1;
  SDL_memcpy(app.keys, DEFAULT_KEYS, sizeof app.keys);
  settings_load();
  app.mouse_speed = SDL_getenv("KAW_MOUSE_SPEED") ? (float)SDL_atof(SDL_getenv("KAW_MOUSE_SPEED")) : 1.0f;
  if (app.mouse_speed <= 0) app.mouse_speed = 1.0f;
  if (SDL_getenv("KAW_ZOOM")) app.zoom = app.zoom_target = SDL_atof(SDL_getenv("KAW_ZOOM"));   /* testing aid */
  app.view = SDL_malloc((size_t)VIEW_W * VIEW_H * 4);
  app.world = SDL_CreateTexture(app.renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, VIEW_W, VIEW_H);
  app.hud = SDL_CreateTexture(app.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, SNES_WIDTH, HUD_H);
  SDL_SetTextureScaleMode(app.world, SDL_SCALEMODE_NEAREST);
  SDL_SetTextureScaleMode(app.hud, SDL_SCALEMODE_NEAREST);
  SDL_SetTextureBlendMode(app.hud, SDL_BLENDMODE_BLEND);
  {
    const char *wv = SDL_getenv("KAW_WIDE");
    if (wv) app.wide = !SDL_strcmp(wv, "off") ? WIDE_OFF : !SDL_strcmp(wv, "fit") ? WIDE_FIT : SDL_atoi(wv);
  }
  if (SDL_getenv("KAW_SPEED")) app.speed = SDL_atof(SDL_getenv("KAW_SPEED"));   /* testing aid */
  snprintf(app.status, sizeof app.status, "Choose your King Arthur's World (USA) ROM");
#ifndef __EMSCRIPTEN__
  const char *rom_arg = NULL;
  for (int i = 1; i < argc; i++) {
    if (!SDL_strcmp(argv[i], "--faithful")) app.faithful = true;
    else if (!SDL_strcmp(argv[i], "--hero")) app.hero_mode = true;
    else rom_arg = argv[i];
  }
  if (start_fullscreen && !app.faithful) SDL_SetWindowFullscreen(app.window, true);
  if (rom_arg) {
    load_rom_file(rom_arg);
  } else {
    static const SDL_DialogFileFilter filters[] = { { "SNES ROM", "sfc;smc" }, { "All files", "*" } };
    SDL_ShowOpenFileDialog(on_file_chosen, NULL, app.window, filters, 2, NULL, false);
  }
#else
  (void)argc; (void)argv;
  EM_ASM({ if (Module.kawReady) Module.kawReady(); });
#endif
  return SDL_APP_CONTINUE;
}

static void zoom_by(float f) {
  if (app.faithful) return;
  float z = app.zoom_target * f;
  app.zoom_target = z < ZOOM_MIN ? ZOOM_MIN : z > ZOOM_MAX ? ZOOM_MAX : z;
  if (SDL_fabsf(app.zoom_target - 1.0f) < 0.03f) app.zoom_target = 1.0f;   /* snap to normal */
}

/* Eases the zoom and the camera; true when the zoomed view is to be drawn. */
static bool zoom_step(double dt) {
  float lz = SDL_logf(app.zoom), lt = SDL_logf(app.zoom_target);
  lz += (lt - lz) * (float)(1.0 - SDL_exp(-dt * 12.0));
  app.zoom = SDL_fabsf(lz - lt) < 0.002f ? app.zoom_target : SDL_expf(lz);
  if (!kaw_zoom_ready(app.snes)) { app.cam_valid = false; return false; }
  int cx, cy;
  kaw_zoom_camera(app.snes, &cx, &cy);
  /* the game's camera moves in steps at 30 frames a second: follow it smoothly */
  double tx = cx, ty = cy;
  if (!app.cam_valid || SDL_fabs(tx - app.cam_x) > 96 || SDL_fabs(ty - app.cam_y) > 96) {
    app.cam_x = tx; app.cam_y = ty; app.cam_valid = true;
  } else {
    double a = 1.0 - SDL_exp(-dt * 18.0);
    app.cam_x += (tx - app.cam_x) * a;
    app.cam_y += (ty - app.cam_y) * a;
  }
  return true;           /* in gameplay the view is drawn this way at every zoom */
}

/* The zoomed view inside the frame rectangle `fr` (where the normal picture
 * would be): the world from kaw_zoom_render_world, scaled sharp (nearest to
 * a whole multiple, then linear), and the status bar on top at normal size. */
static void draw_zoomed(SDL_FRect fr, float par, bool hud) {
  float s1 = fr.h / SNES_HEIGHT_MAX;                 /* screen pixels per game pixel at zoom 1 */
  float sv = s1 * app.zoom, sh = sv * par;
  /* where the view goes (the followed point stays put, kept inside the level) */
  double fw = fr.w / (s1 * par), gx0, gy0;
  kaw_zoom_view(app.snes, app.zoom, app.cam_x, app.cam_y, fw, &gx0, &gy0);
  kaw_mouse_view(app.snes, true, gx0, gy0, app.zoom, fw);   /* the pointer goes anywhere in it */
  app.view_on = true; app.view_gx0 = gx0; app.view_gy0 = gy0;
  double gx1 = gx0 + fr.w / sh, gy1 = gy0 + fr.h / sv;
  int ix0 = (int)SDL_floor(gx0), iy0 = (int)SDL_floor(gy0);
  int iw = (int)SDL_ceil(gx1) - ix0, ih = (int)SDL_ceil(gy1) - iy0;
  if (iw > VIEW_W) iw = VIEW_W;
  if (ih > VIEW_H) ih = VIEW_H;
  kaw_zoom_render_world(app.snes, ix0, iy0 + 1, iw, ih, app.view, VIEW_W);
  SDL_Rect area = { 0, 0, iw, ih };
  SDL_UpdateTexture(app.world, &area, app.view, VIEW_W * 4);
  SDL_FRect src = { (float)(gx0 - ix0), (float)(gy0 - iy0), (float)(gx1 - gx0), (float)(gy1 - gy0) };

  /* sharp scaling: nearest up to k times, then linear for the rest */
  int k = (int)SDL_floorf(sv < sh ? sv : sh);
  if (k > 4) k = 4;
  if (k >= 2 && iw * k <= 4096 && ih * k <= 4096) {
    if (!app.world_big || app.world_big_w < iw * k || app.world_big_h < ih * k) {
      if (app.world_big) SDL_DestroyTexture(app.world_big);
      app.world_big_w = iw * k > 1024 ? iw * k : 1024;
      app.world_big_h = ih * k > 512 ? ih * k : 512;
      app.world_big = SDL_CreateTexture(app.renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_TARGET,
                                        app.world_big_w, app.world_big_h);
      SDL_SetTextureScaleMode(app.world_big, SDL_SCALEMODE_LINEAR);
    }
    SDL_SetRenderTarget(app.renderer, app.world_big);
    SDL_FRect up_src = { 0, 0, (float)iw, (float)ih }, up_dst = { 0, 0, (float)(iw * k), (float)(ih * k) };
    SDL_RenderTexture(app.renderer, app.world, &up_src, &up_dst);
    SDL_SetRenderTarget(app.renderer, NULL);
    SDL_FRect big = { src.x * k, src.y * k, src.w * k, src.h * k };
    SDL_RenderTexture(app.renderer, app.world_big, &big, &fr);
  } else {
    SDL_SetTextureScaleMode(app.world, SDL_SCALEMODE_LINEAR);
    SDL_RenderTexture(app.renderer, app.world, &src, &fr);
    SDL_SetTextureScaleMode(app.world, SDL_SCALEMODE_NEAREST);
  }

  if (!hud) return;                              /* (the level editor: the play area only) */
  /* status bar: its top edge (with the play area showing through) and the rest
   * of it from the normal frame, at the size it has at zoom 1 */
  memset(app.hud_px, 0, sizeof app.hud_px);
  kaw_zoom_render_hud_top(app.snes, app.hud_px, SNES_WIDTH);
  const uint32_t *fb = snes_framebuffer(app.snes);
  for (int y = KAW_HUD_SPLIT; y <= SNES_HEIGHT_MAX; y++)
    for (int x = 0; x < SNES_WIDTH; x++)
      app.hud_px[(y - KAW_HUD_TOP) * SNES_WIDTH + x] = fb[(y - 1) * SNES_WIDTH + x] | 0xFF000000u;
  SDL_UpdateTexture(app.hud, NULL, app.hud_px, SNES_WIDTH * 4);
  float hw = SNES_WIDTH * s1 * par;
  SDL_FRect hd = { fr.x + (fr.w - hw) / 2, fr.y + (KAW_HUD_TOP - 1) * s1, hw, HUD_H * s1 };
  SDL_RenderTexture(app.renderer, app.hud, NULL, &hd);
}

/* Mouse & keyboard: the order in progress, on top of the picture: a dotted
 * path from the leader's feet to the point that was clicked (the dots move
 * towards it), and a ring with a dot there. Points come as the game's screen
 * coordinates (kaw_rts_orders); through the view (zoom) to the window. Only
 * above the status bar. */
static void draw_order_one(SDL_FRect fr, float par, const int pts[2][2], int kind) {
  float s1 = fr.h / SNES_HEIGHT_MAX;
  double fw = fr.w / (s1 * par), z = app.view_on ? app.zoom : 1.0;
  float p[2][2];
  for (int i = 0; i < 2; i++) {
    double fx, fy;
    if (app.view_on) { fx = (pts[i][0] - app.view_gx0) * z; fy = (pts[i][1] - app.view_gy0) * z; }
    else { fx = pts[i][0] + (fw - SNES_WIDTH) / 2; fy = pts[i][1]; }
    p[i][0] = fr.x + (float)(fx * s1 * par);
    p[i][1] = fr.y + (float)(fy * s1);
  }
  SDL_Rect clip = { (int)fr.x, (int)fr.y, (int)fr.w + 1, (int)((KAW_HUD_TOP - 1) * s1) };
  SDL_SetRenderClipRect(app.renderer, &clip);
  SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_BLEND);
  float dot = SDL_max(2.5f, s1 * 1.35f), edge = SDL_max(1.0f, s1 * 0.45f);
  float spacing = s1 * 3.8f;
  float run = spacing * (float)((SDL_GetTicks() / 70) % 8) / 8.0f;        /* the dots march towards the target */
  float dx = p[1][0] - p[0][0], dy = p[1][1] - p[0][1], len = SDL_sqrtf(dx * dx + dy * dy);
  float r = s1 * (5.5f + 0.8f * SDL_sinf((float)SDL_GetTicks() / 140.0f));      /* the ring pulses */
  if (kind == 2) {                                        /* a refused order: a red cross */
    float a = s1 * 5;
    for (int pass = 0; pass < 2; pass++) {
      if (pass == 0) SDL_SetRenderDrawColor(app.renderer, 15, 15, 15, 210);
      else SDL_SetRenderDrawColor(app.renderer, 235, 60, 50, 255);
      float grow = pass == 0 ? edge : 0;
      for (float t = -a; t <= a; t += dot * 0.6f)
        for (int k = -1; k <= 1; k += 2) {
          SDL_FRect d = { p[1][0] + t - dot / 2 - grow, p[1][1] + k * t - dot / 2 - grow, dot + 2 * grow, dot + 2 * grow };
          SDL_RenderFillRect(app.renderer, &d);
        }
    }
    SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderClipRect(app.renderer, NULL);
    return;
  }
  if (kind != 1) r = 0;                                   /* (the ring only at the end of the route) */
  for (int pass = 0; pass < 2; pass++) {                  /* outlines, then the dots on top */
    if (pass == 0) SDL_SetRenderDrawColor(app.renderer, 15, 15, 15, 210);
    else SDL_SetRenderDrawColor(app.renderer, 255, 236, 90, 255);
    float grow = pass == 0 ? edge : 0;
    SDL_FRect d;
    for (float t = run; t < len - r * 0.6f; t += spacing) {                     /* the path */
      float x = p[0][0] + dx * t / len, y = p[0][1] + dy * t / len;
      d = (SDL_FRect){ x - dot / 2 - grow, y - dot / 2 - grow, dot + 2 * grow, dot + 2 * grow };
      SDL_RenderFillRect(app.renderer, &d);
    }
    for (int k = 0; k < 16 && kind == 1; k++) {                                 /* the ring */
      float a = (float)k * 6.2831853f / 16;
      float x = p[1][0] + SDL_cosf(a) * r, y = p[1][1] + SDL_sinf(a) * r;
      d = (SDL_FRect){ x - dot / 2 - grow, y - dot / 2 - grow, dot + 2 * grow, dot + 2 * grow };
      SDL_RenderFillRect(app.renderer, &d);
    }
    if (kind == 1) {                                                            /* the centre */
      d = (SDL_FRect){ p[1][0] - dot - grow, p[1][1] - dot - grow, 2 * dot + 2 * grow, 2 * dot + 2 * grow };
      SDL_RenderFillRect(app.renderer, &d);
    }
  }
  SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_NONE);
  SDL_SetRenderClipRect(app.renderer, NULL);
}

static void draw_order(SDL_FRect fr, float par) {
  if (!app.running || !app.rts) return;
  int seg[64][5];
  int n = kaw_rts_orders(app.snes, seg, 64);
  for (int i = 0; i < n; i++) {
    const int pts[2][2] = { { seg[i][0], seg[i][1] }, { seg[i][2], seg[i][3] } };
    draw_order_one(fr, par, pts, seg[i][4]);
  }
}

/* a cross of squares (outlined) centred at cx, cy, arms a long */
static void draw_x(float cx, float cy, float a, float dot, float edge, Uint8 r, Uint8 g, Uint8 b) {
  SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_BLEND);
  for (int pass = 0; pass < 2; pass++) {
    if (pass == 0) SDL_SetRenderDrawColor(app.renderer, 15, 15, 15, 220);
    else SDL_SetRenderDrawColor(app.renderer, r, g, b, 255);
    float grow = pass == 0 ? edge : 0;
    for (float t = -a; t <= a; t += dot * 0.5f)
      for (int k = -1; k <= 1; k += 2) {
        SDL_FRect d = { cx + t - dot / 2 - grow, cy + k * t - dot / 2 - grow, dot + 2 * grow, dot + 2 * grow };
        SDL_RenderFillRect(app.renderer, &d);
      }
  }
  SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_NONE);
}

/* blood (blood.c): the drops and stains, through the view, above the status bar */
static void draw_blood(SDL_FRect fr, float par) {
  static KawBloodDot dots[3000];
  int n = app.running ? kaw_blood_dots(app.snes, dots, 3000) : 0;
  if (!n) return;
  static const Uint8 shade[4][3] = { { 176, 12, 14 }, { 204, 22, 20 }, { 138, 6, 10 }, { 226, 38, 30 } };
  float s1 = fr.h / SNES_HEIGHT_MAX;
  double fw = fr.w / (s1 * par), z = app.view_on ? app.zoom : 1.0;
  SDL_Rect clip = { (int)fr.x, (int)fr.y, (int)fr.w + 1, (int)((KAW_HUD_TOP - 1) * s1) };
  SDL_SetRenderClipRect(app.renderer, &clip);
  for (int i = 0; i < n; i++) {
    double fx, fy;
    if (app.view_on) { fx = (dots[i].x - app.view_gx0) * z; fy = (dots[i].y - app.view_gy0) * z; }
    else { fx = dots[i].x + (fw - SNES_WIDTH) / 2; fy = dots[i].y; }
    float w = (float)(dots[i].size * z * s1 * par), h = (float)(dots[i].size * z * s1);
    SDL_FRect d = { fr.x + (float)(fx * s1 * par), fr.y + (float)(fy * s1), w, h };
    if (d.x + w < fr.x || d.y + h < fr.y || d.x > fr.x + fr.w || d.y > fr.y + fr.h) continue;
    const Uint8 *c = shade[dots[i].shade & 3];
    SDL_SetRenderDrawColor(app.renderer, c[0], c[1], c[2], 255);
    SDL_RenderFillRect(app.renderer, &d);
  }
  SDL_SetRenderClipRect(app.renderer, NULL);
}

/* the builders' ghosts (build.c): what they'll build, under the pointer
 * (red where it can't be built) or where it was placed (fainter), through
 * the view like the blood */
static void draw_ghosts(SDL_FRect fr, float par) {
  static KawGhost gh[5];
  static SDL_Texture *tex[5];
  static int tex_w[5], tex_h[5];
  int n = app.running ? kaw_build_ghosts(app.snes, gh, 5) : 0;
  if (!n) return;
  float s1 = fr.h / SNES_HEIGHT_MAX;
  double fw = fr.w / (s1 * par), z = app.view_on ? app.zoom : 1.0;
  SDL_Rect clip = { (int)fr.x, (int)fr.y, (int)fr.w + 1, (int)((KAW_HUD_TOP - 1) * s1) };
  SDL_SetRenderClipRect(app.renderer, &clip);
  for (int i = 0; i < n; i++) {
    if (!tex[i] || tex_w[i] != gh[i].w || tex_h[i] != gh[i].h) {
      if (tex[i]) SDL_DestroyTexture(tex[i]);
      tex[i] = SDL_CreateTexture(app.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, gh[i].w, gh[i].h);
      if (!tex[i]) continue;
      tex_w[i] = gh[i].w; tex_h[i] = gh[i].h;
      SDL_SetTextureBlendMode(tex[i], SDL_BLENDMODE_BLEND);
      SDL_SetTextureScaleMode(tex[i], SDL_SCALEMODE_NEAREST);
    }
    SDL_UpdateTexture(tex[i], NULL, gh[i].px, gh[i].w * 4);
    double fx, fy;
    if (app.view_on) { fx = (gh[i].x - app.view_gx0) * z; fy = (gh[i].y - app.view_gy0) * z; }
    else { fx = gh[i].x + (fw - SNES_WIDTH) / 2; fy = gh[i].y; }
    SDL_FRect d = { fr.x + (float)(fx * s1 * par), fr.y + (float)(fy * s1), (float)(gh[i].w * z * s1 * par), (float)(gh[i].h * z * s1) };
    if (gh[i].state == 1) SDL_SetTextureColorMod(tex[i], 255, 70, 60);
    else SDL_SetTextureColorMod(tex[i], 255, 255, 255);
    SDL_SetTextureAlphaMod(tex[i], gh[i].state == 2 ? 100 : 165);
    SDL_RenderTexture(app.renderer, tex[i], NULL, &d);
  }
  SDL_SetRenderClipRect(app.renderer, NULL);
}

/* unit info (info.c): health bars over the units, each troop's size over its
 * head ("3/5"), through the view like the blood; the minimap at the frame's
 * top right with the view's frame on it */
static void draw_info(SDL_FRect fr, float par) {
  app.minimap_shown = false;
  if (!app.running) return;
  float s1 = fr.h / SNES_HEIGHT_MAX;
  double fw = fr.w / (s1 * par), z = app.view_on ? app.zoom : 1.0;
  SDL_Rect clip = { (int)fr.x, (int)fr.y, (int)fr.w + 1, (int)((KAW_HUD_TOP - 1) * s1) };
  SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_BLEND);
  static KawMark mk[256];
  int n = kaw_info_marks(app.snes, mk, 256);
  SDL_SetRenderClipRect(app.renderer, &clip);
  for (int pass = 0; pass < 2; pass++)                  /* (the bars, then the sizes over them) */
    for (int i = 0; i < n; i++) {
      if (mk[i].kind != pass) continue;
      double fx, fy;
      if (app.view_on) { fx = (mk[i].x - app.view_gx0) * z; fy = (mk[i].y - app.view_gy0) * z; }
      else { fx = mk[i].x + (fw - SNES_WIDTH) / 2; fy = mk[i].y; }
      float ux = fr.x + (float)(fx * s1 * par), uy = fr.y + (float)(fy * s1), k = (float)(z * s1);
      if (pass == 0) {
        float bw = SDL_max(12 * k * par, 14.0f), bh = SDL_max(1.6f * k, 3.0f);
        float bx = ux + 8 * k * par - bw / 2, by = uy - 3 * k - bh;
        SDL_FRect back = { bx - 1, by - 1, bw + 2, bh + 2 }, bar = { bx, by, bw * mk[i].a / 255.0f, bh };
        SDL_SetRenderDrawColor(app.renderer, 10, 10, 10, 190);
        SDL_RenderFillRect(app.renderer, &back);
        if (mk[i].b) {                                  /* the player's: green to yellow to red */
          float f = mk[i].a / 255.0f;
          SDL_SetRenderDrawColor(app.renderer, (Uint8)(f > 0.5f ? 510 * (1 - f) : 230), (Uint8)(f > 0.5f ? 220 : 440 * f), 40, 240);
        } else SDL_SetRenderDrawColor(app.renderer, 235, 60, 45, 240);
        SDL_RenderFillRect(app.renderer, &bar);
      } else {
        char t[16];
        SDL_snprintf(t, sizeof t, "%d/%d", mk[i].a, mk[i].b);
        float ch = SDL_max(6 * k, 11.0f), cw = ch * par;
        float tw = cw * (float)SDL_strlen(t), tx = ux + 8 * k * par - tw / 2, ty = uy - 5 * k - SDL_max(1.6f * k, 3.0f) - ch - 1;
        SDL_FRect back = { tx - 2, ty - 1, tw + 4, ch + 2 };
        SDL_SetRenderDrawColor(app.renderer, 10, 10, 10, 160);
        SDL_RenderFillRect(app.renderer, &back);
        SDL_SetRenderClipRect(app.renderer, NULL);
        SDL_SetRenderScale(app.renderer, cw / 8, ch / 8);
        SDL_SetRenderDrawColor(app.renderer, mk[i].a < mk[i].b ? 255 : 235, mk[i].a < mk[i].b ? 200 : 245, mk[i].a < mk[i].b ? 90 : 235, 255);
        SDL_RenderDebugText(app.renderer, tx / (cw / 8), ty / (ch / 8), t);
        SDL_SetRenderScale(app.renderer, 1, 1);
        SDL_SetRenderClipRect(app.renderer, &clip);
      }
    }
  SDL_SetRenderClipRect(app.renderer, NULL);
  /* the minimap */
  KawMinimap mm;
  if (editing() || !kaw_info_minimap(app.snes, &mm)) return;
  static SDL_Texture *tex;
  static int tw, th;
  if (!tex || tw != mm.w || th != mm.h) {
    if (tex) SDL_DestroyTexture(tex);
    tex = SDL_CreateTexture(app.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, mm.w, mm.h);
    if (!tex) return;
    tw = mm.w; th = mm.h;
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);
  }
  SDL_UpdateTexture(tex, NULL, mm.px, mm.w * 4);
  float gw = (float)kaw_info_minimap_width(fw);                 /* game pixels wide */
  float w = gw * s1 * par, h = gw * s1 * mm.h / mm.w, gap = SDL_max(4 * s1, 6.0f);
  SDL_FRect d = { fr.x + fr.w - w - gap, fr.y + gap, w, h };
  SDL_FRect border = { d.x - 2, d.y - 2, d.w + 4, d.h + 4 };
  SDL_SetRenderDrawColor(app.renderer, 10, 10, 10, 170);
  SDL_RenderFillRect(app.renderer, &border);
  SDL_RenderTexture(app.renderer, tex, NULL, &d);
  /* the view on it: the play area's map pixels */
  int cx, cy;
  kaw_picture_camera(app.snes, &cx, &cy);
  double vx0, vy0, vw, vh;
  if (app.view_on) { vx0 = app.view_gx0; vy0 = app.view_gy0; vw = fw / z; vh = (KAW_HUD_TOP - 1) / z; }
  else { vx0 = -(fw - SNES_WIDTH) / 2; vy0 = 0; vw = fw; vh = KAW_HUD_TOP - 1; }
  double mx0 = (vx0 + cx - 4) / 8 - mm.c0, my0 = (vy0 + cy) / 8 - mm.r0;
  SDL_FRect v = { d.x + (float)(mx0 / mm.w) * d.w, d.y + (float)(my0 / mm.h) * d.h, (float)(vw / 8 / mm.w) * d.w, (float)(vh / 8 / mm.h) * d.h };
  SDL_Rect mclip = { (int)d.x, (int)d.y, (int)d.w + 1, (int)d.h + 1 };
  SDL_SetRenderClipRect(app.renderer, &mclip);
  SDL_SetRenderDrawColor(app.renderer, 255, 255, 255, 220);
  SDL_RenderRect(app.renderer, &v);
  SDL_SetRenderClipRect(app.renderer, NULL);
  app.minimap_shown = true;
  app.minimap_rect = d; app.minimap_c0 = mm.c0; app.minimap_r0 = mm.r0; app.minimap_w = mm.w; app.minimap_h = mm.h;
}

/* the status bar box whose action the troop has chosen gets a red cross:
 * pressed again, it cancels the action (kaw_action_cancel_box). The status
 * bar is the frame's bottom 256 x 239 columns, centred; boxes 32 apart from
 * x 32, their middle at y 210 */
static void draw_cancel_cross(SDL_FRect fr, float par) {
  int box = app.running ? kaw_action_cancel_box(app.snes) : -1;
  if (box < 0) return;
  float s1 = fr.h / SNES_HEIGHT_MAX, sx = s1 * par;
  float cx = fr.x + (fr.w - SNES_WIDTH * sx) / 2 + (32 + 32 * box) * sx, cy = fr.y + (210 - 1) * s1;
  draw_x(cx, cy, 6.5f * s1, SDL_max(2.5f, 2.2f * s1), SDL_max(1.0f, 0.7f * s1), 235, 60, 50);
}

/* the speed buttons (mouse & keyboard, touch), at the frame's top left in a
 * level; the one held lit */
static void draw_speed_buttons(SDL_FRect fr) {
  app.speed_shown = app.running && app.rts && !editing() && kaw_in_level(app.snes) && kaw_menu_screen(app.snes) == -1;
  if (!app.speed_shown) return;
  float s1 = fr.h / SNES_HEIGHT_MAX;
  float h = SDL_max(12.0f * s1, 30.0f), w = h * 1.45f, gap = h * 0.22f;
  SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_BLEND);
  for (int i = 0; i < 3; i++) {
    SDL_FRect r = { fr.x + gap + i * (w + gap), fr.y + gap, w, h };
    app.speed_rect[i] = r;
    bool on = app.hold_speed == SPEED_HOLD[i];
    if (on) SDL_SetRenderDrawColor(app.renderer, 217, 164, 58, 230);
    else SDL_SetRenderDrawColor(app.renderer, 0, 0, 0, 150);
    SDL_RenderFillRect(app.renderer, &r);
    SDL_SetRenderDrawColor(app.renderer, 236, 230, 218, on ? 255 : 170);
    SDL_RenderRect(app.renderer, &r);
    char t[4] = { 'x', (char)('0' + SPEED_HOLD[i]), 0, 0 };
    float sc = h * 0.42f / 8;
    SDL_SetRenderScale(app.renderer, sc, sc);
    if (on) SDL_SetRenderDrawColor(app.renderer, 21, 19, 15, 255);
    else SDL_SetRenderDrawColor(app.renderer, 255, 236, 180, 255);
    SDL_RenderDebugText(app.renderer, (r.x + (w - 16 * sc) / 2) / sc, (r.y + (h - 8 * sc) / 2) / sc, t);
    SDL_SetRenderScale(app.renderer, 1, 1);
  }
  SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_NONE);
}

/* the level editor's panels (kaw_editor_ui: in the frame's game pixels) */
static SDL_Texture *editor_tex[64];
static int editor_tex_version[64];
static void draw_editor(SDL_FRect fr, float par) {
  static KawUiItem items[512];
  int n = kaw_editor_ui(app.snes, items, 512);
  float s1 = fr.h / SNES_HEIGHT_MAX, sx = s1 * par;
  SDL_Rect clip = { (int)fr.x, (int)fr.y, (int)fr.w + 1, (int)fr.h + 1 };
  SDL_SetRenderClipRect(app.renderer, &clip);
  SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_BLEND);
  for (int i = 0; i < n; i++) {
    const KawUiItem *it = &items[i];
    Uint8 a = (Uint8)(it->color >> 24), r = (Uint8)(it->color >> 16), g = (Uint8)(it->color >> 8), b = (Uint8)it->color;
    SDL_FRect d = { fr.x + it->x * sx, fr.y + it->y * s1, it->w * sx, it->h * s1 };
    switch (it->kind) {
    case KAW_UI_RECT:
      SDL_SetRenderDrawColor(app.renderer, r, g, b, a);
      SDL_RenderFillRect(app.renderer, &d);
      break;
    case KAW_UI_FRAME:
      SDL_SetRenderDrawColor(app.renderer, r, g, b, a);
      SDL_RenderRect(app.renderer, &d);
      if (s1 >= 3) { SDL_FRect d2 = { d.x + 1, d.y + 1, d.w - 2, d.h - 2 }; SDL_RenderRect(app.renderer, &d2); }
      break;
    case KAW_UI_TEXT: {
      float cw = it->w * sx / 8, ch = it->w * s1 / 8;   /* (the 8 x 8 font, scaled to the size asked) */
      if (d.x >= fr.x + fr.w || d.y >= fr.y + fr.h) break;
      SDL_SetRenderClipRect(app.renderer, NULL);        /* (the clip is in scaled coordinates) */
      SDL_SetRenderScale(app.renderer, cw, ch);
      SDL_SetRenderDrawColor(app.renderer, r, g, b, a);
      SDL_RenderDebugText(app.renderer, d.x / cw, d.y / ch, it->text);
      SDL_SetRenderScale(app.renderer, 1, 1);
      SDL_SetRenderClipRect(app.renderer, &clip);
      break;
    }
    case KAW_UI_IMAGE: {
      int w, h, version;
      const uint32_t *px = kaw_editor_image(it->image, &w, &h, &version);
      if (!px || it->image < 0 || it->image >= 64) break;
      if (!editor_tex[it->image] || editor_tex_version[it->image] != version) {
        if (editor_tex[it->image]) SDL_DestroyTexture(editor_tex[it->image]);
        editor_tex[it->image] = SDL_CreateTexture(app.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h);
        if (!editor_tex[it->image]) break;
        SDL_UpdateTexture(editor_tex[it->image], NULL, px, w * 4);
        SDL_SetTextureBlendMode(editor_tex[it->image], SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(editor_tex[it->image], SDL_SCALEMODE_NEAREST);
        editor_tex_version[it->image] = version;
      }
      SDL_SetTextureAlphaMod(editor_tex[it->image], a);
      SDL_RenderTexture(app.renderer, editor_tex[it->image], NULL, &d);
      break;
    }
    }
  }
  SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_NONE);
  SDL_SetRenderClipRect(app.renderer, NULL);
}

static void draw_message(SDL_FRect dst);
static void draw_frame(void) {
  SDL_SetRenderDrawColor(app.renderer, 0, 0, 0, 255);
  SDL_RenderClear(app.renderer);
  if (app.hero) {
    hero_draw();
    int w, h;
    SDL_GetRenderOutputSize(app.renderer, &w, &h);
    draw_message((SDL_FRect){ 0, 0, (float)w, (float)h });
  } else if (app.running) {
    int w, h;
    SDL_GetRenderOutputSize(app.renderer, &w, &h);
    /* the SNES image is shown at 4:3 (or with square pixels): a pixel is 7:6
     * wide. Widescreen adds as many columns as the window's shape allows. */
    float par = app.square_pixels ? 1.0f : 7.0f / 6.0f;
    int extra = app.wide;
    if (app.wide == WIDE_FIT && h > 0) extra = (int)SDL_ceilf(((float)w / (float)h * SNES_HEIGHT_MAX / par - SNES_WIDTH) / 2);
    if (extra < 0) extra = 0;
    if (extra > SNES_WIDE_MAX) extra = SNES_WIDE_MAX;
    if (extra != app.wide_applied) { kaw_wide_set(app.snes, extra); app.wide_applied = extra; }
    int fw;
    const uint32_t *fb = snes_wide_framebuffer(app.snes, &fw);
    SDL_Rect area = { 0, 0, fw, SNES_HEIGHT_MAX };
    SDL_UpdateTexture(app.texture, &area, fb, fw * 4);
    float aspect = (float)fw * par / SNES_HEIGHT_MAX;
    float dw = (float)w, dh = dw / aspect;
    if (dh > h) { dh = (float)h; dw = dh * aspect; }
    SDL_FRect dst = { (w - dw) / 2, (h - dh) / 2, dw, dh };
    SDL_FRect src = { 0, 0, (float)fw, SNES_HEIGHT_MAX };
    uint64_t now = SDL_GetTicksNS();
    static uint64_t last_draw;
    double ddt = last_draw ? (now - last_draw) / 1e9 : 0;
    last_draw = now;
    if (ddt > 0.1) ddt = 0.1;
    /* gameplay is drawn zoomable unless both widescreen and zoom are off
     * (then the original picture is shown as it is) */
    bool edit = editing();
    bool zoomed = zoom_step(ddt) && (edit || app.wide != WIDE_OFF || app.zoom != 1.0f || app.zoom_target != 1.0f || kaw_zoom_lifted(app.snes) > 0);
    if (zoomed) draw_zoomed(dst, par, !edit);
    else { SDL_RenderTexture(app.renderer, app.texture, &src, &dst); kaw_mouse_view(app.snes, false, 0, 0, 1, 0); app.view_on = false; }
    if (!edit) { draw_blood(dst, par); draw_info(dst, par); draw_ghosts(dst, par); draw_order(dst, par); draw_cancel_cross(dst, par); draw_speed_buttons(dst); }
    else {
      app.speed_shown = false; app.minimap_shown = false;
      kaw_editor_view(app.snes, app.view_on ? app.view_gx0 : 0, app.view_on ? app.view_gy0 : 0, app.view_on ? app.zoom : 0,
                      dst.w / (dst.h / SNES_HEIGHT_MAX * par));
      draw_editor(dst, par);
    }
    /* for the mouse: how big a game pixel is on screen (at zoom 1: over the
     * zoomed view the pointer moves in the frame, at the same speed whatever
     * the zoom) */
    app.game_px_y = dst.h / SNES_HEIGHT_MAX;
    app.game_px_x = app.game_px_y * par;
    app.frame = dst;
    app.frame_par = par;
    draw_message(dst);
    double sp = current_speed();
    if (sp != 1.0 || SDL_GetTicksNS() < app.notice_until) {
      char t[48];
      const char *suffix = (sp != 1.0 && !app.music_normal) ? " (all sped up)" : "";
      if (sp == 1.5) snprintf(t, sizeof t, "x1.5%s", suffix);
      else snprintf(t, sizeof t, "x%.0f%s", sp, suffix);
      SDL_SetRenderScale(app.renderer, 2, 2);
      SDL_SetRenderDrawColor(app.renderer, 0, 0, 0, 160);
      float below = app.speed_shown ? (app.speed_rect[0].y + app.speed_rect[0].h) / 2 : dst.y / 2;   /* (under the speed buttons) */
      SDL_FRect bg = { dst.x / 2 + 4, below + 4, 8.0f * (float)strlen(t) + 8, 16 };
      SDL_RenderFillRect(app.renderer, &bg);
      SDL_SetRenderDrawColor(app.renderer, 255, 220, 120, 255);
      SDL_RenderDebugText(app.renderer, bg.x + 4, bg.y + 4, t);
      SDL_SetRenderScale(app.renderer, 1, 1);
    }
  } else if (app.status[0]) {
    SDL_SetRenderDrawColor(app.renderer, 230, 200, 80, 255);
    SDL_SetRenderScale(app.renderer, 2, 2);
    SDL_RenderDebugText(app.renderer, 8, 8, app.status);
    SDL_SetRenderScale(app.renderer, 1, 1);
  }
  SDL_RenderPresent(app.renderer);
}

/* the on-screen message, at the bottom of `dst` */
static void draw_message(SDL_FRect dst) {
  if (!app.message[0] || SDL_GetTicksNS() >= app.message_until) return;
  SDL_SetRenderScale(app.renderer, 2, 2);
  float tw = 8.0f * (float)strlen(app.message) + 8;
  SDL_FRect bg = { (dst.x + dst.w / 2) / 2 - tw / 2, (dst.y + dst.h) / 2 - 24, tw, 16 };
  SDL_SetRenderDrawColor(app.renderer, 0, 0, 0, 180);
  SDL_RenderFillRect(app.renderer, &bg);
  SDL_SetRenderDrawColor(app.renderer, 255, 220, 120, 255);
  SDL_RenderDebugText(app.renderer, bg.x + 4, bg.y + 4, app.message);
  SDL_SetRenderScale(app.renderer, 1, 1);
}

/* Test hook: KAW_SCREENSHOT=frames:path.bmp saves the window after that many
 * emulated frames and exits. */
static SDL_AppResult maybe_screenshot(void) {
  static int want = -1;
  static char path[512];
  if (want == -1) {
    const char *e = SDL_getenv("KAW_SCREENSHOT");
    want = 0;
    if (e && SDL_strchr(e, ':')) { want = SDL_atoi(e); SDL_strlcpy(path, SDL_strchr(e, ':') + 1, sizeof path); }
  }
  if (want > 0 && app.running && app.frames_run >= (uint64_t)want) {
    SDL_Surface *shot = SDL_RenderReadPixels(app.renderer, NULL);
    if (shot) { SDL_SaveBMP(shot, path); SDL_DestroySurface(shot); }
    return SDL_APP_SUCCESS;
  }
  return SDL_APP_CONTINUE;
}

/* Drawing is most of the time a frame takes (the PPU's layers: docs/ROADMAP.md,
 * "Speed"), so the PPU draws only what will be shown: nothing in the frames
 * that run before the last one of this screen refresh (above x1); in the
 * last, the whole picture, or under the zoomed view (which draws the level
 * from the game's data) the status bar alone, and in the level editor (no
 * status bar) nothing. Same test as draw_frame's. */
static void draw_lines(bool shown) {
  if (!shown) { snes_set_draw_lines(app.snes, 1, 0); return; }
  bool edit = editing();
  bool zoomed = kaw_zoom_ready(app.snes) && (edit || app.wide != WIDE_OFF || app.zoom != 1.0f || app.zoom_target != 1.0f || kaw_zoom_lifted(app.snes) > 0);
  if (!zoomed) snes_set_draw_lines(app.snes, 1, SNES_HEIGHT_MAX);
  else if (edit) snes_set_draw_lines(app.snes, 1, 0);
  else snes_set_draw_lines(app.snes, KAW_HUD_SPLIT, SNES_HEIGHT_MAX);
}

/* Applies speed / music-mode changes to the core and the audio stream. */
static void apply_speed(void) {
  double sp = current_speed();
  if (sp == app.applied_speed && app.music_normal == app.applied_music_normal) return;
  bool decouple = sp != 1.0 && app.music_normal && !app.faithful;   /* (faithful: in step, for recordings) */
  snes_set_audio_decoupled(app.snes, decouple);
  /* "everything sped up": play the faster stream faster (and higher) */
  if (app.audio) SDL_SetAudioStreamFrequencyRatio(app.audio, decouple ? 1.0f : (float)sp);
  app.applied_speed = sp;
  app.applied_music_normal = app.music_normal;
}

static void pump_audio(void) {
  int16_t buf[2048 * 2];
  int n;
  while ((n = snes_audio_read(app.snes, buf, 2048)) > 0) {
    /* keep latency bounded: drop audio if more than ~100 ms (of output) is queued */
    if (app.audio && SDL_GetAudioStreamQueued(app.audio) < SNES_AUDIO_RATE * 4 / 10 * current_speed())
      SDL_PutAudioStreamData(app.audio, buf, n * 4);
  }
}

SDL_AppResult SDL_AppIterate(void *appstate) {
  (void)appstate;
  if (app.hero) { if (!hero_iterate()) return SDL_APP_SUCCESS; }
  else if (app.running) {
    apply_speed();
    uint64_t now = SDL_GetTicksNS();
    double dt = (now - app.last_ticks) / 1e9;
    app.last_ticks = now;
    if (dt > 0.1) dt = 0.1;                    /* after a stall, don't try to catch up */
    double sp = current_speed();
    app.frame_acc += dt * FRAME_RATE * sp;
    int frames = (int)app.frame_acc;
    app.frame_acc -= frames;
    if (frames > 12) frames = 12;
    for (int i = 0; i < frames; i++) {
      draw_lines(i == frames - 1);
      uint16_t pad = 0;
      if (editing()) snes_set_joypad(app.snes, 0, 0);          /* (the level editor: the game gets no input) */
      else if (!app.mouse_mode) snes_set_joypad(app.snes, 0, pad = keyboard_buttons() | gamepad_buttons() | app.touch_buttons);
      rts_frame_input();
      snes_run_frame(app.snes);
      rec_frame(pad);
      app.frames_run++;
      pump_audio();
    }
    update_cursor();
#ifndef __EMSCRIPTEN__
    open_pending_level();
    if (editing() && app.mouse_mode && !app.rts && SDL_GetWindowRelativeMouseMode(app.window)) capture_mouse(false);
#endif
    /* music at normal speed: the sound processor follows real time */
    if (snes_audio_decoupled_active(app.snes)) {
      app.sample_acc += dt * SNES_AUDIO_RATE;
      int n = (int)app.sample_acc;
      app.sample_acc -= n;
      snes_audio_run(app.snes, n);
      pump_audio();
    } else {
      app.sample_acc = 0;
    }
  }
  draw_frame();
  return maybe_screenshot();
}

SDL_AppResult SDL_AppEvent(void *appstate, SDL_Event *e) {
  (void)appstate;
  if (app.hero) {                                /* hero mode: its own input (the app reads keys and pads each step) */
    if (e->type == SDL_EVENT_QUIT) return SDL_APP_SUCCESS;
    hero_event(e);
    return SDL_APP_CONTINUE;
  }
  if ((app.rts && app.running) || editing()) {
    if (e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat) {
      SDL_Scancode sc = e->key.scancode;
      app.rts_key_latch |= sc == SDL_SCANCODE_W ? KAW_RTS_KEY_UP : sc == SDL_SCANCODE_S ? KAW_RTS_KEY_DOWN :
                           sc == SDL_SCANCODE_A ? KAW_RTS_KEY_LEFT : sc == SDL_SCANCODE_D ? KAW_RTS_KEY_RIGHT :
                           sc == SDL_SCANCODE_SPACE ? KAW_RTS_KEY_CENTER :
                           sc == SDL_SCANCODE_ESCAPE || (sc == SDL_SCANCODE_RETURN && !(e->key.mod & SDL_KMOD_ALT)) ? KAW_RTS_KEY_PAUSE : 0;
    }
#ifndef __EMSCRIPTEN__
    if (e->type == SDL_EVENT_MOUSE_BUTTON_DOWN)
      app.rts_button_latch |= e->button.button == SDL_BUTTON_LEFT ? KAW_RTS_LEFT : e->button.button == SDL_BUTTON_RIGHT ? KAW_RTS_RIGHT :
                              e->button.button == SDL_BUTTON_MIDDLE ? KAW_RTS_MIDDLE : 0;
#endif
    switch (e->type) {
    case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP:
    case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP: case SDL_EVENT_MOUSE_MOTION:
#ifdef __EMSCRIPTEN__
      if (e->type == SDL_EVENT_KEY_DOWN || e->type == SDL_EVENT_KEY_UP)   /* (the page sends the mouse) */
#endif
        rts_frame_input();
      break;
    default: break;
    }
  }
  switch (e->type) {
  case SDL_EVENT_QUIT:
    return SDL_APP_SUCCESS;
  case SDL_EVENT_KEY_DOWN:
    if (e->key.repeat) break;
    if (app.capture_key >= 0) { capture_key(e->key.scancode); break; }
#ifndef __EMSCRIPTEN__
    if (e->key.scancode == SDL_SCANCODE_ESCAPE && !app.rts) {   /* (mouse & keyboard: Esc pauses) */
      if (app.mouse_mode && SDL_GetWindowRelativeMouseMode(app.window)) {
        capture_mouse(false);                    /* the SNES Mouse stays plugged in */
        snes_set_mouse(app.snes, 0, 0, 0, 0);
        show_message("Pointer released: click the game to use the SNES Mouse again", 3);
      } else {
        return SDL_APP_SUCCESS;
      }
    }
#endif
    if (e->key.scancode == SDL_SCANCODE_F11 ||
        (e->key.scancode == SDL_SCANCODE_RETURN && (e->key.mod & SDL_KMOD_ALT))) {
      bool fs = SDL_GetWindowFlags(app.window) & SDL_WINDOW_FULLSCREEN;
      SDL_SetWindowFullscreen(app.window, !fs);
      settings_save();
    }
    if (e->key.scancode == SDL_SCANCODE_F2 && app.running) {     /* the input: joypad, SNES Mouse, mouse & keyboard */
      set_input(((app.rts ? 2 : app.mouse_mode ? 1 : 0) + 1) % (app.faithful ? 2 : 3));
      settings_save();
    }
    if (e->key.scancode == SDL_SCANCODE_F10) rec_save();       /* faithful mode: save the recording so far */
    if (e->key.scancode == SDL_SCANCODE_F3) app.square_pixels = !app.square_pixels;
    if (e->key.scancode == SDL_SCANCODE_F4) {
      static const double levels[] = {1.0, 1.5, 2.0, 3.0, 5.0, 8.0};
      int k = 0;
      while (k < 5 && levels[k] != app.speed) k++;
      app.speed = levels[(k + 1) % 6];
      app.notice_until = SDL_GetTicksNS() + 2000000000ull;
    }
    if (e->key.scancode == SDL_SCANCODE_F6 && !app.faithful) { app.wide = app.wide ? WIDE_OFF : WIDE_FIT; settings_save(); }
    if (e->key.scancode == SDL_SCANCODE_F8 && !app.faithful) {
      kaw_info_set(!kaw_info_minimap_on(), kaw_info_units_on());
      show_message(kaw_info_minimap_on() ? "Minimap on" : "Minimap off", 2);
      settings_save();
    }
    if (e->key.scancode == SDL_SCANCODE_F9 && !app.faithful) {
      kaw_info_set(kaw_info_minimap_on(), !kaw_info_units_on());
      show_message(kaw_info_units_on() ? "Health bars and troop sizes on" : "Health bars and troop sizes off", 2);
      settings_save();
    }
    if (e->key.scancode == SDL_SCANCODE_F7 && !app.faithful) {
      kaw_blood_set(!kaw_blood_on());
      show_message(kaw_blood_on() ? "Blood on" : "Blood off", 2);
      settings_save();
    }
    if (!key_mapped(e->key.scancode)) {          /* zoom keys, unless mapped to a button */
      if (e->key.scancode == SDL_SCANCODE_EQUALS || e->key.scancode == SDL_SCANCODE_KP_PLUS) zoom_by(1.25f);
      if (e->key.scancode == SDL_SCANCODE_MINUS || e->key.scancode == SDL_SCANCODE_KP_MINUS) zoom_by(0.8f);
      if ((e->key.scancode == SDL_SCANCODE_0 || e->key.scancode == SDL_SCANCODE_KP_0) && !app.faithful) app.zoom_target = 1.0f;
    }
    if (e->key.scancode == SDL_SCANCODE_F5) { app.music_normal = !app.music_normal; app.notice_until = SDL_GetTicksNS() + 2000000000ull; settings_save(); }
    if (e->key.scancode == SDL_SCANCODE_TAB) app.fast_forward = true;
    break;
  case SDL_EVENT_MOUSE_WHEEL:
    if (e->wheel.y != 0) zoom_by(SDL_powf(1.15f, e->wheel.y));
    break;
  case SDL_EVENT_KEY_UP:
    if (e->key.scancode == SDL_SCANCODE_TAB) { app.fast_forward = false; app.notice_until = SDL_GetTicksNS() + 1000000000ull; }
    break;
#ifndef __EMSCRIPTEN__                 /* the web page sends the mouse itself (kaw_web_mouse_input) */
  case SDL_EVENT_MOUSE_MOTION:
    if (app.mouse_mode && !app.rts) app.mouse_events++;
    if (app.mouse_mode && !app.rts && SDL_GetWindowRelativeMouseMode(app.window))
      mouse_motion(e->motion.xrel, e->motion.yrel, mouse_buttons(e->motion.state));
    break;
  case SDL_EVENT_MOUSE_BUTTON_DOWN:
  case SDL_EVENT_MOUSE_BUTTON_UP:
    if (app.mouse_mode && !app.rts && !editing()) {
      if (!SDL_GetWindowRelativeMouseMode(app.window)) {
        /* the first click captures the pointer; it isn't passed to the game */
        if (e->type == SDL_EVENT_MOUSE_BUTTON_DOWN) capture_mouse(true);
        break;
      }
      snes_set_mouse(app.snes, 0, 0, 0, mouse_buttons(SDL_GetMouseState(NULL, NULL)));
    }
    break;
#endif
  case SDL_EVENT_WINDOW_FOCUS_LOST:
    if (app.mouse_mode) snes_set_mouse(app.snes, 0, 0, 0, 0);    /* release the buttons */
    break;
  case SDL_EVENT_GAMEPAD_ADDED:
    if (!app.pad) app.pad = SDL_OpenGamepad(e->gdevice.which);
    break;
  case SDL_EVENT_GAMEPAD_REMOVED:
    if (app.pad && SDL_GetGamepadID(app.pad) == e->gdevice.which) { SDL_CloseGamepad(app.pad); app.pad = NULL; }
    break;
#ifndef __EMSCRIPTEN__
  case SDL_EVENT_DROP_FILE:
    load_rom_file(e->drop.data);
    break;
#endif
  default:
    break;
  }
  return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void *appstate, SDL_AppResult result) {
  (void)appstate; (void)result;
  hero_app_destroy(app.hero);
  snes_destroy(app.snes);
}
