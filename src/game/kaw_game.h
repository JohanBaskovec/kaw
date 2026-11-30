/* King Arthur's World: translated (native) game code. */
#ifndef KAW_GAME_H
#define KAW_GAME_H
#include "snes_native.h"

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
void kaw_collide(Snes *s);             /* 0E:C107 */
void kaw_random(Snes *s);              /* 0E:9379 */
void kaw_hud_update(Snes *s);          /* 04:CD69 */
void kaw_turn_at_edge(Snes *s);        /* 0E:B309, handler tail */
void kaw_cursor_move(Snes *s);         /* 0D:ECE0 */
void kaw_move(Snes *s);                /* 0E:8D29 */
void kaw_camera_follow(Snes *s);       /* 0F:EB37 */
void kaw_grid_walk(Snes *s);           /* 0D:F2A8 */
void kaw_spawn(Snes *s);               /* 0E:BD56 */
void kaw_fall(Snes *s);                /* 0E:890B, object state handler */
void kaw_fly(Snes *s);                 /* 0E:88BA, object state handler */
void kaw_find_animated_tiles(Snes *s); /* 0D:E5E7 */
void kaw_collision_swap(Snes *s);      /* 0E:C24A */
void kaw_pair_handler(Snes *s);        /* 0E:C22F */

#endif
