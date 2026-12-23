#include "atomic_write.h"
#include "log_local.h"
#include "log_record.h"
#include <string.h>

int bridge_log_append(const char *root, const char *entry, const char *text, size_t size) {
    const char prefix[] = ".bridge/log/";
    char relative[sizeof prefix + BRIDGE_LOG_NAME_LENGTH];
    struct bridge_write_options opts = {0600, 1, NULL, NULL, NULL, 1, NULL, 0};
#if defined(_WIN32)
    opts.mode = -1;
#endif
    if (!bridge_log_name_ok(entry) || !bridge_log_record_ok(text, size)) return BRIDGE_WRITE_ERROR;
    if (bridge_log_private(root, 1) != 1) return BRIDGE_WRITE_METADATA;
    memcpy(relative, prefix, sizeof prefix - 1);
    memcpy(relative + sizeof prefix - 1, entry, BRIDGE_LOG_NAME_CAP);
    return bridge_atomic_write(root, relative, text, size, &opts);
}
