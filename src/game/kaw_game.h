/* King Arthur's World: translated (native) game code. */
#ifndef KAW_GAME_H
#define KAW_GAME_H
#include "snes_native.h"

/* Registers every translated function with the core (see snes_set_native). */
void kaw_install_natives(Snes *s);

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

#endif
