/* Registry of translated functions. Each entry replaces the original routine at
 * that address; tests run them in verify mode against the original.
 *
 * Object handlers that end by going back to the dispatch loop (0E:877D, the
 * next object; 0E:8778, the object's secondary handler) are registered with
 * SNES_NATIVE_AXY_DEAD: A, X, Y and the flags are dead there. 877D loads Y
 * and X itself, 8778 loads X; no handler (primary or secondary) reads A, Y
 * (secondary) or a flag before writing it, and after the last object the
 * loop restores the flags (plp) and its callers read neither A nor X
 * (tools/analysis/liveness.py; docs/TRANSLATION.md, "Clean subsystems"). */
#include "kaw_game.h"
#include "kaw_level.h"

void kaw_install_natives(Snes *s) {
  kaw_level_install(s);                 /* (custom levels: docs/EDITOR.md) */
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
  snes_set_native(s, 0x0EB15A, kaw_trail_start, "trail_start", SNES_NATIVE_RTS);
  { static const uint32_t ex[] = { 0x0E877D };
    snes_set_native_jump(s, 0x0EB176, kaw_trail, "trail", SNES_NATIVE_AXY_DEAD, ex, 1); }
  snes_set_native(s, 0x04BE8C, kaw_mouse_pick, "mouse_pick", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0DE333, kaw_level_palette, "level_palette", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DEF9C, kaw_unit_blocks_init, "unit_blocks_init", SNES_NATIVE_RTL | SNES_NATIVE_AXY_DEAD);
  snes_set_native(s, 0x04B67D, kaw_screen_palette, "screen_palette", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04B6AE, kaw_screen_vram_address, "screen_vram_address", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04B75A, kaw_screen_jsl, "screen_jsl", SNES_NATIVE_RTS);
  snes_set_native_guard(s, 0x04B75A, kaw_screen_jsl_checkable);
  snes_set_native(s, 0x04B798, kaw_screen_call, "screen_call", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04B6C0, kaw_script_vram_copy, "script_vram_copy", SNES_NATIVE_RTS);
  static const uint32_t to_stream[] = { 0x0DF724 };   /* (0D:F724 streams over frames: original) */
  snes_set_native_jump(s, 0x0DF782, kaw_copy_to_buffer, "copy_to_buffer", 0, to_stream, 1);
  static const uint32_t stream_wait[] = { 0x0DF750 }, stream_end[] = { 0x0DF750, 0x0DF765 };
  snes_set_native_jump(s, 0x0DF724, kaw_stream_start, "stream_start", 0, stream_wait, 1);
  snes_set_native_jump(s, 0x0DF70E, kaw_unpack_stream, "unpack_stream", 0, stream_wait, 1);
  snes_set_native_jump(s, 0x0DF754, kaw_stream_next, "stream_next", 0, stream_end, 2);
  snes_set_native(s, 0x0DF79D, kaw_unpack, "unpack", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0DEA3C, kaw_level_attrs, "level_attrs", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DEB5C, kaw_unpack_2000, "unpack_2000", SNES_NATIVE_RTL);
  static const uint32_t gfx1[] = { 0x0DEB0A }, gfx2[] = { 0x0DEB1C }, gfx3[] = { 0x0DEB35 };
  snes_set_native_jump(s, 0x0DEAEE, kaw_level_gfx_1, "level_gfx_1", 0, gfx1, 1);
  snes_set_native_jump(s, 0x0DEB0D, kaw_level_gfx_2, "level_gfx_2", 0, gfx2, 1);
  snes_set_native_jump(s, 0x0DEB1F, kaw_level_gfx_3, "level_gfx_3", 0, gfx3, 1);
  snes_set_native(s, 0x0DEB38, kaw_level_gfx_4, "level_gfx_4", SNES_NATIVE_RTS);
  static const uint32_t ts_wait[] = { 0x0DEC0B }, ts_fade[] = { 0x0DEC0B, 0x0DEC2E };
  snes_set_native_jump(s, 0x0DEB84, kaw_text_screen, "text_screen", 0, ts_wait, 1);
  snes_set_native_jump(s, 0x0DEC0F, kaw_text_screen_fade, "text_screen_fade", 0, ts_fade, 2);
  snes_set_native(s, 0x0DEC32, kaw_text_screen_end, "text_screen_end", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EEE7B, kaw_scene_setup, "scene_setup", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04C33F, kaw_joypad_new, "joypad_new", SNES_NATIVE_RTS);
  snes_set_native_guard(s, 0x04C33F, kaw_joypad_new_guard);
  snes_set_native(s, 0x04C356, kaw_joypad, "joypad", SNES_NATIVE_RTS);
  snes_set_native_guard(s, 0x04C356, kaw_joypad_guard);
  snes_set_native(s, 0x04D200, kaw_select_valid_unit, "select_valid_unit", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04D221, kaw_select_next_unit, "select_next_unit", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04D255, kaw_nearest_unit, "nearest_unit", SNES_NATIVE_RTL);
  snes_set_native_steps(s, 0x04CBC1, kaw_table_jump_04, "table_jump_04", 0, 6);
  snes_set_native(s, 0x04CCD8, kaw_table_idle, "table_idle_04", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04CD68, kaw_table_idle, "table_idle_06", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EF192, kaw_boss_hold, "boss_hold", SNES_NATIVE_RTS | SNES_NATIVE_AXY_DEAD);   /* (bosses.c) */
  snes_set_native(s, 0x0ED32C, kaw_start_23c2, "start_23c2", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0ED41C, kaw_start_2a4c, "start_2a4c", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EB0A9, kaw_pair_b0a9, "pair_b0a9", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EB0C4, kaw_pair_b0c4, "pair_b0c4", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EA0D1, kaw_new_12b8, "new_12b8", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EC857, kaw_pieces_c857, "pieces_c857", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EA4F6, kaw_leave_troop, "leave_troop", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04BF8D, kaw_mouse_panel_click, "mouse_panel_click", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EC2BE, kaw_shooter_start, "shooter_start", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EF2F3, kaw_puff_near, "puff_near", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EF7F0, kaw_new_0444, "new_0444", SNES_NATIVE_RTS | SNES_NATIVE_AXY_DEAD);
  snes_set_native(s, 0x0EBC1C, kaw_panel_start, "panel_start", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DF65A, kaw_clear_move_bit7, "clear_move_bit7", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EEF68, kaw_menu_pointer_place, "menu_pointer_place", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EEF5C, kaw_new_11b8, "new_11b8", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04D5E5, kaw_sound_cmd4_once, "sound_cmd4_once", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04B646, kaw_screen_step, "screen_step", SNES_NATIVE_RTS);
  snes_set_native_guard(s, 0x04B646, kaw_screen_step_checkable);
  snes_set_native(s, 0x04B675, kaw_screen_end, "screen_end", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04B660, kaw_script_skip_a, "script_skip_a", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04B7F2, kaw_screen_return, "screen_return", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04B6EB, kaw_screen_poke8, "screen_poke8", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04B70C, kaw_screen_poke16, "screen_poke16", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04B702, kaw_screen_poke_end, "screen_poke_end8", SNES_NATIVE_RTS);
  snes_set_native_frame(s, 0x04B702, 1);
  snes_set_native(s, 0x04B721, kaw_screen_poke_end, "screen_poke_end16", SNES_NATIVE_RTS);
  snes_set_native_frame(s, 0x04B721, 1);
  snes_set_native(s, 0x0E9417, kaw_new_1438, "new_1438", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DF6EB, kaw_level_words_ff21, "level_words_ff21", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DF767, kaw_copy_long_45, "copy_long_45", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0DF636, kaw_level_title, "level_title", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0E8D44, kaw_leader_handover, "leader_handover", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE231, kaw_troop_new, "troop_new", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E8F74, kaw_piece, "piece", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04C7DE, kaw_unit_step, "unit_step", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EA09D, kaw_random_near, "random_near", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EF625, kaw_boss4_puff, "boss4_puff", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EA02D, kaw_burst_pieces, "burst_pieces", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EF1A6, kaw_boss_go_left, "boss_go_left", SNES_NATIVE_RTS | SNES_NATIVE_AXY_DEAD);
  snes_set_native(s, 0x0EF1DB, kaw_boss_go_right, "boss_go_right", SNES_NATIVE_RTS | SNES_NATIVE_AXY_DEAD);
  snes_set_native(s, 0x0EF6A0, kaw_boss_walk_left, "boss_walk_left", SNES_NATIVE_RTS | SNES_NATIVE_AXY_DEAD);
  snes_set_native(s, 0x0EF6EA, kaw_boss_walk_right, "boss_walk_right", SNES_NATIVE_RTS | SNES_NATIVE_AXY_DEAD);
  snes_set_native(s, 0x0EF731, kaw_boss_stop, "boss_stop", SNES_NATIVE_RTS | SNES_NATIVE_AXY_DEAD);
  snes_set_native(s, 0x0EFB47, kaw_spark, "spark", SNES_NATIVE_RTS);
  { static const uint32_t ex[] = { 0x0E877D };
    snes_set_native_jump(s, 0x0EA013, kaw_followed_countdown, "followed_countdown", SNES_NATIVE_AXY_DEAD, ex, 1); }
  { static const uint32_t ex[] = { 0x0EBC6C };
    snes_set_native_jump(s, 0x0EBC3B, kaw_level_display_start, "level_display_start", 0, ex, 1); }
  snes_set_native(s, 0x0EBC72, kaw_level_display_on, "level_display_on", SNES_NATIVE_RTL);
  kaw_copy_sound_data_install(s);
  snes_set_native(s, 0x04CCE5, kaw_list_upload_3, "list_upload_3", SNES_NATIVE_RTL);   /* (units.c) */
  snes_set_native(s, 0x04CD23, kaw_list_upload_2, "list_upload_2", SNES_NATIVE_RTL);
  snes_set_native_steps(s, 0x04CCD9, kaw_table_jump_06, "table_jump_06", 0, 6);
  snes_set_native(s, 0x0EE258, kaw_repeat_e2b0, "repeat_e2b0", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0FEB33, kaw_call_eb37, "call_eb37", SNES_NATIVE_RTL | SNES_NATIVE_AXY_DEAD);
  snes_set_native(s, 0x0EFCB1, kaw_call_fcb5, "call_fcb5", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0FF3E1, kaw_camera_map_address, "camera_map_address", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0E9360, kaw_scroll_values, "scroll_values", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E830B, kaw_leader_panel, "leader_panel", SNES_NATIVE_RTS);
  static const uint32_t load_wait[] = { 0x0DE3BA };
  snes_set_native_jump(s, 0x0DE35F, kaw_level_load_start, "level_load_start", 0, load_wait, 1);
  snes_set_native(s, 0x0DE473, kaw_level_load_end, "level_load_end", SNES_NATIVE_RTL);
  static const uint32_t fade_next[] = { 0x0DE3BA, 0x0DE3E1 }, map_next[] = { 0x0DE407 },
                        tiles_next[] = { 0x0DE428 }, tiles2_next[] = { 0x0DE447 };
  snes_set_native_jump(s, 0x0DE3BE, kaw_load_fade_in, "load_fade_in", 0, fade_next, 2);
  snes_set_native_jump(s, 0x0DE3E4, kaw_load_map, "load_map", 0, map_next, 1);
  snes_set_native_jump(s, 0x0DE40C, kaw_load_tiles, "load_tiles", 0, tiles_next, 1);
  snes_set_native_jump(s, 0x0DE42B, kaw_load_tiles_2, "load_tiles_2", 0, tiles2_next, 1);
  static const uint32_t fade_out[] = { 0x0DE459, 0x0DE467 }, fade_step[] = { 0x0DE469, 0x0DE473 };
  snes_set_native_jump(s, 0x0DE44B, kaw_fade_out_start, "fade_out_start", 0, fade_out, 2);
  snes_set_native_jump(s, 0x0DE46D, kaw_fade_out_step, "fade_out_step", 0, fade_step, 2);
  static const uint32_t to_e467[] = { 0x0DE467 };
  snes_set_native_jump(s, 0x0DE460, kaw_fade_out_1c, "fade_out_1c", 0, to_e467, 1);
  snes_set_native(s, 0x0DEF17, kaw_panel_blank_pictures, "panel_blank_pictures", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DEF4B, kaw_panel_boxes, "panel_boxes", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DE198, kaw_init_65cf, "init_65cf", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DE1B9, kaw_init_6559, "init_6559", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DE1C9, kaw_init_fb68, "init_fb68", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DE1E3, kaw_init_objects, "init_objects", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DE752, kaw_level_spawn_points, "level_spawn_points", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04D2C5, kaw_hdma_setup, "hdma_setup", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04D3C6, kaw_level_units, "level_units", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DEECA, kaw_panel_rebuild, "panel_rebuild", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DEC3C, kaw_text_upload, "text_upload", SNES_NATIVE_RTL);
  static const uint32_t before_eb5c[] = { 0x0DEC2E };
  snes_set_native_jump(s, 0x0DEC1B, kaw_scene_setup_grid, "scene_setup_grid", 0, before_eb5c, 1);
  snes_set_native(s, 0x0EE75F, kaw_clear_text, "clear_text", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EFCF4, kaw_level_objects, "level_objects", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EFCB5, kaw_camera_offset, "camera_offset", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E932E, kaw_troop_action, "troop_action", SNES_NATIVE_RTL);   /* (actions.c) */
  snes_set_native(s, 0x04C22A, kaw_input_frame, "input_frame", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04C15C, kaw_mouse_read, "mouse_read", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04C1D9, kaw_mouse_speed, "mouse_speed", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04C24F, kaw_demo_input, "demo_input", SNES_NATIVE_RTL);
  snes_set_native_frame(s, 0x04C24F, 1);
  snes_set_native_guard(s, 0x04C24F, kaw_demo_input_guard);
  snes_set_native(s, 0x04BD64, kaw_mouse_motion, "mouse_motion", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04BCEC, kaw_mouse_clamp, "mouse_clamp", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04BB06, kaw_mouse_level, "mouse_level", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04BB59, kaw_mouse_scroll, "mouse_scroll", SNES_NATIVE_RTL | SNES_NATIVE_ALWAYS);
  snes_set_native(s, 0x04BB5B, kaw_mouse_edge_scroll, "mouse_edge_scroll", SNES_NATIVE_RTL);
  snes_set_native_guard(s, 0x04BB5B, kaw_mouse_edge_scroll_guard);
  snes_set_native(s, 0x0ECB44, kaw_face_by_speed, "face_by_speed", SNES_NATIVE_RTS | SNES_NATIVE_A_DEAD | SNES_NATIVE_FLAGS_DEAD);
  snes_set_native(s, 0x0ECB58, kaw_knock, "knock", SNES_NATIVE_RTS | SNES_NATIVE_A_DEAD | SNES_NATIVE_FLAGS_DEAD);
  snes_set_native(s, 0x0ECA45, kaw_spark_at, "spark_at", SNES_NATIVE_RTS | SNES_NATIVE_A_DEAD | SNES_NATIVE_NZV_DEAD);
  snes_set_native(s, 0x0ECA1E, kaw_spark_and_knock, "spark_and_knock", SNES_NATIVE_RTS | SNES_NATIVE_A_DEAD | SNES_NATIVE_FLAGS_DEAD);
  snes_set_native(s, 0x0EC271, kaw_damage, "damage", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EC292, kaw_unit_note5, "unit_note5", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EC2A8, kaw_unit_note_m17, "unit_note_m17", SNES_NATIVE_RTS);
  {
    static const uint32_t next[] = { 0x0E877D };
    snes_set_native_jump(s, 0x0ECA8A, kaw_recover, "recover", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EC2E1, kaw_shooter, "shooter", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EBA9B, kaw_carried, "carried", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EBA38, kaw_hooked, "hooked", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0ED0EB, kaw_mover_start, "mover_start", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EC8C7, kaw_special_walk, "special_walk", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EC8FE, kaw_special_done, "special_done", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EB257, kaw_settle, "settle", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0ED2BB, kaw_count_to_d2e0, "count_to_d2e0", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0ED2E0, kaw_anim_to_a1f0, "anim_to_a1f0", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0ED345, kaw_anim_to_a1f0_short, "anim_to_a1f0_short", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EE38A, kaw_count_to_a1f0, "count_to_a1f0", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0E93F4, kaw_copy_speed_0771, "copy_speed_0771", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EBBDD, kaw_burst_to_8cba, "burst_to_8cba", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EB2F0, kaw_count_to_b199, "count_to_b199", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EB2CF, kaw_count_to_b2e0, "count_to_b2e0", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EB2E0, kaw_anim_then_free, "anim_then_free", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0E9E04, kaw_anim_then_free, "anim_then_free_9e04", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EA17E, kaw_blink_then_free, "blink_then_free", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0E9425, kaw_wait_near_special, "wait_near_special", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EC66D, kaw_wait_1e, "wait_1e", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0E8CBA, kaw_free_now, "free_now", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EEB89, kaw_set_6603_e973, "set_6603_e973", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EEBDC, kaw_set_6601_2cc, "set_6601_2cc", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EEBA9, kaw_set_menu_4e, "set_menu_4e", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EEBBA, kaw_set_menu_148, "set_menu_148", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EEBCB, kaw_set_menu_380, "set_menu_380", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EEC23, kaw_menu_back, "menu_back", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EECEA, kaw_set_6603_e973, "set_6603_e973_ecea", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EEB93, kaw_password_flip, "password_flip", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EEBED, kaw_option_down, "option_down", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EEC08, kaw_option_up, "option_up", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EECF7, kaw_password_check, "password_check", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EDBCB, kaw_anim_then_free, "anim_then_free_dbcb", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EA054, kaw_anim_then_free_y, "anim_then_free_a054", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0ECA7D, kaw_anim_then_free_y, "anim_then_free_ca7d", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EA08D, kaw_wander_then_free, "wander_then_free", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0ED4AC, kaw_break_up, "break_up", SNES_NATIVE_AXY_DEAD, next, 1);
  }
  {
    static const uint32_t next[] = { 0x0E877D }, next2[] = { 0x0E877D, 0x0E8778 };
    snes_set_native(s, 0x0EF30B, kaw_to_position_of, "to_position_of", SNES_NATIVE_RTS);
    snes_set_native(s, 0x0EF58C, kaw_critter_hit, "critter_hit", SNES_NATIVE_RTS);
    snes_set_native_jump(s, 0x0EF481, kaw_critter_roam, "critter_roam", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EF37B, kaw_boss4_held, "boss4_held", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EF3B3, kaw_boss4_carried, "boss4_carried", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EF406, kaw_critter_held, "critter_held", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EF440, kaw_critter_carried, "critter_carried", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EF52E, kaw_critter_fall, "critter_fall", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EF563, kaw_critter_knocked, "critter_knocked", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EF5A7, kaw_critter_gone, "critter_gone", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EF5B4, kaw_boss4_catch, "boss4_catch", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EF5E2, kaw_boss4_eat, "boss4_eat", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EF652, kaw_hammer, "hammer", SNES_NATIVE_AXY_DEAD, next2, 2);
    snes_set_native_jump(s, 0x0EF75F, kaw_hammer_left, "hammer_left", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EF79A, kaw_hammer_right, "hammer_right", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EF7D5, kaw_hammer_spawner, "hammer_spawner", SNES_NATIVE_AXY_DEAD, next2, 2);
    snes_set_native_jump(s, 0x0EFC6C, kaw_boss_parts, "boss_parts", SNES_NATIVE_AXY_DEAD, next2, 2);
    snes_set_native(s, 0x0EF05A, kaw_boss_script, "boss_script", SNES_NATIVE_RTS);
    snes_set_native(s, 0x0EF16B, kaw_part_palette, "part_palette", SNES_NATIVE_RTS);
    snes_set_native(s, 0x0EF158, kaw_boss4_palette, "boss4_palette", SNES_NATIVE_RTS);
    snes_set_native(s, 0x0EFECE, kaw_boss21_palette, "boss21_palette", SNES_NATIVE_RTS);
    snes_set_native_jump(s, 0x0EF144, kaw_boss4, "boss4", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EF80C, kaw_hammer_rise, "hammer_rise", SNES_NATIVE_AXY_DEAD, next2, 2);
    snes_set_native_jump(s, 0x0EF834, kaw_hammer_top, "hammer_top", SNES_NATIVE_AXY_DEAD, next2, 2);
    snes_set_native_jump(s, 0x0EF842, kaw_hammer_drop, "hammer_drop", SNES_NATIVE_AXY_DEAD, next2, 2);
    snes_set_native_jump(s, 0x0EF866, kaw_hammer_steam, "hammer_steam", SNES_NATIVE_AXY_DEAD, next2, 2);
    snes_set_native_jump(s, 0x0EFAEB, kaw_hammer_spark, "hammer_spark", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EFB20, kaw_hammer_hit, "hammer_hit", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EFE3B, kaw_boss21, "boss21", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EFEF9, kaw_boss21_gun, "boss21_gun", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native(s, 0x0EFF43, kaw_home_in, "home_in", SNES_NATIVE_RTS);
    snes_set_native_jump(s, 0x0EFF90, kaw_boss21_cycle, "boss21_cycle", SNES_NATIVE_AXY_DEAD, next, 1);
  }
  snes_set_native(s, 0x0EB9BE, kaw_shoot_chance, "shoot_chance", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EBA29, kaw_handler_d4ac, "handler_d4ac", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EB286, kaw_drop, "drop", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E95F3, kaw_burst_at, "burst_at", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E85A8, kaw_hit_anim, "hit_anim", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9FD8, kaw_die_anim, "die_anim", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EA061, kaw_spawn_offset, "spawn_offset", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EDB82, kaw_puff_below, "puff_below", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9BF6, kaw_type_palette, "type_palette", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EAFCD, kaw_effects, "effects", SNES_NATIVE_RTS | SNES_NATIVE_A_DEAD | SNES_NATIVE_FLAGS_DEAD);
  snes_set_native(s, 0x0EAFE7, kaw_turn_flag, "turn_flag", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9B87, kaw_effect_health, "effect_health", SNES_NATIVE_RTS | SNES_NATIVE_A_DEAD | SNES_NATIVE_FLAGS_DEAD);
  snes_set_native(s, 0x0E9BB9, kaw_effect_strength, "effect_strength", SNES_NATIVE_RTS | SNES_NATIVE_A_DEAD | SNES_NATIVE_FLAGS_DEAD);
  snes_set_native(s, 0x0EA136, kaw_start_dying, "start_dying", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EA128, kaw_die_blinking, "die_blinking", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9D32, kaw_kill, "kill", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EAA1F, kaw_troop_unit_at, "troop_unit_at", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EA549, kaw_exit_at_marker, "exit_at_marker", SNES_NATIVE_RTS | SNES_NATIVE_CV_DEAD);
  snes_set_native(s, 0x0BECEE, kaw_push_limit, "push_limit", SNES_NATIVE_RTL);
  {
    static const uint32_t next[] = { 0x0E877D };
    snes_set_native_jump(s, 0x0E85D1, kaw_action_done, "action_done", SNES_NATIVE_AXY_DEAD, next, 1);
  }
  {
    static const uint32_t to_edge[] = { 0x0EB309 };
    snes_set_native_jump(s, 0x0EB969, kaw_gunner, "gunner", SNES_NATIVE_FLAGS_DEAD, to_edge, 1);
  }
  {
  }
  snes_set_native(s, 0x04C636, kaw_assign_unit_type, "assign_unit_type", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04C4DB, kaw_joypad_y, "joypad_y", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04C055, kaw_turn_right, "turn_right", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04C09E, kaw_turn_left, "turn_left", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04C029, kaw_joypad_right, "joypad_right", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04C005, kaw_joypad_up, "joypad_up", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04C017, kaw_joypad_down, "joypad_down", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04BFD9, kaw_jl_left, "jl_left", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04BFDD, kaw_jl_right, "jl_right", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04BFE1, kaw_jl_up, "jl_up", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04BFE5, kaw_jl_down, "jl_down", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04BFE9, kaw_jl_up_left, "jl_up_left", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04BFF0, kaw_jl_up_right, "jl_up_right", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04BFF7, kaw_jl_down_left, "jl_down_left", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04BFFE, kaw_jl_down_right, "jl_down_right", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04BFC1, kaw_leader_stop, "leader_stop", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04C034, kaw_joypad_left, "joypad_left", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EBCF1, kaw_make_king, "make_king", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EB764, kaw_tiles_free, "tiles_free", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EB7E5, kaw_spawn_typed, "spawn_typed", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E8D67, kaw_unit_leave, "unit_leave", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EB38E, kaw_turn_round, "turn_round", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE272, kaw_group_alloc, "group_alloc", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04BF5B, kaw_find_unit_of_type, "find_unit_of_type", SNES_NATIVE_RTS);
  {
    static const uint32_t table_end[] = { 0x04CCD8 };
    snes_set_native_jump(s, 0x04CBCD, kaw_type_upload1, "type_upload1", 0, table_end, 1);
    snes_set_native_jump(s, 0x04CBFF, kaw_type_upload2, "type_upload2", 0, table_end, 1);
    snes_set_native_jump(s, 0x04CC35, kaw_type_upload3, "type_upload3", 0, table_end, 1);
    snes_set_native_jump(s, 0x04CC6B, kaw_type_upload4, "type_upload4", 0, table_end, 1);
    snes_set_native_jump(s, 0x04CCA1, kaw_type_upload5, "type_upload5", 0, table_end, 1);
  }
  snes_set_native(s, 0x0EBC7B, kaw_level_kind_setup, "level_kind_setup", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DE8ED, kaw_level_camera_setup, "level_camera_setup", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DE999, kaw_level_tables, "level_tables", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DEA62, kaw_level_events, "level_events", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DEAC1, kaw_unit_slots_init, "unit_slots_init", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DE578, kaw_panel_tables_init, "panel_tables_init", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DEC80, kaw_hdma_tables, "hdma_tables", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04B588, kaw_text_screen_setup, "text_screen_setup", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04B407, kaw_text_buffer_clear, "text_buffer_clear", SNES_NATIVE_RTS);
  static const uint32_t cutscene_wait[] = { 0x04B625 }, to_b646[] = { 0x04B646 }, ss_more[] = { 0x04B63C, 0x04B645 };
  snes_set_native_jump(s, 0x04B5B7, kaw_cutscene_hdma, "cutscene_hdma", 0, cutscene_wait, 1);
  snes_set_native(s, 0x04B629, kaw_cutscene_hdma_on, "cutscene_hdma_on", SNES_NATIVE_RTL);
  snes_set_native_jump(s, 0x04B633, kaw_screen_script, "screen_script", 0, to_b646, 1);
  snes_set_native_frame(s, 0x04B633, -2);
  snes_set_native_jump(s, 0x04B63C, kaw_screen_script_step, "screen_script_step", 0, to_b646, 1);
  snes_set_native_frame(s, 0x04B63C, -2);
  snes_set_native_jump(s, 0x04B63F, kaw_screen_script_more, "screen_script_more", 0, ss_more, 2);
  snes_set_native(s, 0x04B645, kaw_rtl_only, "rtl_after_call", SNES_NATIVE_RTL);
  static const uint32_t ua[] = { 0x0E930B, 0x0E930E }, to_930f[] = { 0x0E930F }, to_b633s[] = { 0x04B633 };
  snes_set_native_jump(s, 0x0E9302, kaw_unit_action_long, "unit_action_long", 0, ua, 2);
  snes_set_native_jump(s, 0x0E930B, kaw_unit_action_call, "unit_action_call", 0, to_930f, 1);
  snes_set_native_frame(s, 0x0E930B, -2);
  snes_set_native(s, 0x0E930E, kaw_rtl_only, "rtl_after_call", SNES_NATIVE_RTL);
  snes_set_native_jump(s, 0x0DEB79, kaw_screen_0264, "screen_0264", 0, to_b633s, 1);
  snes_set_native_frame(s, 0x0DEB79, -3);
  snes_set_native_jump(s, 0x0DE1AB, kaw_screen_0338, "screen_0338", 0, to_b633s, 1);
  snes_set_native_frame(s, 0x0DE1AB, -3);
  snes_set_native(s, 0x0DE1B8, kaw_rtl_only, "rtl_after_call", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EE4BA, kaw_scene_driver_end, "scene_driver_end", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DF04D, kaw_number_tiles, "number_tiles", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DF0E3, kaw_level_entry, "level_entry", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DF0F5, kaw_level_options, "level_options", SNES_NATIVE_RTL);
  {
    static const uint32_t next[] = { 0x0E877D };
    snes_set_native_jump(s, 0x0EB3CF, kaw_turning, "turning", SNES_NATIVE_AXY_DEAD, next, 1);
  }
  snes_set_native(s, 0x0EE598, kaw_script_step, "script_step", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE5F2, kaw_script_advance, "script_advance", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE5FC, kaw_script_pick, "script_pick", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE614, kaw_script_wait, "script_wait", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE62A, kaw_script_wait10, "script_wait10", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE659, kaw_script_leader_c034, "script_leader_c034", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE6CF, kaw_script_send, "script_send", SNES_NATIVE_RTS);
  { static const uint32_t to_9302[] = { 0x0E9302 };
    snes_set_native_jump(s, 0x0EE6FC, kaw_script_box, "script_box", 0, to_9302, 1);
    snes_set_native_frame(s, 0x0EE6FC, -3); }
  snes_set_native(s, 0x0EE709, kaw_script_box_end, "script_box_end", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0ED4E3, kaw_rts_only, "action_none", SNES_NATIVE_RTS);   /* (an rts in the action tables) */
  snes_set_native(s, 0x0E989D, kaw_spell_shot, "spell_shot", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9915, kaw_spell_above, "spell_above", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04C658, kaw_send_type, "send_type", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EE649, kaw_script_state2, "script_state2", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE651, kaw_script_state3, "script_state3", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE666, kaw_script_leader, "script_leader", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE710, kaw_script_text, "script_text", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE71E, kaw_script_credits_text, "script_credits_text", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE673, kaw_script_spawn_object, "script_spawn_object", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE677, kaw_script_spawn_unit, "script_spawn_unit", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0DF1E8, kaw_credits_text, "credits_text", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DF229, kaw_text_cell, "text_cell", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EE777, kaw_script_vblank, "script_vblank", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE78A, kaw_script_up, "script_up", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE7A8, kaw_script_down, "script_down", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE7C3, kaw_script_call, "script_call", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE7F0, kaw_script_return, "script_return", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE75B, kaw_clear_text_long, "clear_text_long", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EEF96, kaw_clear_text_long, "clear_text_long_2", SNES_NATIVE_RTL);   /* (the same jsr $e75f ; rtl) */
  snes_set_native(s, 0x0EE72C, kaw_script_routine, "script_routine", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EED7D, kaw_script_tally, "script_tally", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EEE5F, kaw_script_flag, "script_flag", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EEDA1, kaw_score_box, "score_box", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EEE34, kaw_score_to_zero, "score_to_zero", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EEE4D, kaw_score_up, "score_up", SNES_NATIVE_RTS);
  snes_set_native(s, 0x01FE97, kaw_level_tent, "level_tent", SNES_NATIVE_RTL);
  snes_set_native(s, 0x01FEF2, kaw_tile_addr_left, "tile_addr_left", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DF12E, kaw_options_texts, "options_texts", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DF0A9, kaw_number5, "number5", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EEAB9, kaw_script_operands, "script_operands", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EEAD2, kaw_menu_operands, "menu_operands", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE839, kaw_text, "text", SNES_NATIVE_RTL);
  {
    static const uint32_t menu_loop[] = { 0x0EEA9C };
    snes_set_native_jump(s, 0x0EEAEB, kaw_menu_text, "menu_text", 0, menu_loop, 1);
    snes_set_native_jump(s, 0x0EEAFB, kaw_menu_button, "menu_button", 0, menu_loop, 1);
    snes_set_native(s, 0x0EEA9C, kaw_menu_loop, "menu_loop", SNES_NATIVE_RTS);
  }
  snes_set_native(s, 0x0EBE11, kaw_hud_objects, "hud_objects", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EBEE0, kaw_pointer_objects, "pointer_objects", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04C87A, kaw_picture_copy, "picture_copy", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04C48D, kaw_joypad_actions, "joypad_actions", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04C5C7, kaw_camera_pick, "camera_pick", SNES_NATIVE_RTS);
  snes_set_native_guard(s, 0x04C48D, kaw_joypad_actions_guard);    /* B: a unit action waits for frames */
  snes_set_native(s, 0x04C4AA, kaw_joypad_after_action, "joypad_after_action", SNES_NATIVE_RTS);
  snes_set_native_guard(s, 0x04C4AA, kaw_joypad_after_action_guard);
  snes_set_native(s, 0x0EE974, kaw_menu_buttons, "menu_buttons", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EEF9A, kaw_menu_script_long, "menu_script_long", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EDF76, kaw_barrels_action_near, "barrels_action_near", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0ED0B8, kaw_boss21_attr_clear, "boss21_attr_clear", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0ED0E3, kaw_attr_clear, "attr_clear", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E86BD, kaw_object_step_8d67, "object_step_8d67", SNES_NATIVE_RTS);
  snes_set_native_guard(s, 0x04C5C7, kaw_joypad_guard);
  snes_set_native_guard(s, 0x04C22A, kaw_input_frame_guard);
  static const uint32_t first_wait[] = { 0x0E822F }, second_wait[] = { 0x0E8273, 0x0E828D };
  static const uint32_t loop_top[] = { 0x0E8219 };
  snes_set_native_jump(s, 0x0E81B4, kaw_gameplay_start, "gameplay_start", SNES_NATIVE_AXY_DEAD, loop_top, 1);
  snes_set_native_jump(s, 0x0E8219, kaw_gameplay_first_half, "gameplay_first_half", 0, first_wait, 1);
  snes_set_native_jump(s, 0x0E8236, kaw_gameplay_second_half, "gameplay_second_half", 0, second_wait, 2);
  snes_set_native_guard(s, 0x0E8236, kaw_input_frame_guard);
  snes_set_native_jump(s, 0x0E823A, kaw_gameplay_after_input, "gameplay_after_input", 0, second_wait, 2);
  snes_set_native_jump(s, 0x0E827A, kaw_gameplay_next_frame, "gameplay_next_frame", 0, first_wait, 1);
  static const uint32_t fade_out_next[] = { 0x0E828D, 0x0E82BD };
  snes_set_native_jump(s, 0x0E8294, kaw_gameplay_fade_out, "gameplay_fade_out", 0, fade_out_next, 2);
  snes_set_native(s, 0x0E82C4, kaw_gameplay_end, "gameplay_end", SNES_NATIVE_RTL);
  kaw_frame_waits_install(s);
  kaw_boot_install(s);
  kaw_glue_install(s);                              /* calls, jumps and returns between natives (glue.c) */                              /* every `lda $aa` wait loop (mainloop.c) */
  static const uint32_t menu_wait[] = { 0x0EE953, 0x0EE940 }, menu_next[] = { 0x0EE92B, 0x0EE96F };
  snes_set_native_jump(s, 0x0EE92F, kaw_menu_frame, "menu_frame", 0, menu_wait, 2);
  snes_set_native_jump(s, 0x0EE957, kaw_menu_after_vblank, "menu_after_vblank", 0, menu_next, 2);
  static const uint32_t menu_setup[] = { 0x0EE92B };
  snes_set_native_jump(s, 0x0EE8AF, kaw_menu_setup, "menu_setup", SNES_NATIVE_AXY_DEAD, menu_setup, 1);
  static const uint32_t pause_start[] = { 0x0E93B5, 0x0E93F3 }, pause_dim[] = { 0x0E93B5, 0x0E93C7 },
                        pause_input[] = { 0x0E93C7, 0x0E93DF }, pause_up[] = { 0x0E93EF, 0x0E93F3 };
  snes_set_native_jump(s, 0x0E93AA, kaw_pause_start, "pause_start", 0, pause_start, 2);
  snes_set_native_jump(s, 0x0E93BC, kaw_pause_dim, "pause_dim", 0, pause_dim, 2);
  snes_set_native_jump(s, 0x0E93CE, kaw_pause_input, "pause_input", 0, pause_input, 2);
  snes_set_native_jump(s, 0x0E93E6, kaw_pause_brighten, "pause_brighten", 0, pause_up, 2);
  static const uint32_t to_e92b[] = { 0x0EE92B }, to_93df[] = { 0x0E93DF };
  snes_set_native_jump(s, 0x0EE96F, kaw_menu_brighten, "menu_brighten", 0, to_e92b, 1);
  snes_set_native_jump(s, 0x0E93EF, kaw_pause_brighten_step, "pause_brighten_step", 0, to_93df, 1);
  static const uint32_t scene_wait1[] = { 0x0EE50D },
                        scene_wait2[] = { 0x0EE577, 0x0EE593 };
  static const uint32_t scene_first[] = { 0x0EE4FA }, scene_checks[] = { 0x0EE533 };
  snes_set_native_jump(s, 0x0EE4F0, kaw_scene_frame_start, "scene_frame_start", 0, scene_first, 1);
  snes_set_native_frame(s, 0x0EE4F0, -2);
  snes_set_native_jump(s, 0x0EE4D8, kaw_scene_start, "scene_start", 0, scene_first, 1);
  snes_set_native_frame(s, 0x0EE4D8, -2);
  snes_set_native(s, 0x0EE808, kaw_scene_screen, "scene_screen", SNES_NATIVE_RTS);
  static const uint32_t ending_exits[] = { 0x0EE41D, 0x0EE445 };
  snes_set_native_jump(s, 0x0EE3BD, kaw_ending_start, "ending_start", 0, ending_exits, 2);
  snes_set_native_jump(s, 0x0EE424, kaw_ending_next_frame, "ending_next_frame", 0, ending_exits, 2);
  static const uint32_t to_b419[] = { 0x04B419 }, to_b633[] = { 0x04B633 }, title_after[] = { 0x0EE4BA, 0x0EE465 };
  snes_set_native_jump(s, 0x0EE446, kaw_title_start, "title_start", 0, to_b419, 1);
  snes_set_native_frame(s, 0x0EE446, -3);
  snes_set_native_jump(s, 0x0EE45A, kaw_title_after, "title_after", 0, title_after, 2);
  static const uint32_t to_f0e3d[] = { 0x0DF0E3 }, to_fe97d[] = { 0x01FE97 }, to_80a1d[] = { 0x0E80A1 },
                        demo_end[] = { 0x0EE4BA, 0x0EE446 };
  snes_set_native_jump(s, 0x0EE465, kaw_title_demo, "title_demo", 0, to_f0e3d, 1);
  snes_set_native_frame(s, 0x0EE465, -3);
  snes_set_native_jump(s, 0x0EE492, kaw_title_demo_play, "title_demo_play", 0, to_fe97d, 1);
  snes_set_native_frame(s, 0x0EE492, -3);
  snes_set_native_jump(s, 0x0EE496, kaw_title_demo_screen, "title_demo_screen", 0, to_80a1d, 1);
  snes_set_native_frame(s, 0x0EE496, -2);
  snes_set_native_jump(s, 0x0EE499, kaw_title_demo_end, "title_demo_end", 0, demo_end, 2);
  snes_set_native_jump(s, 0x04B419, kaw_screen_script_run, "screen_script_run", 0, to_b633, 1);
  snes_set_native_frame(s, 0x04B419, -3);
  snes_set_native(s, 0x04B424, kaw_rtl_only, "rtl_b424", SNES_NATIVE_RTL);
  snes_set_native_jump(s, 0x0EE8A4, kaw_menu_script, "menu_script", 0, to_b633, 1);
  snes_set_native_frame(s, 0x0EE8A4, -3);
  static const uint32_t to_b5b7[] = { 0x04B5B7 };
  snes_set_native_jump(s, 0x04B425, kaw_screen_level_on, "screen_level_on", 0, to_b5b7, 1);
  snes_set_native_frame(s, 0x04B425, -3);
  snes_set_native(s, 0x04B43E, kaw_rts_only, "rts_after_call", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04B784, kaw_screen_jsl_end, "screen_jsl_end", SNES_NATIVE_RTS);
  snes_set_native_frame(s, 0x04B784, 5);
  snes_set_native(s, 0x04B746, kaw_screen_jsr_end, "screen_jsr_end", SNES_NATIVE_RTS);
  snes_set_native_frame(s, 0x04B746, 5);
  snes_set_native_steps(s, 0x04B729, kaw_screen_jsr, "screen_jsr", 0, 13);
  static const uint32_t to_b335[] = { 0x04B335 }, fade_down[] = { 0x04B331, 0x04B33F };
  snes_set_native_jump(s, 0x04B331, kaw_fade_down_start, "fade_down_start", 0, to_b335, 1);
  snes_set_native_jump(s, 0x04B339, kaw_fade_down_step, "fade_down_step", 0, fade_down, 2);
  snes_set_native(s, 0x04B33F, kaw_fade_down_end, "fade_down_end", SNES_NATIVE_RTL);
  static const uint32_t to_ec66[] = { 0x0DEC66 }, fade2[] = { 0x0DEC66, 0x0DEC73 };
  snes_set_native_jump(s, 0x0DEC64, kaw_fade_out2_start, "fade_out2_start", 0, to_ec66, 1);
  snes_set_native_jump(s, 0x0DEC6A, kaw_fade_out2_step, "fade_out2_step", 0, fade2, 2);
  snes_set_native(s, 0x0DEC73, kaw_fade_out2_end, "fade_out2_end", SNES_NATIVE_RTL);
  static const uint32_t to_bf95[] = { 0x0EBF95 }, to_bfa4[] = { 0x0EBFA4 }, to_c0a4[] = { 0x0EC0A4 }, to_c0ad[] = { 0x0EC0AD };
  snes_set_native_jump(s, 0x0EBF8F, kaw_sound_program_start, "sound_program_start", 0, to_bf95, 1);
  snes_set_native_frame(s, 0x0EBF8F, -1);
  snes_set_native_jump(s, 0x0EBFA1, kaw_sound_program_copy2, "sound_program_copy2", 0, to_bfa4, 1);
  snes_set_native_jump(s, 0x0EBFB0, kaw_sound_program_upload, "sound_program_upload", 0, to_c0a4, 1);
  snes_set_native_frame(s, 0x0EBFB0, -2);
  snes_set_native_jump(s, 0x0EC0A4, kaw_sound_upload_begin, "sound_upload_begin", 0, to_c0ad, 1);
  snes_set_native_frame(s, 0x0EC0A4, -1);
  snes_set_native(s, 0x0EBFBE, kaw_sound_program_end, "sound_program_end", SNES_NATIVE_RTS);
  snes_set_native_frame(s, 0x0EBFBE, 1);
  snes_set_native_jump(s, 0x04B3AE, kaw_score_screen, "score_screen", 0, to_b419, 1);
  snes_set_native_frame(s, 0x04B3AE, -3);
  snes_set_native_jump(s, 0x04B3F5, kaw_screen_023a, "screen_023a", 0, to_b419, 1);
  snes_set_native_frame(s, 0x04B3F5, -3);
  static const uint32_t rtls[] = { 0x04B3CE, 0x04B3E8, 0x04B3F4, 0x04B406, 0x0EE597 };
  for (int i = 0; i < 5; i++) snes_set_native(s, rtls[i], kaw_rtl_only, "rtl_after_call", SNES_NATIVE_RTL);
  static const uint32_t to_b517[] = { 0x04B517 }, to_e594[] = { 0x0EE594 }, to_e598[] = { 0x0EE598 },
                        to_b51d[] = { 0x04B51D }, fs_next[] = { 0x04B517, 0x04B576 };
  snes_set_native_jump(s, 0x04B4CB, kaw_frame_script_0776, "frame_script_0776", 0, to_b517, 1);
  snes_set_native_frame(s, 0x04B4CB, -2);
  snes_set_native_jump(s, 0x04B4DF, kaw_frame_script_0782, "frame_script_0782", 0, to_b517, 1);
  snes_set_native_frame(s, 0x04B4DF, -2);
  snes_set_native(s, 0x04B4DE, kaw_rts_only, "rts_after_call", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04B4F2, kaw_rts_only, "rts_after_call", SNES_NATIVE_RTS);
  snes_set_native_jump(s, 0x04B517, kaw_frame_script_step, "frame_script_step", 0, to_e594, 1);
  snes_set_native_frame(s, 0x04B517, -3);
  snes_set_native_jump(s, 0x0EE594, kaw_script_step_long, "script_step_long", 0, to_e598, 1);
  snes_set_native_frame(s, 0x0EE594, -2);
  snes_set_native_jump(s, 0x04B51B, kaw_frame_script_wait, "frame_script_wait", 0, to_b51d, 1);
  snes_set_native_jump(s, 0x04B524, kaw_frame_script_next, "frame_script_next", 0, fs_next, 2);
  snes_set_native(s, 0x04B576, kaw_frame_script_end, "frame_script_end", SNES_NATIVE_RTS);
  {
    static const uint32_t to_b541[] = { 0x04B541 }, to_b549[] = { 0x04B549 }, ss_next[] = { 0x04B543, 0x04B576 };
    static const struct { uint32_t at; SnesNativeFn fn; const char *name; } sc[] = {
      { 0x04B43F, kaw_scroll_script_05d0, "scroll_script_05d0" }, { 0x04B453, kaw_scroll_script_05dc, "scroll_script_05dc" }, { 0x04B467, kaw_scroll_script_0620, "scroll_script_0620" },
      { 0x04B47B, kaw_scroll_script_06d6, "scroll_script_06d6" }, { 0x04B48F, kaw_scroll_script_06e6, "scroll_script_06e6" } };
    for (int i = 0; i < 5; i++) {
      snes_set_native_jump(s, sc[i].at, sc[i].fn, sc[i].name, 0, to_b541, 1);
      snes_set_native_frame(s, sc[i].at, -2);
      snes_set_native(s, sc[i].at + 0x13, kaw_rts_only, "rts_after_call", SNES_NATIVE_RTS);
    }
    snes_set_native_jump(s, 0x04B541, kaw_scroll_script_start, "scroll_script_start", 0, to_e594, 1);
    snes_set_native_frame(s, 0x04B541, -3);
    snes_set_native_jump(s, 0x04B543, kaw_scroll_script_step, "scroll_script_step", 0, to_e594, 1);
    snes_set_native_frame(s, 0x04B543, -3);
    snes_set_native_jump(s, 0x04B547, kaw_scroll_script_wait, "scroll_script_wait", 0, to_b549, 1);
    snes_set_native_jump(s, 0x04B550, kaw_scroll_script_next, "scroll_script_next", 0, ss_next, 2);
    snes_set_native(s, 0x0EE897, kaw_text_upload_later, "text_upload_later", SNES_NATIVE_RTL);
    snes_set_native(s, 0x0DEE73, kaw_option_digits, "option_digits", SNES_NATIVE_RTL);
    snes_set_native(s, 0x0EED74, kaw_option_digits_near, "option_digits_near", SNES_NATIVE_RTS);
  }
  snes_set_native_jump(s, 0x0EE4FA, kaw_scene_first_half, "scene_first_half", 0, scene_wait1, 1);
  snes_set_native_jump(s, 0x0EE514, kaw_scene_second_half, "scene_second_half", 0, scene_checks, 1);
  snes_set_native_frame(s, 0x0EE514, 2);
  snes_set_native_jump(s, 0x0EE533, kaw_scene_checks, "scene_checks", 0, scene_wait2, 2);
  snes_set_native_jump(s, 0x0EE57E, kaw_scene_next_frame, "scene_next_frame", 0, scene_first, 1);
  snes_set_native_frame(s, 0x0EE57E, -2);
  {
    static const uint32_t to_eac1[] = { 0x0DEAC1 }, to_e446[] = { 0x0EE446 }, to_fe97[] = { 0x01FE97 },
                          to_e8a4[] = { 0x0EE8A4 }, to_f0e3[] = { 0x0DF0E3 }, to_e1b9[] = { 0x0DE1B9 },
                          to_80a1[] = { 0x0E80A1 }, to_b419m[] = { 0x04B419 }, won[] = { 0x0E8148, 0x0E8170 },
                          to_b3ae[] = { 0x04B3AE }, after_score[] = { 0x0E804E, 0x0E8155 },
                          to_ef82[] = { 0x0EEF82 }, to_ef84[] = { 0x0EEF84 }, to_8066[] = { 0x0E8066 },
                          won_level[] = { 0x0E811B, 0x0E8107, 0x0E80CE }, won_training[] = { 0x04B38A, 0x04B39C },
                          to_8128[] = { 0x0E8128 }, to_8184[] = { 0x0E8184 }, to_806a[] = { 0x0E806A };
    static const struct { uint32_t at; SnesNativeFn fn; const char *name; const uint32_t *to; int n, frame; } m[] = {
      { 0x0E804E, kaw_main_new_game, "main_new_game", to_eac1, 1, -3 },
      { 0x0E805D, kaw_main_title, "main_title", to_e446, 1, -3 },
      { 0x0E8061, kaw_main_after_title, "main_after_title", to_8066, 1, 0 },
      { 0x0E8066, kaw_main_play, "main_play", to_fe97, 1, -3 },
      { 0x0E806A, kaw_main_menu, "main_menu", to_e8a4, 1, -3 },
      { 0x0E8079, kaw_main_call_f0e3, "main_call_f0e3", to_f0e3, 1, -3 },
      { 0x0E807D, kaw_main_call_e1b9, "main_call_e1b9", to_e1b9, 1, -3 },
      { 0x0E8081, kaw_main_level, "main_level", to_80a1, 1, -2 },
      { 0x0E80A1, kaw_main_level_screen, "main_level_screen", to_b419m, 1, -3 },
      { 0x0E8141, kaw_main_won, "main_won", won, 2, 0 },
      { 0x0E8148, kaw_main_score, "main_score", to_b3ae, 1, -3 },
      { 0x0E814C, kaw_main_after_score, "main_after_score", after_score, 2, 0 },
      { 0x0E80C0, kaw_won_level, "won_level", won_level, 3, 0 },
      { 0x0E80D2, kaw_won_score, "won_score", to_e8a4, 1, -3 },
      { 0x0E8107, kaw_won_training, "won_training", won_training, 2, -3 },
      { 0x0E8123, kaw_won_last, "won_last", to_8128, 1, 0 },
      { 0x0E817F, kaw_outcome_restart, "outcome_restart", to_8184, 1, 0 },
      { 0x0E818C, kaw_outcome_restart_end, "outcome_restart_end", to_806a, 1, 0 },
      { 0x04B353, kaw_screen_level_end, "screen_level_end", to_b419m, 1, -3 },
      { 0x04B37A, kaw_screen_004c, "screen_004c", to_b419m, 1, -3 },
      { 0x04B38A, kaw_screen_00cc, "screen_00cc", to_b419m, 1, -3 },
      { 0x04B39C, kaw_screen_00da, "screen_00da", to_b419m, 1, -3 },
      { 0x0EE3A8, kaw_screen_05fe, "screen_05fe", to_b419m, 1, -3 },
      { 0x0EEF9E, kaw_wait3_long, "wait3_long", to_ef82, 1, -2 },
      { 0x0EEF82, kaw_wait3_start, "wait3_start", to_ef84, 1, 0 },
    };
    for (size_t i = 0; i < sizeof m / sizeof m[0]; i++) {
      snes_set_native_jump(s, m[i].at, m[i].fn, m[i].name, 0, m[i].to, m[i].n);
      if (m[i].frame) snes_set_native_frame(s, m[i].at, m[i].frame);
    }
    snes_set_native_steps(s, 0x0E8091, kaw_main_outcome, "main_outcome", 0, 7);
    snes_set_native(s, 0x0E80BF, kaw_rts_only, "rts_after_call", SNES_NATIVE_RTS);
    static const uint32_t won_rtls[] = { 0x04B36D, 0x04B379, 0x04B389, 0x04B39B, 0x04B3AD, 0x0EE3BC };
    for (int i = 0; i < 6; i++) snes_set_native(s, won_rtls[i], kaw_rtl_only, "rtl_after_call", SNES_NATIVE_RTL);
    snes_set_native(s, 0x0EEFA1, kaw_rtl_only, "rtl_after_call", SNES_NATIVE_RTL);
    snes_set_native(s, 0x0EEF8B, kaw_wait3_end, "wait3_end", SNES_NATIVE_RTS);
  }
  snes_set_native(s, 0x0E84F3, kaw_frame_counters, "frame_counters", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E84E4, kaw_pointer_to_box, "pointer_to_box", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04C111, kaw_input_mode, "input_mode", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04C595, kaw_find_free_entry, "find_free_entry", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE2B0, kaw_make_unit, "make_unit", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9014, kaw_spawn_units, "spawn_units", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EBCB2, kaw_level_map_copy, "level_map_copy", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EDBD8, kaw_map_put, "map_put", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0DF66E, kaw_tiles_ahead, "tiles_ahead", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DE68B, kaw_find_doors, "find_doors", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DF5C4, kaw_map_offset, "map_offset", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DF547, kaw_blink_tiles, "blink_tiles", SNES_NATIVE_RTL);
  static const uint32_t to_turn_at_edge[] = { 0x0EB309 };
  snes_set_native_jump(s, 0x0ED359, kaw_unit_idle, "unit_idle", 0, to_turn_at_edge, 1);
  snes_set_native_jump(s, 0x0EB896, kaw_unit_fire, "unit_fire", 0, to_turn_at_edge, 1);
  snes_set_native(s, 0x0EB92A, kaw_spawn_puff, "spawn_puff", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EC005, kaw_sound_at, "sound_at", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EBFDC, kaw_sound_effect, "sound_effect", SNES_NATIVE_RTS);
  snes_set_native_guard(s, 0x0EBFDC, kaw_sound_effect_checkable);
  snes_set_native(s, 0x0EC09E, kaw_sound_effect_long, "sound_effect_long", SNES_NATIVE_RTL);
  snes_set_native_guard(s, 0x0EC09E, kaw_sound_effect_checkable);
  static const uint32_t up_bbaa[] = { 0x0EC0AD, 0x0EC0FE }, up_byte[] = { 0x0EC0C5, 0x0EC0D5 },
                        up_block[] = { 0x0EC0D5, 0x0EC0FE }, up_head[] = { 0x0EC0FE, 0x0EC0C5, 0x0EC0D5, 0x0EC105 };
  snes_set_native_jump(s, 0x0EC0AD, kaw_sound_upload, "upload_start", 0, up_bbaa, 2);
  snes_set_native_jump(s, 0x0EC0C5, kaw_sound_upload, "upload_byte", 0, up_byte, 2);
  snes_set_native_jump(s, 0x0EC0D5, kaw_sound_upload, "upload_block", 0, up_block, 2);
  snes_set_native_jump(s, 0x0EC0FE, kaw_sound_upload, "upload_header", 0, up_head, 4);
  for (int i = 0; i < 4; i++)
    snes_set_native_guard(s, (const uint32_t[]){ 0x0EC0AD, 0x0EC0C5, 0x0EC0D5, 0x0EC0FE }[i], kaw_sound_upload_ready);
  snes_set_native(s, 0x0E94B1, kaw_near_special, "near_special", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0DE858, kaw_find_tile_pairs, "find_tile_pairs", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EBD56, kaw_spawn, "spawn", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0FEB37, kaw_camera_follow, "camera_follow", SNES_NATIVE_RTS | SNES_NATIVE_AXY_DEAD);
  snes_set_native(s, 0x0DF2A8, kaw_grid_walk, "grid_walk", SNES_NATIVE_RTL | SNES_NATIVE_FLAGS_DEAD);
  snes_set_native(s, 0x0E9379, kaw_random, "random", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9375, kaw_random_long, "random_long", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EC107, kaw_collide, "collide", SNES_NATIVE_RTL | SNES_NATIVE_C_ONLY);
  snes_set_native(s, 0x0EC22F, kaw_pair_handler, "pair_handler", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EC24A, kaw_collision_swap, "collision_swap", SNES_NATIVE_RTS);
  static const uint32_t handler_exits[] = { 0x0E8778, 0x0E878A };
  snes_set_native_jump(s, 0x0EA1F0, kaw_unit_walk, "unit_walk", SNES_NATIVE_AXY_DEAD, handler_exits, 2);
  snes_set_native_jump(s, 0x0ED491, kaw_triple_sparkle, "triple_sparkle", 0, handler_exits, 1);
  static const uint32_t next_object[] = { 0x0E877D };
  snes_set_native_jump(s, 0x0E8CC3, kaw_fall_stop, "fall_stop", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native(s, 0x0E9C94, kaw_burst_death, "burst_death", SNES_NATIVE_RTS);
  snes_set_native_jump(s, 0x0E9CAA, kaw_burst_pieces8, "burst_pieces8", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0E9D1A, kaw_piece_sparkles, "piece_sparkles", SNES_NATIVE_AXY_DEAD, next_object, 1);
  {
    static const uint32_t via_1c[] = { 0x0E8778 }, both[] = { 0x0E877D, 0x0E8778 };
    snes_set_native_jump(s, 0x0EF20D, kaw_boss_smoke, "boss_smoke", SNES_NATIVE_AXY_DEAD, via_1c, 1);
    snes_set_native_jump(s, 0x0EF322, kaw_part_smoke, "part_smoke", SNES_NATIVE_AXY_DEAD, via_1c, 1);
    snes_set_native_jump(s, 0x0EFC16, kaw_smoke, "smoke", SNES_NATIVE_AXY_DEAD, both, 2);
  }
  snes_set_native_jump(s, 0x0E9C48, kaw_spell_cloud_step, "spell_cloud_step", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0EA993, kaw_pipe_wait, "pipe_wait", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0EAA7F, kaw_pipe_enter, "pipe_enter", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0EAADB, kaw_pipe_leave, "pipe_leave", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0EA703, kaw_snake_wait, "snake_wait", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0EA786, kaw_snake_ride, "snake_ride", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0EB0FB, kaw_held_object, "held_object", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0E957B, kaw_cast_after, "cast_after", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0E95B6, kaw_cast_appear, "cast_appear", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0E95CF, kaw_cast_resume, "cast_resume", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0EB309, kaw_turn_at_edge, "turn_at_edge", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0E88BA, kaw_fly, "fly", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0EE98E, kaw_pointer_handler, "pointer_handler", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0E9A05, kaw_drop_fall, "drop_fall", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0ED124, kaw_tile_column_anim, "tile_column_anim", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0E9F54, kaw_unit_shoot, "unit_shoot", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0E9F07, kaw_unit_ready_shoot, "unit_ready_shoot", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0E95E3, kaw_free_when_done, "free_when_done", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0E9698, kaw_free_when_done2, "free_when_done2", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0EDA38, kaw_block_draw, "block_draw", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0EDAD5, kaw_tent_draw, "tent_draw", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0EBB2F, kaw_roll, "roll", SNES_NATIVE_AXY_DEAD, next_object, 1);
  static const uint32_t to_fall[] = { 0x0E890B };
  snes_set_native_jump(s, 0x0E8F3A, kaw_spark_fall, "spark_fall", 0, to_fall, 1);
  snes_set_native_jump(s, 0x0E8EF0, kaw_spark_fall2, "spark_fall2", 0, to_fall, 1);
  snes_set_native_jump(s, 0x0E9E73, kaw_unit_recover, "unit_recover", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0E9E42, kaw_unit_pause_chance, "unit_pause_chance", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native(s, 0x0E9E14, kaw_unit_knocked, "unit_knocked", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E8C48, kaw_fire_spread, "fire_spread", SNES_NATIVE_RTS);
  snes_set_native_jump(s, 0x0E8AFE, kaw_fire, "fire", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0E87F5, kaw_climb, "climb", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0ED39F, kaw_idle_anim, "idle_anim", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0EB070, kaw_unit_action_end, "unit_action_end", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0EB199, kaw_random_spot, "random_spot", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0EB637, kaw_drift, "drift", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0EB65D, kaw_landed, "landed", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0EB6D8, kaw_respawn_wait, "respawn_wait", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0EAFFD, kaw_unit_wander, "unit_wander", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0E99C3, kaw_maybe_appear, "maybe_appear", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0EBB03, kaw_bob_start, "bob_start", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0EBB0F, kaw_bob, "bob", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0EC358, kaw_countdown_parts, "countdown_parts", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native(s, 0x0EB856, kaw_drip_setup, "drip_setup", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EB87A, kaw_drip_spawn, "drip_spawn", SNES_NATIVE_RTS);
  snes_set_native_jump(s, 0x0EB81A, kaw_drip, "drip", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0ED435, kaw_unit_throw, "unit_throw", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0E91A1, kaw_tile_watch, "tile_watch", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0E946C, kaw_special_meets, "special_meets", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0E94F9, kaw_special_waits, "special_waits", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0EB948, kaw_rise, "rise", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0EBA31, kaw_grid_walk_handler, "grid_walk_handler", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0E9211, kaw_blink_handler, "blink_handler", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0E9638, kaw_sparks, "sparks", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0ED1F7, kaw_tile_run_anim, "tile_run_anim", SNES_NATIVE_AXY_DEAD, next_object, 1);
  snes_set_native_jump(s, 0x0E9A56, kaw_drop_splash, "drop_splash", SNES_NATIVE_AXY_DEAD, next_object, 1);
  static const uint32_t fall_ground_exits[] = { 0x0E877D, 0x0EB65D };
  snes_set_native_jump(s, 0x0EB3EC, kaw_fall_to_ground, "fall_to_ground", SNES_NATIVE_FLAGS_DEAD, fall_ground_exits, 2);
  snes_set_native_steps(s, 0x0E8778, kaw_run_handler2, "run_handler2", 0, 2);
  snes_set_native_jump(s, 0x0E878A, kaw_object_done, "object_done", SNES_NATIVE_AXY_DEAD, next_object, 1);
  static const uint32_t vblank_end[] = { 0x00802E }, vblank_next[] = { 0x008344 };
  snes_set_native(s, 0x02DD24, kaw_boot_init, "boot_init", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0084B3, kaw_bg3_window, "bg3_window", SNES_NATIVE_RTL);
  static const uint32_t vblank_sprites_at[] = { 0x00827D };
  snes_set_native_jump(s, 0x008074, kaw_vblank_level_first, "vblank_level_first", SNES_NATIVE_AXY_DEAD, vblank_sprites_at, 1);
  snes_set_native_jump(s, 0x00827D, kaw_vblank_sprites, "vblank_sprites", SNES_NATIVE_AXY_DEAD, vblank_end, 1);
  snes_set_native_jump(s, 0x0080A7, kaw_vblank_text, "vblank_text", SNES_NATIVE_AXY_DEAD, vblank_end, 1);
  snes_set_native_jump(s, 0x0080DB, kaw_vblank_level, "vblank_level", SNES_NATIVE_AXY_DEAD, vblank_end, 1);
  snes_set_native_jump(s, 0x0082D0, kaw_vblank_stream, "vblank_stream", SNES_NATIVE_AXY_DEAD, vblank_next, 1);
  snes_set_native_jump(s, 0x0083A9, kaw_vblank_hud, "vblank_hud", SNES_NATIVE_AXY_DEAD, vblank_end, 1);
  static const uint32_t to_805a[] = { 0x00805A }, to_802e[] = { 0x00802E }, to_8074[] = { 0x008074 };
  static const uint32_t joy1[] = { 0x008030, 0x008038 }, joy2[] = { 0x00805A, 0x008062 };
  snes_set_native_jump(s, 0x008030, kaw_joy_wait, "joy_wait", 0, joy1, 2);
  snes_set_native_guard(s, 0x008030, kaw_joy_wait_last);
  snes_set_native_jump(s, 0x00805A, kaw_joy_wait, "joy_wait", 0, joy2, 2);
  snes_set_native_guard(s, 0x00805A, kaw_joy_wait_last);
  snes_set_native_jump(s, 0x008051, kaw_vblank_plain, "vblank_plain", 0, to_805a, 1);
  snes_set_native_jump(s, 0x008062, kaw_vblank_plain_end, "vblank_plain_end", 0, to_802e, 1);
  snes_set_native_jump(s, 0x00806A, kaw_vblank_level_start, "vblank_level_start", 0, to_8074, 1);
  snes_set_native_steps(s, 0x00801E, kaw_nmi_entry, "nmi_entry", 0, 11);
  snes_set_native_steps(s, 0x008045, kaw_nmi_level, "nmi_level", 0, 4);
  snes_set_native_steps(s, 0x008038, kaw_nmi_exit, "nmi_exit", 0, 9);
  snes_set_native_steps(s, 0x00802E, kaw_nmi_end, "nmi_end", 0, 1);
  snes_set_native_steps(s, 0x008344, kaw_vblank_job, "vblank_job", 0, 1);
  snes_set_native_jump(s, 0x008347, kaw_vblank_upload03, "vblank_upload03", SNES_NATIVE_AXY_DEAD, vblank_end, 1);
  snes_set_native_jump(s, 0x008377, kaw_vblank_upload6000, "vblank_upload6000", SNES_NATIVE_AXY_DEAD, vblank_end, 1);
  static const uint32_t button_exits[] = { 0x0E877D, 0x0EEA8A };
  snes_set_native_jump(s, 0x0EEA67, kaw_button_handler, "button_handler", 0, button_exits, 2);
  static const uint32_t fall_exits[] = { 0x0E8778, 0x0E877D };
  snes_set_native_jump(s, 0x0E890B, kaw_fall, "fall", SNES_NATIVE_AXY_DEAD, fall_exits, 2);
  snes_set_native(s, 0x0E8D29, kaw_move, "move", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E875F, kaw_update_objects, "update_objects", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EA257, kaw_follow_waypoint, "follow_waypoint", SNES_NATIVE_RTS | SNES_NATIVE_AXY_DEAD);
  snes_set_native(s, 0x0DF009, kaw_scroll_accumulators, "scroll_accumulators", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04B80A, kaw_grid_clear, "grid_clear", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04B915, kaw_grid_mark, "grid_mark", SNES_NATIVE_RTL | SNES_NATIVE_AXY_DEAD);
  /* the units' actions (actions.c) */
  snes_set_native(s, 0x0EE213, kaw_map_addr_rts, "map_addr", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE20F, kaw_map_addr_rtl, "map_addr_long", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0BED44, kaw_test_hazards, "test_hazards", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0BEDA5, kaw_test_walls, "test_walls", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0BEE03, kaw_test_door, "test_door", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0BEE43, kaw_test_ground, "test_ground", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0BEEB7, kaw_test_ladder, "test_ladder", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0BEF66, kaw_test_ahead, "test_ahead", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0E930F, kaw_box_action, "box_action", SNES_NATIVE_RTS);
  snes_set_native_guard(s, 0x0E930F, kaw_box_action_checkable);
  snes_set_native(s, 0x0ED5AC, kaw_troop_unit, "troop_unit", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0ED5BD, kaw_catapult_start_near, "catapult_start_near", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0ED59F, kaw_action_clear_rts, "action_clear", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0ED59B, kaw_action_clear_rtl, "action_clear_long", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EE16B, kaw_troop_workers, "troop_workers", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EE19B, kaw_troop_gathered_rts, "troop_gathered", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE197, kaw_troop_gathered_rtl, "troop_gathered_long", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EE1D9, kaw_troop_take_rts, "troop_take", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE1D5, kaw_troop_take_rtl, "troop_take_long", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EE13C, kaw_troop_release_follower, "troop_release_follower", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EDA1E, kaw_spawn_pole, "spawn_pole", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EDA24, kaw_spawn_tent, "spawn_tent", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04D5FD, kaw_spawn_tent_here, "spawn_tent_here", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EE08E, kaw_spawn_piece_rts, "spawn_piece", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EE08A, kaw_spawn_piece_rtl, "spawn_piece_long", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DF7A6, kaw_catapult_start, "catapult_start", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DF8C9, kaw_pole_here, "pole_here", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0DF7F0, kaw_tent_action, "tent_action", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DF8F7, kaw_ram_action, "ram_action", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DF964, kaw_barrels_action, "barrels_action", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DF9AB, kaw_ladder_action, "ladder_action", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DFA80, kaw_catapult_init, "catapult_init", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DFAD9, kaw_tent_moved, "tent_moved", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DFB11, kaw_barrel_init, "barrel_init", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0DFB91, kaw_ram_part, "ram_part", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EDF67, kaw_map_copy_put, "map_copy_put", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0EDECE, kaw_door_open, "door_open", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0ED542, kaw_walk_towards, "walk_towards", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0DFA5C, kaw_unit_drop_out, "unit_drop_out", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0ED56E, kaw_ram_troop_home, "ram_troop_home", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E854C, kaw_archers_attack, "archers_attack", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E852B, kaw_archers_low, "archers_low", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E8536, kaw_archers_mid, "archers_mid", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E8541, kaw_archers_high, "archers_high", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E8FAC, kaw_spawn_arrow, "spawn_arrow", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E850C, kaw_king_give_up, "king_give_up", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9218, kaw_guard_action, "guard_action", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E923A, kaw_king_spell_1, "king_spell_1", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9248, kaw_king_spell_2, "king_spell_2", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9256, kaw_king_spell_3, "king_spell_3", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9264, kaw_king_spell_4, "king_spell_4", SNES_NATIVE_RTS);
  snes_set_native(s, 0x04D60A, kaw_place_block, "place_block", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0EC39B, kaw_camera_mode3_done, "camera_mode3_done", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E8ACE, kaw_camera_mode3_done, "camera_mode3_done_8ace", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E8641, kaw_class4_action, "class4_action", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E86EF, kaw_drop_bomb, "drop_bomb", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E8EDF, kaw_debris, "debris", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9550, kaw_cast_start, "cast_start", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9A66, kaw_cast, "cast", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9940, kaw_cast_0, "cast_0", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9AD2, kaw_cast_2, "cast_2", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9ABB, kaw_cast_4, "cast_4", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9C16, kaw_cast_10, "cast_10", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9980, kaw_cast_12, "cast_12", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9894, kaw_cast_14, "cast_14", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E990C, kaw_cast_16, "cast_16", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E98E6, kaw_cast_18, "cast_18", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9ADB, kaw_spell_strength, "spell_strength", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E994E, kaw_spell_heal, "spell_heal", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9AC4, kaw_spell_protect, "spell_protect", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E98EF, kaw_spell_kill, "spell_kill", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9989, kaw_spell_halve, "spell_halve", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E9C1F, kaw_spell_cloud, "spell_cloud", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0ED4E4, kaw_action_home, "action_home", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0ED75A, kaw_catapult_troop, "catapult_troop", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0ED73D, kaw_work_anim, "work_anim", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0ED735, kaw_work_anim_drawn, "work_anim_drawn", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0ED731, kaw_work_anim_long, "work_anim_long", SNES_NATIVE_RTL);
  {
    static const uint32_t next[] = { 0x0E877D };
    snes_set_native_jump(s, 0x0ED5C2, kaw_catapult_wait, "catapult_wait", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0ED639, kaw_catapult_make, "catapult_make", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EDC5C, kaw_tent_up, "tent_up", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EDF7B, kaw_barrel_drop, "barrel_drop", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EE019, kaw_barrel_fall, "barrel_fall", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EE0AE, kaw_ladder_build, "ladder_build", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EDC9B, kaw_ram_gather, "ram_gather", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EDD7D, kaw_ram_carry, "ram_carry", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0EDE40, kaw_ram_knock, "ram_knock", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0ED6C7, kaw_catapult_worker, "catapult_worker", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0ED7E8, kaw_catapult_helpers, "catapult_helpers", SNES_NATIVE_AXY_DEAD, next, 1);
    static const uint32_t catapult_exits[] = { 0x0E8778, 0x0E877D };
    snes_set_native_jump(s, 0x0ED80D, kaw_catapult, "catapult", SNES_NATIVE_AXY_DEAD, catapult_exits, 2);
    snes_set_native_jump(s, 0x0ED9E4, kaw_catapult_left, "catapult_left", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0ED9F8, kaw_catapult_blink, "catapult_blink", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0E8E15, kaw_archer_wait, "archer_wait", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0E8E43, kaw_archer_shoot, "archer_shoot", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0E86A1, kaw_class4_acting, "class4_acting", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0E96A5, kaw_spread_source, "spread_source", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0E96F1, kaw_spread, "spread", SNES_NATIVE_AXY_DEAD, next, 1);
    snes_set_native_jump(s, 0x0E8797, kaw_bomb, "bomb", SNES_NATIVE_AXY_DEAD, next, 1);
  }
}
