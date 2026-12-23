#define _POSIX_C_SOURCE 200809L
#include "log_local.h"
#include "atomic_write.h"
#include <stdio.h>
#include <fcntl.h>
#include <string.h>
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
    const char valid[] = "20261223T125409.001000000Z-0000000000000001.entry";
    char entry[2300], data[8];
    size_t size = 0;
    struct bridge_log_selection view = {0};
    view.limit = 2;
    snprintf(entry, sizeof entry, "%s/%s", log, valid);
    int fd = open(entry, O_CREAT | O_EXCL | O_WRONLY, 0600);
    CHECK(fd >= 0 && write(fd, "private", 7) == 7 && close(fd) == 0);
    CHECK(bridge_log_find(argv[1], &view) == 0 && view.count == 1 && strcmp(view.names[0], valid) == 0);
    CHECK(bridge_log_read(argv[1], valid, data, sizeof data, &size) == 0 &&
          size == 7 && memcmp(data, "private", 7) == 0);
    CHECK(bridge_log_read(argv[1], valid, data, 6, &size) == -1);
    char alias[2300];
    snprintf(alias, sizeof alias, "%s/foreign-link", argv[1]);
    CHECK(link(entry, alias) == 0);
    CHECK(bridge_log_read(argv[1], valid, data, sizeof data, &size) == -1);
    CHECK(unlink(alias) == 0);
    CHECK(bridge_log_read(argv[1], valid, data, sizeof data, &size) == 0);
    CHECK(chmod(entry, 0644) == 0 && bridge_log_read(argv[1], valid, data, sizeof data, &size) == -1);
    CHECK(unlink(entry) == 0 && symlink("../last-sync.txt", entry) == 0);
    CHECK(bridge_log_read(argv[1], valid, data, sizeof data, &size) == -1);
    CHECK(unlink(entry) == 0);
    const char record[] = "bridge-sync-log 1\ntime 2026-12-23T12:54:09Z\nsource a\ndestination b\nmode content\noutcome complete\nend 0\n";
    char saved[sizeof record];
    CHECK(bridge_log_append(argv[1], valid, record, sizeof record - 1) == BRIDGE_WRITE_OK);
    CHECK(bridge_log_append(argv[1], valid, record, sizeof record - 1) != BRIDGE_WRITE_OK);
    CHECK(bridge_log_read(argv[1], valid, saved, sizeof saved, &size) == 0 &&
          size == sizeof record - 1 && memcmp(saved, record, size) == 0);
    CHECK(unlink(entry) == 0);
    CHECK(chmod(log, 0755) == 0 && bridge_log_private(argv[1], 0) == -1);
    CHECK(chmod(log, 0700) == 0 && rmdir(log) == 0);
    CHECK(symlink("..", log) == 0 && bridge_log_private(argv[1], 0) == -1);
    CHECK(bridge_log_private(argv[1], 1) == -1);
    CHECK(lstat(log, &mode) == 0 && S_ISLNK(mode.st_mode));
    return 0;
}
