/*
 * Controller ports: joypad and SNES Mouse, auto-read ($4218+) and manual
 * serial reads ($4016/$4017).
 *
 * Mouse report (32 bits, first bit first):
 *   bits 0-7   0
 *   bit 8/9    right / left button
 *   bits 10-11 sensitivity (0-2)
 *   bits 12-15 signature 0001
 *   bit 16     Y direction (1 = up), bits 17-23 Y magnitude
 *   bit 24     X direction (1 = left), bits 25-31 X magnitude
 */
#include "snes_internal.h"

static int clamp127(int v) { return v > 127 ? 127 : (v < -127 ? -127 : v); }

/* Builds the report for a device; returns its length in bits. */
static int build_report(Port *p, uint32_t *out) {
  switch (p->device) {
  case SNES_DEVICE_JOYPAD:
    *out = (uint32_t)p->buttons << 16;
    return 16;
  case SNES_DEVICE_MOUSE: {
    int dx = clamp127(p->mouse_dx), dy = clamp127(p->mouse_dy);
    p->mouse_dx = p->mouse_dy = 0;
    uint32_t r = 0;
    r |= (uint32_t)((p->mouse_buttons & 2) ? 1 : 0) << (31 - 8);
    r |= (uint32_t)((p->mouse_buttons & 1) ? 1 : 0) << (31 - 9);
    r |= (uint32_t)(p->mouse_sens & 3) << (31 - 11);
    r |= 1u << (31 - 15);
    r |= (uint32_t)((dy < 0 ? 0x80 : 0) | (dy < 0 ? -dy : dy)) << 8;
    r |= (uint32_t)((dx < 0 ? 0x80 : 0) | (dx < 0 ? -dx : dx));
    *out = r;
    return 32;
  }
  default:
    *out = 0;
    return 0;
  }
}

static void latch_port(Port *p) {
  uint32_t r;
  int n = build_report(p, &r);
  p->latch = r;
  p->shift_count = n;
}

static uint8_t shift_bit(Port *p) {
  if (p->device == SNES_DEVICE_NONE) return 0;
  if (p->shift_count <= 0) return 1;     /* after the report, the line reads 1 */
  uint8_t b = p->latch >> 31;
  p->latch <<= 1;
  p->shift_count--;
  return b;
}

/* Called at the start of vblank when auto-read is enabled. */
void input_autojoy(Snes *s) {
  if (s->pad_read) { s->pad_polls++; s->pad_read = false; }
  if (s->pad_source) s->port[0].buttons = s->pad_source(s->pad_source_user, s->pad_polls);
  for (int i = 0; i < 2; i++) {
    Port *p = &s->port[i];
    latch_port(p);
    uint16_t v = 0;
    for (int b = 0; b < 16; b++) v = (v << 1) | shift_bit(p);
    s->joy_auto[i] = v;
  }
  s->joy_auto[2] = s->joy_auto[3] = 0;
}

uint8_t input_read_serial(Snes *s, int port) {
  Port *p = &s->port[port];
  if (s->joy_strobe & 1) {
    /* reading with the latch held: the mouse cycles its sensitivity */
    if (p->device == SNES_DEVICE_MOUSE) p->mouse_sens = (p->mouse_sens + 1) % 3;
    latch_port(p);
    return p->latch >> 31;
  }
  return shift_bit(p);
}

void input_write_strobe(Snes *s, uint8_t v) {
  uint8_t old = s->joy_strobe;
  s->joy_strobe = v;
  if ((old & 1) && !(v & 1)) {
    latch_port(&s->port[0]);
    latch_port(&s->port[1]);
  }
}
