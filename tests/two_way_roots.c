#include "two_way_native.h"
#include <string.h>

int main(int argc, char **argv) {
    struct bridge_root_pair pair, reverse;
    if (argc != 4) return 1;
    if (bridge_tw_pair(argv[1], argv[2], &pair) ||
        bridge_tw_pair(argv[2], argv[1], &reverse)) return 2;
    if (strcmp(pair.left, reverse.right) || strcmp(pair.right, reverse.left) ||
        strcmp(pair.left, pair.right) == 0) return 3;
    if (!bridge_tw_pair(argv[1], argv[3], &reverse) ||
        !bridge_tw_pair(argv[3], argv[1], &reverse) ||
        !bridge_tw_pair(argv[1], argv[1], &reverse)) return 4;
    return 0;
}
