/*
 * kaw SNES core: public API.
 *
 * The core is plain C11 with no platform dependencies. A front end creates a
 * Snes, loads the ROM, then calls snes_run_frame() once per displayed frame
 * (never from an infinite loop it owns: see CLAUDE.md, rule 3).
 */
#ifndef KAW_SNES_H
#define KAW_SNES_H

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Snes Snes;

enum {
  SNES_WIDTH = 256,
  SNES_HEIGHT = 224,
  SNES_AUDIO_RATE = 32000,   /* native DSP output rate, stereo int16 */
};

/* Joypad bits, in the order the hardware shifts them out (bit 15 first). */
enum {
  SNES_PAD_B = 1 << 15, SNES_PAD_Y = 1 << 14, SNES_PAD_SELECT = 1 << 13,
  SNES_PAD_START = 1 << 12, SNES_PAD_UP = 1 << 11, SNES_PAD_DOWN = 1 << 10,
  SNES_PAD_LEFT = 1 << 9, SNES_PAD_RIGHT = 1 << 8, SNES_PAD_A = 1 << 7,
  SNES_PAD_X = 1 << 6, SNES_PAD_L = 1 << 5, SNES_PAD_R = 1 << 4,
};

typedef enum { SNES_DEVICE_NONE, SNES_DEVICE_JOYPAD, SNES_DEVICE_MOUSE } SnesDevice;

typedef enum {
  SNES_ROM_OK = 0,
  SNES_ROM_BAD_SIZE,      /* not a plausible SNES ROM size */
  SNES_ROM_UNSUPPORTED,   /* not a LoROM cartridge without coprocessor */
} SnesRomStatus;

Snes *snes_create(void);
void snes_destroy(Snes *s);

/* Copies the ROM. A 512-byte copier header is detected and skipped. */
SnesRomStatus snes_load_rom(Snes *s, const uint8_t *data, size_t size);
void snes_reset(Snes *s);

/* Runs until the next frame is complete (one NTSC field, ~1/60 s). */
void snes_run_frame(Snes *s);

/* 256x224 XRGB8888 pixels of the last completed frame. */
const uint32_t *snes_framebuffer(const Snes *s);

/* Moves up to max_frames stereo frames of generated audio into out
 * (interleaved L,R). Returns the number of frames written. */
int snes_audio_read(Snes *s, int16_t *out, int max_frames);

void snes_set_device(Snes *s, int port, SnesDevice dev);
void snes_set_joypad(Snes *s, int port, uint16_t buttons);
/* Relative mouse motion since the last call, buttons: bit0 left, bit1 right. */
void snes_set_mouse(Snes *s, int port, int dx, int dy, int buttons);

/* Speed-up support ("music at normal speed").
 * When enabled, the sound processor runs on real time instead of with the
 * CPU, so the front end can run several frames per display refresh while the
 * music keeps its normal tempo. The front end then calls snes_audio_run() with
 * the number of 32 kHz samples that real time requires. While the game uploads
 * data to the sound processor (e.g. between levels), the core couples the clocks
 * by itself; snes_audio_decoupled_active() says which mode is in effect, and
 * audio is produced either way. With this off (default), timing is exact. */
void snes_set_audio_decoupled(Snes *s, bool on);
bool snes_audio_decoupled_active(Snes *s);
void snes_audio_run(Snes *s, int samples);

/* Debug access. */
uint8_t snes_peek(Snes *s, uint32_t addr);          /* no side effects for RAM/ROM */
uint8_t *snes_wram(Snes *s);                        /* 128 KB */
uint64_t snes_frame_count(const Snes *s);

/* Optional per-instruction trace callback (for comparing against MAME). */
typedef void (*SnesTraceFn)(void *user, const char *line);
void snes_set_trace(Snes *s, SnesTraceFn fn, void *user);

#ifdef __cplusplus
}
#endif
#endif
