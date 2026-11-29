/* Minimal PNG writer (uncompressed deflate blocks), no dependencies. */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include "png.h"

static uint32_t crc_table[256];
static void crc_init(void) {
  for (uint32_t n = 0; n < 256; n++) {
    uint32_t c = n;
    for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    crc_table[n] = c;
  }
}
static uint32_t crc(uint32_t c, const uint8_t *b, size_t n) {
  c = ~c;
  while (n--) c = crc_table[(c ^ *b++) & 0xFF] ^ (c >> 8);
  return ~c;
}
static void put32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void chunk(FILE *f, const char *type, const uint8_t *data, uint32_t len) {
  uint8_t hdr[8];
  put32(hdr, len);
  for (int i = 0; i < 4; i++) hdr[4 + i] = type[i];
  fwrite(hdr, 1, 8, f);
  if (len) fwrite(data, 1, len, f);
  uint32_t c = crc(0, hdr + 4, 4);
  c = crc(c, data, len);
  uint8_t t[4];
  put32(t, c);
  fwrite(t, 1, 4, f);
}

int png_write_xrgb(const char *path, const uint32_t *px, int w, int h) {
  crc_init();
  FILE *f = fopen(path, "wb");
  if (!f) return -1;
  static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  fwrite(sig, 1, 8, f);
  uint8_t ihdr[13];
  put32(ihdr, w); put32(ihdr + 4, h);
  ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
  chunk(f, "IHDR", ihdr, 13);

  size_t raw_len = (size_t)h * (1 + w * 3);
  uint8_t *raw = malloc(raw_len);
  for (int y = 0; y < h; y++) {
    uint8_t *r = raw + (size_t)y * (1 + w * 3);
    *r++ = 0;
    for (int x = 0; x < w; x++) {
      uint32_t c = px[y * w + x];
      *r++ = c >> 16; *r++ = c >> 8; *r++ = c;
    }
  }
  size_t nblocks = (raw_len + 65534) / 65535;
  size_t z_len = 2 + raw_len + nblocks * 5 + 4;
  uint8_t *z = malloc(z_len), *o = z;
  *o++ = 0x78; *o++ = 0x01;
  uint32_t a = 1, b = 0;
  for (size_t i = 0; i < raw_len; i++) { a = (a + raw[i]) % 65521; b = (b + a) % 65521; }
  for (size_t off = 0; off < raw_len; off += 65535) {
    size_t n = raw_len - off < 65535 ? raw_len - off : 65535;
    *o++ = (off + n == raw_len) ? 1 : 0;
    *o++ = n & 0xFF; *o++ = n >> 8; *o++ = ~n & 0xFF; *o++ = (~n >> 8) & 0xFF;
    for (size_t i = 0; i < n; i++) *o++ = raw[off + i];
  }
  put32(o, (b << 16) | a); o += 4;
  chunk(f, "IDAT", z, (uint32_t)(o - z));
  chunk(f, "IEND", NULL, 0);
  free(raw); free(z);
  fclose(f);
  return 0;
}
