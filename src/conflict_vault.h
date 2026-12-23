#ifndef BRIDGE_CONFLICT_VAULT_H
#define BRIDGE_CONFLICT_VAULT_H

#define BRIDGE_CONFLICT_DIR ".bridge/log/conflicts"
#define BRIDGE_CONFLICT_PATH_PREFIX BRIDGE_CONFLICT_DIR "/"
#define BRIDGE_CONFLICT_PRIVATE_WRITE 2

int bridge_conflict_name_ok(const char *name);
int bridge_conflict_path_ok(const char *relative);
/* 1 = owner-private ordinary directory, 0 = absent, -1 = unsafe/error. */
int bridge_conflict_private(const char *root, int create);
#endif
