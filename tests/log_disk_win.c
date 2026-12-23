#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <aclapi.h>
#include "atomic_write.h"
#include "log_local.h"
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#define CHECK(test) do { if (!(test)) { fprintf(stderr, "Windows log disk: %s (%lu)\n", #test, GetLastError()); return 1; } } while (0)

int main(int argc, char **argv) {
    const char name[] = "20261223T125409.001000000Z-0000000000000001.entry";
    const char body[] = "bridge-sync-log 1\ntime 2026-12-23T12:54:09Z\nsource a\ndestination b\nmode content\noutcome complete\nend 0\n";
    wchar_t root[MAX_PATH], entry[MAX_PATH];
    char output[sizeof body];
    size_t size;
    struct bridge_log_selection view = {0};
    CHECK(argc == 2 && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, argv[1], -1, root, MAX_PATH));
    CHECK(bridge_log_private(argv[1], 0) == 0);
    CHECK(bridge_log_append(argv[1], name, body, sizeof body - 1) == BRIDGE_WRITE_OK);
    CHECK(bridge_log_private(argv[1], 0) == 1);
    CHECK(bridge_log_append(argv[1], name, body, sizeof body - 1) != BRIDGE_WRITE_OK);
    CHECK(bridge_log_read(argv[1], name, output, sizeof output, &size) == 0 &&
          size == sizeof body - 1 && memcmp(output, body, size) == 0);
    view.limit = 1;
    CHECK(bridge_log_find(argv[1], &view) == 0 && view.count == 1 && strcmp(view.names[0], name) == 0);
    CHECK(swprintf(entry, MAX_PATH, L"%ls\\.bridge\\log\\20261223T125409.001000000Z-0000000000000001.entry", root) > 0);
    /* Only on this disposable synthetic file: an unrestricted DACL must be
     * rejected by the journal reader, not treated as trustworthy history. */
    CHECK(SetNamedSecurityInfoW(entry, SE_FILE_OBJECT,
          DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, NULL, NULL, NULL, NULL) == ERROR_SUCCESS);
    CHECK(bridge_log_read(argv[1], name, output, sizeof output, &size) != 0);
    return 0;
}
