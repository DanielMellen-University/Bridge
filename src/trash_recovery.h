#ifndef BRIDGE_TRASH_RECOVERY_H
#define BRIDGE_TRASH_RECOVERY_H
#include <stddef.h>

/* The caller must have selected an explicit deletion. A regular file
 * needs an exact protected payload and its matching original-path receipt.
 * An empty directory needs only its protected directory receipt. */
int bridge_trash_release(const char *root, const char *original, const char *payload_path,
                         const char *bytes, size_t length, const char *receipt_path,
                         const char *description, size_t description_length);
#if defined(_WIN32)
typedef int (*bridge_trash_locked_action)(void *cookie);
int bridge_trash_hold_windows(const char *root, const char *receipt, const char *payload,
                             bridge_trash_locked_action action, void *cookie);
#endif
#endif
