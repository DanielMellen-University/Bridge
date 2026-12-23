#include "log_clock.h"
#include <string.h>

int main(void) {
    struct bridge_log_stamp first, second;
    return bridge_log_clock(&first) != 0 || bridge_log_clock(&second) != 0 ||
           !bridge_log_time_ok(first.time, strlen(first.time)) || !bridge_log_name_ok(second.name) ||
           strcmp(first.name, second.name) == 0;
}
