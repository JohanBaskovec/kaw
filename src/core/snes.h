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
  SNES_HEIGHT_MAX = 239,     /* with overscan ($2133 bit 2): lines 1-239 */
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

/* 256 x SNES_HEIGHT_MAX XRGB8888 pixels of the last completed frame: its
 * lines 1-224, or 1-239 with overscan; the rows past its height are black. */
const uint32_t *snes_framebuffer(const Snes *s);
int snes_frame_height(const Snes *s);   /* 224 or 239 */

/* ---- Widescreen: an opt-in layer over the faithful renderer ----
 * With extra = 0 (the default) nothing changes. With extra > 0 each line is
 * rendered `extra` pixels wider on both sides into a separate framebuffer;
 * snes_framebuffer() then holds its middle 256 columns. The game layer says
 * which lines may be wide, where background layers get the content that VRAM
 * doesn't hold (the SNES only keeps the visible window there), and which
 * extra sprites to draw (the game culls objects outside 256 pixels). */
enum { SNES_WIDE_MAX = 128, SNES_VIEW_MAX_W = 2048 };
void snes_set_wide(Snes *s, int extra);      /* 0..SNES_WIDE_MAX, from the next frame */
int snes_wide(const Snes *s);
/* (256 + 2 * extra) x 224 pixels of the last completed frame; *width gets
 * the row length. Lines that weren't wide have black margins. */
const uint32_t *snes_wide_framebuffer(const Snes *s, int *width);

/* A background layer's tiles for one line. In the margins they come from a
 * tilemap in memory (SNES tilemap entries, little-endian words); tiles
 * outside it, or all of them with a NULL map, are transparent. Graphics,
 * palettes and bit depth stay the layer's. */
typedef struct {
  const uint8_t *map;
  int stride;                 /* entries per map row */
  int w, h;                   /* map size in 8x8 tiles */
  int x;                      /* map pixel x shown at screen x = 0 */
  int y;                      /* map pixel y shown on this line */
  bool middle;                /* also draw the middle 256 columns from the map */
  uint16_t hide[4];           /* middle columns from VRAM: these tilemap entries are transparent */
  int nhide;
  bool view;                  /* set by the core: asked for snes_render_view (all columns use *src) */
} SnesBgSource;
typedef struct {
  void *user;
  /* true: this line (1-224) is drawn wide; false: only the middle 256 columns */
  bool (*line_wide)(void *user, int line);
  /* true: draw `layer` (0-3) in the margins of this line from *src instead of
   * VRAM (see SnesBgSource) */
  bool (*bg_source)(void *user, int layer, int line, SnesBgSource *src);
} SnesWideHooks;
void snes_set_wide_hooks(Snes *s, const SnesWideHooks *hooks);

/* Extra sprites for wide lines, with a full-range x; drawn below the OAM
 * sprites, without the per-line limits. Copied; replaces the previous list. */
typedef struct { int16_t x; uint8_t y; uint16_t attr; uint8_t large; } SnesSprite;  /* attr: tile | attributes << 8, as OAM bytes 2-3 */
enum { SNES_WIDE_SPRITES_MAX = 256 };
void snes_set_wide_sprites(Snes *s, const SnesSprite *spr, int n);

/* ---- View renders (for zoom): any rectangle of the screen's coordinate
 * space, beyond 256 x 224 in every direction ----
 * The PPU state (registers, VRAM, CGRAM) is captured as `line` is drawn, and
 * every line's backdrop colour is kept; snes_render_view then draws from that
 * capture: rows y0.. and columns x0.. (line numbers / columns as on screen,
 * so negative or past 224 / 256 too). BG layers come from the wide hooks'
 * bg_source (called with src->view set; all columns use its answer) or VRAM;
 * sprites only from `spr` (screen coordinates, 16-bit). `layers`: bits 0-3
 * BG1-BG4, bit 4 sprites, bit 5 backdrop; without the backdrop, uncovered
 * pixels get alpha 0. Row r takes the backdrop of line clamp(r, 1, back_last). */
typedef struct { int16_t x, y; uint16_t attr; uint8_t large; } SnesViewSprite;
void snes_set_view_capture_line(Snes *s, int line);   /* 0 = off */
bool snes_view_ready(const Snes *s);                 /* a capture exists */
void snes_render_view(Snes *s, int x0, int y0, int w, int h, unsigned layers,
                      const SnesViewSprite *spr, int nspr, int back_last,
                      uint32_t *out, int stride);
/* a sprite's size (w returned, h in *h), and whether it has a pixel at a
 * column / row of itself (its top-left as drawn = 0, 0; flips applied), with
 * the PPU state snes_render_view uses */
/* The lines the PPU draws into the picture (1-based, inclusive; first >
 * last: none), all of them unless the host says otherwise. A line not drawn
 * keeps its last picture; everything else a line does (the zoom's capture of
 * the PPU state, the backdrop) still happens, so the game runs the same.
 * Front ends draw only what they'll show: none in frames that run between
 * two screen refreshes, the status bar alone under the zoomed view. */
void snes_set_draw_lines(Snes *s, int first, int last);
int snes_sprite_size(Snes *s, const SnesViewSprite *e, int *h);
bool snes_sprite_opaque(Snes *s, const SnesViewSprite *e, int col, int row);
/* whether a BG layer's 8 x 8 tile (a tilemap entry: tile, palette, flips) has
 * a pixel at fx, fy of itself, with the same PPU state */
bool snes_bg_opaque(Snes *s, int layer, uint16_t entry, int fx, int fy);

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
/* A write to a CPU-to-sound port ($2140 + port) as the CPU makes it, for a
 * machine of which only the sound chip runs (hero mode sends the game's
 * sound effects this way). Decoupled, writes are queued and delivered as the
 * sound chip runs; `new_batch` starts a new group of them, as a frame's
 * writes are (delivered ~2 ms after the group before). */
void snes_apu_port_write(Snes *s, int port, uint8_t v, bool new_batch);

/* ---- Native (translated) game code ----
 * A native function replaces the original 65816 routine starting at `addr`
 * (a JSL or JSR target). It runs with the game's state in emulated memory and
 * must finish like the original, including the RTL/RTS (see snes_native.h).
 *   OFF:    always interpret the original code (the faithful reference)
 *   ON:     run native functions
 *   VERIFY: at each call, run the original (as reference) and the native
 *           version from the same state, compare registers, WRAM, VRAM, CGRAM,
 *           OAM and I/O state, report differences, then continue with the
 *           original's result. Both run without interruption (NMIs are held
 *           until the function returns), as native code does. */
typedef enum { SNES_NATIVE_OFF, SNES_NATIVE_ON, SNES_NATIVE_VERIFY } SnesNativeMode;
typedef void (*SnesNativeFn)(Snes *s);
enum {
  SNES_NATIVE_RTL = 0,        /* returns with RTL (called by JSL) */
  SNES_NATIVE_RTS = 1,        /* returns with RTS (called by JSR) */
  SNES_NATIVE_FLAGS_DEAD = 2, /* callers don't read N/V/Z/C after the return */
  SNES_NATIVE_AXY_DEAD = 4,   /* callers don't read A, X, Y or N/V/Z/C after the return */
  SNES_NATIVE_ALWAYS = 8,     /* an enhancement, not a translation: runs in every mode
                                 (OFF included) and is never verified */
  SNES_NATIVE_A_DEAD = 16,    /* callers don't read A after the return (X, Y are compared) */
  SNES_NATIVE_CV_DEAD = 32,   /* callers don't read C or V after the return (N, Z are compared) */
  SNES_NATIVE_C_ONLY = 64,    /* callers read only C after the return (A, X, Y, N, Z, V are dead) */
  SNES_NATIVE_NZV_DEAD = 128, /* callers don't read N, Z or V after the return (C is compared) */
};
void snes_set_native(Snes *s, uint32_t addr, SnesNativeFn fn, const char *name, unsigned flags);
/* For code entered and left by jumps (object state handlers): the function
 * doesn't return but sets PC to one of `exits` (24-bit addresses, at most 4),
 * with the stack pointer as at entry. Verify mode runs the original until it
 * reaches one of them. */
void snes_set_native_jump(Snes *s, uint32_t addr, SnesNativeFn fn, const char *name, unsigned flags,
                          const uint32_t *exits, int nexits);
/* For a few instructions that leave by an indirect jump (no fixed exit):
 * verify mode runs the original for exactly `steps` instructions. */
void snes_set_native_steps(Snes *s, uint32_t addr, SnesNativeFn fn, const char *name, unsigned flags, int steps);
/* The stack around a native that isn't entered and left like a plain call
 * (set after registering it): for jump-entered code, the stack pointer at
 * its exits minus at entry (code that pushes, then hands a call that waits
 * over to the original); else the bytes pushed above the return address at
 * entry (the second half of such code, after that call). */
void snes_set_native_frame(Snes *s, uint32_t addr, int frame);
/* A guard is asked at each call: false = run the original this time (as
 * when native code is off; not verified). For routines whose original can
 * take a path that waits for frames, which native code (VBlank is held
 * while it runs) and verify mode can't. */
typedef bool (*SnesNativeGuard)(Snes *s);
void snes_set_native_guard(Snes *s, uint32_t addr, SnesNativeGuard guard);
void snes_set_native_mode(Snes *s, SnesNativeMode mode);
SnesNativeMode snes_native_mode(const Snes *s);
typedef void (*SnesReportFn)(void *user, const char *msg);
void snes_set_native_report(Snes *s, SnesReportFn fn, void *user);
/* Per-function counts since the last call; returns the number of functions. */
/* escapes: times original code it called unwound past its frame (the native
 * was abandoned and the interpreter carried on; see native.c run_native) */
typedef struct { uint32_t addr; const char *name; uint64_t calls, verified, mismatches, escapes; } SnesNativeStat;
int snes_native_stats(Snes *s, SnesNativeStat *out, int max);   /* out NULL: how many natives there are */

/* Debug: call fn just before the instruction at addr executes (doesn't replace it). */
typedef void (*SnesExecHook)(Snes *s, void *user);
void snes_set_exec_hook(Snes *s, uint32_t addr, SnesExecHook fn, void *user);
void snes_remove_exec_hooks(Snes *s, uint32_t addr);   /* every hook at addr */

/* ---- Machine state (snapshots) ----
 * The whole emulated machine: CPU, memory, video, sound chip and its state,
 * controllers, timing. Host-side things stay as they are: the ROM, audio
 * already produced, native code tables, widescreen buffers, profiling,
 * tracing and front-end settings (decoupled music). */
size_t snes_state_size(void);
void snes_save_state(const Snes *s, void *buf);
void snes_load_state(Snes *s, const void *buf);
/* The machine's state as portable bytes, for save files (state.c): fixed
 * little-endian fields, versioned, the same on every platform and build;
 * without the host's parts (ROM, buffers, frame count, ports, settings).
 * write returns the size (out NULL: the size it needs; too small: 0). read
 * changes nothing if the bytes aren't a valid state. The snapshot versions
 * work on a snes_save_state buffer instead of the running machine. */
size_t snes_state_write(const Snes *s, uint8_t *out, size_t cap);
bool snes_state_read(Snes *s, const uint8_t *in, size_t len);
size_t snes_snapshot_write(const void *snapshot, uint8_t *out, size_t cap);
bool snes_snapshot_read(void *snapshot, const uint8_t *in, size_t len);

/* Debug access. */
uint8_t snes_peek(Snes *s, uint32_t addr);          /* no side effects for RAM/ROM */
uint8_t *snes_wram(Snes *s);                        /* 128 KB */
const uint16_t *snes_vram(const Snes *s);           /* 32K words, read only */
const uint16_t *snes_cgram(const Snes *s);          /* 256 colours (BGR555), read only */
const uint8_t *snes_oam(const Snes *s);             /* 544 bytes, read only */
/* The PPU's layer and sprite setup (for tools and the hero engine's asset
 * capture): $2101 OBSEL, $2105 BGMODE, $2107-$210A BGnSC, $210B-$210C
 * BGnNBA, the four layers' scrolls, $212C TM. */
typedef struct {
  uint8_t obsel, bgmode, bgsc[4], bgnba[2], tm;
  uint16_t hofs[4], vofs[4];
} SnesPpuSetup;
void snes_ppu_setup(const Snes *s, SnesPpuSetup *out);
/* The same, and VRAM and CGRAM, as they were when the view capture line
 * (snes_set_view_capture_line) was drawn in the last frame: a level's play
 * area, not the status bar's settings at the frame's end. False before a
 * capture exists. */
bool snes_view_setup(const Snes *s, SnesPpuSetup *out, const uint16_t **vram, const uint16_t **cgram);
uint64_t snes_frame_count(const Snes *s);
/* Joypad 1 reads, for replays that stay in step whatever the timing
 * (natives can make loading take fewer frames): the count of latches the
 * game read ($4218/$4219), updated at each auto-joypad latch; and a source
 * that gives joypad 1's buttons at each latch from that count (NULL: the
 * buttons snes_set_joypad set). */
uint32_t snes_pad_polls(const Snes *s);
uint32_t snes_cpu_pc(const Snes *s);   /* bank:address of the next instruction (tools) */
uint16_t snes_cpu_x(const Snes *s);    /* the X register (tools) */
void snes_set_pad_source(Snes *s, uint16_t (*fn)(void *user, uint32_t poll), void *user);

/* Optional profile: master cycles spent per instruction, accumulated into
 * counts[] indexed by LoROM file offset (len = ROM size). NULL turns it off. */
void snes_set_profile(Snes *s, uint32_t *counts, size_t len);
/* master cycles of DMA transfers while profiling (not in the counts) */
uint64_t snes_profile_dma(const Snes *s);

/* Optional per-instruction trace callback (for comparing against MAME). */
typedef void (*SnesTraceFn)(void *user, const char *line);
void snes_set_trace(Snes *s, SnesTraceFn fn, void *user);

#ifdef __cplusplus
}
#endif
#endif
