#ifndef BRIDGE_LOG_RECORD_H
#define BRIDGE_LOG_RECORD_H
#include <stddef.h>

#define BRIDGE_LOG_ENTRY_BYTES (256u * 1024u)
#define BRIDGE_LOG_ACTION_LIMIT 4096
#define BRIDGE_LOG_VIEW_BYTES (4u * 1024u * 1024u)

int bridge_log_record_ok(const char *bytes, size_t size);
#endif
