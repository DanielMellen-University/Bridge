#ifndef BRIDGE_LOG_LOCAL_H
#define BRIDGE_LOG_LOCAL_H
#include "log_name.h"

/* 1 = private local directory, 0 = missing, -1 = unsafe/error. */
int bridge_log_private(const char *root, int create);
/* Scan a bounded directory and read only private regular entries. */
int bridge_log_find(const char *root, struct bridge_log_selection *view);
int bridge_log_read(const char *root, const char *entry, char *out, size_t limit, size_t *size);
int bridge_log_append(const char *root, const char *entry, const char *text, size_t size);
#endif
