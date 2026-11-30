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
  snes_set_native(s, 0x0DE5E7, kaw_find_animated_tiles, "find_animated_tiles", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04CD69, kaw_hud_update, "hud_update", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04D046, kaw_hud_counts, "hud_counts", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EBD56, kaw_spawn, "spawn", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0FEB37, kaw_camera_follow, "camera_follow", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0DF2A8, kaw_grid_walk, "grid_walk", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0E9379, kaw_random, "random", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EC107, kaw_collide, "collide", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EC22F, kaw_pair_handler, "pair_handler", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EC24A, kaw_collision_swap, "collision_swap", SNES_NATIVE_RTS);
  static const uint32_t handler_exits[] = { 0x0E8778, 0x0E878A };
  snes_set_native_jump(s, 0x0EA1F0, kaw_unit_walk, "unit_walk", 0, handler_exits, 2);
  static const uint32_t next_object[] = { 0x0E877D };
  snes_set_native_jump(s, 0x0EB309, kaw_turn_at_edge, "turn_at_edge", 0, next_object, 1);
  snes_set_native_jump(s, 0x0E88BA, kaw_fly, "fly", 0, next_object, 1);
  snes_set_native_jump(s, 0x0EE98E, kaw_pointer_handler, "pointer_handler", SNES_NATIVE_FLAGS_DEAD, next_object, 1);
  static const uint32_t button_exits[] = { 0x0E877D, 0x0EEA8A };
  snes_set_native_jump(s, 0x0EEA67, kaw_button_handler, "button_handler", 0, button_exits, 2);
  static const uint32_t fall_exits[] = { 0x0E8778, 0x0E877D };
  snes_set_native_jump(s, 0x0E890B, kaw_fall, "fall", 0, fall_exits, 2);
  snes_set_native(s, 0x0E8D29, kaw_move, "move", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E875F, kaw_update_objects, "update_objects", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EA257, kaw_follow_waypoint, "follow_waypoint", SNES_NATIVE_RTS | SNES_NATIVE_FLAGS_DEAD);
  snes_set_native(s, 0x0DF009, kaw_scroll_accumulators, "scroll_accumulators", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04B80A, kaw_grid_clear, "grid_clear", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04B915, kaw_grid_mark, "grid_mark", SNES_NATIVE_RTL | SNES_NATIVE_AXY_DEAD);
}
