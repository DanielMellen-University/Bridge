#ifndef BRIDGE_UNDO_NATIVE_H
#define BRIDGE_UNDO_NATIVE_H

#define BRIDGE_UNDO_DIR ".bridge/log/undo"
#define BRIDGE_UNDO_PREFIX BRIDGE_UNDO_DIR "/"
#define BRIDGE_UNDO_LATEST BRIDGE_UNDO_PREFIX "latest"
#define BRIDGE_UNDO_PRIVATE_WRITE 4
#define BRIDGE_UNDO_ID_CAP 96

enum bridge_undo_kind { BRIDGE_UNDO_INVALID, BRIDGE_UNDO_POINTER, BRIDGE_UNDO_MANIFEST,
                        BRIDGE_UNDO_BASELINE_BEFORE, BRIDGE_UNDO_BASELINE_AFTER, BRIDGE_UNDO_PREIMAGE, BRIDGE_UNDO_CLAIM };

int bridge_undo_path_kind(const char *path);
int bridge_undo_private(const char *root, int create);
int bridge_undo_identity(const char *root, const char *relative, int folder, char out[BRIDGE_UNDO_ID_CAP]);
#endif
