/* Pathfinding over the level map (src/game/path.c, docs/PATHFINDING.md). */
#ifndef KAW_PATH_H
#define KAW_PATH_H
#include "kaw_game.h"

enum { KAW_MOVE_WALK, KAW_MOVE_DROP, KAW_MOVE_UP, KAW_MOVE_DOWN,
       KAW_MOVE_FILL, KAW_MOVE_DOOR, KAW_MOVE_PIPE, KAW_MOVE_STACK }; /* how a node is reached (FILL: over a hole a builder fills; DOOR: through a door the troop breaks; PIPE: through a snake pipe, Cloud World; STACK: down a drop made safe by barrels stacked under it) */
/* flags: KAW_PATH_FILL_HOLES = builders with their barrels action: a hole in
 * the floor over deadly tiles can be walked over (the first builders fill it,
 * one per column); KAW_PATH_BREAK_DOORS = builders with their door action:
 * a door can be walked through (they break it with the ram); with
 * KAW_PATH_BARRELS(n), too high a drop is a way once up to n barrels are
 * stacked under it (a builder each: the troop's size less one) */
enum { KAW_PATH_FILL_HOLES = 1, KAW_PATH_BREAK_DOORS = 2 };
#define KAW_PATH_BARRELS(n) (((n) < 0 ? 0 : (n) > 15 ? 15 : (n)) << 4)
/* the barrels a drop from place (c, r) into column c2 needs (0: none, it's
 * safe; -1: barrels can't make it safe), and the row their top makes the
 * ground (the place's row) */
int kaw_path_stack(Snes *s, int c, int r, int c2, int *top);
int kaw_path_ground_below(Snes *s, int c, int r);     /* the first row from r down with ground in column c (64: none) */
typedef struct { int16_t c, r; uint8_t move; } KawPathNode;          /* foot column, ground row */

bool kaw_path_standable(Snes *s, int c, int r);
bool kaw_path_unit_node(Snes *s, int x, int y, int *c, int *r);
void kaw_path_set_free_start(int c, int r);       /* the next plans start from (c, r) as if on ground (-1, -1: off) */
bool kaw_path_snap(Snes *s, int px, int py, int *c, int *r);
/* the route from (sc, sr) to (gc, gr): nodes, start included; 0 = none */
int kaw_path_find(Snes *s, int sc, int sr, int gc, int gr, KawPathNode *out, int max, int flags);
bool kaw_path_still_valid(Snes *s, const KawPathNode *p, int n, int flags);
bool kaw_path_hole(Snes *s, int c, int r);
bool kaw_path_door(Snes *s, int c, int r);
/* a walk from place (c, r) that way (d = 1 right, -1 left) goes into a
 * snake pipe's mouth: true, and where the unit comes out (its X, Y, facing) */
bool kaw_path_pipe(Snes *s, int c, int r, int d, int *ex, int *ey, bool *right);
bool kaw_path_trap_cell(Snes *s, int c, int r);       /* a trapdoor's cell (open or closed) */
bool kaw_path_trap_open(Snes *s, int c, int r);       /* the ground under place (c, r) is an open trapdoor (it'll close) */
/* the troop of a unit (its group, OBJ_UNIT low byte): how it may move, and
 * how many units it has */
int kaw_path_troop_flags(Snes *s, uint16_t unit);
int kaw_path_troop_size(Snes *s, uint16_t unit);
#endif
