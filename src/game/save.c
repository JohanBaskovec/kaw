/*
 * Saves (enhanced mode; docs/MENUS.md, "Saves"): six slots the player saves
 * into from the pause menu, and an autosave written when each level starts.
 * Load (the pause menu, the main menu) puts the game back exactly where it was.
 *
 * A save is the whole machine (snes_state_write: portable, versioned), taken
 * at one of two points, which says how it goes on when loaded:
 *  - RESUME_PAUSE: the pause menu's snapshot, taken as the game's pause began
 *    (menus.c, 0E:93AA): loaded, it goes on as Resume does, through the end of
 *    the game's own pause routine (0E:93DF: brighten, rts).
 *  - RESUME_HERE: the autosave, taken at the gameplay loop's step point
 *    (0E:8236, after its VBlank wait) once the level is fully faded in:
 *    loaded, the CPU goes on from there.
 * The game keeps all of its state in its own memory (translated code too:
 * docs/TRANSLATION.md), so the machine's state is all there is to save. Our
 * own additions keep theirs outside it: on a load, orders and blood are
 * forgotten, troops on their way home picked up again (rts.c), a custom
 * level stops. Saves aren't made in custom levels (their data is outside the
 * game's memory).
 *
 * The file: "KAWSAVE" 0, a version word, then chunks (4-letter id, 32-bit
 * length, data), little-endian; unknown chunks are skipped:
 *   INFO  how it resumes (byte), autosave (byte), level ($FE, word),
 *         time (seconds since 1970, 64 bits)
 *   ROMC  the ROM's header checksum and its complement (words), to refuse a
 *         save from another version of the game
 *   CORE  the machine's state: its size (32 bits), then LZ-compressed
 *         (literal / match flags in a byte per 8 items; a match is a 16-bit
 *         distance and a length - 3 byte)
 */
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "kaw_game.h"
#include "kaw_editor.h"
#include "kaw_level.h"

#define MAGIC "KAWSAVE"
#define VERSION 1
#define CODE_GAME_STEP 0x0E8236u
#define CODE_MAP_LOADED 0x0DE407u
#define MAX_FILE (1u << 20)

static struct {
  KawSaveHost host;
  bool installed, have_host;
  bool autosave_due;           /* a level has loaded: the autosave once it's faded in */
  /* slot summaries (KAW_SAVE_SLOTS + 1: 0 the autosave), read when asked */
  KawSaveInfo info[KAW_SAVE_SLOTS + 1];
  bool info_valid;
  /* a save being loaded (kaw_save_take) */
  uint8_t *core; size_t core_n; int resume;
} V;

/* ---- compression (LZ77) ---- */
#define WIN 65535
#define HASH_BITS 15
static size_t lz_compress(const uint8_t *in, size_t n, uint8_t *out, size_t cap) {
  static int32_t head[1 << HASH_BITS];
  int32_t *prev = malloc(n * sizeof *prev);
  if (!prev) return 0;
  for (int i = 0; i < (1 << HASH_BITS); i++) head[i] = -1;
  size_t o = 0, i = 0, flag_at = 0;
  int bit = 8;
  while (i < n) {
    if (bit == 8) { if (o + 1 > cap) { free(prev); return 0; } flag_at = o; out[o++] = 0; bit = 0; }
    size_t best = 0, dist = 0;
    if (i + 3 <= n) {
      uint32_t h = ((uint32_t)in[i] << 16 | (uint32_t)in[i + 1] << 8 | in[i + 2]) * 2654435761u >> (32 - HASH_BITS);
      int chain = 48;
      for (int32_t c = head[h]; c >= 0 && i - (size_t)c <= WIN && chain--; c = prev[c]) {
        size_t l = 0, max = n - i < 258 ? n - i : 258;
        while (l < max && in[c + l] == in[i + l]) l++;
        if (l > best) { best = l; dist = i - (size_t)c; if (l == max) break; }
      }
      prev[i] = head[h]; head[h] = (int32_t)i;
    }
    if (best >= 3) {
      if (o + 3 > cap) { free(prev); return 0; }
      out[o++] = (uint8_t)dist; out[o++] = (uint8_t)(dist >> 8); out[o++] = (uint8_t)(best - 3);
      for (size_t k = 1; k < best; k++) {                     /* (the positions skipped go in the chains too) */
        size_t j = i + k;
        if (j + 3 <= n) {
          uint32_t h = ((uint32_t)in[j] << 16 | (uint32_t)in[j + 1] << 8 | in[j + 2]) * 2654435761u >> (32 - HASH_BITS);
          prev[j] = head[h]; head[h] = (int32_t)j;
        }
      }
      i += best;
    } else {
      if (o + 1 > cap) { free(prev); return 0; }
      out[flag_at] |= (uint8_t)(1 << bit);
      out[o++] = in[i++];
    }
    bit++;
  }
  free(prev);
  return o;
}
static bool lz_decompress(const uint8_t *in, size_t n, uint8_t *out, size_t size) {
  size_t i = 0, o = 0;
  while (o < size) {
    if (i >= n) return false;
    uint8_t flags = in[i++];
    for (int b = 0; b < 8 && o < size; b++) {
      if (flags & (1 << b)) { if (i >= n) return false; out[o++] = in[i++]; continue; }
      if (i + 3 > n) return false;
      size_t dist = in[i] | (in[i + 1] << 8), len = (size_t)in[i + 2] + 3;
      i += 3;
      if (!dist || dist > o || o + len > size) return false;
      for (size_t k = 0; k < len; k++, o++) out[o] = out[o - dist];
    }
  }
  return true;
}

/* ---- the file ---- */
static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v & 0xFFFF); put16(p + 2, v >> 16); }
static uint32_t get16(const uint8_t *p) { return p[0] | (p[1] << 8); }
static uint32_t get32(const uint8_t *p) { return get16(p) | (get16(p + 2) << 16); }

static uint32_t rom_check(Snes *s) { return snes_peek(s, 0x00FFDE) | snes_peek(s, 0x00FFDF) << 8 | (uint32_t)(snes_peek(s, 0x00FFDC) | snes_peek(s, 0x00FFDD) << 8) << 16; }

static uint8_t *chunk(uint8_t *p, const char *id, uint32_t len) { memcpy(p, id, 4); put32(p + 4, len); return p + 8; }

/* a save file from a portable state; returns its size (0: it didn't fit) */
static size_t build_file(Snes *s, const uint8_t *core, size_t core_n, int resume, bool autosave, int level, uint8_t *out, size_t cap) {
  if (cap < 64) return 0;
  uint8_t *p = out;
  memcpy(p, MAGIC, 8); put16(p + 8, VERSION); p += 10;
  uint8_t *d = chunk(p, "INFO", 12);
  d[0] = (uint8_t)resume; d[1] = autosave; put16(d + 2, (uint32_t)level);
  int64_t t = V.have_host && V.host.now ? V.host.now(V.host.user) : (int64_t)time(NULL);
  put32(d + 4, (uint32_t)t); put32(d + 8, (uint32_t)((uint64_t)t >> 32));
  p = d + 12;
  d = chunk(p, "ROMC", 4); put32(d, rom_check(s)); p = d + 4;
  uint8_t *c = p + 8;
  put32(c, (uint32_t)core_n);
  size_t room = cap - (size_t)(c + 4 - out);
  size_t z = lz_compress(core, core_n, c + 4, room);
  if (!z) return 0;
  chunk(p, "CORE", (uint32_t)(4 + z));
  return (size_t)(c + 4 + z - out);
}

/* reads a file: its summary, and the state if `core` is given (malloc'd) */
static bool parse_file(Snes *s, const uint8_t *f, size_t n, KawSaveInfo *info, uint8_t **core, size_t *core_n, int *resume) {
  if (n < 10 || memcmp(f, MAGIC, 8) || get16(f + 8) != VERSION) return false;
  bool have_info = false, rom_ok = false;
  const uint8_t *z = NULL; size_t zn = 0, raw = 0;
  memset(info, 0, sizeof *info);
  for (size_t i = 10; i + 8 <= n; ) {
    uint32_t len = get32(f + i + 4);
    const uint8_t *d = f + i + 8;
    if (len > n - i - 8) return false;
    if (!memcmp(f + i, "INFO", 4) && len >= 12) {
      info->resume = d[0]; info->autosave = d[1]; info->level = (int)get16(d + 2);
      info->time = (int64_t)((uint64_t)get32(d + 4) | (uint64_t)get32(d + 8) << 32);
      have_info = true;
    } else if (!memcmp(f + i, "ROMC", 4) && len >= 4) {
      rom_ok = get32(d) == rom_check(s);
    } else if (!memcmp(f + i, "CORE", 4) && len >= 4) {
      raw = get32(d); z = d + 4; zn = len - 4;
    }
    i += 8 + len;
  }
  if (!have_info || !rom_ok || !z || raw == 0 || raw > MAX_FILE) return false;
  info->used = true;
  if (!core) return true;
  uint8_t *buf = malloc(raw);
  if (!buf || !lz_decompress(z, zn, buf, raw)) { free(buf); return false; }
  *core = buf; *core_n = raw; *resume = info->resume;
  return true;
}

static uint8_t g_file[MAX_FILE];

static bool store(Snes *s, int slot, const uint8_t *core, size_t n, int resume, int level) {
  if (!V.have_host || !V.host.store) return false;
  size_t len = build_file(s, core, n, resume, slot == 0, level, g_file, sizeof g_file);
  if (!len || !V.host.store(V.host.user, slot, g_file, len)) return false;
  V.info_valid = false;
  return true;
}

/* ---- the API (kaw_game.h) ---- */

bool kaw_save_allowed(Snes *s) {
  return V.installed && V.have_host && !kaw_level_playing() && kaw_editor_mode() == KAW_EDITOR_OFF && kaw_in_level(s);
}

/* the pause menu's snapshot (a snes_save_state buffer) into a slot; the
 * level ($FE) as it was then (the pause menu's scene uses it) */
bool kaw_save_snapshot(Snes *s, int slot, const void *snapshot, int level) {
  if (slot < 1 || slot > KAW_SAVE_SLOTS || kaw_level_playing() || kaw_editor_mode() != KAW_EDITOR_OFF) return false;
  size_t n = snes_snapshot_write(snapshot, NULL, 0);
  uint8_t *core = malloc(n);
  if (!core) return false;
  snes_snapshot_write(snapshot, core, n);
  bool ok = store(s, slot, core, n, KAW_RESUME_PAUSE, level);
  free(core);
  return ok;
}

const KawSaveInfo *kaw_save_info(Snes *s, int slot) {
  static KawSaveInfo none;
  if (slot < 0 || slot > KAW_SAVE_SLOTS) return &none;
  if (!V.info_valid) {
    for (int i = 0; i <= KAW_SAVE_SLOTS; i++) {
      size_t n = V.have_host && V.host.fetch ? V.host.fetch(V.host.user, i, g_file, sizeof g_file) : 0;
      if (!n || !parse_file(s, g_file, n, &V.info[i], NULL, NULL, NULL)) memset(&V.info[i], 0, sizeof V.info[i]);
    }
    V.info_valid = true;
  }
  return &V.info[slot];
}

bool kaw_save_any(Snes *s) {
  for (int i = 0; i <= KAW_SAVE_SLOTS; i++) if (kaw_save_info(s, i)->used) return true;
  return false;
}

/* a slot's state, to load (kaw_save_take gives it out) */
bool kaw_save_fetch(Snes *s, int slot) {
  free(V.core); V.core = NULL; V.core_n = 0;
  if (!V.have_host || !V.host.fetch || slot < 0 || slot > KAW_SAVE_SLOTS) return false;
  size_t n = V.host.fetch(V.host.user, slot, g_file, sizeof g_file);
  KawSaveInfo info;
  return n && parse_file(s, g_file, n, &info, &V.core, &V.core_n, &V.resume);
}
const uint8_t *kaw_save_fetched(size_t *n, int *resume) { *n = V.core_n; *resume = V.resume; return V.core; }

/* after a load: our own state, which isn't in the game's memory */
void kaw_save_after_load(Snes *s) {
  kaw_level_play(s, NULL);
  kaw_rts_level_reset();
  kaw_blood_reset();
  kaw_build_reset();
  kaw_info_reset();
  uint16_t n = dp_get(s, DP_ACTIVE_COUNT2);                  /* troops on their way home: on their way again */
  for (uint16_t i = 2; i < n && i < 0x100; i += 2) {
    uint16_t o = wram_get(s, W_ACTIVE_LIST + i);
    if (o >= W_OBJ_POOL && o < 0x1C7D && obj_get(s, o, OBJ_KIND) == 1 && kaw_unit_ghost(s, o)) kaw_rts_ghost_add(s, o);
  }
  V.autosave_due = false;
}

/* the gameplay loop's step point: the autosave once a new level is faded in */
static void on_step(Snes *s, void *user) {
  (void)user;
  if (s->in_shadow || !V.autosave_due || dp_get(s, DP_VBLANK) != 0x8045 || dp_get(s, DP_BRIGHTNESS) != 0x0F) return;
  V.autosave_due = false;
  if (!kaw_save_allowed(s)) return;
  size_t n = snes_state_write(s, NULL, 0);
  uint8_t *core = malloc(n);
  if (!core) return;
  snes_state_write(s, core, n);
  store(s, 0, core, n, KAW_RESUME_HERE, dp_get(s, DP_LEVEL));
  free(core);
}
static void on_map_loaded(Snes *s, void *user) { (void)user; if (!s->in_shadow) V.autosave_due = true; }

void kaw_save_set_host(const KawSaveHost *host) {
  if (host) { V.host = *host; V.have_host = true; }
  else V.have_host = false;
  V.info_valid = false;
}

void kaw_save_install(Snes *s) {
  static Snes *done;
  V.installed = true;
  if (done == s) return;
  done = s;
  snes_set_exec_hook(s, CODE_GAME_STEP, on_step, NULL);
  snes_set_exec_hook(s, CODE_MAP_LOADED, on_map_loaded, NULL);
}
