/*
 * 0F:F400  Draw one object into the sprite buffer.
 *
 * Called by 0F:ECAD for each active object (index Y into the active list at
 * $0665). Positions are made screen-relative using the camera (dp $9E = X,
 * dp $A2 = Y); objects outside the visible area are skipped:
 *   X - camera X must be in -18..253, Y - camera Y - 1 below 170.
 * (Widescreen will need these limits widened: see docs/ARCHITECTURE.md.)
 *
 * Sprite buffer (DB-relative, DB maps it to low WRAM):
 *   $1C81,y  x (8 bits), $1C82,y  y (8 bits), $1C83,y  tile/attributes (16 bits)
 *            next free byte in dp $4D (buffer full at $1E0)
 *   $1EA1,y  size bit, $1F21,y  "x is negative" flag; index in dp $4F
 *            (both stored as 16-bit words at byte steps, as the original does)
 *
 * Object fields used ($nn,x with X = object pointer): $00 x, $04 y,
 * $10 tile/attributes, $22 attribute bits (bit 14 picks the part table),
 * $28/$2A/$2C animation timer / step / period, $29 (low byte copied to dp $08),
 * $2E part list pointer (0 = single sprite), $32 flags, $3C size.
 *
 * Multi-part objects use 9-byte part records in one of two tables (DB:$93B3 or
 * DB:$BE66): +0 flags (bits 0-4 non-zero = a part; bit 1 = take the palette /
 * priority bits from the object; terminator: bit 6 = also draw the object's own
 * sprite, bit 7 = jump to a new list), +1 dx, +3 dy, +5 tile/attributes, +7 size.
 * Two quirks are kept as in the original: the "fixed position" variant reads
 * offsets from the $BE66 table whatever table is selected, and the end-of-list
 * check always reads the $93B3 table.
 *
 * Callers reload every register afterwards, so only memory effects matter
 * (registered with SNES_NATIVE_AXY_DEAD).
 */
#include "kaw_game.h"

typedef struct { Snes *s; uint32_t db; uint16_t d; } Ctx;

static uint16_t dp16(Ctx *k, uint8_t off) { return nat_r16(k->s, (uint16_t)(k->d + off)); }
static uint8_t dp8(Ctx *k, uint8_t off) { return nat_r8(k->s, (uint16_t)(k->d + off)); }
static void set_dp16(Ctx *k, uint8_t off, uint16_t v) {
  nat_w8(k->s, (uint16_t)(k->d + off), v & 0xFF);
  nat_w8(k->s, (uint16_t)(k->d + off + 1), v >> 8);
}
/* $off,x : direct page indexed (the object's fields) */
static uint16_t field(Ctx *k, uint16_t obj, uint8_t off) { return nat_r16(k->s, (uint16_t)(k->d + off + obj)); }
static uint8_t field8(Ctx *k, uint16_t obj, uint8_t off) { return nat_r8(k->s, (uint16_t)(k->d + off + obj)); }
static void set_field(Ctx *k, uint16_t obj, uint8_t off, uint16_t v) {
  nat_w8(k->s, (uint16_t)(k->d + off + obj), v & 0xFF);
  nat_w8(k->s, (uint16_t)(k->d + off + obj + 1), v >> 8);
}
/* DB-relative absolute addressing, abs,x / abs,y included */
/* (abs,x / abs,y: an address off the mapped memory reads open bus, the
 * operand's high byte, the last byte fetched; seen with a forced garbage
 * part list) */
static uint16_t abs16(Ctx *k, uint16_t a, uint16_t idx) { k->s->mdr = (uint8_t)(a >> 8); return nat_r16(k->s, (k->db + a + idx) & 0xFFFFFF); }
static void set_abs16(Ctx *k, uint16_t a, uint16_t idx, uint16_t v) { nat_w16(k->s, (k->db + a + idx) & 0xFFFFFF, v); }
static void set_abs8(Ctx *k, uint16_t a, uint16_t idx, uint8_t v) { nat_w8(k->s, (k->db + a + idx) & 0xFFFFFF, v); }

/* F6B1: the object's own sprite at ($45, $47) */
static void emit_single(Ctx *k, uint16_t obj) {
  uint16_t y = dp16(k, DP_SPRITE_FILL);
  set_abs8(k, 0x1C82, y, dp8(k, 0x47));
  set_abs8(k, 0x1C81, y, dp8(k, 0x45));
  y += 2;
  set_abs16(k, 0x1C81, y, field(k, obj, OBJ_TILE) | field(k, obj, OBJ_ATTR));
  y += 2;
  if (y == 0x01E0) return;
  set_dp16(k, DP_SPRITE_FILL, y);
  y = dp16(k, DP_SPRITE_FILL2);
  set_abs16(k, 0x1EA1, y, field(k, obj, OBJ_LAYER) & 1);
  set_abs16(k, 0x1F21, y, dp16(k, 0x51));
  set_dp16(k, DP_SPRITE_FILL2, (uint16_t)(y + 1));
}

/* F40F: cull and draw a single-sprite object */
static void draw_single(Ctx *k, uint16_t obj) {
  uint16_t a = (uint16_t)(field(k, obj, OBJ_X) - dp16(k, DP_CAMERA_X));
  if (a & 0x8000) {
    set_dp16(k, 0x51, (uint16_t)(dp16(k, 0x51) + 1));
    if (a < 0xFFEE) return;
  } else if (a >= 0x00FE) {
    return;
  }
  set_dp16(k, 0x45, a);
  a = (uint16_t)(field(k, obj, OBJ_Y) - dp16(k, DP_CAMERA_Y) - 1);
  if (a >= 0x00AA) return;
  set_dp16(k, 0x47, a);
  emit_single(k, obj);
}

/* F442: end of a part list (x points at the terminating record) */
static void end_of_parts(Ctx *k, uint16_t x) {
  uint16_t obj = dp16(k, DP_CUR_OBJ);
  if (abs16(k, 0x010E, 0) == 1) {
    if (!(abs16(k, 0x93B3, x) & 0x0080)) {
      set_field(k, obj, OBJ_PARTS, (uint16_t)(x + 1));            /* continue after this record */
    } else if (!(field(k, obj, OBJ_DRAW) & 0x0020)) {
      set_field(k, obj, OBJ_PARTS, 0);                              /* animation done */
    } else {
      set_field(k, obj, OBJ_PARTS, abs16(k, 0x93B4, x));           /* loop to another list */
    }
  }
  if (abs16(k, 0x93B3, x) & 0x0040) draw_single(k, obj);
}

/* F4DF / F5D1: draw the parts of the list at x in table `base` */
static void draw_parts(Ctx *k, uint16_t x, uint16_t base) {
  for (;; x = (uint16_t)(x + 9)) {
    uint16_t y = dp16(k, DP_SPRITE_FILL);
    uint16_t a = abs16(k, base, x) & 0x001F;
    if (!a) { end_of_parts(k, x); return; }
    set_dp16(k, 0x08, a);
    if (abs16(k, 0x0100, 0) & 0x0040) {
      /* F55F / F651: fixed offsets, no culling (offsets always from $BE66) */
      set_dp16(k, 0x53, 0);
      set_dp16(k, 0x49, (uint16_t)(abs16(k, 0xBE67, x) + dp16(k, 0x45)));
      a = (uint16_t)(abs16(k, 0xBE69, x) + dp16(k, 0x47));
      set_abs8(k, 0x1C82, y, a & 0xFF);
      set_abs8(k, 0x1C81, y, dp8(k, 0x49));
      y += 2;
      set_abs16(k, 0x1C81, y, abs16(k, 0xBE6B, x));
      y += 2;
      if (y == 0x01E0) continue;
      set_dp16(k, DP_SPRITE_FILL, y);
    } else {
      set_dp16(k, 0x53, 0);
      a = (uint16_t)(abs16(k, base + 1, x) + dp16(k, 0x45) - dp16(k, DP_CAMERA_X));
      if (a & 0x8000) {
        set_dp16(k, 0x53, (uint16_t)(dp16(k, 0x53) + 1));
        if (a < 0xFFEE) continue;
      } else if (a >= 0x00FE) {
        continue;
      }
      set_dp16(k, 0x49, a);
      a = (uint16_t)(abs16(k, base + 3, x) + dp16(k, 0x47) - dp16(k, DP_CAMERA_Y) - 1);
      if (a >= 0x00AA) continue;
      set_abs8(k, 0x1C82, y, a & 0xFF);
      set_abs8(k, 0x1C81, y, dp8(k, 0x49));
      y += 2;
      uint16_t tile = abs16(k, base + 5, x);
      if (dp16(k, 0x08) & 0x0002) tile = (tile & 0xF1FF) | field(k, dp16(k, DP_CUR_OBJ), OBJ_ATTR);
      set_abs16(k, 0x1C81, y, tile);
      y += 2;
      if (y == 0x01E0) continue;
      set_dp16(k, DP_SPRITE_FILL, y);
    }
    /* F59D / F68F: size bit and negative-x flag */
    uint16_t size = abs16(k, base + 7, x);
    y = dp16(k, DP_SPRITE_FILL2);
    set_abs16(k, 0x1EA1, y, size);
    set_abs16(k, 0x1F21, y, dp16(k, 0x53));
    set_dp16(k, DP_SPRITE_FILL2, (uint16_t)(y + 1));
  }
}

/* F4A6: advance the animation timer, then draw the part list */
static void draw_multi(Ctx *k, uint16_t obj) {
  nat_w8(k->s, (uint16_t)(k->d + 0x08), field8(k, obj, 0x29));
  set_abs16(k, 0x010E, 0, 0);
  uint16_t t = (uint16_t)(field(k, obj, OBJ_ANIM_STEP) + field(k, obj, OBJ_ANIM_TIME));
  if (t >= field(k, obj, OBJ_ANIM_PERIOD)) {
    set_field(k, obj, OBJ_ANIM_TIME, 0);
    set_abs16(k, 0x010E, 0, (uint16_t)(abs16(k, 0x010E, 0) + 1));   /* timer wrapped: next frame */
  } else {
    set_field(k, obj, OBJ_ANIM_TIME, t);
  }
  uint16_t base = (field(k, obj, OBJ_ATTR) & 0x4000) ? 0x93B3 : 0xBE66;
  set_dp16(k, DP_CUR_OBJ, obj);
  set_dp16(k, 0x45, field(k, obj, OBJ_X));
  set_dp16(k, 0x47, field(k, obj, OBJ_Y));
  set_abs16(k, 0x0100, 0, field(k, obj, OBJ_DRAW));
  draw_parts(k, field(k, obj, OBJ_PARTS), base);
}

/* body of 0F:F400 for the active-list index y (shared with kaw_build_sprites) */
static void draw_object(Ctx *k, uint16_t y) {
  set_abs16(k, 0x0114, 0, y);
  uint16_t obj = abs16(k, 0x0665, y);
  set_dp16(k, 0x51, 0);
  if (field(k, obj, OBJ_PARTS)) draw_multi(k, obj);
  else draw_single(k, obj);
}

void kaw_draw_object(Snes *s) {
  Ctx kk = { s, (uint32_t)s->cpu.db << 16, s->cpu.d }, *k = &kk;
  draw_object(k, s->cpu.y);
  nat_rts(s);
}

/*
 * 0F:ECAD  Build this frame's sprite list.
 *
 * Draws every active object in priority order (if 7F:65F9 is set: indices
 * $0C..end, then $0A..$02; otherwise $0A..$02, then end..$0C), parks the
 * sprites left over from the previous frame off screen ($EF,$EF), and builds
 * the 32-byte OAM high table at $1E81 from the per-sprite size ($1EA1+n) and
 * x-negative ($1F21+n) flags (bit 0 of each). The original builds the table
 * with an unrolled chain of ror instructions through dp $08; the result is the
 * same, including the final value left in $08.
 * $011E / $0120: sprite buffer size of this / the previous frame.
 * Restores P (php/plp); callers reload A, X, Y.
 */
void kaw_build_sprites(Snes *s) {
  Ctx kk = { s, (uint32_t)s->cpu.db << 16, s->cpu.d }, *k = &kk;
  set_dp16(k, DP_SPRITE_FILL, 0);
  set_dp16(k, DP_SPRITE_FILL2, 0);
  uint16_t y;
  if (nat_r16(s, 0x7F65F9)) {
    y = 0x000C;
    do { draw_object(k, y); y = (uint16_t)(abs16(k, 0x0114, 0) + 2); } while (y != dp16(k, DP_ACTIVE_COUNT2));
    y = 0x000A;
    do { draw_object(k, y); y = (uint16_t)(abs16(k, 0x0114, 0) - 2); } while (y != 0);
  } else {
    y = 0x000A;
    do { draw_object(k, y); y = (uint16_t)(abs16(k, 0x0114, 0) - 2); } while (y != 0);
    y = (uint16_t)(dp16(k, DP_ACTIVE_COUNT2) - 2);
    do { draw_object(k, y); y = (uint16_t)(abs16(k, 0x0114, 0) - 2); } while (y != 0x000A);
  }

  /* park the previous frame's extra sprites off screen */
  uint16_t used = dp16(k, DP_SPRITE_FILL);
  set_abs16(k, 0x011E, 0, used);
  y = used;
  do { set_abs16(k, 0x1C81, y, 0xEFEF); y = (uint16_t)(y + 2); } while (y < abs16(k, 0x0120, 0));
  set_abs16(k, 0x0120, 0, (uint16_t)(abs16(k, 0x0120, 0) >> 2));
  y = (uint16_t)(used >> 2);
  do { set_abs8(k, 0x1F21, y, 0x55); y = (uint16_t)(y + 1); } while (y < abs16(k, 0x0120, 0));
  set_abs16(k, 0x0120, 0, abs16(k, 0x011E, 0));

  /* OAM high table: per sprite, bit 0 = x negative, bit 1 = large size */
  uint8_t acc = 0;
  for (int n = 0; n < 128; n++) {
    uint8_t xneg = nat_r8(s, (k->db + 0x1F21 + n) & 0xFFFFFF) & 1;
    uint8_t big = nat_r8(s, (k->db + 0x1EA1 + n) & 0xFFFFFF) & 1;
    acc = (uint8_t)((acc >> 1) | (xneg << 7));
    acc = (uint8_t)((acc >> 1) | (big << 7));
    if ((n & 3) == 3) set_abs8(k, 0x1E81 + (n >> 2), 0, acc);
  }
  nat_w8(s, (uint16_t)(k->d + 0x08), acc);
  nat_rtl(s);
}
