/*
 * Hero mode's assets (docs/MODES.md): what the new engine takes from the
 * game, extracted from the user's ROM at run time and never saved.
 *
 * The capture boots our SNES core headless into a base level, waits until
 * the level is on screen, and copies what the game has decoded (VRAM,
 * palettes, WRAM with the map and tile attributes, the PPU setup). On the
 * way it passes the main menu and copies the game's font from it. After
 * that only the machine's sound chip is used (or it's thrown away): the
 * engine never runs the game.
 */
#ifndef HERO_ASSETS_H
#define HERO_ASSETS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "snes.h"

typedef struct {
  uint16_t vram[0x8000];      /* 64 KB of VRAM, as words */
  uint16_t cgram[256];        /* BGR555 */
  uint8_t oam[544];
  uint8_t wram[0x20000];      /* 128 KB */
  SnesPpuSetup ppu;
  uint32_t frame[256 * 239];  /* the game's picture of that frame (XRGB8888), for the sky's per-line colours */
  int frame_h;
  int level;                  /* the base level ($FE value) */
  int at_frame;               /* the machine's frame the copy was taken at */
  /* the game's font, from the main menu (its text layer, BG1): a glyph per
   * ASCII code (00:91C1 gives the tile), 8 x 8 colour indices (0 = clear),
   * and the text palette */
  bool has_font;
  uint8_t font[128][64];
  uint16_t font_pal[16];
} HeroCapture;

/* Boot the core on `rom` into `level`, wait `settle` frames once the level
 * is fully bright, and copy it into *out. `rom` is the user's ROM (checked
 * by the caller). Returns false, with a reason in *why, if the level never
 * came up. Takes a few seconds (the game runs ~1000 frames). */
bool hero_capture(const uint8_t *rom, size_t size, int level, int settle, HeroCapture *out, Snes **keep, const char **why);

#endif
