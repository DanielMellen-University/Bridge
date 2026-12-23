#include "trash_native.h"
#include "atomic_write.h"
#include "two_way_native.h"
#include <stdlib.h>
#include <string.h>

#define A BRIDGE_TRASH_PATH_PREFIX "20261223T123456.123456789Z-0123456789abcdef"
#define PAYLOAD A ".payload"
#define RECEIPT A ".path"

int main(int argc, char **argv) {
    if (argc != 2) return 1;
    if (bridge_trash_private(argv[1], 0) != 0 || bridge_trash_private(argv[1], 1) != 1 ||
        bridge_trash_private(argv[1], 0) != 1) return 2;
    const struct bridge_write_options options = {
#if defined(_WIN32)
        -1,
#else
        0600,
#endif
        1, NULL, NULL, NULL, BRIDGE_TRASH_PRIVATE_WRITE, NULL, 0
    };
    if (bridge_atomic_write(argv[1], "ordinary", "wrong path", 10, &options) == BRIDGE_WRITE_OK) return 3;
    if (bridge_atomic_write(argv[1], PAYLOAD, "recovered", 9, &options) != BRIDGE_WRITE_OK) return 4;
    if (bridge_atomic_write(argv[1], RECEIPT, "path original", 13, &options) != BRIDGE_WRITE_OK) return 5;
    if (bridge_atomic_write(argv[1], PAYLOAD, "replacement", 11, &options) == BRIDGE_WRITE_OK) return 6;
    char *bytes;
    size_t n;
    if (bridge_tw_read(argv[1], PAYLOAD, 1, &bytes, &n) != 0) return 7;
    int correct = n == 9 && !memcmp(bytes, "recovered", n);
    free(bytes);
    if (!correct) return 8;
    return 0;
}
