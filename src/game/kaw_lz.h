/* The game's decompressor on the host (src/game/lz.c) */
#ifndef KAW_LZ_H
#define KAW_LZ_H
#include <stdbool.h>
#include <stdint.h>
#include "snes.h"

/* decompress the resource at ROM address `addr` into out (at most max
 * bytes written); returns its full size (0: damaged) */
int kaw_lz_decompress(Snes *s, uint32_t addr, uint8_t *out, int max);
/* a level's map as the ROM has it: 256 x 64 tilemap entries */
bool kaw_lz_level_map(Snes *s, int level, uint16_t *map);

#endif
