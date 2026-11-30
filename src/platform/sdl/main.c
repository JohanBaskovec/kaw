/*
 * SDL3 front end (desktop and web).
 *
 * Uses SDL's main-callback model: SDL calls kaw_init / iterate / event, so the
 * program never owns an infinite loop (required for the web build).
 *
 * Controls (keyboard): arrows = D-pad, Z = B, X = A, A = Y, S = X, Q = L,
 * W = R, Enter = Start, Right Shift / Backspace = Select.
 * F11 or Alt+Enter = fullscreen, F2 = plug the SNES Mouse into port 1
 * (experimental), F3 = toggle 4:3 / square pixels, F4 = speed (x1, x1.5, x2,
 * x3), hold Tab = fast-forward (x3), F5 = music at normal speed / everything
 * sped up, F6 = widescreen on / off, Esc = quit (desktop).
 * Widescreen (on by default) widens the view to the window's shape;
 * KAW_WIDE=off | fit | <pixels per side> sets it from the environment.
 * Gamepads work automatically (SNES layout: south = B, east = A, west = Y,
 * north = X).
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

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#define FRAME_RATE 60.0988   /* NTSC SNES */
#define TEX_W (SNES_WIDTH + 2 * SNES_WIDE_MAX)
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
  bool mouse_mode;
  uint64_t start_ticks;    /* ns, when emulation (re)started */
  uint64_t frames_run;
  char status[256];
  /* speed */
  double speed;            /* chosen speed (1, 1.5, 2, 3) */
  bool fast_forward;       /* Tab / touch fast-forward held */
  bool music_normal;       /* keep music at normal speed when sped up */
  double applied_speed;
  bool applied_music_normal;
  uint64_t last_ticks;
  double frame_acc, sample_acc;
  uint64_t notice_until;   /* show the speed notice until (ns) */
  uint16_t touch_buttons;  /* from the web page's on-screen pad */
  int wide;                /* WIDE_OFF, WIDE_FIT or pixels per side */
  int wide_applied;        /* margin currently asked of the core */
} App;

static App app;

static double current_speed(void) { return app.fast_forward ? 3.0 : app.speed; }

/* ---- ROM loading ---- */

static bool start_rom(const uint8_t *data, size_t size) {
  KawRomCheck c = kaw_check_rom(data, size);
  if (c != KAW_ROM_OK) {
    snprintf(app.status, sizeof app.status, "%s", kaw_rom_message(c));
#ifndef __EMSCRIPTEN__
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "King Arthur's World", kaw_rom_message(c), app.window);
#endif
    return false;
  }
  if (snes_load_rom(app.snes, data, size) != SNES_ROM_OK) {
    snprintf(app.status, sizeof app.status, "Couldn't load this ROM.");
    return false;
  }
  app.running = true;
  app.frames_run = 0;
  app.start_ticks = SDL_GetTicksNS();
  app.last_ticks = app.start_ticks;
  app.frame_acc = app.sample_acc = 0;
  app.applied_speed = 0;   /* re-apply speed settings to the new core state */
  app.status[0] = 0;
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
EMSCRIPTEN_KEEPALIVE void kaw_web_set_fast_forward(int on) { app.fast_forward = on != 0; }
EMSCRIPTEN_KEEPALIVE void kaw_web_set_music_normal(int on) { app.music_normal = on != 0; }
EMSCRIPTEN_KEEPALIVE double kaw_web_frame_count(void) { return (double)app.frames_run; }   /* tests */
EMSCRIPTEN_KEEPALIVE void kaw_web_set_wide(int on) { app.wide = on ? WIDE_FIT : WIDE_OFF; }
#else
static void SDLCALL on_file_chosen(void *user, const char *const *files, int filter) {
  (void)user; (void)filter;
  if (files && files[0]) load_rom_file(files[0]);
}
#endif

/* ---- input ---- */

static uint16_t keyboard_buttons(void) {
  const bool *k = SDL_GetKeyboardState(NULL);
  uint16_t b = 0;
  if (k[SDL_SCANCODE_UP]) b |= SNES_PAD_UP;
  if (k[SDL_SCANCODE_DOWN]) b |= SNES_PAD_DOWN;
  if (k[SDL_SCANCODE_LEFT]) b |= SNES_PAD_LEFT;
  if (k[SDL_SCANCODE_RIGHT]) b |= SNES_PAD_RIGHT;
  if (k[SDL_SCANCODE_Z]) b |= SNES_PAD_B;
  if (k[SDL_SCANCODE_X]) b |= SNES_PAD_A;
  if (k[SDL_SCANCODE_A]) b |= SNES_PAD_Y;
  if (k[SDL_SCANCODE_S]) b |= SNES_PAD_X;
  if (k[SDL_SCANCODE_Q]) b |= SNES_PAD_L;
  if (k[SDL_SCANCODE_W]) b |= SNES_PAD_R;
  if (k[SDL_SCANCODE_RETURN] && !(SDL_GetModState() & SDL_KMOD_ALT)) b |= SNES_PAD_START;
  if (k[SDL_SCANCODE_RSHIFT] || k[SDL_SCANCODE_BACKSPACE]) b |= SNES_PAD_SELECT;
  return b;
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

static void set_mouse_mode(bool on) {
  app.mouse_mode = on;
  snes_set_device(app.snes, 0, on ? SNES_DEVICE_MOUSE : SNES_DEVICE_JOYPAD);
  SDL_SetWindowRelativeMouseMode(app.window, on);
}

/* ---- SDL callbacks ---- */

SDL_AppResult SDL_AppInit(void **appstate, int argc, char *argv[]) {
  (void)appstate;
  SDL_SetAppMetadata("King Arthur's World", "0.2", "kaw");
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
    SDL_Log("SDL_Init failed: %s", SDL_GetError());
    return SDL_APP_FAILURE;
  }
  if (!SDL_CreateWindowAndRenderer("King Arthur's World", 256 * 3 * 8 / 7, 224 * 3,
                                   SDL_WINDOW_RESIZABLE, &app.window, &app.renderer)) {
    SDL_Log("window failed: %s", SDL_GetError());
    return SDL_APP_FAILURE;
  }
  SDL_SetRenderVSync(app.renderer, 1);
  app.texture = SDL_CreateTexture(app.renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING,
                                  TEX_W, SNES_HEIGHT);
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
  {
    const char *wv = SDL_getenv("KAW_WIDE");
    if (wv) app.wide = !SDL_strcmp(wv, "off") ? WIDE_OFF : !SDL_strcmp(wv, "fit") ? WIDE_FIT : SDL_atoi(wv);
  }
  if (SDL_getenv("KAW_SPEED")) app.speed = SDL_atof(SDL_getenv("KAW_SPEED"));   /* testing aid */
  snprintf(app.status, sizeof app.status, "Choose your King Arthur's World (USA) ROM");
#ifndef __EMSCRIPTEN__
  if (argc > 1) {
    load_rom_file(argv[1]);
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

static void draw_frame(void) {
  SDL_SetRenderDrawColor(app.renderer, 0, 0, 0, 255);
  SDL_RenderClear(app.renderer);
  if (app.running) {
    int w, h;
    SDL_GetRenderOutputSize(app.renderer, &w, &h);
    /* the SNES image is shown at 4:3 (or with square pixels): a pixel is 7:6
     * wide. Widescreen adds as many columns as the window's shape allows. */
    float par = app.square_pixels ? 1.0f : 7.0f / 6.0f;
    int extra = app.wide;
    if (app.wide == WIDE_FIT && h > 0) extra = (int)SDL_ceilf(((float)w / (float)h * SNES_HEIGHT / par - SNES_WIDTH) / 2);
    if (extra < 0) extra = 0;
    if (extra > SNES_WIDE_MAX) extra = SNES_WIDE_MAX;
    if (extra != app.wide_applied) { kaw_wide_set(app.snes, extra); app.wide_applied = extra; }
    int fw;
    const uint32_t *fb = snes_wide_framebuffer(app.snes, &fw);
    SDL_Rect area = { 0, 0, fw, SNES_HEIGHT };
    SDL_UpdateTexture(app.texture, &area, fb, fw * 4);
    float aspect = (float)fw * par / SNES_HEIGHT;
    float dw = (float)w, dh = dw / aspect;
    if (dh > h) { dh = (float)h; dw = dh * aspect; }
    SDL_FRect dst = { (w - dw) / 2, (h - dh) / 2, dw, dh };
    SDL_FRect src = { 0, 0, (float)fw, SNES_HEIGHT };
    SDL_RenderTexture(app.renderer, app.texture, &src, &dst);
    double sp = current_speed();
    if (sp != 1.0 || SDL_GetTicksNS() < app.notice_until) {
      char t[48];
      const char *suffix = (sp != 1.0 && !app.music_normal) ? " (all sped up)" : "";
      if (sp == 1.5) snprintf(t, sizeof t, "x1.5%s", suffix);
      else snprintf(t, sizeof t, "x%.0f%s", sp, suffix);
      SDL_SetRenderScale(app.renderer, 2, 2);
      SDL_SetRenderDrawColor(app.renderer, 0, 0, 0, 160);
      SDL_FRect bg = { dst.x / 2 + 4, dst.y / 2 + 4, 8.0f * (float)strlen(t) + 8, 16 };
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

/* Applies speed / music-mode changes to the core and the audio stream. */
static void apply_speed(void) {
  double sp = current_speed();
  if (sp == app.applied_speed && app.music_normal == app.applied_music_normal) return;
  bool decouple = sp != 1.0 && app.music_normal;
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
  if (app.running) {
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
      if (!app.mouse_mode) snes_set_joypad(app.snes, 0, keyboard_buttons() | gamepad_buttons() | app.touch_buttons);
      snes_run_frame(app.snes);
      app.frames_run++;
      pump_audio();
    }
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
  switch (e->type) {
  case SDL_EVENT_QUIT:
    return SDL_APP_SUCCESS;
  case SDL_EVENT_KEY_DOWN:
    if (e->key.repeat) break;
#ifndef __EMSCRIPTEN__
    if (e->key.scancode == SDL_SCANCODE_ESCAPE) {
      if (app.mouse_mode) set_mouse_mode(false);
      else return SDL_APP_SUCCESS;
    }
#endif
    if (e->key.scancode == SDL_SCANCODE_F11 ||
        (e->key.scancode == SDL_SCANCODE_RETURN && (e->key.mod & SDL_KMOD_ALT))) {
      bool fs = SDL_GetWindowFlags(app.window) & SDL_WINDOW_FULLSCREEN;
      SDL_SetWindowFullscreen(app.window, !fs);
    }
    if (e->key.scancode == SDL_SCANCODE_F2 && app.running) set_mouse_mode(!app.mouse_mode);
    if (e->key.scancode == SDL_SCANCODE_F3) app.square_pixels = !app.square_pixels;
    if (e->key.scancode == SDL_SCANCODE_F4) {
      static const double levels[] = {1.0, 1.5, 2.0, 3.0};
      int k = 0;
      while (k < 3 && levels[k] != app.speed) k++;
      app.speed = levels[(k + 1) % 4];
      app.notice_until = SDL_GetTicksNS() + 2000000000ull;
    }
    if (e->key.scancode == SDL_SCANCODE_F6) app.wide = app.wide ? WIDE_OFF : WIDE_FIT;
    if (e->key.scancode == SDL_SCANCODE_F5) { app.music_normal = !app.music_normal; app.notice_until = SDL_GetTicksNS() + 2000000000ull; }
    if (e->key.scancode == SDL_SCANCODE_TAB) app.fast_forward = true;
    break;
  case SDL_EVENT_KEY_UP:
    if (e->key.scancode == SDL_SCANCODE_TAB) { app.fast_forward = false; app.notice_until = SDL_GetTicksNS() + 1000000000ull; }
    break;
  case SDL_EVENT_MOUSE_MOTION:
    if (app.mouse_mode) {
      int b = ((e->motion.state & SDL_BUTTON_LMASK) ? 1 : 0) | ((e->motion.state & SDL_BUTTON_RMASK) ? 2 : 0);
      snes_set_mouse(app.snes, 0, (int)e->motion.xrel, (int)e->motion.yrel, b);
    }
    break;
  case SDL_EVENT_MOUSE_BUTTON_DOWN:
  case SDL_EVENT_MOUSE_BUTTON_UP:
    if (app.mouse_mode) {
      SDL_MouseButtonFlags m = SDL_GetMouseState(NULL, NULL);
      snes_set_mouse(app.snes, 0, 0, 0, ((m & SDL_BUTTON_LMASK) ? 1 : 0) | ((m & SDL_BUTTON_RMASK) ? 2 : 0));
    }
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
  snes_destroy(app.snes);
}
