#include "atomic_path.h"
#include <stdio.h>
#include <string.h>

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "atomic path: %s\n", #test); return 1; } } while (0)

int main(void) {
    char name[BRIDGE_STAGE_CAP];
    CHECK(bridge_atomic_relative("folder/space dir/file.txt", 1));
    CHECK(bridge_atomic_relative(".bridge/last-sync.txt", 1));
    CHECK(bridge_atomic_relative("foo\\bar:note", 0));
    CHECK(!bridge_atomic_relative("foo\\bar:note", 1));
    CHECK(!bridge_atomic_relative("/absolute", 0));
    CHECK(!bridge_atomic_relative("parent//child", 0));
    CHECK(!bridge_atomic_relative("one/../else", 1));
    CHECK(!bridge_atomic_relative("one/.", 0));
    CHECK(!bridge_atomic_relative("one/", 0));
    CHECK(!bridge_atomic_relative("C:/absolute", 1));
    CHECK(!bridge_atomic_relative("one/CON.txt", 1));
    CHECK(!bridge_atomic_relative("one/Lpt9", 1));
    CHECK(!bridge_atomic_relative("one/aux .txt", 1));
    CHECK(!bridge_atomic_relative("one/file. ", 1));
    CHECK(!bridge_atomic_relative("one/file:stream", 1));
    CHECK(bridge_atomic_relative("one/COM10.txt", 1));
    bridge_stage_name(name, UINT64_C(0x0123456789abcdef));
    CHECK(strcmp(name, ".bridge-stage-0123456789abcdef") == 0);
    bridge_stage_name(name, 0);
    CHECK(strcmp(name, ".bridge-stage-0000000000000000") == 0);
    return 0;
}
