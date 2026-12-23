#ifndef BRIDGE_TWO_WAY_DIGEST_H
#define BRIDGE_TWO_WAY_DIGEST_H
#include <stddef.h>

#define BRIDGE_DIGEST_HEX_LENGTH 64
int bridge_digest_supported(void);
int bridge_digest_hex(const char *bytes, size_t size,
                      char out[BRIDGE_DIGEST_HEX_LENGTH + 1]);
#endif
