#include "atomic_write.h"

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
