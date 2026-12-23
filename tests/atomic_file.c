#include "atomic_write.h"
#include <stdio.h>
#include <string.h>
#if !defined(_WIN32)
#include <sys/stat.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/xattr.h>
#endif
#endif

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
    const struct bridge_write_options fresh = {-1, 1, NULL, NULL, NULL, 0, NULL, 0};
    const struct bridge_write_options update = {-1, 0, NULL, NULL, NULL, 0, NULL, 0};
    const char binary[] = {0, '\r', '\n', (char)0xff, 'a'};
    char path[2048];
    CHECK(argc == 2 && strlen(argv[1]) < sizeof path - 30);
    CHECK(bridge_atomic_kind(argv[1], "child") == 0);
    CHECK(bridge_atomic_mkdir(argv[1], "child") == 0);
    CHECK(bridge_atomic_kind(argv[1], "child") == 2);
    CHECK(bridge_atomic_write(argv[1], "child/f.txt", "old bytes", 9, &fresh) == 0);
    snprintf(path, sizeof path, "%s/child/f.txt", argv[1]);
    CHECK(has_bytes(path, "old bytes", 9));
    CHECK(bridge_atomic_kind(argv[1], "child/f.txt") == 1);
    CHECK(bridge_atomic_write(argv[1], "child/f.txt", "no", 2, &fresh) != 0);
    CHECK(has_bytes(path, "old bytes", 9));
    CHECK(bridge_atomic_write(argv[1], "child/f.txt", binary, sizeof binary, &update) == 0);
    CHECK(has_bytes(path, binary, sizeof binary));
    CHECK(bridge_atomic_write(argv[1], "child/f.txt", "", 0, &update) == 0);
    CHECK(has_bytes(path, "", 0));
    CHECK(bridge_atomic_write(argv[1], "../outside", "no", 2, &fresh) != 0);
    CHECK(bridge_atomic_write(argv[1], "child/nonexistent", "no", 2, &update) != 0);

#if !defined(_WIN32)
    struct stat st;
    char alias[2048], linked_dir[2048];
    const struct bridge_write_options mode = {0640, 0, NULL, NULL, NULL, 0, NULL, 0};
    CHECK(bridge_atomic_write(argv[1], "child/f.txt", "new mode", 8, &mode) == 0);
    CHECK(stat(path, &st) == 0 && (st.st_mode & 0777) == 0640);
    snprintf(alias, sizeof alias, "%s/child/alias", argv[1]);
    CHECK(link(path, alias) == 0);
    CHECK(bridge_atomic_write(argv[1], "child/f.txt", "blocked", 7, &update) != 0);
    CHECK(has_bytes(alias, "new mode", 8));
    CHECK(unlink(alias) == 0 && symlink("f.txt", alias) == 0);
    CHECK(bridge_atomic_write(argv[1], "child/alias", "blocked", 7, &update) != 0);
    CHECK(has_bytes(path, "new mode", 8));
    snprintf(linked_dir, sizeof linked_dir, "%s/path-link", argv[1]);
    CHECK(symlink("child", linked_dir) == 0);
    CHECK(bridge_atomic_kind(argv[1], "path-link") == -1);
    CHECK(bridge_atomic_kind(argv[1], "path-link/f.txt") == -1);
    CHECK(bridge_atomic_mkdir(argv[1], "path-link/unwanted") != 0);
    CHECK(bridge_atomic_write(argv[1], "path-link/f.txt", "blocked", 7, &update) != 0);
    CHECK(has_bytes(path, "new mode", 8));
#if defined(__linux__)
    const char attribute[] = "old metadata";
    char stored[sizeof attribute];
    CHECK(setxattr(path, "user.bridge_review", attribute, sizeof attribute, 0) == 0);
    CHECK(bridge_atomic_write(argv[1], "child/f.txt", "revised", 7, &update) == 0);
    CHECK(has_bytes(path, "revised", 7));
    CHECK(getxattr(path, "user.bridge_review", stored, sizeof stored) == sizeof attribute);
    CHECK(memcmp(stored, attribute, sizeof attribute) == 0);
#endif
#endif
    return 0;
}
