/* King Arthur's World: translated (native) game code. */
#ifndef KAW_GAME_H
#define KAW_GAME_H
#include "snes_native.h"
#include "kaw_mem.h"

/* Registers every translated function with the core (see snes_set_native). */
void kaw_install_natives(Snes *s);
/* Widescreen (src/game/wide.c): extra pixels per side, 0 = off (faithful). */
void kaw_wide_install(Snes *s);
void kaw_wide_set(Snes *s, int extra);

/* Zoom (src/game/wide.c): draws the play view at any size from the game's
 * data. Coordinates are the screen's at the game's camera (the play area is
 * columns 0-255, lines 1-167 at zoom 1; beyond that the level continues).
 * The status bar is lines KAW_HUD_TOP-224: kaw_zoom_render_hud_top draws its
 * top (lines KAW_HUD_TOP..KAW_HUD_SPLIT-1, with alpha 0 where the play area
 * shows through); lines KAW_HUD_SPLIT-224 are as in the normal frame. */
enum { KAW_HUD_TOP = 168, KAW_HUD_SPLIT = 181 };
bool kaw_zoom_ready(Snes *s);          /* gameplay, and everything needed is there */
void kaw_zoom_render_world(Snes *s, int x0, int y0, int w, int h, uint32_t *out, int stride);
void kaw_render_tiles(Snes *s, const uint16_t *cells, int w, int h, uint32_t *out, int stride);
bool kaw_render_parts(Snes *s, uint16_t list, int parts, uint16_t attr, int *x0, int *y0, int *w, int *h, uint32_t *out, int max_w, int max_h);
void kaw_zoom_render_hud_top(Snes *s, uint32_t *out, int stride);
void kaw_zoom_camera(Snes *s, int *x, int *y);   /* map position of screen column 0, line 0 */
/* the level's extent in map pixels: a zoomed view is kept inside it */
void kaw_zoom_bounds(Snes *s, int *x0, int *x1, int *y0, int *y1);
/* Where the zoomed view goes: given the zoom, the camera (map position of
 * screen column 0, line 1 as kaw_zoom_camera gives it, possibly smoothed)
 * and the frame size in game pixels (fw x 224 at zoom 1), returns the view's
 * top-left in screen coordinates (x = column, y = line - 1). It zooms about
 * the leader and keeps the view inside the level (the part above the status
 * bar). Front ends and kaw-headless -Z use it alike. */
void kaw_zoom_view(Snes *s, double zoom, double cx, double cy, double fw, double *gx0, double *gy0);
/* Room above the level for the minimap (enhanced): with it shown, the view
 * may go up past the camera's top limit far enough for the level's top to
 * show below it: zoomed out by itself, otherwise by this lift (map pixels
 * the view is raised by, kept within that room; the free camera, rts.c,
 * sets it; dropped once the camera leaves its top limit). */
void kaw_zoom_lift(Snes *s, double lift);
double kaw_zoom_lifted(Snes *s);
/* The SNES Mouse over the whole window (src/game/mouse.c): front ends call
 * this as they draw a frame: on = the zoomed view is drawn, with the view's
 * top-left gx0, gy0 (from kaw_zoom_view), the zoom and the frame width fw
 * (game pixels at zoom 1); off = the game's own 256 x 224 screen. The
 * mouse's counts are then frame pixels at zoom 1. */
void kaw_mouse_view(Snes *s, bool on, double gx0, double gy0, double zoom, double fw);
/* the pointer is placed over the whole window (and *hud: over the status bar) */
bool kaw_mouse_wide(Snes *s, bool *hud);
/* a point of the frame (frame pixels at zoom 1, the frame fw wide) in the
 * game's screen coordinates (*hud: over the status bar), through the zoomed
 * view when it's drawn; and the view's zoom (1 without it) */
void kaw_mouse_frame_to_game(Snes *s, double fx, double fy, double fw, int *x, int *y, bool *hud);
double kaw_mouse_view_zoom(Snes *s);

/* Mouse & keyboard controls, like an RTS (src/game/rts.c, docs/MOUSE.md).
 * Enhanced mode with natives on only, with the SNES Mouse plugged in (the
 * front end plugs it in and sends it no motion: this layer drives it). The
 * front end calls kaw_rts_input before each frame it runs and on each mouse
 * or key event (presses shorter than a frame count): on, the computer's
 * pointer in the frame (frame pixels at zoom 1 from the frame's top-left,
 * the frame fw game pixels wide at zoom 1; inside = over the window), the
 * buttons and keys held. */
enum { KAW_RTS_LEFT = 1, KAW_RTS_RIGHT = 2, KAW_RTS_MIDDLE = 4 };
enum { KAW_RTS_KEY_UP = 1, KAW_RTS_KEY_DOWN = 2, KAW_RTS_KEY_LEFT = 4, KAW_RTS_KEY_RIGHT = 8,
       KAW_RTS_KEY_CENTER = 16, KAW_RTS_KEY_PAUSE = 32 };
void kaw_rts_input(Snes *s, bool on, double fx, double fy, double fw, bool inside, int buttons, int keys);
bool kaw_rts_on(Snes *s);

/* A sandbox for debugging (src/game/sandbox.c, docs/SANDBOX.md): text
 * commands that change a running level (no more enemies, flat ground,
 * troops, spawning). Queued; they run at the gameplay loop's next wait for
 * VBlank in a level, and report through `report`. */
void kaw_sandbox_install(Snes *s, void (*report)(void *user, const char *line), void *user);
void kaw_sandbox_command(Snes *s, const char *cmd);
/* Troops sent home (home.c, rts.c): their units walk to the tent by the planner's routes as "ghosts" */
void kaw_home_install(Snes *s);
void kaw_home_action(Snes *s);                         /* 0E:D4E4 */
bool kaw_unit_ghost(Snes *s, uint16_t u);
void kaw_rts_ghost_add(Snes *s, uint16_t u);
void kaw_rts_ghost_step(Snes *s);
void kaw_rts_attack(Snes *s, uint16_t unit, uint16_t mode);       /* archers' attack held (home.c's hooks) */
void kaw_rts_attack_step(Snes *s);
void kaw_rts_level_reset(void);
int kaw_rts_attacking(void);                           /* troops holding an attack (tests) */
int kaw_rts_volleys(void);                             /* volleys started again since the level began (tests) */
int kaw_rts_attack_box(uint16_t g);                    /* the box of the attack troop g holds, or -1 */
void kaw_rts_attack_stop(uint16_t g);
int kaw_action_cancel_box(Snes *s);                     /* the status bar box (0-6) whose action pressing cancels, or -1 */
/* blood (blood.c, enhanced): drops when enemies are hit and die, stains where
 * they land (the map, units); the front end draws them (game screen coordinates) */
typedef struct { int16_t x, y; uint8_t size, shade; } KawBloodDot;
int kaw_blood_dots(Snes *s, KawBloodDot *out, int max);
void kaw_blood_set(bool on);
int kaw_object_pixel(Snes *s, uint16_t obj, int x, int y);   /* on a visible pixel of the object's sprites (picture coordinates): 1, 0, -1 unknown */
void kaw_picture_camera(Snes *s, int *x, int *y);      /* the camera of the frame on screen (map scroll), wide.c */
bool kaw_blood_on(void);
void kaw_blood_install(void);
void kaw_blood_step(Snes *s);
void kaw_blood_reset(void);
void kaw_blood_counts(int *drops, int *stains, int *on_units);   /* (tests) */
void kaw_blood_test_spray(Snes *s, uint16_t obj);                 /* (tests) */
int kaw_rts_ghosts(void);                              /* how many are on their way (tests) */
int kaw_rts_order_unit(Snes *s, uint16_t unit, int wx, int wy);    /* (sandbox: a right click's order: 1, none 0, -1 RTS off) */
bool kaw_rts_order_exact(Snes *s, uint16_t unit, int gc, int gr, int gx);  /* an order to node (gc, gr), the middle stopping at gx (build.c) */
bool kaw_rts_order_goal(uint16_t unit, int *gx);                   /* the unit has an order: where its middle stops */
void kaw_rts_refuse_at(int x, int y);                              /* the red cross at a map point */
/* unit info (info.c, enhanced): a minimap, health bars, troop sizes, drawn
 * by the front end over the picture */
typedef struct { int16_t x, y; uint8_t kind, a, b; } KawMark;          /* kind 0: health bar (a /255, b 1 = the player's); 1: troop size a/b; game screen coordinates of the unit */
typedef struct { int c0, r0, w, h; const uint32_t *px; } KawMinimap;    /* a pixel a map cell from (c0, r0) */
int kaw_info_marks(Snes *s, KawMark *out, int max);
bool kaw_info_minimap(Snes *s, KawMinimap *m);
double kaw_info_minimap_width(double fw);              /* its width in game pixels (at zoom 1) for a frame fw wide */
double kaw_info_minimap_cover(Snes *s, double fw);     /* how far down from the frame's top it reaches (game pixels at zoom 1), 0 not shown */
void kaw_info_set(bool minimap, bool unit_info);
bool kaw_info_minimap_on(void);
bool kaw_info_units_on(void);
void kaw_info_install(void);
void kaw_info_step(Snes *s);
void kaw_info_reset(void);
void kaw_rts_look_at(Snes *s, int x, int y);                        /* the camera to a map point (the minimap's click) */
/* builders place what they build (build.c, enhanced, mouse & keyboard /
 * touch): the catapult, tent and ladder boxes show a ghost of it that a left
 * click places; the head goes there and the game builds it */
typedef struct { int x, y, w, h; const uint32_t *px; uint8_t state; } KawGhost;   /* state 0 ok, 1 can't, 2 placed */
int kaw_build_ghosts(Snes *s, KawGhost *out, int max);
bool kaw_build_action(Snes *s, uint16_t g, uint16_t box);
bool kaw_build_placing(void);
void kaw_build_pointer(Snes *s, int wx, int wy, bool inside);
void kaw_build_click(Snes *s, int wx, int wy);
void kaw_build_press(Snes *s, int wx, int wy, bool drag);          /* the left button pressed on the map while placing (drag: a touch drag's start) */
void kaw_build_release(Snes *s, int wx, int wy);                    /* ... let go (the barrels' drag ends) */
bool kaw_build_drags(void);                                         /* placing the barrels: a drag chooses them (a touch drag doesn't scroll) */
void kaw_build_cancel(void);
void kaw_build_step(Snes *s);
void kaw_build_reset(void);
void kaw_build_install(void);
int kaw_build_box(uint16_t g);
void kaw_build_status(Snes *s, char *buf, int size);
bool kaw_rts_walk_unit(Snes *s, uint16_t unit, int d);              /* (sandbox: the game's walk command) */
/* the game's pointer isn't drawn (the computer's is over the play area) */
bool kaw_rts_hide_pointer(Snes *s);
/* the game draws its own pointer under the computer's (menus, status bar):
 * the front end hides the computer's cursor then */
bool kaw_rts_game_cursor(Snes *s);
/* the orders in progress: segments of the game's screen, x0 y0 x1 y1 kind:
 * each route from the unit's feet through its turns, ladders and drops to the
 * point (kind 1: the last segment, a ring at its end); kind 2: a refused
 * order's cross at x1 y1. Returns how many. */
int kaw_rts_orders(Snes *s, int seg[][5], int max);
/* for mouse.c / pointer.c / input.c */
bool kaw_rts_may_wait(Snes *s);
uint16_t kaw_rts_place(Snes *s);
void kaw_rts_frame(Snes *s);
bool kaw_rts_menu_pointer(Snes *s, int *x, int *y);

/* translated routines, named after what they do; the comment at each
 * definition gives the original address */
void kaw_decompress(Snes *s);          /* 02:E108 */
void kaw_obj_alloc(Snes *s);           /* 0E:8FCF */
void kaw_obj_free(Snes *s);            /* 0E:8FF9 */
void kaw_draw_object(Snes *s);         /* 0F:F400 */
void kaw_build_sprites(Snes *s);       /* 0F:ECAD */
void kaw_grid_clear(Snes *s);          /* 04:B80A */
void kaw_grid_mark(Snes *s);           /* 04:B915 */
void kaw_apply_velocity(Snes *s);      /* 0E:AC25 */
void kaw_tile_addr_below(Snes *s);     /* 0E:AF92 */
void kaw_tile_addr(Snes *s);           /* 0E:AFB0 */
void kaw_read_tiles(Snes *s);          /* 0E:AC49 */
void kaw_terrain(Snes *s);             /* 0E:AC73 */
void kaw_edge_check(Snes *s);          /* 0E:AE6D */
void kaw_animate_tiles(Snes *s);       /* 04:CFBD */
void kaw_scroll_accumulators(Snes *s); /* 0D:F009 */
void kaw_follow_waypoint(Snes *s);     /* 0E:A257 */
void kaw_update_objects(Snes *s);      /* 0E:875F */
void kaw_unit_walk(Snes *s);           /* 0E:A1F0, object state handler */
void kaw_script_credits_text(Snes *s);  /* 0E:E71E */
void kaw_script_spawn_object(Snes *s);  /* 0E:E673 */
void kaw_script_spawn_unit(Snes *s);    /* 0E:E677 */
void kaw_credits_text(Snes *s);         /* 0D:F1E8 */
void kaw_text_cell(Snes *s);            /* 0D:F229 */
void kaw_ending_start(Snes *s);         /* 0E:E3BD */
void kaw_ending_next_frame(Snes *s);    /* 0E:E424 */
void kaw_boss21_attr_clear(Snes *s);    /* 0E:D0B8 */
void kaw_attr_clear(Snes *s);           /* 0E:D0E3 */
void kaw_collide(Snes *s);             /* 0E:C107 */
void kaw_random(Snes *s);              /* 0E:9379 */
void kaw_hud_update(Snes *s);          /* 04:CD69 */
void kaw_turn_at_edge(Snes *s);        /* 0E:B309, handler tail */
void kaw_move(Snes *s);                /* 0E:8D29 */
void kaw_camera_follow(Snes *s);       /* 0F:EB37 */
void kaw_grid_walk(Snes *s);           /* 0D:F2A8 */
void kaw_spawn(Snes *s);               /* 0E:BD56 */
void kaw_fall(Snes *s);                /* 0E:890B, object state handler */
void kaw_fly(Snes *s);                 /* 0E:88BA, object state handler */
void kaw_find_animated_tiles(Snes *s); /* 0D:E5E7 */
void kaw_collision_swap(Snes *s);      /* 0E:C24A */
void kaw_pair_handler(Snes *s);        /* 0E:C22F */

/* ---- In-game menus (src/game/menus.c) ----
 * Enhanced mode only (not installed in faithful mode): the main menu gets
 * Load (greyed for now) and Options; Start in a level opens a pause menu
 * (Resume, Options, Save / Load greyed, Main menu). Built with the game's
 * own menu engine. The front end provides the settings: */
typedef enum {
  KAW_OPT_WIDESCREEN,   /* 0 / 1 */
  KAW_OPT_ZOOM,         /* percent (100 = normal) */
  KAW_OPT_FULLSCREEN,   /* 0 / 1 */
  KAW_OPT_INPUT,        /* 0 = joypad, 1 = SNES Mouse, 2 = mouse & keyboard (rts.c) */
  KAW_OPT_MUSIC_SPEED,  /* 1 = music speeds up with the game, 0 = normal tempo */
  KAW_OPT_COUNT
} KawOption;
/* key mapping rows, in this order */
enum { KAW_KEY_UP, KAW_KEY_DOWN, KAW_KEY_LEFT, KAW_KEY_RIGHT, KAW_KEY_START, KAW_KEY_SELECT,
       KAW_KEY_A, KAW_KEY_B, KAW_KEY_X, KAW_KEY_Y, KAW_KEY_L, KAW_KEY_R, KAW_KEY_COUNT };
typedef struct KawFrontend {
  void *user;
  int (*get)(void *user, KawOption o);
  void (*set)(void *user, KawOption o, int value);
  /* name of the key for a row (at most 6 characters shown) */
  const char *(*key_name)(void *user, int key);
  /* the next key pressed becomes this row's key (Esc cancels); while it
   * waits, capturing() is true and the game gets no keys */
  void (*capture_key)(void *user, int key);
  bool (*capturing)(void *user);
  void (*reset_keys)(void *user);
  /* hero mode (docs/MODES.md, src/hero): the set-up screen's Start; the
   * front end runs hero mode instead of the game until it ends, then the
   * menu goes on where it was. NULL: hero mode isn't offered (greyed) */
  void (*start_hero)(void *user, int team_size, int side, int ai_level);
} KawFrontend;
void kaw_menus_install(Snes *s, const KawFrontend *fe);
/* Saves (src/game/save.c, docs/MENUS.md): slot 0 is the autosave (written as
 * each level starts), 1-6 the player's. The front end stores the files: */
#define KAW_SAVE_SLOTS 6
enum { KAW_RESUME_PAUSE = 1, KAW_RESUME_HERE = 0 };
typedef struct KawSaveHost {
  void *user;
  bool (*store)(void *user, int slot, const uint8_t *data, size_t n);
  size_t (*fetch)(void *user, int slot, uint8_t *data, size_t max);   /* 0: none */
  int64_t (*now)(void *user);                                         /* seconds since 1970 (NULL: the C library's) */
} KawSaveHost;
typedef struct { bool used, autosave; int resume, level; int64_t time; } KawSaveInfo;
void kaw_save_set_host(const KawSaveHost *host);
void kaw_save_install(Snes *s);
bool kaw_save_allowed(Snes *s);                         /* in a game level (not a custom one, not the editor) */
bool kaw_save_snapshot(Snes *s, int slot, const void *snapshot, int level);   /* a snes_save_state buffer into slot 1-6 */
const KawSaveInfo *kaw_save_info(Snes *s, int slot);
bool kaw_save_any(Snes *s);
bool kaw_save_fetch(Snes *s, int slot);                 /* read a slot to load ... */
const uint8_t *kaw_save_fetched(size_t *n, int *resume);   /* ... its portable state */
void kaw_save_after_load(Snes *s);                      /* our own state after a load */
const char *kaw_level_name(int level);                  /* "Real World 2" ($FE), menus.c */
/* The menu pointer and buttons (src/game/pointer.c): 0E:E98E, 0E:EA67 */
void kaw_hud_counts(Snes *s);         /* 04:D046 */
void kaw_find_tile_pairs(Snes *s);    /* 0D:E858 */
void kaw_drop_fall(Snes *s);          /* 0E:9A05, object state handler */
void kaw_drop_splash(Snes *s);        /* 0E:9A56, object state handler */
void kaw_tile_run_anim(Snes *s);      /* 0E:D1F7, object state handler */
void kaw_tile_column_anim(Snes *s);   /* 0E:D124, object state handler */
void kaw_unit_shoot(Snes *s);         /* 0E:9F54, object state handler */
void kaw_unit_ready_shoot(Snes *s);   /* 0E:9F07, secondary handler */
void kaw_unit_fire(Snes *s);          /* 0E:B896, object state handler */
void kaw_spawn_puff(Snes *s);         /* 0E:B92A */
/* the units' actions (actions.c) */
void kaw_map_addr_rts(Snes *s);       /* 0E:E213, the head's map address */
void kaw_map_addr_rtl(Snes *s);       /* 0E:E20F */
void kaw_test_hazards(Snes *s);       /* 0B:ED44 */
void kaw_test_walls(Snes *s);         /* 0B:EDA5 */
void kaw_test_door(Snes *s);          /* 0B:EE03 */
void kaw_test_ground(Snes *s);        /* 0B:EE43 */
void kaw_test_ladder(Snes *s);        /* 0B:EEB7 */
void kaw_test_ahead(Snes *s);         /* 0B:EF66 */
void kaw_box_action(Snes *s);         /* 0E:930F */
bool kaw_box_action_checkable(Snes *s);
void kaw_troop_action(Snes *s);       /* 0E:932E */
void kaw_troop_unit(Snes *s);         /* 0E:D5AC */
void kaw_catapult_start_near(Snes *s); /* 0E:D5BD */
void kaw_action_clear_rts(Snes *s);   /* 0E:D59F */
void kaw_action_clear_rtl(Snes *s);   /* 0E:D59B */
void kaw_troop_workers(Snes *s);      /* 0E:E16B */
void kaw_troop_gathered_rts(Snes *s); /* 0E:E19B */
void kaw_troop_gathered_rtl(Snes *s); /* 0E:E197 */
void kaw_troop_take_rts(Snes *s);     /* 0E:E1D9 */
void kaw_troop_take_rtl(Snes *s);     /* 0E:E1D5 */
void kaw_troop_release_follower(Snes *s);   /* 0E:E13C */
void kaw_spawn_pole(Snes *s);         /* 0E:DA1E */
void kaw_spawn_tent(Snes *s);         /* 0E:DA24 */
void kaw_spawn_tent_here(Snes *s);    /* 04:D5FD */
void kaw_spawn_piece_rts(Snes *s);    /* 0E:E08E */
void kaw_spawn_piece_rtl(Snes *s);    /* 0E:E08A */
void kaw_catapult_start(Snes *s);     /* 0D:F7A6 */
void kaw_pole_here(Snes *s);          /* 0D:F8C9 */
void kaw_tent_action(Snes *s);        /* 0D:F7F0 */
void kaw_ram_action(Snes *s);         /* 0D:F8F7 */
void kaw_barrels_action(Snes *s);     /* 0D:F964 */
void kaw_ladder_action(Snes *s);      /* 0D:F9AB */
void kaw_catapult_init(Snes *s);      /* 0D:FA80 */
void kaw_tent_moved(Snes *s);         /* 0D:FAD9 */
void kaw_barrel_init(Snes *s);        /* 0D:FB11 */
void kaw_map_copy_put(Snes *s);       /* 0E:DF67 */
void kaw_work_anim(Snes *s);          /* 0E:D73D */
void kaw_work_anim_drawn(Snes *s);    /* 0E:D735 */
void kaw_work_anim_long(Snes *s);     /* 0E:D731 */
void kaw_catapult_wait(Snes *s);      /* 0E:D5C2, handler2 */
void kaw_catapult_make(Snes *s);      /* 0E:D639, handler2 */
void kaw_tent_up(Snes *s);            /* 0E:DC5C, handler2 */
void kaw_barrel_drop(Snes *s);        /* 0E:DF7B, handler2 */
void kaw_barrel_fall(Snes *s);        /* 0E:E019, handler */
void kaw_ladder_build(Snes *s);       /* 0E:E0AE, handler2 */
void kaw_ram_gather(Snes *s);         /* 0E:DC9B, handler2 */
void kaw_ram_carry(Snes *s);          /* 0E:DD7D, handler2 */
void kaw_ram_knock(Snes *s);          /* 0E:DE40, handler2 */
void kaw_door_open(Snes *s);          /* 0E:DECE */
void kaw_catapult_worker(Snes *s);    /* 0E:D6C7, handler2 */
void kaw_catapult_helpers(Snes *s);   /* 0E:D7E8, handler2 */
void kaw_catapult(Snes *s);           /* 0E:D80D, handler: the catapult object */
void kaw_catapult_left(Snes *s);      /* 0E:D9E4, handler */
void kaw_catapult_blink(Snes *s);     /* 0E:D9F8, handler */
void kaw_walk_towards(Snes *s);       /* 0E:D542 */
void kaw_unit_drop_out(Snes *s);      /* 0D:FA5C */
void kaw_ram_troop_home(Snes *s);     /* 0E:D56E */
void kaw_archers_attack(Snes *s);     /* 0E:854C */
void kaw_archers_low(Snes *s);        /* 0E:852B */
void kaw_archers_mid(Snes *s);        /* 0E:8536 */
void kaw_archers_high(Snes *s);       /* 0E:8541 */
void kaw_spawn_arrow(Snes *s);        /* 0E:8FAC */
void kaw_archer_wait(Snes *s);        /* 0E:8E15, handler2 */
void kaw_archer_shoot(Snes *s);       /* 0E:8E43, handler2 */
void kaw_king_give_up(Snes *s);       /* 0E:850C */
void kaw_guard_action(Snes *s);       /* 0E:9218 */
void kaw_king_spell_1(Snes *s);       /* 0E:923A (and _2 9248, _3 9256, _4 9264) */
void kaw_king_spell_2(Snes *s);
void kaw_king_spell_3(Snes *s);
void kaw_king_spell_4(Snes *s);
void kaw_place_block(Snes *s);        /* 04:D60A */
void kaw_class4_action(Snes *s);      /* 0E:8641 */
void kaw_class4_acting(Snes *s);      /* 0E:86A1, handler2 */
void kaw_spread_source(Snes *s);      /* 0E:96A5, handler */
void kaw_spread(Snes *s);             /* 0E:96F1, handler */
void kaw_drop_bomb(Snes *s);          /* 0E:86EF */
void kaw_debris(Snes *s);             /* 0E:8EDF */
void kaw_bomb(Snes *s);               /* 0E:8797, handler */
void kaw_cast_start(Snes *s);         /* 0E:9550 */
void kaw_cast(Snes *s);               /* 0E:9A66 */
void kaw_cast_0(Snes *s);             /* 0E:9940 */
void kaw_cast_2(Snes *s);             /* 0E:9AD2 */
void kaw_cast_4(Snes *s);             /* 0E:9ABB */
void kaw_cast_10(Snes *s);            /* 0E:9C16 */
void kaw_cast_12(Snes *s);            /* 0E:9980 */
void kaw_cast_14(Snes *s);            /* 0E:9894 */
void kaw_cast_16(Snes *s);            /* 0E:990C */
void kaw_cast_18(Snes *s);            /* 0E:98E6 */
void kaw_catapult_troop(Snes *s);     /* 0E:D75A */
void kaw_spell_strength(Snes *s);       /* 0E:9ADB */
void kaw_spell_heal(Snes *s);           /* 0E:994E */
void kaw_spell_protect(Snes *s);        /* 0E:9AC4 */
void kaw_spell_kill(Snes *s);           /* 0E:98EF */
void kaw_spell_halve(Snes *s);          /* 0E:9989 */
void kaw_spell_cloud(Snes *s);          /* 0E:9C1F */
void kaw_action_home(Snes *s);            /* 0E:D4E4 */
void kaw_spell_cloud_step(Snes *s);     /* 0E:9C48 (jump: ends at 0E:877D) */
void kaw_pipe_wait(Snes *s);            /* 0E:A993 (jump) */
void kaw_pipe_enter(Snes *s);           /* 0E:AA7F (jump) */
void kaw_pipe_leave(Snes *s);           /* 0E:AADB (jump) */
void kaw_snake_wait(Snes *s);           /* 0E:A703 (jump) */
void kaw_snake_ride(Snes *s);           /* 0E:A786 (jump) */
void kaw_cast_after(Snes *s);           /* 0E:957B (jump) */
void kaw_cast_appear(Snes *s);          /* 0E:95B6 (jump) */
void kaw_cast_resume(Snes *s);          /* 0E:95CF (jump) */
void kaw_free_when_done(Snes *s);     /* 0E:95E3, object state handler */
void kaw_free_when_done2(Snes *s);    /* 0E:9698, object state handler */
void kaw_sparks(Snes *s);             /* 0E:9638, object state handler */
void kaw_triple_sparkle(Snes *s);     /* 0E:D491, secondary handler */
void kaw_near_special(Snes *s);       /* 0E:94B1 */
void kaw_input_mode(Snes *s);         /* 04:C111 */
void kaw_maybe_sparkle(Snes *s);      /* 0E:9843 */
void kaw_check_lists(Snes *s);        /* 04:C564 */
void kaw_frame_timers(Snes *s);       /* 0E:82CE */
void kaw_frame_counters(Snes *s);     /* 0E:84F3 */
void kaw_select_valid_unit(Snes *s);  /* 04:D200 */
void kaw_select_next_unit(Snes *s);   /* 04:D221 */
void kaw_nearest_unit(Snes *s);       /* 04:D255 */
void kaw_joypad(Snes *s);             /* 04:C356 (rest of 04:C33F) */
void kaw_trail_start(Snes *s);          /* 0E:B15A */
void kaw_trail(Snes *s);                /* 0E:B176 */
void kaw_mouse_pick(Snes *s);           /* 04:BE8C */
void kaw_level_palette(Snes *s);        /* 0D:E333 */
void kaw_unit_blocks_init(Snes *s);     /* 0D:EF9C */
void kaw_screen_palette(Snes *s);       /* 04:B67D */
void kaw_screen_vram_address(Snes *s);  /* 04:B6AE */
void kaw_screen_jsl(Snes *s);           /* 04:B75A */
bool kaw_screen_jsl_checkable(Snes *s);
void kaw_screen_call(Snes *s);          /* 04:B798 */
void kaw_script_vram_copy(Snes *s);   /* 04:B6C0 */
void kaw_load_fade_in(Snes *s);         /* 0D:E3BE (jump: after the wait at 0D:E3BA) */
void kaw_load_map(Snes *s);             /* 0D:E3E4 (jump: ends at the hooks at 0D:E407) */
void kaw_load_tiles(Snes *s);           /* 0D:E40C (jump) */
void kaw_load_tiles_2(Snes *s);         /* 0D:E42B (jump) */
void kaw_fade_out_start(Snes *s);       /* 0D:E44B (jump: ends at the wait 0D:E467) */
void kaw_fade_out_step(Snes *s);        /* 0D:E46D (jump) */
void kaw_fade_out_1c(Snes *s);          /* 0D:E460 (jump: level $1C, after its wait) */
void kaw_text_screen(Snes *s);          /* 0D:EB84 (jump: ends at the wait 0D:EC0B) */
void kaw_text_screen_fade(Snes *s);     /* 0D:EC0F (jump) */
void kaw_text_screen_end(Snes *s);      /* 0D:EC32 (rtl) */
void kaw_unpack(Snes *s);               /* 0D:F79D */
void kaw_level_attrs(Snes *s);          /* 0D:EA3C */
void kaw_unpack_2000(Snes *s);          /* 0D:EB5C */
void kaw_level_gfx_1(Snes *s);          /* 0D:EAEE (jump) */
void kaw_level_gfx_2(Snes *s);          /* 0D:EB0D (jump) */
void kaw_level_gfx_3(Snes *s);          /* 0D:EB1F (jump) */
void kaw_level_gfx_4(Snes *s);          /* 0D:EB38 */
void kaw_stream_start(Snes *s);         /* 0D:F724 (jump: ends at the wait 0D:F750) */
void kaw_unpack_stream(Snes *s);        /* 0D:F70E (jump) */
void kaw_stream_next(Snes *s);          /* 0D:F754 (jump: ends at 0D:F750 or 0D:F765) */
void kaw_copy_to_buffer(Snes *s);     /* 0D:F782 (in 0D:F781) */
void kaw_scene_setup(Snes *s);        /* 0E:EE7B */
bool kaw_joypad_guard(Snes *s);
void kaw_input_frame(Snes *s);
void kaw_mouse_read(Snes *s);         /* 04:C15C (mouse.c) */
void kaw_mouse_speed(Snes *s);          /* 04:C1D9 */
void kaw_mouse_motion(Snes *s);       /* 04:BD64 */
void kaw_mouse_clamp(Snes *s);        /* 04:BCEC */
void kaw_mouse_level(Snes *s);        /* 04:BB06 */
void kaw_mouse_scroll(Snes *s);       /* 04:BB59 (an enhancement) */
void kaw_mouse_edge_scroll(Snes *s);  /* 04:BB5B */
bool kaw_mouse_edge_scroll_guard(Snes *s);
void kaw_face_by_speed(Snes *s);      /* 0E:CB44 */
void kaw_knock(Snes *s);              /* 0E:CB58 */
void kaw_spark_at(Snes *s);           /* 0E:CA45 */
void kaw_spark_and_knock(Snes *s);    /* 0E:CA1E */
void kaw_damage(Snes *s);             /* 0E:C271 */
void kaw_unit_note5(Snes *s);         /* 0E:C292 */
void kaw_unit_note_m17(Snes *s);      /* 0E:C2A8 */
void kaw_recover(Snes *s);            /* 0E:CA8A */
void kaw_kill(Snes *s);               /* 0E:9D32 */
void kaw_hooked(Snes *s);             /* 0E:BA38 */
void kaw_troop_unit_at(Snes *s);      /* 0E:AA1F */
void kaw_exit_at_marker(Snes *s);       /* 0E:A549 */
/* bosses.c: level 4's critters, level 11's Steam Hammer */
void kaw_to_position_of(Snes *s);     /* 0E:F30B */
void kaw_critter_roam(Snes *s);       /* 0E:F481 */
void kaw_critter_held(Snes *s);       /* 0E:F406 */
void kaw_critter_carried(Snes *s);    /* 0E:F440 */
void kaw_critter_fall(Snes *s);       /* 0E:F52E */
void kaw_critter_hit(Snes *s);        /* 0E:F58C */
void kaw_critter_knocked(Snes *s);    /* 0E:F563 */
void kaw_critter_gone(Snes *s);       /* 0E:F5A7 */
void kaw_boss4_catch(Snes *s);        /* 0E:F5B4 */
void kaw_boss4_eat(Snes *s);          /* 0E:F5E2 */
void kaw_hammer(Snes *s);             /* 0E:F652 */
void kaw_hammer_left(Snes *s);        /* 0E:F75F */
void kaw_hammer_right(Snes *s);       /* 0E:F79A */
void kaw_hammer_spawner(Snes *s);     /* 0E:F7D5 */
void kaw_boss_parts(Snes *s);         /* 0E:FC6C */
void kaw_boss_script(Snes *s);        /* 0E:F05A */
void kaw_part_palette(Snes *s);       /* 0E:F16B */
void kaw_boss4_palette(Snes *s);      /* 0E:F158 */
void kaw_boss21_palette(Snes *s);     /* 0E:FECE */
void kaw_boss4(Snes *s);              /* 0E:F144 */
void kaw_hammer_rise(Snes *s);        /* 0E:F80C */
void kaw_hammer_top(Snes *s);         /* 0E:F834 */
void kaw_hammer_drop(Snes *s);        /* 0E:F842 */
void kaw_hammer_steam(Snes *s);       /* 0E:F866 */
void kaw_hammer_spark(Snes *s);       /* 0E:FAEB */
void kaw_hammer_hit(Snes *s);         /* 0E:FB20 */
void kaw_boss4_held(Snes *s);         /* 0E:F37B */
void kaw_boss4_carried(Snes *s);      /* 0E:F3B3 */
void kaw_boss21(Snes *s);             /* 0E:FE3B */
void kaw_boss21_gun(Snes *s);         /* 0E:FEF9 */
void kaw_home_in(Snes *s);            /* 0E:FF43 */
void kaw_boss21_cycle(Snes *s);       /* 0E:FF90 */
void kaw_shooter(Snes *s);            /* 0E:C2E1 */
void kaw_shoot_chance(Snes *s);       /* 0E:B9BE */
void kaw_handler_d4ac(Snes *s);       /* 0E:BA29 */
void kaw_carried(Snes *s);            /* 0E:BA9B */
void kaw_gunner(Snes *s);             /* 0E:B969 */
void kaw_drop(Snes *s);               /* 0E:B286 */
void kaw_burst_at(Snes *s);           /* 0E:95F3 */
void kaw_action_done(Snes *s);        /* 0E:85D1 */
void kaw_puff_below(Snes *s);         /* 0E:DB82 */
void kaw_type_palette(Snes *s);       /* 0E:9BF6 */
void kaw_effects(Snes *s);            /* 0E:AFCD */
void kaw_turn_flag(Snes *s);          /* 0E:AFE7 */
void kaw_effect_health(Snes *s);      /* 0E:9B87 */
void kaw_effect_strength(Snes *s);    /* 0E:9BB9 */
void kaw_start_dying(Snes *s);        /* 0E:A136 */
void kaw_push_limit(Snes *s);         /* 0B:ECEE */
void kaw_mover_start(Snes *s);        /* 0E:D0EB */
void kaw_special_walk(Snes *s);       /* 0E:C8C7 */
void kaw_special_done(Snes *s);       /* 0E:C8FE */
void kaw_settle(Snes *s);             /* 0E:B257 */
void kaw_break_up(Snes *s);           /* 0E:D4AC */
void kaw_hit_anim(Snes *s);           /* 0E:85A8 */
void kaw_die_anim(Snes *s);           /* 0E:9FD8 */
void kaw_spawn_offset(Snes *s);       /* 0E:A061 */
void kaw_assign_unit_type(Snes *s);   /* 04:C636 */
void kaw_joypad_y(Snes *s);           /* 04:C4DB */
void kaw_turn_right(Snes *s);         /* 04:C055 */
void kaw_turn_left(Snes *s);          /* 04:C09E */
void kaw_joypad_right(Snes *s);       /* 04:C029 */
void kaw_joypad_left(Snes *s);        /* 04:C034 */
void kaw_make_king(Snes *s);          /* 0E:BCF1 */
void kaw_tiles_free(Snes *s);         /* 0E:B764 */
void kaw_spawn_typed(Snes *s);        /* 0E:B7E5 */
void kaw_unit_leave(Snes *s);         /* 0E:8D67 */
void kaw_turn_round(Snes *s);         /* 0E:B38E */
void kaw_turning(Snes *s);            /* 0E:B3CF */
void kaw_group_alloc(Snes *s);        /* 0E:E272 */
void kaw_find_unit_of_type(Snes *s);  /* 04:BF5B */
void kaw_type_upload1(Snes *s);      /* 04:CBCD */
void kaw_type_upload2(Snes *s);      /* 04:CBFF */
void kaw_boss_hold(Snes *s);            /* 0E:F192 */
void kaw_boss_go_left(Snes *s);         /* 0E:F1A6 */
void kaw_boss4_puff(Snes *s);           /* 0E:F625 */
void kaw_random_near(Snes *s);          /* 0E:A09D */
void kaw_unit_step(Snes *s);            /* 04:C7DE */
void kaw_leader_handover(Snes *s);      /* 0E:8D44 */
void kaw_troop_new(Snes *s);            /* 0E:E231 */
void kaw_piece(Snes *s);                /* 0E:8F74 */
void kaw_burst_pieces(Snes *s);         /* 0E:A02D */
void kaw_boss_go_right(Snes *s);        /* 0E:F1DB */
void kaw_boss_walk_left(Snes *s);       /* 0E:F6A0 */
void kaw_boss_walk_right(Snes *s);      /* 0E:F6EA */
void kaw_boss_stop(Snes *s);            /* 0E:F731 */
void kaw_spark(Snes *s);                /* 0E:FB47 */
void kaw_followed_countdown(Snes *s);   /* 0E:A013 */
void kaw_level_display_start(Snes *s);  /* 0E:BC3B */
void kaw_level_display_on(Snes *s);     /* 0E:BC72 */
void kaw_copy_sound_data_install(Snes *s);   /* 0E:BF95, 0E:BFA4 */
void kaw_list_upload_3(Snes *s);        /* 04:CCE5 */
void kaw_list_upload_2(Snes *s);        /* 04:CD23 */
void kaw_type_upload3(Snes *s);      /* 04:CC35 */
void kaw_type_upload4(Snes *s);      /* 04:CC6B */
void kaw_type_upload5(Snes *s);      /* 04:CCA1 */
void kaw_level_kind_setup(Snes *s);   /* 0E:BC7B */
void kaw_level_camera_setup(Snes *s); /* 0D:E8ED */
void kaw_level_tables(Snes *s);       /* 0D:E999 */
void kaw_level_events(Snes *s);       /* 0D:EA62 */
void kaw_unit_slots_init(Snes *s);    /* 0D:EAC1 */
void kaw_panel_tables_init(Snes *s);  /* 0D:E578 */
void kaw_hdma_tables(Snes *s);        /* 0D:EC80 */
void kaw_text_screen_setup(Snes *s);  /* 04:B588 */
void kaw_text_buffer_clear(Snes *s);   /* 04:B407 */
void kaw_cutscene_hdma(Snes *s);       /* 04:B5B7 (jump: ends at the wait 04:B623) */
void kaw_scene_driver_end(Snes *s);  /* 0E:E4BA */
void kaw_number_tiles(Snes *s);       /* 0D:F04D */
void kaw_level_entry(Snes *s);        /* 0D:F0E3 */
void kaw_level_options(Snes *s);      /* 0D:F0F5 */
void kaw_script_advance(Snes *s);      /* 0E:E5F2 */
void kaw_script_pick(Snes *s);         /* 0E:E5FC */
void kaw_script_step(Snes *s);         /* 0E:E598 */
void kaw_script_wait(Snes *s);         /* 0E:E614 */
void kaw_script_wait10(Snes *s);       /* 0E:E62A */
void kaw_script_leader_c034(Snes *s); /* 0E:E659 */
void kaw_script_send(Snes *s);        /* 0E:E6CF */
void kaw_script_box(Snes *s);         /* 0E:E6FC */
void kaw_script_box_end(Snes *s);     /* 0E:E709 */
void kaw_send_type(Snes *s);          /* 04:C658 */
void kaw_spell_shot(Snes *s);         /* 0E:989D */
void kaw_script_state2(Snes *s);       /* 0E:E649 */
void kaw_script_state3(Snes *s);       /* 0E:E651 */
void kaw_script_leader(Snes *s);       /* 0E:E666 */
void kaw_script_text(Snes *s);         /* 0E:E710 */
void kaw_script_vblank(Snes *s);       /* 0E:E777 */
void kaw_script_up(Snes *s);           /* 0E:E78A */
void kaw_script_down(Snes *s);         /* 0E:E7A8 */
void kaw_script_call(Snes *s);         /* 0E:E7C3 */
void kaw_script_return(Snes *s);       /* 0E:E7F0 */
void kaw_joypad_up(Snes *s);        /* 04:C005 */
void kaw_joypad_down(Snes *s);      /* 04:C017 */
void kaw_jl_left(Snes *s);          /* 04:BFD9 */
void kaw_jl_right(Snes *s);         /* 04:BFDD */
void kaw_jl_up(Snes *s);            /* 04:BFE1 */
void kaw_jl_down(Snes *s);          /* 04:BFE5 */
void kaw_jl_up_left(Snes *s);       /* 04:BFE9 */
void kaw_menu_brighten(Snes *s);       /* 0E:E96F */
void kaw_pause_brighten_step(Snes *s); /* 0E:93EF */
void kaw_jl_up_right(Snes *s);      /* 04:BFF0 */
void kaw_jl_down_left(Snes *s);     /* 04:BFF7 */
void kaw_jl_down_right(Snes *s);    /* 04:BFFE */
void kaw_leader_stop(Snes *s);      /* 04:BFC1 */
void kaw_joypad_new(Snes *s);       /* 04:C33F */
bool kaw_joypad_new_guard(Snes *s);
void kaw_clear_move_bit7(Snes *s);  /* 0D:F65A */
void kaw_menu_pointer_place(Snes *s); /* 0E:EF68 */
void kaw_sound_cmd4_once(Snes *s);  /* 04:D5E5 */
void kaw_screen_step(Snes *s);      /* 04:B646 */
bool kaw_screen_step_checkable(Snes *s);
void kaw_screen_end(Snes *s);       /* 04:B675 */
void kaw_script_skip_a(Snes *s);   /* 04:B660 */
void kaw_menu_loop(Snes *s);       /* 0E:EA9C */
void kaw_screen_return(Snes *s);    /* 04:B7F2 */
void kaw_start_23c2(Snes *s);       /* 0E:D32C */
void kaw_start_2a4c(Snes *s);       /* 0E:D41C */
void kaw_count_to_b199(Snes *s);    /* 0E:B2F0 */
void kaw_count_to_b2e0(Snes *s);      /* 0E:B2CF */
void kaw_anim_then_free(Snes *s);     /* 0E:B2E0, 0E:9E04, 0E:DBCB */
void kaw_anim_then_free_y(Snes *s);   /* 0E:A054, 0E:CA7D */
void kaw_set_6601_2cc(Snes *s);       /* 0E:EBDC */
void kaw_set_menu_4e(Snes *s);        /* 0E:EBA9 */
void kaw_set_menu_148(Snes *s);       /* 0E:EBBA */
void kaw_set_menu_380(Snes *s);       /* 0E:EBCB */
void kaw_menu_back(Snes *s);          /* 0E:EC23 */
void kaw_password_flip(Snes *s);      /* 0E:EB93 */
void kaw_option_down(Snes *s);        /* 0E:EBED */
void kaw_option_up(Snes *s);          /* 0E:EC08 */
void kaw_password_check(Snes *s);     /* 0E:ECF7 */
void kaw_camera_mode3_done(Snes *s);  /* 0E:C39B, 0E:8ACE */
void kaw_wait_near_special(Snes *s);  /* 0E:9425 */
void kaw_wait_1e(Snes *s);            /* 0E:C66D */
void kaw_free_now(Snes *s);           /* 0E:8CBA */
void kaw_set_6603_e973(Snes *s);      /* 0E:EB89 */
void kaw_wander_then_free(Snes *s);   /* 0E:A08D */
void kaw_pair_b0a9(Snes *s);        /* 0E:B0A9 */
void kaw_pair_b0c4(Snes *s);        /* 0E:B0C4 */
void kaw_held_object(Snes *s);      /* 0E:B0FB */
void kaw_new_12b8(Snes *s);         /* 0E:A0D1 */
void kaw_pieces_c857(Snes *s);      /* 0E:C857 */
void kaw_leave_troop(Snes *s);      /* 0E:A4F6 */
void kaw_mouse_panel_click(Snes *s); /* 04:BF8D */
void kaw_burst_to_8cba(Snes *s);    /* 0E:BBDD */
void kaw_shooter_start(Snes *s);    /* 0E:C2BE */
void kaw_puff_near(Snes *s);        /* 0E:F2F3 */
void kaw_new_0444(Snes *s);         /* 0E:F7F0 */
void kaw_panel_start(Snes *s);      /* 0E:BC1C */
void kaw_screen_poke8(Snes *s);     /* 04:B6EB */
void kaw_screen_poke16(Snes *s);    /* 04:B70C */
void kaw_screen_poke_end(Snes *s); /* 04:B702, 04:B721 */
void kaw_demo_input(Snes *s);       /* 04:C24F */
bool kaw_demo_input_guard(Snes *s);
bool kaw_demo_may_wait(Snes *s);
void kaw_title_demo(Snes *s);        /* 0E:E465 */
void kaw_title_demo_play(Snes *s);   /* 0E:E492 */
void kaw_title_demo_screen(Snes *s); /* 0E:E496 */
void kaw_title_demo_end(Snes *s);    /* 0E:E499 */
void kaw_ram_part(Snes *s);          /* 0D:FB91 */
void kaw_blink_then_free(Snes *s);   /* 0E:A17E */
void kaw_die_blinking(Snes *s);      /* 0E:A128 */
void kaw_spell_above(Snes *s);       /* 0E:9915 */
void kaw_sound_effect(Snes *s);      /* 0E:BFDC */
void kaw_sound_effect_long(Snes *s); /* 0E:C09E */
bool kaw_sound_effect_checkable(Snes *s);
void kaw_new_1438(Snes *s);         /* 0E:9417 */
void kaw_count_to_a1f0(Snes *s);    /* 0E:E38A */
void kaw_copy_speed_0771(Snes *s);  /* 0E:93F4 */
void kaw_count_to_d2e0(Snes *s);    /* 0E:D2BB */
void kaw_anim_to_a1f0(Snes *s);     /* 0E:D2E0 */
void kaw_anim_to_a1f0_short(Snes *s);  /* 0E:D345 */
void kaw_level_words_ff21(Snes *s); /* 0D:F6EB */
void kaw_copy_long_45(Snes *s);    /* 0D:F767 */
void kaw_level_title(Snes *s);     /* 0D:F636 */
void kaw_clear_text_long(Snes *s);    /* 0E:E75B */
void kaw_script_operands(Snes *s);    /* 0E:EAB9 */
void kaw_menu_operands(Snes *s);      /* 0E:EAD2 */
void kaw_menu_text(Snes *s);          /* 0E:EAEB */
void kaw_menu_button(Snes *s);        /* 0E:EAFB */
void kaw_text(Snes *s);               /* 0E:E839 */
void kaw_joypad_actions(Snes *s);     /* 04:C48D */
bool kaw_joypad_actions_guard(Snes *s);
void kaw_joypad_after_action(Snes *s); /* 04:C4AA */
bool kaw_joypad_after_action_guard(Snes *s);
void kaw_menu_buttons(Snes *s);        /* 0E:E974 */
void kaw_menu_script_long(Snes *s);    /* 0E:EF9A */
void kaw_new_11b8(Snes *s);           /* 0E:EF5C */
void kaw_barrels_action_near(Snes *s); /* 0E:DF76 */
void kaw_object_step_8d67(Snes *s);    /* 0E:86BD */
void kaw_camera_pick(Snes *s);        /* 04:C5C7 */
bool kaw_input_frame_guard(Snes *s);
bool kaw_input_may_wait(Snes *s);
void kaw_gameplay_after_input(Snes *s);   /* 0E:823A */
void kaw_gameplay_fade_out(Snes *s);    /* 0E:8294 (jump: the level's end, after its wait) */
void kaw_gameplay_end(Snes *s);         /* 0E:82C4 (rtl) */
void kaw_frame_wait(Snes *s);           /* the `lda $aa` frame wait loops (jump natives) */
void kaw_boot_install(Snes *s);         /* 0E:8004, 0E:803C (mainloop.c), 0D:F039 */
void kaw_frame_waits_install(Snes *s);
void kaw_menu_setup(Snes *s);           /* 0E:E8AF (jump: ends at the menu loop 0E:E92B) */
void kaw_pause_start(Snes *s);          /* 0E:93AA (jump: the original pause, split at its waits) */
void kaw_pause_dim(Snes *s);            /* 0E:93BC (jump) */
void kaw_pause_input(Snes *s);          /* 0E:93CE (jump) */
void kaw_pause_brighten(Snes *s);       /* 0E:93E6 (jump) */
void kaw_menu_frame(Snes *s);           /* 0E:E92F (jump: ends at the wait 0E:E953 or 0E:E940) */
void kaw_menu_after_vblank(Snes *s);    /* 0E:E957 (jump: ends at 0E:E92B or 0E:E96F) */
void kaw_gameplay_start(Snes *s);       /* 0E:81B4 (jump: ends at 0E:8219) */
void kaw_gameplay_first_half(Snes *s);  /* 0E:8219, gameplay loop */
void kaw_gameplay_second_half(Snes *s); /* 0E:8236 */
void kaw_gameplay_next_frame(Snes *s);  /* 0E:827A */
void kaw_scene_frame_start(Snes *s);  /* 0E:E4F0, title / attract scene loop */
void kaw_scene_start(Snes *s);        /* 0E:E4D8 */
void kaw_scene_screen(Snes *s);       /* 0E:E808 */
void kaw_title_start(Snes *s);        /* 0E:E446 */
void kaw_title_after(Snes *s);        /* 0E:E45A */
void kaw_screen_script_run(Snes *s);  /* 04:B419 */
void kaw_rtl_only(Snes *s);           /* 04:B424 */
void kaw_menu_script(Snes *s);        /* 0E:E8A4 */
void kaw_screen_level_on(Snes *s);    /* 04:B425 */
void kaw_rts_only(Snes *s);
void kaw_main_new_game(Snes *s);      /* 0E:804E */
void kaw_main_title(Snes *s);         /* 0E:805D */
void kaw_main_after_title(Snes *s);   /* 0E:8061 */
void kaw_main_play(Snes *s);          /* 0E:8066 */
void kaw_main_menu(Snes *s);          /* 0E:806A */
void kaw_main_call_f0e3(Snes *s);     /* 0E:8079 */
void kaw_main_call_e1b9(Snes *s);     /* 0E:807D */
void kaw_main_level(Snes *s);         /* 0E:8081 */
void kaw_main_level_screen(Snes *s);  /* 0E:80A1 */
void kaw_main_outcome(Snes *s);       /* 0E:8091 */
void kaw_main_won(Snes *s);           /* 0E:8141 */
void kaw_main_score(Snes *s);         /* 0E:8148 */
void kaw_main_after_score(Snes *s);   /* 0E:814C */
void kaw_won_level(Snes *s);          /* 0E:80C0 */
void kaw_won_score(Snes *s);          /* 0E:80D2 */
void kaw_won_training(Snes *s);       /* 0E:8107 */
void kaw_won_last(Snes *s);           /* 0E:8123 */
void kaw_outcome_restart(Snes *s);    /* 0E:817F */
void kaw_outcome_restart_end(Snes *s); /* 0E:818C */
void kaw_screen_level_end(Snes *s);   /* 04:B353 */
void kaw_screen_004c(Snes *s);        /* 04:B37A */
void kaw_screen_00cc(Snes *s);        /* 04:B38A */
void kaw_screen_00da(Snes *s);        /* 04:B39C */
void kaw_screen_05fe(Snes *s);        /* 0E:E3A8 */
void kaw_scroll_script_05d0(Snes *s); /* 04:B43F */
void kaw_scroll_script_05dc(Snes *s); /* 04:B453 */
void kaw_scroll_script_0620(Snes *s); /* 04:B467 */
void kaw_scroll_script_06d6(Snes *s); /* 04:B47B */
void kaw_scroll_script_06e6(Snes *s); /* 04:B48F */
void kaw_scroll_script_start(Snes *s); /* 04:B541 */
void kaw_scroll_script_step(Snes *s);  /* 04:B543 */
void kaw_scroll_script_wait(Snes *s);  /* 04:B547 */
void kaw_scroll_script_next(Snes *s);  /* 04:B550 */
void kaw_text_upload_later(Snes *s);       /* 0E:E897 */
void kaw_option_digits(Snes *s);       /* 0D:EE73 */
void kaw_option_digits_near(Snes *s);  /* 0E:ED74 */
void kaw_wait3_long(Snes *s);         /* 0E:EF9E */
void kaw_wait3_start(Snes *s);        /* 0E:EF82 */
void kaw_wait3_end(Snes *s);          /* 0E:EF8B */
void kaw_cutscene_hdma_on(Snes *s);   /* 04:B629 */
void kaw_screen_script(Snes *s);      /* 04:B633 */
void kaw_screen_script_step(Snes *s); /* 04:B63C */
void kaw_screen_script_more(Snes *s); /* 04:B63F */
void kaw_unit_action_long(Snes *s);   /* 0E:9302 */
void kaw_unit_action_call(Snes *s);   /* 0E:930B */
void kaw_screen_0264(Snes *s);        /* 0D:EB79 */
void kaw_screen_0338(Snes *s);        /* 0D:E1AB */
void kaw_vblank_plain(Snes *s);       /* 00:8051 */
void kaw_vblank_plain_end(Snes *s);   /* 00:8062 */
void kaw_vblank_level_start(Snes *s); /* 00:806A */
void kaw_reset(Snes *s);              /* 00:8000 */
void kaw_glue_install(Snes *s);       /* glue.c */
void kaw_joy_wait(Snes *s);           /* 00:8030, 00:805A */
bool kaw_joy_wait_last(Snes *s);
void kaw_reset_game(Snes *s);         /* 00:8016 */
void kaw_boot_sound(Snes *s);         /* 0E:8000 */
void kaw_fade_out2_start(Snes *s);    /* 0D:EC64 */
void kaw_fade_out2_step(Snes *s);     /* 0D:EC6A */
void kaw_fade_out2_end(Snes *s);      /* 0D:EC73 */
void kaw_sound_program_start(Snes *s);   /* 0E:BF8F */
void kaw_sound_program_copy2(Snes *s);   /* 0E:BFA1 */
void kaw_sound_program_upload(Snes *s);  /* 0E:BFB0 */
void kaw_sound_upload_begin(Snes *s);    /* 0E:C0A4 */
void kaw_sound_program_end(Snes *s);     /* 0E:BFBE */
void kaw_fade_down_start(Snes *s);    /* 04:B331 */
void kaw_fade_down_step(Snes *s);     /* 04:B339 */
void kaw_fade_down_end(Snes *s);      /* 04:B33F */
void kaw_screen_jsl_end(Snes *s);     /* 04:B784 */
void kaw_screen_jsr_end(Snes *s);     /* 04:B746 */
void kaw_screen_jsr(Snes *s);         /* 04:B729 */
void kaw_score_screen(Snes *s);       /* 04:B3AE */
void kaw_screen_023a(Snes *s);        /* 04:B3F5 */
void kaw_frame_script_0776(Snes *s);  /* 04:B4CB */
void kaw_frame_script_0782(Snes *s);  /* 04:B4DF */
void kaw_frame_script_step(Snes *s);  /* 04:B517 */
void kaw_script_step_long(Snes *s);   /* 0E:E594 */
void kaw_frame_script_wait(Snes *s);  /* 04:B51B */
void kaw_frame_script_next(Snes *s);  /* 04:B524 */
void kaw_frame_script_end(Snes *s);   /* 04:B576 */
void kaw_scene_first_half(Snes *s);   /* 0E:E4FA */
void kaw_scene_second_half(Snes *s);  /* 0E:E514 */
void kaw_scene_checks(Snes *s);       /* 0E:E533 */
void kaw_scene_next_frame(Snes *s);   /* 0E:E57E */
void kaw_table_jump_04(Snes *s);      /* 04:CBC1 */
void kaw_table_jump_06(Snes *s);      /* 04:CCD9 */
void kaw_repeat_e2b0(Snes *s);        /* 0E:E258 */
void kaw_call_eb37(Snes *s);          /* 0F:EB33 */
void kaw_call_fcb5(Snes *s);          /* 0E:FCB1 */
void kaw_camera_map_address(Snes *s); /* 0F:F3E1 */
void kaw_scroll_values(Snes *s);      /* 0E:9360 */
void kaw_leader_panel(Snes *s);       /* 0E:830B */
void kaw_table_idle(Snes *s);         /* 04:CCD8, 04:CD68 */
void kaw_level_load_start(Snes *s);   /* 0D:E35F */
void kaw_level_load_end(Snes *s);     /* 0D:E473 */
void kaw_panel_blank_pictures(Snes *s); /* 0D:EF17 */
void kaw_panel_boxes(Snes *s);        /* 0D:EF4B */
void kaw_level_spawn_points(Snes *s); /* 0D:E752 */
void kaw_init_65cf(Snes *s);          /* 0D:E198 */
void kaw_init_6559(Snes *s);          /* 0D:E1B9 */
void kaw_init_fb68(Snes *s);          /* 0D:E1C9 */
void kaw_init_objects(Snes *s);       /* 0D:E1E3 */
void kaw_hdma_setup(Snes *s);         /* 04:D2C5 */
void kaw_level_units(Snes *s);        /* 04:D3C6 */
void kaw_panel_rebuild(Snes *s);      /* 0D:EECA */
void kaw_text_upload(Snes *s);        /* 0D:EC3C */
void kaw_scene_setup_grid(Snes *s);   /* 0D:EC1B */
void kaw_camera_offset(Snes *s);      /* 0E:FCB5 */
void kaw_level_objects(Snes *s);      /* 0E:FCF4 */
void kaw_run_handler2(Snes *s);       /* 0E:8778 */
void kaw_fall_to_ground(Snes *s);     /* 0E:B3EC, object state handler */
void kaw_object_done(Snes *s);        /* 0E:878A */
void kaw_script_routine(Snes *s);     /* 0E:E72C */
void kaw_script_tally(Snes *s);       /* 0E:ED7D */
void kaw_script_flag(Snes *s);        /* 0E:EE5F */
void kaw_score_box(Snes *s);          /* 0E:EDA1 */
void kaw_score_to_zero(Snes *s);      /* 0E:EE34 */
void kaw_score_up(Snes *s);           /* 0E:EE4D */
void kaw_level_tent(Snes *s);         /* 01:FE97 */
void kaw_tile_addr_left(Snes *s);     /* 01:FEF2 */
void kaw_options_texts(Snes *s);      /* 0D:F12E */
void kaw_number5(Snes *s);            /* 0D:F0A9 */
void kaw_boot_init(Snes *s);          /* 02:DD24 */
void kaw_bg3_window(Snes *s);         /* 00:84B3 */
void kaw_vblank_level_first(Snes *s);   /* 00:8074 */
void kaw_vblank_sprites(Snes *s);       /* 00:827D */
void kaw_vblank_text(Snes *s);          /* 00:80A7 */
void kaw_vblank_level(Snes *s);       /* 00:80DB, VBlank */
void kaw_vblank_stream(Snes *s);      /* 00:82D0, VBlank */
void kaw_vblank_hud(Snes *s);         /* 00:83A9, VBlank */
void kaw_nmi_entry(Snes *s);          /* 00:801E, NMI vector */
void kaw_nmi_level(Snes *s);          /* 00:8045, VBlank */
void kaw_nmi_exit(Snes *s);           /* 00:8038, VBlank end */
void kaw_nmi_end(Snes *s);            /* 00:802E */
void kaw_vblank_job(Snes *s);         /* 00:8344 */
void kaw_vblank_upload03(Snes *s);    /* 00:8347, VBlank */
void kaw_vblank_upload6000(Snes *s);  /* 00:8377, VBlank */
void kaw_status_counts_setup(Snes *s); /* 04:D0C6 */
void kaw_status_icons(Snes *s);       /* 04:CED4 */
void kaw_find_free_entry(Snes *s);    /* 04:C595 */
void kaw_make_unit(Snes *s);          /* 0E:E2B0 */
void kaw_pointer_to_box(Snes *s);     /* 0E:84E4 */
void kaw_spawn_units(Snes *s);        /* 0E:9014 */
void kaw_level_map_copy(Snes *s);     /* 0E:BCB2 */
void kaw_map_put(Snes *s);            /* 0E:DBD8 */
void kaw_block_draw(Snes *s);         /* 0E:DA38, object state handler */
void kaw_tent_draw(Snes *s);          /* 0E:DAD5, object state handler */
void kaw_tiles_ahead(Snes *s);        /* 0D:F66E */
void kaw_find_doors(Snes *s);         /* 0D:E68B */
void kaw_map_offset(Snes *s);         /* 0D:F5C4 */
void kaw_blink_tiles(Snes *s);        /* 0D:F547 */
void kaw_random_long(Snes *s);        /* 0E:9375 */
void kaw_sound_at(Snes *s);           /* 0E:C005 */
void kaw_sound_upload(Snes *s);         /* 0E:C0AD, C0C5, C0D5, C0FE (jump: the upload's waits) */
bool kaw_sound_upload_ready(Snes *s);   /* its guard: the sound CPU's echo is there */
void kaw_roll(Snes *s);               /* 0E:BB2F, object state handler */
void kaw_spark_fall(Snes *s);         /* 0E:8F3A, object state handler */
void kaw_spark_fall2(Snes *s);        /* 0E:8EF0, object state handler */
void kaw_unit_recover(Snes *s);       /* 0E:9E73, object state handler */
void kaw_unit_pause_chance(Snes *s);  /* 0E:9E42, secondary handler */
void kaw_unit_knocked(Snes *s);       /* 0E:9E14 */
void kaw_hud_objects(Snes *s);        /* 0E:BE11 */
void kaw_pointer_objects(Snes *s);    /* 0E:BEE0 */
void kaw_picture_copy(Snes *s);       /* 04:C87A */
void kaw_clear_text(Snes *s);         /* 0E:E75F */
void kaw_fire_spread(Snes *s);        /* 0E:8C48 */
void kaw_fire(Snes *s);               /* 0E:8AFE, object state handler */
void kaw_fall_stop(Snes *s);          /* 0E:8CC3, object state handler */
void kaw_burst_death(Snes *s);        /* 0E:9C94, a unit type's death routine */
void kaw_burst_pieces8(Snes *s);      /* 0E:9CAA, object state handler */
void kaw_piece_sparkles(Snes *s);     /* 0E:9D1A, secondary handler */
void kaw_boss_smoke(Snes *s);         /* 0E:F20D, object state handler (bosses.c) */
void kaw_part_smoke(Snes *s);         /* 0E:F322, object state handler (bosses.c) */
void kaw_smoke(Snes *s);              /* 0E:FC16, object state handler (bosses.c) */
void kaw_climb(Snes *s);              /* 0E:87F5, object state handler */
void kaw_idle_anim(Snes *s);          /* 0E:D39F, secondary handler */
void kaw_unit_action_end(Snes *s);    /* 0E:B070, object state handler */
void kaw_random_spot(Snes *s);        /* 0E:B199, object state handler */
void kaw_drift(Snes *s);              /* 0E:B637, object state handler */
void kaw_landed(Snes *s);             /* 0E:B65D */
void kaw_respawn_wait(Snes *s);       /* 0E:B6D8, object state handler */
void kaw_unit_wander(Snes *s);        /* 0E:AFFD, object state handler */
void kaw_maybe_appear(Snes *s);       /* 0E:99C3, object state handler */
void kaw_bob_start(Snes *s);          /* 0E:BB03, object state handler */
void kaw_bob(Snes *s);                /* 0E:BB0F, object state handler */
void kaw_countdown_parts(Snes *s);    /* 0E:C358, object state handler */
void kaw_drip_setup(Snes *s);         /* 0E:B856 */
void kaw_drip_spawn(Snes *s);         /* 0E:B87A */
void kaw_drip(Snes *s);               /* 0E:B81A, object state handler */
void kaw_unit_throw(Snes *s);         /* 0E:D435, object state handler */
void kaw_tile_watch(Snes *s);         /* 0E:91A1, object state handler */
void kaw_special_meets(Snes *s);      /* 0E:946C, object state handler */
void kaw_special_waits(Snes *s);      /* 0E:94F9, object state handler */
void kaw_rise(Snes *s);               /* 0E:B948, object state handler */
void kaw_grid_walk_handler(Snes *s);  /* 0E:BA31, object state handler */
void kaw_blink_handler(Snes *s);      /* 0E:9211, object state handler */
void kaw_unit_idle(Snes *s);          /* 0E:D359, object state handler */
void kaw_pointer_handler(Snes *s);
void kaw_button_handler(Snes *s);
void kaw_pointer_set_steps(int n);    /* pointer speed with the joypad (1 = original) */
extern const uint16_t KAW_SNES_BUTTON[KAW_KEY_COUNT];   /* SNES_PAD_* bit for each row */
/* test hook: the menu screen shown (0 = main menu, KAW_SCREEN_* = ours,
 * other = the game's own), or -1 outside the menus (or not installed) */
enum { KAW_SCREEN_OPTIONS = 0xF000, KAW_SCREEN_KEYS = 0xF100, KAW_SCREEN_PAUSE = 0xF200,
       KAW_SCREEN_EDITOR = 0xF300, KAW_SCREEN_EDITOR_SLOTS = 0xF400,
       KAW_SCREEN_SAVE = 0xF500, KAW_SCREEN_LOAD = 0xF600, KAW_SCREEN_CONFIRM = 0xF700,
       KAW_SCREEN_HERO = 0xF800 };
/* out of a level to the main menu, now (at a hook in the gameplay loop) */
bool kaw_menus_quit_now(Snes *s);
int kaw_menu_screen(Snes *s);
/* test hook: the menu pointer's position (it presses a button at bx, by when
 * x + 22 - bx and y + 2 - by are both 0..15) */
void kaw_menu_pointer(Snes *s, int *x, int *y);
bool kaw_in_level(Snes *s);           /* test hook: a level runs (VBlank handler 00:8045) */

#endif
