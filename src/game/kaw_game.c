/* Registry of translated functions. Each entry replaces the original routine at
 * that address; tests run them in verify mode against the original. */
#include "kaw_game.h"

void kaw_install_natives(Snes *s) {
  snes_set_native(s, 0x02E108, kaw_decompress, "decompress", SNES_NATIVE_RTL);
  snes_set_native(s, 0x0E8FCF, kaw_obj_alloc, "obj_alloc", SNES_NATIVE_RTS);
  snes_set_native(s, 0x0E8FF9, kaw_obj_free, "obj_free", SNES_NATIVE_RTS);
}
