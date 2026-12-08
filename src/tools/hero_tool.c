/*
 * kaw-hero: hero mode's engine from the command line (docs/MODES.md).
 *
 *   kaw-hero ROM capture LEVEL OUTDIR   the base level's capture as raw
 *                                       files in OUTDIR (vram.bin, cgram.bin,
 *                                       oam.bin, wram.bin, ppu.txt); they
 *                                       hold ROM data: keep them in work/
 *   kaw-hero ROM sheet LEVEL OUT.png    every role's animations (both teams,
 *                                       both facings) under a view of the
 *                                       base level at its tent
 *   kaw-hero ROM route X,FEET X,FEET    the AI's movement graph and its route
 *                                       between two places (docs/MODES.md)
 *   kaw-hero ROM app OUT.png [-w W -h H -s STEPS -k STEP:KEYS]
 *                                       the game as a front end runs it (its
 *                                       set-up screen, matches), menu keys
 *                                       scripted (U D L R O B); the last frame
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "hero_assets.h"
#include "hero.h"
#include "hero_gfx.h"
#include "hero_internal.h"
#include "png.h"
#include "kaw_game.h"
#include "sha256.h"

static uint8_t *read_file(const char *path, size_t *n) {
  FILE *f = fopen(path, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  long len = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t *b = malloc((size_t)len);
  if (b && fread(b, 1, (size_t)len, f) != (size_t)len) { free(b); b = NULL; }
  fclose(f);
  *n = (size_t)len;
  return b;
}

static void write_file(const char *dir, const char *name, const void *d, size_t n) {
  char path[1024];
  snprintf(path, sizeof path, "%s/%s", dir, name);
  FILE *f = fopen(path, "wb");
  if (!f) { perror(path); exit(1); }
  fwrite(d, 1, n, f);
  fclose(f);
}

/* the share of equal pixels (5 bits a channel), leaving out the game's
 * black border: rows and columns that are black all along in its picture */
static double same_share(const uint32_t *ours, const uint32_t *game, int w, int h) {
  static bool row_on[256], col_on[256];
  for (int y = 0; y < h; y++) { row_on[y] = false; for (int x = 0; x < w; x++) if (game[y * w + x] & 0xF8F8F8) { row_on[y] = true; break; } }
  for (int x = 0; x < w; x++) { col_on[x] = false; for (int y = 0; y < h; y++) if (game[y * w + x] & 0xF8F8F8) { col_on[x] = true; break; } }
  long same = 0, all = 0;
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++)
      if (row_on[y] && col_on[x]) { all++; same += (ours[y * w + x] & 0xF8F8F8) == (game[y * w + x] & 0xF8F8F8); }
  return all ? 100.0 * (double)same / (double)all : 0;
}

/* a play script's keys: L R U D J, A attack, S secondary, E role wheel, P
 * drop through a plank, Q switch (the builder's piece, a mage's power), 1 2
 * 3 a mage's powers, W up and jump */
static uint16_t keys_of(const char *k) {
  uint16_t b = 0;
  for (; *k; k++)
    b |= *k == 'W' ? HERO_IN_UP | HERO_IN_JUMP : *k == 'L' ? HERO_IN_LEFT : *k == 'R' ? HERO_IN_RIGHT : *k == 'U' ? HERO_IN_UP : *k == 'D' ? HERO_IN_DOWN :
         *k == 'J' ? HERO_IN_JUMP : *k == 'A' ? HERO_IN_ATTACK : *k == 'S' ? HERO_IN_SPECIAL : *k == 'E' ? HERO_IN_WHEEL :
         *k == 'P' ? HERO_IN_DROP : *k == 'Q' ? HERO_IN_SWITCH : *k == '1' ? HERO_IN_POWER1 : *k == '2' ? HERO_IN_POWER2 : *k == '3' ? HERO_IN_POWER3 : 0;
  return b;
}

int main(int argc, char **argv) {
  if (argc < 3) { fprintf(stderr, "usage: kaw-hero ROM capture LEVEL OUTDIR\n"); return 2; }
  size_t size;
  uint8_t *rom = read_file(argv[1], &size);
  if (!rom) { perror(argv[1]); return 1; }
  if (kaw_check_rom(rom, size) != KAW_ROM_OK) fprintf(stderr, "warning: %s\n", kaw_rom_message(kaw_check_rom(rom, size)));
  if (!strcmp(argv[2], "capture") && argc >= 5) {
    static HeroCapture cap;
    const char *why;
    if (!hero_capture(rom, size, atoi(argv[3]), 60, &cap, NULL, &why)) { fprintf(stderr, "capture: %s\n", why); return 1; }
    const char *dir = argv[4];
    write_file(dir, "vram.bin", cap.vram, sizeof cap.vram);
    write_file(dir, "cgram.bin", cap.cgram, sizeof cap.cgram);
    write_file(dir, "oam.bin", cap.oam, sizeof cap.oam);
    write_file(dir, "wram.bin", cap.wram, sizeof cap.wram);
    char txt[512];
    const SnesPpuSetup *p = &cap.ppu;
    int n = snprintf(txt, sizeof txt, "level %d frame %d\nobsel %02X bgmode %02X tm %02X\nbgsc %02X %02X %02X %02X\nbgnba %02X %02X\nhofs %d %d %d %d\nvofs %d %d %d %d\n",
                     cap.level, cap.at_frame, p->obsel, p->bgmode, p->tm, p->bgsc[0], p->bgsc[1], p->bgsc[2], p->bgsc[3],
                     p->bgnba[0], p->bgnba[1], p->hofs[0], p->hofs[1], p->hofs[2], p->hofs[3], p->vofs[0], p->vofs[1], p->vofs[2], p->vofs[3]);
    write_file(dir, "ppu.txt", txt, (size_t)n);
    printf("%s", txt);
    return 0;
  }
  if (!strcmp(argv[2], "font") && argc >= 4) {
    /* font OUT.png: the game's font as captured from the main menu (ASCII 32-127) */
    static HeroCapture cap;
    const char *why;
    if (!hero_capture(rom, size, 2, 60, &cap, NULL, &why)) { fprintf(stderr, "capture: %s\n", why); return 1; }
    printf("font %s (at frame %d)\n", cap.has_font ? "captured" : "missing", cap.at_frame);
    static uint32_t fb[16 * 9 * 6 * 9];
    int w = 16 * 9, h = 6 * 9;
    for (int i = 0; i < w * h; i++) fb[i] = 0x202830;
    for (int ch = 32; ch < 128; ch++)
      for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++) {
          int ci = cap.font[ch][y * 8 + x];
          uint16_t c = cap.font_pal[ci];
          uint32_t rgbv = (uint32_t)((c & 31) << 19 | ((c >> 5) & 31) << 11 | ((c >> 10) & 31) << 3);
          if (ci) fb[((ch - 32) / 16 * 9 + y) * w + (ch - 32) % 16 * 9 + x] = rgbv;
        }
    return png_write_xrgb(argv[3], fb, w, h) ? 1 : 0;
  }
  if (!strcmp(argv[2], "sheet") && argc >= 5) {
    static HeroCapture cap;
    const char *why;
    if (!hero_capture(rom, size, atoi(argv[3]), 60, &cap, NULL, &why)) { fprintf(stderr, "capture: %s\n", why); return 1; }
    HeroGfx *g = hero_gfx_create(rom, size, &cap);
    if (!g) { fprintf(stderr, "sheet: the ROM doesn't fit\n"); return 1; }
    enum { CELL = 40, VIEW_H = 224 };
    static const char *names[HERO_ANIMS] = { "fight", "climb", "fall", "die", "hurt", "walk" };
    int cols = 0;
    for (int p = 0; p < HERO_PAGES; p++)
      for (int a = 0; a < HERO_ANIMS; a++) { int n = hero_gfx_anim(g, p, a)->frames; if (n > cols) cols = n; }
    int w = (cols * 2 + 1) * CELL, rows = HERO_PAGES * HERO_ANIMS;
    if (w < 512) w = 512;
    int h = VIEW_H + rows * CELL;
    uint32_t *fb = calloc((size_t)w * (size_t)h, 4);
    /* the level at the tent (the camera where the game had it) */
    int camx = cap.wram[0x9E] | cap.wram[0x9F] << 8, camy = cap.wram[0xA2] | cap.wram[0xA3] << 8;
    hero_gfx_render(g, fb, w, VIEW_H, w, camx - (w - 256) / 2, camy, NULL, NULL, 0);
    for (int i = (size_t)VIEW_H * w; i < w * h; i++) fb[i] = 0x202830;
    static HeroDraw d[4096];
    int n = 0;
    for (int p = 0; p < HERO_PAGES; p++)
      for (int a = 0; a < HERO_ANIMS; a++) {
        const HeroAnim *an = hero_gfx_anim(g, p, a);
        int row = p * HERO_ANIMS + a;
        for (int f = 0; f < an->frames && n < 4096; f++)
          for (int side = 0; side < 2; side++) {
            HeroDraw *e = &d[n++];
            memset(e, 0, sizeof *e);
            e->x = CELL / 2 + (side * cols + f) * CELL + (side ? CELL : 0) - 8;
            e->y = VIEW_H + row * CELL + 12;
            e->page = (uint8_t)p; e->anim = (uint8_t)a; e->frame = (uint16_t)f;
            e->facing_right = (uint8_t)side;
            e->team = (uint8_t)(f & 1 ? 1 : 0) & (uint8_t)side;   /* team 1 on some, to see its colours */
            e->obj_attr = 0x2600;
          }
        printf("page %d %-5s %2d frames%s\n", p, names[a], an->frames, an->loops ? " (loops)" : "");
      }
    hero_gfx_render_sprites(g, fb, w, h, w, 0, 0, d, n);
    for (int p = 0; p < HERO_PAGES; p++) printf("page %d: health %d, strength %d\n", p, hero_gfx_class_health(g, p), hero_gfx_class_strength(g, p));
    if (png_write_xrgb(argv[4], fb, w, h)) { fprintf(stderr, "can't write %s\n", argv[4]); return 1; }
    hero_gfx_destroy(g);
    return 0;
  }
  if (!strcmp(argv[2], "lists") && argc >= 5) {
    /* part lists drawn frame by frame, a row each: PAGE:LIST (hex; @ADDR:
     * the list is the word at bank 00's ADDR), both facings */
    static HeroCapture cap;
    const char *why;
    if (!hero_capture(rom, size, 2, 60, &cap, NULL, &why)) { fprintf(stderr, "capture: %s\n", why); return 1; }
    HeroGfx *g = hero_gfx_create(rom, size, &cap);
    if (!g) return 1;
    size_t base = size % 1024 == 512 ? 512 : 0;
    enum { CELL = 48 };
    int rows = argc - 4;
    static HeroAnim an[64];
    static HeroDraw d[4096];
    int n = 0, cols = 1;
    for (int r = 0; r < rows && r < 64; r++) {
      int page = atoi(argv[4 + r]);
      const char *ls = strchr(argv[4 + r], ':');
      if (!ls) continue;
      ls++;
      unsigned list;
      if (*ls == '@') {
        unsigned addr = (unsigned)strtoul(ls + 1, NULL, 16);
        size_t off = base + (addr & 0x7FFF);
        list = rom[off] | rom[off + 1] << 8;
      } else list = (unsigned)strtoul(ls, NULL, 16);
      if (!hero_gfx_load_list(g, (uint16_t)list, &an[r])) { printf("row %d: list %04X doesn't load\n", r, list); continue; }
      printf("row %d: page %d list %04X, %d frames%s\n", r, page, list, an[r].frames, an[r].loops ? " (loops)" : "");
      if (an[r].frames > cols) cols = an[r].frames;
      for (int f = 0; f < an[r].frames && n < 4096; f++)
        for (int side = 0; side < 2; side++) {
          HeroDraw *e = &d[n++];
          memset(e, 0, sizeof *e);
          e->x = side * 0 + f * CELL + CELL / 2 - 8;
          e->y = r * CELL * 2 + side * CELL + CELL / 2 - 8;
          e->page = (uint8_t)page; e->list = &an[r]; e->frame = (uint16_t)f;
          e->facing_right = (uint8_t)side;
          e->obj_attr = 0x2600;
        }
    }
    int w = cols * CELL, h = rows * CELL * 2;
    uint32_t *fb = malloc((size_t)w * (size_t)h * 4);
    for (int i = 0; i < w * h; i++) fb[i] = ((i / w) / CELL) & 1 ? 0x303848 : 0x202830;
    hero_gfx_render_sprites(g, fb, w, h, w, 0, 0, d, n);
    int rc = png_write_xrgb(argv[3], fb, w, h);
    free(fb);
    hero_gfx_destroy(g);
    return rc ? 1 : 0;
  }
  if (!strcmp(argv[2], "compare") && argc >= 5) {
    /* our renderer against the game's own picture of the captured frame:
     * the share of equal pixels for small offsets of the view (the game's
     * screen pixel (x, line) is map pixel ($A0 - 4 + x, $A4 + line)) */
    static HeroCapture cap;
    const char *why;
    if (!hero_capture(rom, size, atoi(argv[3]), 60, &cap, NULL, &why)) { fprintf(stderr, "capture: %s\n", why); return 1; }
    HeroGfx *g = hero_gfx_create(rom, size, &cap);
    int a0 = (int16_t)(cap.wram[0xA0] | cap.wram[0xA1] << 8), a4 = (int16_t)(cap.wram[0xA4] | cap.wram[0xA5] << 8);
    static uint32_t fb[256 * 239];
    double best = -1;
    int bx = 0, by = 0, h = 168;
    for (int dy = -3; dy <= 3; dy++)
      for (int dx = -6; dx <= 6; dx++) {
        hero_gfx_render(g, fb, 256, h, 256, a0 - 4 + dx, a4 + dy, NULL, NULL, 0);
        double same = same_share(fb, cap.frame, 256, h);
        if (same > best) { best = same; bx = dx; by = dy; }
      }
    printf("best offset (%d, %d): %.1f%% of the play area's pixels equal (level only)\n", bx, by, best);
    /* then the level's objects too, drawn by our renderer from the captured
     * pool (the active list at 7E:0665, count at dp $??: every pool object
     * that has a handler), the way 0F:F400 does (src/game/sprites.c), with
     * the captured VRAM (the king's page) */
    static HeroDraw d[128];
    static HeroAnim lists[128];
    int n = 0;
    for (uint16_t o = 0x07E7; o + 0x3E <= 0x1C7D && n < 128; o += 0x3E) {
      const uint8_t *f = cap.wram + o;
      uint16_t handler = (uint16_t)(f[0x24] | f[0x25] << 8), parts = (uint16_t)(f[0x2E] | f[0x2F] << 8);
      uint16_t attr = (uint16_t)(f[0x22] | f[0x23] << 8), draw = (uint16_t)(f[0x32] | f[0x33] << 8);
      if (!handler || (draw & 0x0040)) continue;   /* (empty; fixed-position objects: left out) */
      HeroDraw *e = &d[n];
      memset(e, 0, sizeof *e);
      e->x = (int16_t)(f[0] | f[1] << 8); e->y = (int16_t)(f[4] | f[5] << 8);
      e->page = HERO_KING;
      if (parts) {
        if (!hero_gfx_load_list(g, parts, &lists[n])) break;
        e->list = &lists[n];
        e->facing_right = (attr & 0x4000) != 0;
        e->obj_attr = attr & (uint16_t)~0x4000;
      } else {
        e->single = true;
        e->sprite = (uint16_t)((f[0x10] | f[0x11] << 8) | attr);
        e->single_large = f[0x3C] & 1;
      }
      n++;
    }
    for (int i = 0; i < n / 2; i++) { HeroDraw t = d[i]; d[i] = d[n - 1 - i]; d[n - 1 - i] = t; }   /* (the first object's sprites in front) */
    hero_gfx_render(g, fb, 256, h, 256, a0 - 4 + bx, a4 + by, NULL, d, n);
    printf("with the objects: %.1f%%\n", same_share(fb, cap.frame, 256, h));
    /* and the captured OAM drawn as single sprites: our sprite drawing alone
     * (the objects above can be a frame apart from the picture) */
    static HeroDraw o[128];
    int no = 0, cx = a0 - 4 + bx, cy = a4 + by;
    for (int i = 127; i >= 0; i--) {   /* (the first sprite in front) */
      const uint8_t *e = cap.oam + i * 4;
      int hi = (cap.oam[512 + i / 4] >> ((i & 3) * 2)) & 3;
      int x = e[0] | (hi & 1) << 8, y = e[1];
      if (x >= 256) x -= 512;
      if (y >= 224) continue;
      HeroDraw *dd = &o[no++];
      memset(dd, 0, sizeof *dd);
      dd->page = HERO_KING; dd->single = true; dd->single_large = (hi >> 1) & 1;
      dd->sprite = (uint16_t)(e[2] | e[3] << 8);
      dd->x = cx + x; dd->y = cy + y + 1;
    }
    hero_gfx_render(g, fb, 256, h, 256, cx, cy, NULL, o, no);
    printf("with the captured sprites: %.1f%%\n", same_share(fb, cap.frame, 256, h));
    static uint32_t both[512 * 239];
    for (int y = 0; y < h; y++) for (int x = 0; x < 256; x++) { both[y * 512 + x] = cap.frame[y * 256 + x]; both[y * 512 + 256 + x] = fb[y * 256 + x]; }
    png_write_xrgb(argv[4], both, 512, h);
    return 0;
  }
  if (!strcmp(argv[2], "view") && argc >= 9) {
    /* view LEVEL X Y W H OUT.png: the captured level's map, a part of it
     * (map pixels), with a grid every 8 tiles (designing hero mode's maps) */
    HeroCapture *cap = calloc(1, sizeof *cap);
    const char *why;
    if (!hero_capture(rom, size, atoi(argv[3]), 60, cap, NULL, &why)) { fprintf(stderr, "view: %s\n", why); return 1; }
    HeroGfx *g = hero_gfx_create(rom, size, cap);
    int x = atoi(argv[4]), y = atoi(argv[5]), w = atoi(argv[6]), h = atoi(argv[7]);
    uint32_t *fb = calloc((size_t)w * (size_t)h, 4);
    hero_gfx_render(g, fb, w, h, w, x, y, NULL, NULL, 0);
    for (int yy = 0; yy < h; yy++)
      for (int xx = 0; xx < w; xx++)
        if (((x + xx) % 64 == 0 || (y + yy) % 64 == 0) && ((xx + yy) & 1)) fb[yy * w + xx] = 0xFF00FF;
    if (png_write_xrgb(argv[8], fb, w, h)) return 1;
    printf("columns %d-%d, rows %d-%d (grid every 8 tiles)\n", x / 8, (x + w - 1) / 8, y / 8, (y + h - 1) / 8);
    return 0;
  }
  if (!strcmp(argv[2], "map") && argc >= 4) {
    /* map OUT.png: hero mode's whole map (2048 x 512) at the start of a match */
    const char *why;
    HeroAssets *as = hero_assets_load(rom, size, &why);
    if (!as) { fprintf(stderr, "map: %s\n", why); return 1; }
    HeroSettings set = { 8, 0, 1, 1, 0, false };
    HeroGame *g = hero_game_create(as, &set);
    if (!g) return 1;
    uint32_t *fb = calloc(2048 * 512, 4);
    hero_game_render_at(g, fb, 2048, 512, 2048, 1024, 256);
    if (png_write_xrgb(argv[3], fb, 2048, 512)) return 1;
    return 0;
  }
  if (!strcmp(argv[2], "app") && argc >= 4) {
    /* app OUT.png [-w W -h H -s STEPS -k STEP:KEYS ...]: the game as a front
     * end runs it, menu keys U D L R O(k) B(ack) scripted; the last frame */
    int w = 256, h = 224, steps = 120;
    struct { int at; uint8_t m; } script[256];
    int ns = 0;
    for (int i = 4; i + 1 < argc; i += 2) {
      if (!strcmp(argv[i], "-w")) w = atoi(argv[i + 1]);
      else if (!strcmp(argv[i], "-h")) h = atoi(argv[i + 1]);
      else if (!strcmp(argv[i], "-s")) steps = atoi(argv[i + 1]);
      else if (!strcmp(argv[i], "-k") && ns < 256) {
        const char *c = strchr(argv[i + 1], ':');
        if (!c) continue;
        uint8_t m = 0;
        for (const char *k = c + 1; *k; k++)
          m |= *k == 'U' ? HERO_MENU_UP : *k == 'D' ? HERO_MENU_DOWN : *k == 'L' ? HERO_MENU_LEFT : *k == 'R' ? HERO_MENU_RIGHT :
               *k == 'O' ? HERO_MENU_OK : *k == 'B' ? HERO_MENU_BACK : 0;
        script[ns].at = atoi(argv[i + 1]); script[ns].m = m; ns++;
      }
    }
    const char *why;
    HeroApp *a = hero_app_create(rom, size, true, &why);
    if (!a) { fprintf(stderr, "app: %s\n", why); return 1; }
    HeroAppInput in;
    memset(&in, 0, sizeof in);
    for (int st = 0; st < steps && !hero_app_quit(a); st++) {
      for (int k = 0; k < ns; k++) if (script[k].at == st) in.menu = script[k].m;
      hero_app_step(a, &in);
    }
    printf("screen %s, match steps %u%s\n", hero_app_screen(a) == HERO_SCREEN_MATCH ? "match" : "setup",
           hero_app_match_steps(a), hero_app_quit(a) ? ", quit" : "");
    uint32_t *fb = calloc((size_t)w * (size_t)h, 4);
    hero_app_render(a, fb, w, h, w);
    if (png_write_xrgb(argv[3], fb, w, h)) { fprintf(stderr, "can't write %s\n", argv[3]); return 1; }
    free(fb);
    hero_app_destroy(a);
    return 0;
  }
  if (!strcmp(argv[2], "route") && argc >= 5) {
    /* route X,FEET X,FEET: the AI's movement graph at the start of a match,
     * and its route between two places (a body's middle x, its feet) */
    const char *why;
    HeroAssets *as = hero_assets_load(rom, size, &why);
    if (!as) { fprintf(stderr, "route: %s\n", why); return 1; }
    HeroSettings set = { 8, 0, 1, 1, 0, true };
    clock_t t0 = clock();
    HeroGame *g = hero_game_create(as, &set);
    if (!g) return 1;
    double ms = (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC;
    HeroAi *ai = hero_game_ai(g);
    int nn, ne;
    hero_ai_count(ai, &nn, &ne);
    printf("graph: %d nodes, %d edges, %u steps probed, %.0f ms\n", nn, ne, ai->probes, ms);
    int x0 = atoi(argv[3]), f0 = atoi(strchr(argv[3], ',') ? strchr(argv[3], ',') + 1 : "0");
    int x1 = atoi(argv[4]), f1 = atoi(strchr(argv[4], ',') ? strchr(argv[4], ',') + 1 : "0");
    int a = hero_ai_node_at(ai, x0, f0), b = hero_ai_node_at(ai, x1, f1);
    static const char *const kind[6] = { "walk", "fall", "jump", "up", "down", "drop" };
    uint16_t r[HERO_AI_ROUTE];
    int steps = 0, n = hero_ai_route(ai, a, b, r, HERO_AI_ROUTE, &steps);
    if (n < 0) { printf("no route from node %d to node %d\n", a, b); return 1; }
    printf("route: %d edges, %d steps\n", n, steps);
    for (int k = 0; k < n; k++) {
      const HeroAiEdge *e = &ai->edge[r[k]];
      int from = r[k] / HERO_AI_NODE_EDGES;
      if (e->kind == HERO_AI_EDGE_WALK && k + 1 < n && ai->edge[r[k + 1]].kind == HERO_AI_EDGE_WALK && ai->edge[r[k + 1]].dir == e->dir &&
          ai->node[e->to].feet == ai->node[from].feet) continue;   /* (a walk along flat ground: its end only) */
      printf("  %-4s %+d hold %2d%s to column %3d feet %3d (cost %d)\n", kind[e->kind], e->dir, e->hold, e->steer ? " steer" : "",
             e->to / HERO_AI_COL_NODES, ai->node[e->to].feet, e->cost);
    }
    return 0;
  }
  if (!strcmp(argv[2], "play") && argc >= 5) {
    /* play STEPS OUT.png [-w W] [-h H] [-t TEAM] [-n SIZE] [-v N]
     * [-i STEP:KEYS]... [-a STEP:X,Y]... [-r STEP:X,Y]...: a match run
     * headless, the local player's buttons held from each STEP (letters L R
     * U D J, A attack, S secondary, E role wheel, P drop through a plank, Q
     * switch (the builder's other piece, a mage's next power), 1 2 3 a
     * mage's powers, W = up and jump, - for none), aiming from each STEP at X,Y from his
     * middle (-a STEP:- for no aim: his facing side), the right stick at
     * X,Y (-127..127) from each STEP, read as gestures (hero_stick.c; -r
     * STEP:o a quick circle: a turn in 20 steps from the right, clockwise,
     * then let go; -r STEP:- let go); prints the state's hash every 60
     * steps and at the end, with -v N the local hero every N steps, the
     * sounds and the actions he starts, saves the last view; -x
     * ACTOR/STEP:KEYS and -y ACTOR/STEP:X,Y drive another actor (0-7 the
     * local player's team, 8-15 the other) the same way, -z
     * ACTOR/STEP:X,FEET puts him there (his middle at X, standing at FEET),
     * -q ACTOR prints him too with -v; -A LEVEL: AI players (0 easy, 1
     * normal, 2 hard) drive the heroes no one else does (they stand
     * otherwise); -p N prints every hero every N steps; -C ACTOR: the last
     * view on him; -W COL,ROW puts a wall block there at the start */
    int steps = atoi(argv[3]), w = 400, h = 224;
    HeroSettings set = { 8, 0, 1, 1, 0, false };
    int every = 0, cam = -1, nwall = 0, walls[16][2], nrole = 0, roles[16][2];
    struct { int at; uint16_t b; } script[256];
    struct { int at; bool on; int16_t x, y; } aims[64];
    struct { int at; bool circle; int8_t x, y; } sticks[64];
    int ns = 0, na = 0, nr = 0, verbose = 0, nx = 0, watch = -1;
    struct { int who, at; bool aim, place; uint16_t b; int16_t x, y; } other[128];
    for (int i = 5; i + 1 < argc; i += 2) {
      if ((!strcmp(argv[i], "-x") || !strcmp(argv[i], "-y") || !strcmp(argv[i], "-z")) && nx < 128) {
        const char *sl = strchr(argv[i + 1], '/'), *c = strchr(argv[i + 1], ':');
        if (!sl || !c) continue;
        other[nx].who = atoi(argv[i + 1]) % HERO_PLAYERS;
        other[nx].at = atoi(sl + 1);
        other[nx].aim = argv[i][1] == 'y';
        other[nx].place = argv[i][1] == 'z';
        other[nx].b = 0;
        if (other[nx].aim || other[nx].place) {
          other[nx].x = (int16_t)atoi(c + 1);
          const char *comma = strchr(c, ',');
          other[nx].y = (int16_t)(comma ? atoi(comma + 1) : 0);
        } else
          other[nx].b = keys_of(c + 1);
        if (!other[nx].place) set.humans |= 1u << other[nx].who;
        nx++;
        continue;
      }
      if (!strcmp(argv[i], "-q")) { watch = atoi(argv[i + 1]) % HERO_PLAYERS; continue; }
      if (!strcmp(argv[i], "-w")) w = atoi(argv[i + 1]);
      else if (!strcmp(argv[i], "-h")) h = atoi(argv[i + 1]);
      else if (!strcmp(argv[i], "-t")) set.player_team = atoi(argv[i + 1]);
      else if (!strcmp(argv[i], "-n")) set.team_size = atoi(argv[i + 1]);
      else if (!strcmp(argv[i], "-A")) { set.ai = true; set.ai_level = atoi(argv[i + 1]); }
      else if (!strcmp(argv[i], "-p")) every = atoi(argv[i + 1]);
      else if (!strcmp(argv[i], "-C")) cam = atoi(argv[i + 1]);
      else if (!strcmp(argv[i], "-W") && nwall < 16) {   /* -W COL,ROW: a wall block there at the start (the blue team's, actor 0's) */
        walls[nwall][0] = atoi(argv[i + 1]);
        walls[nwall][1] = strchr(argv[i + 1], ',') ? atoi(strchr(argv[i + 1], ',') + 1) : 0;
        nwall++;
      }
      else if (!strcmp(argv[i], "-R") && nrole < 16) {   /* -R ACTOR,ROLE: that hero's role at the start */
        roles[nrole][0] = atoi(argv[i + 1]);
        roles[nrole][1] = strchr(argv[i + 1], ',') ? atoi(strchr(argv[i + 1], ',') + 1) : 0;
        nrole++;
      }
      else if (!strcmp(argv[i], "-v")) verbose = atoi(argv[i + 1]);
      else if (!strcmp(argv[i], "-i") && ns < 256) {
        const char *c = strchr(argv[i + 1], ':');
        if (!c) continue;
        uint16_t b = keys_of(c + 1);
        script[ns].at = atoi(argv[i + 1]); script[ns].b = b; ns++;
      } else if (!strcmp(argv[i], "-a") && na < 64) {
        const char *c = strchr(argv[i + 1], ':');
        if (!c) continue;
        aims[na].at = atoi(argv[i + 1]);
        aims[na].on = strcmp(c + 1, "-") != 0;
        aims[na].x = (int16_t)atoi(c + 1);
        const char *comma = strchr(c, ',');
        aims[na].y = (int16_t)(comma ? atoi(comma + 1) : 0);
        na++;
      } else if (!strcmp(argv[i], "-r") && nr < 64) {
        const char *c = strchr(argv[i + 1], ':');
        if (!c) continue;
        sticks[nr].at = atoi(argv[i + 1]);
        sticks[nr].circle = c[1] == 'o';
        const char *comma = strchr(c, ',');
        sticks[nr].x = (int8_t)(c[1] == '-' && !c[2] ? 0 : atoi(c + 1));
        sticks[nr].y = (int8_t)(comma ? atoi(comma + 1) : 0);
        nr++;
      }
    }
    const char *why;
    HeroAssets *as = hero_assets_load(rom, size, &why);
    if (!as) { fprintf(stderr, "play: %s\n", why); return 1; }
    HeroGame *g = hero_game_create(as, &set);
    if (!g) { fprintf(stderr, "play: the base level's map isn't as expected\n"); return 1; }
    for (int k = 0; k < nwall; k++)
      if (!hero_sim_put_piece((HeroSim *)hero_game_sim(g), &as->world, 0, HERO_PIECE_WALL, walls[k][0], walls[k][1]))
        fprintf(stderr, "play: no wall fits at %d,%d\n", walls[k][0], walls[k][1]);
    for (int k = 0; k < nrole; k++) hero_sim_set_role((HeroSim *)hero_game_sim(g), roles[k][0], roles[k][1]);
    if (hero_game_ai(g)) {
      int nn, ne;
      hero_ai_count(hero_game_ai(g), &nn, &ne);
      printf("ai graph: %d nodes, %d edges (%u steps probed)\n", nn, ne, hero_game_ai(g)->probes);
    }
    HeroInput in[HERO_PLAYERS];
    memset(in, 0, sizeof in);
    bool aim_on = false;
    HeroStick stick;
    hero_stick_reset(&stick);
    int sx = 0, sy = 0, circle_at = -1;
    uint16_t keys = 0;
    int16_t kx = 0, ky = 0;
    uint8_t last_action = 0;
    static const char *const fx_name[9] = { "", " built", " break", " burst", " sparkle", " blink", " bolt", " blast", " hex" };
    for (int st = 0; st < steps; st++) {
      for (int k = 0; k < ns; k++) if (script[k].at == st) keys = script[k].b;
      for (int k = 0; k < na; k++) if (aims[k].at == st) { aim_on = aims[k].on; kx = aims[k].x; ky = aims[k].y; }
      for (int k = 0; k < nr; k++)
        if (sticks[k].at == st) { circle_at = sticks[k].circle ? st : -1; sx = sticks[k].x; sy = sticks[k].y; }
      if (circle_at >= 0) {
        int t = st - circle_at;
        if (t < 20) { sx = (int)lround(120 * cos(t * 6.2832 / 20)); sy = (int)lround(120 * sin(t * 6.2832 / 20)); }
        else { sx = sy = 0; circle_at = -1; }
      }
      for (int k = 0; k < nx; k++)
        if (other[k].at == st) {
          HeroInput *o = &in[other[k].who];
          if (other[k].place) {              /* (a test's set-up: straight into the state) */
            HeroActor *t = &((HeroSim *)hero_game_sim(g))->actor[other[k].who];
            t->x = (int32_t)(other[k].x - 8) * HERO_FIX;
            t->y = (int32_t)(other[k].y - 16) * HERO_FIX;
            t->vx = t->vy = 0;
          } else if (other[k].aim) { o->aim_x = other[k].x; o->aim_y = other[k].y; o->buttons |= HERO_IN_AIM; }
          else o->buttons = (uint16_t)(other[k].b | (o->buttons & HERO_IN_AIM));
        }
      in[0].buttons = keys; in[0].aim_x = kx; in[0].aim_y = ky;
      if (aim_on) in[0].buttons |= HERO_IN_AIM; else in[0].buttons &= (uint16_t)~HERO_IN_AIM;
      hero_stick_step(&stick, sx, sy, &hero_game_sim(g)->actor[0], &in[0]);
      hero_game_step(g, in, HERO_PLAYERS);
      const HeroSim *sim = hero_game_sim(g);
      if (verbose && sim->actor[0].action != last_action && sim->actor[0].action)
        printf("  %4u action %d aim %d,%d\n", sim->step, sim->actor[0].action, sim->actor[0].aim_x, sim->actor[0].aim_y);
      last_action = sim->actor[0].action;
      if (verbose)
        for (int e = 0; e < sim->events; e++)
          printf("  %4u sound %02x at %d,%d%s\n", sim->step, sim->event[e].sound, sim->event[e].x, sim->event[e].y,
                 fx_name[sim->event[e].fx < 9 ? sim->event[e].fx : 0]);
      if (hero_game_steps(g) % 60 == 0) printf("step %u hash %016llx\n", hero_game_steps(g), (unsigned long long)hero_game_hash(g));
      if (every && hero_game_steps(g) % every == 0)   /* -p N: every hero every N steps */
        printf("  %4u kings %d %d\n", sim->step, sim->actor[HERO_PLAYERS].health, sim->actor[HERO_PLAYERS + 1].health);
      if (every && hero_game_steps(g) % every == 0)
        for (int k = 0; k < HERO_PLAYERS; k++) {
          const HeroActor *o = &sim->actor[k];
          if (o->kind != HERO_ACTOR_HERO) continue;
          printf("  %4u hero %2d team %d role %d x %4d feet %3d hp %3d%s%s%s\n", sim->step, k, o->team, o->role, hero_mid_x(o), (o->y >> 8) + 16,
                 o->health, o->dead ? " dead" : "", o->climbing ? " climbing" : !o->on_ground ? " air" : "", o->action ? " acting" : "");
        }
      if (verbose && hero_game_steps(g) % verbose == 0) {   /* -v N: the local hero every N steps */
        const HeroActor *me = &hero_game_sim(g)->actor[0];
        printf("  %4u x %4d.%02d feet %3d.%02d vx %5d vy %5d%s%s hp %d%s%s%s%s\n", hero_game_steps(g), me->x >> 8, (me->x & 255) * 100 / 256,
               (me->y >> 8) + 16, (me->y & 255) * 100 / 256, me->vx, me->vy, me->on_ground ? " ground" : "", me->climbing ? " climbing" : "",
               me->health, me->dead ? " dead" : "", me->ward ? " ward" : "", me->rally ? " rally" : "", me->hex ? " hex" : "");
        if (watch > 0) {
          const HeroActor *o = &hero_game_sim(g)->actor[watch];
          printf("  %4u actor %d x %4d feet %3d hp %d%s%s%s%s%s\n", hero_game_steps(g), watch, o->x >> 8, (o->y >> 8) + 16, o->health,
                 o->on_ground ? " ground" : "", o->dead ? " dead" : "", o->ward ? " ward" : "", o->rally ? " rally" : "", o->hex ? " hex" : "");
        }
      }
    }
    printf("end %u hash %016llx\n", hero_game_steps(g), (unsigned long long)hero_game_hash(g));
    {
      const HeroSim *sim = hero_game_sim(g);
      printf("kings %d %d, winner %d\n", sim->actor[HERO_PLAYERS].health, sim->actor[HERO_PLAYERS + 1].health, sim->winner);
      for (int i = 0; i < HERO_PIECES; i++)
        if (sim->piece[i].kind)
          printf("piece %d at %d,%d team %d owner %d hp %d\n", sim->piece[i].kind - 1, sim->piece[i].col, sim->piece[i].row,
                 sim->piece[i].team, sim->piece[i].owner, sim->piece[i].hp);
      int fires = 0;
      for (int i = 0; i < HERO_FIRES; i++) fires += sim->fire[i].on;
      if (fires) printf("fires %d\n", fires);
    }
    /* the sound for as long as the steps took: its loudness (the level's
     * music goes on playing on the kept sound chip) */
    long samples = (long)steps * 32000 / HERO_STEP_RATE, got = 0;
    double sum = 0;
    int16_t abuf[1024 * 2];
    for (long done = 0; done < samples; done += 512) {
      hero_audio_run(as, 512);
      int k;
      while ((k = hero_audio_read(as, abuf, 1024)) > 0) {
        for (int i = 0; i < k * 2; i++) sum += (double)abuf[i] * abuf[i];
        got += k;
      }
    }
    printf("sound %ld samples, rms %.0f\n", got, got ? sqrt(sum / (double)(got * 2)) : 0.0);
    uint32_t *fb = calloc((size_t)w * (size_t)h, 4);
    if (cam >= 0 && cam < HERO_ACTORS) {   /* -C ACTOR: the last view on him */
      const HeroActor *o = &hero_game_sim(g)->actor[cam];
      hero_game_render_at(g, fb, w, h, w, hero_mid_x(o), (o->y >> 8) + 16 - h / 6);
    } else
      hero_game_render(g, fb, w, h, w);
    if (png_write_xrgb(argv[4], fb, w, h)) { fprintf(stderr, "can't write %s\n", argv[4]); return 1; }
    free(fb);
    hero_game_destroy(g);
    hero_assets_free(as);
    return 0;
  }
  fprintf(stderr, "unknown command\n");
  return 2;
}
