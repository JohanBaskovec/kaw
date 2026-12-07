/*
 * kaw-headless: run the game without a window.
 *
 *   kaw-headless ROM [options]
 *     -n FRAMES          frames to run (default 600)
 *     -s FRAME:PATH.png  save a screenshot after FRAME (repeatable)
 *     -b                 draw the blood (blood.c) on those screenshots
 *     -Y DIR             saves (the menus' Save / Load, the autosave) as files
 *                        DIR/save-N.kawsave (N 0 = the autosave); with -O
 *     -t PATH            write a CPU trace (one line per instruction)
 *     -T N               stop tracing after N instructions
 *     -J PATH            list the object handlers entered (0E:8775 jmp ($0024,x),
 *                        0E:877A jmp ($001C,x)): one line per target, with its
 *                        count (tools/analysis/liveness.py)
 *     -H ADDR            start the trace only when the instruction at ADDR
 *                        (24-bit hex, e.g. 0EC75A) first runs (with -T: for N)
 *     -i FRAME:BUTTONS   from FRAME on, hold buttons (e.g. 700:S, 750:-)
 *                        letters: B Y s(elect) S(tart) U D L R A X l r ; '-' = none
 *     -m                 plug a mouse into port 1 instead of a joypad; -i letters
 *                        then mean: A = left button, B = right button, U/D/L/R =
 *                        move 2 counts a frame
 *     -M FRAME           plug the mouse in at FRAME (a joypad until then)
 *     -a PATH.raw        dump audio (stereo s16le, 32 kHz)
 *     -E LEVEL[:empty]   the level editor on a new level from LEVEL (with -O:
 *                        from the main menu, as its Editor screen does)
 *     -L PATH            play this level file (docs/EDITOR.md): its base
 *                        level is started as with -l
 *     -l LEVEL           start this level ($FE value, e.g. 1 = Real World 1) when
 *                        the game is started (press Start from frame 700)
 *     -p PATH[:FRAME]    write a CPU profile (master cycles per ROM offset, binary
 *                        uint32 array), from FRAME on (default 1); summarise with
 *                        tools/analysis/profile.py
 *     -R SEED            random buttons from frame 1300 on (like the MAME monkey
 *                        script), for exercising code in verify mode
 *     -N MODE            native (translated) code: off, on, verify (default on)
 *     -W PIXELS          widescreen: this many extra pixels each side (screenshots
 *                        are then that much wider)
 *     -S                 print a hash of WRAM after the last frame (compare runs)
 *     -O                 in-game menus (Options, pause menu) as in the front
 *                        ends, with settings kept in memory (prints changes,
 *                        and at the end the menu screen and whether a level runs)
 *     -G                 get into a level: from frame 700, press Start every 40
 *                        frames until a level runs with the screen fully
 *                        bright (A instead while the pause menu is up); -i
 *                        inputs take over after that
 *     -g FRAME           with -G: the frame the level is reached is numbered
 *                        FRAME, and the frames after it from there, so inputs
 *                        keep their place in the level when translated code
 *                        makes the way in a frame shorter or longer
 *     -D FRAME:PATH      dump memory after FRAME (0: the last frame): WRAM (128 KB), VRAM (64 KB),
 *                        CGRAM (512 bytes), OAM (544 bytes), in that order
 *     -Z ZOOM:FRAME:PATH.png  save the zoomed view (as the front ends compose it,
 *                        2x, nearest) after FRAME, e.g. -Z 0.5:3000:out.png
 *     -V ZOOM            the mouse over the whole zoomed view at ZOOM, as the
 *                        front ends do (with -W: that frame width); -i
 *                        motion is then in frame pixels
 *     -K FRAME           mouse & keyboard controls (src/game/rts.c) from FRAME on:
 *                        the SNES Mouse plugged in, driven by -k (prints the
 *                        leader, the camera and the panel state at the end)
 *     -k FRAME:X:Y:FLAGS from FRAME on, the computer's pointer at X, Y (frame
 *                        pixels: the 256 + 2 * wide frame, through the -V
 *                        view) with FLAGS held: L R M buttons, w a s d keys,
 *                        c (Space: the camera back on the leader), p (pause),
 *                        t (a finger: not hovering, as the touch controls);
 *                        '-' = none
 *     -o FRAME           list the active objects after FRAME (address, position,
 *                        unit type / group, kind, handler, health, collision
 *                        type; "G" = in the player's unit groups at 07:39)
 *     -e FRAME:COMMAND   a sandbox command at FRAME (src/game/sandbox.c,
 *                        docs/SANDBOX.md): list, templates, noenemies, kill:OBJ,
 *                        army:N0,..,N6, floor:X0:X1:Y, spawn:TEMPLATE:X:Y,
 *                        move:OBJ:X:Y (it runs at the next gameplay frame)
 *     -I FILE            replay an input file (kaw-explore's finds, docs/EXPLORE.md):
 *                        "level N" (as -l), "frames N" (as -n, unless -n is
 *                        given), "pREADS:BUTTONS" (joypad 1 from that many of
 *                        the game's joypad reads on: in step whatever the
 *                        timing), "pREADS!COMMAND" (a sandbox command once
 *                        the reads get there), "FRAME:BUTTONS" / "FRAME!COMMAND"
 *                        (by frame, as -i / -e); "polls N" (with -Q: stop
 *                        at the frame the reads get there, not at "frames")
 *     -P STEP[:DIR]      with -I: every STEP joypad reads, print a WRAM hash
 *                        as the joypad is latched (with DIR: save WRAM to
 *                        DIR/pREADS.bin), to compare runs in different modes
 *     -Q                 with -I: stop when the game's joypad reads reach the
 *                        file's "polls" (the same point in the game with natives
 *                        on or off, whose frames differ)
 *     -x SPEED           simulate playing at SPEED (e.g. 2) with "music at
 *                        normal speed": per 1/60 s of simulated real time, run
 *                        SPEED frames and 533 audio samples
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "png.h"
#include "sha256.h"
#include "snes.h"
#include "kaw_game.h"
#include "kaw_level.h"
#include "kaw_editor.h"

typedef struct { int frame; char path[512]; } Shot;

/* -O: a front end for the in-game menus that keeps the settings in memory */
static int opt_value[KAW_OPT_COUNT] = { 1, 100, 0, 0, 0 };
static int opt_get(void *u, KawOption o) { (void)u; return opt_value[o]; }
static void opt_set(void *u, KawOption o, int v) { (void)u; opt_value[o] = v; printf("option %d = %d\n", (int)o, v); }
static const char *opt_key(void *u, int k) {
  (void)u;
  static const char *const names[KAW_KEY_COUNT] = { "Up", "Down", "Left", "Right", "Enter", "RShift", "X", "Z", "S", "A", "Q", "W" };
  return names[k];
}
static int opt_capturing_key = -1;
static void opt_capture(void *u, int k) { (void)u; opt_capturing_key = k; printf("capture key %d\n", k); }
static bool opt_capturing(void *u) { (void)u; return opt_capturing_key >= 0; }
static void opt_reset(void *u) { (void)u; printf("reset keys\n"); }
typedef struct { int frame; uint16_t buttons; } Input;
typedef struct { int frame; char cmd[96]; } FileCmd;
/* -I's inputs by joypad reads: the buttons latched at read count `poll` */
static Input *poll_in; static int npoll_in;
static int poll_step; static const char *poll_dir; static uint32_t poll_next;   /* -P */
/* -P: WRAM as the joypad is latched (the start of VBlank), the same instant
 * of the game in every mode */
static void poll_state(Snes *s, uint32_t poll) {
  if (poll_step <= 0 || poll < poll_next) return;
  const uint8_t *w = snes_wram(s);
  uint64_t h = 0xcbf29ce484222325ull;
  for (int k = 0; k < 0x20000; k++) { h ^= w[k]; h *= 0x100000001b3ull; }
  printf("poll %u frame %llu wram %016llx\n", poll, (unsigned long long)snes_frame_count(s), (unsigned long long)h);
  fflush(stdout);   /* (verify mode reports on stderr, to the same file in the regression) */
  if (poll_dir) {
    char pth[600]; snprintf(pth, sizeof pth, "%s/p%u.bin", poll_dir, poll);
    FILE *pf = fopen(pth, "wb"); if (pf) { fwrite(w, 1, 0x20000, pf); fclose(pf); }
  }
  while (poll_next <= poll) poll_next += (uint32_t)poll_step;
}
static uint16_t poll_source(void *user, uint32_t poll) {
  poll_state(user, poll);
  static int k; static uint16_t b;
  while (k < npoll_in && (uint32_t)poll_in[k].frame <= poll) b = poll_in[k++].buttons;
  return b;
}

static FILE *trace_file;
static long trace_left = -1;
static long trace_after_hook = -1;   /* -H: trace_left once the hook fires */
static void trace_hook(Snes *s, void *user) {
  (void)s; (void)user;
  if (trace_after_hook != -2) { trace_left = trace_after_hook; trace_after_hook = -2; }
}
static void on_trace(void *user, const char *line) {
  (void)user;
  if (!trace_file || trace_left == 0) return;
  fputs(line, trace_file);
  fputc('\n', trace_file);
  if (trace_left > 0) trace_left--;
}

/* -l: starting a game sets the level to Training 1 (lda #$18 ; sta $fe, at
 * 0E:8061, 0E:8123, 0E:817F and 0E:ED61); override it right after, before
 * anything reads it (the entry point, 0D:F0E3, reads it before the level
 * intro does), as tools/trace/scripts/warp.lua does */
static int warp_level;
static const char *level_path, *editor_arg;
/* the editor's saved levels: in memory */
static uint8_t slot_data[KAW_EDITOR_SLOTS][1 << 16];
static size_t slot_size[KAW_EDITOR_SLOTS];
static bool slot_store(void *u, int i, const uint8_t *d, size_t n) {
  (void)u;
  if (n > sizeof slot_data[0]) return false;
  memcpy(slot_data[i], d, n); slot_size[i] = n;
  printf("editor: stored slot %d (%zu bytes)\n", i, n);
  return true;
}
static size_t slot_fetch(void *u, int i, uint8_t *d, size_t max) {
  (void)u;
  if (!slot_size[i] || slot_size[i] > max) return 0;
  memcpy(d, slot_data[i], slot_size[i]);
  return slot_size[i];
}
/* -J: the handler dispatch's jump targets (bank 0E), counted */
static uint32_t handler_count[2][0x10000];
static void handler_hook(Snes *s, void *user) {
  int which = (int)(intptr_t)user;
  uint16_t x = snes_cpu_x(s), at = (uint16_t)((which ? 0x1C : 0x24) + x);
  uint8_t *w = snes_wram(s);
  handler_count[which][w[at & 0x1FFF] | (w[(at + 1) & 0x1FFF] << 8)]++;
}

static void warp_hook(Snes *s, void *user) {
  (void)user;
  snes_wram(s)[0xFE] = (uint8_t)warp_level;
  snes_wram(s)[0xFF] = 0;
}

static void on_report(void *user, const char *msg) { (void)user; fprintf(stderr, "%s\n", msg); }
static void on_sandbox(void *user, const char *line) { (void)user; printf("sandbox: %s\n", line); fflush(stdout); }

static uint16_t parse_buttons(const char *p) {
  uint16_t b = 0;
  for (; *p; p++) {
    switch (*p) {
    case 'B': b |= SNES_PAD_B; break;   case 'Y': b |= SNES_PAD_Y; break;
    case 's': b |= SNES_PAD_SELECT; break; case 'S': b |= SNES_PAD_START; break;
    case 'U': b |= SNES_PAD_UP; break;  case 'D': b |= SNES_PAD_DOWN; break;
    case 'L': b |= SNES_PAD_LEFT; break; case 'R': b |= SNES_PAD_RIGHT; break;
    case 'A': b |= SNES_PAD_A; break;   case 'X': b |= SNES_PAD_X; break;
    case 'l': b |= SNES_PAD_L; break;   case 'r': b |= SNES_PAD_R; break;
    }
  }
  return b;
}

/* -Y: the saves' files */
static bool save_store(void *u, int slot, const uint8_t *d, size_t n) {
  char p[1024]; snprintf(p, sizeof p, "%s/save-%d.kawsave", (const char *)u, slot);
  FILE *f = fopen(p, "wb");
  if (!f) return false;
  bool ok = fwrite(d, 1, n, f) == n;
  fclose(f);
  printf("save: slot %d stored (%zu bytes)\n", slot, n);
  return ok;
}
static size_t save_fetch(void *u, int slot, uint8_t *d, size_t max) {
  char p[1024]; snprintf(p, sizeof p, "%s/save-%d.kawsave", (const char *)u, slot);
  FILE *f = fopen(p, "rb");
  if (!f) return 0;
  size_t n = fread(d, 1, max, f);
  fclose(f);
  return n;
}
static int64_t save_now(void *u) { (void)u; return 1767268800; }   /* (a fixed time: runs compare) */

int main(int argc, char **argv) {
  if (argc < 2) { fprintf(stderr, "usage: %s ROM [-n frames] [-s frame:out.png] [-t trace] [-i frame:buttons]\n", argv[0]); return 2; }
  const char *rom_path = argv[1];
  int frames = 600;
  Shot shots[1024]; int nshots = 0;
  Input inputs[256]; int ninputs = 0;
  const char *audio_path = NULL;
  int mouse = 0, mouse_from = 0, rts_from = 0, objects_frame = 0;
  struct { int frame; double x, y; int buttons, keys; bool touch; } rts_in[256];
  int nrts = 0;
  struct { int frame; char cmd[96]; } sandbox[64];
  int nsandbox = 0;
  unsigned long hook_addr = 0;
  int wide = 0, state_hash = 0, blood_shots = 0;
  const char *save_dir = NULL;
  float mouse_view = 0;           /* -V */
  int dump_frame = 0; const char *dump_path = NULL;
  int menus = 0, getin = 0, getin_at = 0;
  struct { float z; int frame; char path[256]; } zooms[16];
  int nzooms = 0;
  double speed = 1.0;
  unsigned random_seed = 0;
  const char *handlers_path = NULL;
  const char *profile_path = NULL;
  uint32_t *profile = NULL;
  int profile_from = 1;
  SnesNativeMode native = SNES_NATIVE_ON;
  Input *file_in = NULL; int nfile_in = 0;             /* -I */
  FileCmd *file_cmd = NULL; int nfile_cmd = 0;
  FileCmd *poll_cmd = NULL; int npoll_cmd = 0;
  int frames_given = 0, file_frames = 0, end_on_polls = 0;
  uint32_t file_polls = 0;
  const char *input_file = NULL;
  for (int i = 2; i < argc; i++) {
    if (!strcmp(argv[i], "-n") && i + 1 < argc) { frames = atoi(argv[++i]); frames_given = 1; }
    else if (!strcmp(argv[i], "-I") && i + 1 < argc) input_file = argv[++i];
    else if (!strcmp(argv[i], "-Q")) end_on_polls = 1;
    else if (!strcmp(argv[i], "-s") && i + 1 < argc && nshots < 1024) {
      char *c = strchr(argv[++i], ':');
      if (!c) continue;
      shots[nshots].frame = atoi(argv[i]);
      snprintf(shots[nshots].path, sizeof shots[nshots].path, "%s", c + 1);
      nshots++;
    } else if (!strcmp(argv[i], "-t") && i + 1 < argc) trace_file = fopen(argv[++i], "w");
    else if (!strcmp(argv[i], "-T") && i + 1 < argc) trace_left = atol(argv[++i]);
    else if (!strcmp(argv[i], "-W") && i + 1 < argc) wide = atoi(argv[++i]);
    else if (!strcmp(argv[i], "-b")) blood_shots = 1;
    else if (!strcmp(argv[i], "-V") && i + 1 < argc) mouse_view = (float)atof(argv[++i]);
    else if (!strcmp(argv[i], "-S")) state_hash = 1;
    else if (!strcmp(argv[i], "-P") && i + 1 < argc) {
      static char dir[512];
      if (sscanf(argv[++i], "%d:%511s", &poll_step, dir) == 2) poll_dir = dir;
      poll_next = (uint32_t)poll_step;
    }
    else if (!strcmp(argv[i], "-O")) menus = 1;
    else if (!strcmp(argv[i], "-Y") && i + 1 < argc) save_dir = argv[++i];
    else if (!strcmp(argv[i], "-G")) getin = 1;
    else if (!strcmp(argv[i], "-g") && i + 1 < argc) getin_at = atoi(argv[++i]);
    else if (!strcmp(argv[i], "-D") && i + 1 < argc) {
      char *c = strchr(argv[++i], ':');
      if (c) { dump_frame = atoi(argv[i]); dump_path = c + 1; }
    }
    else if (!strcmp(argv[i], "-Z") && i + 1 < argc && nzooms < 16) {
      char *a = argv[++i], *b = strchr(a, ':'), *c = b ? strchr(b + 1, ':') : NULL;
      if (!c) continue;
      zooms[nzooms].z = (float)atof(a);
      zooms[nzooms].frame = atoi(b + 1);
      snprintf(zooms[nzooms].path, sizeof zooms[nzooms].path, "%s", c + 1);
      nzooms++;
    }
    else if (!strcmp(argv[i], "-J") && i + 1 < argc) handlers_path = argv[++i];
    else if (!strcmp(argv[i], "-H") && i + 1 < argc) hook_addr = strtoul(argv[++i], NULL, 16);
    else if (!strcmp(argv[i], "-i") && i + 1 < argc && ninputs < 256) {
      char *c = strchr(argv[++i], ':');
      if (!c) continue;
      inputs[ninputs].frame = atoi(argv[i]);
      inputs[ninputs].buttons = parse_buttons(c + 1);
      ninputs++;
    } else if (!strcmp(argv[i], "-a") && i + 1 < argc) audio_path = argv[++i];
    else if (!strcmp(argv[i], "-m")) mouse = 1;
    else if (!strcmp(argv[i], "-M") && i + 1 < argc) mouse_from = atoi(argv[++i]);
    else if (!strcmp(argv[i], "-K") && i + 1 < argc) rts_from = atoi(argv[++i]);
    else if (!strcmp(argv[i], "-o") && i + 1 < argc) objects_frame = atoi(argv[++i]);
    else if (!strcmp(argv[i], "-e") && i + 1 < argc && nsandbox < 64) {
      const char *a = argv[++i], *c = strchr(a, ':');
      if (!c) continue;
      sandbox[nsandbox].frame = atoi(a);
      snprintf(sandbox[nsandbox].cmd, sizeof sandbox[0].cmd, "%s", c + 1);
      nsandbox++;
    }
    else if (!strcmp(argv[i], "-k") && i + 1 < argc && nrts < 256) {
      char flags[16] = "";
      if (sscanf(argv[++i], "%d:%lf:%lf:%15s", &rts_in[nrts].frame, &rts_in[nrts].x, &rts_in[nrts].y, flags) < 3) continue;
      int b = 0, k = 0;
      rts_in[nrts].touch = strchr(flags, 't') != NULL;
      for (const char *c = flags; *c; c++) switch (*c) {
        case 'L': b |= KAW_RTS_LEFT; break;  case 'R': b |= KAW_RTS_RIGHT; break;
        case 'M': b |= KAW_RTS_MIDDLE; break;
        case 'w': k |= KAW_RTS_KEY_UP; break; case 's': k |= KAW_RTS_KEY_DOWN; break;
        case 'a': k |= KAW_RTS_KEY_LEFT; break; case 'd': k |= KAW_RTS_KEY_RIGHT; break;
        case 'c': k |= KAW_RTS_KEY_CENTER; break; case 'p': k |= KAW_RTS_KEY_PAUSE; break;
      }
      rts_in[nrts].buttons = b; rts_in[nrts].keys = k;
      nrts++;
    }
    else if (!strcmp(argv[i], "-x") && i + 1 < argc) speed = atof(argv[++i]);
    else if (!strcmp(argv[i], "-l") && i + 1 < argc) warp_level = atoi(argv[++i]);
    else if (!strcmp(argv[i], "-L") && i + 1 < argc) level_path = argv[++i];
    else if (!strcmp(argv[i], "-E") && i + 1 < argc) editor_arg = argv[++i];
    else if (!strcmp(argv[i], "-R") && i + 1 < argc) random_seed = (unsigned)atoi(argv[++i]);
    else if (!strcmp(argv[i], "-p") && i + 1 < argc) {
      profile_path = argv[++i];
      char *c = strrchr(profile_path, ':');
      if (c) { profile_from = atoi(c + 1); *c = 0; }
    }
    else if (!strcmp(argv[i], "-N") && i + 1 < argc) {
      const char *m = argv[++i];
      native = !strcmp(m, "off") ? SNES_NATIVE_OFF : !strcmp(m, "verify") ? SNES_NATIVE_VERIFY : SNES_NATIVE_ON;
    }
  }

  if (input_file) {                                    /* -I: an input file */
    FILE *inf = fopen(input_file, "r");
    if (!inf) { perror(input_file); return 1; }
    char line[256];
    int cap_in = 0, cap_cmd = 0, cap_pin = 0, cap_pcmd = 0;
    while (fgets(line, sizeof line, inf)) {
      line[strcspn(line, "\r\n")] = 0;
      int fr, n;
      if (line[0] == '#' || !line[0]) continue;
      if (sscanf(line, "level %d", &n) == 1) warp_level = n;
      else if (sscanf(line, "polls %d", &n) == 1) file_polls = (uint32_t)n;
      else if (sscanf(line, "p%d%n", &fr, &n) == 1 && line[n] == ':') {
        if (npoll_in == cap_pin) { cap_pin = cap_pin ? cap_pin * 2 : 1024; poll_in = realloc(poll_in, cap_pin * sizeof *poll_in); }
        poll_in[npoll_in].frame = fr; poll_in[npoll_in].buttons = parse_buttons(line + n + 1); npoll_in++;
      } else if (sscanf(line, "p%d%n", &fr, &n) == 1 && line[n] == '!') {
        if (npoll_cmd == cap_pcmd) { cap_pcmd = cap_pcmd ? cap_pcmd * 2 : 64; poll_cmd = realloc(poll_cmd, cap_pcmd * sizeof *poll_cmd); }
        poll_cmd[npoll_cmd].frame = fr; snprintf(poll_cmd[npoll_cmd].cmd, sizeof poll_cmd[0].cmd, "%s", line + n + 1); npoll_cmd++;
      }
      else if (sscanf(line, "frames %d", &n) == 1) file_frames = n;
      else if (sscanf(line, "%d%n", &fr, &n) == 1 && line[n] == ':') {
        if (nfile_in == cap_in) { cap_in = cap_in ? cap_in * 2 : 1024; file_in = realloc(file_in, cap_in * sizeof *file_in); }
        file_in[nfile_in].frame = fr; file_in[nfile_in].buttons = parse_buttons(line + n + 1); nfile_in++;
      } else if (sscanf(line, "%d%n", &fr, &n) == 1 && line[n] == '!') {
        if (nfile_cmd == cap_cmd) { cap_cmd = cap_cmd ? cap_cmd * 2 : 64; file_cmd = realloc(file_cmd, cap_cmd * sizeof *file_cmd); }
        file_cmd[nfile_cmd].frame = fr; snprintf(file_cmd[nfile_cmd].cmd, sizeof file_cmd[0].cmd, "%s", line + n + 1); nfile_cmd++;
      } else fprintf(stderr, "%s: can't read \"%s\"\n", input_file, line);
    }
    fclose(inf);
    if (file_frames && !frames_given) frames = file_frames;
    if (end_on_polls && file_polls && !frames_given) frames = 1 << 30;   /* (stopped below) */
  }

  FILE *f = fopen(rom_path, "rb");
  if (!f) { perror(rom_path); return 1; }
  fseek(f, 0, SEEK_END);
  long size = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t *rom = malloc(size);
  if (fread(rom, 1, size, f) != (size_t)size) { fprintf(stderr, "read error\n"); return 1; }
  fclose(f);
  KawRomCheck check = kaw_check_rom(rom, size);
  if (check != KAW_ROM_OK) fprintf(stderr, "warning: %s\n", kaw_rom_message(check));

  Snes *s = snes_create();
  if (snes_load_rom(s, rom, size) != SNES_ROM_OK) { fprintf(stderr, "unsupported ROM\n"); return 1; }
  if (mouse) snes_set_device(s, 0, SNES_DEVICE_MOUSE);
  kaw_install_natives(s);
  if (menus && native != SNES_NATIVE_VERIFY) {  /* (additions: not with verify) */
    static const KawFrontend fe = { NULL, opt_get, opt_set, opt_key, opt_capture, opt_capturing, opt_reset, NULL };   /* (no hero mode here: kaw-hero) */
    kaw_menus_install(s, &fe);
    if (save_dir) {                                  /* -Y: saves as files there */
      static KawSaveHost host;
      host.user = (void *)save_dir; host.store = save_store; host.fetch = save_fetch; host.now = save_now;
      kaw_save_set_host(&host);
    }
    static const KawEditorHost host = { NULL, slot_store, slot_fetch, NULL, NULL };
    kaw_editor_install(s, &host);
  }
  if (wide) kaw_wide_set(s, wide);
  else if (nzooms || mouse_view > 0 || rts_from) kaw_wide_install(s);  /* zoom renders need the game layer (and rts.c hides the pointer through it) */
  if (nsandbox || input_file) kaw_sandbox_install(s, on_sandbox, NULL);   /* (-I: always, as kaw-explore) */
  if (npoll_in) snes_set_pad_source(s, poll_source, s);
  if (level_path) {
    static KawLevel lv;
    FILE *f = fopen(level_path, "rb");
    static uint8_t buf[1 << 17];
    size_t n = f ? fread(buf, 1, sizeof buf, f) : 0;
    if (f) fclose(f);
    const char *why = "can't read it";
    if (!n || !kaw_level_load(s, &lv, buf, n, &why)) { fprintf(stderr, "%s: %s\n", level_path, why); return 1; }
    kaw_level_play(s, &lv);
    warp_level = lv.base;
    printf("level file: %s, base level %d\n", lv.name, lv.base);
  }
  if (editor_arg) {
    if (!menus) { fprintf(stderr, "-E needs -O (the editor starts from the menus)\n"); return 1; }
    kaw_editor_new(s, atoi(editor_arg), strstr(editor_arg, ":empty") != NULL);
  }
  if (warp_level) {
    static const uint32_t after_reset[] = { 0x0E8066, 0x0E8128, 0x0E8184, 0x0EED66 };
    for (int k = 0; k < 4; k++) snes_set_exec_hook(s, after_reset[k], warp_hook, NULL);
  }
  if (profile_path) profile = calloc(size, sizeof *profile);
  snes_set_native_mode(s, native);
  snes_set_native_report(s, on_report, NULL);
  if (handlers_path) {
    snes_set_exec_hook(s, 0x0E8775, handler_hook, (void *)(intptr_t)0);
    snes_set_exec_hook(s, 0x0E877A, handler_hook, (void *)(intptr_t)1);
  }
  if (hook_addr) {                      /* -H: no tracing until the hook fires */
    trace_after_hook = trace_left;
    trace_left = 0;
    snes_set_exec_hook(s, hook_addr, trace_hook, NULL);
  }
  if (trace_file) snes_set_trace(s, on_trace, NULL);
  FILE *audio = audio_path ? fopen(audio_path, "wb") : NULL;

  uint16_t buttons = 0;
  double frame_credit = 0, sample_credit = 0;
  if (speed != 1.0) snes_set_audio_decoupled(s, true);
  /* frames are numbered by the machine's frame count: a call that ran past
   * VBlank (a verified routine that crosses it runs to its end) has run the
   * next frame too, and that frame's inputs and commands follow it */
  uint64_t frame_base = snes_frame_count(s);
  for (int fr = 1; fr <= frames; fr++) {
    if (speed != 1.0) {
      /* frames run in bursts of `speed` per simulated display refresh; audio
       * advances by real time only on refresh boundaries */
      frame_credit += 1.0;
      if (frame_credit >= speed) {
        frame_credit -= speed;
        sample_credit += 32000.0 / 60.0988;
        int n = (int)sample_credit;
        sample_credit -= n;
        if (snes_audio_decoupled_active(s)) snes_audio_run(s, n);
      }
    }
    if (profile && fr == profile_from) snes_set_profile(s, profile, size);
    for (int k = 0; k < ninputs; k++) if (inputs[k].frame == fr) buttons = inputs[k].buttons;
    { static int ki; while (ki < nfile_in && file_in[ki].frame <= fr) { if (file_in[ki].frame == fr) buttons = file_in[ki].buttons; ki++; } }
    if (random_seed && fr >= 1300) {
      /* hold a random combination of 0-3 buttons for 1-30 frames (Start rarely) */
      static uint32_t rng = 0; static int hold = 0;
      if (!rng) rng = random_seed * 2654435761u + 1;
      if (hold-- <= 0) {
        rng = rng * 1103515245u + 12345u;
        int n = (rng >> 16) % 4;
        buttons = 0;
        for (int b = 0; b < n; b++) {
          rng = rng * 1103515245u + 12345u;
          uint16_t bit = (uint16_t)(1u << (4 + (rng >> 16) % 12));
          if (bit == SNES_PAD_START && ((rng >> 8) & 31)) continue;
          buttons |= bit;
        }
        rng = rng * 1103515245u + 12345u;
        hold = 1 + (rng >> 16) % 30;
      }
    }
    if (getin && fr >= 700) {
      bool paused = kaw_menu_screen(s) == KAW_SCREEN_PAUSE;
      if (kaw_in_level(s) && !paused && snes_wram(s)[0x96] == 15) {
        getin = 0; buttons = 0;
        if (getin_at) { fr = getin_at; frame_base = snes_frame_count(s) - (uint64_t)(fr - 1); }   /* -g: the frames numbered from here */
      }
      else buttons = (fr - 700) % 40 < 3 ? (paused ? SNES_PAD_A : SNES_PAD_START) : 0;
    }
    if (mouse_view > 0) {                 /* -V: as the front ends place the view */
      if (kaw_zoom_ready(s)) {
        int camx, camy;
        double gx0, gy0, fw = SNES_WIDTH + 2 * wide;
        kaw_zoom_camera(s, &camx, &camy);
        kaw_zoom_view(s, mouse_view, camx, camy, fw, &gx0, &gy0);
        kaw_mouse_view(s, true, gx0, gy0, mouse_view, fw);
      } else kaw_mouse_view(s, false, 0, 0, 1, 0);
    }
    if (mouse_from && fr == mouse_from) { mouse = 1; snes_set_device(s, 0, SNES_DEVICE_MOUSE); }
    if (rts_from && fr >= rts_from) {      /* -K: as the front ends in that mode */
      static double rx = 128, ry = 90; static int rb, rk; static bool rt;
      if (fr == rts_from) snes_set_device(s, 0, SNES_DEVICE_MOUSE);
      for (int k = 0; k < nrts; k++)
        if (rts_in[k].frame == fr) { rx = rts_in[k].x; ry = rts_in[k].y; rb = rts_in[k].buttons; rk = rts_in[k].keys; rt = rts_in[k].touch; }
      if (kaw_editor_mode() == KAW_EDITOR_EDITING) {   /* the level editor has the pointer (frame = the game's 256 x 224, zoom 1) */
        snes_set_mouse(s, 0, 0, 0, 0);
        kaw_editor_view(s, -wide, 0, 1, SNES_WIDTH + 2 * wide);
        kaw_editor_pointer(s, rx, ry, rb, true);
      } else kaw_rts_input(s, true, rx, ry, SNES_WIDTH + 2 * wide, !rt, rb, rk);
    } else if (mouse) {
      int dx = ((buttons & SNES_PAD_RIGHT) ? 2 : 0) - ((buttons & SNES_PAD_LEFT) ? 2 : 0);
      int dy = ((buttons & SNES_PAD_DOWN) ? 2 : 0) - ((buttons & SNES_PAD_UP) ? 2 : 0);
      snes_set_mouse(s, 0, dx, dy, ((buttons & SNES_PAD_A) ? 1 : 0) | ((buttons & SNES_PAD_B) ? 2 : 0));
    }
    else snes_set_joypad(s, 0, buttons);
    if (snes_frame_count(s) - frame_base < (uint64_t)fr) snes_run_frame(s);
    int16_t buf[4096];
    int n;
    while ((n = snes_audio_read(s, buf, 2048)) > 0) if (audio) fwrite(buf, 4, n, audio);
    for (int k = 0; k < nsandbox; k++) if (sandbox[k].frame == fr) kaw_sandbox_command(s, sandbox[k].cmd);
    { static int kc; while (kc < nfile_cmd && file_cmd[kc].frame <= fr) { if (file_cmd[kc].frame == fr) kaw_sandbox_command(s, file_cmd[kc].cmd); kc++; } }
    { static int kp; while (kp < npoll_cmd && (uint32_t)poll_cmd[kp].frame <= snes_pad_polls(s)) kaw_sandbox_command(s, poll_cmd[kp++].cmd); }
    if (end_on_polls && file_polls && snes_pad_polls(s) >= file_polls) frames = fr;   /* -Q: the last frame */
    if (objects_frame && fr == objects_frame) {           /* -o */
      const uint8_t *w = snes_wram(s);
      #define W16(a) ((uint16_t)(w[(a)] | w[(a) + 1] << 8))
      unsigned n = W16(0x5F);
      printf("objects at frame %d (%u):\n", fr, n / 2);
      for (unsigned i = 2; i < n && i < 0x100; i += 2) {
        uint16_t o = W16(0x0665 + i);
        if (o < 0x07E7 || o >= 0x1C7D) continue;
        bool group = false;
        for (int y = 0; y <= 0x2E; y += 2) group |= W16(0x0739 + y) == o;
        printf("  %04X x=%5d y=%4d unit=%04X kind=%04X handler=%04X state=%04X move=%04X target=%04X health=%5d collide=%04X parts=%04X%s\n",
               o, (int16_t)W16(o), (int16_t)W16(o + 4), W16(o + 0x20), W16(o + 0x26), W16(o + 0x24), W16(o + 0x12),
               W16(o + 0x0E), W16(o + 0x08), (int16_t)W16(o + 0x36), W16(o + 0x38), W16(o + 0x2E), group ? " G" : "");
      }
      #undef W16
    }
    if (dump_path && (fr == dump_frame || (dump_frame == 0 && fr == frames))) {
      FILE *df = fopen(dump_path, "wb");
      if (df) {
        fwrite(snes_wram(s), 1, 0x20000, df);
        fwrite(snes_vram(s), 2, 0x8000, df);
        fwrite(snes_cgram(s), 2, 256, df);
        fwrite(snes_oam(s), 1, 544, df);
        fclose(df);
      }
    }
    for (int k = 0; k < nzooms; k++) {
      if (zooms[k].frame != fr) continue;
      if (!kaw_zoom_ready(s)) { fprintf(stderr, "-Z: not in gameplay at frame %d\n", fr); continue; }
      /* as the front ends: the frame (256 + 2 * wide) x 224 at 2x, the point
       * (128, line 90) fixed, the status bar on top at normal size */
      int fw = SNES_WIDTH + 2 * wide, ow = fw * 2, oh = SNES_HEIGHT_MAX * 2;
      float z = zooms[k].z > 0.05f ? zooms[k].z : 1.0f;
      int camx, camy;
      kaw_zoom_camera(s, &camx, &camy);
      double gx0, gy0;
      kaw_zoom_view(s, z, camx, camy, fw, &gx0, &gy0);
      printf("zoom view %d: %.2f %.2f\n", fr, gx0 + camx, gy0 + camy);   /* (the view's top-left on the map) */
      int ix0 = (int)floor(gx0), iy0 = (int)floor(gy0);
      int iw = (int)ceil(fw / z) + 2, ih = (int)ceil(SNES_HEIGHT_MAX / z) + 2;
      if (iw > SNES_VIEW_MAX_W) iw = SNES_VIEW_MAX_W;
      uint32_t *view = calloc((size_t)iw * ih, 4), *out = calloc((size_t)ow * oh, 4);
      kaw_zoom_render_world(s, ix0, iy0 + 1, iw, ih, view, iw);
      for (int y = 0; y < oh; y++)
        for (int x = 0; x < ow; x++) {
          int vx = (int)floor(gx0 + (x + 0.5) / 2.0 / z) - ix0, vy = (int)floor(gy0 + (y + 0.5) / 2.0 / z) - iy0;
          if (vx >= 0 && vy >= 0 && vx < iw && vy < ih) out[y * ow + x] = view[vy * iw + vx];
        }
      uint32_t hud[SNES_WIDTH * (SNES_HEIGHT_MAX - KAW_HUD_TOP + 1)];
      memset(hud, 0, sizeof hud);
      kaw_zoom_render_hud_top(s, hud, SNES_WIDTH);
      const uint32_t *fb = snes_framebuffer(s);
      for (int y = KAW_HUD_TOP; y <= SNES_HEIGHT_MAX; y++)
        for (int x = 0; x < SNES_WIDTH; x++) {
          uint32_t c = y >= KAW_HUD_SPLIT ? fb[(y - 1) * SNES_WIDTH + x] | 0xFF000000u : hud[(y - KAW_HUD_TOP) * SNES_WIDTH + x];
          if (!(c >> 24)) continue;
          for (int dy = 0; dy < 2; dy++)
            for (int dx = 0; dx < 2; dx++) out[((y - 1) * 2 + dy) * ow + (wide + x) * 2 + dx] = c;
        }
      png_write_xrgb(zooms[k].path, out, ow, oh);
      free(view); free(out);
    }
    for (int k = 0; k < nshots; k++) {
      if (shots[k].frame == fr) {
        { int ww; const uint32_t *fb = snes_wide_framebuffer(s, &ww);
          if (blood_shots) {                       /* -b: the blood drawn on it, as the front ends do (1 pixel each) */
            static uint32_t img[(SNES_WIDTH + 2 * SNES_WIDE_MAX) * SNES_HEIGHT_MAX];
            static KawBloodDot dots[3000];
            static const uint32_t shade[4] = { 0xB00C0E, 0xCC1614, 0x8A060A, 0xE2261E };
            memcpy(img, fb, (size_t)ww * SNES_HEIGHT_MAX * 4);
            int nd = kaw_blood_dots(s, dots, 3000);
            for (int i = 0; i < nd; i++)
              for (int dy = 0; dy < dots[i].size; dy++)
                for (int dx = 0; dx < dots[i].size; dx++) {
                  int x = dots[i].x + dx + (ww - SNES_WIDTH) / 2, y = dots[i].y + dy - 1;
                  if (x >= 0 && x < ww && y >= 0 && y < 0xA8) img[y * ww + x] = shade[dots[i].shade & 3];
                }
            static KawMark mk[256];                /* the unit info (info.c): health bars; the minimap at the top right */
            int nm = kaw_info_marks(s, mk, 256);
            for (int i = 0; i < nm; i++) {
              if (mk[i].kind != 0) continue;
              int bx = mk[i].x + (ww - SNES_WIDTH) / 2 - 1, by = mk[i].y - 4, fill = (mk[i].a * 12 + 254) / 255;
              for (int yy = 0; yy < 3; yy++)
                for (int xx = 0; xx < 14; xx++) {
                  int x = bx + xx, y = by + yy;
                  if (x < 0 || x >= ww || y < 0 || y >= 0xA8) continue;
                  bool in = yy == 1 && xx >= 1 && xx <= 12, on = in && xx - 1 < fill;
                  img[y * ww + x] = on ? (mk[i].b ? 0x40E040u : 0xF04030u) : 0x101010u;
                }
            }
            KawMinimap mm;
            if (kaw_info_minimap(s, &mm)) {
              int mw = 102, mh = mm.h * mw / mm.w, ox = ww - mw - 4, oy = 4;
              for (int y = 0; y < mh; y++)
                for (int x = 0; x < mw; x++) {
                  uint32_t c = mm.px[(y * mm.h / mh) * mm.w + x * mm.w / mw], d = img[(oy + y) * ww + ox + x];
                  int a = (int)(c >> 24);
                  int r = ((int)((c >> 16) & 255) * a + (int)((d >> 16) & 255) * (255 - a)) / 255;
                  int g = ((int)((c >> 8) & 255) * a + (int)((d >> 8) & 255) * (255 - a)) / 255;
                  int b = ((int)(c & 255) * a + (int)(d & 255) * (255 - a)) / 255;
                  img[(oy + y) * ww + ox + x] = (uint32_t)(r << 16 | g << 8 | b);
                }
            }
            static KawGhost gh[8];                 /* and the builders' ghosts (build.c): half see-through, red where they can't go */
            int ng = kaw_build_ghosts(s, gh, 8);
            for (int i = 0; i < ng; i++)
              for (int yy = 0; yy < gh[i].h; yy++)
                for (int xx = 0; xx < gh[i].w; xx++) {
                  uint32_t c = gh[i].px[yy * gh[i].w + xx];
                  if (!(c >> 24)) continue;
                  int x = gh[i].x + xx + (ww - SNES_WIDTH) / 2, y = gh[i].y + yy - 1;
                  if (x < 0 || x >= ww || y < 0 || y >= 0xA8) continue;
                  uint32_t d = img[y * ww + x];
                  int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
                  if (gh[i].state == 1) { r = 255; g = g / 3; b = b / 3; }
                  int a = gh[i].state == 2 ? 96 : 160;
                  r = (r * a + (int)((d >> 16) & 255) * (255 - a)) / 255;
                  g = (g * a + (int)((d >> 8) & 255) * (255 - a)) / 255;
                  b = (b * a + (int)(d & 255) * (255 - a)) / 255;
                  img[y * ww + x] = (uint32_t)(r << 16 | g << 8 | b);
                }
            fb = img;
          }
          png_write_xrgb(shots[k].path, fb, ww, SNES_HEIGHT_MAX); }
      }
    }
  }
  if (native == SNES_NATIVE_VERIFY) {
    int n = snes_native_stats(s, NULL, 0);
    SnesNativeStat *st = calloc(n ? n : 1, sizeof *st);
    n = snes_native_stats(s, st, n);
    uint64_t calls = 0, bad = 0;
    for (int k = 0; k < n; k++) {
      fprintf(stderr, "verify %06X %-28s calls %6llu  verified %6llu  mismatches %llu\n", st[k].addr, st[k].name,
              (unsigned long long)st[k].calls, (unsigned long long)st[k].verified, (unsigned long long)st[k].mismatches);
      if (st[k].escapes) fprintf(stderr, "  %s: %llu escapes (original code unwound its frame)\n", st[k].name, (unsigned long long)st[k].escapes);
      calls += st[k].verified; bad += st[k].mismatches;
    }
    fprintf(stderr, "verify: %llu calls checked, %llu with differences\n", (unsigned long long)calls, (unsigned long long)bad);
    free(st);
    if (bad) { snes_destroy(s); return 3; }
  }
  if (handlers_path) {
    FILE *hf = fopen(handlers_path, "w");
    if (hf) {
      for (int k = 0; k < 2; k++)
        for (uint32_t h = 0; h < 0x10000; h++)
          if (handler_count[k][h]) fprintf(hf, "%s 0E:%04X %u\n", k ? "handler2" : "handler", h, handler_count[k][h]);
      fclose(hf);
    }
  }
  if (profile) {
    FILE *pf = fopen(profile_path, "wb");
    if (pf) {
      fwrite(profile, sizeof *profile, size, pf);
      uint64_t dma = snes_profile_dma(s);      /* appended: DMA cycles (profile.py) */
      fwrite(&dma, sizeof dma, 1, pf);
      fclose(pf);
    }
    free(profile);
  }
  if (trace_file) fclose(trace_file);
  if (rts_from) {
    const uint8_t *w = snes_wram(s);
    uint16_t leader = (uint16_t)(w[0xFC] | w[0xFD] << 8);
    int lx = leader < 0x2000 ? (int16_t)(w[leader] | w[leader + 1] << 8) : 0;
    int ly = leader < 0x2000 ? (int16_t)(w[leader + 4] | w[leader + 5] << 8) : 0;
    printf("rts: leader %04X at %d %d, camera %d %d mode %d, panel %d\n", leader, lx, ly,
           (int16_t)(w[0x9E] | w[0x9F] << 8), (int16_t)(w[0xA2] | w[0xA3] << 8),
           w[0x1646F] | w[0x16470] << 8, w[0x21] | w[0x22] << 8);
    int seg[64][5];
    int np = kaw_rts_orders(s, seg, 64);
    printf("rts units:");                                  /* id@x of the units in the game's list (07:39) */
    for (int y = 0; y <= 0x2E; y += 2) {
      uint16_t u = (uint16_t)(w[0x739 + y] | w[0x73A + y] << 8);
      if (u < 0x1FF0) printf(" %04X@%d", u, (int16_t)(w[u] | w[u + 1] << 8));
    }
    printf("\n");
    printf("rts ghosts: %d\n", kaw_rts_ghosts());
    printf("rts attacking: %d, volleys %d\n", kaw_rts_attacking(), kaw_rts_volleys());
    printf("rts cancel box: %d\n", kaw_action_cancel_box(s));
    { int pcx, pcy; kaw_picture_camera(s, &pcx, &pcy); printf("picture camera: %d %d\n", pcx, pcy); }
    { int bd, bs, bu; kaw_blood_counts(&bd, &bs, &bu); printf("blood: %d drops, %d stains, %d on units\n", bd, bs, bu);
      static KawBloodDot dots[3000]; printf("blood shown: %d\n", kaw_blood_dots(s, dots, 3000)); }
    { char bs[256]; kaw_build_status(s, bs, sizeof bs); printf("%s\n", bs); }
    { static KawMark mk[256]; int nm = kaw_info_marks(s, mk, 256), nb = 0; KawMinimap mm;   /* the unit info: bars, troop sizes, the minimap */
      printf("info: troops");
      for (int i = 0; i < nm; i++) { if (mk[i].kind == 1) printf(" %d/%d@%d,%d", mk[i].a, mk[i].b, mk[i].x, mk[i].y); else nb++; }
      printf("; %d health bars", nb);
      for (int i = 0; i < nm; i++) if (mk[i].kind == 0 && mk[i].a < 255) printf(" %d@%d,%d", mk[i].a, mk[i].x, mk[i].y);
      if (kaw_info_minimap(s, &mm)) printf("; minimap %dx%d from %d\n", mm.w, mm.h, mm.c0); else printf("; no minimap\n"); }
    printf("rts orders: %d", np);
    for (int i = 0; i < np; i++) printf(" %d,%d>%d,%d%s", seg[i][0], seg[i][1], seg[i][2], seg[i][3], seg[i][4] == 1 ? "!" : seg[i][4] == 2 ? "x" : "");
    printf("\n");
  }
  if (menus) printf("menus: screen %d, in a level %d\n", kaw_menu_screen(s), kaw_in_level(s) ? 1 : 0);
  if (menus && kaw_editor_mode() != KAW_EDITOR_OFF) {
    const KawLevel *lv = kaw_editor_level();
    printf("editor: mode %d, level from %d, %d objects, %d poles, tent %d %d\n", kaw_editor_mode(), lv->base, lv->nobj, lv->npole, lv->entry_x, lv->entry_y);
  }
  if (state_hash) {                     /* FNV-1a over WRAM */
    uint64_t h = 1469598103934665603ull;
    for (int i = 0; i < 0x20000; i++) h = (h ^ snes_wram(s)[i]) * 1099511628211ull;
    printf("wram %016llx\n", (unsigned long long)h);
  }
  if (audio) fclose(audio);
  snes_destroy(s);
  free(rom);
  return 0;
}
