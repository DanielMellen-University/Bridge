/* Bridge's narrow native extension, without modifying the pinned Relic. */
#if defined(BRIDGE_POSIX_MODES) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#undef rl_builtin
#include "relic.h"
#include <string.h>
#if defined(BRIDGE_POSIX_MODES)
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

int bridge_builtin(const char *name, rl_value *out);
int bridge_atomic_host_write(rl_ctx *cx, rl_value args, rl_value *out);
int bridge_atomic_host_checked_write(rl_ctx *cx, rl_value args, rl_value *out);
int bridge_atomic_host_conflict_write(rl_ctx *cx, rl_value args, rl_value *out);
int bridge_atomic_host_kind(rl_ctx *cx, rl_value args, rl_value *out);
int bridge_atomic_host_mkdir(rl_ctx *cx, rl_value args, rl_value *out);
int bridge_log_host_escape(rl_ctx *cx, rl_value args, rl_value *out);
int bridge_log_host_stamp(rl_ctx *cx, rl_value args, rl_value *out);
int bridge_log_host_status(rl_ctx *cx, rl_value args, rl_value *out);
int bridge_log_host_append(rl_ctx *cx, rl_value args, rl_value *out);
int bridge_log_host_view(rl_ctx *cx, rl_value args, rl_value *out);

int bridge_tw_host_pair(rl_ctx *cx, rl_value args, rl_value *out);
int bridge_tw_host_size(rl_ctx *cx, rl_value args, rl_value *out);
int bridge_tw_host_digest(rl_ctx *cx, rl_value args, rl_value *out);
int bridge_tw_host_read(rl_ctx *cx, rl_value args, rl_value *out);
int bridge_tw_host_list(rl_ctx *cx, rl_value args, rl_value *out);
int bridge_tw_host_prepare(rl_ctx *cx, rl_value args, rl_value *out);

int bridge_tw_host_conflict_vault(rl_ctx *cx, rl_value args, rl_value *out);

int bridge_atomic_host_trash_write(rl_ctx *cx, rl_value args, rl_value *out);
int bridge_tw_host_trash_vault(rl_ctx *cx, rl_value args, rl_value *out);

int bridge_tw_host_trash_release(rl_ctx *cx, rl_value args, rl_value *out);

int bridge_undo_host_status(rl_ctx *cx, rl_value args, rl_value *out);
int bridge_undo_host_identity(rl_ctx *cx, rl_value args, rl_value *out);
int bridge_undo_host_write(rl_ctx *cx, rl_value args, rl_value *out);
int bridge_undo_host_retire_baseline(rl_ctx *cx, rl_value args, rl_value *out);

static int named(rl_value v, const char *name) {
    const rl_str *s;
    if (v.k != RL_STR) return 0;
    s = (const rl_str *)v.u.o;
    return s->len == strlen(name) && memcmp(s->data, name, s->len) == 0;
}

#if defined(BRIDGE_POSIX_MODES)
/* The caller's root may be relative or absolute. Walk every parent
 * directory by descriptor so even an intermediate symlink is refused. */
static int parent_at(char *path, const char **leaf, int make_parents) {
    const int dir_flags = O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;
    int fd = open(path[0] == '/' ? "/" : ".", dir_flags);
    char *part = path + strspn(path, "/");
    if (fd < 0) return -1;
    if (!*part) {
        *leaf = ".";
        return fd;
    }
    for (;;) {
        char *end = strchr(part, '/');
        char *next;
        int child, err;
        if (!end) {
            *leaf = part;
            return fd;
        }
        *end = '\0';
        next = end + 1 + strspn(end + 1, "/");
        if (!*next) {
            *leaf = part;
            return fd;
        }
        child = openat(fd, part, dir_flags);
        if (child < 0 && errno == ENOENT && make_parents) {
            if (mkdirat(fd, part, 0777) == 0 || errno == EEXIST)
                child = openat(fd, part, dir_flags);
        }
        err = errno;
        close(fd);
        if (child < 0) {
            errno = err;
            return -1;
        }
        fd = child;
        part = next;
    }
}

static const rl_list *arg_list(rl_value args, size_t count) {
    const rl_list *list;
    if (args.k != RL_LIST) return NULL;
    list = (const rl_list *)args.u.o;
    return list->n == count ? list : NULL;
}

static const rl_str *path_value(rl_ctx *cx, rl_value value) {
    const rl_str *s;
    if (value.k == RL_STR) {
        s = (const rl_str *)value.u.o;
        if (s->len && !memchr(s->data, '\0', s->len)) return s;
    }
    rl_fail(cx, "Bridge permissions expects a nonempty path without NUL");
    return NULL;
}

static const rl_str *path_arg(rl_ctx *cx, rl_value args) {
    const rl_list *list = arg_list(args, 1);
    if (list) return path_value(cx, list->items[0]);
    rl_fail(cx, "Bridge permission query takes one path");
    return NULL;
}

/* 0 = found, 1 = missing, -1 = unsafe or not accessible. */
static int inspect_path(const rl_str *path, struct stat *st) {
    char *copy = malloc(path->len + 1);
    const char *leaf = NULL;
    int fd, result, err;
    if (!copy) return -1;
    memcpy(copy, path->data, path->len + 1);
    fd = parent_at(copy, &leaf, 0);
    if (fd >= 0) {
        result = fstatat(fd, leaf, st, AT_SYMLINK_NOFOLLOW);
        err = errno;
        close(fd);
    } else {
        result = -1;
        err = errno;
    }
    free(copy);
    if (result == 0) return 0;
    return err == ENOENT ? 1 : -1;
}

static int path_kind(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_str *path = path_arg(cx, args);
    struct stat st;
    const char *kind;
    int result;
    if (!path) return RL_ERR;
    result = inspect_path(path, &st);
    if (result < 0) return rl_fail(cx, "cannot inspect permission path without following links");
    if (result == 1) kind = "missing";
    else if (S_ISREG(st.st_mode)) kind = "file";
    else if (S_ISDIR(st.st_mode)) kind = "dir";
    else if (S_ISLNK(st.st_mode)) kind = "link";
    else kind = "other";
    *out = rl_str_new(kind, strlen(kind));
    return RL_OK;
}
static void map_field(rl_value map, const char *name, rl_value value) {
    rl_value key = rl_str_new(name, strlen(name));
    rl_map_set((rl_map *)map.u.o, (rl_str *)key.u.o, value);
    rl_release(key);
}

static int regular_info(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_str *path = path_arg(cx, args);
    struct stat st;
    if (!path) return RL_ERR;
    if (inspect_path(path, &st) != 0 || !S_ISREG(st.st_mode))
        return rl_fail(cx, "cannot inspect regular file metadata without following links");
    *out = rl_map_new();
    map_field(*out, "size", rl_int((long long)st.st_size));
    map_field(*out, "mode", rl_int((long long)(st.st_mode & 0777)));
    map_field(*out, "protected", rl_bool((st.st_mode & 07000) || st.st_nlink != 1));
    map_field(*out, "mode_owned", rl_bool(st.st_uid == geteuid()));
    return RL_OK;
}

static int path_mode(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_str *path = path_arg(cx, args);
    struct stat st;
    if (!path) return RL_ERR;
    if (inspect_path(path, &st) != 0 || !S_ISREG(st.st_mode))
        return rl_fail(cx, "cannot read ordinary permissions of a non-regular file");
    *out = rl_int((long long)(st.st_mode & 0777));
    return RL_OK;
}
/* Open only the regular inode named by a no-follow walk. The descriptor
 * is used for mode updates, not a second path-based chmod. */
static int open_regular(const rl_str *path, int flags, struct stat *st) {
    char *copy = malloc(path->len + 1);
    const char *leaf = NULL;
    int parent, fd = -1;
    struct stat before;
    if (!copy) return -1;
    memcpy(copy, path->data, path->len + 1);
    parent = parent_at(copy, &leaf, 0);
    if (parent >= 0) {
        if (fstatat(parent, leaf, &before, AT_SYMLINK_NOFOLLOW) == 0 && S_ISREG(before.st_mode))
            fd = openat(parent, leaf, flags | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
        close(parent);
    }
    free(copy);
    if (fd >= 0 && (fstat(fd, st) != 0 || !S_ISREG(st->st_mode) ||
                    st->st_dev != before.st_dev || st->st_ino != before.st_ino)) {
        close(fd);
        return -1;
    }
    return fd;
}

static int read_regular(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_str *path = path_arg(cx, args);
    struct stat st;
    int fd;
    char chunk[8192], *data = NULL;
    size_t used = 0, cap = 0;
    if (!path) return RL_ERR;
    fd = open_regular(path, O_RDONLY, &st);
    if (fd < 0) return rl_fail(cx, "cannot open regular file without following links");
    for (;;) {
        ssize_t got = read(fd, chunk, sizeof chunk);
        size_t total;
        if (got < 0 && errno == EINTR) continue;
        if (got < 0 || (size_t)got > (size_t)-1 - used) goto fail;
        if (!got) break;
        total = used + (size_t)got;
        if (total > cap) {
            const size_t bigger = cap <= (size_t)-1 / 2 ? cap * 2 : total;
            char *next;
            cap = bigger > total ? bigger : total;
            next = realloc(data, cap);
            if (!next) goto fail;
            data = next;
        }
        memcpy(data + used, chunk, (size_t)got);
        used = total;
    }
    close(fd);
    *out = rl_str_new(data ? data : "", used);
    free(data);
    return RL_OK;
fail:
    close(fd);
    free(data);
    return rl_fail(cx, "cannot read regular file bytes");
}

static int list_directory(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_str *path = path_arg(cx, args);
    const char *leaf = NULL;
    char *copy;
    DIR *dir;
    rl_value items;
    int parent, fd = -1, saved;
    if (!path) return RL_ERR;
    copy = malloc(path->len + 1);
    if (!copy) return rl_fail(cx, "cannot allocate directory path");
    memcpy(copy, path->data, path->len + 1);
    parent = parent_at(copy, &leaf, 0);
    if (parent >= 0) {
        fd = openat(parent, leaf, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        close(parent);
    }
    free(copy);
    if (fd < 0) return rl_fail(cx, "cannot open directory without following links");
    dir = fdopendir(fd);
    if (!dir) {
        close(fd);
        return rl_fail(cx, "cannot open directory stream");
    }
    items = rl_list_new(0);
    for (;;) {
        struct dirent *entry;
        rl_value name;
        errno = 0;
        entry = readdir(dir);
        if (!entry) break;
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
            continue;
        name = rl_str_new(entry->d_name, strlen(entry->d_name));
        rl_list_push((rl_list *)items.u.o, name);
        rl_release(name);
    }
    saved = errno;
    if (closedir(dir) != 0 || saved != 0) {
        rl_release(items);
        return rl_fail(cx, "cannot finish reading directory names");
    }
    *out = items;
    return RL_OK;
}

static int make_directory(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_str *path = path_arg(cx, args);
    const char *leaf = NULL;
    char *copy;
    int parent, result = -1;
    if (!path) return RL_ERR;
    copy = malloc(path->len + 1);
    if (!copy) return rl_fail(cx, "cannot allocate destination path");
    memcpy(copy, path->data, path->len + 1);
    parent = parent_at(copy, &leaf, 1);
    if (parent >= 0) {
        result = mkdirat(parent, leaf, 0777);
        close(parent);
    }
    free(copy);
    if (result != 0) return rl_fail(cx, "cannot create destination folder without following links");
    *out = rl_none();
    return RL_OK;
}

static int ordinary_mode(rl_value value) {
    return value.k == RL_INT && value.u.i >= 0 && value.u.i <= 0777;
}

#if defined(BRIDGE_TEST_MODE_DENIAL)
static long long deny_mode_change_after;
#endif

static int safe_mode_target(const struct stat *st) {
    return S_ISREG(st->st_mode) && st->st_nlink == 1 && !(st->st_mode & 07000);
}

static int mode_matches_fd(int fd, mode_t mode) {
    struct stat current;
    return fstat(fd, &current) == 0 && safe_mode_target(&current) &&
           (current.st_mode & 0777) == mode;
}

/* A real (possibly no-op) chmod verifies authority and filesystem support.
 * The failure injection is available only in the native fixture binary. */
static int checked_fchmod(int fd, mode_t mode, int may_widen) {
    struct stat current;
    if (fstat(fd, &current) != 0 || !safe_mode_target(&current)) return -1;
    /* This feature does not use elevated or delegated chmod powers. */
    if (current.st_uid != geteuid()) return -1;
    if (!may_widen && (mode & ~(current.st_mode & 0777))) return -1;
#if defined(BRIDGE_TEST_MODE_DENIAL)
    if (deny_mode_change_after > 0 && --deny_mode_change_after == 0) return -1;
#endif
    if (fchmod(fd, mode) != 0) return -1;
    return mode_matches_fd(fd, mode) ? 0 : -1;
}

static int set_mode_fd(int fd, mode_t mode) {
    struct stat current;
    /* Never set special bits or change a linked target. */
    if (fstat(fd, &current) != 0 || !safe_mode_target(&current)) return -1;
    if ((current.st_mode & 0777) == mode) return 0;
    return checked_fchmod(fd, mode, 1);
}

#if defined(BRIDGE_TEST_MODE_DENIAL)
/* The isolated legacy mode fixture exercises its old descriptor contract. */
static int prepare_write_mode(int fd, mode_t wanted, mode_t *prepared) {
    struct stat current;
    mode_t original;
    if (fstat(fd, &current) != 0 || !safe_mode_target(&current)) return -1;
    original = current.st_mode & 0777;
    *prepared = original & wanted;
    if (original == wanted) return 0;
    /* Do not expose existing bytes to new readers or executors. Tighten
     * first if needed, or probe chmod using unchanged bits before writing. */
    return checked_fchmod(fd, *prepared, 0);
}

#endif

static int set_path_mode(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = arg_list(args, 2);
    const rl_str *path;
    struct stat st;
    int fd, result;
    if (!list || !ordinary_mode(list->items[1]))
        return rl_fail(cx, "Bridge requires an ordinary file mode in 0000..0777");
    path = path_value(cx, list->items[0]);
    if (!path) return RL_ERR;
    fd = open_regular(path, O_RDONLY, &st);
    if (fd < 0) return rl_fail(cx, "cannot open regular permission target without following links");
    result = set_mode_fd(fd, (mode_t)list->items[1].u.i);
    close(fd);
    if (result != 0) return rl_fail(cx, "cannot apply and verify ordinary file permissions");
    *out = rl_none();
    return RL_OK;
}
#if defined(BRIDGE_TEST_MODE_DENIAL)
static int create_regular(const rl_str *path, struct stat *st) {
    char *copy = malloc(path->len + 1);
    const char *leaf = NULL;
    int parent, fd = -1;
    if (!copy) return -1;
    memcpy(copy, path->data, path->len + 1);
    parent = parent_at(copy, &leaf, 0);
    if (parent >= 0) {
        fd = openat(parent, leaf, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        close(parent);
    }
    free(copy);
    if (fd >= 0 && (fstat(fd, st) != 0 || !S_ISREG(st->st_mode))) {
        close(fd);
        return -1;
    }
    return fd;
}

static int write_regular(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = arg_list(args, 4);
    const rl_str *path, *bytes;
    struct stat st;
    mode_t desired, prepared;
    size_t used = 0;
    int fd, fresh;
    if (!list || list->items[1].k != RL_STR || !ordinary_mode(list->items[2]) || list->items[3].k != RL_BOOL)
        return rl_fail(cx, "Bridge file write expects path, bytes, ordinary mode, and create flag");
    path = path_value(cx, list->items[0]);
    if (!path) return RL_ERR;
    bytes = (const rl_str *)list->items[1].u.o;
    fresh = list->items[3].u.b;
    fd = fresh ? create_regular(path, &st) : open_regular(path, O_WRONLY, &st);
    if (fd < 0) return rl_fail(cx, "cannot open destination safely for a permission-aware copy");
    desired = (mode_t)list->items[2].u.i;
    if (prepare_write_mode(fd, desired, &prepared) != 0) goto fail;
    if (!fresh && ftruncate(fd, 0) != 0) goto fail;
    while (used < bytes->len) {
        size_t remaining = bytes->len - used;
        ssize_t wrote = write(fd, bytes->data + used, remaining > 65536 ? 65536 : remaining);
        if (wrote < 0 && errno == EINTR) continue;
        if (wrote <= 0) goto fail;
        used += (size_t)wrote;
    }
    if (fstat(fd, &st) != 0 || st.st_size < 0 ||
        (unsigned long long)st.st_size != bytes->len ||
        !mode_matches_fd(fd, prepared)) goto fail;
    if (prepared != desired && set_mode_fd(fd, desired) != 0) goto fail;
    if (!mode_matches_fd(fd, desired)) goto fail;
    if (close(fd) != 0) return rl_fail(cx, "cannot finish permission-aware file copy");
    *out = rl_none();
    return RL_OK;
fail:
    close(fd);
    return rl_fail(cx, "cannot safely write bytes and ordinary permissions");
}
#endif
#endif

static int bridge_host_call(rl_ctx *cx, rl_fun *self, int argc,
                            const rl_value *argv, rl_value *out) {
    rl_value fallback;
    int status;
    (void)self;
    if (argc == 2 && named(argv[0], "bridge_undo_status"))
        return bridge_undo_host_status(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_undo_identity"))
        return bridge_undo_host_identity(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_undo_retire_baseline"))
        return bridge_undo_host_retire_baseline(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_undo_write"))
        return bridge_undo_host_write(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_tw_pair"))
        return bridge_tw_host_pair(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_tw_size"))
        return bridge_tw_host_size(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_tw_digest"))
        return bridge_tw_host_digest(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_tw_read"))
        return bridge_tw_host_read(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_tw_list"))
        return bridge_tw_host_list(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_tw_prepare"))
        return bridge_tw_host_prepare(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_log_escape"))
        return bridge_log_host_escape(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_log_stamp"))
        return bridge_log_host_stamp(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_log_status"))
        return bridge_log_host_status(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_log_append"))
        return bridge_log_host_append(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_log_view"))
        return bridge_log_host_view(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_atomic_write"))
        return bridge_atomic_host_write(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_atomic_checked_write"))
        return bridge_atomic_host_checked_write(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_atomic_conflict_write"))
        return bridge_atomic_host_conflict_write(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_tw_conflict_vault"))
        return bridge_tw_host_conflict_vault(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_atomic_trash_write"))
        return bridge_atomic_host_trash_write(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_tw_trash_release"))
        return bridge_tw_host_trash_release(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_tw_trash_vault"))
        return bridge_tw_host_trash_vault(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_atomic_kind"))
        return bridge_atomic_host_kind(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_atomic_mkdir"))
        return bridge_atomic_host_mkdir(cx, argv[1], out);
    if (argc == 2 && named(argv[0], "bridge_permissions_supported")) {
        if (argv[1].k != RL_LIST || ((const rl_list *)argv[1].u.o)->n != 0)
            return rl_fail(cx, "bridge permissions capability takes no arguments");
#if defined(BRIDGE_POSIX_MODES)
        *out = rl_bool(1);
#else
        *out = rl_bool(0);
#endif
        return RL_OK;
    }
    if (argc == 2 && named(argv[0], "bridge_permissions_kind")) {
#if defined(BRIDGE_POSIX_MODES)
        return path_kind(cx, argv[1], out);
#else
        return rl_fail(cx, "file permissions are unsupported");
#endif
    }
    if (argc == 2 && named(argv[0], "bridge_permissions_mode")) {
#if defined(BRIDGE_POSIX_MODES)
        return path_mode(cx, argv[1], out);
#else
        return rl_fail(cx, "file permissions are unsupported");
#endif
    }
    if (argc == 2 && named(argv[0], "bridge_permissions_set")) {
#if defined(BRIDGE_POSIX_MODES)
        return set_path_mode(cx, argv[1], out);
#else
        return rl_fail(cx, "file permissions are unsupported");
#endif
    }
    if (argc == 2 && named(argv[0], "bridge_permissions_read")) {
#if defined(BRIDGE_POSIX_MODES)
        return read_regular(cx, argv[1], out);
#else
        return rl_fail(cx, "file permissions are unsupported");
#endif
    }
#if defined(BRIDGE_POSIX_MODES) && defined(BRIDGE_TEST_MODE_DENIAL)
    if (argc == 2 && named(argv[0], "bridge_permissions_write"))
        return write_regular(cx, argv[1], out);
#endif
    if (argc == 2 && named(argv[0], "bridge_permissions_list")) {
#if defined(BRIDGE_POSIX_MODES)
        return list_directory(cx, argv[1], out);
#else
        return rl_fail(cx, "file permissions are unsupported");
#endif
    }
    if (argc == 2 && named(argv[0], "bridge_permissions_mkdir")) {
#if defined(BRIDGE_POSIX_MODES)
        return make_directory(cx, argv[1], out);
#else
        return rl_fail(cx, "file permissions are unsupported");
#endif
    }
    if (argc == 2 && named(argv[0], "bridge_permissions_info")) {
#if defined(BRIDGE_POSIX_MODES)
        return regular_info(cx, argv[1], out);
#else
        return rl_fail(cx, "file permissions are unsupported");
#endif
    }
#if defined(BRIDGE_POSIX_MODES) && defined(BRIDGE_TEST_MODE_DENIAL)
    if (argc == 2 && named(argv[0], "bridge_test_deny_mode_after")) {
        const rl_list *list = arg_list(argv[1], 1);
        if (!list || list->items[0].k != RL_INT || list->items[0].u.i < 1)
            return rl_fail(cx, "mode denial fixture takes positive call number");
        deny_mode_change_after = list->items[0].u.i;
        *out = rl_none();
        return RL_OK;
    }
#endif
    if (!rl_builtin("host_call", &fallback))
        return rl_fail(cx, "Relic host_call is unavailable");
    status = rl_call(cx, fallback, argc, argv, out);
    rl_release(fallback);
    return status;
}

int bridge_builtin(const char *name, rl_value *out) {
    if (strcmp(name, "host_call") == 0) {
        *out = rl_fun_new(name, bridge_host_call, 2, NULL);
        return 1;
    }
    return rl_builtin(name, out);
}
