#include "undo_native.h"
#include "log_name.h"
#include <string.h>

#define STEM (BRIDGE_LOG_NAME_LENGTH - (sizeof ".entry" - 1))

int bridge_undo_path_kind(const char *path) {
    const size_t prefix = sizeof BRIDGE_UNDO_PREFIX - 1;
    if (!strcmp(path, BRIDGE_UNDO_LATEST)) return BRIDGE_UNDO_POINTER;
    if (!strcmp(path, BRIDGE_UNDO_PREFIX "initial.claim")) return BRIDGE_UNDO_CLAIM;
    if (strncmp(path, BRIDGE_UNDO_PREFIX, prefix)) return BRIDGE_UNDO_INVALID;
    const char *name = path + prefix;
    if (strlen(name) <= STEM) return BRIDGE_UNDO_INVALID;
    char stamp[BRIDGE_LOG_NAME_CAP];
    memcpy(stamp, name, STEM);
    memcpy(stamp + STEM, ".entry", sizeof ".entry");
    if (!bridge_log_name_ok(stamp)) return BRIDGE_UNDO_INVALID;
    const char *suffix = name + STEM;
    if (!strcmp(suffix, ".claim-ready") || !strcmp(suffix, ".claim-inactive") ||
        !strcmp(suffix, ".claim-used")) return BRIDGE_UNDO_CLAIM;
    if (!strcmp(suffix, ".manifest")) return BRIDGE_UNDO_MANIFEST;
    if (!strcmp(suffix, ".before-record")) return BRIDGE_UNDO_BASELINE_BEFORE;
    if (!strcmp(suffix, ".after-record")) return BRIDGE_UNDO_BASELINE_AFTER;
    if (strlen(suffix) != (sizeof "-000000.payload" - 1) || suffix[0] != '-' ||
        strcmp(suffix + 7, ".payload")) return BRIDGE_UNDO_INVALID;
    for (size_t i = 1; i < 7; ++i)
        if (suffix[i] < '0' || suffix[i] > '9') return BRIDGE_UNDO_INVALID;
    return BRIDGE_UNDO_PREIMAGE;
}
