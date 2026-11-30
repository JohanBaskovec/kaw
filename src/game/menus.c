/*
 * In-game menus (enhanced mode): the main menu gets Load (greyed until saves
 * exist) and Options; new screens Options and Keys; Start in a level opens a
 * pause menu (Resume, Options, Save / Load greyed, Main menu).
 *
 * Everything is built with the game's own menu engine, so the screens look
 * and behave like the game's (docs/MENUS.md):
 *
 * - A menu screen is shown by 0E:E8A4: it loads the menu scene (screen script
 *   0x852 at 0B:D9EA, run by 04:B633), which calls 0E:EA8D to place the
 *   screen's items, then runs the menu loop (0E:E92B) until a button sets the
 *   next mode in 7F:6603: 0E:E8A4 again (another screen: 7F:6601 says which)
 *   or 0E:E973 (an RTL: leave the menus).
 * - 0E:EA8D reads the screen's items from 01:F972 + 7F:6601: text (written
 *   into the BG1 buffer 7E:F368 through the character table 00:91C1) and
 *   buttons (objects from template 0x1238 that the pointer presses; a button
 *   jumps to its action, at object field $1C, when released).
 *
 * Here 0E:EA8D is replaced: for the main menu (7F:6601 = 0) and our screens
 * (7F:6601 >= 0xF000) it places our items, else it runs the original. Our
 * buttons' actions all go to one native at 0E:FFD2 (never-executed padding),
 * which reads the action from the button's field $38.
 *
 * Pause: 0E:93A6 is the game's pause (dim the screen, wait for a button). Here
 * it saves the machine state, fades out and runs the menu engine with the
 * pause screen. Resume restores the saved state and fades back in (the end of
 * the game's own pause routine, 0E:93DF); Main menu leaves through the game's
 * own "quit to the main menu" path (0E:817F) instead.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kaw_game.h"

const uint16_t KAW_SNES_BUTTON[KAW_KEY_COUNT] = {
  SNES_PAD_UP, SNES_PAD_DOWN, SNES_PAD_LEFT, SNES_PAD_RIGHT, SNES_PAD_START, SNES_PAD_SELECT,
  SNES_PAD_A, SNES_PAD_B, SNES_PAD_X, SNES_PAD_Y, SNES_PAD_L, SNES_PAD_R,
};
static const char *const KEY_LABEL[KAW_KEY_COUNT] = {
  "Up", "Down", "Left", "Right", "Start", "Select", "A", "B", "X", "Y", "L", "R",
};

/* WRAM offsets */
#define W7F(a) (0x10000u + (a))
#define SCREEN W7F(0x6601)      /* the menu screen (script offset) */
#define NEXT_MODE W7F(0x6603)   /* set by a button: 0E:E8A4 = next screen, 0E:E973 = leave */
#define FIRST_BUTTON W7F(0x65F5)
#define POINTER_X W7F(0x65F1)
#define POINTER_Y W7F(0x65F3)
#define BG1_BUFFER 0xF368u      /* 7E:F368, 32 x 32 tilemap words */

/* code addresses */
#define MENU_SHOW 0x0EE8A4
#define MENU_LEAVE 0xE973
#define NEXT_OBJECT 0x877D
#define ACTION 0x0EFFD2         /* our buttons' action (free bytes 0E:FFD2-FFFF) */
#define PAUSE_FADED 0x0EFFE0    /* pause: continuations (reached by RTL) */
#define PAUSE_DONE 0x0EFFE1

/* text attributes (BG1 palette) and greyed palettes: BG palette 3 and OBJ
 * palette 7 aren't used by the menu scene */
#define ATTR_TEXT 0x0400
#define ATTR_GREY 0x0C00
#define GREY_BG_PAL 3
#define BUTTON_PAL 1             /* OBJ palette of the buttons */
#define GREY_OBJ_PAL 7

enum {
  ACT_OPTIONS = 1, ACT_WIDE, ACT_ZOOM_OUT, ACT_ZOOM_IN, ACT_FULLSCREEN, ACT_INPUT,
  ACT_MUSIC, ACT_KEYS, ACT_OPTIONS_EXIT, ACT_KEYS_RESET, ACT_KEYS_EXIT, ACT_RESUME, ACT_MAIN_MENU,
  ACT_KEY0 = 0x40,
};

static struct {
  bool installed;
  KawFrontend fe;
  uint16_t options_return;     /* screen the Options screen goes back to */
  /* pause */
  uint8_t *saved;              /* machine state when the pause began */
  bool in_pause, quit;
  bool have_boot;              /* CPU context of the main flow at 0E:806A */
  uint16_t boot_s, boot_d; uint8_t boot_db, boot_p;
  /* shown values, to redraw what changes */
  int shown[KAW_OPT_COUNT];
  char shown_key[KAW_KEY_COUNT][8];
  int shown_capture;
  uint64_t menu_frame;         /* last frame the menu loop ran */
} M;

static int opt(KawOption o) { return M.fe.get ? M.fe.get(M.fe.user, o) : 0; }
static void set_opt(KawOption o, int v) { if (M.fe.set) M.fe.set(M.fe.user, o, v); }
static bool capturing(void) { return M.fe.capturing && M.fe.capturing(M.fe.user); }

/* ---- drawing ---- */

/* writes text at a tile position as 0E:E839 does, padded with blanks to
 * `width` characters (0 = the text's length) */
static void put_text(Snes *s, int col, int row, const char *t, uint16_t attr, int width) {
  int n = (int)strlen(t);
  if (width < n) width = n;
  for (int i = 0; i < width && col + i < 32; i++) {
    uint8_t ch = i < n ? (uint8_t)t[i] : ' ';
    uint16_t tile = nat_rom8(s, 0x0091C1 + (ch & 0x7F)) | attr;
    nat_set_wram16(s, BG1_BUFFER + (uint32_t)(row * 32 + col + i) * 2, tile);
  }
}

/* has the BG1 buffer uploaded at the next VBlank (0E:E897) */
static void upload_text(Snes *s) {
  if (nat_dp16(s, 0x02) == 0x80DB) nat_set_dp16(s, 0x02, 0x8074);
}

static uint16_t grey(uint16_t c) {
  int r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
  int y = (r * 77 + g * 150 + b * 29) >> 8;
  y = y * 3 / 5;                                   /* dimmed */
  return (uint16_t)(y | (y << 5) | (y << 10));
}

/* greyed copies of the text and button palettes */
static void grey_palettes(Snes *s) {
  for (int i = 1; i < 16; i++) {
    s->ppu.cgram[GREY_BG_PAL * 16 + i] = grey(s->ppu.cgram[(ATTR_TEXT >> 10) * 16 + i]);
    s->ppu.cgram[128 + GREY_OBJ_PAL * 16 + i] = grey(s->ppu.cgram[128 + BUTTON_PAL * 16 + i]);
  }
}

/* A button, as 0E:EAFB makes one: tile 3 = square, 7 = up arrow, 0x0B =
 * down arrow; `action` is a 0E address (ours: ACTION with `arg`). */
static void button(Snes *s, int x, int y, uint16_t tile, uint16_t action, uint16_t arg, bool greyed) {
  Cpu *c = &s->cpu;
  if (!nat_wram16(s, FIRST_BUTTON)) {            /* the pointer starts on the first one */
    nat_set_wram16(s, POINTER_X, (uint16_t)x);
    nat_set_wram16(s, POINTER_Y, (uint16_t)y);
    nat_set_wram16(s, FIRST_BUTTON, 1);
  }
  c->x = 0x1238;
  nat_call_near(s, 0xBD56);                      /* spawn the object */
  uint16_t o = c->x;
  if (o == 0xFFFF) return;
  uint32_t b = (uint16_t)(c->d + o);
  nat_w16(s, b + 0x12, 0);
  nat_w16(s, b + 0x00, (uint16_t)x);
  nat_w16(s, b + 0x04, (uint16_t)y);
  nat_w16(s, b + 0x10, tile);
  nat_w16(s, b + 0x38, arg);
  nat_w16(s, b + 0x0A, 0);                       /* kind 0: press and release */
  nat_w16(s, b + 0x0C, 0);
  nat_w16(s, b + 0x1C, action);
  nat_w16(s, b + 0x2E, 0);
  nat_w16(s, b + 0x32, 0);
  if (greyed) {
    /* another palette, and not a button the pointer can press (type $1E) */
    nat_w16(s, b + 0x22, (uint16_t)((nat_r16(s, b + 0x22) & ~0x0E00) | (GREY_OBJ_PAL << 9)));
    nat_w16(s, b + 0x26, 0x0020);
  }
}

static void zoom_text(int v, char *out) {
  if (v % 100 == 0) sprintf(out, "%dx", v / 100);
  else if (v % 10 == 0) sprintf(out, "%d.%dx", v / 100, v % 100 / 10);
  else sprintf(out, "%d.%02dx", v / 100, v % 100);
}

/* ---- screens ---- */

#define MENU_X 70                /* main and pause menus: buttons, text at column 12 */
#define ROW_Y(r) ((r) * 8 + 4)    /* a button beside text row r */
#define BOTTOM_Y 170              /* lowest button: the game draws no sprite below */
#define BOTTOM_TEXT 23            /* text row under a bottom button */

static void build_main(Snes *s) {
  static const char *const text[6] = { "Start", "Load", "Password", "Army", "Sounds", "Options" };
  static const uint16_t action[6] = { 0xEB89, 0, 0xEBA9, 0xEBBA, 0xEBDC, (uint16_t)ACTION };
  for (int i = 0; i < 6; i++) {
    int row = 5 + i * 3;
    bool greyed = i == 1;                        /* Load: no saves yet */
    put_text(s, 12, row, text[i], greyed ? ATTR_GREY : ATTR_TEXT, 0);
    button(s, MENU_X, ROW_Y(row), 3, action[i], i == 5 ? ACT_OPTIONS : 0, greyed);
  }
}

static void build_pause(Snes *s) {
  static const char *const text[5] = { "Resume", "Options", "Save", "Load", "Main menu" };
  static const uint16_t act[5] = { ACT_RESUME, ACT_OPTIONS, 0, 0, ACT_MAIN_MENU };
  put_text(s, 13, 3, "Paused", ATTR_TEXT, 0);
  for (int i = 0; i < 5; i++) {
    int row = 6 + i * 3;
    bool greyed = act[i] == 0;
    put_text(s, 12, row, text[i], greyed ? ATTR_GREY : ATTR_TEXT, 0);
    button(s, MENU_X, ROW_Y(row), 3, (uint16_t)ACTION, act[i], greyed);
  }
}

/* Options: a row per setting, as the Army screen: label, value, and the
 * button that changes it on the right (the pointer reaches buttons at
 * x = 24..233 only) */
#define OPT_ROW(i) (4 + (i) * 3)
#define OPT_VALUE_COL 20
static const char *const OPT_LABEL[6] = { "Widescreen", "Zoom", "Full screen", "Input", "Music speeds up", "Keys" };

static void options_values(Snes *s, bool force) {
  for (int o = 0; o < KAW_OPT_COUNT; o++) {
    int v = opt((KawOption)o);
    if (!force && v == M.shown[o]) continue;
    M.shown[o] = v;
    char t[16];
    switch (o) {
    case KAW_OPT_ZOOM: zoom_text(v, t); break;
    case KAW_OPT_INPUT: strcpy(t, v ? "Mouse" : "Joypad"); break;
    default: strcpy(t, v ? "On" : "Off"); break;
    }
    put_text(s, OPT_VALUE_COL, OPT_ROW(o), t, ATTR_TEXT, 6);
    if (!force) upload_text(s);
  }
}

static void build_options(Snes *s) {
  static const uint8_t act[6] = { ACT_WIDE, 0, ACT_FULLSCREEN, ACT_INPUT, ACT_MUSIC, ACT_KEYS };
  put_text(s, 12, 1, "Options", ATTR_TEXT, 0);
  for (int i = 0; i < 6; i++) {
    put_text(s, 3, OPT_ROW(i), OPT_LABEL[i], ATTR_TEXT, 0);
    if (act[i]) button(s, 208, ROW_Y(OPT_ROW(i)), 3, (uint16_t)ACTION, act[i], false);
    /* zoom: bigger / smaller, as the Army screen's arrows */
    if (i == 1) {
      button(s, 200, ROW_Y(OPT_ROW(i)), 0x07, (uint16_t)ACTION, ACT_ZOOM_IN, false);
      button(s, 217, ROW_Y(OPT_ROW(i)), 0x0B, (uint16_t)ACTION, ACT_ZOOM_OUT, false);
    }
  }
  button(s, 119, BOTTOM_Y, 3, (uint16_t)ACTION, ACT_OPTIONS_EXIT, false);
  put_text(s, 14, BOTTOM_TEXT, "Exit", ATTR_TEXT, 0);
  options_values(s, true);
}

/* Keys: two columns of six, a button per row: label, then the key's name */
#define KEY_ROW(i) (3 + ((i) % 6) * 3)
#define KEY_NAME_LEN 6
static int key_col(int i) { return i < 6 ? 7 : 23; }
static int key_name_col(int i) { return i < 6 ? 14 : 25; }
static int key_button_x(int i) { return i < 6 ? 32 : 168; }

static void keys_values(Snes *s, bool force) {
  int cap = capturing() ? 1 : 0;
  bool changed = force || cap != M.shown_capture;
  for (int k = 0; k < KAW_KEY_COUNT; k++) {
    const char *n = M.fe.key_name ? M.fe.key_name(M.fe.user, k) : "";
    char t[KEY_NAME_LEN + 1];
    snprintf(t, sizeof t, "%s", n ? n : "");
    if (!force && !strcmp(t, M.shown_key[k])) continue;
    strcpy(M.shown_key[k], t);
    put_text(s, key_name_col(k), KEY_ROW(k), t, ATTR_TEXT, KEY_NAME_LEN);
    changed = true;
  }
  if (changed) {
    M.shown_capture = cap;
    put_text(s, 0, 1, "", ATTR_TEXT, 32);
    if (cap) put_text(s, 4, 1, "Press a key, Esc cancels", ATTR_TEXT, 0);
    else put_text(s, 14, 1, "Keys", ATTR_TEXT, 0);
    if (!force) upload_text(s);
  }
}

static void build_keys(Snes *s) {
  for (int k = 0; k < KAW_KEY_COUNT; k++) {
    put_text(s, key_col(k), KEY_ROW(k), KEY_LABEL[k], ATTR_TEXT, 0);
    button(s, key_button_x(k), ROW_Y(KEY_ROW(k)), 3, (uint16_t)ACTION, (uint16_t)(ACT_KEY0 + k), false);
  }
  button(s, 67, BOTTOM_Y, 3, (uint16_t)ACTION, ACT_KEYS_RESET, false);
  put_text(s, 7, BOTTOM_TEXT, "Reset", ATTR_TEXT, 0);
  button(s, 175, BOTTOM_Y, 3, (uint16_t)ACTION, ACT_KEYS_EXIT, false);
  put_text(s, 21, BOTTOM_TEXT, "Exit", ATTR_TEXT, 0);
  memset(M.shown_key, 0, sizeof M.shown_key);
  keys_values(s, true);
}

/* 0E:EA8D: place the screen's items (JSR from 0E:EF9A) */
static void menu_build(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t scr = nat_wram16(s, SCREEN);
  if (scr != 0 && scr < 0xF000) {
    /* the game's own screen: run the original from its first instruction
     * (lda #$0000, 16-bit) on */
    c->a = 0;
    nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_N, false);
    c->pc = 0xEA90;
    return;
  }
  nat_set_wram16(s, FIRST_BUTTON, 0);
  grey_palettes(s);
  switch (scr) {
  case 0: build_main(s); break;
  case KAW_SCREEN_OPTIONS: build_options(s); break;
  case KAW_SCREEN_KEYS: build_keys(s); break;
  case KAW_SCREEN_PAUSE: build_pause(s); break;
  default: break;
  }
  nat_rts(s);
}

/* each frame of the menu loop (0E:E92B, before it runs) */
static void menu_frame(Snes *s, void *user) {
  (void)user;
  M.menu_frame = snes_frame_count(s);
  uint16_t scr = nat_wram16(s, SCREEN);
  if (scr != 0 && scr < 0xF000) return;
  grey_palettes(s);
  if (scr == KAW_SCREEN_OPTIONS) options_values(s, false);
  if (scr == KAW_SCREEN_KEYS) keys_values(s, false);
}

static void show(Snes *s, uint16_t screen) {
  nat_set_wram16(s, SCREEN, screen);
  nat_set_wram16(s, NEXT_MODE, (uint16_t)MENU_SHOW);
}

static const int ZOOMS[] = { 50, 75, 100, 125, 150, 200, 300, 400 };
#define NZOOMS ((int)(sizeof ZOOMS / sizeof ZOOMS[0]))

/* 0E:FFD2: our buttons' action (entered by jmp ($0008) from the button
 * handler 0E:EA86 with X = the button); leaves to 0E:877D like the game's */
static void menu_action(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t act = nat_r16(s, (uint16_t)(c->d + c->x + 0x38));
  int z = opt(KAW_OPT_ZOOM);
  switch (act) {
  case ACT_OPTIONS:
    M.options_return = nat_wram16(s, SCREEN);
    show(s, KAW_SCREEN_OPTIONS);
    break;
  case ACT_WIDE: set_opt(KAW_OPT_WIDESCREEN, !opt(KAW_OPT_WIDESCREEN)); break;
  case ACT_ZOOM_OUT:
    for (int i = NZOOMS - 1; i >= 0; i--) if (ZOOMS[i] < z - 1) { set_opt(KAW_OPT_ZOOM, ZOOMS[i]); break; }
    break;
  case ACT_ZOOM_IN:
    for (int i = 0; i < NZOOMS; i++) if (ZOOMS[i] > z + 1) { set_opt(KAW_OPT_ZOOM, ZOOMS[i]); break; }
    break;
  case ACT_FULLSCREEN: set_opt(KAW_OPT_FULLSCREEN, !opt(KAW_OPT_FULLSCREEN)); break;
  case ACT_INPUT: set_opt(KAW_OPT_INPUT, !opt(KAW_OPT_INPUT)); break;
  case ACT_MUSIC: set_opt(KAW_OPT_MUSIC_SPEED, !opt(KAW_OPT_MUSIC_SPEED)); break;
  case ACT_KEYS: show(s, KAW_SCREEN_KEYS); break;
  case ACT_OPTIONS_EXIT: show(s, M.options_return); break;
  case ACT_KEYS_RESET: if (M.fe.reset_keys) M.fe.reset_keys(M.fe.user); break;
  case ACT_KEYS_EXIT: show(s, KAW_SCREEN_OPTIONS); break;
  case ACT_RESUME: M.quit = false; nat_set_wram16(s, NEXT_MODE, MENU_LEAVE); break;
  case ACT_MAIN_MENU: M.quit = true; nat_set_wram16(s, NEXT_MODE, MENU_LEAVE); break;
  default:
    if (act >= ACT_KEY0 && act < ACT_KEY0 + KAW_KEY_COUNT && M.fe.capture_key)
      M.fe.capture_key(M.fe.user, act - ACT_KEY0);
    break;
  }
  if (act != ACT_OPTIONS && act != ACT_KEYS && act != ACT_OPTIONS_EXIT && act != ACT_KEYS_EXIT &&
      act != ACT_RESUME && act != ACT_MAIN_MENU) {
    /* values shown at once (the menu loop's hook would show them next frame) */
    uint16_t scr = nat_wram16(s, SCREEN);
    if (scr == KAW_SCREEN_OPTIONS) options_values(s, false);
    if (scr == KAW_SCREEN_KEYS) keys_values(s, false);
  }
  c->pc = NEXT_OBJECT;
}

/* ---- pause ---- */

static void push_return(Snes *s, uint32_t to) {   /* as JSL does, to come back at `to` */
  uint16_t r = (uint16_t)((to & 0xFFFF) - 1);
  nat_push8(s, (uint8_t)(to >> 16));
  nat_push8(s, r >> 8);
  nat_push8(s, r & 0xFF);
}

/* 0E:93A6 (JSL from 04:C352 when Start is pressed in a level) */
static void pause_begin(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t bright = nat_dp16(s, 0x96);
  if (bright != 0x0F) {
    /* the game ignores Start while the screen fades: 0E:93AA stz $aa ;
     * rep #$30 ; lda $96 ; cmp #$000f ; bne (rts) ; then rtl */
    nat_set_dp16(s, 0xAA, 0);
    c->p &= (uint8_t)~(FLAG_M | FLAG_X);
    c->a = bright;
    uint16_t d = (uint16_t)(bright - 0x0F);
    nat_setp(s, FLAG_C, bright >= 0x0F); nat_nz16(s, d);
    nat_rtl(s);
    return;
  }
  if (!M.saved) M.saved = malloc(snes_state_size());
  if (!M.saved || !M.have_boot) {
    /* the game's pause: jsr $93aa (its rtl follows) */
    nat_push8(s, 0x93); nat_push8(s, 0xA8);
    c->pc = 0x93AA;
    return;
  }
  snes_save_state(s, M.saved);
  M.in_pause = true;
  M.quit = false;
  /* fade out (04:B331), then PAUSE_FADED */
  push_return(s, PAUSE_FADED);
  c->pb = 0x04; c->pc = 0xB331;
}

static void pause_faded(Snes *s) {
  Cpu *c = &s->cpu;
  nat_w8(s, 0x420C, 0);                          /* HDMA off, as the menu loop does */
  nat_set_wram16(s, 0x07AB, 0);                  /* menu input, as at the main menu */
  nat_set_wram16(s, 0x0799, 0);
  nat_set_dp16(s, 0x00, 0x806A);                 /* the menus' VBlank handler */
  nat_set_dp16(s, 0xFE, 0x18);                   /* the menu scene */
  nat_call_long(s, 0x01FE97);
  M.options_return = KAW_SCREEN_PAUSE;
  nat_set_wram16(s, SCREEN, KAW_SCREEN_PAUSE);
  push_return(s, PAUSE_DONE);
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  c->pb = MENU_SHOW >> 16; c->pc = MENU_SHOW & 0xFFFF;
}

static void pause_done(Snes *s) {
  Cpu *c = &s->cpu;
  M.in_pause = false;
  if (M.quit) {
    /* the game's own way back to the main menu from a level (outcome 3),
     * from the main flow's stack */
    c->s = M.boot_s; c->d = M.boot_d; c->db = M.boot_db;
    c->p = (uint8_t)(M.boot_p & ~(FLAG_M | FLAG_X));
    c->pb = 0x0E; c->pc = 0x817F;
    return;
  }
  snes_load_state(s, M.saved);
  M.menu_frame = 0;                              /* (the frame count went back too) */
  /* back from 0E:93A6 through the end of the game's pause routine: brighten
   * the screen again (0E:93DF), rts, rtl */
  nat_set_dp16(s, 0x96, 0);
  nat_set_dp16(s, 0xAA, 0);
  nat_push8(s, 0x93); nat_push8(s, 0xA8);
  c->pc = 0x93DF;
}

/* the main flow at 0E:806A (shows the main menu): where "Main menu" goes back to */
static void boot_context(Snes *s, void *user) {
  (void)user;
  if (s->in_shadow) return;
  M.boot_s = (uint16_t)s->cpu.s; M.boot_d = s->cpu.d; M.boot_db = s->cpu.db; M.boot_p = s->cpu.p;
  M.have_boot = true;
}

/* ---- faster pointer and fades (enhanced mode) ---- */

#define POINTER_STEPS 3          /* pointer speed (joypad), times the original */
#define FADE_STEP 3              /* brightness change a frame (the original: 1) */

/* 0E:EA16 jsl $0dece0: the menu pointer's move. With the joypad it glides one
 * pixel a frame towards the next button; run it POINTER_STEPS times. With the
 * mouse ($07AB set) it follows the mouse: once. */
static void pointer_move(Snes *s) {
  Cpu *c = &s->cpu;
  int n = nat_r16(s, 0x07AB) ? 1 : POINTER_STEPS;
  uint16_t x = c->x;
  c->pc = 0xEA1A;                                /* return here (plx) */
  for (int i = 0; i < n; i++) { c->x = x; nat_call_long(s, 0x0DECE0); }
  c->pc = 0xEA1A;
}

/* 04:B339 dec $96 (8-bit): fading out before a menu screen changes */
static void fade_out_step(Snes *s) {
  uint8_t v = nat_r8(s, (uint16_t)(s->cpu.d + 0x96));
  v = v > FADE_STEP ? (uint8_t)(v - FADE_STEP) : 0;
  nat_w8(s, (uint16_t)(s->cpu.d + 0x96), v);
  nat_nz8(s, v);
  s->cpu.pc = 0xB33B;
}

/* inc $96 (16-bit) in the menu loop (0E:E96F) and at the end of the pause
 * (0E:93EF): fading in, up to 15 (the code checks for 15 before) */
static void fade_in_step(Snes *s) {
  uint16_t v = (uint16_t)(nat_dp16(s, 0x96) + FADE_STEP);
  if (v > 15) v = 15;
  nat_set_dp16(s, 0x96, v);
  nat_nz16(s, v);
  s->cpu.pc = (uint16_t)(s->cpu.pc + 2);
}

int kaw_menu_screen(Snes *s) {
  if (!M.installed || snes_frame_count(s) > M.menu_frame + 2) return -1;
  return nat_wram16(s, SCREEN);
}

bool kaw_in_level(Snes *s) {
  return nat_dp16(s, 0x00) == 0x8045;          /* the gameplay VBlank handler */
}

void kaw_menu_pointer(Snes *s, int *x, int *y) {
  uint16_t o = nat_wram16(s, W7F(0x65F7));     /* the pointer object (0E:EF5C) */
  *x = (int16_t)nat_r16(s, (uint16_t)(s->cpu.d + o));
  *y = (int16_t)nat_r16(s, (uint16_t)(s->cpu.d + o + 4));
}

void kaw_menus_install(Snes *s, const KawFrontend *fe) {
  if (fe) M.fe = *fe;
  for (int i = 0; i < KAW_OPT_COUNT; i++) M.shown[i] = -12345;
  if (M.installed) return;
  M.installed = true;
  snes_set_native(s, 0x0EEA8D, menu_build, "menu_build", SNES_NATIVE_RTS | SNES_NATIVE_ALWAYS);
  static const uint32_t next_object[] = { 0x0E877D };
  snes_set_native_jump(s, ACTION, menu_action, "menu_action", SNES_NATIVE_ALWAYS, next_object, 1);
  snes_set_native(s, 0x0E93A6, pause_begin, "pause", SNES_NATIVE_RTL | SNES_NATIVE_ALWAYS);
  snes_set_native(s, PAUSE_FADED, pause_faded, "pause_faded", SNES_NATIVE_RTL | SNES_NATIVE_ALWAYS);
  snes_set_native(s, PAUSE_DONE, pause_done, "pause_done", SNES_NATIVE_RTL | SNES_NATIVE_ALWAYS);
  snes_set_native(s, 0x0EEA16, pointer_move, "menu_pointer_move", SNES_NATIVE_ALWAYS);
  snes_set_native(s, 0x04B339, fade_out_step, "menu_fade_out", SNES_NATIVE_ALWAYS);
  snes_set_native(s, 0x0EE96F, fade_in_step, "menu_fade_in", SNES_NATIVE_ALWAYS);
  snes_set_native(s, 0x0E93EF, fade_in_step, "pause_fade_in", SNES_NATIVE_ALWAYS);
  snes_set_exec_hook(s, 0x0EE92B, menu_frame, NULL);
  snes_set_exec_hook(s, 0x0E806A, boot_context, NULL);
}
