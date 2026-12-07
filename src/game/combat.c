/*
 * Combat (bank 0E): what happens when two objects collide (the pair
 * handlers that 0E:C22F jumps to, see collide.c) and the helpers they share:
 * damage, knocking a unit back, sparks. All clean C (docs/TRANSLATION.md,
 * "Clean subsystems"): names, no register mirror. Each routine keeps exact
 * what can be read after it: the pair handlers, the knock and the spark
 * only what their (native) callers read; the state handlers nothing but
 * memory (they end at 0E:877D); the helpers called from code that isn't
 * all translated (0E:C271 damage, 0E:9D32 kill, 0B:ECEE ...) A, X, Y and
 * the flags as the original leaves them, set from the values the original
 * last loaded or compared (nat_adc16 where it adds).
 *
 * Object fields used here (see kaw_mem.h for the common ones): $0E / $10 /
 * $12 state flags, $14 / $16 x speed, $18 / $1A y speed, $1C timer, $20 unit
 * type (low byte), $22 attributes (bit 14: facing), $24 state handler, $26
 * kind, $28 / $2A / $2C / $2E / $32 animation, $36 health, $38 collision
 * type, $3A strength.
 */
#include "kaw_util.h"
/* ---- helpers (each a native of its own: RTS) ----
 *
 * The first four are clean C (docs/TRANSLATION.md, "Clean subsystems"):
 * only the pair handlers, 0E:CA8A and each other call them (every jsr in
 * bank 0E), and the pair handlers are native, so what's live after them is
 * what the C callers read: X (kept: the object), Y (never written: it passes
 * through, as 0B:ECEE stores it) and, after the spark, the carry. */

/* 0E:CB44: face the way the object moves: bit 14 of $22 set when $14 >= 0 */
static void face_by_speed(Snes *s, uint16_t o) {
  if (obj_get(s, o, OBJ_VX) & 0x8000) obj_and(s, o, OBJ_ATTR, 0xBFFF);
  else obj_or(s, o, OBJ_ATTR, 0x4000);
}
void kaw_face_by_speed(Snes *s) { face_by_speed(s, s->cpu.x); nat_rts(s); }

static uint16_t type_word(Snes *s, uint16_t o, uint32_t table) {
  return long_get(s, table, obj_get(s, o, OBJ_UNIT) & 0x00FF);
}

/* 0E:CB58: X = an object, A = how it was hit (0 / 1 / 2 / other): it's
 * knocked out of what it was doing (collision type 0, flags, animation),
 * then stunned for a while ($1C) or, if its unit type has a "hit"
 * animation for that kind of hit (tables 7E:F228 / F2C8 / F278), shown
 * with it; its state handler becomes 0E:CA8A (recovering). Unit type
 * whose 7E:F340 entry is $07C4, with bit 7 of $0E: only turned to face its
 * way. */
static void knock(Snes *s, uint16_t o, uint16_t how) {
  dp_set(s, 0x2F, how);
  dp_set(s, DP_CUR_OBJ, o);
  if (type_word(s, o, 0x7EF340) == 0x07C4 && (obj_get(s, o, OBJ_MOVE) & 0x0080)) {
    face_by_speed(s, o);                                     /* (jsr $cb44 ; jmp $cc40) */
    return;
  }
  obj_set(s, o, OBJ_COLLIDE, 0);                             /* CB7D */
  uint16_t st = obj_get(s, o, OBJ_STATE);
  obj_set(s, o, OBJ_STATE, (obj_get(s, o, OBJ_MOVE) & 0x0800) ? st | 0x0200 : st & 0xFDFF);
  obj_or(s, o, OBJ_MOVE, 0x0800);
  obj_and(s, o, OBJ_STATE, 0xFEFF);
  if (obj_get(s, o, OBJ_MOVE) & 0x0002) obj_or(s, o, OBJ_STATE, 0x0100);
  obj_or(s, o, OBJ_MOVE, 0x0002);
  obj_set(s, o, OBJ_HANDLER2, 0);
  obj_set(s, o, OBJ_ANIM_STEP, 3);
  obj_set(s, o, OBJ_ANIM_PERIOD, 0x000C);
  obj_set(s, o, OBJ_ANIM_TIME, 0);
  uint16_t anim;                                             /* a hit animation (CC37), else stunned (CBDA) */
  switch (dp_get(s, 0x2F)) {
    case 0: anim = 0; break;
    case 1:                                                  /* CBE4 */
      nat_call_near(s, CODE_RANDOM & 0xFFFF);                /* (keeps X) */
      obj_set(s, o, OBJ_ANIM_STEP, (uint16_t)((s->cpu.a & 3) + 2));
      anim = type_word(s, o, 0x7EF228);
      break;
    case 2: anim = type_word(s, o, 0x7EF2C8); break;         /* CC06 */
    default:                                                 /* CC1C */
      obj_set(s, o, OBJ_HANDLER2, 0x0009);
      obj_set(s, o, OBJ_ANIM_STEP, 0);
      anim = type_word(s, o, 0x7EF278);
      break;
  }
  if (anim) {
    obj_set(s, o, OBJ_PARTS, anim);
    obj_set(s, o, OBJ_DRAW, 0);
  } else {
    obj_set(s, o, OBJ_HANDLER2, 0x000A);
    obj_set(s, o, OBJ_ANIM_STEP, 0);
  }
  obj_set(s, o, OBJ_HANDLER, 0xCA8A);                        /* CC3B */
}
void kaw_knock(Snes *s) { uint16_t o = s->cpu.x; knock(s, o, s->cpu.a); s->cpu.x = o; nat_rts(s); }

/* adc: a + b + the carry the step before left (the original has no clc) */
static uint16_t adc_c(Snes *s, uint16_t a, uint16_t b) {
  uint32_t r = (uint32_t)a + b + ((s->cpu.p & FLAG_C) ? 1 : 0);
  nat_setp(s, FLAG_C, r > 0xFFFF);
  return (uint16_t)r;
}

/* 0E:CA45: X = an object: a spark (object template $10B8) at its position
 * + 1 plus 0-7 at random each way, each sum with the carry the step before
 * left (the caller's first, then the random routine's). Returns with the
 * carry set when no spark could be made; keeps X. */
static void spark_at(Snes *s, uint16_t o) {
  dp_set(s, 0x08, adc_c(s, obj_get(s, o, OBJ_X), 1));
  dp_set(s, 0x0A, adc_c(s, obj_get(s, o, OBJ_Y), 1));
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  dp_set(s, 0x08, adc_c(s, s->cpu.a & 7, dp_get(s, 0x08)));
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  dp_set(s, 0x0A, adc_c(s, s->cpu.a & 7, dp_get(s, 0x0A)));
  s->cpu.x = 0x10B8;
  nat_call_near(s, CODE_SPAWN & 0xFFFF);
  uint16_t spark = s->cpu.x;
  nat_setp(s, FLAG_C, spark == 0xFFFF);                      /* cpx #$ffff */
  if (spark != 0xFFFF) {
    obj_set(s, spark, OBJ_X, dp_get(s, 0x08));
    obj_set(s, spark, OBJ_Y, dp_get(s, 0x0A));
  }
}
void kaw_spark_at(Snes *s) { uint16_t o = s->cpu.x; spark_at(s, o); s->cpu.x = o; nat_rts(s); }

/* 0E:CA1E: X = an object: a spark, then knocked (0E:CB58) with a random
 * kind: 0, 2, 2 or 3 */
void kaw_spark_and_knock(Snes *s) {
  uint16_t o = s->cpu.x;
  spark_at(s, o);
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  uint16_t how = s->cpu.a & 3;
  knock(s, o, how == 1 ? 2 : how);
  s->cpu.x = o;
  nat_rts(s);
}



/* 0E:C271: X = an object, A = damage: health ($36) minus the damage (a
 * health that reaches exactly 0 becomes -1), unless it's kind 1 with bit 2
 * of $12 (not hurt). Returns A = the health, N set when it's below 0; the
 * other flags as the original leaves them (C and V from its sbc, or C from
 * its cmp #1), X and Y kept. */
void kaw_damage(Snes *s) {
  uint16_t o = s->cpu.x, by = s->cpu.a;
  dp_set(s, 0x2D, by);
  uint16_t kind = obj_get(s, o, OBJ_KIND), h = obj_get(s, o, OBJ_HEALTH);
  nat_setp(s, FLAG_C, kind >= 1);
  if (kind != 1 || !(obj_get(s, o, OBJ_STATE) & 0x0004)) {
    uint16_t r = (uint16_t)(h - by);
    nat_setp(s, FLAG_C, h >= by);
    nat_setp(s, FLAG_V, (h ^ by) & (h ^ r) & 0x8000);
    if (r == 0) r = 0xFFFF;
    obj_set(s, o, OBJ_HEALTH, r);
    h = r;
  }
  s->cpu.a = h;
  nat_nz16(s, h);
  nat_rts(s);
}

/* 0E:C292 / 0E:C2A8: X = an object: unless bit 0 of $12, DB $0769[its unit
 * type] = 5 / -17. Keeps X and Y; A as the original leaves it, N/Z from X
 * (its plx). */
static void unit_note(Snes *s, uint16_t v) {
  uint16_t o = s->cpu.x, a = obj_get(s, o, OBJ_STATE) & 0x0001;
  if (!a) {
    dbx_set(s, 0x0769, (obj_get(s, o, OBJ_UNIT) & 0x00FF), v);
    a = v;
  }
  s->cpu.a = a;
  nat_nz16(s, o);
  nat_rts(s);
}
void kaw_unit_note5(Snes *s) { unit_note(s, 0x0005); }
void kaw_unit_note_m17(Snes *s) { unit_note(s, 0xFFEF); }

/* 0E:9D32 (jsr, X = an object): it's killed. No more collisions, no
 * secondary handler; the leader with the box state 1 (7F:646F) closes the
 * box (7, timer $28); unless "off" (bit 0 of $12) it's noted (0E:C2A8).
 * Units (kind 1): an "off" one takes one from 7F:6417 (not below 0); a unit
 * type's own death routine (04:9EE4 by its record 7E:F340) runs if it has
 * one, else the routine in 7F:6709 (normally 0E:9DF6: start dying, handler
 * 0E:9E04); 7F:6709 is reset to 0E:9DF6. Other kinds: handler 0E:8CBA
 * (gone). Unit types $14 and up (never seen) hand over. */
void kaw_kill(Snes *s) {
  uint16_t o = s->cpu.x;
  dp_set(s, 0x59, o);
  obj_set(s, o, OBJ_COLLIDE, 0);
  obj_set(s, o, OBJ_HANDLER2, 0x877D);
  if (o == dp_get(s, DP_LEADER) && nat_r16(s, 0x7F646F) == 1) {
    nat_w16(s, 0x7F646F, 0x0007);
    nat_w16(s, 0x7F6471, 0x0028);
  }
  if (!(obj_get(s, o, OBJ_STATE) & 0x0001)) { s->cpu.x = o; nat_call_near(s, 0xC2A8); }   /* 9D56 */
  o = dp_get(s, 0x59);
  uint16_t kind = obj_get(s, o, OBJ_KIND);
  s->cpu.x = o;
  if (kind != 1) {                                                /* 9DD7: gone */
    obj_set(s, o, OBJ_HANDLER, 0x8CBA);
    nat_w16(s, 0x7F6709, 0x9DF6);
    s->cpu.a = 0x9DF6; nat_nz16(s, 0x9DF6); nat_setp(s, FLAG_C, kind >= 1);
    nat_rts(s);
    return;
  }
  if (obj_get(s, o, OBJ_STATE) & 0x0001) {
    uint16_t n = (uint16_t)(nat_r16(s, 0x7F6417) - 1);
    if (!(n & 0x8000)) nat_w16(s, 0x7F6417, n);
  }
  uint16_t type = obj_get(s, o, OBJ_UNIT) & 0x00FF;              /* 9D7B */
  if (type >= 0x14) {                                            /* (never seen: original) */
    s->cpu.a = type; nat_nz16(s, (uint16_t)(type - 0x14)); nat_setp(s, FLAG_C, true);
    s->cpu.pc = 0x9D9F;
    return;
  }
  uint16_t to = long_get(s, 0x049EE4, long_get(s, 0x7EF340, type));   /* the type's own routine */
  if (!to) to = nat_r16(s, 0x7F6709);                            /* 9DE4 */
  dp_set(s, 0x08, to);
  nat_w16(s, 0x7F6709, 0x9DF6);
  s->cpu.a = 0x9DF6; nat_nz16(s, o); nat_setp(s, FLAG_C, false);   /* (lda #$9DF6 ... ldx $59) */
  if (to != 0x9DF6) { s->cpu.pc = to; return; }                  /* jmp ($0008) */
  dp_set(s, 0x08, 0x9E04);                                       /* 9DF6 */
  dp_set(s, 0x0A, 0x0086);
  s->cpu.a = 0x0086; nat_nz16(s, 0x0086);
  nat_call_near(s, 0xA136);
  nat_rts(s);
}

/* ---- pair handlers (entered by 0E:C22F's jmp; see kaw_pair_run) ----
 *
 * Clean C (docs/TRANSLATION.md, "Clean subsystems"): names, no
 * instruction-by-instruction flag emulation. dp $79 / $7B are the two
 * objects (coll_a / coll_b), re-read where the original re-reads them.
 * What leaves a handler exactly as the original:
 *  - memory;
 *  - the carry, which 04:B915 carries into the next object's cell address
 *    (0E:C107 is verified with SNES_NATIVE_C_ONLY). A path ends with the
 *    carry the original set last: a comparison or addition of its own
 *    (set_c, sub16, add16), or the routine it called last, as calls pass
 *    the flags through;
 *  - what callees read (liveness.py): each call sets only those registers.
 *    0E:CA45 (the spark) and 0E:CA1E read the carry; 0B:ECEE stores Y in dp
 *    $0C, and Y is never set here, so it passes from callee to callee as in
 *    the original. (The stack below 0E:C107's return is dead: the
 *    original's phx / plx pairs and 0E:C702's plx aren't needed.)
 */

static uint16_t coll_a(Snes *s) { return dp_get(s, DP_COLL_A); }
static uint16_t coll_b(Snes *s) { return dp_get(s, DP_COLL_B); }
static void set_c(Snes *s, bool c) { nat_setp(s, FLAG_C, c); }
static uint16_t sub16(Snes *s, uint16_t a, uint16_t b) { set_c(s, a >= b); return (uint16_t)(a - b); }   /* sec ; sbc */
static uint16_t add16(Snes *s, uint16_t a, uint16_t b) { set_c(s, (uint32_t)a + b > 0xFFFF); return (uint16_t)(a + b); }   /* clc ; adc */

static void call(Snes *s, uint16_t addr, uint16_t x) { s->cpu.x = x; nat_call_near(s, addr); }
static void call_x(Snes *s, uint16_t addr, uint16_t x, uint16_t a) { s->cpu.x = x; s->cpu.a = a; nat_call_near(s, addr); }
static void sound(Snes *s, uint16_t o, uint16_t id) { call_x(s, 0xC005, o, id); }          /* keeps X, Y, P */
static void spark(Snes *s, uint16_t o) { call(s, 0xCA45, o); }          /* +1 to its place with the carry */
static void swap_pair(Snes *s) { nat_call_near(s, 0xC24A); }
/* 0E:C271: o's health less `by`; true when it's below 0 (the N it returns) */
static bool hurt(Snes *s, uint16_t o, uint16_t by) { call_x(s, 0xC271, o, by); return s->cpu.p & FLAG_N; }
/* 0E:9D32 with the routine it runs for a unit without its own (7F:6709) */
static void kill_by(Snes *s, uint16_t o, uint16_t routine) { nat_w16(s, 0x7F6709, routine); call(s, 0x9D32, o); }
/* 0B:ECEE: a push of `by` for o, less if the map is solid that way */
static uint16_t push_limit(Snes *s, uint16_t o, uint16_t by) {
  s->cpu.a = by; s->cpu.x = o;
  nat_call_long(s, 0x0BECEE);
  return s->cpu.a;
}

/* The opening test of most pairs (ldx $79/$7B ; lda field,x ; cmp #k):
 * the pair is swapped (0E:C24A) when (field == k) == swap_if_equal, and the
 * comparison's carry stays. */
static void pair_order(Snes *s, uint8_t who, int field, uint16_t k, bool swap_if_equal) {
  uint16_t v = obj_get(s, dp_get(s, who), field);
  set_c(s, v >= k);
  if ((v == k) == swap_if_equal) swap_pair(s);
}

/* 0E:C93A: two units fight. A sound at the first; the one further left
 * ($79 after a swap) pushes the other away (0B:ECEE limits the push), they
 * face each other, both are noted (0E:C292); each side's strength plus 0-7
 * at random: the weaker one gets a spark and is knocked about (0E:CA1E),
 * the stronger knocked with kind 1 and hurt by the weaker's strength; if
 * that takes its health below 0, the death sound (0E:9D32). */
static void pair_fight(Snes *s) {
  sound(s, coll_a(s), 0x0004);
  if (obj_get(s, coll_b(s), OBJ_X) < obj_get(s, coll_a(s), OBJ_X)) {
    uint16_t a = coll_a(s);
    dp_set(s, DP_COLL_A, coll_b(s));
    dp_set(s, DP_COLL_B, a);
  }
  uint16_t a = coll_a(s), b = coll_b(s);                     /* C954 */
  uint16_t push = push_limit(s, b, (uint16_t)(obj_get(s, a, OBJ_X) - obj_get(s, b, OBJ_X) + 0x0B));
  obj_set(s, b, OBJ_X, (uint16_t)(push + obj_get(s, b, OBJ_X)));
  bool b_left = obj_get(s, coll_a(s), OBJ_X) >= obj_get(s, coll_b(s), OBJ_X);
  obj_or(s, b_left ? coll_b(s) : coll_a(s), OBJ_ATTR, 0x4000);   /* they face each other */
  obj_and(s, b_left ? coll_a(s) : coll_b(s), OBJ_ATTR, 0xBFFF);
  if (!(obj_get(s, coll_a(s), OBJ_STATE) & 1)) call(s, 0xC292, coll_a(s));   /* C99C */
  if (!(obj_get(s, coll_b(s), OBJ_STATE) & 1)) call(s, 0xC292, coll_b(s));
  dp_set(s, 0x08, obj_get(s, coll_a(s), OBJ_STRENGTH));
  dp_set(s, 0x0A, obj_get(s, coll_b(s), OBJ_STRENGTH));
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  dp_set(s, 0x08, (uint16_t)((s->cpu.a & 7) + dp_get(s, 0x08)));
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  dp_set(s, 0x0A, (uint16_t)((s->cpu.a & 7) + dp_get(s, 0x0A)));
  bool b_wins = dp_get(s, 0x0A) >= dp_get(s, 0x08);
  uint8_t weak = b_wins ? DP_COLL_A : DP_COLL_B, strong = b_wins ? DP_COLL_B : DP_COLL_A;
  set_c(s, b_wins);                                          /* (the cmp's carry: 0E:CA1E's spark) */
  call(s, 0xCA1E, dp_get(s, weak));
  call_x(s, 0xCB58, dp_get(s, strong), 1);
  uint16_t by = obj_get(s, dp_get(s, strong), OBJ_STRENGTH), w = dp_get(s, weak);
  if (hurt(s, w, by)) kill_by(s, w, 0x9DF6);
}

/* 0E:C702: a unit runs into something that hurts it by the other's
 * strength. Dead: the other is knocked (0E:CB58) and it's killed (0E:9D32,
 * the death sound). Still alive: it's thrown back (state 0E:D345, its animation),
 * the death sound for the other (0E:9D32), and a puff (object template
 * $0F78) at the other's position, counted in 7F:6417, its $36 from the
 * other's unit type (7E:F2F0, low 3 bits - 2, at least 0). Returns from
 * 0E:C10B directly (plx ; rts drop 0E:C22F's return address). */
static void pair_hurt(Snes *s) {
  if (!(obj_get(s, coll_a(s), OBJ_STATE) & 1)) swap_pair(s);
  uint16_t by = obj_get(s, coll_b(s), OBJ_STRENGTH);         /* C70E */
  dp_set(s, 0x08, by);
  uint16_t a = coll_a(s), h = sub16(s, obj_get(s, a, OBJ_HEALTH), by);
  obj_set(s, a, OBJ_HEALTH, h);
  if (h & 0x8000) {                                          /* C78D: it dies */
    call_x(s, 0xCB58, coll_b(s), 1);
    kill_by(s, coll_a(s), 0x9DF6);
    return;
  }
  obj_set(s, a, OBJ_HANDLER, 0xD345);
  obj_set(s, a, OBJ_PARTS, 0x2481);
  obj_set(s, a, OBJ_DRAW, 0);
  obj_set(s, a, OBJ_ANIM_STEP, 1);
  obj_set(s, a, OBJ_ANIM_PERIOD, 6);
  obj_set(s, a, OBJ_ANIM_TIME, 0);
  kill_by(s, coll_b(s), 0x9DF6);
  uint16_t b = coll_b(s);
  dp_set(s, 0x2B, obj_get(s, b, OBJ_X));
  dp_set(s, 0x2F, obj_get(s, b, OBJ_Y));
  uint16_t k = long_get(s, 0x7EF2F0, obj_get(s, b, OBJ_UNIT) & 0xFF) & 7;
  dp_set(s, 0x0A, k >= 2 ? (uint16_t)(k - 2) : 0);
  call(s, CODE_SPAWN & 0xFFFF, 0x0F78);
  uint16_t puff = s->cpu.x;
  set_c(s, puff == 0xFFFF);                                  /* cpx #$ffff */
  if (puff == 0xFFFF) return;
  nat_w16(s, 0x7F6417, (uint16_t)(nat_r16(s, 0x7F6417) + 1));
  obj_set(s, puff, OBJ_X, dp_get(s, 0x2B));
  obj_set(s, puff, OBJ_Y, dp_get(s, 0x2F));
  obj_set(s, puff, OBJ_HEALTH, dp_get(s, 0x0A));
  obj_set(s, puff, OBJ_GOAL_Y, 0x0037);
}

/* a burst (0E:95F3, size 15) and sounds (0E:C005 $9C, 0E:9D32 with
 * $9E14): o the object that died */
static void burst(Snes *s, uint16_t o) {
  dp_set(s, 0x08, 0x000F);
  dp_set(s, 0x0A, 0x000F);
  call(s, 0x95F3, o);
  sound(s, o, 0x009C);
  kill_by(s, o, 0x9E14);
}

/* the end of 0E:C3BD / 0E:C3FB: o, hurt, still alive: a spark (0E:CA45)
 * and a sound; dead: a burst and other sounds */
static void hit_end(Snes *s, uint16_t o, bool dead) {
  if (dead) { burst(s, o); return; }
  spark(s, o);
  sound(s, o, 0x0004);
}

/* 0E:C3BD: something hits an object of kind $0A ($79 after a swap): the
 * other ($7B) is hurt by its strength (0E:C271). Still alive: a spark
 * (0E:CA45) and a sound; dead: a burst (0E:95F3, size 15) and other sounds
 * (0E:C005, 0E:9D32). */
static void pair_hit(Snes *s) {
  pair_order(s, DP_COLL_A, OBJ_KIND, 0x000A, false);
  uint16_t by = obj_get(s, coll_a(s), OBJ_STRENGTH), b = coll_b(s);   /* C3C9 */
  hit_end(s, b, hurt(s, b, by));
}

/* 0E:A0F6 (level 2's table): an object of kind $18 ($79 after a swap) is
 * gone at once (handler 0E:8CBA) and hurts the other by its strength
 * (0E:C271); dead, a sound (8) at it and its death (0E:9D32) by 0E:A128:
 * it blinks until its animation ends */
static void pair_a0f6(Snes *s) {
  pair_order(s, DP_COLL_A, OBJ_KIND, 0x0018, false);
  obj_set(s, coll_a(s), OBJ_HANDLER, 0x8CBA);
  uint16_t by = obj_get(s, coll_a(s), OBJ_STRENGTH), b = coll_b(s);
  if (!hurt(s, b, by)) return;
  b = coll_b(s);
  sound(s, b, 0x0008);
  kill_by(s, b, 0xA128);
}

/* 0E:C3FB: something hits an object of kind 2 ($79 after a swap; 0E:C39B
 * first). When the kind-2 object's $12 is 2, or equals the other's: the
 * other's health is taken from its own (below 0: unless bit 1 of its $0E,
 * its handler becomes 0E:8CBA); then the other is hurt by its strength as
 * in 0E:C3BD. */
static void pair_hit2(Snes *s) {
  pair_order(s, DP_COLL_A, OBJ_KIND, 0x0002, false);
  call(s, 0xC39B, coll_a(s));                                /* C407 */
  uint16_t st = obj_get(s, coll_a(s), OBJ_STATE);
  if (st != 2) {
    uint16_t other = obj_get(s, coll_b(s), OBJ_STATE);
    if (st != other) { set_c(s, st >= other); return; }
  }
  uint16_t bh = obj_get(s, coll_b(s), OBJ_HEALTH);           /* C41C */
  dp_set(s, 0x08, bh);
  uint16_t a = coll_a(s), h = sub16(s, obj_get(s, a, OBJ_HEALTH), bh);
  if (!(h & 0x8000)) obj_set(s, a, OBJ_HEALTH, h);
  else if (!(obj_get(s, a, OBJ_MOVE) & 0x0002)) obj_set(s, a, OBJ_HANDLER, 0x8CBA);
  uint16_t by = obj_get(s, a, OBJ_STRENGTH), b = coll_b(s);  /* C43D */
  hit_end(s, b, hurt(s, b, by));
}

/* 0E:C4E8: something meets an object of kind 1 ($7B after a swap): unless
 * bit 2 of its $12, a sound (0E:C005, $20) and the death sound (0E:9D32) */
static void pair_touch(Snes *s) {
  pair_order(s, DP_COLL_B, OBJ_KIND, 0x0001, false);
  uint16_t b = coll_b(s);
  if (obj_get(s, b, OBJ_STATE) & 0x0004) return;
  nat_w16(s, 0x7F6709, 0x9DF6);
  sound(s, b, 0x0020);
  call(s, 0x9D32, b);
}

/* the other ($79) moves with the object $7B (its speed $14, $18, through
 * dp $0A / $0C) */
static void carry_along(Snes *s) {
  uint16_t b = coll_b(s);
  dp_set(s, 0x0A, obj_get(s, b, OBJ_VX));
  dp_set(s, 0x0C, obj_get(s, b, OBJ_VY));
  uint16_t a = coll_a(s);
  obj_set(s, a, OBJ_X, add16(s, obj_get(s, a, OBJ_X), dp_get(s, 0x0A)));
  obj_set(s, a, OBJ_Y, add16(s, obj_get(s, a, OBJ_Y), dp_get(s, 0x0C)));
}

/* 0E:C5C0: an object of kind 5 ($7B after a swap) carries the other along:
 * the other's position + its speed ($14, $18) */
static void pair_carry(Snes *s) {
  pair_order(s, DP_COLL_B, OBJ_KIND, 0x0005, false);
  carry_along(s);
}

/* 0E:C5E7: seven times in eight, a walking unit ($79, handler 0E:A1F0,
 * animation done) picks up the other (handler 0E:BA31) unless its
 * strength is negative: that one's strength -1, the unit carries it
 * (handler 0E:BA9B, $08 = it), flags */
static void pair_pick_up(Snes *s) {
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  if ((s->cpu.a & 7) == 1) { set_c(s, true); return; }
  pair_order(s, DP_COLL_B, OBJ_HANDLER, 0xBA31, false);
  uint16_t a = coll_a(s), h = obj_get(s, a, OBJ_HANDLER);
  set_c(s, h >= 0xA1F0);
  if (h != 0xA1F0 || obj_get(s, a, OBJ_PARTS)) return;
  uint16_t b = coll_b(s);
  if (obj_get(s, b, OBJ_STRENGTH) & 0x8000) return;
  obj_set(s, b, OBJ_STRENGTH, 0xFFFF);
  a = coll_a(s);
  obj_set(s, a, OBJ_HANDLER, 0xBA9B);
  obj_set(s, a, OBJ_TARGET, coll_b(s));
  obj_and(s, a, OBJ_MOVE, 0x3FFF);
  obj_or(s, a, OBJ_STATE, 0x2000);
}

/* 0E:C581: an object of kind 5 ($7B after a swap) carries the other along
 * (the other's position + its speed) and hurts it by its strength
 * (0E:C271); dead, the death sound (0E:9D32). (dp $08 gets the A the test
 * left: the kind of the object $7B held before the swap.) */
static void pair_carry_hurt(Snes *s) {
  uint16_t kind = obj_get(s, coll_b(s), OBJ_KIND);
  pair_order(s, DP_COLL_B, OBJ_KIND, 0x0005, false);
  dp_set(s, 0x08, kind);
  carry_along(s);
  uint16_t by = obj_get(s, coll_b(s), OBJ_STRENGTH), a = coll_a(s);
  if (hurt(s, a, by)) kill_by(s, a, 0x9DF6);
}

/* 0E:C630: like 0E:C5E7 without the chance: a unit of collision type 6
 * ($79, low byte of $20) picks up the other (handler 0E:BA31) unless its
 * strength is negative: that one's strength -1, the unit carries it
 * (handler 0E:BA38, $26 = it), flags */
static void pair_pick_up_6(Snes *s) {
  pair_order(s, DP_COLL_B, OBJ_HANDLER, 0xBA31, false);
  uint16_t a = coll_a(s), type = obj_get(s, a, OBJ_UNIT) & 0xFF;
  set_c(s, type >= 6);
  if (type != 6) return;
  uint16_t b = coll_b(s);
  if (obj_get(s, b, OBJ_STRENGTH) & 0x8000) return;
  obj_set(s, b, OBJ_STRENGTH, 0xFFFF);
  a = coll_a(s);
  obj_set(s, a, OBJ_HANDLER, 0xBA38);
  obj_set(s, a, OBJ_KIND, coll_b(s));
  obj_and(s, a, OBJ_MOVE, 0x3FFF);
  obj_or(s, a, OBJ_STATE, 0x2000);
}

/* The pairs at 0E:CD7C..0E:D05C share a shape: make the object of one
 * collision type $79 (0E:C24A swaps), keep its strength ($3A) in $08,
 * 0E:C39B first when its type is 2. Returns $79. */
static uint16_t pair_strength(Snes *s) {
  uint16_t a = coll_a(s), type = obj_get(s, a, OBJ_COLLIDE);
  dp_set(s, 0x08, obj_get(s, a, OBJ_STRENGTH));
  set_c(s, type >= 2);
  if (type == 2) call(s, 0xC39B, a);
  return a;
}

/* o's countdown ($36) less the strength in dp $08: true when that takes it
 * below 0 (then it isn't stored) */
static bool wear_down(Snes *s, uint16_t o) {
  uint16_t c = sub16(s, obj_get(s, o, OBJ_COUNTDOWN), dp_get(s, 0x08));
  if (c & 0x8000) return true;
  obj_set(s, o, OBJ_COUNTDOWN, c);
  return false;
}

/* 0E:CC85: a type-$1E object ($7B after a swap) meets the other: the
 * other's strength in dp $08, a type-2 one first 0E:C39B; when the other's
 * $12 is set it hurts the type-$1E one by it (never seen in play, forced;
 * 0E:CCB2, or 0E:CD49 on level 21, which has its own copy at 0E:CD32 and
 * first runs 0E:D0B8): dead, its handler $F887 ($FE58), a sound, and off
 * level 21 the boss's parts updated; either way the other's handler 8CBA */
static void pair_cc85(Snes *s) {
  pair_order(s, DP_COLL_A, OBJ_COLLIDE, 0x001E, true);
  bool l21 = dp_get(s, DP_LEVEL) == 0x15;
  uint16_t a = pair_strength(s);
  if (!obj_get(s, a, OBJ_STATE)) { set_c(s, true); return; }
  if (l21) nat_call_near(s, 0xD0B8);                         /* CD49 */
  uint16_t b = coll_b(s);
  if (!l21) obj_and(s, b, OBJ_ATTR, 0xF1FF);                 /* CCB2 */
  if (wear_down(s, b)) {                                     /* dead */
    obj_set(s, b, OBJ_HANDLER, l21 ? 0xFE58 : 0xF887);
    sound(s, b, 0x009C);
    obj_set(s, b, OBJ_COUNTER, l21 ? 0x0020 : 0x0040);
    obj_set(s, b, OBJ_DRAW, 0x0020);
    if (!l21) {                                              /* CCDD: the boss's parts ($0773-$0777) */
      static const uint16_t part[3] = { 0x0773, 0x0775, 0x0777 }, bit[3] = { 2, 4, 8 };
      for (int i = 0; i < 3; i++) {
        uint16_t p = db_get(s, part[i]);
        set_c(s, b >= p);                                    /* cpx */
        if (b == p) db_set(s, 0x078F, db_get(s, 0x078F) & (uint16_t)~bit[i]);
      }
      if (!(db_get(s, 0x078F) & 0x000A)) {                      /* parts 1 and 3 both gone */
        obj_set(s, db_get(s, 0x0771), OBJ_HANDLER2, 0xF8E6);
        for (int i = 0; i < 3; i++) obj_set(s, db_get(s, part[i]), OBJ_ANIM_STEP, 0);
      }
    }
  }
  obj_set(s, coll_a(s), OBJ_HANDLER, 0x8CBA);                /* CD2A / CD74 */
}

/* 0E:C6C5: an object of kind $20 ($79 after a swap) hits the other, which
 * is hurt by its strength (0E:C271): still alive, a spark and a sound;
 * dead, two sparks and its death (0E:9D32, with whatever 7F:6709 holds).
 * Either way the kind-$20 object's handler becomes 0E:8CBA. */
static void pair_hit3(Snes *s) {
  pair_order(s, DP_COLL_A, OBJ_KIND, 0x0020, false);
  uint16_t by = obj_get(s, coll_a(s), OBJ_STRENGTH), b = coll_b(s);
  if (!hurt(s, b, by)) {
    spark(s, b);
    sound(s, b, 0x0004);
    obj_set(s, coll_a(s), OBJ_HANDLER, 0x8CBA);
    return;
  }
  obj_set(s, coll_a(s), OBJ_HANDLER, 0x8CBA);
  b = coll_b(s);
  spark(s, b);
  spark(s, b);
  call(s, 0x9D32, coll_b(s));
}

/* 0E:CC41: something touches an object waiting in state 0E:C66D ($7B, after
 * a swap if needed), which wakes it: its counter ($1E, what 0E:C66D waits
 * on) and animation step $78, animation $1BB1 from the start (period $F0),
 * drawing $20, state 0; dp $59 = it */
static void pair_wake(Snes *s) {
  pair_order(s, DP_COLL_B, OBJ_HANDLER, 0xC66D, false);
  uint16_t b = coll_b(s);                                    /* CC4D */
  obj_set(s, b, OBJ_COUNTER, 0x0078);
  obj_set(s, b, OBJ_PARTS, 0x1BB1);
  obj_set(s, b, OBJ_DRAW, 0x0020);
  obj_set(s, b, OBJ_ANIM_STEP, 0x0078);
  obj_set(s, b, OBJ_STATE, 0);
  obj_set(s, b, OBJ_ANIM_PERIOD, 0x00F0);
  obj_set(s, b, OBJ_ANIM_TIME, 0);
  dp_set(s, DP_CUR_OBJ, b);
}

/* 0E:C47A: $79 hits $7B (sound $1A; after a swap if $79 is "off"):
 * 0E:C292 on $79, 0E:CB58 (1) on $7B; $79's strength ($36) down by one,
 * and unless that uses it up or the two face the same way (then $79 is
 * killed, 0E:9D32), $7B is pushed 8 pixels the way $79 faces (0B:ECEE) */
static void pair_c47a(Snes *s) {
  sound(s, coll_a(s), 0x001A);
  if (obj_get(s, coll_a(s), OBJ_STATE) & 1) swap_pair(s);
  call(s, 0xC292, coll_a(s));                                /* C48E */
  call_x(s, 0xCB58, coll_b(s), 1);
  uint16_t a = coll_a(s), h = (uint16_t)(obj_get(s, a, OBJ_HEALTH) - 1);
  bool kill = h == 0 || (h & 0x8000);
  if (!kill) {
    obj_set(s, a, OBJ_HEALTH, h);
    uint16_t other = obj_get(s, coll_b(s), OBJ_ATTR) & 0x4000;
    dp_set(s, 0x0A, other);
    uint16_t attr = obj_get(s, coll_a(s), OBJ_ATTR);
    dp_set(s, 0x0C, attr);
    set_c(s, (attr & 0x4000) >= other);
    kill = (attr & 0x4000) == other;                         /* facing the same way */
  }
  if (kill) { call(s, 0x9D32, coll_a(s)); return; }          /* C4E2 */
  uint16_t b = coll_b(s);
  uint16_t push = push_limit(s, b, (dp_get(s, 0x0C) & 0x4000) ? 0x0008 : 0xFFF8);
  obj_set(s, b, OBJ_X, add16(s, push, obj_get(s, b, OBJ_X)));
}

/* 0E:C816: something touches a treasure (kind $16; after a swap, the
 * treasure is $79): taken only by the king (unit type 6) when he's not
 * "off" ($12 bit 0): a sound ($AA), its value ($0A) added to the score
 * (7F:6567), and it goes (no collision, drawing $20, handler 0E:8CBA) */
static void pair_treasure(Snes *s) {
  pair_order(s, DP_COLL_A, OBJ_KIND, 0x0016, false);
  uint16_t b = coll_b(s);                                    /* C822 */
  if (obj_get(s, b, OBJ_STATE) & 1) return;
  uint16_t type = obj_get(s, b, OBJ_UNIT) & 0xFF;
  set_c(s, type >= 6);
  if (type != 6) return;
  sound(s, coll_a(s), 0x00AA);
  uint16_t a = coll_a(s);
  nat_w16(s, 0x7F6567, add16(s, nat_r16(s, 0x7F6567), obj_get(s, a, OBJ_GOAL_X)));
  obj_set(s, a, OBJ_COLLIDE, 0);
  obj_set(s, a, OBJ_DRAW, 0x0020);
  obj_set(s, a, OBJ_HANDLER, 0x8CBA);
}

/* 0E:CD7C: type $1C meets something ($79 the other after the swap): only
 * when the other's $12 isn't 0 does anything happen (0E:CD9F, never seen in
 * play, forced): the $1C object's attribute bits $0E00 cleared, its
 * countdown less the strength (below 0: dead, handler $F8FB, a sound, no
 * more collisions), the other's handler 8CBA */
static void pair_cd7c(Snes *s) {
  pair_order(s, DP_COLL_A, OBJ_COLLIDE, 0x001C, true);
  uint16_t a = pair_strength(s);
  if (!obj_get(s, a, OBJ_STATE)) { set_c(s, true); return; }
  uint16_t b = coll_b(s);                                    /* CD9F */
  obj_and(s, b, OBJ_ATTR, 0xF1FF);
  if (wear_down(s, b)) {                                     /* CDB5: dead */
    obj_set(s, b, OBJ_HANDLER, 0xF8FB);
    sound(s, b, 0x009C);
    obj_set(s, b, OBJ_COUNTER, 0x0020);
    obj_set(s, b, OBJ_DRAW, 0x0020);
    obj_set(s, b, OBJ_COLLIDE, 0);
  }
  obj_set(s, coll_a(s), OBJ_HANDLER, 0x8CBA);                /* CDD0 */
}

/* level 4's boss reacts (the object at $077B: parts $1F05, handler
 * 0E:F5B4, counter $10) */
static void boss4_flinch(Snes *s) {
  uint16_t o = db_get(s, 0x077B);
  obj_set(s, o, OBJ_PARTS, 0x1F05);
  obj_set(s, o, OBJ_HANDLER, 0xF5B4);
  obj_set(s, o, OBJ_COUNTER, 0x0010);
}

/* 0E:CE34: something ($79) meets type $1B (made $7B by 0E:C24A when the
 * other way round): the $7B one is held by the boss part $79 (handler
 * 0E:F37B, target $79, no more collisions, made the current object dp $59;
 * unless of type 6, 0E:86BD first); level 4's boss reacts */
static void pair_ce34(Snes *s) {
  pair_order(s, DP_COLL_A, OBJ_COLLIDE, 0x001B, false);
  uint16_t b = coll_b(s);
  obj_set(s, b, OBJ_HANDLER, 0xF37B);
  obj_set(s, b, OBJ_COLLIDE, 0);
  dp_set(s, DP_CUR_OBJ, b);
  uint16_t type = obj_get(s, b, OBJ_UNIT) & 0xFF;
  set_c(s, type >= 6);
  if (type != 6) call(s, 0x86BD, b);
  obj_set(s, b, OBJ_TARGET, coll_a(s));
  boss4_flinch(s);
}

/* 0E:CE6F: type $1B ($79) meets something: the other's handler becomes
 * 0E:F406 with $79 as its target; level 4's boss reacts. (With the types
 * the other way round, 0E:CE96, never seen in play: the same for the $7B
 * one.) */
static void pair_ce6f(Snes *s) {
  uint16_t type = obj_get(s, coll_a(s), OBJ_COLLIDE);
  set_c(s, type >= 0x1B);
  bool first = type == 0x1B;
  uint16_t o = first ? coll_b(s) : coll_a(s);
  obj_set(s, o, OBJ_HANDLER, 0xF406);
  obj_set(s, o, OBJ_TARGET, first ? coll_a(s) : coll_b(s));
  boss4_flinch(s);
}

/* 0E:CEC8: type $1A meets something: 0E:F58C on the other one, a sound
 * ($24) */
static void pair_cec8(Snes *s) {
  uint16_t type = obj_get(s, coll_a(s), OBJ_COLLIDE);
  set_c(s, type >= 0x1A);
  uint16_t o = type == 0x1A ? coll_b(s) : coll_a(s);
  call(s, 0xF58C, o);
  sound(s, o, 0x0024);
}

/* 0E:CEDD: something meets type $1D (a Steam Hammer part): unless the
 * other one has bit 0 of its state, or the part at $0779 is already
 * smoking (handler 0E:FA7F), the part at $0787 sparks once (handler
 * 0E:FB20) */
static void pair_cedd(Snes *s) {
  uint16_t type = obj_get(s, coll_a(s), OBJ_COLLIDE);
  set_c(s, type >= 0x1D);
  uint16_t o = type == 0x1D ? coll_b(s) : coll_a(s);
  if (obj_get(s, o, OBJ_STATE) & 1) return;
  uint16_t h = obj_get(s, db_get(s, 0x0779), OBJ_HANDLER);
  set_c(s, h >= 0xFA7F);
  if (h == 0xFA7F) return;
  obj_set(s, db_get(s, 0x0787), OBJ_HANDLER, 0xFB20);
}

/* 0E:CF02: something meets type $19 (made $7B): the other ($79) is
 * knocked down: handler 0E:F563, secondary handler 0E:877D, counter $40,
 * moving again, parts $1D2C, drawing $20, animation step 1 period 4, no
 * more collisions */
static void pair_cf02(Snes *s) {
  pair_order(s, DP_COLL_A, OBJ_COLLIDE, 0x0019, false);
  pair_strength(s);
  uint16_t a = coll_a(s);
  obj_set(s, a, OBJ_HANDLER, 0xF563);
  obj_set(s, a, OBJ_HANDLER2, 0x877D);
  obj_set(s, a, OBJ_COUNTER, 0x0040);
  obj_and(s, a, OBJ_MOVE, 0xFFFD);
  obj_set(s, a, OBJ_PARTS, 0x1D2C);
  obj_set(s, a, OBJ_DRAW, 0x0020);
  obj_set(s, a, OBJ_ANIM_STEP, 1);
  obj_set(s, a, OBJ_ANIM_PERIOD, 4);
  obj_set(s, a, OBJ_COLLIDE, 0);
}

/* 0E:CF4D: type $18 hits something: outside level $15, the objects at
 * $0779 and $077B lose attribute bits $0E00 (level $15: 0E:D0B8); the
 * other's countdown less the strength, the $18 object gone (0E:8CBA).
 * Below 0 (0E:CF99, never seen in play, forced) the boss is beaten: parts
 * $1EE7 for $077B and handler $F20D, parts $1E72 for $0779 (level $15:
 * handler $F282 for $077D), a sound. */
static void pair_cf4d(Snes *s) {
  pair_order(s, DP_COLL_A, OBJ_COLLIDE, 0x0018, true);
  pair_strength(s);
  uint16_t level = dp_get(s, DP_LEVEL);
  set_c(s, level >= 0x15);
  if (level == 0x15) nat_call_near(s, 0xD0B8);               /* CF87 */
  else {
    obj_and(s, db_get(s, 0x0779), OBJ_ATTR, 0xF1FF);
    obj_and(s, db_get(s, 0x077B), OBJ_ATTR, 0xF1FF);
  }
  if (wear_down(s, coll_b(s))) {                             /* CF99: dead (never seen in play) */
    level = dp_get(s, DP_LEVEL);
    set_c(s, level >= 0x15);
    uint16_t o;
    if (level != 0x15) {
      o = db_get(s, 0x077B);
      obj_set(s, o, OBJ_PARTS, 0x1EE7);
      obj_set(s, o, OBJ_DRAW, 0x0020);
      o = db_get(s, 0x0779);
      obj_set(s, o, OBJ_HANDLER, 0xF20D);
      sound(s, o, 0x009C);
      obj_set(s, o, OBJ_PARTS, 0x1E72);
    } else {                                                 /* CFD2 */
      o = db_get(s, 0x077D);
      obj_set(s, o, OBJ_HANDLER, 0xF282);
      sound(s, o, 0x009C);
    }
    obj_set(s, o, OBJ_DRAW, 0x0020);
    obj_set(s, o, OBJ_COUNTER, 0x0040);
  }
  obj_set(s, coll_a(s), OBJ_HANDLER, 0x8CBA);                /* CFCA */
}

/* 0E:CFEE: type $17 hits something (both paths never seen in play,
 * forced). Level $0B (0E:D05D): unless bits 1-3 of $078F, and when the
 * other's $12 is set, the $17 object's attribute bits $0E00 cleared and
 * its countdown less the strength (below 0: dead, handler $FA0A, a sound;
 * else the other's handler 8CBA). Other levels: nothing while bit 0 of
 * $078F is set, else (0E:D019) a type 2 or 6 other clears the attribute
 * bits of the part at $0775, the $17 object's countdown less the strength
 * (below 0: the part at $0775 dies, handler $F322), the other's handler
 * 8CBA. */
static void pair_cfee(Snes *s) {
  uint16_t level = dp_get(s, DP_LEVEL);
  set_c(s, level >= 0x0B);
  if (level == 0x0B) {                                       /* D05D (never seen in play) */
    if (db_get(s, 0x078F) & 0x000E) return;
    pair_order(s, DP_COLL_A, OBJ_COLLIDE, 0x0017, true);
    uint16_t a = pair_strength(s);
    if (!obj_get(s, a, OBJ_STATE)) { set_c(s, true); return; }
    uint16_t b = coll_b(s);
    obj_and(s, b, OBJ_ATTR, 0xF1FF);
    uint16_t c = sub16(s, obj_get(s, b, OBJ_COUNTDOWN), dp_get(s, 0x08));
    obj_set(s, b, OBJ_COUNTDOWN, c);                         /* (stored either way) */
    if (!(c & 0x8000)) { obj_set(s, coll_a(s), OBJ_HANDLER, 0x8CBA); return; }
    obj_set(s, b, OBJ_HANDLER, 0xFA0A);                      /* dead (the other's handler kept) */
    sound(s, b, 0x009C);
    obj_set(s, b, OBJ_COUNTER, 0x0040);
    obj_set(s, b, OBJ_DRAW, 0x0020);
    return;
  }
  pair_order(s, DP_COLL_A, OBJ_COLLIDE, 0x0017, true);
  pair_strength(s);
  if (db_get(s, 0x078F) & 0x0001) return;
  uint16_t type = obj_get(s, coll_a(s), OBJ_COLLIDE);        /* D019 (never seen in play) */
  set_c(s, type == 2 || type >= 6);                          /* (cmp #2 ; beq ; cmp #6) */
  if (type == 2 || type == 6) obj_and(s, db_get(s, 0x0775), OBJ_ATTR, 0xF1FF);
  if (wear_down(s, coll_b(s))) {                             /* D040: the part at $0775 dies */
    uint16_t o = db_get(s, 0x0775);
    obj_set(s, o, OBJ_HANDLER, 0xF322);
    sound(s, o, 0x009C);
    obj_set(s, o, OBJ_COUNTER, 0x0080);
    obj_set(s, o, OBJ_COLLIDE, 0);
  }
  obj_set(s, coll_a(s), OBJ_HANDLER, 0x8CBA);                /* D055 */
}

/* 0E:C7A2: an object of type $1F ($79 after a swap) and another ($7B):
 * standing still, it starts rolling the way the other faces (x speed 1 or
 * -1, $1E = 0); rolling faster than 1, it costs the other 10 health
 * (0E:AFE7, its hit animation 0E:85A8). The other protected (state bit 2:
 * $79 bounces up, y speed -3) or dying (health 0 or less: 0E:9D32, sound
 * $9DF6) were never seen in play (forced). */
static void pair_roller(Snes *s) {
  pair_order(s, DP_COLL_A, OBJ_KIND, 0x001F, false);
  dp_set(s, 0x0A, obj_get(s, coll_b(s), OBJ_ATTR));
  uint16_t a = coll_a(s), vx = obj_get(s, a, OBJ_VX);
  if (!vx) {
    dp_set(s, 0x08, (obj_get(s, coll_b(s), OBJ_ATTR) & 0x4000) ? 0x0001 : 0xFFFF);
    a = coll_a(s);
    obj_set(s, a, OBJ_VX_FRAC, 0);
    obj_set(s, a, OBJ_VX, dp_get(s, 0x08));
    obj_set(s, a, OBJ_COUNTER, 0);
    return;
  }
  if (vx == 0x0001 || vx == 0xFFFF) { set_c(s, true); return; }   /* C7DB */
  set_c(s, false);
  uint16_t b = coll_b(s);
  if (obj_get(s, b, OBJ_STATE) & 0x0004) {                   /* C801: protected, it bounces up */
    a = coll_a(s);
    obj_set(s, a, OBJ_VY, 0xFFFD);
    obj_set(s, a, OBJ_VY_FRAC, 0);
    return;
  }
  uint16_t c = sub16(s, obj_get(s, b, OBJ_COUNTDOWN), 0x000A);
  if (c == 0 || (c & 0x8000)) { kill_by(s, b, 0x9DF6); return; }   /* C80B: dying */
  obj_set(s, b, OBJ_COUNTDOWN, c);
  call(s, 0xAFE7, b);
  call(s, 0x85A8, b);
}

/* 0E:C50E: kind $0C ($79 after a swap) meets something: when the other
 * shows parts $190B, the kind $0C one breaks (counter -1, drawing $20,
 * 7 pieces (0E:C857), a sound ($9E), an object at its place (0E:A061,
 * offsets 0)) and the other becomes parts $1968, drawing $20, no more
 * collisions, handler 0E:877D, attributes $28. (The real world's second
 * level.) */
static void pair_c50e(Snes *s) {
  pair_order(s, DP_COLL_A, OBJ_KIND, 0x000C, false);
  uint16_t parts = obj_get(s, coll_b(s), OBJ_PARTS);
  set_c(s, parts >= 0x190B);
  if (parts != 0x190B) return;
  uint16_t a = coll_a(s);
  obj_set(s, a, OBJ_COUNTER, 0xFFFF);
  obj_set(s, a, OBJ_DRAW, 0x0020);
  call_x(s, 0xC857, a, 6);
  sound(s, a, 0x009E);
  dp_set(s, 0x0C, 0);
  dp_set(s, 0x0E, 0);
  call(s, 0xA061, a);
  uint16_t b = coll_b(s);
  obj_set(s, b, OBJ_DRAW, 0x0020);
  obj_set(s, b, OBJ_COLLIDE, 0);
  obj_set(s, b, OBJ_PARTS, 0x1968);
  obj_set(s, b, OBJ_HANDLER, 0x877D);
  obj_set(s, b, OBJ_ATTR, 0x0028);
}

/* 0E:C8A4: kind $15 ($79 after a swap) meets something: a sound ($AA),
 * it's done (handler 0E:8CBA), one more in 7F:6567 */
static void pair_c8a4(Snes *s) {
  pair_order(s, DP_COLL_A, OBJ_KIND, 0x0015, false);
  uint16_t a = coll_a(s);
  sound(s, a, 0x00AA);
  obj_set(s, a, OBJ_HANDLER, 0x8CBA);
  nat_w16(s, 0x7F6567, (uint16_t)(nat_r16(s, 0x7F6567) + 1));
}

/* 0E:C56F: kind 1 ($79 after a swap) meets something: the other turns
 * round (0E:B38E) */
static void pair_c56f(Snes *s) {
  pair_order(s, DP_COLL_A, OBJ_KIND, 0x0001, false);
  call(s, 0xB38E, coll_b(s));
}

/* 0E:CEB2: type $1A meets something: the other one dies (0E:9D32, the
 * routine 0E:9DF6) */
static void pair_ceb2(Snes *s) {
  uint16_t type = obj_get(s, coll_a(s), OBJ_COLLIDE);
  set_c(s, type >= 0x1A);
  kill_by(s, type == 0x1A ? coll_b(s) : coll_a(s), 0x9DF6);
}

/* 0E:D0E3 (jsr): attribute bits $0E00 of the object X cleared */
static uint16_t attr_clear(Snes *s, uint16_t o) {
  uint16_t a = obj_get(s, o, OBJ_ATTR) & 0xF1FF;
  obj_set(s, o, OBJ_ATTR, a);
  s->cpu.a = a;                                              /* (A and N/Z as the original leaves them) */
  nat_nz16(s, a);
  return a;
}
void kaw_attr_clear(Snes *s) { attr_clear(s, s->cpu.x); nat_rts(s); }

/* 0E:D0B8 (jsr, level $15's boss hit: 0E:CC85, 0E:CF4D): 0E:D0E3 for each
 * of the parts at DB $0775-$0781 (ends with X = the last) */
void kaw_boss21_attr_clear(Snes *s) {
  for (uint16_t a = 0x0775; a <= 0x0781; a += 2) attr_clear(s, s->cpu.x = db_get(s, a));
  nat_rts(s);
}

/* Runs the translated pair handler at h (0E:C22F's target; the original's
 * stack: 0E:C10B's and 0E:C22F's return addresses pushed). False if h
 * isn't translated. On return the carry is the original's; the caller
 * returns from 0E:C107. */
bool kaw_pair_run(Snes *s, uint16_t h) {
  switch (h) {
    case 0xC93A: pair_fight(s); break;
    case 0xC702: pair_hurt(s); break;
    case 0xC3BD: pair_hit(s); break;
    case 0xC3FB: pair_hit2(s); break;
    case 0xC4E8: pair_touch(s); break;
    case 0xC5C0: pair_carry(s); break;
    case 0xC5E7: pair_pick_up(s); break;
    case 0xC581: pair_carry_hurt(s); break;
    case 0xC630: pair_pick_up_6(s); break;
    case 0xCC85: pair_cc85(s); break;
    case 0xC6C5: pair_hit3(s); break;
    case 0xC816: pair_treasure(s); break;
    case 0xCC41: pair_wake(s); break;
    case 0xC47A: pair_c47a(s); break;
    case 0xC7A2: pair_roller(s); break;
    case 0xCD7C: pair_cd7c(s); break;
    case 0xCE34: pair_ce34(s); break;
    case 0xCE6F: pair_ce6f(s); break;
    case 0xCEC8: pair_cec8(s); break;
    case 0xCEDD: pair_cedd(s); break;
    case 0xCF02: pair_cf02(s); break;
    case 0xCF4D: pair_cf4d(s); break;
    case 0xCFEE: pair_cfee(s); break;
    case 0xA0F6: pair_a0f6(s); break;
    case 0xC50E: pair_c50e(s); break;
    case 0xC56F: pair_c56f(s); break;
    case 0xC8A4: pair_c8a4(s); break;
    case 0xCEB2: pair_ceb2(s); break;
    default: return false;
  }
  return true;
}

/* ---- object state handlers (entered by a jump with X = the object; they
 * leave by 0E:877D, the next object) ---- */


/* ---- clean C (docs/TRANSLATION.md, "Clean subsystems"): state handlers
 * that end at the dispatch loop's 0E:877D, where A, X, Y and the flags are
 * dead (SNES_NATIVE_AXY_DEAD). Plain C on the object's fields; calls into
 * other routines set only what the callee reads (liveness.py: X = the
 * object, A for the sound 0E:C005, Y for 0E:8FF9). ---- */
static void next_obj(Snes *s) { jump_to(s, 0x0E877D); }
/* a unit held (by a hook, 0E:BA73, or a carrier, 0E:BAC4) hangs 1 right of
 * and 1 above its holder, waiting */
static void hang_from(Snes *s, uint16_t o, uint16_t holder) {
  uint16_t x = obj_get(s, holder, OBJ_X), y = obj_get(s, holder, OBJ_Y);
  dp_set(s, 0x08, x);
  dp_set(s, 0x0A, y);
  obj_set(s, o, OBJ_TILE, obj_get(s, o, OBJ_TILE) | TILE_WAITING);
  obj_set(s, o, OBJ_MOVE, obj_get(s, o, OBJ_MOVE) | MOVE_STOPPED);
  obj_set(s, o, OBJ_X, (uint16_t)(x + 1));
  obj_set(s, o, OBJ_Y, (uint16_t)(y - 1));
}
/* the holder of a unit that lets go: strength -30, health 60, drawing $20 */
static void let_go(Snes *s, uint16_t holder) {
  obj_set(s, holder, OBJ_STRENGTH, (uint16_t)-30);
  obj_set(s, holder, OBJ_HEALTH, 60);
  obj_set(s, holder, OBJ_DRAW, 0x0020);
}

/* 0E:CA8A: a unit knocked about (0E:CB58): it moves (0E:AFCD); its timer
 * ($1C) counts down, or without one it waits for its animation ($2E) to
 * end. Then it's back to its unit type's own state: animation, timer,
 * handler and collision type from its type's record (7E:F340, then tables
 * 04:9EB4..9ECE), flags, 0D:F65A, facing (0E:CB44). */
void kaw_recover(Snes *s) {
  uint16_t o = s->cpu.x;
  call_x(s, 0xAFCD, o, 0);                                     /* it moves (keeps X) */
  uint16_t timer = obj_get(s, o, OBJ_HANDLER2);
  if (timer) {
    obj_set(s, o, OBJ_HANDLER2, --timer);
    if (timer) { next_obj(s); return; }
  } else if (obj_get(s, o, OBJ_PARTS)) { next_obj(s); return; }
  dp_set(s, 0x0C, o);                                          /* CAA1 */
  uint16_t rec = nat_r16(s, 0x7EF340u + (obj_get(s, o, OBJ_UNIT) & 0xFF));   /* its type's record */
  dp_set(s, 0x08, rec);
  static const uint16_t from[7] = { 0x9EC6, 0x9EC2, 0x9EC4, 0x9EC8, 0x9EB4, 0x9EBC, 0x9ECE };
  static const uint8_t to[7] = { OBJ_PARTS, OBJ_ANIM_STEP, OBJ_ANIM_PERIOD, OBJ_DRAW, OBJ_HANDLER2, OBJ_HANDLER, OBJ_COLLIDE };
  for (int i = 0; i < 7; i++) obj_set(s, o, to[i], nat_r16(s, (0x040000u + from[i] + rec) & 0xFFFFFF));
  obj_set(s, o, OBJ_ANIM_TIME, 0);
  obj_set(s, o, OBJ_STATE, obj_get(s, o, OBJ_STATE) & ~STATE_OFF_GRID);
  s->cpu.x = o;
  nat_call_long(s, 0x0DF65A);                                  /* (keeps X) */
  uint16_t st = obj_get(s, o, OBJ_STATE), move = obj_get(s, o, OBJ_MOVE);
  move = (st & 0x0200) ? (move | 0x0800) : (move & 0xF7FF);    /* (CB12, bit 9 set: never seen in play) */
  obj_set(s, o, OBJ_MOVE, move);
  if (st & 0x0100) {
    obj_set(s, o, OBJ_TILE, obj_get(s, o, OBJ_TILE) | TILE_WAITING);
    obj_set(s, o, OBJ_MOVE, move | MOVE_STOPPED);
  } else {
    obj_set(s, o, OBJ_TILE, obj_get(s, o, OBJ_TILE) & ~TILE_WAITING);
    obj_set(s, o, OBJ_MOVE, move & ~MOVE_STOPPED);
  }
  call_x(s, 0xCB44, o, 0);                                     /* its facing */
  next_obj(s);
}

/* 0E:C2BE (jsr, a unit type's start): the object in dp $7B becomes a
 * shooter (animation $1017, $32 = $20, timer 1, handler 0E:C2E1). When
 * its $26 isn't $11 the pair is swapped first (0E:C24A; never seen in play). */
void kaw_shooter_start(Snes *s) {
  uint16_t kind = obj_get(s, coll_b(s), OBJ_KIND);
  if (kind != 0x0011) {                                      /* (the pair swapped) */
    s->cpu.x = coll_b(s);
    s->cpu.a = kind;
    nat_nz16(s, (uint16_t)(kind - 0x0011));
    nat_setp(s, FLAG_C, kind >= 0x0011);
    nat_call_near(s, 0xC24A);
  } else nat_setp(s, FLAG_C, true);
  uint16_t o = coll_b(s);
  obj_set(s, o, OBJ_PARTS, 0x1017);
  obj_set(s, o, OBJ_DRAW, 0x0020);
  obj_set(s, o, OBJ_COUNTER, 0x0001);
  obj_set(s, o, OBJ_HANDLER, 0xC2E1);
  s->cpu.x = o;                                              /* (A, X and the flags as the original */
  s->cpu.a = 0xC2E1;                                         /* leaves them) */
  nat_nz16(s, 0xC2E1);
  nat_rts(s);
}

/* 0E:C2E1: an object that shoots while its timer ($1E) runs: each frame a
 * shot (object template $0644) 3 pixels above it and in front of it (16
 * to the right, or 9 to the left when bit 14 of $22 is set), moving that
 * way ($14 / $16 = 0 / $7530 or -1 / $84D0) and up ($1A = $84D0). When the
 * timer runs out: animation $20, handler 0E:C358 (kaw_countdown_parts),
 * timer 300. */
void kaw_shooter(Snes *s) {
  uint16_t o = s->cpu.x;
  uint16_t t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  obj_set(s, o, OBJ_COUNTER, t);
  if (t & 0x8000) {
    obj_set(s, o, OBJ_DRAW, 0x0020);
    obj_set(s, o, OBJ_HANDLER, 0xC358);
    obj_set(s, o, OBJ_COUNTER, 300);
    next_obj(s);
    return;
  }
  bool left = obj_get(s, o, OBJ_ATTR) & 0x4000;
  uint16_t x = obj_get(s, o, OBJ_X);
  dp_set(s, 0x08, x);
  dp_set(s, 0x0A, (uint16_t)(obj_get(s, o, OBJ_Y) - 3));
  dp_set(s, 0x0E, 0x84D0);                                     /* y speed */
  dp_set(s, 0x0C, 0);
  dp_set(s, 0x08, (uint16_t)(left ? x - 9 : x + 16));          /* (left: clc ; sbc #8) */
  dp_set(s, 0x45, left ? 0x84D0 : 0x7530);                     /* x speed: 0:$7530 or -1:$84D0 */
  dp_set(s, 0x0C, left ? 0xFFFF : 0);
  s->cpu.x = 0x0644;                                           /* C322: the shot's template */
  nat_call_near(s, CODE_SPAWN & 0xFFFF);
  uint16_t shot = s->cpu.x;
  if (shot != 0xFFFF) {
    obj_set(s, shot, OBJ_X, dp_get(s, 0x08));
    obj_set(s, shot, OBJ_Y, dp_get(s, 0x0A));
    obj_set(s, shot, OBJ_VY, 0);
    obj_set(s, shot, OBJ_VY_FRAC, dp_get(s, 0x0E));
    obj_set(s, shot, OBJ_VX, dp_get(s, 0x0C));
    obj_set(s, shot, OBJ_VX_FRAC, dp_get(s, 0x45));
  }
  next_obj(s);
}

/* 0E:B9BE (jsr, X = a unit): one time in 128 (random & $7F = $0A) a shot
 * (object $0644) 3 pixels above it, in front (6 left or 17 right, by bit
 * 14 of $22: with the carry the cmp left), moving 4 that way, y speed
 * $7FFF. Ends with X = dp $59. */
void kaw_shoot_chance(Snes *s) {
  uint16_t o = s->cpu.x;
  nat_call_near(s, CODE_RANDOM & 0xFFFF);                    /* (keeps X) */
  uint16_t a = s->cpu.a & 0x007F;
  nat_setp(s, FLAG_C, a >= 0x000A);
  if (a == 0x000A) {
    bool right = obj_get(s, o, OBJ_ATTR) & 0x4000;
    uint16_t x = obj_get(s, o, OBJ_X);
    dp_set(s, 0x08, right ? nat_adc16(s, x, 0x0010, true)   /* (adc with the cmp's carry: +17) */
                          : nat_adc16(s, x, (uint16_t)~0x0006, true));
    dp_set(s, 0x0A, nat_adc16(s, obj_get(s, o, OBJ_Y), (uint16_t)~0x0003, true));
    dp_set(s, 0x0C, right ? 0x0004 : 0xFFFC);
    dp_set(s, 0x0E, 0x0001);
    s->cpu.a = 0x0001;
    s->cpu.x = 0x0644;
    nat_nz16(s, 0x0644);
    nat_call_near(s, 0xBD56);
    uint16_t n = s->cpu.x;
    nat_setp(s, FLAG_C, n == 0xFFFF);
    if (n != 0xFFFF) {
      obj_set(s, n, OBJ_X, dp_get(s, 0x08));
      obj_set(s, n, OBJ_Y, dp_get(s, 0x0A));
      obj_set(s, n, OBJ_VX, dp_get(s, 0x0C));
      obj_set(s, n, OBJ_VY, 0);
      obj_set(s, n, OBJ_VY_FRAC, 0x7FFF);
      s->cpu.a = 0x7FFF;
    }
  } else s->cpu.a = a;
  s->cpu.x = dp_get(s, 0x59);                                /* (ldx $59: N/Z from it) */
  nat_nz16(s, s->cpu.x);
  nat_rts(s);
}

/* 0E:BA29: X = dp $59; its handler becomes 0E:D4AC */
void kaw_handler_d4ac(Snes *s) {
  uint16_t o = dp_get(s, 0x59);
  obj_set(s, o, OBJ_HANDLER, 0xD4AC);
  s->cpu.x = o;
  s->cpu.a = 0xD4AC;
  nat_nz16(s, 0xD4AC);
  nat_rts(s);
}

/* 0E:BA38: a unit held by a hook (its $26 = the hook): effects (0E:AFCD);
 * it hangs 1 right of and 1 above the hook, not moving; with bits 14-15 of
 * its $0E set (up / down) it lets go: the hook gets strength -30,
 * countdown 60, drawing $20, and the unit walks again (kind 1, handler
 * 0E:A1F0, back on the grid). */
void kaw_hooked(Snes *s) {
  uint16_t o = s->cpu.x;
  dp_set(s, DP_CUR_OBJ, o);
  call_x(s, 0xAFCD, o, 0);                                     /* its effects (keeps X) */
  uint16_t hook = obj_get(s, o, OBJ_KIND);
  if (obj_get(s, o, OBJ_MOVE) & 0xC000) {                      /* up / down: it lets go */
    let_go(s, hook);
    obj_set(s, o, OBJ_KIND, 1);
    obj_set(s, o, OBJ_MOVE, obj_get(s, o, OBJ_MOVE) & 0x3FFF);
    obj_set(s, o, OBJ_HANDLER, 0xA1F0);
    obj_set(s, o, OBJ_STATE, obj_get(s, o, OBJ_STATE) & ~STATE_OFF_GRID);
  } else hang_from(s, o, hook);                                /* BA73 */
  next_obj(s);
}

/* 0E:AA1F (jsr): the troop's next unit (dp $08 += 2, by 0E:D5AC, up to
 * $0C): A = 1 with $0A = it when it stands at ($45, $47), walking (handler
 * 0E:A1F0, no secondary handler); A = 1 too when there's none left; else
 * A = 0, and that unit loses its intents (bits of $0E, $10). X, Y kept. */
static bool cmp_ne(Snes *s, uint16_t a, uint16_t b) { nat_setp(s, FLAG_C, a >= b); return a != b; }
void kaw_troop_unit_at(Snes *s) {
  uint16_t x0 = s->cpu.x, y0 = s->cpu.y, res = 1;
  dp_set(s, 0x08, (uint16_t)(dp_get(s, 0x08) + 2));
  uint16_t i = dp_get(s, 0x08);
  if (cmp_ne(s, i, 0x000C)) {
    for (;;) {
      s->cpu.a = i;                                          /* AA2C (A, X, Y as the original's) */
      nat_nz16(s, (uint16_t)(i - 0x000C));
      nat_call_near(s, 0xD5AC);
      if (!(s->cpu.p & FLAG_N)) break;
      dp_set(s, 0x08, (uint16_t)(dp_get(s, 0x08) + 2));      /* AA54 */
      i = dp_get(s, 0x08);
      if (!cmp_ne(s, i, 0x000C)) goto out;
    }
    uint16_t u = s->cpu.a;
    if (cmp_ne(s, obj_get(s, u, OBJ_X), dp_get(s, 0x45)) || cmp_ne(s, obj_get(s, u, OBJ_Y), dp_get(s, 0x47))
        || cmp_ne(s, obj_get(s, u, OBJ_HANDLER), 0xA1F0) || cmp_ne(s, obj_get(s, u, OBJ_HANDLER2), 0x877D)) {
      obj_and(s, u, OBJ_MOVE, 0x3F7D);                       /* it loses its intents */
      obj_and(s, u, OBJ_TILE, 0xFFDF);
      res = 0;
    } else dp_set(s, 0x0A, u);
  }
out:
  s->cpu.x = x0; s->cpu.y = y0;                              /* (the carry from the last cmp) */
  s->cpu.a = res;
  nat_nz16(s, res);
  nat_rts(s);
}

/* 0E:BA9B (state handler, X = something carried by the unit in its $08):
 * one time in 256 (random byte = $65) the carrier gets strength -30,
 * health 60 and animation $20, and this one lets go (flags, $08 = 0,
 * handler 0E:A1F0); otherwise it follows the carrier (1 right, 1 up), with
 * bits 5 of $10 and 1 of $0E set. */
void kaw_carried(Snes *s) {
  uint16_t o = s->cpu.x;
  dp_set(s, DP_CUR_OBJ, o);
  call_x(s, CODE_RANDOM & 0xFFFF, o, 0);                       /* (keeps X) */
  uint16_t carrier = obj_get(s, o, OBJ_TARGET);
  if ((s->cpu.a & 0x00FF) == 0x65) {                           /* one time in 256: it lets go */
    let_go(s, carrier);
    obj_set(s, o, OBJ_MOVE, obj_get(s, o, OBJ_MOVE) & ~MOVE_STOPPED);
    obj_set(s, o, OBJ_TILE, obj_get(s, o, OBJ_TILE) & ~TILE_WAITING);
    obj_set(s, o, OBJ_TARGET, 0);
    obj_set(s, o, OBJ_HANDLER, 0xA1F0);
    obj_set(s, o, OBJ_STATE, obj_get(s, o, OBJ_STATE) & ~STATE_OFF_GRID);
  } else hang_from(s, o, carrier);
  next_obj(s);
}

/* 0E:B969 (state handler, X = a unit with a weapon): maybe a shot
 * (0E:B9BE); its timer ($1E) counts down; then (timer 10 again) a puff
 * (0E:B92A) in front of it (9 right, or 1 left with bit 14 of $22; 14
 * up) and a sound ($22). Then 0E:B309 (turning at edges). */
void kaw_gunner(Snes *s) {
  uint16_t o = s->cpu.x;
  nat_call_near(s, 0xB9BE);                                    /* maybe a shot (ends with X = dp $59) */
  o = s->cpu.x;
  uint16_t t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  obj_set(s, o, OBJ_COUNTER, t);
  if (t & 0x8000) {
    obj_set(s, o, OBJ_COUNTER, 0x000A);
    uint16_t x = obj_get(s, o, OBJ_X);
    dp_set(s, 0x08, (obj_get(s, o, OBJ_ATTR) & 0x4000) ? (uint16_t)(x - 1) : (uint16_t)(x + 9));
    dp_set(s, 0x0A, (uint16_t)(obj_get(s, o, OBJ_Y) - 0x000E));
    dp_set(s, 0x0C, 0);
    dp_set(s, 0x0E, 0);
    nat_call_near(s, 0xB92A);                                  /* a puff (reads only dp) */
    s->cpu.x = o;
    s->cpu.a = 0x0022;
    nat_call_near(s, 0xC005);                                  /* a sound (keeps X) */
  }
  s->cpu.x = o;                                                /* 0E:B309 reads only X */
  jump_to(s, 0x0EB309);
}

/* 0E:B286 (jsr, X = an object): a new object (0E:8FCF) 7 pixels below it:
 * animation $13EB / $20 / 2 / 5, kind 6, handler 0E:B2CF, no unit type,
 * timer 75. Keeps X. */
void kaw_drop(Snes *s) {
  uint16_t o = s->cpu.x;
  dp_set(s, 0x08, obj_get(s, o, OBJ_X));
  uint16_t y = nat_adc16(s, obj_get(s, o, OBJ_Y), 0x0007, false);
  dp_set(s, 0x0C, y);
  s->cpu.a = y;
  nat_call_near(s, 0x8FCF);
  uint16_t n = s->cpu.x;
  nat_setp(s, FLAG_C, n == 0xFFFF);
  if (n != 0xFFFF) {
    obj_set(s, n, OBJ_X, dp_get(s, 0x08));
    obj_set(s, n, OBJ_Y, dp_get(s, 0x0C));
    obj_set(s, n, OBJ_DRAW, 0x0020);
    obj_set(s, n, OBJ_KIND, 0x0006);
    obj_set(s, n, OBJ_HANDLER, 0xB2CF);
    obj_set(s, n, OBJ_PARTS, 0x13EB);
    obj_set(s, n, OBJ_ANIM_STEP, 0x0002);
    obj_set(s, n, OBJ_ANIM_PERIOD, 0x0005);
    obj_set(s, n, OBJ_ANIM_TIME, 0);
    obj_set(s, n, OBJ_UNIT, 0xFFFF);
    obj_set(s, n, OBJ_COUNTER, 0x004B);
    s->cpu.a = 0x004B;
  }
  s->cpu.x = o;                                              /* (plx: N/Z from it) */
  nat_nz16(s, o);
  nat_rts(s);
}

/* 0E:95F3 (jsr, X = an object): a burst (0E:8FCF) at its position, its
 * size from dp $08 / $0A into $0A / $0C: handler 0E:9638, timer 50, kind 0,
 * $12 = 1, animation $0E8B / $20 / 0 / 10. Keeps X. */
void kaw_burst_at(Snes *s) {
  uint16_t o = s->cpu.x;
  dp_set(s, 0x0C, obj_get(s, o, OBJ_X));
  uint16_t y = obj_get(s, o, OBJ_Y);
  dp_set(s, 0x0E, y);
  s->cpu.a = y;
  nat_nz16(s, y);
  nat_call_near(s, 0x8FCF);
  uint16_t n = s->cpu.x;
  nat_setp(s, FLAG_C, n == 0xFFFF);
  if (n != 0xFFFF) {
    obj_set(s, n, OBJ_GOAL_X, dp_get(s, 0x08));
    obj_set(s, n, OBJ_GOAL_Y, dp_get(s, 0x0A));
    obj_set(s, n, OBJ_X, dp_get(s, 0x0C));
    obj_set(s, n, OBJ_Y, dp_get(s, 0x0E));
    obj_set(s, n, OBJ_HANDLER, 0x9638);
    obj_set(s, n, OBJ_COUNTER, 0x0032);
    obj_set(s, n, OBJ_KIND, 0);
    obj_set(s, n, OBJ_STATE, 0x0001);
    obj_set(s, n, OBJ_PARTS, 0x0E8B);
    obj_set(s, n, OBJ_DRAW, 0x0020);
    obj_set(s, n, OBJ_ANIM_STEP, 0);
    obj_set(s, n, OBJ_ANIM_TIME, 0x000A);
    s->cpu.a = 0x000A;
  }
  s->cpu.x = o;                                              /* (plx: N/Z from it) */
  nat_nz16(s, o);
  nat_rts(s);
}

/* 0E:85D1 (state handler, X = a unit finishing an action): turning flag
 * set, it moves (0E:AFCD); once its animation has ended it walks again
 * (handler 0E:A1F0, timer from its type's record via 7E:F340 and table
 * 04:9EB4), flags reset, and with bit 8 of $12 it stops turning and
 * 0D:F65A. */
void kaw_action_done(Snes *s) {
  uint16_t o = s->cpu.x;
  obj_set(s, o, OBJ_MOVE, obj_get(s, o, OBJ_MOVE) | MOVE_STOPPED);
  call_x(s, 0xAFCD, o, 0);                                     /* it moves (keeps X) */
  if (obj_get(s, o, OBJ_PARTS)) { next_obj(s); return; }
  obj_set(s, o, OBJ_HANDLER, 0xA1F0);
  uint16_t type = obj_get(s, o, OBJ_UNIT) & 0xFF;
  uint16_t rec = nat_r16(s, 0x7EF340u + type);                 /* its type's record */
  obj_set(s, o, OBJ_HANDLER2, nat_r16(s, (0x049EB4u + rec) & 0xFFFFFF));   /* its timer */
  obj_set(s, o, OBJ_MOVE, (obj_get(s, o, OBJ_MOVE) & 0xC7FF) | MOVE_STOPPED);
  dp_set(s, DP_CUR_OBJ, o);
  if (rec == 0x0844)                /* 8615 (never seen in play): bit 7 of $0E cleared, but X */
    obj_set(s, type, OBJ_MOVE, obj_get(s, type, OBJ_MOVE) & 0xFF7F);   /* is the type there */
  obj_set(s, o, OBJ_TILE, obj_get(s, o, OBJ_TILE) | TILE_WAITING);
  if (obj_get(s, o, OBJ_STATE) & 0x0100) {
    obj_set(s, o, OBJ_MOVE, obj_get(s, o, OBJ_MOVE) & ~MOVE_STOPPED);
    obj_set(s, o, OBJ_TILE, obj_get(s, o, OBJ_TILE) & ~TILE_WAITING);
    s->cpu.x = o;
    nat_call_long(s, 0x0DF65A);
  }
  next_obj(s);
}

/* 0E:DB82 (jsr, X = an object): on even frames of its $1E, a puff (object
 * $0404) 12 pixels below it, up to 32 pixels either side at random, still,
 * handler 0E:DBCB. Ends with X = dp $59. */
void kaw_puff_below(Snes *s) {
  uint16_t o = s->cpu.x;
  if (!(obj_get(s, o, OBJ_COUNTER) & 0x0001)) {
    dp_set(s, 0x08, obj_get(s, o, OBJ_X));
    uint16_t y = nat_adc16(s, obj_get(s, o, OBJ_Y), 0x000C, false);
    dp_set(s, 0x0A, y);
    s->cpu.a = y;
    nat_call_near(s, CODE_RANDOM & 0xFFFF);
    uint16_t dx = nat_adc16(s, s->cpu.a & 0x003F, (uint16_t)~0x0020, true);   /* sec ; sbc #$20 */
    dp_set(s, 0x08, nat_adc16(s, dx, dp_get(s, 0x08), false));
    dp_set(s, 0x0C, 0);
    dp_set(s, 0x0E, 0);
    s->cpu.a = dp_get(s, 0x08);
    s->cpu.x = 0x0404;
    nat_nz16(s, 0x0404);
    nat_call_near(s, 0xBD56);
    uint16_t n = s->cpu.x;
    nat_setp(s, FLAG_C, n == 0xFFFF);
    if (n != 0xFFFF) {
      obj_set(s, n, OBJ_X, dp_get(s, 0x08));
      obj_set(s, n, OBJ_Y, dp_get(s, 0x0A));
      obj_set(s, n, OBJ_VX, dp_get(s, 0x0C));
      obj_set(s, n, OBJ_VY, dp_get(s, 0x0E));
      obj_set(s, n, OBJ_HANDLER, 0xDBCB);
      s->cpu.a = 0xDBCB;
    }
  } else s->cpu.a = 0x0001;
  s->cpu.x = dp_get(s, 0x59);                                /* (ldx $59: N/Z from it) */
  nat_nz16(s, s->cpu.x);
  nat_rts(s);
}

/* ---- a unit's temporary effects ---- */

/* the unit's type's word in a table (phx ; lda $20,x ; and #$ff ; tax ;
 * lda table,x ; plx) */
/* 0E:9BF6 (X = a unit): its palette bits (9-11 of $22) back to its type's
 * (7E:F340, then 04:9EBA; dp $0E = them). Returns the new $22 (the native
 * leaves it in A, N / Z from it, X and Y kept: some callers can't be traced) */
static uint16_t type_palette(Snes *s, uint16_t o) {
  dp_set(s, 0x0E, long_get(s, 0x049EBA, type_word(s, o, 0x7EF340)) & ATTR_PALETTE);
  uint16_t a = (uint16_t)((obj_get(s, o, OBJ_ATTR) & ~ATTR_PALETTE) | dp_get(s, 0x0E));
  obj_set(s, o, OBJ_ATTR, a);
  return a;
}
void kaw_type_palette(Snes *s) {
  uint16_t a = type_palette(s, s->cpu.x);
  s->cpu.a = a;
  nat_nz16(s, a);
  nat_rts(s);
}

/* 0E:AFCD (jsr, X = a unit, each frame): its effects (bits 1-5 of $12).
 * Bit 2 (0E:9B87): a countdown in $3C (bits 1 up, bit 0 set while it
 * runs) flips its palette (bits 9-10 of $22) each step, its health raised
 * to half its type's (7E:F2F0) when below; when it ends, bit 2 goes and the
 * palette is the type's again. Bit 1 (0E:9BB9): the same, its strength
 * ($3A) is twice its type's + 1 meanwhile (7E:F318), and the type's when it
 * ends. Plain C: the callers read X only (kept), not A or the flags
 * (SNES_NATIVE_A_DEAD | SNES_NATIVE_FLAGS_DEAD). */
static void effect_step(Snes *s, uint16_t o, bool health) {
  uint16_t t = (uint16_t)((obj_get(s, o, OBJ_LAYER) >> 1) - 1);
  if (!(t & 0x8000)) {                                       /* still running */
    obj_set(s, o, OBJ_LAYER, (uint16_t)(t << 1 | 1));
    obj_set(s, o, OBJ_ATTR, obj_get(s, o, OBJ_ATTR) ^ 0x0600);
    if (health) {
      uint16_t half = type_word(s, o, 0x7EF2F0) >> 1;
      if (half >= obj_get(s, o, OBJ_HEALTH)) obj_set(s, o, OBJ_HEALTH, half);
    } else {
      obj_set(s, o, OBJ_STRENGTH, (uint16_t)((type_word(s, o, 0x7EF318) + 1) << 1));
    }
    return;
  }
  obj_and(s, o, OBJ_STATE, health ? 0xFFFB : 0xFFFD);       /* it ends */
  if (!health) obj_set(s, o, OBJ_STRENGTH, type_word(s, o, 0x7EF318));
  type_palette(s, o);
}
void kaw_effects(Snes *s) {
  uint16_t o = s->cpu.x, st = obj_get(s, o, OBJ_STATE);
  if (st & 0x0004) effect_step(s, o, true);                  /* (jmp $9b87) */
  else if (st & 0x0002) effect_step(s, o, false);            /* (jmp $9bb9) */
  nat_rts(s);
}
void kaw_effect_health(Snes *s) { effect_step(s, s->cpu.x, true); nat_rts(s); }
void kaw_effect_strength(Snes *s) { effect_step(s, s->cpu.x, false); nat_rts(s); }

/* 0E:AFE7 (X = a unit): bit 8 of $12 cleared, then set again unless it's
 * turning (bit 1 of $0E) */
void kaw_turn_flag(Snes *s) {
  uint16_t o = s->cpu.x;
  obj_and(s, o, OBJ_STATE, 0xFEFF);
  uint16_t a = obj_get(s, o, OBJ_MOVE) & 0x0002;
  if (!a) { obj_or(s, o, OBJ_STATE, 0x0100); a = obj_get(s, o, OBJ_STATE); }
  s->cpu.a = a;                                              /* (A and N/Z as the original leaves them) */
  nat_nz16(s, a);
  nat_rts(s);
}

/* 0E:A136 (jsr, from 0E:9E00): the unit at dp $59 starts dying: its type's
 * palette (0E:9BF6), the sound in dp $0A, bit 14 of $12 and bit 11 of $0E
 * set, its type's death animation (7E:F2A0, then $20 / $280), handler from
 * dp $08; unless bit 0 of $12, 0E:86BD with Y = DB $0114. */
void kaw_start_dying(Snes *s) {
  uint16_t o = dp_get(s, 0x59);
  s->cpu.x = o;
  nat_nz16(s, o);
  nat_call_near(s, 0x9BF6);                                  /* its palette (keeps X, Y) */
  s->cpu.a = dp_get(s, 0x0A);
  nat_nz16(s, s->cpu.a);
  nat_call_near(s, 0xC005);                                  /* the sound (keeps X, Y, P) */
  obj_or(s, o, OBJ_STATE, 0x4000);
  obj_set(s, o, OBJ_PARTS, long_get(s, 0x7EF2A0, obj_get(s, o, OBJ_UNIT) & 0x00FF));
  obj_set(s, o, OBJ_DRAW, 0);
  obj_or(s, o, OBJ_MOVE, 0x0800);
  obj_set(s, o, OBJ_HANDLER, dp_get(s, 0x08));
  obj_set(s, o, OBJ_ANIM_STEP, 0x0020);
  obj_set(s, o, OBJ_ANIM_PERIOD, 0x0280);
  obj_set(s, o, OBJ_ANIM_TIME, 0);
  uint16_t off = obj_get(s, o, OBJ_STATE) & 0x0001;
  s->cpu.a = off;                                            /* (A, X, Y and N/Z as the original */
  if (off) { nat_nz16(s, off); nat_rts(s); return; }        /* leaves them) */
  dp_set(s, 0x59, o);
  s->cpu.y = db_get(s, 0x0114);
  nat_nz16(s, s->cpu.y);
  nat_call_near(s, 0x86BD);
  nat_rts(s);
}

/* 0B:ECEE (jsl, from 0E:C93A, A = how far to push, X = the object): no push
 * when one of the three map tiles that way (0E:E20F's address in Y: the
 * row and the two above when pushing left, the three after it when
 * pushing right) is solid: attribute bits 0-2 or 13 (7E:E100; 0B:ED30
 * tests each). Returns A = the push (dp $08); X kept, Y and the carry as
 * the original leaves them (0B:ED30's asl clears it). */
void kaw_push_limit(Snes *s) {
  uint16_t by = s->cpu.a;
  dp_set(s, 0x08, by);
  dp_set(s, 0x0A, s->cpu.x);
  dp_set(s, 0x0C, s->cpu.y);
  if (by) {
    nat_nz16(s, by);
    nat_call_long(s, 0x0EE20F);                                /* Y = the map address (keeps X) */
    uint32_t db = (uint32_t)s->cpu.db << 16;
    for (int i = 0; i < 3; i++) {
      uint16_t tile;
      if (by & 0x8000) {
        if (i) s->cpu.y -= 2;
        tile = nat_r16(s, (db + s->cpu.y) & 0xFFFFFF);
      } else tile = nat_r16(s, (db + 2 + 2 * i + s->cpu.y) & 0xFFFFFF);
      if (nat_r16(s, (db + 0xE100 + ((tile & 0x03FF) << 1)) & 0xFFFFFF) & 0x2007) dp_set(s, 0x08, 0);
      nat_setp(s, FLAG_C, false);
    }
  }
  s->cpu.a = dp_get(s, 0x08);
  nat_nz16(s, s->cpu.a);
  nat_rtl(s);
}

/* 0E:D0EB (state handler, X = an object starting): its kind ($26) from
 * 0D:F5C4; its settings in $0A unpacked: bits 0-4 the speed ($14), bit 5
 * which handler (0E:D124, or 0E:D1F7 with it), bits 6-15 into $0A; no
 * animation, $12 = 1. Next object. */
void kaw_mover_start(Snes *s) {
  uint16_t o = s->cpu.x;
  nat_call_long(s, 0x0DF5C4);                                  /* (X = the object; keeps X) */
  obj_set(s, o, OBJ_KIND, s->cpu.a);
  uint16_t set = obj_get(s, o, OBJ_GOAL_X);
  obj_set(s, o, OBJ_VX, set & 0x001F);
  obj_set(s, o, OBJ_HANDLER, (set & 0x0020) ? 0xD1F7 : 0xD124);
  obj_set(s, o, OBJ_GOAL_X, (set >> 6) & 0x03FF);
  obj_set(s, o, OBJ_ANIM_STEP, 0);
  obj_set(s, o, OBJ_ANIM_PERIOD, 0);
  obj_set(s, o, OBJ_STATE, 1);
  next_obj(s);
}

/* 0E:C8C7 (state handler, X = the special object after meeting, now the
 * leader): it walks left ($14:$16 = -1:$6E2B, no y speed; 0E:8D29 moves
 * it) until it reaches its stopping point ($0A); then handler 0E:C8FE,
 * timer 90, bit 5 of $10. Next object. */
void kaw_special_walk(Snes *s) {
  uint16_t o = s->cpu.x;
  dp_set(s, DP_LEADER, o);
  obj_set(s, o, OBJ_MOVE, obj_get(s, o, OBJ_MOVE) | 0x0800);
  obj_set(s, o, OBJ_VX_FRAC, 0x6E2B);
  obj_set(s, o, OBJ_VX, 0xFFFF);
  obj_set(s, o, OBJ_VY_FRAC, 0);
  obj_set(s, o, OBJ_VY, 0);
  call_x(s, 0x8D29, o, 0);                                     /* it moves (keeps X) */
  if (obj_get(s, o, OBJ_X) == obj_get(s, o, OBJ_GOAL_X)) {
    obj_set(s, o, OBJ_TILE, obj_get(s, o, OBJ_TILE) | 0x0020);
    obj_set(s, o, OBJ_HANDLER, 0xC8FE);
    obj_set(s, o, OBJ_COUNTER, 90);
  }
  next_obj(s);
}

/* 0E:C8FE: it waits ($1E, with its effects, 0E:AFCD); then the level's
 * outcome (7F:6465) is its kind ($26). Next object. */
void kaw_special_done(Snes *s) {
  uint16_t o = s->cpu.x;
  dp_set(s, DP_LEADER, o);
  call_x(s, 0xAFCD, o, 0);                                     /* its effects (keeps X) */
  uint16_t t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  obj_set(s, o, OBJ_COUNTER, t);
  if (t & 0x8000) {
    s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* (rep #$30) */
    nat_w16(s, 0x7F6465, obj_get(s, o, OBJ_KIND));
  }
  next_obj(s);
}

/* 0E:B257 (state handler): its timer ($1E) counts down; then it wanders
 * (handler 0E:AFFD, animation $12FA / $30 / 1 / 20, timer 100, collision
 * type 3). Next object. */
void kaw_settle(Snes *s) {
  uint16_t o = s->cpu.x;
  uint16_t t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  obj_set(s, o, OBJ_COUNTER, t);
  if (t & 0x8000) {
    obj_set(s, o, OBJ_HANDLER, 0xAFFD);
    obj_set(s, o, OBJ_PARTS, 0x12FA);
    obj_set(s, o, OBJ_DRAW, 0x0030);
    obj_set(s, o, OBJ_ANIM_STEP, 1);
    obj_set(s, o, OBJ_ANIM_PERIOD, 20);
    obj_set(s, o, OBJ_ANIM_TIME, 0);
    obj_set(s, o, OBJ_COUNTER, 100);
    obj_set(s, o, OBJ_COLLIDE, 3);
  }
  next_obj(s);
}

/* 0E:D4AC (state handler): unless 0E:A061 (offsets -10, -11 in dp $0C /
 * $0E) says no (-1), 16 pieces (0E:C857), a sound ($9E), and handler
 * 0E:9E04 with animation 0 / 1 / 15. Next object. */
void kaw_break_up(Snes *s) {
  uint16_t o = s->cpu.x;
  dp_set(s, 0x0C, (uint16_t)-10);
  dp_set(s, 0x0E, (uint16_t)-11);
  call_x(s, 0xA061, o, 0);                                     /* A = -1: no free object (keeps X) */
  if (s->cpu.a != 0xFFFF) {
    call_x(s, 0xC857, o, 15);                                  /* the pieces */
    call_x(s, 0xC005, o, 0x009E);                              /* the sound */
    obj_set(s, o, OBJ_DRAW, 0);
    obj_set(s, o, OBJ_HANDLER, 0x9E04);
    obj_set(s, o, OBJ_ANIM_STEP, 1);
    obj_set(s, o, OBJ_ANIM_PERIOD, 15);
    obj_set(s, o, OBJ_ANIM_TIME, 0);
  }
  next_obj(s);
}

/* 0E:85A8 (jsr, X = a unit): its type's hit animation (7E:F2C8) / 2 / 25,
 * bit 11 of $0E, handler 0E:85D1 */
void kaw_hit_anim(Snes *s) {
  uint16_t o = s->cpu.x;
  obj_set(s, o, OBJ_PARTS, long_get(s, 0x7EF2C8, obj_get(s, o, OBJ_UNIT) & 0x00FF));
  obj_set(s, o, OBJ_DRAW, 0);
  obj_set(s, o, OBJ_ANIM_STEP, 2);
  obj_set(s, o, OBJ_ANIM_PERIOD, 0x19);
  obj_set(s, o, OBJ_ANIM_TIME, 0);
  obj_or(s, o, OBJ_MOVE, 0x0800);
  obj_set(s, o, OBJ_HANDLER, 0x85D1);
  s->cpu.a = 0x85D1;                                         /* (A and N/Z as the original leaves them) */
  nat_nz16(s, 0x85D1);
  nat_rts(s);
}

/* 0E:9FD8 (an action, X = a unit): it dies: handler 0E:A013, bit 11 of
 * $0E, timer 120, its type's death animation (7E:F2A0) / $20 / $20 /
 * $280 */
void kaw_die_anim(Snes *s) {
  uint16_t o = s->cpu.x;
  obj_set(s, o, OBJ_HANDLER, 0xA013);
  obj_or(s, o, OBJ_MOVE, 0x0800);
  obj_set(s, o, OBJ_COUNTER, 0x0078);
  obj_set(s, o, OBJ_PARTS, long_get(s, 0x7EF2A0, obj_get(s, o, OBJ_UNIT) & 0x00FF));
  obj_set(s, o, OBJ_DRAW, 0x0020);
  obj_set(s, o, OBJ_ANIM_STEP, 0x0020);
  obj_set(s, o, OBJ_ANIM_PERIOD, 0x0280);
  obj_set(s, o, OBJ_ANIM_TIME, 0);
  s->cpu.a = 0x0280;                                         /* (A and N/Z as the original leaves them) */
  nat_nz16(s, 0x0280);
  nat_rts(s);
}

/* 0E:A061 (jsr, X = an object): an object $12F8 at its position + dp $0C /
 * $0E; A = 0, or -1 when there was no free object. Keeps X. */
void kaw_spawn_offset(Snes *s) {
  uint16_t o = s->cpu.x;
  dp_set(s, 0x08, nat_adc16(s, obj_get(s, o, OBJ_X), dp_get(s, 0x0C), false));
  uint16_t y = nat_adc16(s, obj_get(s, o, OBJ_Y), dp_get(s, 0x0E), false);
  dp_set(s, 0x0A, y);
  s->cpu.a = y;
  s->cpu.x = 0x12F8;
  nat_nz16(s, 0x12F8);
  nat_call_near(s, 0xBD56);
  uint16_t n = s->cpu.x;
  s->cpu.x = o;
  if (n == 0xFFFF) {                                         /* none free: A = -1, N/Z from X (plx) */
    nat_setp(s, FLAG_C, true);
    s->cpu.a = 0xFFFF;
    nat_nz16(s, o);
  } else {
    obj_set(s, n, OBJ_X, dp_get(s, 0x08));
    obj_set(s, n, OBJ_Y, dp_get(s, 0x0A));
    nat_setp(s, FLAG_C, false);
    s->cpu.a = 0;
    nat_nz16(s, 0);
  }
  nat_rts(s);
}

/* 0E:D2BB (state handler): counts $0C down; when it goes negative, the
 * animation $2409 (frames 1, every 5, frame 0), $32 = 0, and handler
 * 0E:D2E0. Next object. */
void kaw_count_to_d2e0(Snes *s) {
  uint16_t o = s->cpu.x;
  uint16_t t = (uint16_t)(obj_get(s, o, OBJ_GOAL_Y) - 1);
  obj_set(s, o, OBJ_GOAL_Y, t);
  if (t & 0x8000) {
    obj_set(s, o, OBJ_PARTS, 0x2409);
    obj_set(s, o, OBJ_ANIM_STEP, 1);
    obj_set(s, o, OBJ_ANIM_PERIOD, 5);
    obj_set(s, o, OBJ_ANIM_TIME, 0);
    obj_set(s, o, OBJ_DRAW, 0);
    obj_set(s, o, OBJ_HANDLER, 0xD2E0);
  }
  next_obj(s);
}

/* 0E:D2E0 (state handler): once the animation is over ($2E = 0), handler
 * 0E:A1F0, $38 = 20, $12 = 1, and VX = -$B716 (-0.7, fixed point $14:$16)
 * facing left, +$B716 facing right (bit 14 of $22; never seen in play).
 * Next object. */
void kaw_anim_to_a1f0(Snes *s) {
  uint16_t o = s->cpu.x;
  if (obj_get(s, o, OBJ_PARTS) == 0) {
    obj_set(s, o, OBJ_HANDLER, 0xA1F0);
    obj_set(s, o, OBJ_COLLIDE, 0x0014);
    obj_set(s, o, OBJ_STATE, 1);
    uint32_t vx = (obj_get(s, o, OBJ_ATTR) & 0x4000) ? 0x000048EAu : 0xFFFFB716u;
    obj_set(s, o, OBJ_VX_FRAC, (uint16_t)vx);
    obj_set(s, o, OBJ_VX, (uint16_t)(vx >> 16));
  }
  next_obj(s);
}

/* 0E:D345 (state handler): waits for the animation ($2E = 0), then
 * handler 0E:A1F0 with $38 = $14. Next object. */
void kaw_anim_to_a1f0_short(Snes *s) {
  uint16_t o = s->cpu.x;
  if (obj_get(s, o, OBJ_PARTS) == 0) {
    obj_set(s, o, OBJ_HANDLER, 0xA1F0);
    obj_set(s, o, OBJ_COLLIDE, 0x0014);
  }
  next_obj(s);
}

/* 0E:E38A (state handler): counts $1E down; when it goes negative, a free
 * unit ($08 = 0) becomes the followed one ($FC), and it's handler 0E:A1F0
 * with $38 = 1, no animation. Next object. */
void kaw_count_to_a1f0(Snes *s) {
  uint16_t o = s->cpu.x;
  uint16_t t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  obj_set(s, o, OBJ_COUNTER, t);
  if (t & 0x8000) {
    if (obj_get(s, o, OBJ_TARGET) == 0) dp_set(s, DP_LEADER, o);
    obj_set(s, o, OBJ_COLLIDE, 1);
    obj_set(s, o, OBJ_HANDLER, 0xA1F0);
    obj_set(s, o, OBJ_PARTS, 0);
    obj_set(s, o, OBJ_DRAW, 0);
  }
  next_obj(s);
}

/* 0E:93F4 (state handler, level 21): $26 = 5, $3A = 0, and the object's
 * speeds ($14, $18) copied from the object in 7E:0771. Next object. */
void kaw_copy_speed_0771(Snes *s) {
  uint16_t o = s->cpu.x;
  obj_set(s, o, OBJ_KIND, 5);
  obj_set(s, o, OBJ_STRENGTH, 0);
  uint16_t from = wram_get(s, 0x0771);
  uint16_t vx = obj_get(s, from, OBJ_VX), vy = obj_get(s, from, OBJ_VY);
  dp_set(s, 0x08, vx);                                         /* (the original goes through dp $08 / $0A) */
  dp_set(s, 0x0A, vy);
  obj_set(s, o, OBJ_VX, vx);
  obj_set(s, o, OBJ_VY, vy);
  next_obj(s);
}

/* 0E:BBDD (state handler, level 26): a sound ($9C, 0E:C005), a burst
 * (0E:95F3) at 31, 31, three pieces (0E:8EDF), then handler 0E:8CBA. Next
 * object. */
void kaw_burst_to_8cba(Snes *s) {
  uint16_t o = s->cpu.x;
  call_x(s, 0xC005, o, 0x009C);                                /* the sound */
  dp_set(s, 0x08, 0x001F); dp_set(s, 0x0A, 0x001F);
  call_x(s, 0x95F3, o, 0);
  for (int i = 0; i < 3; i++) call_x(s, 0x8EDF, o, 0);
  obj_set(s, o, OBJ_HANDLER, 0x8CBA);
  next_obj(s);
}

/* ---- batch 5: small handlers and unit-type starts ---- */

/* an animation from 0: parts, drawing flags, step and period; handler */
static void anim_start(Snes *s, uint16_t parts, uint16_t draw, uint16_t handler, uint16_t step, uint16_t period) {
  uint16_t o = s->cpu.x;
  obj_set(s, o, OBJ_PARTS, parts);
  obj_set(s, o, OBJ_DRAW, draw);
  obj_set(s, o, OBJ_HANDLER, handler);
  obj_set(s, o, OBJ_ANIM_STEP, step);
  obj_set(s, o, OBJ_ANIM_PERIOD, period);
  obj_set(s, o, OBJ_ANIM_TIME, 0);
  s->cpu.a = period;                                           /* (A and N/Z as the original leaves them) */
  nat_nz16(s, period);
}

/* 0E:D32C / 0E:D41C (jsr, unit-type starts): knocked-over animations
 * ($23C2 step $20 period $C0; $2A4C step 3 period 10), handler 0E:9E04 */
void kaw_start_23c2(Snes *s) { anim_start(s, 0x23C2, 0, 0x9E04, 0x0020, 0x00C0); nat_rts(s); }
void kaw_start_2a4c(Snes *s) { anim_start(s, 0x2A4C, 0, 0x9E04, 0x0003, 0x000A); nat_rts(s); }

/* 0E:B2F0 (state handler): counts $1E down; past 0, animation $0E8B
 * (drawing $20) and handler 0E:B199. Next object. */
void kaw_count_to_b199(Snes *s) {
  uint16_t o = s->cpu.x;
  uint16_t t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  obj_set(s, o, OBJ_COUNTER, t);
  if (t & 0x8000) {
    obj_set(s, o, OBJ_PARTS, 0x0E8B);
    obj_set(s, o, OBJ_DRAW, 0x0020);
    obj_set(s, o, OBJ_HANDLER, 0xB199);
  }
  next_obj(s);
}

/* 0E:B2CF (state handler): counts $1E down; when it goes negative,
 * handler 0E:B2E0, its animation from the start. Next object. */
void kaw_count_to_b2e0(Snes *s) {
  uint16_t o = s->cpu.x;
  uint16_t t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  obj_set(s, o, OBJ_COUNTER, t);
  if (t & 0x8000) {
    obj_set(s, o, OBJ_HANDLER, 0xB2E0);
    obj_set(s, o, OBJ_DRAW, 0);
  }
  next_obj(s);
}

/* 0E:B2E0, 0E:9E04, 0E:DBCB (state handlers): when its animation ends ($2E = 0), the object
 * is freed (0E:8FF9, Y = DB $0114). Next object. */
void kaw_anim_then_free(Snes *s) {
  uint16_t o = s->cpu.x;
  if (obj_get(s, o, OBJ_PARTS) == 0) {
    s->cpu.y = nat_r16(s, ((uint32_t)s->cpu.db << 16) + 0x0114);
    call_x(s, 0x8FF9, o, 0);
  }
  next_obj(s);
}

/* 0E:A17E (state handler, from 0E:A128): the object blinks (OBJ_ATTR bit
 * 10 flipped each frame) and is freed (0E:8FF9, Y = DB $0114) when its
 * animation ends. Next object. */
void kaw_blink_then_free(Snes *s) {
  uint16_t o = s->cpu.x;
  obj_set(s, o, OBJ_ATTR, obj_get(s, o, OBJ_ATTR) ^ 0x0400);
  kaw_anim_then_free(s);
}
/* 0E:A128 (a death routine in 7F:6709, from 0E:9D32): start dying
 * (0E:A136) with handler 0E:A17E and sound 8 */
void kaw_die_blinking(Snes *s) {
  Cpu *c = &s->cpu;
  dp_set(s, 0x08, 0xA17E);
  c->a = 0x0008; nat_nz16(s, c->a);
  dp_set(s, 0x0A, c->a);
  nat_call_near(s, 0xA136);
  nat_rts(s);
}

/* 0E:A054, 0E:CA7D (state handlers): the same, with Y as it is. Next
 * object. */
void kaw_anim_then_free_y(Snes *s) {
  uint16_t o = s->cpu.x;
  if (obj_get(s, o, OBJ_PARTS) == 0) call_x(s, 0x8FF9, o, 0);
  next_obj(s);
}

/* 0E:EBA9, EBBA, EBCB, EBDC (state handlers, menu buttons): 7F:6601 = the
 * next menu ($4E, $148, $380, $2CC) and 7F:6603 = $E8A4 (as 0E:806A sets
 * them for a level's end). Next object. */
static void set_menu(Snes *s, uint16_t menu) {
  nat_w16(s, 0x7F6601, menu);
  nat_w16(s, 0x7F6603, 0xE8A4);
  next_obj(s);
}
void kaw_set_6601_2cc(Snes *s) { set_menu(s, 0x02CC); }
void kaw_set_menu_4e(Snes *s) { set_menu(s, 0x004E); }
void kaw_set_menu_148(Snes *s) { set_menu(s, 0x0148); }
void kaw_set_menu_380(Snes *s) { set_menu(s, 0x0380); }

/* 0E:EC23 (menu button): back to the main menu (7F:6601 = 0, 6603 = $E8A4),
 * sound command 4 to the sound CPU ($2140). Next object. */
void kaw_menu_back(Snes *s) {
  nat_w16(s, 0x7F6601, 0);
  nat_w16(s, 0x7F6603, 0xE8A4);
  nat_w8(s, 0x002140, 0x04);
  next_obj(s);
}

/* 0E:EB93 (password screen button, X = it): flips its character's bit
 * (7F:641B + its $38). Next object. */
void kaw_password_flip(Snes *s) {
  uint32_t at = (0x7F641Bu + obj_get(s, s->cpu.x, OBJ_COLLIDE)) & 0xFFFFFF;
  nat_w8(s, at, (uint8_t)(nat_r8(s, at) ^ 0x01));
  next_obj(s);
}

/* 0E:EBED / EC08 (menu $148's buttons, X = it): its digit (7F:FF35 +
 * ($38 - 1) * 2) down to 1 / up to 6, then shown again (0E:ED74). Next
 * object. */
static void option_step(Snes *s, uint16_t limit, int d) {
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                     /* (rep #$30) */
  uint32_t at = (0x7FFF35u + (uint16_t)((obj_get(s, s->cpu.x, OBJ_COLLIDE) - 1) << 1)) & 0xFFFFFF;
  uint16_t v = nat_r16(s, at);
  if (v != limit) {
    nat_w16(s, at, (uint16_t)(v + d));
    nat_call_near(s, 0xED74);                                  /* shown again (reads no register) */
  }
  next_obj(s);
}void kaw_option_down(Snes *s) { option_step(s, 0x0001, -1); }
void kaw_option_up(Snes *s) { option_step(s, 0x0006, 1); }

/* 0E:ECF7 (password screen's OK): the 16 bits (7F:641B..) as '0' / '1'
 * looked up in the passwords at 0B:8000 (17 bytes each: the level, then 16
 * characters; a level 0 ends them); found: that level ($FE, 01:FE97) and
 * menu $356, else menu $366 and level $18 (the first). 7F:6603 = $E8A4.
 * Next object. */
void kaw_password_check(Snes *s) {
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                     /* (rep #$30) */
  for (uint16_t at = 0;; at = (uint16_t)(at + 17)) {           /* ECFB: dp $08 = the entry */
    dp_set(s, 0x08, at);
    uint16_t level = nat_r16(s, 0x0B8000u + at) & 0x00FF;
    if (!level) {                                              /* ED5A: none: the first level */
      nat_w16(s, 0x7F6601, 0x0366);
      dp_set(s, DP_LEVEL, 0x0018);
      s->cpu.a = 0x0018;
      nat_exec_hooks(s, 0x0EED66);                             /* (kaw-headless -l warps the level here) */
      nat_call_long(s, 0x01FE97);
      nat_w16(s, 0x7F6603, 0xE8A4);
      next_obj(s);
      return;
    }
    dp_set(s, 0x0A, level);
    bool same = true;
    for (uint16_t i = 0, x = at; i < 16; i++) {                /* ED0F: its 16 characters */
      x = (uint16_t)(x + 1);
      uint16_t ch = nat_r16(s, 0x0B8000u + x) & 0x00FF;
      dp_set(s, DP_CUR_OBJ, x);                                /* (the original keeps X in dp $59) */
      dp_set(s, 0x0C, ch);
      if (((nat_r16(s, 0x7F641Bu + i) + 0x30) & 0x00FF) != ch) { same = false; break; }
    }
    if (same) break;
  }
  dp_set(s, DP_LEVEL, dp_get(s, 0x0A));                        /* ED41: found */
  nat_call_long(s, 0x01FE97);
  nat_w16(s, 0x7F6601, 0x0356);
  nat_w16(s, 0x7F6603, 0xE8A4);
  next_obj(s);
}

/* 0E:C39B, 0E:8ACE (jsr, X = an object): the camera in mode 3 (7F:646F)
 * on this object (7F:6475) goes to mode 4 for $3C frames (7F:6471) */
void kaw_camera_mode3_done(Snes *s) {
  uint16_t m = nat_r16(s, 0x7F646F), o = s->cpu.x;
  s->cpu.a = m;                                                /* (A, X and the flags as the */
  nat_nz16(s, (uint16_t)(m - 3));                              /* original leaves them) */
  nat_setp(s, FLAG_C, m >= 3);
  if (m == 3) {
    uint16_t on = nat_r16(s, 0x7F6475);
    dp_set(s, 0x08, on);
    s->cpu.a = on;
    nat_nz16(s, (uint16_t)(o - on));
    nat_setp(s, FLAG_C, o >= on);
    if (o == on) {
      nat_w16(s, 0x7F646F, 0x0004);
      nat_w16(s, 0x7F6471, 0x003C);
      s->cpu.a = 0x003C;
      nat_nz16(s, 0x003C);
    }
  }
  nat_rts(s);
}
/* 0E:9425 (state handler): near the special object (0E:94B1; never seen
 * in play), that one (dp $E4) gets handler 0E:C8FE, $26 = 2, $38 = 0, $1E
 * = $1E and flags, and this one animation $1BE7, $32 = $20, $1C = 0E:877D.
 * Next object. */
void kaw_wait_near_special(Snes *s) {
  call_x(s, 0x94B1, s->cpu.x, 0);                              /* A = 1: near it; dp $59 = this one */
  if (s->cpu.a) {                                              /* 942D (never seen in play) */
    uint16_t sp = dp_get(s, DP_SPECIAL_OBJ);
    obj_set(s, sp, OBJ_HANDLER, 0xC8FE);
    obj_set(s, sp, OBJ_KIND, 2);
    obj_set(s, sp, OBJ_COLLIDE, 0);
    obj_set(s, sp, OBJ_COUNTER, 0x001E);
    obj_set(s, sp, OBJ_STATE, obj_get(s, sp, OBJ_STATE) | STATE_OFF_GRID);
    obj_set(s, sp, OBJ_TILE, obj_get(s, sp, OBJ_TILE) | TILE_WAITING);
    obj_set(s, sp, OBJ_MOVE, obj_get(s, sp, OBJ_MOVE) | 0x0802);
    uint16_t o = dp_get(s, DP_CUR_OBJ);
    obj_set(s, o, OBJ_PARTS, 0x1BE7);
    obj_set(s, o, OBJ_DRAW, 0x0020);
    obj_set(s, o, OBJ_HANDLER2, 0x877D);
  }
  next_obj(s);
}

/* 0E:C66D (state handler): while its $1E is 0, next object. Otherwise
 * (never seen in play): when no sound is waiting (7F:65FF) and its $12 is
 * 0, $12 = 1 and the next sound of the list 0B:D9E0 (index 7F:65FD, back
 * to the start at a 0) is played (0E:C005), 7F:65FF = $0F; then $2A and
 * $1E count down, and at 0: animation $1BDB, $32 = $30, $12 = 0. */
void kaw_wait_1e(Snes *s) {
  uint16_t o = s->cpu.x;
  if (obj_get(s, o, OBJ_COUNTER)) {                            /* C674 (never seen in play) */
    if (!nat_r16(s, 0x7F65FF) && !obj_get(s, o, OBJ_STATE)) {
      obj_set(s, o, OBJ_STATE, 1);
      uint16_t sound;
      for (;;) {                                               /* C683: the list's next sound */
        uint16_t i = nat_r16(s, 0x7F65FD);
        nat_w16(s, 0x7F65FD, (uint16_t)(i + 1));
        sound = nat_r16(s, 0x0BD9E0u + i) & 0x00FF;
        if (sound) break;
        nat_w16(s, 0x7F65FD, 0);                               /* C6A4: from the start */
      }
      o = dp_get(s, DP_CUR_OBJ);
      call_x(s, 0xC005, o, sound);
      nat_w16(s, 0x7F65FF, 0x000F);
    }
    obj_set(s, o, OBJ_ANIM_STEP, (uint16_t)(obj_get(s, o, OBJ_ANIM_STEP) - 1));   /* C6AD */
    uint16_t t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
    obj_set(s, o, OBJ_COUNTER, t);
    if (!t) {
      obj_set(s, o, OBJ_PARTS, 0x1BDB);
      obj_set(s, o, OBJ_DRAW, 0x0030);
      obj_set(s, o, OBJ_STATE, 0);
    }
  }
  next_obj(s);
}

/* 0E:8CBA (state handler): the object is freed (0E:8FF9, Y = DB $0114).
 * Next object. */
void kaw_free_now(Snes *s) {
  s->cpu.y = nat_r16(s, ((uint32_t)s->cpu.db << 16) + 0x0114);   /* its list index */
  nat_call_near(s, 0x8FF9);                                    /* (X = it) */
  next_obj(s);
}

/* 0E:EB89 (state handler): 7F:6603 = $E973. Next object. */
void kaw_set_6603_e973(Snes *s) {
  nat_w16(s, 0x7F6603, 0xE973);
  next_obj(s);
}

/* 0E:A08D (state handler): counts $1E down, moving near at random
 * (0E:A09D) while it lasts; when it goes negative, the object is freed
 * (0E:8FF9). Next object. */
void kaw_wander_then_free(Snes *s) {
  uint16_t o = s->cpu.x;
  uint16_t t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  obj_set(s, o, OBJ_COUNTER, t);
  call_x(s, (t & 0x8000) ? 0x8FF9 : 0xA09D, o, 0);             /* freed, or it moves near at random */
  next_obj(s);
}

/* 0E:B0A9 (jsr, a pair: dp $79 / $7B): unless $79's handler is 0E:B070,
 * 0E:C24A first; with dp $7D set, $7B killed (0E:9D32); else 0E:B0C4:
 * $7B's $36 less $79's $3A while it stays above 0; at or below 0 (never
 * seen in play) $7B is killed (0E:9D32) and, unless it's the king (type
 * 6), gets handler 0E:B0FB, $38 = 0, $08 = $79, $0A = 0 */
static void pair_b0c4(Snes *s) {
  uint16_t by = obj_get(s, coll_a(s), OBJ_STRENGTH);
  dp_set(s, 0x0A, by);
  uint16_t b = coll_b(s), h = obj_get(s, b, OBJ_HEALTH);
  uint16_t r = nat_adc16(s, h, (uint16_t)~by, true);         /* sec ; sbc */
  s->cpu.x = b;
  if (r == 0 || (r & 0x8000)) {                               /* B0DA: used up (never seen in play) */
    uint16_t type = obj_get(s, b, OBJ_UNIT) & 0x00FF;
    s->cpu.a = type;
    nat_nz16(s, (uint16_t)(type - 6));
    nat_setp(s, FLAG_C, type >= 6);
    nat_call_near(s, 0x9D32);                                 /* killed */
    if (type == 6) { nat_rts(s); return; }                    /* (B0F7) the king */
    obj_set(s, b, OBJ_HANDLER, 0xB0FB);
    obj_set(s, b, OBJ_COLLIDE, 0);
    uint16_t a = coll_a(s);
    obj_set(s, b, OBJ_TARGET, a);
    obj_set(s, b, OBJ_GOAL_X, 0);
    s->cpu.x = b;                                             /* (A, X and N/Z as the original */
    s->cpu.a = a;                                             /* leaves them) */
    nat_nz16(s, a);
    nat_rts(s);
    return;
  }
  obj_set(s, b, OBJ_HEALTH, r);
  s->cpu.a = r;
  nat_rts(s);
}void kaw_pair_b0c4(Snes *s) { pair_b0c4(s); }

/* 0E:B0FB (state handler, X = an object pair_b0c4 killed, $08 = the one
 * that did it): for $3C frames ($0A counts) it's held at that one's x plus
 * an offset by its frame ($0A & $1E) from 03:F8AE (facing right) / 03:F8CE
 * (left); then, or once the other's $0A is $FFFF, handler 0E:8CBA and
 * sound $0A */
void kaw_held_object(Snes *s) {
  uint16_t o = s->cpu.x;
  dp_set(s, DP_CUR_OBJ, o);
  uint16_t t = (uint16_t)(obj_get(s, o, OBJ_GOAL_X) + 1);
  obj_set(s, o, OBJ_GOAL_X, t);
  if (t != 0x003C) {
    uint16_t by = obj_get(s, o, OBJ_TARGET);
    dp_set(s, 0x0E, obj_get(s, by, OBJ_X));
    uint16_t left = obj_get(s, by, OBJ_ATTR) & 0x4000;
    dp_set(s, 0x08, left);
    uint16_t frame = obj_get(s, by, OBJ_GOAL_X);
    if (frame != 0xFFFF) {
      dp_set(s, 0x0A, frame);
      uint16_t off = nat_r16(s, (left ? 0x03F8CEu : 0x03F8AEu) + (frame & 0x001E));
      dp_set(s, 0x0C, off);
      obj_set(s, o, OBJ_X, (uint16_t)(dp_get(s, 0x0E) + off));
      next_obj(s);
      return;
    }
  }
  obj_set(s, o, OBJ_HANDLER, 0x8CBA);                          /* B14C: freed next frame */
  call_x(s, 0xC005, o, 0x000A);                                /* the sound */
  next_obj(s);
}
void kaw_pair_b0a9(Snes *s) {
  uint16_t h = obj_get(s, coll_a(s), OBJ_HANDLER);
  if (h != 0xB070) {
    s->cpu.x = coll_a(s);
    s->cpu.a = h;
    nat_nz16(s, (uint16_t)(h - 0xB070));
    nat_setp(s, FLAG_C, h >= 0xB070);
    nat_call_near(s, 0xC24A);                                 /* the pair swapped */
  } else nat_setp(s, FLAG_C, true);
  uint16_t k = dp_get(s, 0x7D);
  if (!k) { pair_b0c4(s); return; }
  s->cpu.a = k;
  s->cpu.x = coll_b(s);
  nat_nz16(s, s->cpu.x);
  nat_call_near(s, 0x9D32);                                   /* killed */
  nat_rts(s);
}