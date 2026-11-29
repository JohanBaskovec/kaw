#ifndef KAW_SHA256_H
#define KAW_SHA256_H
#include <stddef.h>
#include <stdint.h>

void sha256(const uint8_t *data, size_t len, uint8_t out[32]);

typedef enum { KAW_ROM_OK, KAW_ROM_OTHER_VERSION, KAW_ROM_WRONG_GAME } KawRomCheck;
/* Checks a ROM file against the supported King Arthur's World (USA) v1.0. */
KawRomCheck kaw_check_rom(const uint8_t *data, size_t len);
const char *kaw_rom_message(KawRomCheck c);

#endif
