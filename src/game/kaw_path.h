/* Pathfinding over the level map (src/game/path.c, docs/PATHFINDING.md). */
#ifndef KAW_PATH_H
#define KAW_PATH_H
#include "kaw_game.h"

enum { KAW_MOVE_WALK, KAW_MOVE_DROP, KAW_MOVE_UP, KAW_MOVE_DOWN };   /* how a node is reached */
typedef struct { int16_t c, r; uint8_t move; } KawPathNode;          /* foot column, ground row */

bool kaw_path_standable(Snes *s, int c, int r);
bool kaw_path_unit_node(Snes *s, int x, int y, int *c, int *r);
bool kaw_path_snap(Snes *s, int px, int py, int *c, int *r);
/* the route from (sc, sr) to (gc, gr): nodes, start included; 0 = none */
int kaw_path_find(Snes *s, int sc, int sr, int gc, int gr, KawPathNode *out, int max);
bool kaw_path_still_valid(Snes *s, const KawPathNode *p, int n);
#endif
