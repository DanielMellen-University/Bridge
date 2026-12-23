#include "conflict_vault.h"
#include <stddef.h>
#include <string.h>

static int digest(const char *part) {
    for (size_t i = 0; i < 64; ++i)
        if (!strchr("0123456789abcdef", part[i])) return 0;
    return 1;
}

int bridge_conflict_name_ok(const char *name) {
    size_t n = strlen(name), at;
    if (n == 139 && !strncmp(name, "left-", 5)) at = 5;
    else if (n == 140 && !strncmp(name, "right-", 6)) at = 6;
    else return 0;
    return digest(name + at) && name[at + 64] == '-' &&
           digest(name + at + 65) && !strcmp(name + at + 129, ".copy");
}

int bridge_conflict_path_ok(const char *relative) {
    const size_t n = sizeof BRIDGE_CONFLICT_PATH_PREFIX - 1;
    return !strncmp(relative, BRIDGE_CONFLICT_PATH_PREFIX, n) && bridge_conflict_name_ok(relative + n);
}
