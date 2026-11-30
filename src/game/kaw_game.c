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
  snes_set_native(s, 0x04D0C6, kaw_status_counts_setup, "status_counts_setup", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04CED4, kaw_status_icons, "status_icons", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9843, kaw_maybe_sparkle, "maybe_sparkle", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04C564, kaw_check_lists, "check_lists", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0E82CE, kaw_frame_timers, "frame_timers", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04C111, kaw_input_mode, "input_mode", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04C595, kaw_find_free_entry, "find_free_entry", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EBCB2, kaw_level_map_copy, "level_map_copy", SNES_NATIVE_RTL);
  static const uint32_t to_turn_at_edge[] = { 0x0EB309 };
  snes_set_native_jump(s, 0x0ED359, kaw_unit_idle, "unit_idle", 0, to_turn_at_edge, 1);
  snes_set_native(s, 0x0E94B1, kaw_near_special, "near_special", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0DE858, kaw_find_tile_pairs, "find_tile_pairs", SNES_NATIVE_RTS);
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
  snes_set_native_jump(s, 0x0E9A05, kaw_drop_fall, "drop_fall", SNES_NATIVE_FLAGS_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0ED124, kaw_tile_column_anim, "tile_column_anim", SNES_NATIVE_FLAGS_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0E9F54, kaw_unit_shoot, "unit_shoot", SNES_NATIVE_FLAGS_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0ED1F7, kaw_tile_run_anim, "tile_run_anim", SNES_NATIVE_FLAGS_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0E9A56, kaw_drop_splash, "drop_splash", SNES_NATIVE_FLAGS_DEAD, next_object, 1);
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
