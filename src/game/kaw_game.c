/* Registry of translated functions. Each entry replaces the original routine at
 * that address; tests run them in verify mode against the original. */
#include "kaw_game.h"

void kaw_install_natives(Snes *s) {
  snes_set_native(s, 0x02E108, kaw_decompress, "decompress", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0E8FCF, kaw_obj_alloc, "obj_alloc", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E8FF9, kaw_obj_free, "obj_free", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0FF400, kaw_draw_object, "draw_object", SNES_NATIVE_RTS | SNES_NATIVE_AXY_DEAD);
  snes_set_native(s, 0x0FECAD, kaw_build_sprites, "build_sprites", SNES_NATIVE_RTL | SNES_NATIVE_AXY_DEAD);
  snes_set_native(s, 0x04B80A, kaw_grid_clear, "grid_clear", SNES_NATIVE_RTL);
  snes_set_native(s, 0x04B915, kaw_grid_mark, "grid_mark", SNES_NATIVE_RTL | SNES_NATIVE_AXY_DEAD);
}
