#if defined(__linux__)
#define _GNU_SOURCE
#elif defined(__APPLE__)
#define _DARWIN_C_SOURCE
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include "atomic_write.h"
#include "atomic_stage.h"
#include "log_local.h"
#include "conflict_vault.h"
#include "trash_native.h"
#include "undo_native.h"
#include "two_way_native.h"
#include <inttypes.h>
#include <dirent.h>
#include <inttypes.h>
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
#elif defined(__APPLE__)
#include <sys/acl.h>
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

static int same_directory(const struct stat *a, const struct stat *b) {
    return a->st_dev == b->st_dev && a->st_ino == b->st_ino;
}

static int includes_directory(int fd, const struct stat *needle) {
    int current = dup(fd);
    for (unsigned depth = 0; depth < 1024 && current >= 0; ++depth) {
        struct stat here, above;
        if (fstat(current, &here) != 0) break;
        if (same_directory(&here, needle)) {
            close(current);
            return 1;
        }
        int parent = openat(current, "..", dir_flags);
        close(current);
        current = parent;
        if (current < 0 || fstat(current, &above) != 0) break;
        if (same_directory(&here, &above)) {
            close(current);
            return 0;
        }
    }
    if (current >= 0) close(current);
    return -1;
}

int bridge_tw_pair(const char *left, const char *right, struct bridge_root_pair *out) {
    int l = open_root(left), r = open_root(right), result = -1;
    struct stat a, b;
    if (l >= 0 && r >= 0 && fstat(l, &a) == 0 && fstat(r, &b) == 0 &&
        includes_directory(l, &b) == 0 && includes_directory(r, &a) == 0) {
        int ln = snprintf(out->left, sizeof out->left, "%" PRIxMAX ":%" PRIxMAX,
                          (uintmax_t)a.st_dev, (uintmax_t)a.st_ino);
        int rn = snprintf(out->right, sizeof out->right, "%" PRIxMAX ":%" PRIxMAX,
                          (uintmax_t)b.st_dev, (uintmax_t)b.st_ino);
        if (ln > 0 && (size_t)ln < sizeof out->left && rn > 0 && (size_t)rn < sizeof out->right)
            result = 0;
    }
    if (l >= 0) close(l);
    if (r >= 0) close(r);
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

static int same_times(const struct stat *first, const struct stat *second) {
#if defined(__APPLE__)
    return first->st_ctimespec.tv_sec == second->st_ctimespec.tv_sec &&
           first->st_ctimespec.tv_nsec == second->st_ctimespec.tv_nsec &&
           first->st_mtimespec.tv_sec == second->st_mtimespec.tv_sec &&
           first->st_mtimespec.tv_nsec == second->st_mtimespec.tv_nsec;
#else
    return first->st_ctim.tv_sec == second->st_ctim.tv_sec &&
           first->st_ctim.tv_nsec == second->st_ctim.tv_nsec &&
           first->st_mtim.tv_sec == second->st_mtim.tv_sec &&
           first->st_mtim.tv_nsec == second->st_mtim.tv_nsec;
#endif
}

static int same_file(const struct stat *prior, const struct stat *current) {
    return plain_file(current) && prior->st_dev == current->st_dev && prior->st_ino == current->st_ino &&
           prior->st_mode == current->st_mode && prior->st_size == current->st_size &&
           prior->st_uid == current->st_uid && prior->st_gid == current->st_gid &&
           same_times(prior, current);
}

int bridge_undo_identity(const char *root, const char *relative, int folder, char out[BRIDGE_UNDO_ID_CAP]) {
    const char *leaf = NULL;
    char *copy;
    int dir, fd = -1, result = -1;
    struct stat info, opened;
    if (!root[0] || !bridge_atomic_relative(relative, 0) || !(copy = strdup(relative))) return -1;
    dir = target_parent(root, copy, &leaf);
    if (dir < 0) goto done;
    fd = openat(dir, leaf, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | (folder ? O_DIRECTORY : O_NONBLOCK));
    if (fd < 0 || fstat(fd, &opened) != 0 ||
        fstatat(dir, leaf, &info, AT_SYMLINK_NOFOLLOW) != 0) goto done;
    if (folder ? (!S_ISDIR(opened.st_mode) || !S_ISDIR(info.st_mode) ||
                    opened.st_dev != info.st_dev || opened.st_ino != info.st_ino)
               : (!plain_file(&opened) || !same_file(&opened, &info))) goto done;
    int n = snprintf(out, BRIDGE_UNDO_ID_CAP, "%" PRIxMAX ":%" PRIxMAX,
                     (uintmax_t)info.st_dev, (uintmax_t)info.st_ino);
    if (!folder && n > 0 && n < BRIDGE_UNDO_ID_CAP) {
#if defined(__APPLE__)
        const struct timespec change = info.st_ctimespec;
#else
        const struct timespec change = info.st_ctim;
#endif
        const int suffix = snprintf(out + n, BRIDGE_UNDO_ID_CAP - (size_t)n, ":%" PRIxMAX ":%" PRIxMAX,
                                    (uintmax_t)change.tv_sec, (uintmax_t)change.tv_nsec);
        if (suffix <= 0 || suffix >= BRIDGE_UNDO_ID_CAP - n) goto done;
    }
    if (n > 0 && n < BRIDGE_UNDO_ID_CAP) result = 0;
done:
    if (fd >= 0) close(fd);
    if (dir >= 0) close(dir);
    free(copy);
    return result;
}

static int protected_acl(int fd) {
#if defined(__linux__)
    /* Replacing an inode cannot silently turn an extended ACL into rwx. */
    if (fgetxattr(fd, "system.posix_acl_access", NULL, 0) >= 0) return 1;
    return errno != ENODATA && errno != ENOTSUP;
#elif defined(__APPLE__)
    /* Darwin ACLs are distinct from its extended attribute list.
     * Even an allocated empty ACL may carry flags we do not preserve. */
    acl_t acl = acl_get_fd_np(fd, ACL_TYPE_EXTENDED);
    if (acl) {
        acl_free(acl);
        return 1;
    }
    return errno != ENOENT;
#else
    (void)fd;
    return 1;
#endif
}

int bridge_tw_list(const char *root, const char *relative, bridge_tw_name visit, void *context) {
    int fd = -1, result = -1;
    const char *leaf = NULL;
    char *copy = NULL;
    if (!root[0]) return -1;
    if (!relative[0]) fd = open_root(root);
    else if (bridge_atomic_relative(relative, 0) && (copy = strdup(relative))) {
        int parent = target_parent(root, copy, &leaf);
        if (parent >= 0) {
            fd = openat(parent, leaf, dir_flags);
            close(parent);
        }
    }
    free(copy);
    if (fd < 0) return -1;
    DIR *dir = fdopendir(fd);
    if (!dir) {
        close(fd);
        return -1;
    }
    for (size_t i = 0; i < 131072; ++i) {
        errno = 0;
        struct dirent *name = readdir(dir);
        if (!name) {
            if (!errno) result = 0;
            break;
        }
        if (!strcmp(name->d_name, ".") || !strcmp(name->d_name, "..")) continue;
        if (visit(name->d_name, context) != 0) break;
    }
    return closedir(dir) == 0 ? result : -1;
}

int bridge_tw_read(const char *root, const char *relative, int private_file,
                   char **out, size_t *size) {
    const char *leaf = NULL;
    char *copy, *buffer = NULL;
    int parent, fd = -1, result = -1;
    struct stat before, after;
    if (!root[0] || !bridge_atomic_relative(relative, 0) || !(copy = strdup(relative))) return -1;
    parent = target_parent(root, copy, &leaf);
    if (parent < 0) goto done;
    fd = openat(parent, leaf, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0 || fstat(fd, &before) != 0 || !plain_file(&before) ||
        (private_file && (before.st_uid != geteuid() || (before.st_mode & 077) || protected_acl(fd))) ||
        before.st_size < 0 || (uintmax_t)before.st_size > BRIDGE_TW_FILE_LIMIT) goto done;
    size_t length = (size_t)before.st_size;
    buffer = malloc(length ? length : 1);
    if (!buffer) goto done;
    for (size_t at = 0; at < length;) {
        ssize_t n = read(fd, buffer + at, length - at > 65536 ? 65536 : length - at);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) goto done;
        at += (size_t)n;
    }
    if (fstatat(parent, leaf, &after, AT_SYMLINK_NOFOLLOW) != 0 || !same_file(&before, &after))
        goto done;
    *out = buffer;
    *size = length;
    buffer = NULL;
    result = 0;
done:
    free(buffer);
    if (fd >= 0) close(fd);
    if (parent >= 0) close(parent);
    free(copy);
    return result;
}

#if defined(__linux__)
#define ATTRIBUTE_LIMIT 65536

static int compare_attribute(int original, int stage, const char *name) {
    unsigned char *before = NULL, *after = NULL;
    ssize_t size = fgetxattr(original, name, NULL, 0), verified;
    int okay = -1;
    if (size < 0 || size > ATTRIBUTE_LIMIT) return -1;
    before = malloc(size ? (size_t)size : 1);
    after = malloc(size ? (size_t)size : 1);
    if (!before || !after || fgetxattr(original, name, before, (size_t)size) != size) goto done;
    if (strncmp(name, "user.", 5) == 0 && fsetxattr(stage, name, before, (size_t)size, 0) != 0)
        goto done;
    verified = fgetxattr(stage, name, after, (size_t)size);
    if (verified == size && memcmp(before, after, (size_t)size) == 0) okay = 0;
done:
    free(before);
    free(after);
    return okay;
}

static ssize_t attributes(int fd, char *names) {
    const ssize_t size = flistxattr(fd, names, ATTRIBUTE_LIMIT);
    return size < 0 && errno == ENOTSUP ? 0 : size;
}

static int preserve_attributes(int original, int stage) {
    char *names = malloc(ATTRIBUTE_LIMIT);
    ssize_t old_count, new_count;
    int okay = -1;
    if (!names) return -1;
    old_count = attributes(original, names);
    if (old_count < 0 || old_count > ATTRIBUTE_LIMIT) goto done;
    for (ssize_t at = 0; at < old_count;) {
        size_t length = strnlen(names + at, (size_t)(old_count - at));
        if (!length || length == (size_t)(old_count - at) ||
            compare_attribute(original, stage, names + at) != 0) goto done;
        at += (ssize_t)length + 1;
    }
    new_count = attributes(stage, names);
    if (new_count != old_count) goto done;
    okay = 0;
done:
    free(names);
    return okay;
}
#elif defined(__APPLE__)
static int preserve_attributes(int original, int stage) {
    /* Preserve ordinary bits only when neither inode has extended metadata. */
    return flistxattr(original, NULL, 0, 0) == 0 && flistxattr(stage, NULL, 0, 0) == 0 ? 0 : -1;
}
#else
static int preserve_attributes(int original, int stage) {
    (void)original;
    (void)stage;
    return -1;
}
#endif

static int matches_bytes(int fd, const struct stat *info, const char *expected, size_t length) {
    if (info->st_size < 0 || (uintmax_t)info->st_size != length) return 0;
    unsigned char scratch[16384];
    for (size_t at = 0; at < length;) {
        const size_t want = length - at > sizeof scratch ? sizeof scratch : length - at;
        ssize_t count = pread(fd, scratch, want, (off_t)at);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0 || memcmp(scratch, expected + at, (size_t)count) != 0) return 0;
        at += (size_t)count;
    }
    return 1;
}

static int check_update(int parent, const char *leaf, struct stat *prior, int *opened, int require_read) {
    struct stat found;
    int fd;
    *opened = -1;
    if (fstatat(parent, leaf, prior, AT_SYMLINK_NOFOLLOW) != 0 || !plain_file(prior) ||
        prior->st_uid != geteuid()) return BRIDGE_WRITE_ERROR;
    /* Test the same existing write authority as ordinary writes, without truncating. */
    fd = openat(parent, leaf, (require_read ? O_RDWR : O_WRONLY) | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return BRIDGE_WRITE_ERROR;
    if (fstat(fd, &found) != 0 || !same_file(prior, &found)) {
        close(fd);
        return BRIDGE_WRITE_ERROR;
    }
    if (protected_acl(fd)) {
        close(fd);
        return BRIDGE_WRITE_METADATA;
    }
    *opened = fd;
    return BRIDGE_WRITE_OK;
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

static int no_delete_metadata(int fd) {
#if defined(__linux__)
    return !protected_acl(fd) && flistxattr(fd, NULL, 0) == 0;
#elif defined(__APPLE__)
    return !protected_acl(fd) && flistxattr(fd, NULL, 0, 0) == 0;
#else
    (void)fd;
    return 0;
#endif
}

int bridge_tw_remove(const char *root, const char *relative, const char *expected, size_t length) {
    return bridge_tw_remove_checked(root, relative, expected, length, NULL, NULL);
}

int bridge_tw_remove_checked(const char *root, const char *relative, const char *expected, size_t length,
                             bridge_remove_guard guard, void *cookie) {
    const char *leaf = NULL;
    char *copy;
    int parent, original = -1, result = BRIDGE_WRITE_ERROR;
    struct bridge_stage stage;
    struct stat before, moved, opened;
    const int folder = expected == NULL;
    const int extra = folder ? O_DIRECTORY : O_NONBLOCK;
    if (!root[0] || !bridge_atomic_relative(relative, 0) || !(copy = strdup(relative))) return result;
    parent = target_parent(root, copy, &leaf);
    if (parent < 0) goto done;
    original = openat(parent, leaf, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | extra);
    if (original < 0 || fstat(original, &before) != 0 || before.st_uid != geteuid() ||
        (folder ? !S_ISDIR(before.st_mode) : !plain_file(&before)) || !no_delete_metadata(original))
        goto done;
    if (!folder && !matches_bytes(original, &before, expected, length)) {
        result = BRIDGE_WRITE_CHANGED;
        goto done;
    }
    if (guard && !guard(cookie)) {
        result = BRIDGE_WRITE_ARCHIVE;
        goto done;
    }
    if (bridge_stage_open(parent, nonce(), &stage) != 0) goto done;
    if (renameat(parent, leaf, stage.fd, "payload") != 0) {
        bridge_stage_close(parent, &stage);
        goto done;
    }
    /* The rename may have changed ctime. Compare the moved entry with
     * the still-open original and check recovery immediately before
     * retiring it, after the potentially long source byte comparison. */
    const int source_valid = fstat(original, &opened) == 0 &&
        fstatat(stage.fd, "payload", &moved, AT_SYMLINK_NOFOLLOW) == 0 &&
        opened.st_dev == moved.st_dev && opened.st_ino == moved.st_ino &&
        opened.st_uid == geteuid() && no_delete_metadata(original) &&
        (folder ? S_ISDIR(moved.st_mode) : (same_file(&opened, &moved) &&
            matches_bytes(original, &moved, expected, length)));
    const int archive_valid = source_valid && (!guard || guard(cookie));
    if (!archive_valid || unlinkat(stage.fd, "payload", folder ? AT_REMOVEDIR : 0) != 0) {
        if (publish(stage.fd, parent, leaf, 1) == 0) {
            bridge_stage_close(parent, &stage);
            result = source_valid && !archive_valid ? BRIDGE_WRITE_ARCHIVE : BRIDGE_WRITE_CHANGED;
        } else {
            /* A concurrent new entry prevented restoration. Keep the
             * displaced object private instead of purging or overwriting. */
            close(stage.fd);
            result = BRIDGE_WRITE_RETENTION;
        }
        goto done;
    }
    int durable = fsync(stage.fd) == 0;
    bridge_stage_close(parent, &stage);
    result = fsync(parent) == 0 && durable ? BRIDGE_WRITE_OK : BRIDGE_WRITE_DURABILITY_UNKNOWN;
done:
    if (original >= 0) close(original);
    if (parent >= 0) close(parent);
    free(copy);
    return result;
}

static int private_vault_directory(int fd) {
    struct stat st;
    return fstat(fd, &st) == 0 && S_ISDIR(st.st_mode) && st.st_uid == geteuid() &&
           !(st.st_mode & 077) && !protected_acl(fd);
}

int bridge_atomic_write(const char *root, const char *relative, const char *bytes,
                        size_t length, const struct bridge_write_options *opts) {
    char *copy;
    const char *leaf = NULL;
    unsigned long long verified;
    int parent, file = -1, old = -1, result = BRIDGE_WRITE_ERROR;
    struct bridge_stage stage;
    struct stat prior, current;
    mode_t wanted = 0;
    size_t at = 0;
    if (!root[0] || !bridge_atomic_relative(relative, 0) || opts->mode < -1 || opts->mode > 0777) return -1;
    const int conflict = opts->owner_private == BRIDGE_CONFLICT_PRIVATE_WRITE;
    const int trash = opts->owner_private == BRIDGE_TRASH_PRIVATE_WRITE;
    const int undo = opts->owner_private == BRIDGE_UNDO_PRIVATE_WRITE;
    if (undo) {
        const int target_kind = bridge_undo_path_kind(relative);
        if (opts->mode != 0600 || !target_kind || (!opts->fresh && (target_kind != BRIDGE_UNDO_POINTER || !opts->expected)))
            return BRIDGE_WRITE_ERROR;
    }
    if (conflict && (!opts->fresh || opts->expected || opts->mode != 0600 ||
                     !bridge_conflict_path_ok(relative))) return BRIDGE_WRITE_ERROR;
    if (trash && (!opts->fresh || opts->expected || opts->mode != 0600 ||
                  bridge_trash_path_kind(relative) == BRIDGE_TRASH_INVALID)) return BRIDGE_WRITE_ERROR;
    copy = strdup(relative);
    if (!copy) return -1;
    parent = target_parent(root, copy, &leaf);
    if (parent < 0) goto free_copy;
    if ((conflict || trash || undo) && !private_vault_directory(parent)) {
        result = BRIDGE_WRITE_METADATA;
        goto close_parent;
    }
    if (!opts->fresh) {
        result = check_update(parent, leaf, &prior, &old, opts->expected != NULL);
        if (result != BRIDGE_WRITE_OK) goto close_parent;
        result = BRIDGE_WRITE_ERROR;
        if (opts->expected && !matches_bytes(old, &prior, opts->expected, opts->expected_length)) {
            result = BRIDGE_WRITE_CHANGED;
            goto close_parent;
        }
    }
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
    if (protected_acl(file) || (opts->owner_private &&
           (fstat(file, &current) != 0 || current.st_uid != geteuid() || (current.st_mode & 077))) ||
        (old >= 0 && preserve_attributes(old, file) != 0)) {
        result = BRIDGE_WRITE_METADATA;
        goto clear_stage;
    }
    if (fsync(file) != 0) goto clear_stage;
    if (close(file) != 0) {
        file = -1;
        goto clear_stage;
    }
    file = -1;
    checkpoint(opts, "before-rename");
    if (!opts->fresh &&
        (fstatat(parent, leaf, &current, AT_SYMLINK_NOFOLLOW) != 0 ||
         !same_file(&prior, &current) ||
         (opts->expected && !matches_bytes(old, &current, opts->expected, opts->expected_length)))) {
        if (opts->expected) result = BRIDGE_WRITE_CHANGED;
        goto clear_stage;
    }
    if (publish(stage.fd, parent, leaf, opts->fresh) != 0) goto clear_stage;
    checkpoint(opts, "after-rename");
    if ((opts->confirm_directory && !opts->confirm_directory(opts->cookie)) || fsync(parent) != 0)
        result = BRIDGE_WRITE_DURABILITY_UNKNOWN;
    else
        result = BRIDGE_WRITE_OK;
clear_stage:
    if (file >= 0) (void)close(file);
    bridge_stage_close(parent, &stage);
close_parent:
    if (old >= 0) (void)close(old);
    (void)close(parent);
free_copy:
    free(copy);
    return result;
}

/* The owner-private log stays below the already reserved destination state
 * directory. Every stage of this walk is no-follow, including creation. */
static int log_directory(const char *root, int create, int *missing) {
    int dest = open_root(root), state = -1, log = -1;
    struct stat st;
    *missing = 0;
    if (dest < 0) return -1;
    state = openat(dest, ".bridge", dir_flags);
    if (state < 0 && errno == ENOENT && create) {
        if (mkdirat(dest, ".bridge", 0777) == 0 || errno == EEXIST)
            state = openat(dest, ".bridge", dir_flags);
    }
    if (state < 0) {
        *missing = !create && errno == ENOENT;
        goto done;
    }
    log = openat(state, "log", dir_flags);
    if (log < 0 && errno == ENOENT && create) {
        if (mkdirat(state, "log", 0700) == 0 || errno == EEXIST)
            log = openat(state, "log", dir_flags);
    }
    if (log < 0) {
        *missing = !create && errno == ENOENT;
    } else if (fstat(log, &st) != 0 || !S_ISDIR(st.st_mode) ||
               st.st_uid != geteuid() || (st.st_mode & 077) || protected_acl(log)) {
        close(log);
        log = -1;
    }
done:
    if (state >= 0) close(state);
    close(dest);
    return log;
}

static int private_log_child(const char *root, const char *leaf, int create) {
    int missing, parent = log_directory(root, create, &missing), result = -1;
    if (parent < 0) return missing ? 0 : -1;
    int fd = openat(parent, leaf, dir_flags);
    if (fd < 0 && errno == ENOENT && create) {
        if (mkdirat(parent, leaf, 0700) == 0 || errno == EEXIST)
            fd = openat(parent, leaf, dir_flags);
    }
    if (fd < 0 && errno == ENOENT && !create) result = 0;
    if (fd >= 0) {
        if (private_vault_directory(fd)) result = 1;
        close(fd);
    }
    close(parent);
    return result;
}

int bridge_log_private(const char *root, int create) {
    int missing, dir = log_directory(root, create, &missing);
    if (dir < 0) return missing ? 0 : -1;
    close(dir);
    return 1;
}

int bridge_conflict_private(const char *root, int create) {
    return private_log_child(root, "conflicts", create);
}

static int durable_log_child(const char *root, const char *leaf, int create) {
    int status = private_log_child(root, leaf, create);
    if (status != 1 || !create) return status;
    /* Flush the ancestry as well as the archive files. Before source
     * retirement, a first-use vault must not exist only in memory. */
    int selected = open_root(root), state = -1, log = -1, vault = -1, result = -1;
    if (selected < 0) return result;
    state = openat(selected, ".bridge", dir_flags);
    if (state >= 0) log = openat(state, "log", dir_flags);
    if (log >= 0 && private_vault_directory(log)) vault = openat(log, leaf, dir_flags);
    if (vault >= 0 && private_vault_directory(vault) &&
        fsync(vault) == 0 && fsync(log) == 0 && fsync(state) == 0 && fsync(selected) == 0)
        result = 1;
    if (vault >= 0) close(vault);
    if (log >= 0) close(log);
    if (state >= 0) close(state);
    close(selected);
    return result;
}

int bridge_trash_private(const char *root, int create) {
    return durable_log_child(root, "trash", create);
}

int bridge_undo_private(const char *root, int create) {
    return durable_log_child(root, "undo", create);
}

int bridge_log_find(const char *root, struct bridge_log_selection *view) {
    int missing, fd = log_directory(root, 0, &missing);
    if (fd < 0) return missing ? 0 : -1;
    DIR *dir = fdopendir(fd);
    if (!dir) {
        close(fd);
        return -1;
    }
    int result = 0;
    for (;;) {
        struct dirent *entry;
        errno = 0;
        entry = readdir(dir);
        if (!entry) {
            if (errno) result = -1;
            break;
        }
        if (bridge_log_select(view, entry->d_name) != 0) {
            result = -1;
            break;
        }
    }
    return closedir(dir) != 0 ? -1 : result;
}

int bridge_log_read(const char *root, const char *entry, char *out, size_t limit, size_t *size) {
    int missing, dir, file, result = -1;
    struct stat st;
    size_t used = 0;
    char extra;
    if (!bridge_log_name_ok(entry)) return -1;
    dir = log_directory(root, 0, &missing);
    if (dir < 0) return -1;
    file = openat(dir, entry, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    close(dir);
    if (file < 0) return -1;
    if (fstat(file, &st) != 0 || !plain_file(&st) || st.st_uid != geteuid() ||
        (st.st_mode & 077) || protected_acl(file) || st.st_size < 0 ||
        (unsigned long long)st.st_size > limit) goto done;
    while (used < (size_t)st.st_size) {
        ssize_t n = read(file, out + used, (size_t)st.st_size - used);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) goto done;
        used += (size_t)n;
    }
    ssize_t trailing;
    do { trailing = read(file, &extra, 1); } while (trailing < 0 && errno == EINTR);
    if (trailing == 0) {
        *size = used;
        result = 0;
    }
done:
    close(file);
    return result;
}
