/*
 * The level editor (docs/EDITOR.md): opened from the main menu, it runs the
 * level being made frozen (objects don't move, no enemies come out) and
 * edits it in place; its panels are a display list the front end draws.
 */
#ifndef KAW_EDITOR_H
#define KAW_EDITOR_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "snes.h"
#include "kaw_level.h"

#define KAW_EDITOR_SLOTS 6

/* what the front end does for the editor */
typedef struct {
  void *user;
  /* saved levels: slots 0..KAW_EDITOR_SLOTS-1 (store: false on failure;
   * fetch: the size, 0 = empty) */
  bool (*store)(void *user, int slot, const uint8_t *data, size_t n);
  size_t (*fetch)(void *user, int slot, uint8_t *data, size_t max);
  /* NULL where there's no such thing (desktop: no download / upload) */
  void (*download)(void *user, const char *filename, const uint8_t *data, size_t n);
  void (*upload)(void *user);      /* ask for a file; then kaw_editor_open_file */
} KawEditorHost;

void kaw_editor_install(Snes *s, const KawEditorHost *host);

/* starting: a new level (an empty one in the base level's world, or a copy
 * of the base level), a saved one, a file. The level starts (from the menus,
 * or at once when already asked by kaw-headless -E) */
void kaw_editor_new(Snes *s, int base, bool empty);
bool kaw_editor_open_slot(Snes *s, int slot);
bool kaw_editor_open_file(Snes *s, const uint8_t *data, size_t n, const char **why);
/* opening a file: whether the front end can, and asking it to */
bool kaw_editor_can_upload(void);
void kaw_editor_upload(Snes *s);
/* the slot's level name ("" when empty) */
const char *kaw_editor_slot_name(Snes *s, int slot);

/* where the editor is */
enum { KAW_EDITOR_OFF, KAW_EDITOR_STARTING, KAW_EDITOR_EDITING, KAW_EDITOR_TESTING };
int kaw_editor_mode(void);
bool kaw_editor_frozen(void);      /* the level runs without its objects moving */
/* a level should start now (the main menu leaves to it): its number; 0 = none */
int kaw_editor_pending_start(void);
void kaw_editor_started(Snes *s);   /* (the menus have left to it) */
/* back to editing from a test (the pause menu), or out to the main menu */
void kaw_editor_back(Snes *s);
void kaw_editor_quit(Snes *s);
const KawLevel *kaw_editor_level(void);

/* input, in the frame's game pixels (fw wide, 224 high; the view: screen
 * position of the frame's top-left gx0, gy0 and zoom, as kaw_mouse_view).
 * buttons: bit 0 left, bit 1 right, bit 2 middle */
void kaw_editor_view(Snes *s, double gx0, double gy0, double zoom, double fw);
void kaw_editor_pointer(Snes *s, double fx, double fy, int buttons, bool inside);
enum { KAW_EDITOR_KEY_LEFT = 1, KAW_EDITOR_KEY_RIGHT = 2, KAW_EDITOR_KEY_UP = 4, KAW_EDITOR_KEY_DOWN = 8 };
void kaw_editor_keys(Snes *s, int keys);   /* held: the camera moves */
/* where the camera should be (world pixels, the view's top-left at zoom 1) */
bool kaw_editor_camera(int *x, int *y);

/* the panels: rectangles, outlines, text (8 x 8 characters), images; in the
 * frame's game pixels, drawn in order */
enum { KAW_UI_RECT, KAW_UI_FRAME, KAW_UI_TEXT, KAW_UI_IMAGE };
typedef struct {
  uint8_t kind;
  int16_t x, y, w, h;      /* text: w = scale (1 = 8 pixels a character) */
  uint32_t color;          /* ARGB; images: alpha multiplies */
  const char *text;
  int image;               /* kaw_editor_image */
} KawUiItem;
int kaw_editor_ui(Snes *s, KawUiItem *items, int max);
/* an image (ARGB, w x h); `version` changes when its pixels do */
const uint32_t *kaw_editor_image(int id, int *w, int *h, int *version);

/* commands for tests (kaw-headless -e editor:...): paint ITEM at X Y, etc. */
void kaw_editor_command(Snes *s, const char *cmd, void (*say)(void *user, const char *line), void *user);

#endif
