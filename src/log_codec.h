#ifndef BRIDGE_LOG_CODEC_H
#define BRIDGE_LOG_CODEC_H
#include <stddef.h>

#define BRIDGE_LOG_FIELD_BYTES 4096
#define BRIDGE_LOG_ESCAPE_BYTES (4 * BRIDGE_LOG_FIELD_BYTES)

/* The returned length excludes the NUL. SIZE_MAX indicates invalid input. */
size_t bridge_log_escape(const char *bytes, size_t length, char *out);
int bridge_log_safe_field(const char *bytes, size_t length);
#endif
