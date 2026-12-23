#include "conflict_vault.h"
#include <stdio.h>
#include <string.h>

#define FIRST "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
#define SECOND "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
#define LEFT "left-" FIRST "-" SECOND ".copy"
#define RIGHT "right-" FIRST "-" SECOND ".copy"

int main(void) {
    char malformed[] = LEFT;
    if (!bridge_conflict_name_ok(LEFT) || !bridge_conflict_name_ok(RIGHT)) return 1;
    if (bridge_conflict_name_ok("../" LEFT) || bridge_conflict_name_ok("sub/" RIGHT) ||
        bridge_conflict_name_ok("Left-" FIRST "-" SECOND ".copy") ||
        bridge_conflict_name_ok("left-" FIRST "-" SECOND ".COPY")) return 2;
    malformed[5] = 'g';
    if (bridge_conflict_name_ok(malformed)) return 3;
    malformed[5] = '0';
    malformed[69] = ':';
    if (bridge_conflict_name_ok(malformed)) return 4;
    malformed[69] = '-';
    malformed[75] = '\\';
    if (bridge_conflict_name_ok(malformed)) return 5;
    return 0;
}
