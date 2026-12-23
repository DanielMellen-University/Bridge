#include "atomic_write.h"
#include <stdio.h>
#include <string.h>

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "atomic file: %s\n", #test); return 1; } } while (0)

static int has_bytes(const char *path, const char *bytes, size_t size) {
    char buffer[32];
    FILE *file = fopen(path, "rb");
    size_t n;
    if (!file) return 0;
    n = fread(buffer, 1, sizeof buffer, file);
    fclose(file);
    return n == size && memcmp(buffer, bytes, size) == 0;
}

int main(int argc, char **argv) {
    const struct bridge_write_options fresh = {-1, 1, NULL, NULL};
    const struct bridge_write_options update = {-1, 0, NULL, NULL};
    const char binary[] = {0, '\r', '\n', (char)0xff, 'a'};
    char path[2048];
    CHECK(argc == 2 && strlen(argv[1]) < sizeof path - 30);
    CHECK(bridge_atomic_mkdir(argv[1], "child") == 0);
    CHECK(bridge_atomic_write(argv[1], "child/f.txt", "old bytes", 9, &fresh) == 0);
    snprintf(path, sizeof path, "%s/child/f.txt", argv[1]);
    CHECK(has_bytes(path, "old bytes", 9));
    CHECK(bridge_atomic_write(argv[1], "child/f.txt", "no", 2, &fresh) != 0);
    CHECK(has_bytes(path, "old bytes", 9));
    CHECK(bridge_atomic_write(argv[1], "child/f.txt", binary, sizeof binary, &update) == 0);
    CHECK(has_bytes(path, binary, sizeof binary));
    CHECK(bridge_atomic_write(argv[1], "child/f.txt", "", 0, &update) == 0);
    CHECK(has_bytes(path, "", 0));
    CHECK(bridge_atomic_write(argv[1], "../outside", "no", 2, &fresh) != 0);
    CHECK(bridge_atomic_write(argv[1], "child/nonexistent", "no", 2, &update) != 0);
    return 0;
}
