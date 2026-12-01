/*
 * Custom levels (docs/EDITOR.md): a level made in the editor, stored as its
 * base level (one of the game's: the world, graphics, music...) plus only
 * what the author made, and played by swapping its parts in as the base
 * level loads.
 */
#ifndef KAW_LEVEL_H
#define KAW_LEVEL_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "snes.h"

#define KAW_LEVEL_COLS 256
#define KAW_LEVEL_ROWS 64
#define KAW_LEVEL_CELLS (KAW_LEVEL_COLS * KAW_LEVEL_ROWS)
#define KAW_LEVEL_MAX_OBJS 64
#define KAW_LEVEL_MAX_WAVES 20
#define KAW_LEVEL_MAX_POLES 8
#define KAW_LEVEL_TYPES 7            /* unit types with troops (7F:FF0D) */

/* an entry of a list: from the base level (its index there) or new (-1) */
typedef struct { uint16_t x, y, gx, gy, tmpl; int16_t base; } KawLevelObj;
typedef struct { uint16_t tmpl, count; int16_t base; } KawLevelWave;
typedef struct { uint16_t x, y; int16_t base; } KawLevelPole;

typedef struct {
  char name[32];
  uint8_t base;                       /* the base level ($FE) */
  bool empty;                         /* the map started empty (else: the base level's) */
  uint16_t map[KAW_LEVEL_CELLS];      /* the author's cells (where set[] is 1) */
  uint8_t set[KAW_LEVEL_CELLS];
  int nobj, nwave, npole;
  KawLevelObj obj[KAW_LEVEL_MAX_OBJS];
  KawLevelWave wave[KAW_LEVEL_MAX_WAVES];
  KawLevelPole pole[KAW_LEVEL_MAX_POLES];
  int nbase_obj, nbase_wave, nbase_pole;   /* the base level's list sizes */
  uint16_t entry_x, entry_y;          /* the tent */
  uint16_t troops[KAW_LEVEL_TYPES];
  uint16_t cam_min_x, cam_max_x;
  uint16_t max_at_once;               /* enemies out at once */
} KawLevel;

/* the empty map cell of the base level's world */
uint16_t kaw_level_empty_cell(int base);
/* a tent pole: its entry, and its picture in the map (as the game's own
 * poles: a flag, the pole's top and 6 more tiles standing on the ground
 * under (x, y), a unit's position there). False when the list is full */
bool kaw_level_add_pole(Snes *s, KawLevel *lv, int x, int y);
typedef struct { int col, row; uint16_t tile; } KawLevelCell;
int kaw_level_pole_cells(Snes *s, int base, int x, int y, KawLevelCell *out);   /* (10 cells) */
/* a level from its base: the base level's lists (read from the ROM), no changes */
void kaw_level_new(Snes *s, KawLevel *lv, int base, bool empty);
/* file <-> level; parse needs the ROM (the base level's lists). Return
 * false (with a reason) on a bad file */
size_t kaw_level_save(const KawLevel *lv, uint8_t *out, size_t max);
bool kaw_level_load(Snes *s, KawLevel *lv, const uint8_t *data, size_t size, const char **why);

/* hooks for playing custom levels (with the natives) */
void kaw_level_install(Snes *s);
/* play this level when its base level next loads (NULL: the game's own) */
void kaw_level_play(Snes *s, const KawLevel *lv);
const KawLevel *kaw_level_playing(void);
/* the base map of the level that last loaded, as the ROM has it */
const uint16_t *kaw_level_base_map(int *level);

/* the translated loaders read their tables through this: the custom
 * level's when one is playing, else the ROM's */
uint16_t kaw_level_tbl16(Snes *s, uint32_t table, uint16_t off);

#endif
