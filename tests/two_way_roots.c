#include "two_way_native.h"
#include "atomic_write.h"
#include <string.h>
#include <stdlib.h>

static int found(const char *name, void *context) {
    if (strcmp(name, "input.txt") != 0) return -1;
    ++*(int *)context;
    return 0;
}

static int reject_recovery(void *context) {
    ++*(int *)context;
    return 0;
}

#if !defined(_WIN32)
static int reject_after_staging(void *context) {
    return ++*(int *)context == 1;
}
#endif

int main(int argc, char **argv) {
    struct bridge_root_pair pair, reverse;
    if (argc != 4 && argc != 5) return 1;
    if (bridge_tw_pair(argv[1], argv[2], &pair) ||
        bridge_tw_pair(argv[2], argv[1], &reverse)) return 2;
    if (strcmp(pair.left, reverse.right) || strcmp(pair.right, reverse.left) ||
        strcmp(pair.left, pair.right) == 0) return 3;
    if (!bridge_tw_pair(argv[1], argv[3], &reverse) ||
        !bridge_tw_pair(argv[3], argv[1], &reverse) ||
        !bridge_tw_pair(argv[1], argv[1], &reverse)) return 4;
    if (argc == 5 &&
        (!bridge_tw_pair(argv[1], argv[4], &reverse) ||
         !bridge_tw_pair(argv[4], argv[1], &reverse))) return 15;
    char *bytes = NULL;
    size_t n = 0;
    if (bridge_tw_read(argv[1], "nested/input.txt", 0, &bytes, &n) ||
        n != 7 || memcmp(bytes, "fixture", n)) {
        free(bytes);
        return 5;
    }
    free(bytes);
    if (!bridge_tw_read(argv[1], "../right/file", 0, &bytes, &n) ||
        !bridge_tw_read(argv[1], "nested", 0, &bytes, &n) ||
        !bridge_tw_read(argv[1], "missing", 0, &bytes, &n)) return 6;
    int count = 0;
    if (bridge_tw_list(argv[1], "nested", found, &count) || count != 1 ||
        !bridge_tw_list(argv[1], "../right", found, &count) ||
        !bridge_tw_list(argv[1], "nested/input.txt", found, &count)) return 7;
    struct bridge_write_options opts = {-1, 0, NULL, NULL, NULL, 0, "not old", 7};
    if (bridge_atomic_write(argv[1], "nested/input.txt", "updated", 7, &opts) != BRIDGE_WRITE_CHANGED)
        return 8;
    opts.expected = "fixture";
    if (bridge_atomic_write(argv[1], "nested/input.txt", "updated", 7, &opts) != BRIDGE_WRITE_OK)
        return 9;
    if (bridge_tw_read(argv[1], "nested/input.txt", 0, &bytes, &n) ||
        n != 7 || memcmp(bytes, "updated", n)) {
        free(bytes);
        return 10;
    }
    free(bytes);
    int guard_calls = 0;
    if (bridge_tw_remove_checked(argv[1], "nested/input.txt", "updated", 7, reject_recovery, &guard_calls) != BRIDGE_WRITE_ARCHIVE ||
        guard_calls != 1 || bridge_atomic_kind(argv[1], "nested/input.txt") != 1) return 16;
#if !defined(_WIN32)
    guard_calls = 0;
    if (bridge_tw_remove_checked(argv[1], "nested/input.txt", "updated", 7, reject_after_staging, &guard_calls) != BRIDGE_WRITE_ARCHIVE ||
        guard_calls != 2 || bridge_tw_read(argv[1], "nested/input.txt", 0, &bytes, &n) != 0) return 17;
    int restored = n == 7 && !memcmp(bytes, "updated", n);
    free(bytes);
    if (!restored) return 18;
#endif
    if (bridge_tw_remove(argv[1], "nested/input.txt", "wrong!!", 7) != BRIDGE_WRITE_CHANGED ||
        bridge_atomic_kind(argv[1], "nested/input.txt") != 1) return 11;
    if (bridge_tw_remove(argv[1], "nested", NULL, 0) == BRIDGE_WRITE_OK ||
        bridge_atomic_kind(argv[1], "nested/input.txt") != 1) return 12;
    if (bridge_tw_remove(argv[1], "nested/input.txt", "updated", 7) != BRIDGE_WRITE_OK ||
        bridge_atomic_kind(argv[1], "nested/input.txt") != 0) return 13;
    if (bridge_tw_remove(argv[1], "nested", NULL, 0) != BRIDGE_WRITE_OK ||
        bridge_atomic_kind(argv[1], "nested") != 0) return 14;
    return 0;
}
