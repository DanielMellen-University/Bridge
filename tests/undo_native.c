#include "undo_native.h"

#define ROOT BRIDGE_UNDO_PREFIX "20261223T123456.123456789Z-0123456789abcdef"

int main(void) {
    if (bridge_undo_path_kind(BRIDGE_UNDO_LATEST) != BRIDGE_UNDO_POINTER ||
        bridge_undo_path_kind(ROOT ".manifest") != BRIDGE_UNDO_MANIFEST ||
        bridge_undo_path_kind(ROOT ".before-record") != BRIDGE_UNDO_BASELINE_BEFORE ||
        bridge_undo_path_kind(ROOT ".after-record") != BRIDGE_UNDO_BASELINE_AFTER ||
        bridge_undo_path_kind(ROOT "-000001.payload") != BRIDGE_UNDO_PREIMAGE) return 1;
    if (bridge_undo_path_kind("../" ROOT ".manifest") ||
        bridge_undo_path_kind(ROOT "-000001.payload:alias") ||
        bridge_undo_path_kind(ROOT "-00000x.payload") ||
        bridge_undo_path_kind(ROOT "-0000001.payload") ||
        bridge_undo_path_kind(ROOT "/.manifest")) return 2;
    return 0;
}
