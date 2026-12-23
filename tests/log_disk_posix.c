#define _POSIX_C_SOURCE 200809L
#include "log_local.h"
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "log disk: %s\n", #test); return 1; } } while (0)
int main(int argc, char **argv) {
    char log[2048];
    struct stat mode;
    CHECK(argc == 2 && snprintf(log, sizeof log, "%s/.bridge/log", argv[1]) > 0);
    CHECK(bridge_log_private(argv[1], 0) == 0);
    CHECK(bridge_log_private(argv[1], 1) == 1);
    CHECK(lstat(log, &mode) == 0 && S_ISDIR(mode.st_mode) && !(mode.st_mode & 077));
    CHECK(chmod(log, 0755) == 0 && bridge_log_private(argv[1], 0) == -1);
    CHECK(chmod(log, 0700) == 0 && rmdir(log) == 0);
    CHECK(symlink("..", log) == 0 && bridge_log_private(argv[1], 0) == -1);
    CHECK(bridge_log_private(argv[1], 1) == -1);
    CHECK(lstat(log, &mode) == 0 && S_ISLNK(mode.st_mode));
    return 0;
}
