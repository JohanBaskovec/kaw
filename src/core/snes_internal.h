/* Internal state shared by the core's modules. Not part of the public API. */
#ifndef KAW_SNES_INTERNAL_H
#define KAW_SNES_INTERNAL_H

#include <stdbool.h>
#include <stdint.h>
#include "snes.h"

/* ---- timing (master clock cycles, NTSC) ---- */
enum {
  MASTER_PER_LINE = 1364,
  LINES_PER_FRAME = 262,
  VBLANK_LINE = 225,          /* first line of vertical blank (overscan off; 240 with it) */
  HDMA_HPOS = 1104,           /* start of horizontal blank */
};

/* ---- 65816 ---- */
typedef struct Cpu {
  uint16_t a, x, y, s, d, pc;
  uint8_t db, pb;
  uint8_t p;                  /* NVMXDIZC */
  bool e;                     /* emulation mode */
  bool waiting;               /* WAI */
  bool stopped;               /* STP */
  bool nmi_pending;
  bool irq_line;
} Cpu;

enum { FLAG_C = 0x01, FLAG_Z = 0x02, FLAG_I = 0x04, FLAG_D = 0x08,
       FLAG_X = 0x10, FLAG_M = 0x20, FLAG_V = 0x40, FLAG_N = 0x80 };

/* ---- DMA ---- */
typedef struct DmaChannel {
  uint8_t ctrl;               /* $43x0 DMAPx */
  uint8_t bbad;               /* $43x1 */
  uint16_t a1t;               /* $43x2-3 */
  uint8_t a1b;                /* $43x4 */
  uint16_t das;               /* $43x5-6 (also HDMA indirect address) */
  uint8_t dasb;               /* $43x7 HDMA indirect bank */
  uint16_t a2a;               /* $43x8-9 HDMA table address */
  uint8_t ntrl;               /* $43xA HDMA line counter */
  uint8_t unused;             /* $43xB / $43xF */
  bool hdma_do_transfer;
  bool hdma_terminated;
} DmaChannel;

/* ---- PPU ---- */
typedef struct Ppu {
  uint16_t vram[0x8000];
  uint16_t cgram[256];
  uint8_t oam[544];

  uint8_t inidisp, obsel, bgmode, mosaic;
  uint8_t bgsc[4], bgnba[2];
  uint16_t bghofs[4], bgvofs[4];
  uint8_t bgofs_latch, bghofs_latch;
  uint8_t vmain;
  uint16_t vmaddr, vram_read_buf;
  uint8_t m7sel;
  int16_t m7a, m7b, m7c, m7d, m7x, m7y;
  uint16_t m7hofs, m7vofs;
  uint8_t m7_latch;
  uint8_t cgadd_byte;         /* byte address 0-511 */
  uint16_t cgadd;
  uint8_t cg_latch;
  uint16_t oamadd, oamadd_reload;
  uint8_t oam_latch;
  uint8_t w12sel, w34sel, wobjsel;
  uint8_t wh0, wh1, wh2, wh3;
  uint8_t wbglog, wobjlog;
  uint8_t tm, ts, tmw, tsw;
  uint8_t cgwsel, cgadsub;
  uint8_t fixed_r, fixed_g, fixed_b;
  uint8_t setini;
  uint16_t hcount, vcount;
  bool hv_latched;
  bool hcount_flip, vcount_flip;
  uint8_t ppu1_mdr, ppu2_mdr;

  int front_height;                  /* lines in the frame in front (224 or 239) */
  uint32_t framebuffer[SNES_WIDTH * SNES_HEIGHT_MAX];
  uint32_t front[SNES_WIDTH * SNES_HEIGHT_MAX];

  /* widescreen (snes.h); buffers on the heap so machine snapshots stay small */
  int wide, wide_next;               /* extra pixels per side: this frame / requested */
  struct PpuWide *w;
} Ppu;

typedef struct PpuWide {
  uint32_t fb[(SNES_WIDTH + 2 * SNES_WIDE_MAX) * SNES_HEIGHT_MAX];
  uint32_t front[(SNES_WIDTH + 2 * SNES_WIDE_MAX) * SNES_HEIGHT_MAX];
  int front_extra;                   /* `wide` of the frame in front */
  SnesWideHooks hooks;
  SnesSprite spr[SNES_WIDE_SPRITES_MAX];
  int nspr;
  /* view renders */
  int cap_line;                      /* capture the PPU as this line is drawn (0 = off) */
  bool cap_valid;
  struct Ppu *cap;                   /* the captured state (up to `framebuffer`) */
  uint16_t backdrop[SNES_HEIGHT_MAX + 1];   /* CGRAM 0 as each line was drawn */
} PpuWide;

/* ---- APU (SPC700 + DSP) ---- */
typedef struct Dsp Dsp;
typedef struct Apu {
  uint8_t ram[0x10000];
  /* SPC700 registers */
  uint16_t pc;
  uint8_t a, x, y, sp, psw;
  bool stopped;
  /* I/O */
  uint8_t in_ports[4];        /* written by the main CPU */
  uint8_t out_ports[4];       /* written by the SPC700 */
  uint8_t control;            /* $F1 */
  uint8_t dsp_addr;           /* $F2 */
  uint8_t timer_target[3];
  uint8_t timer_div[3];
  uint8_t timer_out[3];
  bool timer_enabled[3];
  bool ipl_enabled;
  uint8_t ipl_state, ipl_index;   /* boot protocol (see apu.c) */
  uint16_t ipl_addr;
  uint64_t cycles;            /* SPC700 cycles run so far */
  struct DspState *dsp;
} Apu;

/* ---- controllers ---- */
typedef struct Port {
  SnesDevice device;
  uint16_t buttons;
  int mouse_dx, mouse_dy, mouse_buttons;
  uint8_t mouse_sens;
  uint32_t latch;             /* bits being shifted out by $4016/$4017 */
  int shift_count;
} Port;

struct Snes {
  Cpu cpu;
  Ppu ppu;
  Apu apu;
  DmaChannel dma[8];

  uint8_t *rom;
  uint32_t rom_size;
  uint8_t wram[0x20000];
  uint32_t wram_addr;         /* $2181-$2183 */

  /* CPU I/O registers */
  uint8_t nmitimen, wrio, memsel, hdmaen;
  uint8_t wrmpya, wrmpyb;
  uint16_t wrdiv, rddiv, rdmpy;
  uint16_t htime, vtime;
  bool nmi_flag;              /* $4210 bit 7 */
  bool irq_flag;              /* $4211 bit 7 */
  uint16_t joy_auto[4];       /* $4218-$421F */
  uint32_t pad_polls;         /* joypad 1 latches the game read ($4218/$4219), counted at the next latch */
  bool pad_read;              /* the latest latch was read */
  uint16_t (*pad_source)(void *user, uint32_t poll);   /* host: joypad 1's buttons by read count (replays) */
  void *pad_source_user;
  uint64_t autojoy_busy_until;
  Port port[2];
  uint8_t joy_strobe;

  /* timing */
  uint64_t master;            /* master cycles since power on */
  uint64_t line_start;        /* master cycle at start of current line */
  uint16_t line;              /* current scanline */
  uint16_t vblank_line;       /* this frame's first line of vertical blank: 225, or 240 with overscan */
  uint64_t frames;
  uint8_t mdr;                /* open bus */
  bool frame_done;
  bool hdma_done_this_line;
  uint64_t apu_master;        /* master time the APU has been run up to */
  uint64_t apu_base_master;   /* master time / APU cycle pair the coupled */
  uint64_t apu_base_cycles;   /*   clock is measured from */

  /* "music at normal speed": the APU runs on real time (driven by the front end
   * through snes_audio_run) while the CPU may run faster. CPU writes to the APU
   * ports are queued and delivered in order; a CPU read of the ports (only done
   * while uploading data) couples the clocks again for a couple of frames. */
  bool apu_decoupled;         /* the setting */
  int apu_coupled_frames;     /* > 0: temporarily coupled */
  bool apu_new_batch;         /* next queued write starts a new batch (frame) */
  struct { uint8_t port, value; bool batch_start; } apu_queue[512];
  uint32_t apu_q_head, apu_q_tail;
  uint64_t apu_next_write;    /* earliest APU cycle for the next queued write */

  /* audio ring buffer, stereo frames */
  int16_t audio[8192 * 2];
  uint32_t audio_wr, audio_rd;

  SnesTraceFn trace;
  void *trace_user;

  /* native (translated) functions and debug exec hooks; see native.c */
  struct NativeTable *natives;
  SnesNativeMode native_mode;
  bool in_shadow;             /* verify mode: running the original as reference */
  uint16_t sp_low;            /* verify mode: the lowest stack pointer reached (pushes) */
  uint32_t *profile;          /* optional: master cycles per ROM offset */
  size_t profile_len;
  uint64_t profile_nested;    /* cycles of nested instructions (native calls) */
  uint64_t profile_dma;       /* cycles of DMA transfers, wherever they were started */
  int draw_first, draw_last;  /* lines the PPU draws (snes_set_draw_lines; the host's) */
};

/* bus.c */
uint8_t bus_read(Snes *s, uint32_t addr);
void bus_write(Snes *s, uint32_t addr, uint8_t v);
void bus_idle(Snes *s);                 /* one internal CPU cycle */
void bus_reset(Snes *s);
void bus_advance(Snes *s, uint32_t cycles);
uint8_t bus_read_a(Snes *s, uint32_t addr, bool side_effects);  /* no timing */
void bus_write_a(Snes *s, uint32_t addr, uint8_t v);            /* no timing */

/* cpu.c */
void cpu_reset(Snes *s);
void cpu_step(Snes *s);
void snes_step(Snes *s);   /* cpu_step and the scheduler, as snes_run_frame runs them */
void cpu_trace_line(Snes *s, char *buf, size_t n);

/* dma.c */
void dma_start(Snes *s, uint8_t mask);
void hdma_init(Snes *s);
void hdma_run_line(Snes *s);
uint8_t dma_read_reg(Snes *s, uint16_t addr);
void dma_write_reg(Snes *s, uint16_t addr, uint8_t v);

/* ppu.c */
void ppu_reset(Ppu *p);
uint8_t ppu_read(Snes *s, uint16_t addr);
void ppu_write(Snes *s, uint16_t addr, uint8_t v);
void ppu_render_line(Snes *s, int line);
void ppu_end_frame(Snes *s);
bool ppu_sprite_opaque(Snes *s, const SnesViewSprite *e, int col, int row);
bool ppu_bg_opaque(Snes *s, int layer, uint16_t e, int fx, int fy);
int ppu_sprite_size(Snes *s, const SnesViewSprite *e, int *h);
void ppu_render_view(Snes *s, int x0, int y0, int w, int h, unsigned layers,
                     const SnesViewSprite *spr, int nspr, int back_last, uint32_t *out, int stride);
void ppu_latch_hv(Snes *s);

/* apu.c */
void apu_reset(Apu *a);
void apu_run_until(Snes *s, uint64_t master);
uint8_t apu_cpu_read(Snes *s, uint8_t port);
void apu_cpu_write(Snes *s, uint8_t port, uint8_t v);
bool apu_is_decoupled(Snes *s);
void apu_recouple(Snes *s);
void apu_run_cycles(Snes *s, uint64_t cycles);
void audio_push(Snes *s, int16_t l, int16_t r);

/* native.c */
bool native_dispatch(Snes *s, uint32_t pc24);   /* true if the instruction was handled */
void native_free(Snes *s);

/* dsp.c */
size_t dsp_state_size(void);
/* portable state (state.c's save files): little-endian, fixed layout */
typedef struct StateW { uint8_t *p; size_t n, cap; } StateW;
typedef struct StateR { const uint8_t *p; size_t n, len; bool bad; } StateR;
void st_put(StateW *w, const void *v, size_t n);
void st_u8(StateW *w, uint32_t v);
void st_u16(StateW *w, uint32_t v);
void st_u32(StateW *w, uint32_t v);
void st_u64(StateW *w, uint64_t v);
void st_get(StateR *r, void *v, size_t n);
uint8_t st_g8(StateR *r);
uint16_t st_g16(StateR *r);
uint32_t st_g32(StateR *r);
uint64_t st_g64(StateR *r);
void dsp_state_write(const struct DspState *d, StateW *w);
void dsp_state_read(struct DspState *d, StateR *r);
struct DspState *dsp_create(void);
void dsp_destroy(struct DspState *d);
void dsp_reset(struct DspState *d);
uint8_t dsp_read(struct DspState *d, uint8_t addr);
void dsp_write(struct DspState *d, uint8_t addr, uint8_t v);
/* run one 32 kHz sample (every 32 SPC700 cycles), using APU RAM */
void dsp_sample(struct DspState *d, uint8_t *aram, int16_t *l, int16_t *r);

/* input.c */
void input_autojoy(Snes *s);
uint8_t input_read_serial(Snes *s, int port);
void input_write_strobe(Snes *s, uint8_t v);

#endif
