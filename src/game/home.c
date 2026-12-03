/*
 * "Back to the tent" (the first action of every troop, 0E:D4E4) in the
 * enhanced game (docs/PATHFINDING.md, "Troops sent home").
 *
 * The original marks only the troop's leader (target $FFFF, $0E bit 7) and
 * the rest follow; each unit then walks straight at the tent's spot ($E6 /
 * $E8) and leaves there, or the moment it's off the camera's screen (0E:A549),
 * through the leave routine 0E:8D67 that frees its place in the troop, and
 * frees the troop's slot when the last one has gone. In a castle with floors
 * the straight walk doesn't find its way: the units go round in circles, and
 * the troop stays in the status bar, selectable but useless, until they
 * happen to leave the screen.
 *
 * Here the whole troop is released at once: its units' places (07:39), its
 * count (07:29) and class (07:21) go and the slot is free to recruit into
 * (what the last unit's leaving does, 0E:8DDF); the units come back to the
 * tent's count (7F:FF0D, as 0E:A563 does for each). They stay in the world as
 * "ghosts" (the position byte of their $20 is $FF: the game's leave routine
 * skips them), can't be selected, and walk to the tent by the planner's route
 * (rts.c); one that finds no way, or is stuck, is gone after a few seconds.
 * Faithful mode keeps the original action.
 *
 * The step hook also holds the archers' attack (rts.c, mouse & keyboard).
 */
#include "kaw_util.h"

#define CODE_GO_HOME 0x0ED4E4
#define CODE_ATTACK 0x0E854Cu        /* archers' attack, the troop's volley */
#define CODE_MAP_LOADED 0x0DE407u    /* a level's map decompressed: the level (re)starts */
#define CODE_GAME_STEP 0x0E8236u     /* right after the gameplay loop's VBlank wait: once a game step */
#define TROOP_ACTION 0x0719          /* per troop (group): the action chosen */
#define TROOP_CLASS 0x0721           /* the class: -1 free, 7 the king */
#define TROOP_COUNT 0x0729
#define TROOP_SLOT 0x0731            /* where its units are in the list */
#define UNIT_LIST 0x0739
#define TYPE_TEMPLATE 0xF340         /* 7E:F340 per group: the unit type's template */
#define W_TENT_COUNTS W7F(0xFF0D)    /* troops left to recruit, per unit type */
#define W_FREED_COUNT W7F(0x645D)    /* groups freed since the status bar last looked (bytes) ... */
#define W_FREED_LIST W7F(0x645F)     /* ... and which */
#define W_SCORE_TICK W7F(0x65E3)

bool kaw_unit_ghost(Snes *s, uint16_t u) {
  uint16_t id = obj_get(s, u, OBJ_UNIT);
  return (id >> 8) == 0xFF && (id & 0xFF) < 0x10;
}

/* 0E:D4E4 (jsr, X = the unit the action is for) */
void kaw_home_action(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t leader = c->x;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  dp_set(s, 0xF8, (uint16_t)(dp_get(s, 0xF8) | 0x8000));
  uint16_t id = obj_get(s, leader, OBJ_UNIT), g = id & 0xFF;
  bool unit = leader >= W_OBJ_POOL && leader < 0x1C7D && (id >> 8) != 0xFF && g < 0x10;
  if (!unit || wram_get(s, TROOP_CLASS + g) == 0xFFFF || wram_get(s, TROOP_CLASS + g) == 7) {
    if (unit || (id >> 8) == 0xFF) { c->x = leader; nat_rts(s); return; }   /* (a ghost, or nothing to send) */
    c->pc = 0xD4EB;                                           /* (something else: the original goes on) */
    return;
  }
  uint16_t base = wram_get(s, TROOP_SLOT + g);
  uint16_t tmpl = wram_get(s, TYPE_TEMPLATE + g);
  uint16_t counter = nat_r16(s, 0x049EA8u + tmpl);
  uint16_t ids[8];
  int n = 0;
  for (uint16_t o = 0; o <= 0x0A; o += 2) {                   /* the troop's units, out of its places */
    uint16_t u = wram_get(s, UNIT_LIST + base + o);
    if (u & 0x8000 || u >= 0x2000) continue;
    ids[n++] = u;
    wram_set(s, UNIT_LIST + base + o, 0xFFFF);
  }
  bool first = false;
  for (int i = 0; i < n; i++) {                               /* back to the tent's count (0E:A563) */
    uint16_t v = (uint16_t)(wram_get(s, W_TENT_COUNTS + counter) + 1);
    wram_set(s, W_TENT_COUNTS + counter, v);
    first |= v == 1;
  }
  if (first) {                                                /* a counter that was 0 shows again */
    nat_call_long(s, 0x0DEF4B);
    if (dp_get(s, 0x21) == 7) dp_set(s, 0x21, 5);
  }
  wram_set(s, TROOP_COUNT + g, 0);                            /* the slot is free (0E:8DDF) */
  wram_set(s, TROOP_CLASS + g, 0xFFFF);
  wram_set(s, TROOP_ACTION + g, 0);
  uint16_t at = wram_get(s, W_FREED_COUNT);
  wram_set(s, W_FREED_LIST + at, g);
  wram_set(s, W_FREED_COUNT, (uint16_t)(at + 2));
  dp_set(s, 0x06, 1);
  wram_set(s, W_SCORE_TICK, (uint16_t)(wram_get(s, W_SCORE_TICK) + 0x41));
  for (int i = 0; i < n; i++) {                               /* the units: free of the troop, on their way */
    uint16_t u = ids[i];
    if (obj_get(s, u, OBJ_HANDLER) == 0xE38A) {               /* still coming out of the tent: out now (0E:E38A's end, */
      obj_set(s, u, 0x38, 1);                                 /* without its "the head becomes the leader", $FC) */
      obj_set(s, u, OBJ_HANDLER, 0xA1F0);
    }
    obj_set(s, u, OBJ_UNIT, (uint16_t)(0xFF00 | g));
    obj_set(s, u, OBJ_TARGET, 0);
    obj_set(s, u, OBJ_HANDLER2, 0x877D);
    obj_set(s, u, 0x0A, 0); obj_set(s, u, 0x0C, 0); obj_set(s, u, 0x2E, 0); obj_set(s, u, 0x32, 0);
    obj_set(s, u, OBJ_MOVE, (uint16_t)(obj_get(s, u, OBJ_MOVE) & ~0x00C0));   /* (no intents, no leaving flag) */
    obj_set(s, u, 0x10, (uint16_t)(obj_get(s, u, 0x10) & ~0x0020));
    kaw_rts_ghost_add(s, u);
  }
  uint16_t leader_now = dp_get(s, DP_LEADER);
  for (int i = 0; i < n; i++)
    if (ids[i] == leader_now) {                               /* the leader left: the nearest unit, or the king */
      uint16_t keep = dp_get(s, 0x59);
      dp_set(s, 0x59, leader_now);
      nat_call_long(s, 0x04D255);
      dp_set(s, 0x59, keep);
      break;
    }
  c->x = leader;
  nat_rts(s);
}

static void on_step(Snes *s, void *user) {
  (void)user;
  if (s->in_shadow || dp_get(s, DP_VBLANK) != 0x8045) return;   /* (in a level) */
  kaw_rts_ghost_step(s);
  kaw_rts_attack_step(s);
  kaw_build_step(s);
  kaw_info_step(s);
  kaw_blood_step(s);
}

/* archers' attack (0E:854C, X = a unit of the troop, $0A = the angle): held in rts.c */
static void on_attack(Snes *s, void *user) {
  (void)user;
  if (s->in_shadow) return;
  kaw_rts_attack(s, s->cpu.x, dp_get(s, 0x0A));
}

/* a level loads (a retry too): nothing held from before */
static void on_map_loaded(Snes *s, void *user) {
  (void)user;
  if (s->in_shadow) return;
  kaw_rts_level_reset();
  kaw_build_reset();
  kaw_info_reset();
  kaw_blood_reset();
}

/* An action chosen again cancels it (enhanced): the troop's chosen action
 * (07:19, what 0E:9332 runs each step: builders' tent, door, barrels...) or
 * the attack archers hold (rts.c) is the box pressed: no action any more
 * (07:19 = 0), and the action isn't run again. 0E:9302 (jsl, the status
 * bar's box in DB $011A, the leader in $FC) runs the box's action; an exec
 * hook there ends it at its rtl (0E:930E) instead. The first box (back to
 * the tent) and the last (pause) aren't actions that stay. */
#define CODE_ACTION 0x0E9302u
#define CODE_ACTION_END 0x930E
#define BOX_PAUSE 6
static bool installed;

static uint16_t leader_group(Snes *s) {
  uint16_t u = dp_get(s, DP_LEADER);
  if (u < W_OBJ_POOL || u >= 0x1C7D || kaw_unit_ghost(s, u)) return 0xFFFF;
  uint16_t g = obj_get(s, u, OBJ_UNIT) & 0xFF;
  return g < 6 && !(g & 1) ? g : 0xFFFF;                     /* (troops 0, 2, 4; not the king's 6) */
}

static void on_action(Snes *s, void *user) {
  (void)user;
  if (s->in_shadow) return;
  uint16_t g = leader_group(s);
  if (g == 0xFFFF) return;
  uint16_t box = nat_r16(s, ((uint32_t)s->cpu.db << 16) | 0x011A);
  if (box >= BOX_PAUSE) return;
  if (kaw_build_action(s, g, box)) { s->cpu.pc = CODE_ACTION_END; return; }   /* (builders placing what they build: build.c) */
  if (box == 0) return;
  if (wram_get(s, TROOP_ACTION + g) == box) wram_set(s, TROOP_ACTION + g, 0);
  else if (kaw_rts_attack_box(g) == (int)box) kaw_rts_attack_stop(g);
  else return;
  s->cpu.pc = CODE_ACTION_END;                                 /* (rtl) */
}

/* the status bar's box whose action the leader's troop has chosen (pressed
 * again, it's cancelled: the front end marks it with a red cross), or -1 */
int kaw_action_cancel_box(Snes *s) {
  if (!installed || !kaw_in_level(s) || kaw_menu_screen(s) != -1 || nat_r16(s, 0x7F646F) == 2) return -1;   /* (unit picking: the bar shows the unit types) */
  uint16_t g = leader_group(s);
  if (g == 0xFFFF) return -1;
  int b = kaw_build_box(g);
  if (b >= 0) return b;
  uint16_t a = wram_get(s, TROOP_ACTION + g);
  if (a >= 1 && a < BOX_PAUSE) return a;
  return kaw_rts_attack_box(g);
}

void kaw_home_install(Snes *s) {
  installed = true;
  kaw_blood_install();
  kaw_build_install();
  kaw_info_install();
  snes_set_exec_hook(s, CODE_ACTION, on_action, NULL);
  snes_set_native(s, CODE_GO_HOME, kaw_home_action, "go_home", SNES_NATIVE_RTS | SNES_NATIVE_ALWAYS);
  snes_set_exec_hook(s, CODE_GAME_STEP, on_step, NULL);
  snes_set_exec_hook(s, CODE_ATTACK, on_attack, NULL);
  snes_set_exec_hook(s, CODE_MAP_LOADED, on_map_loaded, NULL);
}
