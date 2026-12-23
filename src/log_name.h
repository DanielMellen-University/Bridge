#ifndef BRIDGE_LOG_NAME_H
#define BRIDGE_LOG_NAME_H
#include <stddef.h>
#include <stdint.h>

#define BRIDGE_LOG_NAME_LENGTH 49
#define BRIDGE_LOG_NAME_CAP (BRIDGE_LOG_NAME_LENGTH + 1)
#define BRIDGE_LOG_TIME_LENGTH 20
#define BRIDGE_LOG_TIME_CAP (BRIDGE_LOG_TIME_LENGTH + 1)
#define BRIDGE_LOG_VIEW_LIMIT 100
#define BRIDGE_LOG_LIST_LIMIT 65536

struct bridge_log_selection {
    size_t count;
    size_t limit;
    size_t examined;
    char names[BRIDGE_LOG_VIEW_LIMIT][BRIDGE_LOG_NAME_CAP];
};

int bridge_log_time_ok(const char *time, size_t size);
int bridge_log_name_ok(const char *name);
int bridge_log_select(struct bridge_log_selection *view, const char *name);
#endif
