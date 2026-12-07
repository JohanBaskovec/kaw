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

/* the main menu is up when its text buffer (7E:F368, the BG1 map the game
 * uploads) holds the font's "S" (of Start) and the screen is fully bright */
#define CHAR_TABLE 0x0091C1u          /* ASCII -> font tile (as src/game/menus.c) */
static uint8_t rom_at(const uint8_t *rom, size_t size, uint32_t addr) {   /* LoROM */
  size_t hdr = (size & 0x3FF) == 0x200 ? 0x200 : 0;
  size_t off = hdr + (size_t)((addr >> 16) & 0x7F) * 0x8000 + (addr & 0x7FFF);
  return off < size ? rom[off] : 0;
}
static bool menu_shown(Snes *s, uint8_t s_tile) {
  const uint8_t *w = snes_wram(s);
  if (w[0x96] != 15) return false;
  for (int i = 0; i < 32 * 28; i++) {
    uint16_t t = (uint16_t)(w[0xF368 + i * 2] | w[0xF369 + i * 2] << 8);
    if (t && (t & 0x3FF) == s_tile) return true;
  }
  return false;
}
static void copy_font(Snes *s, const uint8_t *rom, size_t size, HeroCapture *out) {
  SnesPpuSetup p;
  snes_ppu_setup(s, &p);
  const uint16_t *vram = snes_vram(s), *cgram = snes_cgram(s);
  uint32_t base = (uint32_t)(p.bgnba[0] & 0x0F) << 12;    /* BG1's characters (4bpp in mode 1) */
  for (int ch = 0; ch < 128; ch++) {
    uint32_t t = rom_at(rom, size, CHAR_TABLE + (uint32_t)ch);
    for (int y = 0; y < 8; y++) {
      uint16_t lo = vram[(base + t * 16 + (uint32_t)y) & 0x7FFF], hi = vram[(base + t * 16 + 8 + (uint32_t)y) & 0x7FFF];
      for (int x = 0; x < 8; x++) {
        int b = 7 - x;
        out->font[ch][y * 8 + x] = (uint8_t)(((lo >> b) & 1) | ((lo >> (8 + b)) & 1) << 1 | ((hi >> b) & 1) << 2 | ((hi >> (8 + b)) & 1) << 3);
      }
    }
  }
  for (int i = 0; i < 16; i++) out->font_pal[i] = cgram[16 + i];   /* palette 1: the menus' text */
  out->has_font = true;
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
  int in_at = 0, menu_at = 0;
  out->has_font = false;
  uint8_t s_tile = rom_at(rom, size, CHAR_TABLE + 'S');
  for (int fr = 1; fr <= 4000; fr++) {
    uint16_t pad = 0;
    if (!out->has_font && !menu_at && fr >= 700 && menu_shown(s, s_tile)) menu_at = fr;
    if (menu_at && !out->has_font && fr >= menu_at + 10) copy_font(s, rom, size, out);
    if (!in_at && fr >= 700 && !(menu_at && !out->has_font)) {   /* (no Start press until the font is copied) */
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
