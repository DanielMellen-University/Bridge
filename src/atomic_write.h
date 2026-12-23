#ifndef BRIDGE_ATOMIC_WRITE_H
#define BRIDGE_ATOMIC_WRITE_H
#include <stddef.h>

struct bridge_write_options {
    int mode;     /* -1 preserves an update's ordinary mode, or uses umask for new data. */
    int fresh;    /* Never replace an existing name on a create action. */
    void (*checkpoint)(const char *phase, void *cookie);
    void *cookie;
    int (*confirm_directory)(void *cookie);
    int owner_private; /* Journal payload must stay private even at publication. */
    const char *expected; /* If supplied, require these exact original bytes. */
    size_t expected_length;
};

enum bridge_publish_status {
    BRIDGE_WRITE_ERROR = -1,
    BRIDGE_WRITE_ARCHIVE = -5,
    BRIDGE_WRITE_RETENTION = -4,
    BRIDGE_WRITE_CHANGED = -3,
    BRIDGE_WRITE_METADATA = -2,
    BRIDGE_WRITE_OK = 0,
    BRIDGE_WRITE_DURABILITY_UNKNOWN = 1
};

/* A failed operation never installs incomplete bytes. After installation,
 * directory durability failures are reported without advancing the record. */
int bridge_atomic_write(const char *root, const char *relative, const char *bytes,
                        size_t length, const struct bridge_write_options *options);
/* 0 = missing, 1 = normal file, 2 = real directory, -1 = unsafe/error. */
int bridge_atomic_kind(const char *root, const char *relative);
int bridge_atomic_mkdir(const char *root, const char *relative);
#endif
