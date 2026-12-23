#ifndef BRIDGE_LOG_CLOCK_H
#define BRIDGE_LOG_CLOCK_H
#include "log_name.h"

struct bridge_log_stamp {
    char time[BRIDGE_LOG_TIME_CAP];
    char name[BRIDGE_LOG_NAME_CAP];
};

int bridge_log_clock(struct bridge_log_stamp *stamp);
#endif
