#include "log_record.h"
#include <stdio.h>
#include <string.h>

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "log record: %s\n", #test); return 1; } } while (0)
#define HEAD "bridge-sync-log 1\ntime 2026-12-23T12:54:09Z\nsource local source\ndestination local dest\nmode content\n"
#define CONFLICT "bridge-sync-log 1\ntime 2026-12-23T12:54:09Z\nsource left\ndestination right\nmode two-way-conflicts\n"
static int valid(const char *s) { return bridge_log_record_ok(s, strlen(s)); }

int main(void) {
    CHECK(valid(HEAD "outcome complete\nchange copy folder/a\\x0a.txt\nend 1\n"));
    CHECK(valid(HEAD "outcome incomplete\nchange mkdir folder\nend 1\n"));
    CHECK(valid(HEAD "outcome baseline-uncertain\nend 0\n"));
    CHECK(!valid(HEAD "outcome complete\nchange copy file.txt\n"));
    CHECK(!valid(HEAD "outcome complete\nchange copy file.txt\nend 0\n"));
    CHECK(!valid(HEAD "outcome complete\nchange delete file.txt\nend 1\n"));
    CHECK(!valid(HEAD "outcome complete\nchange copy \x1b" "[m\nend 1\n"));
    CHECK(!valid(HEAD "outcome complete\nend 0\nextra\n"));
    CHECK(valid(CONFLICT "outcome conflict-kept\nchange archive-left folder/a.txt\nchange archive-right folder/a.txt\nend 2\n"));
    CHECK(valid(CONFLICT "outcome incomplete\nchange archive-left file.txt\nend 1\n"));
    CHECK(!valid(CONFLICT "outcome complete\nchange archive-left file.txt\nend 1\n"));
    CHECK(!valid(CONFLICT "outcome conflict-kept\nchange remove-left file.txt\nend 1\n"));
    CHECK(!valid(HEAD "outcome conflict-kept\nchange archive-left file.txt\nend 1\n"));
    return 0;
}
