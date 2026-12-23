#ifndef BRIDGE_TRASH_RECOVERY_H
#define BRIDGE_TRASH_RECOVERY_H
#include <stddef.h>

/* The caller must have selected an explicit deletion. A regular file
 * needs an exact protected payload and its matching original-path receipt.
 * An empty directory needs only its protected directory receipt. */
int bridge_trash_release(const char *root, const char *original, const char *payload_path,
                         const char *bytes, size_t length, const char *receipt_path,
                         const char *description, size_t description_length);
#endif
