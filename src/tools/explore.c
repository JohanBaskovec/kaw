/*
 * kaw-explore: a coverage-guided explorer (docs/EXPLORE.md). It plays the
 * game with semi-random input to find code that no test has run yet: from
 * saved machine states it tries short stretches of input, keeps the states
 * where new instructions ran or a new situation came up (a level, a screen,
 * a place in the level), and explores further from those. It runs the
 * original code only (natives off): that's what coverage counts.
 *
 *   kaw-explore ROM -o DIR [options]
 *     -l LEVEL     start in this level ($FE value) as kaw-headless -l -G does;
 *                  without it, from power-on (title, menus, passwords)
 *     -t SECONDS   how long to explore (default 600)
 *     -r SEED      random seed (default 1)
 *     -b FILE      known coverage (a coverage.bin): new code is code not in it
 *     -c           cheats: now and then a sandbox command (docs/SANDBOX.md):
 *                  no enemies, troops refilled, the level ended in one of
 *                  the ways the game handles (7F:6465 = 1 to 7)
 *     -v SECONDS   then check the translated code on the finds: each find's
 *                  stretch of input replayed from the state it started from
 *                  in verify mode (docs/TRANSLATION.md), for up to SECONDS;
 *                  DIR/verify.txt; exit code 3 if verify found differences
 *     -I FILE      start from a recording (the front end's faithful mode, F10)
 *                  or an input file (a find: its level and sandbox commands
 *                  too): replayed from power-on, a state kept every 5 seconds
 *     -u           then replay the finds (and the recording) with the translated
 *                  code on: DIR/untranslated.bin, a profile of what still ran
 *                  as original code (tools/analysis/profile.py ranks it)
 *     -a           with -I and -v: check every 5-second stretch of the
 *                  recording, not only those that ran new code (-t 0: only that)
 *
 * Writes DIR/coverage.bin (one byte per ROM offset: 1 = an instruction
 * started there; no ROM data), DIR/report.txt, and DIR/finds/CELL.inp for
 * each saved state that ran new code: its input from power-on, replayed by
 * `kaw-headless ROM -I FILE` (with -N off, on or verify). States stay in
 * memory only (they hold data from the ROM).
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <zlib.h>
#include "sha256.h"
#include "snes.h"
#include "kaw_game.h"

typedef struct { int frame; uint32_t poll; uint16_t b; } Ev;   /* from that frame; by joypad reads (snes_pad_polls) for the files */
typedef struct { int frame; uint32_t poll; char cmd[40]; } Cmd;
typedef struct {
  int parent, frame;                 /* the state's frame (from power-on) */
  uint32_t polls;                    /* and joypad reads */
  Ev *ev; int nev;                   /* the input from the parent's state to here */
  Cmd *cmd; int ncmd;
  uint8_t *z; unsigned long zn;      /* the state, compressed */
  uint64_t key;
  uint16_t buttons;                  /* held at the end */
  unsigned chosen, found, newcode;
  uint64_t wram;                     /* FNV-1a of WRAM (kaw-headless -S prints it) */
  uint32_t sample[8]; int nsample;   /* some of the new instructions (ROM offsets) */
} Cell;

static Cell *cells; static int ncells, capcells;
static uint8_t *known, *base_cov;   /* coverage so far; the -b baseline */
static int32_t *finder;             /* the cell that first ran each instruction */
static uint32_t *prof;
static long rom_size;
static uint8_t *snap; static size_t snap_size;
static uint64_t rng = 88172645463325252ull;
static unsigned rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (unsigned)(rng >> 11); }
static double rnd01(void) { return (rnd() & 0xFFFFFF) / (double)0x1000000; }

static int warp_level;
static void warp_hook(Snes *s, void *user) {
  (void)user;
  snes_wram(s)[0xFE] = (uint8_t)warp_level;
  snes_wram(s)[0xFF] = 0;
}
static void on_sandbox(void *user, const char *line) { (void)user; (void)line; }
static void run_frame(Snes *s);
static void load_cell(Snes *s, int i);
static FILE *vlog;
static void on_report(void *user, const char *msg) { (void)user; if (vlog) fprintf(vlog, "    %s\n", msg); }
static uint64_t total_mismatches(Snes *s) {
  int n = snes_native_stats(s, NULL, 0);
  SnesNativeStat *st = calloc(n ? n : 1, sizeof *st);
  n = snes_native_stats(s, st, n);
  uint64_t m = 0;
  for (int k = 0; k < n; k++) m += st[k].mismatches;
  free(st);
  return m;
}

/* -v: each find's stretch replayed from its parent's state with natives in
 * verify mode; the profile (which counts the original code verify runs too)
 * shows whether the new code was reached again */
static int rec_states, verify_rec;       /* -I: the states along the recording; -a: check them all */
static int shard_k, shard_n = 1;         /* -s K/N: only the states c with c % N == K (to split one check over CPUs) */
static int verify_finds(Snes *s, double seconds, const char *path) {
  vlog = fopen(path, "w");
  if (!vlog) return 0;
  uint32_t *vprof = calloc(rom_size, sizeof *vprof);
  snes_set_profile(s, vprof, rom_size);
  snes_set_native_report(s, on_report, NULL);
  snes_set_native_mode(s, SNES_NATIVE_VERIFY);
  time_t v0 = time(NULL);
  uint64_t prev = total_mismatches(s);
  int checked = 0, bad = 0, all = 0, left = 0;
  for (int c = 1; c < ncells; c++) {
    if (!cells[c].newcode && !(verify_rec && c < rec_states)) continue;
    if (c % shard_n != shard_k) continue;
    if (difftime(time(NULL), v0) >= seconds) { left++; continue; }
    const Cell *cc = &cells[c];
    int p = cc->parent;
    fprintf(vlog, "state %d (from state %d, frames %d-%d, %u new instructions):\n", c, p, cells[p].frame + 1, cc->frame, cc->newcode);
    load_cell(s, p);
    memset(vprof, 0, rom_size * sizeof *vprof);
    uint16_t b = cells[p].buttons;
    int e = 0, m = 0;
    for (int fr = cells[p].frame + 1; fr <= cc->frame; fr++) {
      while (e < cc->nev && cc->ev[e].frame <= fr) b = cc->ev[e++].b;
      snes_set_joypad(s, 0, b);
      run_frame(s);
      while (m < cc->ncmd && cc->cmd[m].frame <= fr) kaw_sandbox_command(s, cc->cmd[m++].cmd);
    }
    uint64_t now = total_mismatches(s);
    int reached = 0;
    for (int k = 0; k < cc->nsample; k++) reached += vprof[cc->sample[k]] != 0;
    fprintf(vlog, "  %s; %d of %d samples of the new code reached\n", now > prev ? "DIFFERENCES" : "no differences", reached, cc->nsample);
    checked++; bad += now > prev; all += reached == cc->nsample;
    prev = now;
  }
  fprintf(vlog, "\n%d finds checked (%d not, out of time): %d with differences; the new code reached again in %d\n", checked, left, bad, all);
  fclose(vlog); vlog = NULL;
  printf("verify: %d finds checked, %d with differences, new code reached again in %d (%s)\n", checked, bad, all, path);
  snes_set_native_mode(s, SNES_NATIVE_OFF);
  snes_set_profile(s, prof, rom_size);
  free(vprof);
  return bad + left * (verify_rec != 0);   /* (-a: all of them must be checked) */
}

static void run_frame(Snes *s) {
  int16_t buf[4096];
  snes_run_frame(s);
  while (snes_audio_read(s, buf, 2048) > 0) {}
}

/* -u: each find's stretch (and the recording's, with -I) replayed with the
 * translated code on; the instructions still run as original code there are
 * what's left to translate: DIR/untranslated.bin, a CPU profile as
 * kaw-headless -p writes (tools/analysis/profile.py ranks it by function) */
/* the CPU in a frame wait (lda $aa / lda $4212 just before or at the PC):
 * the game is idle, not in the middle of a routine */
static bool idle(Snes *s) {
  uint32_t pc = snes_cpu_pc(s);
  for (uint32_t a = pc - 6; a <= pc; a++)
    if ((snes_peek(s, a) == 0xA5 && snes_peek(s, a + 1) == 0xAA) ||
        (snes_peek(s, a) == 0xAD && snes_peek(s, a + 1) == 0x12 && snes_peek(s, a + 2) == 0x42)) return true;
  return false;
}
/* and the instructions the interpreter ran there (the CPU trace, as
 * kaw-headless -t writes it; the frame waits are native resume points, so
 * they aren't in it, and the pass of a wait loop a stretch's state was saved
 * in is left out): DIR/untranslated.trace, each instruction once with its
 * count and its first trace line. The regression wants none along each
 * recording. */
static struct { long n; bool on; uint32_t *count; char (*first)[96]; } utrace;
static void untranslated_trace(void *user, const char *line) {
  if (!utrace.on || idle((Snes *)user)) return;   /* (a stretch saved inside a wait loop finishes that pass) */
  utrace.n++;
  uint32_t pc = snes_cpu_pc((Snes *)user), at = (pc >> 16) * 0x8000u + (pc & 0x7FFF);
  if (!(pc & 0x8000) || at >= (uint32_t)rom_size) at = 0;     /* (outside the ROM: one line) */
  if (!utrace.count[at]++) snprintf(utrace.first[at], sizeof utrace.first[at], "%s", line);
}
static void untranslated(Snes *s, const char *path) {
  uint32_t *uprof = calloc(rom_size, sizeof *uprof), *scratch = calloc(rom_size, sizeof *scratch);
  char tpath[1100];
  snprintf(tpath, sizeof tpath, "%.*s.trace", (int)(strlen(path) - 4), path);
  utrace.n = 0; utrace.on = false;
  utrace.count = calloc(rom_size, sizeof *utrace.count);
  utrace.first = calloc(rom_size, sizeof *utrace.first);
  snes_set_trace(s, untranslated_trace, s);
  snes_set_native_mode(s, SNES_NATIVE_ON);
  int n = 0;
  for (int c = 1; c < ncells; c++) {
    if (!cells[c].newcode && c >= rec_states) continue;
    const Cell *cc = &cells[c];
    int p = cc->parent;
    load_cell(s, p);
    /* the state may have been saved in the middle of an original routine
     * (natives were off): count only once the game is idle */
    bool settled = idle(s);
    snes_set_profile(s, settled ? uprof : scratch, rom_size);
    utrace.on = settled;
    uint16_t b = cells[p].buttons;
    int e = 0, m = 0;
    for (int fr = cells[p].frame + 1; fr <= cc->frame; fr++) {
      while (e < cc->nev && cc->ev[e].frame <= fr) b = cc->ev[e++].b;
      snes_set_joypad(s, 0, b);
      run_frame(s);
      while (m < cc->ncmd && cc->cmd[m].frame <= fr) kaw_sandbox_command(s, cc->cmd[m++].cmd);
      if (!settled && idle(s)) { settled = true; snes_set_profile(s, uprof, rom_size); utrace.on = true; }
    }
    n += settled;
  }
  utrace.on = false;
  snes_set_trace(s, NULL, NULL);
  FILE *tf = fopen(tpath, "w");                               /* each instruction once: its count, its first line */
  long distinct = 0;
  for (long i = 0; i < rom_size; i++)
    if (utrace.count[i]) { distinct++; if (tf) fprintf(tf, "%10u  %s\n", utrace.count[i], utrace.first[i]); }
  if (tf) fclose(tf);
  free(utrace.count); free(utrace.first);
  FILE *f = fopen(path, "wb");
  if (f) { fwrite(uprof, sizeof *uprof, rom_size, f); fclose(f); }
  long left = 0, left_new = 0;
  for (long i = 0; i < rom_size; i++) if (uprof[i]) { left++; left_new += !base_cov[i]; }
  printf("untranslated: %d stretches replayed with natives on (counted once idle), %ld instructions still original (%ld not in the baseline): %s\n",
         n, left, left_new, path);
  printf("untranslated: %ld instructions interpreted (frame waits aside), %ld different: %s\n", utrace.n, distinct, tpath);
  snes_set_native_mode(s, SNES_NATIVE_OFF);
  snes_set_profile(s, prof, rom_size);
  free(uprof); free(scratch);
}

static uint16_t w16(Snes *s, uint32_t a) { const uint8_t *w = snes_wram(s); return (uint16_t)(w[a] | w[a + 1] << 8); }

/* the situation, for the archive: level, VBlank handler (the screen),
 * outcome, and in a level the leader's place (64-pixel squares) and how
 * many units are out */
static uint64_t cell_key(Snes *s) {
  uint64_t k = snes_wram(s)[0xFE];
  k = k * 131 + w16(s, 0x00);
  k = k * 131 + w16(s, 0x16465);
  if (kaw_in_level(s)) {
    uint16_t lead = w16(s, 0xFC);
    if (lead >= 0x07E7 && lead < 0x1C7D) {
      k = k * 131 + (uint16_t)((int16_t)w16(s, lead) >> 6);
      k = k * 131 + (uint16_t)((int16_t)w16(s, lead + 4) >> 6);
    }
    k = k * 131 + (w16(s, 0x16417) + 3) / 4;
  }
  return k;
}
static int find_key(uint64_t k) { for (int i = 0; i < ncells; i++) if (cells[i].key == k) return i; return -1; }

/* a crash: the BRK / COP vector (00:801D, never run in play) ran, or code
 * in the banks that hold only data (05-0A, 0C) */
static bool crashed(void) {
  if (prof[0x001D]) return true;
  for (long b = 5; b <= 0x0C; b++) {
    if (b == 0x0B) continue;
    for (long i = b << 15; i < (b + 1) << 15 && i < rom_size; i++) if (prof[i]) return true;
  }
  return false;
}

/* new instructions since the last scan (the profile counts master cycles
 * per instruction start) */
static uint32_t last_new[8]; static int nlast_new;
static int scan(int cell) {
  int n = 0;
  nlast_new = 0;
  for (long i = 0; i < rom_size; i++) {
    if (!prof[i]) continue;
    prof[i] = 0;
    if (!known[i]) {
      known[i] = 1; finder[i] = cell; n++;
      if (nlast_new < 8 && (nlast_new == 0 || i - (long)last_new[nlast_new - 1] > 64)) last_new[nlast_new++] = (uint32_t)i;
    }
  }
  return n;
}

static int add_cell(Snes *s, int parent, const Ev *ev, int nev, const Cmd *cmd, int ncmd, uint16_t buttons, uint64_t key) {
  if (ncells == capcells) { capcells = capcells ? capcells * 2 : 256; cells = realloc(cells, capcells * sizeof *cells); }
  Cell *c = &cells[ncells];
  memset(c, 0, sizeof *c);
  c->parent = parent; c->frame = (int)snes_frame_count(s); c->polls = snes_pad_polls(s); c->key = key; c->buttons = buttons;
  c->ev = nev ? malloc(nev * sizeof *ev) : NULL; c->nev = nev; if (nev) memcpy(c->ev, ev, nev * sizeof *ev);
  c->cmd = ncmd ? malloc(ncmd * sizeof *cmd) : NULL; c->ncmd = ncmd; if (ncmd) memcpy(c->cmd, cmd, ncmd * sizeof *cmd);
  c->wram = 1469598103934665603ull;
  for (int i = 0; i < 0x20000; i++) c->wram = (c->wram ^ snes_wram(s)[i]) * 1099511628211ull;
  snes_save_state(s, snap);
  c->zn = compressBound(snap_size);
  c->z = malloc(c->zn);
  compress2(c->z, &c->zn, snap, snap_size, 1);
  c->z = realloc(c->z, c->zn);
  return ncells++;
}
/* -I: a recording (the front end's, docs/EXPLORE.md) played from power-on as
 * the first states: its joypad by reads, as kaw-headless -I */
static struct { uint32_t poll; uint16_t b; } *rec_in; static int rec_n, rec_frames, rec_level;
static Cmd *rec_cmd; static int rec_ncmd;  /* its sandbox commands (pN!...: a find's cheats), by reads */
static uint16_t rec_b;                     /* what the last latch got */
static uint16_t rec_source(void *user, uint32_t poll) {
  (void)user;
  static int k;
  while (k < rec_n && rec_in[k].poll <= poll) rec_b = rec_in[k++].b;
  return rec_b;
}
static bool read_recording(const char *path) {
  FILE *f = fopen(path, "r");
  if (!f) return false;
  char line[256]; int cap = 0;
  while (fgets(line, sizeof line, f)) {
    unsigned p; char t[64];
    if (sscanf(line, "frames %d", &rec_frames) == 1) continue;
    if (sscanf(line, "level %d", &rec_level) == 1) continue;  /* (a find from -l: warped there, as kaw-headless -I) */
    if (sscanf(line, "p%u:%63s", &p, t) == 2) {
      uint16_t b = 0;
      for (const char *c = t; *c; c++)
        b |= *c == 'B' ? SNES_PAD_B : *c == 'Y' ? SNES_PAD_Y : *c == 's' ? SNES_PAD_SELECT : *c == 'S' ? SNES_PAD_START :
             *c == 'U' ? SNES_PAD_UP : *c == 'D' ? SNES_PAD_DOWN : *c == 'L' ? SNES_PAD_LEFT : *c == 'R' ? SNES_PAD_RIGHT :
             *c == 'A' ? SNES_PAD_A : *c == 'X' ? SNES_PAD_X : *c == 'l' ? SNES_PAD_L : *c == 'r' ? SNES_PAD_R : 0;
      if (rec_n == cap) { cap = cap ? cap * 2 : 1024; rec_in = realloc(rec_in, cap * sizeof *rec_in); }
      rec_in[rec_n].poll = p; rec_in[rec_n].b = b; rec_n++;
    } else if (sscanf(line, "p%u!%39[^\r\n]", &p, t) == 2) {
      rec_cmd = realloc(rec_cmd, (rec_ncmd + 1) * sizeof *rec_cmd);
      rec_cmd[rec_ncmd] = (Cmd){ 0, p, "" };
      snprintf(rec_cmd[rec_ncmd].cmd, sizeof rec_cmd[0].cmd, "%.39s", t); rec_ncmd++;
    }
  }
  fclose(f);
  return rec_frames > 0;
}

static void load_cell(Snes *s, int i) {
  uLongf n = snap_size;
  uncompress(snap, &n, cells[i].z, cells[i].zn);
  snes_load_state(s, snap);
}

static void buttons_text(uint16_t b, char *out) {
  static const struct { uint16_t bit; char c; } m[] = {
    { SNES_PAD_B, 'B' }, { SNES_PAD_Y, 'Y' }, { SNES_PAD_SELECT, 's' }, { SNES_PAD_START, 'S' },
    { SNES_PAD_UP, 'U' }, { SNES_PAD_DOWN, 'D' }, { SNES_PAD_LEFT, 'L' }, { SNES_PAD_RIGHT, 'R' },
    { SNES_PAD_A, 'A' }, { SNES_PAD_X, 'X' }, { SNES_PAD_L, 'l' }, { SNES_PAD_R, 'r' } };
  int n = 0;
  for (size_t k = 0; k < sizeof m / sizeof m[0]; k++) if (b & m[k].bit) out[n++] = m[k].c;
  if (!n) out[n++] = '-';
  out[n] = 0;
}

/* the input from power-on to cell i, as kaw-headless -I reads it */
static void write_inp(const char *path, int i) {
  int chain[4096], n = 0;
  for (int c = i; c >= 0 && n < 4096; c = cells[c].parent) chain[n++] = c;
  FILE *f = fopen(path, "w");
  if (!f) return;
  fprintf(f, "# kaw-explore: cell %d, frame %d (kaw-headless ROM -I %s)\n", i, cells[i].frame, path);
  fprintf(f, "# wram %016llx\n", (unsigned long long)cells[i].wram);
  if (warp_level) fprintf(f, "level %d\n", warp_level);
  fprintf(f, "frames %d\npolls %u\n", cells[i].frame, cells[i].polls);
  for (int k = n - 1; k >= 0; k--) {
    const Cell *c = &cells[chain[k]];
    int e = 0, m = 0;
    while (e < c->nev || m < c->ncmd) {               /* in frame order (inputs before commands of a frame) */
      if (e < c->nev && (m >= c->ncmd || c->ev[e].poll <= c->cmd[m].poll)) {
        char t[16]; buttons_text(c->ev[e].b, t); fprintf(f, "p%u:%s\n", c->ev[e].poll, t); e++;
      } else { fprintf(f, "p%u!%s\n", c->cmd[m].poll, c->cmd[m].cmd); m++; }
    }
  }
  fclose(f);
}

static int pick(void) {
  double tot = 0;
  for (int i = 0; i < ncells; i++) {
    const Cell *c = &cells[i];
    tot += (1.0 + 2.0 * c->found) / sqrt(1.0 + c->chosen);
  }
  double r = rnd01() * tot;
  for (int i = 0; i < ncells; i++) {
    const Cell *c = &cells[i];
    r -= (1.0 + 2.0 * c->found) / sqrt(1.0 + c->chosen);
    if (r <= 0) return i;
  }
  return ncells - 1;
}

/* hold a random combination of 0-3 buttons for 1-30 frames (Start rarely, as kaw-headless -R) */
static uint16_t random_buttons(int *hold, uint16_t b, bool start_ok) {
  if ((*hold)-- > 0) return b;
  b = 0;
  int n = rnd() % 4;
  for (int k = 0; k < n; k++) {
    uint16_t bit = (uint16_t)(1u << (4 + rnd() % 12));
    if (bit == SNES_PAD_START && (!start_ok || (rnd() & 31))) continue;
    b |= bit;
  }
  *hold = 1 + rnd() % 30;
  return b;
}

int main(int argc, char **argv) {
  if (argc < 2) { fprintf(stderr, "usage: %s ROM -o DIR [-l LEVEL] [-t SECONDS] [-r SEED] [-b coverage.bin] [-c] [-v SECONDS] [-u] [-I recording.inp [-a] [-s K/N]]\n", argv[0]); return 2; }
  const char *out = NULL, *base_path = NULL, *rec_path = NULL;
  double seconds = 600, verify_seconds = 0;
  int cheats = 0, want_untranslated = 0;
  for (int i = 2; i < argc; i++) {
    if (!strcmp(argv[i], "-o") && i + 1 < argc) out = argv[++i];
    else if (!strcmp(argv[i], "-l") && i + 1 < argc) warp_level = atoi(argv[++i]);
    else if (!strcmp(argv[i], "-t") && i + 1 < argc) seconds = atof(argv[++i]);
    else if (!strcmp(argv[i], "-r") && i + 1 < argc) { rng ^= (uint64_t)atoll(argv[++i]) * 0x9E3779B97F4A7C15ull; if (!rng) rng = 1; }
    else if (!strcmp(argv[i], "-b") && i + 1 < argc) base_path = argv[++i];
    else if (!strcmp(argv[i], "-c")) cheats = 1;
    else if (!strcmp(argv[i], "-v") && i + 1 < argc) verify_seconds = atof(argv[++i]);
    else if (!strcmp(argv[i], "-I") && i + 1 < argc) rec_path = argv[++i];
    else if (!strcmp(argv[i], "-a")) verify_rec = 1;
    else if (!strcmp(argv[i], "-s") && i + 1 < argc) {
      if (sscanf(argv[++i], "%d/%d", &shard_k, &shard_n) != 2 || shard_n < 1 || shard_k < 0 || shard_k >= shard_n) { fprintf(stderr, "-s K/N: 0 <= K < N\n"); return 2; }
    }
    else if (!strcmp(argv[i], "-u")) want_untranslated = 1;
  }
  if (rec_path) {
    if (!read_recording(rec_path)) { fprintf(stderr, "%s: can't read it (an input file with frames and pN: lines)\n", rec_path); return 1; }
    warp_level = rec_level;                          /* (it starts from power-on; its own inputs get into the level) */
  }
  if (!out) { fprintf(stderr, "-o DIR is needed\n"); return 2; }
  FILE *f = fopen(argv[1], "rb");
  if (!f) { perror(argv[1]); return 1; }
  fseek(f, 0, SEEK_END); rom_size = ftell(f); fseek(f, 0, SEEK_SET);
  uint8_t *rom = malloc(rom_size);
  if (fread(rom, 1, rom_size, f) != (size_t)rom_size) return 1;
  fclose(f);
  KawRomCheck check = kaw_check_rom(rom, rom_size);
  if (check != KAW_ROM_OK) fprintf(stderr, "warning: %s\n", kaw_rom_message(check));

  mkdir(out, 0777);
  char path[1024];
  snprintf(path, sizeof path, "%s/finds", out); mkdir(path, 0777);
  known = calloc(rom_size, 1); base_cov = calloc(rom_size, 1);
  finder = malloc(rom_size * sizeof *finder);
  for (long i = 0; i < rom_size; i++) finder[i] = -1;
  prof = calloc(rom_size, sizeof *prof);
  if (base_path) {
    FILE *b = fopen(base_path, "rb");
    if (!b || fread(base_cov, 1, rom_size, b) != (size_t)rom_size) { fprintf(stderr, "%s: can't read it\n", base_path); return 1; }
    fclose(b);
    memcpy(known, base_cov, rom_size);
  }

  /* the machine as kaw-headless -N off -I sets it up */
  Snes *s = snes_create();
  if (snes_load_rom(s, rom, rom_size) != SNES_ROM_OK) { fprintf(stderr, "unsupported ROM\n"); return 1; }
  kaw_install_natives(s);
  kaw_sandbox_install(s, on_sandbox, NULL);
  if (warp_level) {
    static const uint32_t after_reset[] = { 0x0E8066, 0x0E8128, 0x0E8184, 0x0EED66 };
    for (int k = 0; k < 4; k++) snes_set_exec_hook(s, after_reset[k], warp_hook, NULL);
  }
  snes_set_native_mode(s, SNES_NATIVE_OFF);
  snes_set_profile(s, prof, rom_size);
  snap_size = snes_state_size();
  snap = malloc(snap_size);

  /* the root: power-on, or into the level as kaw-headless -G does (Start
   * every 40 frames from frame 700 until a level runs, fully bright) */
  static Ev ev[100000]; static Cmd cmd[1000];
  int nev = 0, ncmd = 0;
  uint16_t b = 0;
  if (warp_level && !rec_n) {
    for (int fr = 1; fr < 20000; fr++) {
      if (fr >= 700 && kaw_in_level(s) && snes_wram(s)[0x96] == 15) break;
      uint16_t nb = fr >= 700 && (fr - 700) % 40 < 3 ? SNES_PAD_START : 0;
      bool changed = nb != b || fr == 1;
      b = nb;
      snes_set_joypad(s, 0, b);
      run_frame(s);
      if (changed) ev[nev++] = (Ev){ fr, snes_pad_polls(s), b };   /* (keyed by the reads at the latch that took it) */
    }
    if (!kaw_in_level(s)) { fprintf(stderr, "level %d: didn't get in\n", warp_level); return 1; }
  }
  int cur;
  if (rec_n) {
    /* the recording: a state every 5 seconds along it, each a starting point */
    snes_set_pad_source(s, rec_source, NULL);
    cur = -1;
    int rec_new = 0;
    int kc = 0;
    for (int fr = 1; fr <= rec_frames; fr++) {
      run_frame(s);
      bool changed = rec_b != b || fr == 1;
      b = rec_b;
      if (changed) ev[nev++] = (Ev){ fr, snes_pad_polls(s), b };
      while (kc < rec_ncmd && rec_cmd[kc].poll <= snes_pad_polls(s) && ncmd < 1000) {   /* (as kaw-headless -I) */
        cmd[ncmd] = rec_cmd[kc++]; cmd[ncmd].frame = fr;
        kaw_sandbox_command(s, cmd[ncmd++].cmd);
      }
      if (fr % 300 && fr < rec_frames && nev < 99000) continue;
      int n = scan(ncells);
      int c = add_cell(s, cur, ev, nev, cmd, ncmd, b, cell_key(s));
      cells[c].newcode = n;
      memcpy(cells[c].sample, last_new, sizeof last_new); cells[c].nsample = nlast_new;
      if (n) { snprintf(path, sizeof path, "%s/finds/%05d.inp", out, c); write_inp(path, c); }
      rec_new += n;
      cur = c; nev = 0; ncmd = 0;
    }
    snes_set_pad_source(s, NULL, NULL);
    rec_states = ncells;
    long cov = 0;
    for (long i = 0; i < rom_size; i++) cov += known[i];
    printf("recording %s: %d frames, %d states, %d instructions new%s (%ld run in all), wram %016llx at the end\n", rec_path,
           rec_frames, ncells, rec_new, base_path ? " over the baseline" : "", cov, (unsigned long long)cells[cur].wram);
    fflush(stdout);
  } else {
    int root_new = scan(0);
    cur = add_cell(s, -1, ev, nev, cmd, 0, b, cell_key(s));
    cells[cur].newcode = root_new;
  }

  time_t t0 = time(NULL), last = t0;
  uint64_t frames = 0;
  unsigned segments = 0, crashes = 0;
  static const char *const cheat_list[] = {
    "noenemies", "army:20,20,20,20,20,20,20",       /* (outcomes 1-7: the game writes 1, 2, 3 and 6; 0 and 8 on aren't handlers) */
    "poke:7F6465:1", "poke:7F6465:2", "poke:7F6465:3", "poke:7F6465:4", "poke:7F6465:5", "poke:7F6465:6", "poke:7F6465:7" };
  while (difftime(time(NULL), t0) < seconds) {
    int from = pick();
    cells[from].chosen++;
    load_cell(s, from);
    memset(prof, 0, rom_size * sizeof *prof);
    cur = from; nev = 0; ncmd = 0;
    b = cells[from].buttons;
    int hold = 0, len = 60 + rnd() % 240, since = 0, found = 0;
    bool start_ok = !(warp_level || rec_n) || rnd() % 8 == 0;          /* (Start pauses: rarely in a level) */
    for (int k = 1; k <= len; k++) {
      uint16_t nb = random_buttons(&hold, b, start_ok);
      bool changed = nb != b;
      b = nb;
      snes_set_joypad(s, 0, b);
      run_frame(s);
      if (changed) ev[nev++] = (Ev){ (int)snes_frame_count(s), snes_pad_polls(s), b };
      frames++;
      if (cheats && k == 1 && kaw_in_level(s) && rnd() % 25 == 0) {
        const char *c = cheat_list[rnd() % (sizeof cheat_list / sizeof cheat_list[0])];
        cmd[ncmd].frame = (int)snes_frame_count(s); cmd[ncmd].poll = snes_pad_polls(s); snprintf(cmd[ncmd].cmd, sizeof cmd[0].cmd, "%s", c); ncmd++;
        kaw_sandbox_command(s, c);
      }
      if (prof[0x001D]) { crashes++; break; }        /* (a crash: nothing from it is kept) */
      if (++since < 30 && k < len) continue;
      since = 0;
      if (crashed()) { crashes++; break; }
      int n = scan(ncells);
      uint64_t key = cell_key(s);
      if (n || find_key(key) < 0) {
        int c = add_cell(s, cur, ev, nev, cmd, ncmd, b, key);
        cells[c].newcode = n;
        memcpy(cells[c].sample, last_new, sizeof last_new); cells[c].nsample = nlast_new;
        if (n) {
          found = 1;
          snprintf(path, sizeof path, "%s/finds/%05d.inp", out, c);
          write_inp(path, c);
        }
        cur = c; nev = 0; ncmd = 0;
      }
    }
    if (found) cells[from].found++;
    segments++;
    if (difftime(time(NULL), last) >= 30) {
      last = time(NULL);
      long cov = 0, extra = 0;
      for (long i = 0; i < rom_size; i++) { cov += known[i]; extra += known[i] && !base_cov[i]; }
      printf("%4.0f s: %d states, %u tries (%u crashed), %llu frames (%.0f/s), %ld instructions run, %ld new\n",
             difftime(last, t0), ncells, segments, crashes, (unsigned long long)frames, frames / difftime(last, t0), cov, extra);
      fflush(stdout);
    }
  }

  if (want_untranslated) { snprintf(path, sizeof path, "%s/untranslated.bin", out); untranslated(s, path); }
  int verify_bad = 0;
  if (verify_seconds > 0) { snprintf(path, sizeof path, "%s/verify.txt", out); verify_bad = verify_finds(s, verify_seconds, path); }

  /* coverage and the report */
  snprintf(path, sizeof path, "%s/coverage.bin", out);
  FILE *cf = fopen(path, "wb");
  if (cf) { fwrite(known, 1, rom_size, cf); fclose(cf); }
  snprintf(path, sizeof path, "%s/report.txt", out);
  FILE *r = fopen(path, "w");
  if (!r) return 1;
  long cov = 0, extra = 0;
  for (long i = 0; i < rom_size; i++) { cov += known[i]; extra += known[i] && !base_cov[i]; }
  if (rec_path) fprintf(r, "from the recording %s (%d frames)\n", rec_path, rec_frames);
  fprintf(r, "level %d, %.0f s, %d states, %u tries (%u crashed), %llu frames, cheats %s\n", warp_level, seconds, ncells, segments,
          crashes, (unsigned long long)frames, cheats ? "on" : "off");
  fprintf(r, "instructions run: %ld, new (not in the baseline): %ld\n\nnew code (bank:start-end, instructions, found by state):\n", cov, extra);
  for (long i = 0; i < rom_size; ) {
    if (!(known[i] && !base_cov[i])) { i++; continue; }
    long j = i, n = 0, last_new = i;
    while (j < rom_size && j - last_new < 24) { if (known[j] && !base_cov[j]) { n++; last_new = j; } j++; }
    fprintf(r, "  %02lX:%04lX-%04lX %4ld  state %d\n", i >> 15, 0x8000 | (i & 0x7FFF), 0x8000 | (last_new & 0x7FFF), n, finder[i]);
    i = last_new + 1;
  }
  fclose(r);
  printf("done: %d states, %ld instructions run, %ld new; %s/report.txt\n", ncells, cov, extra, out);
  return verify_bad ? 3 : 0;               /* 3: verify found differences */
}
