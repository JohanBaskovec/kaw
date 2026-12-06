/*
 * Names for the game's memory: object fields, direct-page variables, WRAM
 * variables and tables, and code addresses used from C.
 *
 * The game's state stays exactly where the original keeps it (so translated
 * and original code can share it, and verify mode can compare it); these are
 * names for those places, nothing more. What is known about each comes from
 * the translated routines and docs/ROM_ANALYSIS.md; "use" notes say what a
 * field is used for where its meaning isn't settled. Update this file as
 * facts are found.
 *
 * Conventions:
 *   OBJ_*   offset of an object field ($nn,x with X = the object's address;
 *           objects are $3E bytes, in the pool at $07E7-$1C7C, bank 7E)
 *   DP_*    direct-page variable (D = 0 while the game runs: bank 0 = 7E:0000)
 *   W_*     WRAM offset (bank 7E: 0x00000-0x0FFFF, bank 7F: 0x10000-0x1FFFF),
 *           for nat_wram16 / nat_set_wram16
 *   CODE_*  24-bit address of an original routine or code point
 * Field and variable widths are 16 bits unless noted.
 */
#ifndef KAW_MEM_H
#define KAW_MEM_H

/* ---- object fields ---- */
enum {
  OBJ_X = 0x00,           /* x position in map pixels (integer part) */
  OBJ_X_FRAC = 0x02,      /* x position, fraction (16.16 with OBJ_X) */
  OBJ_Y = 0x04,           /* y position (integer part) */
  OBJ_Y_FRAC = 0x06,      /* y position, fraction */
  OBJ_TARGET = 0x08,      /* target object, or a marker ($8000, $FFFF, $FEFE) */
  OBJ_GOAL_X = 0x0A,      /* waypoint offset (0E:A257) / target x; menu pointer: target x;
                             menu button: kind (0 = press and release, 1/3 = toggle) */
  OBJ_GOAL_Y = 0x0C,      /* frames before re-deciding direction ($FFFF = waiting) / target y;
                             menu pointer: target y; menu button: toggled state */
  OBJ_MOVE = 0x0E,        /* movement flags: bit 1 = horizontal movement off (waiting),
                             bits 14 / 15 = above / below the target */
  OBJ_TILE = 0x10,        /* single-sprite objects: tile and attributes (pressed button: +2);
                             units: flags (bit 5 = waiting) */
  OBJ_STATE = 0x12,       /* state flags (bit 0, bits 1-5, bit 13 = not on the grid);
                             menu button: 2 while pressed */
  OBJ_VX = 0x14,          /* x velocity, integer part (16.16 with OBJ_VX_FRAC) */
  OBJ_VX_FRAC = 0x16,     /* x velocity, fraction */
  OBJ_VY = 0x18,          /* y velocity, integer part */
  OBJ_VY_FRAC = 0x1A,     /* y velocity, fraction */
  OBJ_HANDLER2 = 0x1C,    /* secondary handler (bank 0E); menu button: its action */
  OBJ_COUNTER = 0x1E,     /* use: a counter / direction set by some handlers */
  OBJ_UNIT = 0x20,        /* low byte: unit type; high byte: group */
  OBJ_ATTR = 0x22,        /* sprite attribute bits (palette, priority) ORed into OBJ_TILE;
                             bit 14 = part table ($93B3 / $BE66) and facing */
  OBJ_HANDLER = 0x24,     /* state handler (bank 0E), run each frame by 0E:875F */
  OBJ_KIND = 0x26,        /* category: $1E = a button / unit the pointer can select */
  OBJ_ANIM_TIME = 0x28,   /* animation timer (byte +1 also read on its own) */
  OBJ_ANIM_STEP = 0x2A,   /* added to the timer each frame */
  OBJ_ANIM_PERIOD = 0x2C, /* next frame when the timer reaches it; also a wait counter */
  OBJ_PARTS = 0x2E,       /* part list pointer (0 = a single sprite) */
  OBJ_GRID_PARTS = 0x30,  /* part list used for the occupancy grid */
  OBJ_DRAW = 0x32,        /* drawing flags (bit 4: on the grid by parts, bit 5: ...) */
  OBJ_GRID_CELL = 0x34,   /* the grid cell it occupies */
  OBJ_COUNTDOWN = 0x36,   /* use: counts down; at 0 sets OBJ_DRAW = $30 */
  OBJ_COLLIDE = 0x38,     /* type for the collision handler table (high byte);
                             menu button: argument */
  OBJ_RECOVER = 0x3A,     /* use: counts up to 0 while negative */
  OBJ_LAYER = 0x3C,       /* bit 0: sprite size; collision layer */
  OBJ_HEALTH = 0x36,      /* units and creatures: health (below 0 = dead); others use
                             it as OBJ_COUNTDOWN or for their own values */
  OBJ_STRENGTH = 0x3A,    /* units and creatures: strength (what a hit takes off the
                             other's health); others: OBJ_RECOVER */
  OBJ_SIZE = 0x3E,        /* bytes per object */
};

/* ---- direct page (bank 0, D = 0) ---- */
enum {
  DP_VBLANK = 0x00,       /* VBlank handler, first part (bank 00): $8045 in a level, $806A in menus */
  DP_VBLANK2 = 0x02,      /* VBlank handler, second part: $80DB; $8074 = upload the BG text buffer once */
  DP_PANEL_SRC = 0x17,    /* 2 KB uploaded to VRAM $6000 by 00:8377 (bank in $19) */
  DP_PANEL_STATE = 0x21,  /* 0E:830B's state (x 2): the status bar panel changing */
  DP_GRID_PHASE = 0x23,   /* 0, 4, 8, 12 in turn each frame (occupancy grid offset) */
  DP_SPRITE_FILL = 0x4D,  /* next free byte in the sprite buffer ($1C81) */
  DP_SPRITE_FILL2 = 0x4F, /* next free entry in the sprite size / sign buffers */
  DP_LEVEL_MIN_X = 0x55,  /* camera x limits */
  DP_LEVEL_MAX_X = 0x57,
  DP_CUR_OBJ = 0x59,      /* the object being updated */
  DP_FREE_INDEX = 0x5D,   /* object free list index */
  DP_ACTIVE_COUNT2 = 0x5F,/* active objects x 2 */
  DP_PANEL_TIMER = 0x77,  /* 0E:830B: 2 x frames in the current state */
  DP_COLL_A = 0x79,       /* collision: the moving object */
  DP_COLL_B = 0x7B,       /* collision: the object in the cell */
  DP_COLL_A_LAYER = 0x7D,
  DP_COLL_B_LAYER = 0x7F,
  DP_VBLANK_JOB = 0x90,   /* upload run at the end of VBlank: $802E none, $8377, $83A9 */
  DP_BRIGHTNESS = 0x96,   /* INIDISP shadow: 0-15 */
  DP_CAMERA_X = 0x9E,     /* top-left of the view in map pixels */
  DP_MAP_SCROLL_X = 0xA0, /* at VBlank: screen pixel (x, line) = map pixel (this - 4 + x, */
  DP_MAP_SCROLL_Y = 0xA4, /*   DP_MAP_SCROLL_Y + line) (docs/WIDESCREEN.md) */
  DP_CAMERA_Y = 0xA2,
  DP_VBLANK_COUNT = 0xAA, /* incremented by VBlank; the main code waits on it */
  DP_RNG_A = 0xAC,        /* random number generator state (0E:9379) */
  DP_RNG_B = 0xAE,
  DP_RANDOM = 0xB0,       /* the last random number */
  DP_SPECIAL_OBJ = 0xE4,  /* a special object (Arthur? to verify); 0E:94B1 tests nearness to it */
  DP_FOCUS_X = 0xE6,      /* a point the camera can follow, units compare positions with it */
  DP_FOCUS_Y = 0xE8,
  DP_GRID_OBJ = 0xF4,     /* occupancy grid: the object being marked */
  DP_JOY = 0xF6,          /* joypad 1 buttons (newly pressed, after 04:C33F) */
  DP_JOY_HELD = 0xF8,     /* joypad buttons already seen; menus: a button is held */
  DP_LEADER = 0xFC,       /* the selected unit ($FFFF = none) */
  DP_LEVEL = 0xFE,        /* current level / scene ($18 = the menu scene) */
};

/* ---- WRAM ---- */
#define W7F(a) (0x10000u + (a))
enum {
  W_FREE_LIST = 0x05B7,
  W_ACTIVE_LIST = 0x0665,     /* object addresses, DP_ACTIVE_COUNT2 bytes */
  /* troops (unit groups g = 0, 2, 4; the king's 6), a word each, by g
     (docs/MOUSE.md, src/game/actions.c) */
  W_TROOP_ACTION = 0x0719,    /* the action chosen (the status bar's box; ACTION_NONE / ACTION_BUSY) */
  W_TROOP_CLASS = 0x0721,     /* its class (CLASS_*; $FFFF = a free slot) */
  W_TROOP_COUNT = 0x0729,     /* its units */
  W_TROOP_BASE = 0x0731,      /* where its places start in W_UNIT_GROUPS */
  W_UNIT_GROUPS = 0x0739,     /* unit group lists: object addresses (negative = empty) */
  W_LEVEL_FLAG = 0x0799,      /* 0 in menus, 1 in a level */
  W_POINTER_MODE = 0x07AB,    /* 0: menus, the pointer glides with the joypad;
                                 1: levels / mouse, it moves freely;
                                 2: the attract demo (input from a script, 04:C24F) */
  W_POLE_X = 0x07AD,          /* tent poles: x (a unit's position on it), W_POLE_SIZE bytes; (0, 0) = used */
  W_POLE_Y = 0x07BD,
  W_POLE_INDEX = 0x07CD,      /* the pole a tent is going up on (0D:F8C9) */
  W_POLE_SIZE = 0x07CF,
  W_LADDER_TILES = 0x07DB,    /* the level's ladder: 6 tile words, 2 x 3 (0E:E0AE) */
  W_OBJ_POOL = 0x07E7,
  W_SPRITES = 0x1C81,         /* sprite buffer: x, y, tile / attributes */
  W_SPAWN_CHANCE = 0x1FAD,    /* 0E:9014 spawns when (random & W_SPAWN_MASK) < this */
  W_SPAWN_MASK = 0x1FAF,
  W_MOUSE = 0x1FB1,           /* SNES Mouse driver state, to $1FC1 (docs/MOUSE.md) */
  W_MOUSE_POINTER = 0x1FC2,   /* the mouse pointer object (an arrow in the play area, a hand on the status bar) */
  W_LEVEL_MAP = 0x2000,       /* 128 x 128 tilemap words (to $9FFF) */
  W_GRID = 0xA000,            /* occupancy grid, object per cell (to $DFFF) */
  W_TILE_ATTR = 0xE100,       /* tile attributes, a word per tile number */
  W_TEXT_BUFFER = 0xF368,     /* BG1 tilemap buffer for menu text, 32 x 32 words */
};
#define W_HUD_COUNT_TILES W7F(0x5EC3) /* status bar: two digit tiles per unit counter */
#define W_UNIT_COUNTS W7F(0x5F03)     /* 7 unit counters (status bar), bit 15 = shown blank */
#define W_UNIT_COUNTS_SHOWN W7F(0x5F11) /* the values the status bar shows now */
#define W_TROOPS_LEFT W7F(0xFF0D)     /* troops left in the tent, per unit type (a word each) */
#define W_SPELLS W7F(0xFF21)          /* spells in stock, by spell (0-18, a word each; classes 5 and 6 cast them, 0E:9A66) */
#define W_ACTION_TABLE 0x008694       /* the actions: 8 code addresses (bank 0E) per class; box 0 home, 6 pause */
#define W_BOX 0x011A                  /* (DB) the status bar's box chosen */
/* troops' classes (W_TROOP_CLASS), the action states, the builders' actions */
enum { CLASS_BUILDERS = 1, CLASS_ARCHERS = 3, CLASS_KING = 7 };
enum { ACTION_NONE = 0, ACTION_BUSY = 0x0080 };
enum { BUILD_CATAPULT = 1, BUILD_TENT = 2, BUILD_RAM = 3, BUILD_BARRELS = 4, BUILD_LADDER = 5 };
/* units' secondary handlers (OBJ_HANDLER2, bank 0E) for the actions */
enum {
  H2_NONE = 0x877D,               /* nothing (the next object) */
  H2_CATAPULT_WAIT = 0xD5C2, H2_CATAPULT_MAKE = 0xD639, H2_CATAPULT_WORKER = 0xD6C7, H2_CATAPULT_HELPER = 0xD7E8,
  H2_TENT_UP = 0xDC5C,
  H2_RAM_GATHER = 0xDC9B, H2_RAM_CARRY = 0xDD7D, H2_RAM_KNOCK = 0xDE40,
  H2_BARREL_DROP = 0xDF7B, H2_LADDER_BUILD = 0xE0AE,
};
/* spawn points (0E:9014): W_SPAWN_COUNT bytes of words per table */
#define W_SPAWN_COUNT W7F(0x611F)     /* number of spawn points x 2 (0 = none) */
#define W_SPAWN_X W7F(0x6121)         /* where a unit appears */
#define W_SPAWN_Y W7F(0x6171)
#define W_SPAWN_GOAL W7F(0x61C1)      /* its OBJ_GOAL_X */
#define W_SPAWN_LEFT W7F(0x6211)      /* units left to come out ($FFFF = no limit, 0 = closed) */
#define W_SPAWN_TILE_A W7F(0x6261)    /* the point is open while the map holds these two tiles */
#define W_SPAWN_TILE_B W7F(0x62B1)
#define W_SPAWN_MAP_POS W7F(0x6301)   /* ... at this offset in W_LEVEL_MAP */
#define W_SPAWN_SCORE W7F(0x6351)     /* scratch: random + distance to units, the lowest wins */
#define W_WAVE_TEMPLATE W7F(0x63B3)   /* per wave entry: the template spawned */
#define W_WAVE_LEFT W7F(0x63E3)       /* per wave entry: how many more */
#define W_WAVE_INDEX W7F(0x6413)      /* the wave entry tried next (x 2) */
#define W_WAVE_LAST W7F(0x6415)       /* the last wave entry (x 2) */
#define W_SPAWNED W7F(0x6417)         /* units out now */
#define W_SPAWNED_MAX W7F(0x6419)
#define W_OUTCOME W7F(0x6465)        /* how a level ended (index into 00:8572; 3 = quit) */
#define W_MAP_COPY W7F(0x670B)        /* the level map as loaded (and decompression buffer) */
#define W_CAMERA_MODE W7F(0x646F)
#define W_SCRIPT_CURSOR W7F(0x6575)   /* screen script / menu item cursor */
/* the attract demo's input (04:C24F; W_SCRIPT_CURSOR is its place in the
 * script at DEMO_SCRIPT; these words are screen script scratch otherwise) */
#define W_DEMO_STATE W7F(0x6577)      /* 0: the next step, 1: waiting, 2: holding buttons */
#define W_DEMO_COUNT W7F(0x6579)      /* frames left in the step */
#define W_DEMO_PAD W7F(0x657B)        /* the buttons held */
#define W_DEMO_END W7F(0x65E5)        /* how the demo ended: 1 its script, 2 a button */
#define DEMO_SCRIPT 0x0FFD82          /* steps: 1 n (wait n frames), 2 b n (hold b n frames), 0 */
#define DEMO_STEPS 0x0AF38F           /* each step's code (04:xxxx), from step 1 */
#define W_POINTER_START_X W7F(0x65F1) /* where the menu pointer starts (first button) */
#define W_POINTER_START_Y W7F(0x65F3)
#define W_FIRST_BUTTON_SET W7F(0x65F5)
#define W_POINTER_OBJ W7F(0x65F7)     /* the menu pointer object */
#define W_DRAW_ORDER W7F(0x65F9)      /* the sprite pass walks objects in one of two orders */
#define W_MENU_SCREEN W7F(0x6601)     /* menu screen: script offset at 01:F972 */
#define W_MENU_NEXT W7F(0x6603)       /* set by a button: CODE_MENU_SHOW or CODE_MENU_LEAVE */

/* ---- code ---- */
enum {
  CODE_SPAWN = 0x0EBD56,          /* spawn an object from template X (jsr; X = object or $FFFF) */
  CODE_NEXT_OBJECT = 0x0E877D,    /* object handlers leave here */
  CODE_NEXT_VIA_HANDLER2 = 0x0E8778,
  CODE_OBJECT_DONE = 0x0E878A,
  CODE_RANDOM = 0x0E9379,         /* jsr: DP_RANDOM = a new random number */
  CODE_FADE_OUT = 0x04B331,       /* jsl: fade to black, a step a frame */
  CODE_LOAD_SCENE = 0x01FE97,     /* jsl: scene parameters for DP_LEVEL */
  CODE_MENU_SHOW = 0x0EE8A4,      /* jsl: show the menu screen W_MENU_SCREEN, run it */
  CODE_MENU_LOOP = 0x0EE92B,      /* the menu loop, once a frame */
  CODE_MENU_LEAVE = 0x0EE973,     /* rtl: leave the menus (W_MENU_NEXT value) */
  CODE_MENU_ITEMS = 0x0EEA8D,     /* jsr: place the screen's items */
  CODE_CHAR_TABLE = 0x0091C1,     /* ASCII -> font tile */
  CODE_PAUSE = 0x0E93AA,          /* the game's pause (jsr from 0E:93A6, Start; jmp
                                     from 0E:930F, an action's last box) */
  CODE_QUIT_TO_MENU = 0x0E817F,   /* outcome 3: back to the main menu from a level */
  CODE_MAIN_MENU = 0x0E806A,      /* the main flow: show the main menu */
};

/* object flag bits */
enum {
  MOVE_STOPPED = 0x0002,      /* OBJ_MOVE: no horizontal movement (waiting) */
  TILE_WAITING = 0x0020,      /* OBJ_TILE (units): waiting */
  STATE_OFF_GRID = 0x2000,    /* OBJ_STATE: not marked on the occupancy grid */
  ATTR_PART_TABLE = 0x4000,   /* OBJ_ATTR: parts from $93B3 (else $BE66); facing */
  ATTR_PALETTE = 0x0E00,      /* OBJ_ATTR / OBJ_TILE: sprite palette (bits 9-11) */
  KIND_SELECTABLE = 0x001E,   /* OBJ_KIND: the pointer can select / press it */
};

/* ---- access (side effects as the bus has them; D and DB as now) ---- */
/* (lda field,x: the operand, the last byte fetched, is on the data bus, so an
 * object past the low WRAM mirror, seen when forced, reads it as open bus) */
static inline uint16_t obj_get(Snes *s, uint16_t obj, int field) { s->mdr = (uint8_t)field; return nat_r16(s, (uint16_t)(s->cpu.d + obj + field)); }
static inline void obj_set(Snes *s, uint16_t obj, int field, uint16_t v) { nat_w16(s, (uint16_t)(s->cpu.d + obj + field), v); }
static inline uint16_t dp_get(Snes *s, int off) { return nat_dp16(s, (uint8_t)off); }
static inline void dp_set(Snes *s, int off, uint16_t v) { nat_set_dp16(s, (uint8_t)off, v); }
static inline uint16_t wram_get(Snes *s, uint32_t off) { return nat_wram16(s, off); }
static inline void wram_set(Snes *s, uint32_t off, uint16_t v) { nat_set_wram16(s, off, v); }
/* continue at a code address (native code that leaves by a jump) */
/* lda table,x (long): an index past the table can read open bus, which
 * returns the operand's bank byte (the last byte fetched) */
static inline uint16_t long_get(Snes *s, uint32_t table, uint16_t idx) {
  s->mdr = (uint8_t)(table >> 16);
  return nat_r16(s, (table + idx) & 0xFFFFFF);
}
static inline void obj_and(Snes *s, uint16_t obj, int field, uint16_t m) { obj_set(s, obj, field, obj_get(s, obj, field) & m); }
static inline void obj_or(Snes *s, uint16_t obj, int field, uint16_t m) { obj_set(s, obj, field, obj_get(s, obj, field) | m); }
/* a unit stops and waits, or walks on: MOVE_STOPPED and TILE_WAITING together */
static inline void unit_wait(Snes *s, uint16_t obj, bool on) {
  if (on) { obj_or(s, obj, OBJ_MOVE, MOVE_STOPPED); obj_or(s, obj, OBJ_TILE, TILE_WAITING); }
  else { obj_and(s, obj, OBJ_MOVE, (uint16_t)~MOVE_STOPPED); obj_and(s, obj, OBJ_TILE, (uint16_t)~TILE_WAITING); }
}
static inline void jump_to(Snes *s, uint32_t addr) { s->cpu.pb = (uint8_t)(addr >> 16); s->cpu.pc = (uint16_t)addr; }

#endif
