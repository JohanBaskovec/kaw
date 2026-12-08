/*
 * Hero mode's AI players (docs/MODES.md, "AI players"): input streams, like
 * a human's, for the heroes no human drives.
 *
 * - The movement graph: each place a body can stand (a map column and the
 *   surface its feet are on) is a node. Its edges are found by moving a
 *   probe body with the simulation's own movement code (hero_sim_probe)
 *   from it: walking a column either way, stepping off an edge, jumps (each
 *   way and straight up, held for a few lengths, steering all the way or
 *   only while rising), climbing a ladder up or down, dropping through a
 *   plank. So the AI never plans a move the body can't make, and the graph
 *   follows the physics when they're tuned. When the map changes (a piece
 *   built or knocked down, a tile burnt) the columns around it are built
 *   again.
 * - Routes: A* over the graph, its edges' costs in steps.
 * - Following one: each edge played back as the buttons the probe held (a
 *   jump waits for the body to be where, and as fast as, the probe was).
 * - Behaviour by role on top: what to go to (the enemy king, our king, the
 *   front, the most hurt teammate), what to fight, how (in reach and
 *   aimed, with the difficulty's reaction time and aim error).
 *
 * Deterministic: it only reads the simulation and its own state, with its
 * own seeded random numbers. Not part of the simulation's hash: online
 * play will carry its inputs as it carries a human's.
 */
#ifndef HERO_AI_H
#define HERO_AI_H

#include "hero_sim.h"

enum {
  HERO_AI_COL_NODES = 8,               /* places to stand a column, at most */
  HERO_AI_NODES = HERO_MAP_W * HERO_AI_COL_NODES,   /* node n: column n / 8, its (n % 8)th place from the top */
  HERO_AI_NODE_EDGES = 28,             /* edges a node, at most (the cheapest kept) */
  HERO_AI_ROUTE = 400,                 /* edges a route, at most (a walk is an edge a column) */
};

typedef struct {
  int16_t feet;                        /* the surface its feet are on (px); -1: no node */
  uint8_t edges, pad;
} HeroAiNode;

typedef struct {
  uint16_t to, cost;                   /* the node it gets to; steps it takes */
  uint8_t kind, hold;                  /* HERO_AI_EDGE_*; a jump: steps the button is held */
  int8_t dir;                          /* -1 left, 1 right, 0 neither */
  uint8_t steer;                       /* a jump: steering only while rising (then let go) */
} HeroAiEdge;

enum {
  HERO_AI_EDGE_WALK, HERO_AI_EDGE_FALL, HERO_AI_EDGE_JUMP, HERO_AI_EDGE_UP, HERO_AI_EDGE_DOWN, HERO_AI_EDGE_DROP,
};

typedef struct {
  uint16_t route[HERO_AI_ROUTE];       /* edges: node * HERO_AI_NODE_EDGES + slot */
  uint16_t len, pos;                   /* the route; the edge being followed */
  uint8_t target;                      /* the actor it's after, + 1 (0: none) */
  uint8_t doing;                       /* the current edge's phase (getting ready, under way) */
  uint8_t backing;                     /* backing up for a jump's run-up */
  uint8_t blocked;                     /* no route to its goal (a piece in the way: it breaks it) */
  uint8_t wheel_t, want;               /* dead: steps into choosing a role on the wheel; the role it wants */
  uint8_t tries, pad;                  /* the builder: walls tried where they wouldn't go */
  int16_t wall_col, wall_row;          /* the builder: his wall's column, its bottom block's top row (-1: none chosen) */
  int16_t at;                          /* the node it last stood on (-1: none) */
  int16_t goal;                        /* the node it's going to (-1: none) */
  int16_t goal_x;                      /* where it wants to stand (px), at the goal */
  uint16_t edge_t;                     /* steps into the current edge's move */
  uint16_t stuck;                      /* steps without reaching a new node */
  uint16_t think;                      /* steps until it looks again (its reaction time) */
  uint16_t hold;                       /* steps an attack is held for (a draw, a wind-up) */
  uint16_t near;                       /* steps its target has been in reach */
  int16_t err;                         /* its aim error now (1/1024 turn) */
  uint16_t prev;                       /* last step's buttons */
  int16_t aim_x, aim_y;                /* where it aims now */
} HeroAiBrain;

typedef struct {
  int level;                           /* 0 easy, 1 normal, 2 hard */
  uint32_t rng;
  uint32_t probes;                     /* moves simulated building the graph (tests) */
  HeroAiNode node[HERO_AI_NODES];
  HeroAiEdge edge[HERO_AI_NODES * HERO_AI_NODE_EDGES];
  uint16_t map[HERO_MAP_H][HERO_MAP_W];   /* the map the graph was built from */
  HeroAiBrain brain[HERO_PLAYERS];
  /* A* */
  uint16_t cost[HERO_AI_NODES], from[HERO_AI_NODES], stamp[HERO_AI_NODES];
  uint8_t closed[HERO_AI_NODES];
  uint16_t search;
} HeroAi;

/* a new match's AI: the whole graph built */
void hero_ai_init(HeroAi *ai, const HeroSim *s, const HeroWorld *w, int level, uint32_t seed);
/* the inputs of the heroes no human drives (in[i] for actor i < HERO_PLAYERS);
 * the others' left as they are */
void hero_ai_step(HeroAi *ai, const HeroSim *s, const HeroWorld *w, HeroInput *in);

/* the node a body standing there is on (its middle x, its feet), -1 if none */
int hero_ai_node_at(const HeroAi *ai, int x, int feet);
/* a route from node `a` to node `b`: its edges into `out` (at most `max`),
 * their number, -1 if there's none; *steps its cost */
int hero_ai_route(HeroAi *ai, int a, int b, uint16_t *out, int max, int *steps);
/* the graph's size (tests) */
void hero_ai_count(const HeroAi *ai, int *nodes, int *edges);

#endif
