#if defined(__linux__)
#define _GNU_SOURCE
#elif defined(__APPLE__)
#define _DARWIN_C_SOURCE
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include "atomic_write.h"
#include "atomic_stage.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/syscall.h>
#include <sys/xattr.h>
#endif

static const int dir_flags = O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;

static int descend(int fd, char *parts) {
    char *save = NULL;
    for (char *part = strtok_r(parts, "/", &save); part; part = strtok_r(NULL, "/", &save)) {
        int child = openat(fd, part, dir_flags);
        close(fd);
        if (child < 0) return -1;
        fd = child;
    }
    return fd;
}

static int open_root(const char *root) {
    char *copy = strdup(root);
    int start, result;
    if (!copy) return -1;
    start = open(root[0] == '/' ? "/" : ".", dir_flags);
    result = start < 0 ? -1 : descend(start, copy);
    free(copy);
    return result;
}

static int target_parent(const char *root, char *relative, const char **leaf) {
    char *slash = strrchr(relative, '/');
    int root_fd = open_root(root);
    if (root_fd < 0) return -1;
    if (!slash) {
        *leaf = relative;
        return root_fd;
    }
    *slash = '\0';
    *leaf = slash + 1;
    return descend(root_fd, relative);
}

int bridge_atomic_kind(const char *root, const char *relative) {
    const char *leaf = NULL;
    struct stat st;
    char *copy;
    int parent, result = -1;
    if (!root[0] || !bridge_atomic_relative(relative, 0)) return -1;
    copy = strdup(relative);
    if (!copy) return -1;
    parent = target_parent(root, copy, &leaf);
    if (parent >= 0) {
        if (fstatat(parent, leaf, &st, AT_SYMLINK_NOFOLLOW) == 0) {
            if (S_ISREG(st.st_mode)) result = 1;
            else if (S_ISDIR(st.st_mode)) result = 2;
        } else if (errno == ENOENT) result = 0;
        close(parent);
    }
    free(copy);
    return result;
}

int bridge_atomic_mkdir(const char *root, const char *relative) {
    const char *leaf = NULL;
    char *copy;
    int parent, result = -1;
    if (!root[0] || !bridge_atomic_relative(relative, 0)) return -1;
    copy = strdup(relative);
    if (!copy) return -1;
    parent = target_parent(root, copy, &leaf);
    if (parent >= 0) {
        result = mkdirat(parent, leaf, 0777);
        close(parent);
    }
    free(copy);
    return result;
}

static int plain_file(const struct stat *st) {
    return S_ISREG(st->st_mode) && st->st_nlink == 1 && (st->st_mode & 07000) == 0;
}

static int same_file(const struct stat *prior, const struct stat *current) {
    return plain_file(current) && prior->st_dev == current->st_dev && prior->st_ino == current->st_ino &&
           prior->st_mode == current->st_mode && prior->st_size == current->st_size &&
           prior->st_uid == current->st_uid && prior->st_gid == current->st_gid &&
           prior->st_ctime == current->st_ctime && prior->st_mtime == current->st_mtime;
}

static int protected_acl(int fd) {
#if defined(__linux__)
    /* Replacing an inode cannot silently turn an extended ACL into rwx. */
    if (fgetxattr(fd, "system.posix_acl_access", NULL, 0) >= 0) return 1;
    return errno != ENODATA && errno != ENOTSUP;
#else
    (void)fd;
    return 0;
#endif
}

static int check_update(int parent, const char *leaf, struct stat *prior) {
    struct stat found;
    int fd;
    if (fstatat(parent, leaf, prior, AT_SYMLINK_NOFOLLOW) != 0 || !plain_file(prior) ||
        prior->st_uid != geteuid()) return -1;
    /* Test the same existing write authority as ordinary writes, without truncating. */
    fd = openat(parent, leaf, O_WRONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    int okay = fstat(fd, &found) == 0 && same_file(prior, &found) && !protected_acl(fd);
    close(fd);
    return okay ? 0 : -1;
}

static void checkpoint(const struct bridge_write_options *opts, const char *phase) {
    if (opts->checkpoint) opts->checkpoint(phase, opts->cookie);
}

static uint64_t nonce(void) {
    static uint64_t counter;
    struct timespec now = {0, 0};
    (void)clock_gettime(CLOCK_REALTIME, &now);
    return ((uint64_t)now.tv_sec << 32) ^ (uint64_t)now.tv_nsec ^
           ((uint64_t)(unsigned)getpid() << 16) ^ ++counter;
}

static int publish(int stage, int parent, const char *leaf, int fresh) {
    if (!fresh) return renameat(stage, "payload", parent, leaf);
#if defined(__linux__) && defined(SYS_renameat2)
    return (int)syscall(SYS_renameat2, stage, "payload", parent, leaf, 1u /* Linux RENAME_NOREPLACE ABI */);
#elif defined(__APPLE__) && defined(RENAME_EXCL)
    return renameatx_np(stage, "payload", parent, leaf, RENAME_EXCL);
#else
    /* An exclusive hard-link then unlink leaves a multiply-linked target if
     * terminated in between. Do not implement that fallback. */
    return -1;
#endif
}

int bridge_atomic_write(const char *root, const char *relative, const char *bytes,
                        size_t length, const struct bridge_write_options *opts) {
    char *copy;
    const char *leaf = NULL;
    unsigned long long verified;
    int parent, file = -1, result = -1;
    struct bridge_stage stage;
    struct stat prior, current;
    mode_t wanted = 0;
    size_t at = 0;
    if (!root[0] || !bridge_atomic_relative(relative, 0) || opts->mode < -1 || opts->mode > 0777) return -1;
    copy = strdup(relative);
    if (!copy) return -1;
    parent = target_parent(root, copy, &leaf);
    if (parent < 0) goto free_copy;
    if (!opts->fresh && check_update(parent, leaf, &prior) != 0) goto close_parent;
    if (opts->fresh &&
        (fstatat(parent, leaf, &current, AT_SYMLINK_NOFOLLOW) == 0 || errno != ENOENT)) goto close_parent;
    if (bridge_stage_open(parent, nonce(), &stage) != 0) goto close_parent;
    checkpoint(opts, "staged");
    file = openat(stage.fd, "payload", O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
                  opts->fresh && opts->mode < 0 ? 0666 : 0600);
    if (file < 0) goto clear_stage;
    while (at < length) {
        const size_t n = length - at > 65536 ? 65536 : length - at;
        const ssize_t wrote = write(file, bytes + at, n);
        if (wrote < 0 && errno == EINTR) continue;
        if (wrote <= 0) goto clear_stage;
        at += (size_t)wrote;
        checkpoint(opts, "writing");
    }
    if (fstat(file, &current) != 0 || !plain_file(&current) || current.st_size < 0) goto clear_stage;
    verified = (unsigned long long)current.st_size;
    if (verified != length || (!opts->fresh &&
                (prior.st_uid != current.st_uid || prior.st_gid != current.st_gid))) goto clear_stage;
    if (!opts->fresh || opts->mode >= 0) {
        wanted = opts->mode < 0 ? prior.st_mode & 0777 : (mode_t)opts->mode;
        if (fchmod(file, wanted) != 0 || fstat(file, &current) != 0 ||
            !plain_file(&current) || (current.st_mode & 0777) != wanted) goto clear_stage;
    }
    if (protected_acl(file) || fsync(file) != 0) goto clear_stage;
    if (close(file) != 0) {
        file = -1;
        goto clear_stage;
    }
    file = -1;
    checkpoint(opts, "before-rename");
    if (!opts->fresh &&
        (fstatat(parent, leaf, &current, AT_SYMLINK_NOFOLLOW) != 0 ||
         !same_file(&prior, &current))) goto clear_stage;
    if (publish(stage.fd, parent, leaf, opts->fresh) != 0) goto clear_stage;
    checkpoint(opts, "after-rename");
    result = fsync(parent);
clear_stage:
    if (file >= 0) (void)close(file);
    bridge_stage_close(parent, &stage);
close_parent:
    (void)close(parent);
free_copy:
    free(copy);
    return result;
}
