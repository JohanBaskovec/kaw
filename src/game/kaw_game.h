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

#endif
