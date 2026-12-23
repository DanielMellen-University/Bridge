#include "atomic_path.h"
#include <string.h>

static int letter(int c) {
    return c >= 'a' && c <= 'z' ? c - ('a' - 'A') : c;
}

static int windows_reserved(const char *part, size_t length) {
    size_t base = 0;
    while (base < length && part[base] != '.') ++base;
    while (base && part[base - 1] == ' ') --base;
    if (base == 3) {
        const int a = letter(part[0]), b = letter(part[1]), c = letter(part[2]);
        return (a == 'C' && b == 'O' && c == 'N') || (a == 'A' && b == 'U' && c == 'X') ||
               (a == 'P' && b == 'R' && c == 'N') || (a == 'N' && b == 'U' && c == 'L');
    }
    if (base >= 4) {
        const int a = letter(part[0]), b = letter(part[1]), c = letter(part[2]);
        /* Reject the DOS device families, including superscript digits. */
        return ((a == 'C' && b == 'O' && c == 'M') ||
                (a == 'L' && b == 'P' && c == 'T')) &&
               ((base == 4 && part[3] >= '0' && part[3] <= '9') ||
                (base == 5 && (unsigned char)part[3] == 0xc2 &&
                 ((unsigned char)part[4] == 0xb9 || (unsigned char)part[4] == 0xb2 ||
                  (unsigned char)part[4] == 0xb3)));
    }
    return 0;
}

int bridge_atomic_relative(const char *path, int windows) {
    const char *part = path;
    for (;;) {
        const char *end = part;
        size_t length;
        while (*end && *end != '/') {
            if (windows && ((unsigned char)*end < 32 || strchr("\"<>|:*?\\", *end))) return 0;
            ++end;
        }
        length = (size_t)(end - part);
        if (!length || (length == 1 && part[0] == '.') ||
            (length == 2 && part[0] == '.' && part[1] == '.')) return 0;
        if (windows && (part[length - 1] == '.' || part[length - 1] == ' ' ||
                        windows_reserved(part, length))) return 0;
        if (!*end) return 1;
        part = end + 1;
    }
}

void bridge_stage_name(char name[BRIDGE_STAGE_CAP], uint64_t value) {
    static const char hex[] = "0123456789abcdef";
    size_t length = sizeof BRIDGE_STAGE_PREFIX - 1, i;
    memcpy(name, BRIDGE_STAGE_PREFIX, length);
    for (i = 0; i < 16; ++i)
        name[length + i] = hex[(value >> (60 - 4 * i)) & 15];
    name[length + 16] = '\0';
}
