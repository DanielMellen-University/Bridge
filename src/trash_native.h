#ifndef BRIDGE_TRASH_NATIVE_H
#define BRIDGE_TRASH_NATIVE_H

#define BRIDGE_TRASH_DIR ".bridge/log/trash"
#define BRIDGE_TRASH_PATH_PREFIX BRIDGE_TRASH_DIR "/"
#define BRIDGE_TRASH_PRIVATE_WRITE 3
#define BRIDGE_TRASH_RECEIPT_LIMIT (20u * 1024u)

enum bridge_trash_kind { BRIDGE_TRASH_INVALID, BRIDGE_TRASH_RECEIPT, BRIDGE_TRASH_PAYLOAD };
int bridge_trash_path_kind(const char *relative);
int bridge_trash_same_attempt(const char *receipt, const char *payload);
/* 1 = verified owner-private ordinary vault, 0 = absent, -1 = unsafe. */
int bridge_trash_private(const char *root, int create);
#endif
