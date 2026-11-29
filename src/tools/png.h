#ifndef KAW_PNG_H
#define KAW_PNG_H
#include <stdint.h>
int png_write_xrgb(const char *path, const uint32_t *px, int w, int h);
#endif
