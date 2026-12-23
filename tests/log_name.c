#include "log_name.h"
#include <stdio.h>
#include <string.h>

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "log name: %s\n", #test); return 1; } } while (0)
#define ONE "20261223T125409.001000000Z-0000000000000001.entry"
#define TWO "20261223T125409.001000000Z-0000000000000002.entry"
#define THREE "20261223T125409.002000000Z-0000000000000001.entry"

int main(void) {
    struct bridge_log_selection view = {0};
    CHECK(bridge_log_time_ok("2024-02-29T23:59:59Z", 20));
    CHECK(!bridge_log_time_ok("2026-02-29T23:59:59Z", 20));
    CHECK(!bridge_log_time_ok("2000-01-01T24:00:00Z", 20));
    CHECK(bridge_log_name_ok(ONE));
    CHECK(!bridge_log_name_ok("20261223T125409.001000000Z-000000000000000g.entry"));
    CHECK(!bridge_log_name_ok(".bridge-stage-0000000000000000"));
    view.limit = 2;
    CHECK(bridge_log_select(&view, ONE) == 0);
    CHECK(bridge_log_select(&view, THREE) == 0);
    CHECK(bridge_log_select(&view, "ignored") == 0);
    CHECK(bridge_log_select(&view, TWO) == 0);
    CHECK(bridge_log_select(&view, THREE) == 0);
    CHECK(view.count == 2 && view.examined == 5 && strcmp(view.names[0], THREE) == 0 &&
          strcmp(view.names[1], TWO) == 0);
    view.examined = BRIDGE_LOG_LIST_LIMIT;
    CHECK(bridge_log_select(&view, ONE) == -1);
    return 0;
}
