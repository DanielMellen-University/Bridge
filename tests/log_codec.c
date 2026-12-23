#include "log_codec.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "log codec: %s\n", #test); return 1; } } while (0)

int main(void) {
    const char hostile[] = { 'a', '\n', '\x1b', '[', 'm', '\\', '\0', (char)0xe2, 'z' };
    const char expected[] = "a\\x0a\\x1b[m\\x5c\\x00\\xe2z";
    char out[BRIDGE_LOG_ESCAPE_BYTES + 1], large[BRIDGE_LOG_FIELD_BYTES + 1];
    CHECK(bridge_log_escape(hostile, sizeof hostile, out) == sizeof expected - 1);
    CHECK(strcmp(out, expected) == 0 && bridge_log_safe_field(out, strlen(out)));
    CHECK(bridge_log_safe_field("path with spaces/f.txt", 22));
    CHECK(!bridge_log_safe_field("a\nb", 3));
    CHECK(!bridge_log_safe_field("\\x41", 4));
    CHECK(!bridge_log_safe_field("\\x0G", 4));
    CHECK(!bridge_log_safe_field("\\x0", 3));
    memset(large, '\n', sizeof large);
    CHECK(bridge_log_escape(large, sizeof large, out) == SIZE_MAX);
    CHECK(bridge_log_escape(large, BRIDGE_LOG_FIELD_BYTES, out) == BRIDGE_LOG_ESCAPE_BYTES);
    CHECK(bridge_log_safe_field(out, BRIDGE_LOG_ESCAPE_BYTES));
    return 0;
}
