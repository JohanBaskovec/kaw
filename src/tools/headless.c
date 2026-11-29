/*
 * kaw-headless: run the game without a window.
 *
 *   kaw-headless ROM [options]
 *     -n FRAMES          frames to run (default 600)
 *     -s FRAME:PATH.png  save a screenshot after FRAME (repeatable)
 *     -t PATH            write a CPU trace (one line per instruction)
 *     -T N               stop tracing after N instructions
 *     -i FRAME:BUTTONS   from FRAME on, hold buttons (e.g. 700:S, 750:-)
 *                        letters: B Y s(elect) S(tart) U D L R A X l r ; '-' = none
 *     -m                 plug a mouse into port 1 instead of a joypad
 *     -a PATH.raw        dump audio (stereo s16le, 32 kHz)
 *     -x SPEED           simulate playing at SPEED (e.g. 2) with "music at
 *                        normal speed": per 1/60 s of simulated real time, run
 *                        SPEED frames and 533 audio samples
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "png.h"
#include "sha256.h"
#include "snes.h"

typedef struct { int frame; char path[512]; } Shot;
typedef struct { int frame; uint16_t buttons; } Input;

static FILE *trace_file;
static long trace_left = -1;
static void on_trace(void *user, const char *line) {
  (void)user;
  if (!trace_file || trace_left == 0) return;
  fputs(line, trace_file);
  fputc('\n', trace_file);
  if (trace_left > 0) trace_left--;
}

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

int main(int argc, char **argv) {
  if (argc < 2) { fprintf(stderr, "usage: %s ROM [-n frames] [-s frame:out.png] [-t trace] [-i frame:buttons]\n", argv[0]); return 2; }
  const char *rom_path = argv[1];
  int frames = 600;
  Shot shots[1024]; int nshots = 0;
  Input inputs[256]; int ninputs = 0;
  const char *audio_path = NULL;
  int mouse = 0;
  double speed = 1.0;
  for (int i = 2; i < argc; i++) {
    if (!strcmp(argv[i], "-n") && i + 1 < argc) frames = atoi(argv[++i]);
    else if (!strcmp(argv[i], "-s") && i + 1 < argc && nshots < 1024) {
      char *c = strchr(argv[++i], ':');
      if (!c) continue;
      shots[nshots].frame = atoi(argv[i]);
      snprintf(shots[nshots].path, sizeof shots[nshots].path, "%s", c + 1);
      nshots++;
    } else if (!strcmp(argv[i], "-t") && i + 1 < argc) trace_file = fopen(argv[++i], "w");
    else if (!strcmp(argv[i], "-T") && i + 1 < argc) trace_left = atol(argv[++i]);
    else if (!strcmp(argv[i], "-i") && i + 1 < argc && ninputs < 256) {
      char *c = strchr(argv[++i], ':');
      if (!c) continue;
      inputs[ninputs].frame = atoi(argv[i]);
      inputs[ninputs].buttons = parse_buttons(c + 1);
      ninputs++;
    } else if (!strcmp(argv[i], "-a") && i + 1 < argc) audio_path = argv[++i];
    else if (!strcmp(argv[i], "-m")) mouse = 1;
    else if (!strcmp(argv[i], "-x") && i + 1 < argc) speed = atof(argv[++i]);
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
  if (trace_file) snes_set_trace(s, on_trace, NULL);
  FILE *audio = audio_path ? fopen(audio_path, "wb") : NULL;

  uint16_t buttons = 0;
  double frame_credit = 0, sample_credit = 0;
  if (speed != 1.0) snes_set_audio_decoupled(s, true);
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
    for (int k = 0; k < ninputs; k++) if (inputs[k].frame == fr) buttons = inputs[k].buttons;
    if (mouse) snes_set_mouse(s, 0, 0, 0, (buttons & SNES_PAD_A) ? 1 : 0);
    else snes_set_joypad(s, 0, buttons);
    snes_run_frame(s);
    int16_t buf[4096];
    int n;
    while ((n = snes_audio_read(s, buf, 2048)) > 0) if (audio) fwrite(buf, 4, n, audio);
    for (int k = 0; k < nshots; k++) {
      if (shots[k].frame == fr) {
        png_write_xrgb(shots[k].path, snes_framebuffer(s), SNES_WIDTH, SNES_HEIGHT);
      }
    }
  }
  if (trace_file) fclose(trace_file);
  if (audio) fclose(audio);
  snes_destroy(s);
  free(rom);
  return 0;
}
