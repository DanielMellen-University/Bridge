#include "log_name.h"
#include <string.h>

static int decimal(const char *text, size_t count) {
    int out = 0;
    for (size_t i = 0; i < count; ++i) {
        if (text[i] < '0' || text[i] > '9') return -1;
        out = 10 * out + text[i] - '0';
    }
    return out;
}

int bridge_log_time_ok(const char *text, size_t size) {
    static const unsigned char day_count[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (size != BRIDGE_LOG_TIME_LENGTH || text[4] != '-' || text[7] != '-' ||
        text[10] != 'T' || text[13] != ':' || text[16] != ':' || text[19] != 'Z') return 0;
    int year = decimal(text, 4), month = decimal(text + 5, 2), day = decimal(text + 8, 2);
    int h = decimal(text + 11, 2), m = decimal(text + 14, 2), s = decimal(text + 17, 2);
    if (year < 1 || month < 1 || month > 12 || day < 1 || h < 0 || h > 23 ||
        m < 0 || m > 59 || s < 0 || s > 59) return 0;
    int extra = month == 2 && year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    return day <= day_count[month - 1] + extra;
}

int bridge_log_name_ok(const char *name) {
    char iso[BRIDGE_LOG_TIME_CAP] = "0000-00-00T00:00:00Z";
    if (strlen(name) != BRIDGE_LOG_NAME_LENGTH || name[8] != 'T' || name[15] != '.' ||
        name[25] != 'Z' || name[26] != '-' || strcmp(name + 43, ".entry") != 0) return 0;
    memcpy(iso, name, 4);
    memcpy(iso + 5, name + 4, 2); memcpy(iso + 8, name + 6, 2);
    memcpy(iso + 11, name + 9, 2); memcpy(iso + 14, name + 11, 2); memcpy(iso + 17, name + 13, 2);
    if (!bridge_log_time_ok(iso, BRIDGE_LOG_TIME_LENGTH) || decimal(name + 16, 9) < 0) return 0;
    for (size_t i = 27; i < 43; ++i)
        if (!strchr("0123456789abcdef", name[i])) return 0;
    return 1;
}

int bridge_log_select(struct bridge_log_selection *view, const char *name) {
    size_t at = 0;
    if (++view->examined > BRIDGE_LOG_LIST_LIMIT || !view->limit || view->limit > BRIDGE_LOG_VIEW_LIMIT) return -1;
    if (!bridge_log_name_ok(name)) return 0;
    while (at < view->count && strcmp(view->names[at], name) > 0) ++at;
    if (at >= view->limit || (at < view->count && strcmp(view->names[at], name) == 0)) return 0;
    if (view->count < view->limit) view->count++;
    memmove(view->names + at + 1, view->names + at, (view->count - at - 1) * BRIDGE_LOG_NAME_CAP);
    memcpy(view->names[at], name, BRIDGE_LOG_NAME_CAP);
    return 0;
}
