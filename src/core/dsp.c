/*
 * S-DSP: 8 BRR sample voices with pitch, ADSR/GAIN envelopes, noise, pitch
 * modulation, and echo with an 8-tap FIR filter. One call = one 32 kHz sample.
 *
 * Written from the public hardware documentation. The hardware interpolates
 * with a 4-tap Gaussian kernel stored as a 512-entry ROM table; here the kernel
 * is computed from a Gaussian fitted to that table's published shape (taps sum
 * to 2048, centre tap ~1305), so output is very close to, but not bit-identical
 * with, real hardware.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "snes_internal.h"

enum { ENV_RELEASE, ENV_ATTACK, ENV_DECAY, ENV_SUSTAIN };

typedef struct {
  int16_t buf[12];       /* decoded BRR samples (ring, 3 groups of 4) */
  int buf_pos;
  uint16_t brr_addr;     /* current BRR block */
  int brr_offset;        /* byte within block: 1, 3, 5, 7 (next pair to decode) */
  uint16_t counter;      /* pitch counter */
  int env;               /* 0..0x7FF */
  int env_mode;
  int kon_delay;
  int out;               /* last output, for pitch modulation */
  bool end_pending;
} Voice;

struct DspState {
  uint8_t regs[128];
  Voice v[8];
  int counter;           /* global rate counter */
  int noise;
  uint8_t new_kon;
  int echo_pos;
  int echo_hist[8][2];
  int echo_hist_pos;
  int16_t gauss[512];
};

static const int rate_period[32] = {
  0, 2048, 1536, 1280, 1024, 768, 640, 512, 384, 320, 256, 192, 160, 128, 96, 80,
  64, 48, 40, 32, 24, 20, 16, 12, 10, 8, 6, 5, 4, 3, 2, 1,
};
static const int rate_offset[32] = {
  1, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536,
  0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 0, 0,
};
#define COUNTER_RANGE 30720

static void build_gauss(struct DspState *d) {
  /* d.gauss[i] = weight of a sample at distance (i/256) from the read point,
   * for i in 0..511 (distance 0..2). Tap weights for fraction f: g(f+1), g(f),
   * g(1-f), g(2-f), scaled so each set sums to 2048. */
  const double sigma = 0.631;
  double raw[512];
  for (int i = 0; i < 512; i++) {
    double x = (511 - i) / 256.0;   /* index 511 = distance 0, as the hardware table is laid out */
    raw[i] = exp(-(x * x) / (2 * sigma * sigma));
  }
  for (int f = 0; f < 256; f++) {
    double sum = raw[255 - f] + raw[511 - f] + raw[256 + f] + raw[f];
    double k = 2048.0 / sum;
    d->gauss[255 - f] = (int16_t)lrint(raw[255 - f] * k);
    d->gauss[511 - f] = (int16_t)lrint(raw[511 - f] * k);
    d->gauss[256 + f] = (int16_t)lrint(raw[256 + f] * k);
    d->gauss[f] = (int16_t)lrint(raw[f] * k);
  }
}

size_t dsp_state_size(void) { return sizeof(struct DspState); }

struct DspState *dsp_create(void) {
  struct DspState *d = calloc(1, sizeof *d);
  if (d) build_gauss(d);
  return d;
}
void dsp_destroy(struct DspState *d) { free(d); }

/* the portable state (state.c): everything but the interpolation table */
void dsp_state_write(const struct DspState *d, StateW *w) {
  st_put(w, d->regs, 128);
  for (int i = 0; i < 8; i++) {
    const Voice *v = &d->v[i];
    for (int k = 0; k < 12; k++) st_u16(w, (uint16_t)v->buf[k]);
    st_u32(w, (uint32_t)v->buf_pos); st_u16(w, v->brr_addr); st_u32(w, (uint32_t)v->brr_offset);
    st_u16(w, v->counter); st_u32(w, (uint32_t)v->env); st_u32(w, (uint32_t)v->env_mode);
    st_u32(w, (uint32_t)v->kon_delay); st_u32(w, (uint32_t)v->out); st_u8(w, v->end_pending);
  }
  st_u32(w, (uint32_t)d->counter); st_u32(w, (uint32_t)d->noise); st_u8(w, d->new_kon);
  st_u32(w, (uint32_t)d->echo_pos);
  for (int i = 0; i < 8; i++) { st_u32(w, (uint32_t)d->echo_hist[i][0]); st_u32(w, (uint32_t)d->echo_hist[i][1]); }
  st_u32(w, (uint32_t)d->echo_hist_pos);
}
void dsp_state_read(struct DspState *d, StateR *r) {
  st_get(r, d->regs, 128);
  for (int i = 0; i < 8; i++) {
    Voice *v = &d->v[i];
    for (int k = 0; k < 12; k++) v->buf[k] = (int16_t)st_g16(r);
    v->buf_pos = (int)st_g32(r) % 12; if (v->buf_pos < 0) v->buf_pos = 0;
    v->brr_addr = st_g16(r); v->brr_offset = (int)st_g32(r);
    v->counter = st_g16(r); v->env = (int)st_g32(r); v->env_mode = (int)st_g32(r);
    v->kon_delay = (int)st_g32(r); v->out = (int)st_g32(r); v->end_pending = st_g8(r) != 0;
  }
  d->counter = (int)st_g32(r); d->noise = (int)st_g32(r); d->new_kon = st_g8(r);
  d->echo_pos = (int)st_g32(r);
  for (int i = 0; i < 8; i++) { d->echo_hist[i][0] = (int)st_g32(r); d->echo_hist[i][1] = (int)st_g32(r); }
  d->echo_hist_pos = (int)st_g32(r) & 7;
}

void dsp_reset(struct DspState *d) {
  int16_t g[512];
  memcpy(g, d->gauss, sizeof g);
  memset(d, 0, sizeof *d);
  memcpy(d->gauss, g, sizeof g);
  d->regs[0x6C] = 0xE0;   /* FLG: soft reset, mute, echo writes off */
  d->noise = 0x4000;
  d->counter = 0;
}

#define R(d, a) ((d)->regs[(a)])
#define VR(d, v, a) ((d)->regs[((v) << 4) | (a)])

uint8_t dsp_read(struct DspState *d, uint8_t addr) { return d->regs[addr & 0x7F]; }

void dsp_write(struct DspState *d, uint8_t addr, uint8_t v) {
  addr &= 0x7F;
  d->regs[addr] = v;
  if (addr == 0x7C) d->regs[0x7C] = 0;          /* ENDX: any write clears it */
  if (addr == 0x4C) d->new_kon = v;             /* KON */
}

static bool rate_tick(struct DspState *d, int rate) {
  if (rate == 0) return false;
  return ((d->counter + rate_offset[rate]) % rate_period[rate]) == 0;
}

static inline int clamp16(int v) { return v > 32767 ? 32767 : (v < -32768 ? -32768 : v); }

static void decode_brr(struct DspState *d, Voice *vc, uint8_t *ram) {
  uint8_t header = ram[vc->brr_addr];
  int shift = header >> 4, filter = header & 0x0C;
  for (int k = 0; k < 4; k++) {
    uint8_t byte = ram[(uint16_t)(vc->brr_addr + vc->brr_offset + (k >> 1))];
    int nib = (k & 1) ? (byte & 0x0F) : (byte >> 4);
    int s = (nib ^ 8) - 8;                      /* sign-extend 4 bits */
    s = (s << shift) >> 1;
    if (shift >= 0x0D) s = (s < 0) ? -2048 : 0;
    int p1 = vc->buf[(vc->buf_pos + 11) % 12];
    int p2 = vc->buf[(vc->buf_pos + 10) % 12] >> 1;
    if (filter >= 8) {
      s += p1; s -= p2;
      if (filter == 8) { s += p2 >> 4; s += (p1 * -3) >> 6; }
      else { s += (p1 * -13) >> 7; s += (p2 * 3) >> 4; }
    } else if (filter) {
      s += p1 >> 1; s += (-p1) >> 5;
    }
    s = clamp16(s);
    s = (int16_t)(s * 2);
    vc->buf[vc->buf_pos] = (int16_t)s;
    vc->buf_pos = (vc->buf_pos + 1) % 12;
  }
  vc->brr_offset += 2;
}

static void key_on(struct DspState *d, int n, uint8_t *ram) {
  Voice *vc = &d->v[n];
  uint16_t dir = R(d, 0x5D) << 8;
  uint16_t entry = (uint16_t)(dir + VR(d, n, 4) * 4);
  vc->brr_addr = ram[entry] | (ram[(uint16_t)(entry + 1)] << 8);
  vc->brr_offset = 1;
  vc->buf_pos = 0;
  memset(vc->buf, 0, sizeof vc->buf);
  vc->counter = 0;
  vc->env = 0;
  vc->env_mode = ENV_ATTACK;
  vc->kon_delay = 5;
  vc->end_pending = false;
  d->regs[0x7C] &= ~(1 << n);
}

static void run_envelope(struct DspState *d, Voice *vc, int n) {
  if (vc->env_mode == ENV_RELEASE) {
    vc->env -= 8;
    if (vc->env < 0) vc->env = 0;
    return;
  }
  uint8_t adsr1 = VR(d, n, 5), adsr2 = VR(d, n, 6), gain = VR(d, n, 7);
  int env = vc->env, rate;
  if (adsr1 & 0x80) {
    if (vc->env_mode == ENV_ATTACK) {
      rate = (adsr1 & 0x0F) * 2 + 1;
      if (rate_tick(d, rate)) env += (rate == 31) ? 1024 : 32;
    } else if (vc->env_mode == ENV_DECAY) {
      rate = ((adsr1 >> 4) & 7) * 2 + 16;
      if (rate_tick(d, rate)) env -= ((env - 1) >> 8) + 1;
    } else {
      rate = adsr2 & 0x1F;
      if (rate_tick(d, rate)) env -= ((env - 1) >> 8) + 1;
    }
  } else if (!(gain & 0x80)) {
    env = (gain & 0x7F) * 16;
  } else {
    rate = gain & 0x1F;
    if (rate_tick(d, rate)) {
      switch ((gain >> 5) & 3) {
      case 0: env -= 32; break;
      case 1: env -= ((env - 1) >> 8) + 1; break;
      case 2: env += 32; break;
      case 3: env += (env < 0x600) ? 32 : 8; break;
      }
    }
  }
  if (env > 0x7FF) {
    env = 0x7FF;
    if (vc->env_mode == ENV_ATTACK && (adsr1 & 0x80)) vc->env_mode = ENV_DECAY;
  }
  if (env < 0) env = 0;
  if (vc->env_mode == ENV_DECAY && (adsr1 & 0x80) && (env >> 8) == (adsr2 >> 5)) vc->env_mode = ENV_SUSTAIN;
  vc->env = env;
}

void dsp_sample(struct DspState *d, uint8_t *ram, int16_t *outl, int16_t *outr) {
  uint8_t flg = R(d, 0x6C);
  if (--d->counter < 0) d->counter = COUNTER_RANGE - 1;

  /* noise */
  if (rate_tick(d, flg & 0x1F)) {
    int fb = (d->noise << 13) ^ (d->noise << 14);
    d->noise = (fb & 0x4000) ^ (d->noise >> 1);
  }

  /* key on / off */
  if (d->new_kon) {
    for (int n = 0; n < 8; n++) if (d->new_kon & (1 << n)) key_on(d, n, ram);
    d->new_kon = 0;
  }
  uint8_t koff = R(d, 0x5C);
  if (flg & 0x80) {           /* soft reset: everything off */
    for (int n = 0; n < 8; n++) { d->v[n].env_mode = ENV_RELEASE; d->v[n].env = 0; }
  }

  int main_l = 0, main_r = 0, echo_l = 0, echo_r = 0;
  int prev_out = 0;
  for (int n = 0; n < 8; n++) {
    Voice *vc = &d->v[n];
    if (koff & (1 << n)) vc->env_mode = ENV_RELEASE;

    int pitch = (VR(d, n, 2) | (VR(d, n, 3) << 8)) & 0x3FFF;
    if (n > 0 && (R(d, 0x2D) & (1 << n))) pitch += ((prev_out >> 5) * pitch) >> 10;
    if (pitch < 0) pitch = 0;
    if (pitch > 0x3FFF) pitch = 0x3FFF;

    int out = 0;
    if (vc->kon_delay > 0) {
      vc->kon_delay--;
      /* decode the first samples during the key-on delay */
      if (vc->kon_delay == 4 || vc->kon_delay == 3 || vc->kon_delay == 2) decode_brr(d, vc, ram);
      vc->env = 0;
    } else {
      /* interpolate */
      int fr = (vc->counter >> 4) & 0xFF;
      int base = (vc->buf_pos + (vc->counter >> 12)) % 12;
      int s0 = vc->buf[base], s1 = vc->buf[(base + 1) % 12];
      int s2 = vc->buf[(base + 2) % 12], s3 = vc->buf[(base + 3) % 12];
      int s = (d->gauss[255 - fr] * s0) >> 11;
      s += (d->gauss[511 - fr] * s1) >> 11;
      s += (d->gauss[256 + fr] * s2) >> 11;
      s = (int16_t)s;
      s += (d->gauss[fr] * s3) >> 11;
      s = clamp16(s) & ~1;
      if (R(d, 0x3D) & (1 << n)) s = (int16_t)(d->noise * 2);

      run_envelope(d, vc, n);
      out = ((s * vc->env) >> 11) & ~1;

      /* advance */
      int c = vc->counter + pitch;
      while (c >= 0x4000) {
        c -= 0x4000;
        if (vc->brr_offset >= 9) {
          uint8_t header = ram[vc->brr_addr];
          if (header & 1) {
            d->regs[0x7C] |= 1 << n;
            if (header & 2) {
              uint16_t dir = R(d, 0x5D) << 8;
              uint16_t entry = (uint16_t)(dir + VR(d, n, 4) * 4);
              vc->brr_addr = ram[(uint16_t)(entry + 2)] | (ram[(uint16_t)(entry + 3)] << 8);
            } else {
              vc->env_mode = ENV_RELEASE;
              vc->env = 0;
              vc->brr_addr += 9;
            }
          } else {
            vc->brr_addr += 9;
          }
          vc->brr_offset = 1;
        }
        decode_brr(d, vc, ram);
      }
      vc->counter = c;
    }
    vc->out = out;
    prev_out = out;
    VR(d, n, 8) = vc->env >> 4;
    VR(d, n, 9) = (out >> 8) & 0xFF;

    int vl = (int8_t)VR(d, n, 0), vr = (int8_t)VR(d, n, 1);
    int l = (out * vl) >> 7, r = (out * vr) >> 7;
    main_l = clamp16(main_l + l);
    main_r = clamp16(main_r + r);
    if (R(d, 0x4D) & (1 << n)) { echo_l = clamp16(echo_l + l); echo_r = clamp16(echo_r + r); }
  }

  /* echo */
  uint16_t esa = R(d, 0x6D) << 8;
  int edl = R(d, 0x7D) & 0x0F;
  int echo_size = edl ? edl * 0x800 : 4;
  uint16_t ea = (uint16_t)(esa + d->echo_pos);
  int in_l = (int16_t)(ram[ea] | (ram[(uint16_t)(ea + 1)] << 8)) >> 1;
  int in_r = (int16_t)(ram[(uint16_t)(ea + 2)] | (ram[(uint16_t)(ea + 3)] << 8)) >> 1;
  d->echo_hist_pos = (d->echo_hist_pos + 1) & 7;
  d->echo_hist[d->echo_hist_pos][0] = in_l;
  d->echo_hist[d->echo_hist_pos][1] = in_r;
  int fir_l = 0, fir_r = 0;
  for (int k = 0; k < 8; k++) {
    int c = (int8_t)R(d, (k << 4) | 0x0F);
    int h = (d->echo_hist_pos + 1 + k) & 7;     /* oldest first */
    fir_l += (d->echo_hist[h][0] * c) >> 6;
    fir_r += (d->echo_hist[h][1] * c) >> 6;
  }
  fir_l = clamp16(fir_l) & ~1;
  fir_r = clamp16(fir_r) & ~1;

  int ml = clamp16(((main_l * (int8_t)R(d, 0x0C)) >> 7) + ((fir_l * (int8_t)R(d, 0x2C)) >> 7));
  int mr = clamp16(((main_r * (int8_t)R(d, 0x1C)) >> 7) + ((fir_r * (int8_t)R(d, 0x3C)) >> 7));
  if (flg & 0x40) ml = mr = 0;

  if (!(flg & 0x20)) {
    int efb = (int8_t)R(d, 0x0D);
    int wl = clamp16(echo_l + ((fir_l * efb) >> 7)) & ~1;
    int wr = clamp16(echo_r + ((fir_r * efb) >> 7)) & ~1;
    ram[ea] = wl & 0xFF; ram[(uint16_t)(ea + 1)] = (wl >> 8) & 0xFF;
    ram[(uint16_t)(ea + 2)] = wr & 0xFF; ram[(uint16_t)(ea + 3)] = (wr >> 8) & 0xFF;
  }
  d->echo_pos += 4;
  if (d->echo_pos >= echo_size) d->echo_pos = 0;

  *outl = (int16_t)ml;
  *outr = (int16_t)mr;
}
