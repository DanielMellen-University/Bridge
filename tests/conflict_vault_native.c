#include "conflict_vault.h"
#include "atomic_write.h"
#include "two_way_native.h"
#include <stdlib.h>
#include <string.h>

#define NAME "left-0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef-aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.copy"
#define ARN BRIDGE_CONFLICT_PATH_PREFIX NAME

int main(int argc, char **argv) {
    if (argc != 3) return 1;
    if (bridge_conflict_private(argv[1], 0) != 0 || bridge_conflict_private(argv[1], 1) != 1 ||
        bridge_conflict_private(argv[1], 0) != 1) return 2;
    if (bridge_conflict_private(argv[2], 0) != 0) return 3;
    if (bridge_conflict_private(argv[2], 1) != 1) return 4;
    const struct bridge_write_options private_copy = {
#if defined(_WIN32)
        -1,
#else
        0600,
#endif
        1, NULL, NULL, NULL, BRIDGE_CONFLICT_PRIVATE_WRITE, NULL, 0
    };
    if (bridge_atomic_write(argv[1], NAME, "unexpected", 10, &private_copy) == BRIDGE_WRITE_OK) return 5;
    if (bridge_atomic_write(argv[1], ARN, "original", 8, &private_copy) != BRIDGE_WRITE_OK) return 6;
    if (bridge_atomic_write(argv[1], ARN, "replace", 7, &private_copy) == BRIDGE_WRITE_OK) return 7;
    char *content;
    size_t n;
    if (bridge_tw_read(argv[1], ARN, 1, &content, &n) != 0) return 8;
    const int matches = n == 8 && !memcmp(content, "original", 8);
    free(content);
    if (!matches) return 9;
    return 0;
}
