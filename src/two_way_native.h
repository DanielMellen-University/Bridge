#ifndef BRIDGE_TWO_WAY_NATIVE_H
#define BRIDGE_TWO_WAY_NATIVE_H
#include <stddef.h>
#define BRIDGE_ROOT_ID_CAP 96
#define BRIDGE_TW_FILE_LIMIT (64u * 1024u * 1024u)

struct bridge_root_pair {
    char left[BRIDGE_ROOT_ID_CAP];
    char right[BRIDGE_ROOT_ID_CAP];
};

/* A pair may not contain the same directory twice or nested roots.
 * IDs are local filesystem identities, not resolved filesystem paths. */
int bridge_tw_pair(const char *left, const char *right, struct bridge_root_pair *out);

/* Read only ordinary, stable, unlinked files under a no-follow walk.
 * Caller owns the result. Private reads additionally enforce local owner policy. */
int bridge_tw_read(const char *root, const char *path, int private_file,
                   char **out, size_t *size);

/* Quarantine-and-check on POSIX; dispose the opened object on Windows.
 * expected==NULL is an empty directory removal and is never recursive. */
int bridge_tw_remove(const char *root, const char *path, const char *expected, size_t length);
/* A recovery prerequisite can veto retirement before staging and again
 * immediately before discarding the checked, still-restorable source. */
typedef int (*bridge_remove_guard)(void *cookie);
int bridge_tw_remove_checked(const char *root, const char *path, const char *expected, size_t length,
                             bridge_remove_guard guard, void *cookie);

typedef int (*bridge_tw_name)(const char *name, void *context);
int bridge_tw_list(const char *root, const char *path, bridge_tw_name visit, void *context);
#endif
