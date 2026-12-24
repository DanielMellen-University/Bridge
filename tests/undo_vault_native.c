#include "undo_native.h"
#include "atomic_write.h"
#include "two_way_native.h"
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    if (argc != 2) return 1;
    if (bridge_undo_private(argv[1], 0) != 0 || bridge_undo_private(argv[1], 1) != 1 ||
        bridge_undo_private(argv[1], 0) != 1) return 2;
    const char *artifact = BRIDGE_UNDO_PREFIX "20261223T123456.123456789Z-0123456789abcdef-000001.payload";
    struct bridge_write_options options = {
#if defined(_WIN32)
        -1,
#else
        0600,
#endif
        1, NULL, NULL, NULL, BRIDGE_UNDO_PRIVATE_WRITE, NULL, 0
    };
    if (bridge_atomic_write(argv[1], "unreserved", "bad", 3, &options) == BRIDGE_WRITE_OK ||
        bridge_atomic_write(argv[1], artifact, "before", 6, &options) != BRIDGE_WRITE_OK ||
        bridge_atomic_write(argv[1], artifact, "edited", 6, &options) == BRIDGE_WRITE_OK ||
        bridge_atomic_write(argv[1], BRIDGE_UNDO_LATEST, "pending", 7, &options) != BRIDGE_WRITE_OK) return 3;
    options.fresh = 0;
    options.expected = "before";
    options.expected_length = 6;
    if (bridge_atomic_write(argv[1], artifact, "edited", 6, &options) == BRIDGE_WRITE_OK) return 4;
    options.expected = "pending";
    options.expected_length = 7;
    if (bridge_atomic_write(argv[1], BRIDGE_UNDO_LATEST, "ready", 5, &options) != BRIDGE_WRITE_OK) return 5;
    char *stored;
    size_t n;
    if (bridge_tw_read(argv[1], artifact, 1, &stored, &n) != 0) return 6;
    const int exact = n == 6 && !memcmp(stored, "before", 6);
    free(stored);
    if (!exact) return 7;
    char earlier[BRIDGE_UNDO_ID_CAP], after[BRIDGE_UNDO_ID_CAP];
    if (bridge_undo_identity(argv[1], BRIDGE_UNDO_LATEST, 0, earlier) ||
        bridge_undo_identity(argv[1], BRIDGE_UNDO_DIR, 1, after) ||
        bridge_undo_identity(argv[1], BRIDGE_UNDO_DIR, 0, after) == 0) return 8;
    options.expected = "ready";
    options.expected_length = 5;
    if (bridge_atomic_write(argv[1], BRIDGE_UNDO_LATEST, "ready", 5, &options) != BRIDGE_WRITE_OK ||
        bridge_undo_identity(argv[1], BRIDGE_UNDO_LATEST, 0, after) ||
        !strcmp(earlier, after)) return 9;
    return 0;
}
