#include "trash_native.h"

#define A BRIDGE_TRASH_PATH_PREFIX "20261223T123456.123456789Z-0123456789abcdef"
#define B BRIDGE_TRASH_PATH_PREFIX "20261223T123456.123456789Z-0123456789abcdee"

int main(void) {
    if (bridge_trash_path_kind(A ".path") != BRIDGE_TRASH_RECEIPT ||
        bridge_trash_path_kind(A ".payload") != BRIDGE_TRASH_PAYLOAD ||
        !bridge_trash_same_attempt(A ".path", A ".payload")) return 1;
    if (bridge_trash_same_attempt(A ".path", B ".payload") ||
        bridge_trash_same_attempt(A ".payload", A ".path")) return 2;
    if (bridge_trash_path_kind("../" A ".payload") ||
        bridge_trash_path_kind(A ".copy") ||
        bridge_trash_path_kind(A ".payload/child") ||
        bridge_trash_path_kind(A ".payload:other") ||
        bridge_trash_path_kind(BRIDGE_TRASH_PATH_PREFIX "20261323T123456.123456789Z-0123456789abcdef.payload")) return 3;
    return 0;
}
