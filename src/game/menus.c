/*
 * In-game menus (enhanced mode): the main menu gets Load (greyed until saves
 * exist) and Options; new screens Options and Keys; Start in a level opens a
 * pause menu (Resume, Options, Save, Load, Main menu). Saves: save.c.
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
 * Pause: 0E:93AA is the game's pause (dim the screen, wait for a button). It's
 * reached two ways: Start (04:C352 jsl 0E:93A6, which does jsr $93aa), and the
 * last box of every unit type's actions in the status bar (table 00:8694,
 * run by 0E:930F with jmp, from 0E:9302: a click with the SNES Mouse, or the
 * joypad's action button on that box). Here it saves the machine state, fades
 * out and runs the menu engine with the pause screen. Resume restores the
 * saved state (the caller's return address is on its stack) and fades back
 * in through the end of the game's own pause routine (0E:93DF, then rts);
 * Main menu leaves through the game's own "quit to the main menu" path
 * (0E:817F) instead.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "kaw_game.h"
#include "kaw_editor.h"

const uint16_t KAW_SNES_BUTTON[KAW_KEY_COUNT] = {
  SNES_PAD_UP, SNES_PAD_DOWN, SNES_PAD_LEFT, SNES_PAD_RIGHT, SNES_PAD_START, SNES_PAD_SELECT,
  SNES_PAD_A, SNES_PAD_B, SNES_PAD_X, SNES_PAD_Y, SNES_PAD_L, SNES_PAD_R,
};
static const char *const KEY_LABEL[KAW_KEY_COUNT] = {
  "Up", "Down", "Left", "Right", "Start", "Select", "A", "B", "X", "Y", "L", "R",
};

/* code addresses (others: kaw_mem.h) */
#define ACTION 0x0EFFD2
#define BUTTON_TEMPLATE 0x1238  /* object template of menu buttons (0E:EB23) */         /* our buttons' action (free bytes 0E:FFD2-FFFF) */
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
  ACT_EDITOR, ACT_ED_NEW_REAL, ACT_ED_NEW_GOBLIN, ACT_ED_NEW_CLOUD, ACT_ED_PREV, ACT_ED_NEXT, ACT_ED_COPY,
  ACT_ED_SLOTS, ACT_ED_UPLOAD, ACT_ED_BACK, ACT_ED_SLOTS_BACK, ACT_EDIT_LEVEL,
  ACT_SAVE, ACT_LOAD, ACT_SAVE_BACK, ACT_LOAD_BACK, ACT_CONFIRM_YES, ACT_CONFIRM_NO,
  ACT_HERO, ACT_HERO_START, ACT_HERO_BACK, ACT_HERO_SIZE_UP, ACT_HERO_SIZE_DOWN, ACT_HERO_SIDE, ACT_HERO_AI_UP, ACT_HERO_AI_DOWN,
  ACT_ED_SLOT0 = 0x30,
  ACT_KEY0 = 0x40,
  ACT_SAVE_SLOT0 = 0x50,       /* + 1..6 */
  ACT_LOAD_SLOT0 = 0x60,       /* + 0 (the autosave) .. 6 */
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
  int copy;                    /* the editor screen: the level to copy (COPY_LEVELS) */
  bool wait_release;           /* the pause menu opened with a button held: no press until it's up */
  int shown_copy;
  /* saves (save.c) */
  bool save_ok;                /* the level paused can be saved (a game level) */
  int pause_level;             /* the level paused ($FE: the pause menu's scene changes it) */
  int confirm_slot;            /* the slot the overwrite question is about */
  int saved_slot;              /* just saved in it (the Save screen says so), else 0 */
  uint16_t load_return;        /* the screen Load's Back goes to */
  bool load_pending;           /* a save was read: load it (pause_done, or the main menu's next frame) */
  /* hero mode's set-up (docs/MODES.md) */
  int hero_size, hero_side, hero_ai, shown_hero;
} M;

/* the levels the editor can start from (the game's order) */
static const struct { uint8_t level; const char *name; } COPY_LEVELS[] = {
  { 24, "Training 1" }, { 23, "Training 2" }, { 25, "Training 3" }, { 22, "Training 4" },
  { 29, "Training 5" }, { 30, "Training 6" }, { 31, "Training 7" }, { 32, "Training 8" },
  { 26, "Training 9" }, { 1, "Real World 1" }, { 2, "Real World 2" }, { 3, "Real World 3" },
  { 4, "Real World 4" }, { 5, "Caverns 1" }, { 6, "Caverns 2" }, { 7, "Caverns 3" },
  { 8, "Caverns 4" }, { 11, "Steam Hammer" }, { 12, "Cloud World 1" }, { 13, "Cloud World 2" },
  { 14, "Cloud World 3" }, { 15, "Cloud World 4" }, { 16, "Cloud World 5" }, { 17, "Cloud World 6" },
  { 18, "Cloud World 7" }, { 21, "Cloud World 8" },
};
#define NCOPY ((int)(sizeof COPY_LEVELS / sizeof COPY_LEVELS[0]))

const char *kaw_level_name(int level) {
  for (int i = 0; i < NCOPY; i++) if (COPY_LEVELS[i].level == level) return COPY_LEVELS[i].name;
  static char t[16];
  snprintf(t, sizeof t, "Level %d", level);
  return t;
}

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
    uint16_t tile = nat_rom8(s, CODE_CHAR_TABLE + (ch & 0x7F)) | attr;
    wram_set(s, W_TEXT_BUFFER + (uint32_t)(row * 32 + col + i) * 2, tile);
  }
}

/* has the BG1 buffer uploaded at the next VBlank (0E:E897) */
static void upload_text(Snes *s) {
  if (dp_get(s, DP_VBLANK2) == 0x80DB) dp_set(s, DP_VBLANK2, 0x8074);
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
  if (!wram_get(s, W_FIRST_BUTTON_SET)) {      /* the pointer starts on the first one */
    wram_set(s, W_POINTER_START_X, (uint16_t)x);
    wram_set(s, W_POINTER_START_Y, (uint16_t)y);
    wram_set(s, W_FIRST_BUTTON_SET, 1);
  }
  c->x = BUTTON_TEMPLATE;
  nat_call_near(s, CODE_SPAWN & 0xFFFF);
  uint16_t b = c->x;
  if (b == 0xFFFF) return;                       /* no free object */
  obj_set(s, b, OBJ_STATE, 0);                   /* not pressed */
  obj_set(s, b, OBJ_X, (uint16_t)x);
  obj_set(s, b, OBJ_Y, (uint16_t)y);
  obj_set(s, b, OBJ_TILE, tile);
  obj_set(s, b, OBJ_COLLIDE, arg);               /* (a button's argument) */
  obj_set(s, b, OBJ_GOAL_X, 0);                  /* kind 0: press and release */
  obj_set(s, b, OBJ_GOAL_Y, 0);
  obj_set(s, b, OBJ_HANDLER2, action);
  obj_set(s, b, OBJ_PARTS, 0);
  obj_set(s, b, OBJ_DRAW, 0);
  if (greyed) {
    /* another palette, and not something the pointer can press */
    obj_set(s, b, OBJ_ATTR, (uint16_t)((obj_get(s, b, OBJ_ATTR) & ~ATTR_PALETTE) | (GREY_OBJ_PAL << 9)));
    obj_set(s, b, OBJ_KIND, 0x0020);
  }
}

static void zoom_text(int v, char *out) {
  if (v % 100 == 0) sprintf(out, "%dx", v / 100);
  else if (v % 10 == 0) sprintf(out, "%d.%dx", v / 100, v % 100 / 10);
  else sprintf(out, "%d.%02dx", v / 100, v % 100);
}

/* ---- screens ---- */

static void start_level(Snes *s, int level);

#define MENU_X 70                /* main and pause menus: buttons, text at column 12 */
#define ROW_Y(r) ((r) * 8 + 4)    /* a button beside text row r */
#define BOTTOM_Y 170              /* lowest button: the game draws no sprite below */
#define BOTTOM_TEXT 23            /* text row under a bottom button */

static void build_main(Snes *s) {
  static const char *const text[7] = { "Start", "Load", "Password", "Army", "Sounds", "Options", "Editor" };
  static const uint16_t action[7] = { 0xEB89, (uint16_t)ACTION, 0xEBA9, 0xEBBA, 0xEBDC, (uint16_t)ACTION, (uint16_t)ACTION };
  bool any = kaw_save_any(s);
  for (int i = 0; i < 7; i++) {
    int row = 2 + i * 3;                         /* (the lowest button above line 170) */
    bool greyed = i == 1 && !any;                /* Load: no saves */
    put_text(s, 12, row, text[i], greyed ? ATTR_GREY : ATTR_TEXT, 0);
    button(s, MENU_X, ROW_Y(row), 3, action[i], i == 1 ? ACT_LOAD : i == 5 ? ACT_OPTIONS : i == 6 ? ACT_EDITOR : 0, greyed);
  }
  /* hero mode, beside Start (the column's buttons stay where they were) */
  bool hero = M.fe.start_hero != NULL;
  put_text(s, 22, 2, "Hero mode", hero ? ATTR_TEXT : ATTR_GREY, 0);
  button(s, 158, ROW_Y(2), 3, (uint16_t)ACTION, ACT_HERO, !hero);
}

/* hero mode's set-up: team size, which tent is yours, the computer
 * players' level */
#define HERO_TEAM_DEFAULT 4
static const char *const HERO_AI[3] = { "Easy", "Normal", "Hard" };
static void hero_values(Snes *s, bool force) {
  int v = M.hero_size | M.hero_side << 4 | M.hero_ai << 5;
  if (!force && M.shown_hero == v) return;
  M.shown_hero = v;
  char t[24];
  snprintf(t, sizeof t, "%d against %d", M.hero_size, M.hero_size);
  put_text(s, 8, 6, t, ATTR_TEXT, 14);
  put_text(s, 8, 10, M.hero_side ? "Right" : "Left", ATTR_TEXT, 14);
  put_text(s, 8, 14, HERO_AI[M.hero_ai], ATTR_TEXT, 14);
  upload_text(s);
}
static void build_hero(Snes *s) {
  put_text(s, 11, 1, "Hero mode", ATTR_TEXT, 0);
  put_text(s, 8, 5, "Players a team", ATTR_TEXT, 0);
  button(s, 200, ROW_Y(6), 0x07, (uint16_t)ACTION, ACT_HERO_SIZE_UP, false);
  button(s, 217, ROW_Y(6), 0x0B, (uint16_t)ACTION, ACT_HERO_SIZE_DOWN, false);
  put_text(s, 8, 9, "Your tent", ATTR_TEXT, 0);
  button(s, 200, ROW_Y(10), 0x07, (uint16_t)ACTION, ACT_HERO_SIDE, false);
  button(s, 217, ROW_Y(10), 0x0B, (uint16_t)ACTION, ACT_HERO_SIDE, false);
  put_text(s, 8, 13, "Computer players", ATTR_TEXT, 0);
  button(s, 200, ROW_Y(14), 0x07, (uint16_t)ACTION, ACT_HERO_AI_UP, false);
  button(s, 217, ROW_Y(14), 0x0B, (uint16_t)ACTION, ACT_HERO_AI_DOWN, false);
  M.shown_hero = -1;
  hero_values(s, true);
  put_text(s, 8, 17, "Start", ATTR_TEXT, 0);
  button(s, 38, ROW_Y(17), 3, (uint16_t)ACTION, ACT_HERO_START, false);
  put_text(s, 8, 20, "Back", ATTR_TEXT, 0);
  button(s, 38, ROW_Y(20), 3, (uint16_t)ACTION, ACT_HERO_BACK, false);
}

/* the level editor (docs/EDITOR.md): a new level in a world, a copy of one
 * of the game's levels, a saved one, a file */
#define ED_COPY_ROW 11            /* (the game's font has no colon) */
static void editor_copy_value(Snes *s, bool force) {
  if (!force && M.shown_copy == M.copy) return;
  M.shown_copy = M.copy;
  put_text(s, 8, ED_COPY_ROW + 1, COPY_LEVELS[M.copy].name, ATTR_TEXT, 14);
  upload_text(s);
}
static void build_editor(Snes *s) {
  put_text(s, 10, 1, "Level editor", ATTR_TEXT, 0);
  static const char *const text[3] = { "New Real World", "New Goblin Underworld", "New Cloud World" };
  for (int i = 0; i < 3; i++) {
    put_text(s, 8, 4 + i * 2, text[i], ATTR_TEXT, 0);
    button(s, 38, ROW_Y(4 + i * 2), 3, (uint16_t)ACTION, (uint16_t)(ACT_ED_NEW_REAL + i), false);
  }
  put_text(s, 8, ED_COPY_ROW, "Change a level", ATTR_TEXT, 0);
  button(s, 38, ROW_Y(ED_COPY_ROW + 1), 3, (uint16_t)ACTION, ACT_ED_COPY, false);
  button(s, 200, ROW_Y(ED_COPY_ROW + 1), 0x07, (uint16_t)ACTION, ACT_ED_NEXT, false);
  button(s, 217, ROW_Y(ED_COPY_ROW + 1), 0x0B, (uint16_t)ACTION, ACT_ED_PREV, false);
  M.shown_copy = -1;
  editor_copy_value(s, true);
  put_text(s, 8, 15, "My levels", ATTR_TEXT, 0);
  button(s, 38, ROW_Y(15), 3, (uint16_t)ACTION, ACT_ED_SLOTS, false);
  bool upload = kaw_editor_can_upload();
  put_text(s, 8, 18, "Open a level file", upload ? ATTR_TEXT : ATTR_GREY, 0);
  button(s, 38, ROW_Y(18), 3, (uint16_t)ACTION, ACT_ED_UPLOAD, !upload);
  put_text(s, 8, 20, "Back", ATTR_TEXT, 0);
  button(s, 38, ROW_Y(20), 3, (uint16_t)ACTION, ACT_ED_BACK, false);
}
static void build_editor_slots(Snes *s) {
  put_text(s, 11, 2, "My levels", ATTR_TEXT, 0);
  for (int i = 0; i < KAW_EDITOR_SLOTS; i++) {
    const char *name = kaw_editor_slot_name(s, i);
    char t[40];
    snprintf(t, sizeof t, "%d  %s", i + 1, name[0] ? name : "empty");
    put_text(s, 8, 4 + i * 2, t, name[0] ? ATTR_TEXT : ATTR_GREY, 0);
    button(s, 38, ROW_Y(4 + i * 2), 3, (uint16_t)ACTION, (uint16_t)(ACT_ED_SLOT0 + i), !name[0]);
  }
  put_text(s, 8, 18, "Back", ATTR_TEXT, 0);
  button(s, 38, ROW_Y(18), 3, (uint16_t)ACTION, ACT_ED_SLOTS_BACK, false);
}

static void build_pause(Snes *s) {
  static const char *const text[5] = { "Resume", "Options", "Save", "Load", "Main menu" };
  uint16_t act[5] = { ACT_RESUME, ACT_OPTIONS, M.save_ok ? ACT_SAVE : 0, kaw_save_any(s) ? ACT_LOAD : 0, ACT_MAIN_MENU };
  if (kaw_editor_mode() == KAW_EDITOR_TESTING) {   /* test-playing the editor's level */
    static const char *const ed_text[4] = { "Resume", "Options", "Back to the editor", "Main menu" };
    static const uint16_t ed_act[4] = { ACT_RESUME, ACT_OPTIONS, ACT_EDIT_LEVEL, ACT_MAIN_MENU };
    put_text(s, 13, 3, "Paused", ATTR_TEXT, 0);
    for (int i = 0; i < 4; i++) {
      put_text(s, 12, 6 + i * 3, ed_text[i], ATTR_TEXT, 0);
      button(s, MENU_X, ROW_Y(6 + i * 3), 3, (uint16_t)ACTION, ed_act[i], false);
    }
    return;
  }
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
    case KAW_OPT_INPUT: strcpy(t, v == 2 ? "Mouse&KB" : v ? "Mouse" : "Joypad"); break;
    default: strcpy(t, v ? "On" : "Off"); break;
    }
    put_text(s, OPT_VALUE_COL, OPT_ROW(o), t, ATTR_TEXT, o == KAW_OPT_INPUT ? 8 : 6);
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

/* ---- saves (save.c): the Save and Load screens, a slot per two rows ---- */
#define SLOT_ROW(i) (3 + (i) * 2)
#define SLOT_BACK_ROW 19
static void slot_text(Snes *s, int slot, int row, bool load) {
  const KawSaveInfo *in = kaw_save_info(s, slot);
  char t[40], d[40];
  if (slot == 0) snprintf(t, sizeof t, "Auto  %s", in->used ? kaw_level_name(in->level) : "none");
  else snprintf(t, sizeof t, "%d  %s", slot, in->used ? kaw_level_name(in->level) : "empty");
  put_text(s, 8, row, t, in->used || !load ? ATTR_TEXT : ATTR_GREY, 22);
  d[0] = 0;
  if (in->used) {
    static const char *const mon[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    time_t tt = (time_t)in->time;
    struct tm *lt = localtime(&tt);
    if (lt) snprintf(d, sizeof d, "%d %s %d  %02dh%02d", lt->tm_mday, mon[lt->tm_mon % 12], lt->tm_year + 1900, lt->tm_hour, lt->tm_min);
  }
  put_text(s, 11, row + 1, d, ATTR_GREY, 20);
}
static void build_save(Snes *s) {
  if (M.saved_slot) { char t[24]; snprintf(t, sizeof t, "Saved in %d", M.saved_slot); put_text(s, 11, 1, t, ATTR_TEXT, 0); }
  else put_text(s, 14, 1, "Save", ATTR_TEXT, 0);
  for (int i = 1; i <= KAW_SAVE_SLOTS; i++) {
    slot_text(s, i, SLOT_ROW(i - 1), false);
    button(s, 38, ROW_Y(SLOT_ROW(i - 1)), 3, (uint16_t)ACTION, (uint16_t)(ACT_SAVE_SLOT0 + i), false);
  }
  put_text(s, 8, SLOT_BACK_ROW, "Back", ATTR_TEXT, 0);
  button(s, 38, ROW_Y(SLOT_BACK_ROW), 3, (uint16_t)ACTION, ACT_SAVE_BACK, false);
}
static void build_load(Snes *s) {
  put_text(s, 14, 1, "Load", ATTR_TEXT, 0);
  for (int i = 0; i <= KAW_SAVE_SLOTS; i++) {
    slot_text(s, i, SLOT_ROW(i), true);
    button(s, 38, ROW_Y(SLOT_ROW(i)), 3, (uint16_t)ACTION, (uint16_t)(ACT_LOAD_SLOT0 + i), !kaw_save_info(s, i)->used);
  }
  put_text(s, 8, SLOT_BACK_ROW, "Back", ATTR_TEXT, 0);
  button(s, 38, ROW_Y(SLOT_BACK_ROW), 3, (uint16_t)ACTION, ACT_LOAD_BACK, false);
}
static void build_confirm(Snes *s) {
  char t[32];
  snprintf(t, sizeof t, "Overwrite save %d?", M.confirm_slot);
  put_text(s, 8, 6, t, ATTR_TEXT, 0);
  put_text(s, 12, 10, "Yes", ATTR_TEXT, 0);
  button(s, MENU_X, ROW_Y(10), 3, (uint16_t)ACTION, ACT_CONFIRM_YES, false);
  put_text(s, 12, 13, "No", ATTR_TEXT, 0);
  button(s, MENU_X, ROW_Y(13), 3, (uint16_t)ACTION, ACT_CONFIRM_NO, false);
}

/* 0E:EA8D: place the screen's items (JSR from 0E:EF9A) */
static void menu_build(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t scr = wram_get(s, W_MENU_SCREEN);
  if (scr != 0 && scr < 0xF000) {
    /* the game's own screen: run the original from its first instruction
     * (lda #$0000, 16-bit) on */
    c->a = 0;
    nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_N, false);
    c->pc = 0xEA90;
    return;
  }
  wram_set(s, W_FIRST_BUTTON_SET, 0);
  grey_palettes(s);
  switch (scr) {
  case 0: build_main(s); break;
  case KAW_SCREEN_OPTIONS: build_options(s); break;
  case KAW_SCREEN_KEYS: build_keys(s); break;
  case KAW_SCREEN_PAUSE: build_pause(s); break;
  case KAW_SCREEN_EDITOR: build_editor(s); break;
  case KAW_SCREEN_EDITOR_SLOTS: build_editor_slots(s); break;
  case KAW_SCREEN_SAVE: build_save(s); break;
  case KAW_SCREEN_LOAD: build_load(s); break;
  case KAW_SCREEN_CONFIRM: build_confirm(s); break;
  case KAW_SCREEN_HERO: build_hero(s); break;
  default: break;
  }
  nat_rts(s);
}

/* the save read (kaw_save_fetch) into the machine, from the main menu (an
 * exec hook: the CPU goes on from wherever the state says) */
static void resume_from_pause_end(Snes *s);
static void load_now(Snes *s) {
  size_t n; int resume;
  const uint8_t *core = kaw_save_fetched(&n, &resume);
  M.load_pending = false;
  if (!core || !snes_state_read(s, core, n)) return;
  M.menu_frame = 0;
  if (resume == KAW_RESUME_PAUSE) resume_from_pause_end(s);
  kaw_save_after_load(s);
}

/* each frame of the menu loop (0E:E92B, before it runs) */
static void menu_frame(Snes *s, void *user) {
  (void)user;
  M.menu_frame = snes_frame_count(s);
  uint16_t scr = wram_get(s, W_MENU_SCREEN);
  if (M.wait_release) {
    /* Start (or A) still held from the level: the pointer would press the
     * button it starts on (Resume) at once and the pause would close. Held
     * buttons count as already pressed (0E:E98E presses only when
     * DP_JOY_HELD is 0) until they're all up. */
    uint16_t b = (uint16_t)((dp_get(s, DP_JOY) & 0xF0C0) | (wram_get(s, 0x1FBB) & 0xFF));   /* (joypad or mouse) */
    if (b) dp_set(s, DP_JOY_HELD, 1);
    else { dp_set(s, DP_JOY_HELD, 0); M.wait_release = false; }
  }
  if (M.load_pending && !M.in_pause) { load_now(s); return; }   /* (Load from the main menu) */
  if (scr != 0 && scr < 0xF000) return;
  if (kaw_editor_pending_start() && (scr == 0 || scr == KAW_SCREEN_EDITOR || scr == KAW_SCREEN_EDITOR_SLOTS)) {
    start_level(s, kaw_editor_pending_start());   /* (the editor's level: asked from the editor or a test) */
    return;
  }
  grey_palettes(s);
  if (scr == KAW_SCREEN_EDITOR) editor_copy_value(s, false);
  if (scr == KAW_SCREEN_HERO) hero_values(s, false);
  if (scr == KAW_SCREEN_OPTIONS) options_values(s, false);
  if (scr == KAW_SCREEN_KEYS) keys_values(s, false);
}

static void show(Snes *s, uint16_t screen) {
  wram_set(s, W_MENU_SCREEN, screen);
  wram_set(s, W_MENU_NEXT, (uint16_t)CODE_MENU_SHOW);
}

/* leave the menus to a level, as Start does (0E:EB89: the menu loop
 * returns to the main flow, which loads level $FE) */
static void start_level(Snes *s, int level) {
  dp_set(s, DP_LEVEL, (uint16_t)level);
  wram_set(s, W_MENU_NEXT, 0xE973);
  kaw_editor_started(s);
}

static const int ZOOMS[] = { 50, 75, 100, 125, 150, 200, 300, 400 };
#define NZOOMS ((int)(sizeof ZOOMS / sizeof ZOOMS[0]))

/* 0E:FFD2: our buttons' action (entered by jmp ($0008) from the button
 * handler 0E:EA86 with X = the button); leaves to 0E:877D like the game's */
static void menu_action(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t act = obj_get(s, c->x, OBJ_COLLIDE);  /* the button's argument */
  int z = opt(KAW_OPT_ZOOM);
  switch (act) {
  case ACT_OPTIONS:
    M.options_return = wram_get(s, W_MENU_SCREEN);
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
  case ACT_INPUT: set_opt(KAW_OPT_INPUT, (opt(KAW_OPT_INPUT) + 1) % 3); break;   /* joypad, SNES Mouse, mouse & keyboard */
  case ACT_MUSIC: set_opt(KAW_OPT_MUSIC_SPEED, !opt(KAW_OPT_MUSIC_SPEED)); break;
  case ACT_KEYS: show(s, KAW_SCREEN_KEYS); break;
  case ACT_OPTIONS_EXIT: show(s, M.options_return); break;
  case ACT_KEYS_RESET: if (M.fe.reset_keys) M.fe.reset_keys(M.fe.user); break;
  case ACT_KEYS_EXIT: show(s, KAW_SCREEN_OPTIONS); break;
  case ACT_RESUME: M.quit = false; wram_set(s, W_MENU_NEXT, (uint16_t)CODE_MENU_LEAVE); break;
  case ACT_MAIN_MENU:
    if (kaw_editor_mode() != KAW_EDITOR_OFF) kaw_editor_quit(s);
    M.quit = true; wram_set(s, W_MENU_NEXT, (uint16_t)CODE_MENU_LEAVE); break;
  case ACT_EDIT_LEVEL:                           /* (out to the main menu, which starts the editor's level) */
    kaw_editor_back(s);
    M.quit = true; wram_set(s, W_MENU_NEXT, (uint16_t)CODE_MENU_LEAVE); break;
  case ACT_EDITOR: show(s, KAW_SCREEN_EDITOR); break;
  case ACT_ED_NEW_REAL: kaw_editor_new(s, 1, true); start_level(s, 1); break;
  case ACT_ED_NEW_GOBLIN: kaw_editor_new(s, 5, true); start_level(s, 5); break;
  case ACT_ED_NEW_CLOUD: kaw_editor_new(s, 12, true); start_level(s, 12); break;
  case ACT_ED_NEXT: M.copy = (M.copy + 1) % NCOPY; editor_copy_value(s, false); break;
  case ACT_ED_PREV: M.copy = (M.copy + NCOPY - 1) % NCOPY; editor_copy_value(s, false); break;
  case ACT_ED_COPY: kaw_editor_new(s, COPY_LEVELS[M.copy].level, false); start_level(s, COPY_LEVELS[M.copy].level); break;
  case ACT_ED_SLOTS: show(s, KAW_SCREEN_EDITOR_SLOTS); break;
  case ACT_ED_SLOTS_BACK: show(s, KAW_SCREEN_EDITOR); break;
  case ACT_ED_UPLOAD: kaw_editor_upload(s); break;   /* (the front end asks for a file; it starts when opened) */
  case ACT_ED_BACK: show(s, 0); break;
  case ACT_HERO: show(s, KAW_SCREEN_HERO); break;
  case ACT_HERO_BACK: show(s, 0); break;
  case ACT_HERO_SIZE_UP: M.hero_size = M.hero_size % 8 + 1; hero_values(s, false); break;
  case ACT_HERO_SIZE_DOWN: M.hero_size = (M.hero_size + 6) % 8 + 1; hero_values(s, false); break;
  case ACT_HERO_SIDE: M.hero_side = !M.hero_side; hero_values(s, false); break;
  case ACT_HERO_AI_UP: M.hero_ai = (M.hero_ai + 1) % 3; hero_values(s, false); break;
  case ACT_HERO_AI_DOWN: M.hero_ai = (M.hero_ai + 2) % 3; hero_values(s, false); break;
  case ACT_HERO_START: if (M.fe.start_hero) M.fe.start_hero(M.fe.user, M.hero_size, M.hero_side, M.hero_ai); break;
  case ACT_SAVE: M.saved_slot = 0; show(s, KAW_SCREEN_SAVE); break;
  case ACT_SAVE_BACK: show(s, KAW_SCREEN_PAUSE); break;
  case ACT_LOAD: M.load_return = wram_get(s, W_MENU_SCREEN); show(s, KAW_SCREEN_LOAD); break;
  case ACT_LOAD_BACK: show(s, M.load_return); break;
  case ACT_CONFIRM_YES:
    M.saved_slot = M.saved && kaw_save_snapshot(s, M.confirm_slot, M.saved, M.pause_level) ? M.confirm_slot : 0;
    show(s, KAW_SCREEN_SAVE);
    break;
  case ACT_CONFIRM_NO: M.saved_slot = 0; show(s, KAW_SCREEN_SAVE); break;
  default:
    if (act > ACT_SAVE_SLOT0 && act <= ACT_SAVE_SLOT0 + KAW_SAVE_SLOTS) {
      int slot = act - ACT_SAVE_SLOT0;
      if (kaw_save_info(s, slot)->used) { M.confirm_slot = slot; show(s, KAW_SCREEN_CONFIRM); break; }
      M.saved_slot = M.saved && kaw_save_snapshot(s, slot, M.saved, M.pause_level) ? slot : 0;
      show(s, KAW_SCREEN_SAVE);
      break;
    }
    if (act >= ACT_LOAD_SLOT0 && act <= ACT_LOAD_SLOT0 + KAW_SAVE_SLOTS) {
      if (!kaw_save_fetch(s, act - ACT_LOAD_SLOT0)) break;
      M.load_pending = true;
      if (M.in_pause) { M.quit = false; wram_set(s, W_MENU_NEXT, (uint16_t)CODE_MENU_LEAVE); }   /* (pause_done loads it) */
      break;
    }
    if (act >= ACT_KEY0 && act < ACT_KEY0 + KAW_KEY_COUNT && M.fe.capture_key)
      M.fe.capture_key(M.fe.user, act - ACT_KEY0);
    if (act >= ACT_ED_SLOT0 && act < ACT_ED_SLOT0 + KAW_EDITOR_SLOTS && kaw_editor_open_slot(s, act - ACT_ED_SLOT0))
      start_level(s, kaw_editor_pending_start());
    break;
  }
  if (act != ACT_OPTIONS && act != ACT_KEYS && act != ACT_OPTIONS_EXIT && act != ACT_KEYS_EXIT &&
      act != ACT_RESUME && act != ACT_MAIN_MENU && act != ACT_EDIT_LEVEL && act != ACT_EDITOR &&
      act != ACT_ED_SLOTS && act != ACT_ED_SLOTS_BACK && act != ACT_ED_BACK && act < ACT_SAVE) {
    /* values shown at once (the menu loop's hook would show them next frame) */
    uint16_t scr = wram_get(s, W_MENU_SCREEN);
    if (scr == KAW_SCREEN_OPTIONS) options_values(s, false);
    if (scr == KAW_SCREEN_KEYS) keys_values(s, false);
  }
  jump_to(s, CODE_NEXT_OBJECT);
}

/* ---- pause ---- */

static void push_return(Snes *s, uint32_t to) {   /* as JSL does, to come back at `to` */
  uint16_t r = (uint16_t)((to & 0xFFFF) - 1);
  nat_push8(s, (uint8_t)(to >> 16));
  nat_push8(s, r >> 8);
  nat_push8(s, r & 0xFF);
}

/* 0E:93AA, the game's pause (see the top of the file for its two callers) */
static void pause_begin(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t bright = dp_get(s, DP_BRIGHTNESS);
  if (bright != 0x0F) {
    /* the game ignores the pause while the screen fades: stz $aa ;
     * rep #$30 ; lda $96 ; cmp #$000f ; bne (rts) */
    dp_set(s, DP_VBLANK_COUNT, 0);
    c->p &= (uint8_t)~(FLAG_M | FLAG_X);
    c->a = bright;
    uint16_t d = (uint16_t)(bright - 0x0F);
    nat_setp(s, FLAG_C, bright >= 0x0F); nat_nz16(s, d);
    nat_rts(s);
    return;
  }
  if (!M.saved) M.saved = malloc(snes_state_size());
  if (!M.saved || !M.have_boot) {
    /* the game's own pause, from after its first instruction (stz $aa, with
     * M clear: both callers come here in 16-bit mode) */
    dp_set(s, DP_VBLANK_COUNT, 0);
    c->pc = 0x93AC;
    return;
  }
  snes_save_state(s, M.saved);
  M.save_ok = kaw_save_allowed(s);
  M.pause_level = dp_get(s, DP_LEVEL);
  M.load_pending = false;
  M.in_pause = true;
  M.quit = false;
  /* fade out (04:B331), then PAUSE_FADED */
  push_return(s, PAUSE_FADED);
  jump_to(s, CODE_FADE_OUT);
}

static void pause_faded(Snes *s) {
  Cpu *c = &s->cpu;
  nat_w8(s, 0x420C, 0);                          /* HDMA off, as the menu loop does */
  wram_set(s, W_POINTER_MODE, 0);                /* menu input, as at the main menu */
  wram_set(s, W_LEVEL_FLAG, 0);
  M.wait_release = true;                         /* (Start may still be held) */
  dp_set(s, DP_VBLANK, 0x806A);                  /* the menus' VBlank handler */
  dp_set(s, DP_LEVEL, 0x18);                     /* the menu scene */
  nat_call_long(s, CODE_LOAD_SCENE);
  M.options_return = KAW_SCREEN_PAUSE;
  wram_set(s, W_MENU_SCREEN, KAW_SCREEN_PAUSE);
  push_return(s, PAUSE_DONE);
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  jump_to(s, CODE_MENU_SHOW);
}

static void pause_done(Snes *s) {
  Cpu *c = &s->cpu;
  M.in_pause = false;
  if (M.quit) {
    /* the game's own way back to the main menu from a level (outcome 3),
     * from the main flow's stack */
    c->s = M.boot_s; c->d = M.boot_d; c->db = M.boot_db;
    c->p = (uint8_t)(M.boot_p & ~(FLAG_M | FLAG_X));
    jump_to(s, CODE_QUIT_TO_MENU);
    return;
  }
  int resume = KAW_RESUME_PAUSE;
  bool loaded = false;
  if (M.load_pending) {                          /* Load: the save's state in place of the pause's */
    size_t n;
    const uint8_t *core = kaw_save_fetched(&n, &resume);
    loaded = core && snes_snapshot_read(M.saved, core, n);
    if (!loaded) resume = KAW_RESUME_PAUSE;
    M.load_pending = false;
  }
  snes_load_state(s, M.saved);
  M.menu_frame = 0;                              /* (the frame count went back too) */
  if (resume == KAW_RESUME_PAUSE) resume_from_pause_end(s);
  if (loaded) kaw_save_after_load(s);
  (void)c;
}

/* back through the end of the game's pause routine: brighten the screen
 * again (0E:93DF), then its rts to the caller (on the saved stack) */
static void resume_from_pause_end(Snes *s) {
  dp_set(s, DP_BRIGHTNESS, 0);
  dp_set(s, DP_VBLANK_COUNT, 0);
  s->cpu.pc = 0x93DF;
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

/* 04:B339 dec $96 (8-bit): fading out before a menu screen changes */
static void fade_out_step(Snes *s) {
  uint8_t v = nat_r8(s, (uint16_t)(s->cpu.d + DP_BRIGHTNESS));
  v = v > FADE_STEP ? (uint8_t)(v - FADE_STEP) : 0;
  nat_w8(s, (uint16_t)(s->cpu.d + DP_BRIGHTNESS), v);
  s->cpu.a = (uint16_t)((s->cpu.a & 0xFF00) | v);               /* lda $96 ; bne $B331 */
  nat_nz8(s, v);
  s->cpu.pc = v ? 0xB331 : 0xB33F;
}

/* inc $96 (16-bit) in the menu loop (0E:E96F) and at the end of the pause
 * (0E:93EF): fading in, up to 15 (the code checks for 15 before) */
static void fade_in_step(Snes *s) {
  uint16_t v = (uint16_t)(dp_get(s, DP_BRIGHTNESS) + FADE_STEP);
  if (v > 15) v = 15;
  dp_set(s, DP_BRIGHTNESS, v);
  nat_nz16(s, v);
  s->cpu.pc = (uint16_t)(s->cpu.pc + 2);
}

/* out of a level to the main menu, now (from a hook at a point of the
 * gameplay loop, e.g. its VBlank wait): the game's own way back (outcome
 * 3, 0E:817F), from the main flow's stack, as the pause menu's Main menu */
bool kaw_menus_quit_now(Snes *s) {
  if (!M.have_boot) return false;
  Cpu *c = &s->cpu;
  c->s = M.boot_s; c->d = M.boot_d; c->db = M.boot_db;
  c->p = (uint8_t)(M.boot_p & ~(FLAG_M | FLAG_X));
  wram_set(s, W_MENU_SCREEN, 0);                 /* the main menu, staying (7F:6603 still says */
  wram_set(s, W_MENU_NEXT, 0);                   /* where the menus last left to: Start) */
  nat_w8(s, 0x420C, 0);                          /* as the pause menu leaves a level: HDMA off, */
  wram_set(s, W_POINTER_MODE, 0);                /* menu input, */
  wram_set(s, W_LEVEL_FLAG, 0);
  dp_set(s, DP_VBLANK, 0x806A);                  /* the menus' VBlank handler */
  jump_to(s, CODE_QUIT_TO_MENU);
  return true;
}

int kaw_menu_screen(Snes *s) {
  if (!M.installed || snes_frame_count(s) > M.menu_frame + 2) return -1;
  return wram_get(s, W_MENU_SCREEN);
}

bool kaw_in_level(Snes *s) {
  return dp_get(s, DP_VBLANK) == 0x8045;        /* the gameplay VBlank handler */
}

void kaw_menu_pointer(Snes *s, int *x, int *y) {
  uint16_t o = wram_get(s, W_POINTER_OBJ);      /* (made by 0E:EF5C) */
  *x = (int16_t)obj_get(s, o, OBJ_X);
  *y = (int16_t)obj_get(s, o, OBJ_Y);
}

void kaw_menus_install(Snes *s, const KawFrontend *fe) {
  if (fe) M.fe = *fe;
  if (!M.hero_size) { M.hero_size = HERO_TEAM_DEFAULT; M.hero_ai = 1; }
  for (int i = 0; i < KAW_OPT_COUNT; i++) M.shown[i] = -12345;
  if (M.installed) return;
  M.installed = true;
  snes_set_native(s, CODE_MENU_ITEMS, menu_build, "menu_build", SNES_NATIVE_RTS | SNES_NATIVE_ALWAYS);
  static const uint32_t next_object[] = { CODE_NEXT_OBJECT };
  snes_set_native_jump(s, ACTION, menu_action, "menu_action", SNES_NATIVE_ALWAYS, next_object, 1);
  snes_set_native(s, CODE_PAUSE, pause_begin, "pause", SNES_NATIVE_RTS | SNES_NATIVE_ALWAYS);
  snes_set_native(s, PAUSE_FADED, pause_faded, "pause_faded", SNES_NATIVE_RTL | SNES_NATIVE_ALWAYS);
  snes_set_native(s, PAUSE_DONE, pause_done, "pause_done", SNES_NATIVE_RTL | SNES_NATIVE_ALWAYS);
  kaw_pointer_set_steps(POINTER_STEPS);          /* (src/game/pointer.c) */
  snes_set_native(s, 0x04B339, fade_out_step, "menu_fade_out", SNES_NATIVE_ALWAYS);
  snes_set_native(s, 0x0EE96F, fade_in_step, "menu_fade_in", SNES_NATIVE_ALWAYS);
  snes_set_native(s, 0x0E93EF, fade_in_step, "pause_fade_in", SNES_NATIVE_ALWAYS);
  kaw_home_install(s);                           /* (troops sent home: docs/PATHFINDING.md) */
  kaw_save_install(s);                           /* (saves: the autosave) */
  snes_set_exec_hook(s, CODE_MENU_LOOP, menu_frame, NULL);
  snes_set_exec_hook(s, CODE_MAIN_MENU, boot_context, NULL);
}
