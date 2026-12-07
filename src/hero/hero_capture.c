/*
 * Hero mode's asset capture (hero_assets.h): the base level, loaded by the
 * game on our core, copied once.
 *
 * The way in is the one kaw-headless -l / -G uses: the level number is put
 * in dp $FE at the game's after-reset points, then Start is pressed every
 * 40 frames from frame 700 until a level runs with the screen fully bright.
 */
#include <string.h>
#include "hero_assets.h"
#include "kaw_game.h"

#define CODE_MAP_LOADED 0x0DE407u   /* a level's map decompressed (level.c, home.c, save.c hook it) */

static int g_level;
static void warp(Snes *s, void *user) {
  (void)user;
  snes_wram(s)[0xFE] = (uint8_t)g_level;
  snes_wram(s)[0xFF] = 0;
}

bool hero_capture(const uint8_t *rom, size_t size, int level, int settle, HeroCapture *out, Snes **keep, const char **why) {
  Snes *s = snes_create();
  if (!s) { *why = "out of memory"; return false; }
  if (snes_load_rom(s, rom, size) != SNES_ROM_OK) { snes_destroy(s); *why = "unsupported ROM"; return false; }
  kaw_install_natives(s);
  /* (the hooks there keep the playing machine's level in their own state:
   * custom levels, troops sent home, saves; not this machine's business) */
  snes_remove_exec_hooks(s, CODE_MAP_LOADED);
  g_level = level;
  static const uint32_t after_reset[] = { 0x0E8066, 0x0E8128, 0x0E8184, 0x0EED66 };
  for (int k = 0; k < 4; k++) snes_set_exec_hook(s, after_reset[k], warp, NULL);
  snes_set_native_mode(s, SNES_NATIVE_ON);
  snes_set_view_capture_line(s, 100);          /* a play line: the level's PPU setup, not the status bar's */
  int in_at = 0;
  for (int fr = 1; fr <= 4000; fr++) {
    uint16_t pad = 0;
    if (!in_at && fr >= 700) {
      if (kaw_in_level(s) && snes_wram(s)[0x96] == 15) in_at = fr;
      else pad = (fr - 700) % 40 < 3 ? SNES_PAD_START : 0;
    }
    snes_set_joypad(s, 0, pad);
    snes_run_frame(s);
    const uint16_t *vram, *cgram;
    if (in_at && fr >= in_at + settle && snes_view_setup(s, &out->ppu, &vram, &cgram)) {
      memcpy(out->vram, vram, sizeof out->vram);
      memcpy(out->cgram, cgram, sizeof out->cgram);
      memcpy(out->oam, snes_oam(s), sizeof out->oam);
      memcpy(out->wram, snes_wram(s), sizeof out->wram);
      out->frame_h = snes_frame_height(s);
      memcpy(out->frame, snes_framebuffer(s), sizeof out->frame);
      out->level = level;
      out->at_frame = fr;
      if (keep) *keep = s;           /* (its sound chip goes on: hero mode's sound) */
      else snes_destroy(s);
      return true;
    }
  }
  snes_destroy(s);
  *why = "the level never came up";
  return false;
}
