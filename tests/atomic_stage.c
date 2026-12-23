#define _POSIX_C_SOURCE 200809L
#include "atomic_stage.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "atomic stage: %s\n", #test); return 1; } } while (0)

int main(void) {
    char test[] = "./bridge-atomic-stage-XXXXXX";
    char collision[BRIDGE_STAGE_CAP];
    struct bridge_stage stage;
    struct stat st;
    int root, file;
    CHECK(mkdtemp(test));
    root = open(test, O_RDONLY | O_DIRECTORY);
    CHECK(root >= 0);
    bridge_stage_name(collision, 1);
    CHECK(symlinkat("no-such-target", root, collision) == 0);
    CHECK(bridge_stage_open(root, 1, &stage) == 0);
    CHECK(fstat(stage.fd, &st) == 0 && S_ISDIR(st.st_mode) && !(st.st_mode & 0077));
    file = openat(stage.fd, "payload", O_CREAT | O_EXCL | O_WRONLY, 0600);
    CHECK(file >= 0);
    CHECK(write(file, "synthetic", 9) == 9 && close(file) == 0);
    bridge_stage_close(root, &stage);
    CHECK(fstatat(root, stage.name, &st, AT_SYMLINK_NOFOLLOW) != 0);
    CHECK(fstatat(root, collision, &st, AT_SYMLINK_NOFOLLOW) == 0 && S_ISLNK(st.st_mode));
    CHECK(unlinkat(root, collision, 0) == 0);
    CHECK(close(root) == 0 && rmdir(test) == 0);
    return 0;
}
