#include "atomic_write.h"
#include "log_local.h"
#include "conflict_vault.h"
#include "trash_native.h"
#include "undo_native.h"
#include "two_way_native.h"

/* Unsupported filesystems/platforms must not silently truncate live files. */
int bridge_atomic_write(const char *root, const char *relative, const char *bytes,
                        size_t length, const struct bridge_write_options *options) {
    (void)root; (void)relative; (void)bytes; (void)length; (void)options;
    return -1;
}

int bridge_atomic_mkdir(const char *root, const char *relative) {
    (void)root; (void)relative;
    return -1;
}

int bridge_atomic_kind(const char *root, const char *relative) {
    (void)root; (void)relative;
    return -1;
}

int bridge_log_private(const char *root, int create) {
    (void)root; (void)create;
    return -1;
}
int bridge_log_find(const char *root, struct bridge_log_selection *view) {
    (void)root; (void)view;
    return -1;
}
int bridge_log_read(const char *root, const char *entry, char *out, size_t limit, size_t *size) {
    (void)root; (void)entry; (void)out; (void)limit; (void)size;
    return -1;
}

int bridge_tw_pair(const char *left, const char *right, struct bridge_root_pair *out) {
    (void)left; (void)right; (void)out;
    return -1;
}

int bridge_tw_read(const char *root, const char *path, int private_file,
                   char **out, size_t *size) {
    (void)root; (void)path; (void)private_file; (void)out; (void)size;
    return -1;
}

int bridge_tw_list(const char *root, const char *path, bridge_tw_name visit, void *context) {
    (void)root; (void)path; (void)visit; (void)context;
    return -1;
}

int bridge_tw_remove(const char *root, const char *path, const char *expected, size_t length) {
    return bridge_tw_remove_checked(root, path, expected, length, NULL, NULL);
}

int bridge_tw_remove_checked(const char *root, const char *path, const char *expected, size_t length,
                             bridge_remove_guard guard, void *cookie) {
    (void)root; (void)path; (void)expected; (void)length; (void)guard; (void)cookie;
    return BRIDGE_WRITE_ERROR;
}

int bridge_conflict_private(const char *root, int create) {
    (void)root; (void)create;
    return -1;
}

int bridge_trash_private(const char *root, int create) {
    (void)root; (void)create;
    return -1;
}

int bridge_undo_private(const char *root, int create) {
    (void)root; (void)create;
    return -1;
}

int bridge_undo_identity(const char *root, const char *relative, int folder, char out[BRIDGE_UNDO_ID_CAP]) {
    (void)root; (void)relative; (void)folder; (void)out;
    return -1;
}
