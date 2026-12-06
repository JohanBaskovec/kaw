/*
 * Animated map tiles.
 *
 * At level start, 0D:E5E7 scans the level map for tiles listed in a
 * per-level table and records each animated tile in a 12-byte record at
 * $0200 (dp-indexed, D + $0200 + 12 n), count in $07A1:
 *   +0 map address (bank 7E)   +2 current tile number   +4 end tile number
 *   +6 first tile number       +8 frame delay           +A countdown
 * Every frame 04:CFBD counts each record down and, when it reaches 0, steps
 * the tile in the map to the next frame (wrapping to the first, keeping the
 * map word's palette/priority bits $7C00).
 */
#include <string.h>
#include "kaw_util.h"

typedef struct { Snes *s; uint16_t d; } Ctx;

static uint16_t dp16(Ctx *k, uint16_t off) { return nat_r16(k->s, (uint16_t)(k->d + off)); }
static void set_dp16(Ctx *k, uint16_t off, uint16_t v) {
  nat_w8(k->s, (uint16_t)(k->d + off), v & 0xFF);
  nat_w8(k->s, (uint16_t)(k->d + off + 1), v >> 8);
}
static uint32_t dba(Ctx *k, uint16_t a) { return ((uint32_t)k->s->cpu.db << 16) + a; }

/* 04:CFBD  (php ; phb ; DB=$7E ... plb ; plp ; rtl) */
void kaw_animate_tiles(Snes *s) {
  Ctx kk = { s, s->cpu.d }, *k = &kk;
  uint8_t p_saved = s->cpu.p, db_saved = s->cpu.db;
  s->cpu.p &= ~(FLAG_M | FLAG_X);
  s->cpu.db = 0x7E;
  uint16_t a = nat_r16(s, dba(k, 0x07A1)), x = s->cpu.x, y = s->cpu.y;
  if (a) {
    set_dp16(k, 0x08, a);
    for (x = 0x0200;; ) {
      a = (uint16_t)(dp16(k, x + 0x0A) - 1);
      if (a == 0) {
        a = (uint16_t)(dp16(k, x + 0x02) + 1);
        y = dp16(k, x + 0x00);
        if (a == dp16(k, x + 0x04)) {                  /* last frame: back to the first */
          set_dp16(k, x + 0x02, dp16(k, x + 0x06));
          a = (uint16_t)((nat_r16(s, dba(k, y)) & 0x7C00) | dp16(k, x + 0x02));
        } else {
          set_dp16(k, x + 0x02, a);
          a = (uint16_t)(nat_r16(s, dba(k, y)) + 1);
        }
        nat_w16(s, dba(k, y), a);
        a = dp16(k, x + 0x08);                          /* restart the countdown */
      }
      set_dp16(k, x + 0x0A, a);
      uint16_t left = (uint16_t)(dp16(k, 0x08) - 1);
      set_dp16(k, 0x08, left);
      if (left == 0) break;
      x = (uint16_t)(x + 12);
      a = x;
    }
  }
  s->cpu.a = a; s->cpu.x = x; s->cpu.y = y;
  s->cpu.db = db_saved;
  s->cpu.p = p_saved;
  nat_rtl(s);
}

/* 0D:F009  Advance 128 two-byte accumulators at 7F:F70B (high byte at +0,
 * low byte at +1) by per-entry speeds from the ROM table at 00:8E75 (same
 * layout: low byte +0, high byte +1). Byte additions with the carry chained
 * from low to high, 8-bit accumulator; restores P (php/plp). Leaves X = $100,
 * A low byte = the last high byte stored. Probably background scrolling. */
void kaw_scroll_accumulators(Snes *s) {
  uint8_t p_saved = s->cpu.p;
  uint8_t last = s->cpu.a & 0xFF;
  for (uint16_t x = 0; x < 0x0100; x += 2) {
    uint8_t lo_add = nat_r8(s, 0x008E75 + x), hi_add = nat_r8(s, 0x008E76 + x);
    nat_w8(s, (uint16_t)(s->cpu.d + 0x08), lo_add);
    nat_w8(s, (uint16_t)(s->cpu.d + 0x0A), hi_add);
    unsigned lo = nat_r8(s, 0x7FF70C + x) + lo_add;
    nat_w8(s, 0x7FF70C + x, (uint8_t)lo);
    last = (uint8_t)(nat_r8(s, 0x7FF70B + x) + hi_add + (lo > 0xFF));
    nat_w8(s, 0x7FF70B + x, last);
  }
  s->cpu.a = (s->cpu.a & 0xFF00) | last;
  s->cpu.x = 0x0100;
  s->cpu.p = p_saved;
  nat_rtl(s);
}

/* 0D:E5E7  Level start: find the map tiles that animate. For each range
 * record of the level (0B:D7A8 indexed by level, 8-byte records at 0B:D7E8:
 * first tile, last tile, +4 param, +6 frames; 0-terminated), every map word
 * at 7E:2000-9FFF whose tile number is in the range gets a 12-byte record at
 * dp $0200 + 12n (map address, tile, param+1, first tile, frames, frames),
 * at most $4F of them ($07A1 = count - 1). 04:CFBD animates them. */
void kaw_find_animated_tiles(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  Cpu *c = nat_cpu(s);
  c->p &= ~(FLAG_M | FLAG_X);                                  /* rep #$30 */
  op_lda(r, rd_dp(r, DP_LEVEL)); op_lda(r, (uint16_t)(r->a - 1)); op_asl(r); op_tax(r);
  op_lda(r, rd_long(r, 0x0BD7A8, r->x)); wr_dp(r, 0x45, r->a);
  wr_abs(r, 0x07A1, 0, 0);
  op_ldx(r, 0x0200); wr_dp(r, 0x0E, r->x);
  op_ldx(r, 0x0200);
  for (;;) {
    op_ldx(r, rd_dp(r, 0x45));
    op_lda(r, rd_long(r, 0x0BD7E8, r->x)); op_cmp(r, 0x0000);
    if (f_z(r)) break;                                         /* end of the list */
    wr_dp(r, 0x08, r->a);
    op_lda(r, rd_long(r, 0x0BD7EA, r->x)); wr_dp(r, 0x0C, r->a);
    uint16_t first = rd_dp(r, 0x08), last = rd_dp(r, 0x0C);
    for (r->x = 0; r->x != 0x8000; r->x += 2) {
      uint16_t tile = nat_wram16(s, 0x2000 + r->x) & 0x03FF;
      wr_abs(r, 0x0114, 0, tile);
      if (tile < first || (tile != first && tile > last)) continue;
      /* E630: record it */
      op_push16(r, r->x);
      op_txa(r); op_clc(r); op_adc(r, 0x2000);
      uint16_t rec = rd_dp(r, 0x0E), list = rd_dp(r, 0x45);
      wr_dp(r, rec + 0x00, r->a);
      wr_dp(r, rec + 0x06, rd_long(r, 0x0BD7E8, list));
      wr_dp(r, rec + 0x02, rd_abs(r, 0x0114, 0));
      wr_dp(r, rec + 0x04, (uint16_t)(rd_long(r, 0x0BD7EC, list) + 1));
      uint16_t frames = rd_long(r, 0x0BD7EE, list);
      wr_dp(r, rec + 0x08, frames);
      wr_dp(r, rec + 0x0A, frames);
      op_lda(r, rd_abs(r, 0x07A1, 0)); op_cmp(r, 0x004E);
      if (f_z(r)) {                                            /* full: plx ; rtl */
        r->x = op_pull16(r);
        regs_leave(r);
        nat_rtl(s);
        return;
      }
      uint16_t n = (uint16_t)(rd_abs(r, 0x07A1, 0) + 1);       /* inc $07a1 */
      wr_abs(r, 0x07A1, 0, n); nat_nz16(s, n);
      op_lda(r, rd_dp(r, 0x0E)); op_clc(r); op_adc(r, 0x000C); wr_dp(r, 0x0E, r->a);
      r->x = op_pull16(r);
    }
    /* flags of the last cpx #$8000 don't survive: the next lda/adc set them */
    op_lda(r, rd_dp(r, 0x45)); op_clc(r); op_adc(r, 0x0008); wr_dp(r, 0x45, r->a);
  }
  regs_leave(r);
  nat_rtl(s);
}

/* 0D:E858  Level setup: find a pair of tiles (tile numbers in dp $45, $49)
 * side by side anywhere in the level map, within x = dp $55 .. $57 + 255
 * (the camera limits). Each match adds a spawn point (tables W_SPAWN_X ..., at offset
 * dp $0C, then $0C += 2): x + 4 + dp $0E, y, $FFFF, the two tile numbers,
 * and the map offset. Called by 0D:E752 once per entry of a per-level list
 * (03:FC26), with the map offset W 1C7D = 0. Leaves A = X = $0200 and the
 * flags of the final compare, as the original. */
void kaw_find_tile_pairs(Snes *s) {
  Cpu *c = &s->cpu;
  uint32_t idx_at = ((uint32_t)c->db << 16) | 0x1C7D;     /* the running map offset */
  uint16_t first = dp_get(s, 0x45), second = dp_get(s, 0x49), add = dp_get(s, 0x0E);
  uint16_t x_end = (uint16_t)(dp_get(s, DP_LEVEL_MAX_X) + 0x100), x_start = dp_get(s, DP_LEVEL_MIN_X);
  dp_set(s, 0x2B, x_end);
  dp_set(s, 0x2F, x_start);
  for (uint16_t y = 0; y != 0x0200; y += 8) {             /* 64 rows of 8 pixels */
    dp_set(s, 0x0A, y);
    for (uint16_t x = 0; x != 0x0800; x += 8) {           /* 256 columns */
      dp_set(s, 0x08, x);
      uint16_t i = nat_r16(s, idx_at);
      if ((wram_get(s, (W_LEVEL_MAP + i) & 0xFFFF) & 0x03FF) == first &&
          (wram_get(s, (W_LEVEL_MAP + i + 2) & 0xFFFF) & 0x03FF) == second && x < x_end && x >= x_start) {
        uint16_t n = dp_get(s, 0x0C);
        wram_set(s, W_SPAWN_X + n, (uint16_t)(x + 4 + add));
        wram_set(s, W_SPAWN_Y + n, y);
        wram_set(s, W_SPAWN_LEFT + n, 0xFFFF);
        wram_set(s, W_SPAWN_TILE_A + n, first);
        wram_set(s, W_SPAWN_TILE_B + n, second);
        wram_set(s, W_SPAWN_MAP_POS + n, i);
        dp_set(s, 0x0C, (uint16_t)(n + 2));
      }
      nat_w16(s, idx_at, (uint16_t)(i + 2));
    }
  }
  c->a = c->x = 0x0200;
  nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_N, false); nat_setp(s, FLAG_V, false);
  nat_rts(s);
}

/* 0E:BCB2 (jsl, level start): keep a copy of the level map as loaded
 * (7E:2000 -> 7F:670B, 32 KB), clear W $0769-$076F and the occupancy grid,
 * and give the object at W $0126 part list $0E8B. */
void kaw_level_map_copy(Snes *s) {
  Cpu *c = &s->cpu;
  uint8_t *w = nat_wram(s);
  memcpy(w + W_MAP_COPY, w + W_LEVEL_MAP, 0x8000);
  for (uint16_t a = 0x0769; a <= 0x076F; a += 2) wram_set(s, a, 0);
  memset(w + W_GRID, 0, 0x4000);
  uint16_t o = nat_r16(s, ((uint32_t)c->db << 16) | 0x0126);
  c->x = o;
  obj_set(s, o, OBJ_PARTS, 0x0E8B);
  c->a = 0x0E8B;
  nat_setp(s, FLAG_C, true); nat_nz16(s, 0x0E8B);                     /* (cpx #$4000 ; lda) */
  nat_rtl(s);
}

/* 0E:DBD8 (jsr, A = a map tile, Y = its address in the level map, DB = 7E):
 * when A is not negative, write it at DB:Y and into the copy of the map
 * (0E:DF67: 7F:670B + Y - $2000); dp $08 = A. When the tile there now is one
 * of the six at DB:$07DB-$07E5 (0E:DBEA) the first write is skipped (never
 * seen in play, forced). Y += 2. A and X kept;
 * C and V as DF67's subtraction leaves them. */
void kaw_map_put(Snes *s) {
  Cpu *c = &s->cpu;
  if (!(c->p & FLAG_N)) {
    uint32_t db = (uint32_t)c->db << 16;
    uint16_t tile = c->a, now = nat_r16(s, db | c->y);
    dp_set(s, 0x08, tile);
    bool kept = false;                                     /* one of the six kept tiles (0E:DBEA) */
    for (uint16_t k = 0x07DB; k <= 0x07E5; k += 2) kept |= now == nat_r16(s, db | k);
    if (!kept) nat_w16(s, db | c->y, tile);
    nat_w16(s, (0x7F670Bu + (uint16_t)(c->y - 0x2000)) & 0xFFFFFF, tile);
    nat_adc16(s, c->y, (uint16_t)~0x2000, true);           /* sec ; sbc #$2000: C, V */
  }
  c->y = (uint16_t)(c->y + 2);
  nat_nz16(s, c->y);
  nat_rts(s);
}

/* 0D:F5C4 (jsl, X = an object): DB $1C7D = the level map offset of the
 * object's position, (y / 4 & $FE) << 8 | (x / 4 & $1FE), built as the
 * original does (byte writes through $1C7E); A = it, flags of the ora, C =
 * x bit 1 (the last lsr). */
void kaw_map_offset(Snes *s) {
  Cpu *c = &s->cpu;
  uint32_t db = (uint32_t)c->db << 16;
  uint16_t x = obj_get(s, c->x, OBJ_X), y = obj_get(s, c->x, OBJ_Y);
  nat_w16(s, db | 0x1C7D, 0);
  nat_w16(s, db | 0x1C7E, (uint16_t)((y >> 2) & 0x00FE));
  c->a = (uint16_t)(((x >> 2) & 0x01FE) | nat_r16(s, db | 0x1C7D));
  nat_w16(s, db | 0x1C7D, c->a);
  nat_nz16(s, c->a);
  nat_setp(s, FLAG_C, x & 2);
  nat_rtl(s);
}

/* the 2 x 2 map tiles at DB $1C7D: words a, b on one row, c, d below */
static void put_block(Snes *s, uint16_t at, uint16_t a, uint16_t b, uint16_t c2, uint16_t d) {
  wram_set(s, (uint32_t)(W_LEVEL_MAP + at) & 0x1FFFF, a);
  wram_set(s, (uint32_t)(W_LEVEL_MAP + at + 2) & 0x1FFFF, b);
  wram_set(s, (uint32_t)(W_LEVEL_MAP + 0x200 + at) & 0x1FFFF, c2);
  wram_set(s, (uint32_t)(W_LEVEL_MAP + 0x202 + at) & 0x1FFFF, d);
  s->cpu.a = d;
  nat_nz16(s, d);
}

/* 0D:F547 (jsl, X = a blinking-tiles object): OBJ_LAYER ($3C, here the phase) =
 * $FFFF starts it (countdown OBJ_COUNTER = OBJ_GOAL_X, phase 0). Each time the
 * countdown runs out the phase flips and the 2 x 2 map tiles under the object
 * (0D:F5C4) switch: phase 1 back to the level as loaded (W_MAP_COPY) for
 * OBJ_GOAL_X frames, phase 0 to the four tiles at 7F:63A1 for OBJ_GOAL_Y. */
void kaw_blink_tiles(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x, phase = obj_get(s, o, OBJ_LAYER);
  nat_setp(s, FLAG_C, phase == 0xFFFF);                    /* cmp #$ffff */
  if (phase == 0xFFFF) {
    c->a = obj_get(s, o, OBJ_GOAL_X);
    obj_set(s, o, OBJ_COUNTER, c->a);
    obj_set(s, o, OBJ_LAYER, 0);
    nat_nz16(s, c->a);
    nat_rtl(s);
    return;
  }
  c->a = phase;
  dp_set(s, DP_CUR_OBJ, o);
  uint16_t n = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  obj_set(s, o, OBJ_COUNTER, n);
  nat_nz16(s, n);
  if (!(n & 0x8000)) { nat_rtl(s); return; }
  nat_call_long(s, 0x0DF5C4);
  o = dp_get(s, DP_CUR_OBJ);
  c->x = o;
  phase = (uint16_t)(obj_get(s, o, OBJ_LAYER) ^ 1);
  obj_set(s, o, OBJ_LAYER, phase);
  uint32_t db = (uint32_t)c->db << 16;
  if (phase & 1) {
    obj_set(s, o, OBJ_COUNTER, obj_get(s, o, OBJ_GOAL_X));
    uint16_t at = nat_r16(s, db | 0x1C7D);
    c->x = at;
    put_block(s, at, wram_get(s, (W_MAP_COPY + at) & 0x1FFFF), wram_get(s, (W_MAP_COPY + at + 2) & 0x1FFFF),
              wram_get(s, (W_MAP_COPY + 0x200 + at) & 0x1FFFF), wram_get(s, (W_MAP_COPY + 0x202 + at) & 0x1FFFF));
  } else {
    dp_set(s, DP_CUR_OBJ, o);
    obj_set(s, o, OBJ_COUNTER, obj_get(s, o, OBJ_GOAL_Y));
    uint16_t at = nat_r16(s, db | 0x1C7D);
    c->x = at;
    put_block(s, at, wram_get(s, W7F(0x63A1)), wram_get(s, W7F(0x63A3)), wram_get(s, W7F(0x63A5)), wram_get(s, W7F(0x63A7)));
  }
  nat_rtl(s);
}

/* 0E:DA38 (state handler, X = an object; php/phb, DB = 7E): draws the block
 * of map tiles at its position, 9 wide, from the rows of 7F:3968 picked by
 * OBJ_COUNTER (rows ($6F - counter) & $70, x 2, up to $E0: the block grows
 * as the counter rises), through 0E:DBD8 (Y starts at 0E:E213's address of
 * the tile left of it, row $22 down, minus 6); then 0E:DB82 (a puff now and
 * then); the counter rises and at $70 the object is freed (7F:6477 = 1).
 * Flags and DB as on entry. Next object after. */
void kaw_block_draw(Snes *s) {
  Cpu *c = &s->cpu;
  uint8_t p0 = c->p, db0 = c->db;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  c->db = 0x7E;
  wram_set(s, W7F(0x6477), 0);
  uint16_t o = c->x;
  nat_w16(s, 0x7E1C7D, 0);                                 /* 0E:E213 */
  nat_w16(s, 0x7E1C7E, (uint16_t)((obj_get(s, o, OBJ_Y) >> 2) & 0x00FE));
  uint16_t at = (uint16_t)(((((obj_get(s, o, OBJ_X) >> 2) - 1) & 0x01FE) | nat_r16(s, 0x7E1C7D)) + 0x2200);
  c->y = (uint16_t)(at - 6);
  c->x = (uint16_t)(((uint16_t)(0x006F - obj_get(s, o, OBJ_COUNTER)) & 0x0070) << 1);
  do {
    for (uint16_t k = 0; k < 18; k += 2) {
      c->a = wram_get(s, W7F(0x3968) + (uint16_t)(c->x + k));
      nat_nz16(s, c->a);
      nat_call_near(s, 0xDBD8);
    }
    c->y = (uint16_t)(c->y - 0x0212);
    c->x = (uint16_t)(c->x + 0x0020);
  } while (c->x != 0x00E0);
  c->x = dp_get(s, DP_CUR_OBJ);
  nat_call_near(s, 0xDB82);
  o = c->x;
  c->a = (uint16_t)(obj_get(s, o, OBJ_COUNTER) + 1);
  obj_set(s, o, OBJ_COUNTER, c->a);
  if (c->a == 0x0070) {
    c->x = dp_get(s, DP_CUR_OBJ);
    c->a = 1;
    wram_set(s, W7F(0x6477), 1);
    c->y = nat_r16(s, 0x7E0114);
    nat_call_near(s, 0x8FF9);
  }
  c->x = dp_get(s, DP_CUR_OBJ);
  c->db = db0;
  c->p = p0;
  jump_to(s, 0x0E877D);
}

/* 0D:FA2F (jsl, DB = 7E): the map tile at DB:y may be overwritten: it isn't
 * one of the six kept tiles at DB:$07DB-$07E5 nor dp $33 */
static bool tent_may_put(Snes *s, uint16_t y) {
  uint16_t now = nat_r16(s, 0x7E0000u | y);
  for (uint16_t k = 0x07DB; k <= 0x07E5; k += 2) if (now == nat_r16(s, 0x7E0000u | k)) return false;
  return now != dp_get(s, 0x33);
}
/* a tile into the level map at DB:y (when it may go there) and the map's
 * copy (0E:DF67: 7F:670B + y - $2000); `always_copy`: the copy even when
 * the map keeps its tile */
static void tent_put(Snes *s, uint16_t y, uint16_t tile, bool always_copy) {
  bool may = tent_may_put(s, y);
  if (may) nat_w16(s, 0x7E0000u | y, tile);
  if (may || always_copy) nat_w16(s, (0x7F670Bu + (uint16_t)(y - 0x2000)) & 0xFFFFFF, tile);
}

/* 0E:DAD5 (state handler, X = an object; php/phb, DB = 7E): a tent going up
 * on a pole, drawn as 0E:DA38 draws its block: rows of 9 map tiles from
 * 7F:3968 picked by the counter, from 6 left of 0E:E213's address, each
 * through 0E:DC2B (dp $08 = the tile; negative: none; $FFEE: the level's
 * second tile, dp $0E, into the copy always); then (0E:DC14) the level's
 * first tile (dp $0C) 8 bytes on. The two tiles come from 0E:DC8A / DC90
 * by the level's entry in 03:FDF6. A puff now and then (0E:DB82); the
 * counter goes down and below 0 the object is freed. Clean C: the exit
 * (0E:877D) reads no register */
void kaw_tent_draw(Snes *s) {
  Cpu *c = &s->cpu;
  uint8_t p0 = c->p, db0 = c->db;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  c->db = 0x7E;
  nat_call_near(s, 0xE213);                                  /* X = the object: Y = its map address */
  uint16_t y = (uint16_t)(c->y - 6);
  uint16_t k = (uint16_t)((long_get(s, 0x03FDF6, (uint16_t)((dp_get(s, 0xFE) - 1) << 1)) - 1) << 1);
  dp_set(s, 0x0C, long_get(s, 0x0EDC8A, k));
  dp_set(s, 0x0E, long_get(s, 0x0EDC90, k));
  uint16_t o = dp_get(s, DP_CUR_OBJ), t = obj_get(s, o, OBJ_COUNTER);
  if (t) {
    uint16_t x = (uint16_t)(((uint16_t)(0x006F - t) & 0x0070) << 1);
    do {
      for (uint16_t i = 0; i < 18; i += 2, y += 2) {          /* 0E:DC2B */
        uint16_t tile = wram_get(s, W7F(0x3968) + (uint16_t)(x + i));
        dp_set(s, 0x08, tile);
        if (tile == 0xFFEE) tent_put(s, y, dp_get(s, 0x0E), true);
        else if (!(tile & 0x8000)) tent_put(s, y, tile, false);
      }
      y = (uint16_t)(y - 0x0212);
      x = (uint16_t)(x + 0x0020);
    } while (x != 0x00E0);
  }
  tent_put(s, (uint16_t)(y + 8), dp_get(s, 0x0C), true);      /* 0E:DC14 */
  c->x = dp_get(s, DP_CUR_OBJ);
  nat_call_near(s, 0xDB82);                                  /* a puff (X as it leaves it) */
  o = c->x;
  t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  obj_set(s, o, OBJ_COUNTER, t);
  if (t & 0x8000) {
    c->x = dp_get(s, DP_CUR_OBJ);
    c->y = nat_r16(s, 0x7E0114);
    nat_call_near(s, 0x8FF9);
  }
  c->db = db0;
  c->p = p0;
  jump_to(s, 0x0E877D);
}

/* the map offset of (x, y) as the original builds it in DB $1C7D-$1C7F:
 * $1C7E = y / 4 & $FE (a word store), then x / 4 & $1FE ora the word at
 * $1C7D (whose low byte is left as it was) */
static uint16_t map_offset_at(Snes *s, uint16_t x, uint16_t y, bool clear) {
  uint32_t db = (uint32_t)s->cpu.db << 16;
  if (clear) nat_w16(s, db | 0x1C7D, 0);
  nat_w16(s, db | 0x1C7E, (uint16_t)((y >> 2) & 0x00FE));
  return (uint16_t)(((x >> 2) & 0x01FE) | nat_r16(s, db | 0x1C7D));
}

/* 0D:F66E (jsl, X = a unit): whether the three map tiles ahead of it, at its
 * feet (y + 8), block (tile attribute bits 0-2 or 13): A = $FFFF, else 0.
 * Ahead is right (x + 8 .. x + 16) or, facing left (OBJ_ATTR bit 14), left
 * (x .. x - 8). dp $08 / $0A = x / y + 8, $0C the last tile looked at. */
void kaw_tiles_ahead(Snes *s) {
  Cpu *c = &s->cpu;
  uint32_t db = (uint32_t)c->db << 16;
  uint16_t o = c->x;
  dp_set(s, 0x08, obj_get(s, o, OBJ_X));
  dp_set(s, 0x0A, nat_adc16(s, obj_get(s, o, OBJ_Y), 8, false));
  uint16_t at = map_offset_at(s, dp_get(s, 0x08), dp_get(s, 0x0A), false);
  at = nat_adc16(s, at, 0x2000, false);
  dp_set(s, 0x0E, 3);
  bool left = obj_get(s, o, OBJ_ATTR) & 0x4000;
  if (!left) at = nat_adc16(s, at, 4, false);
  dp_set(s, 0x0C, at);
  for (int i = 0; i < 3; i++) {
    uint16_t a = dp_get(s, 0x0C);
    c->y = (uint16_t)((nat_r16(s, db | a) & 0x03FF) << 1);
    nat_setp(s, FLAG_C, false);                            /* (asl) */
    if (nat_r16(s, db | (uint16_t)(W_TILE_ATTR + c->y)) & 0x2007) {
      c->a = 0xFFFF; nat_nz16(s, c->a); nat_rtl(s); return;
    }
    c->y = (uint16_t)(a + (left ? -2 : 2));
    dp_set(s, 0x0C, c->y);
    dp_set(s, 0x0E, (uint16_t)(2 - i));
  }
  c->a = 0;
  nat_nz16(s, 0);
  nat_rtl(s);
}

/* 0D:E68B (jsl, level start): the map's door tiles: every 8 x 8 cell (x
 * outer, y inner) holding the tile pair $1C8 / $1C9 (type 1, x + 4) or $1CA /
 * $1CB (type 2, x - 4) adds an entry to 7F:64C3 (x) / 64F3 (y) / 6523
 * (type); 7F:6555 = 2 x entries. */
void kaw_find_doors(Snes *s) {
  Cpu *c = &s->cpu;
  for (uint16_t x = 0; x != 0x10; x += 2) wram_set(s, W7F(0x6523) + x, 0);
  dp_set(s, 0x0C, 0);
  for (uint16_t x = 0; x != 0x0800; x = (uint16_t)(x + 8)) {
    dp_set(s, 0x08, x);
    for (uint16_t y = 0; y != 0x0200; y = (uint16_t)(y + 8)) {
      dp_set(s, 0x0A, y);
      uint16_t at = map_offset_at(s, x, y, true);
      uint16_t t1 = wram_get(s, (uint32_t)(W_LEVEL_MAP + at) & 0x1FFFF) & 0x03FF;
      uint16_t t2 = wram_get(s, (uint32_t)(W_LEVEL_MAP + at + 2) & 0x1FFFF) & 0x03FF;
      int type = t1 == 0x01C8 && t2 == 0x01C9 ? 1 : t1 == 0x01CA && t2 == 0x01CB ? 2 : 0;
      if (!type) continue;
      uint16_t n = dp_get(s, 0x0C);
      wram_set(s, W7F(0x64C3) + n, (uint16_t)(type == 1 ? x + 4 : x - 4));
      wram_set(s, W7F(0x64F3) + n, y);
      wram_set(s, W7F(0x6523) + n, (uint16_t)type);
      dp_set(s, 0x0C, (uint16_t)(n + 2));
    }
  }
  c->a = dp_get(s, 0x0C);
  wram_set(s, W7F(0x6555), c->a);
  c->x = 0x0800;
  nat_nz16(s, c->a);
  nat_setp(s, FLAG_C, true);                               /* (cpx #$0800, equal) */
  nat_setp(s, FLAG_V, false);
  nat_rtl(s);
}
