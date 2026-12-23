#include "trash_native.h"
#include "log_name.h"
#include <string.h>

#define STEM (BRIDGE_LOG_NAME_LENGTH - (sizeof ".entry" - 1))

int bridge_trash_path_kind(const char *relative) {
    const size_t prefix = sizeof BRIDGE_TRASH_PATH_PREFIX - 1;
    if (strncmp(relative, BRIDGE_TRASH_PATH_PREFIX, prefix) != 0) return BRIDGE_TRASH_INVALID;
    const char *name = relative + prefix;
    const size_t length = strlen(name);
    int kind = BRIDGE_TRASH_INVALID;
    if (length == STEM + sizeof ".path" - 1 && !strcmp(name + STEM, ".path"))
        kind = BRIDGE_TRASH_RECEIPT;
    else if (length == STEM + sizeof ".payload" - 1 && !strcmp(name + STEM, ".payload"))
        kind = BRIDGE_TRASH_PAYLOAD;
    if (!kind) return kind;
    char stamp[BRIDGE_LOG_NAME_CAP];
    memcpy(stamp, name, STEM);
    memcpy(stamp + STEM, ".entry", sizeof ".entry");
    return bridge_log_name_ok(stamp) ? kind : BRIDGE_TRASH_INVALID;
}

int bridge_trash_same_attempt(const char *receipt, const char *payload) {
    const size_t prefix = sizeof BRIDGE_TRASH_PATH_PREFIX - 1;
    return bridge_trash_path_kind(receipt) == BRIDGE_TRASH_RECEIPT &&
           bridge_trash_path_kind(payload) == BRIDGE_TRASH_PAYLOAD &&
           !memcmp(receipt + prefix, payload + prefix, STEM);
}
