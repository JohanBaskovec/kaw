/* Registry of translated functions. Each entry replaces the original routine at
 * that address; tests run them in verify mode against the original. */
#include "kaw_game.h"

void kaw_install_natives(Snes *s) {
  snes_set_native(s, 0x02E108, kaw_decompress, "decompress", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0E8FCF, kaw_obj_alloc, "obj_alloc", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E8FF9, kaw_obj_free, "obj_free", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0FF400, kaw_draw_object, "draw_object", SNES_NATIVE_RTS | SNES_NATIVE_AXY_DEAD);
  snes_set_native(s, 0x0FECAD, kaw_build_sprites, "build_sprites", SNES_NATIVE_RTL | SNES_NATIVE_AXY_DEAD);
  /* 0F:ECA7 is a second entry to the same routine (php ; rep #$30 ; jmp $ecb0) */
  snes_set_native(s, 0x0FECA7, kaw_build_sprites, "build_sprites_2", SNES_NATIVE_RTL | SNES_NATIVE_AXY_DEAD);
  snes_set_native(s, 0x0EAC25, kaw_apply_velocity, "apply_velocity", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EAF92, kaw_tile_addr_below, "tile_addr_below", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EAFB0, kaw_tile_addr, "tile_addr", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EAC49, kaw_read_tiles, "read_tiles", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EAC73, kaw_terrain, "terrain", SNES_NATIVE_RTS | SNES_NATIVE_FLAGS_DEAD);
  snes_set_native(s, 0x0EAE6D, kaw_edge_check, "edge_check", SNES_NATIVE_RTS | SNES_NATIVE_FLAGS_DEAD);
  snes_set_native(s, 0x04CFBD, kaw_animate_tiles, "animate_tiles", SNES_NATIVE_RTL);
  static const uint32_t handler_exits[] = { 0x0E8778, 0x0E878A };
  snes_set_native_jump(s, 0x0EA1F0, kaw_unit_walk, "unit_walk", 0, handler_exits, 2);
  snes_set_native(s, 0x0E875F, kaw_update_objects, "update_objects", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EA257, kaw_follow_waypoint, "follow_waypoint", SNES_NATIVE_RTS | SNES_NATIVE_FLAGS_DEAD);
  snes_set_native(s, 0x0DF009, kaw_scroll_accumulators, "scroll_accumulators", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04B80A, kaw_grid_clear, "grid_clear", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04B915, kaw_grid_mark, "grid_mark", SNES_NATIVE_RTL | SNES_NATIVE_AXY_DEAD);
}
