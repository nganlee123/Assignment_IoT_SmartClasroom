// Small bitwise CRC32 (IEEE 802.3), enough for firmware relay checks (no lookup table, ~1 MB/s).
#pragma once
#include <stdint.h>
#include <stddef.h>

static inline uint32_t crc32_update(uint32_t crc, const uint8_t *d, size_t n)
{
  crc = ~crc;
  while (n--) {
    crc ^= *d++;
    for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}
