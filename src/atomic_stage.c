#define _POSIX_C_SOURCE 200809L
#include "atomic_stage.h"
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

static int same_directory(const struct stat *left, const struct stat *right) {
    return S_ISDIR(left->st_mode) && S_ISDIR(right->st_mode) &&
           left->st_dev == right->st_dev && left->st_ino == right->st_ino;
}

int bridge_stage_open(int parent, uint64_t seed, struct bridge_stage *stage) {
    unsigned i;
    stage->fd = -1;
    for (i = 0; i < 64; ++i) {
        struct stat entry, opened;
        bridge_stage_name(stage->name, seed + i);
        if (mkdirat(parent, stage->name, 0700) != 0) {
            if (errno == EEXIST) continue;
            return -1;
        }
        if (fstatat(parent, stage->name, &entry, AT_SYMLINK_NOFOLLOW) != 0) return -1;
        stage->fd = openat(parent, stage->name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (stage->fd < 0) return -1;
        if (fstat(stage->fd, &opened) != 0 || !same_directory(&entry, &opened) ||
            opened.st_uid != geteuid() || (opened.st_mode & 0077) != 0) {
            close(stage->fd);
            stage->fd = -1;
            return -1;
        }
        return 0;
    }
    return -1;
}

void bridge_stage_close(int parent, struct bridge_stage *stage) {
    struct stat entry, opened;
    if (stage->fd < 0) return;
    (void)unlinkat(stage->fd, "payload", 0);
    if (fstat(stage->fd, &opened) == 0 &&
        fstatat(parent, stage->name, &entry, AT_SYMLINK_NOFOLLOW) == 0 &&
        same_directory(&entry, &opened))
        (void)unlinkat(parent, stage->name, AT_REMOVEDIR);
    (void)close(stage->fd);
    stage->fd = -1;
}
