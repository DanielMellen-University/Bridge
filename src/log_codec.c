#include "log_codec.h"
#include <stdint.h>

static int hex_value(unsigned char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static int plain(unsigned char c) {
    return c >= 32 && c <= 126 && c != '\\';
}

size_t bridge_log_escape(const char *bytes, size_t length, char *out) {
    const char hex[] = "0123456789abcdef";
    size_t n = 0;
    if (!length || length > BRIDGE_LOG_FIELD_BYTES) return SIZE_MAX;
    for (size_t i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)bytes[i];
        if (plain(c)) out[n++] = (char)c;
        else {
            out[n++] = '\\';
            out[n++] = 'x';
            out[n++] = hex[c >> 4];
            out[n++] = hex[c & 15];
        }
    }
    out[n] = 0;
    return n;
}

int bridge_log_safe_field(const char *bytes, size_t length) {
    size_t count = 0;
    if (!length || length > BRIDGE_LOG_ESCAPE_BYTES) return 0;
    for (size_t i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)bytes[i];
        if (++count > BRIDGE_LOG_FIELD_BYTES) return 0;
        if (plain(c)) continue;
        if (c != '\\' || length - i < 4 || bytes[i + 1] != 'x') return 0;
        int high = hex_value((unsigned char)bytes[i + 2]), low = hex_value((unsigned char)bytes[i + 3]);
        if (high < 0 || low < 0 || plain((unsigned char)(16 * high + low))) return 0;
        i += 3;
    }
    return 1;
}
