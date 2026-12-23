#include "trash_native.h"

int main(int argc, char **argv) {
    if (argc != 2) return 1;
    if (bridge_trash_private(argv[1], 0) != 0 || bridge_trash_private(argv[1], 1) != 1 ||
        bridge_trash_private(argv[1], 0) != 1) return 2;
    return 0;
}
