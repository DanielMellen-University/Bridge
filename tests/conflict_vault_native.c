#include "conflict_vault.h"
#include "atomic_write.h"

int main(int argc, char **argv) {
    if (argc != 3) return 1;
    if (bridge_conflict_private(argv[1], 0) != 0 || bridge_conflict_private(argv[1], 1) != 1 ||
        bridge_conflict_private(argv[1], 0) != 1) return 2;
    if (bridge_conflict_private(argv[2], 0) != 0) return 3;
    if (bridge_conflict_private(argv[2], 1) != 1) return 4;
    return 0;
}
