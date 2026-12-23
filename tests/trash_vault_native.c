#include "trash_native.h"
#include "trash_recovery.h"
#include "two_way_digest.h"
#include <stdio.h>
#include "atomic_write.h"
#include "two_way_native.h"
#include <stdlib.h>
#include <string.h>

#define A BRIDGE_TRASH_PATH_PREFIX "20261223T123456.123456789Z-0123456789abcdef"
#define PAYLOAD A ".payload"
#define RECEIPT A ".path"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
struct held_files { const char *root, *receipt, *payload; };

static int write_is_blocked(const char *root, const char *relative) {
    char path[1024];
    const int n = snprintf(path, sizeof path, "%s/%s", root, relative);
    if (n <= 0 || (size_t)n >= sizeof path) return 0;
    HANDLE attempt = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (attempt == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_SHARING_VIOLATION;
    CloseHandle(attempt);
    return 0;
}

static int attempt_concurrent_write(void *cookie) {
    const struct held_files *files = cookie;
    return write_is_blocked(files->root, files->receipt) && write_is_blocked(files->root, files->payload);
}
#endif

int main(int argc, char **argv) {
    if (argc != 2) return 1;
    if (bridge_trash_private(argv[1], 0) != 0 || bridge_trash_private(argv[1], 1) != 1 ||
        bridge_trash_private(argv[1], 0) != 1) return 2;
    const struct bridge_write_options options = {
#if defined(_WIN32)
        -1,
#else
        0600,
#endif
        1, NULL, NULL, NULL, BRIDGE_TRASH_PRIVATE_WRITE, NULL, 0
    };
    if (bridge_atomic_write(argv[1], "ordinary", "wrong path", 10, &options) == BRIDGE_WRITE_OK) return 3;
    if (bridge_atomic_write(argv[1], PAYLOAD, "recovered", 9, &options) != BRIDGE_WRITE_OK) return 4;
    if (bridge_atomic_write(argv[1], RECEIPT, "path original", 13, &options) != BRIDGE_WRITE_OK) return 5;
    if (bridge_atomic_write(argv[1], PAYLOAD, "replacement", 11, &options) == BRIDGE_WRITE_OK) return 6;
    char *bytes;
    size_t n;
    if (bridge_tw_read(argv[1], PAYLOAD, 1, &bytes, &n) != 0) return 7;
    int correct = n == 9 && !memcmp(bytes, "recovered", n);
    free(bytes);
    if (!correct) return 8;
    if (!bridge_digest_supported()) return 0;
    char digest[BRIDGE_DIGEST_HEX_LENGTH + 1], description[256];
    const char *original = "original.txt", *bytes_to_keep = "recovered";
    if (bridge_digest_hex(bytes_to_keep, 9, digest) != 0) return 10;
    int count = snprintf(description, sizeof description, "bridge-trash 1\nkind file\npath original.txt\nsize 9\nsha256 %s\n", digest);
    if (count < 0 || (size_t)count >= sizeof description) return 11;
    struct bridge_write_options ordinary = options;
    ordinary.owner_private = 0;
    if (bridge_atomic_write(argv[1], original, bytes_to_keep, 9, &ordinary) != BRIDGE_WRITE_OK) return 12;
    if (bridge_trash_release(argv[1], original, PAYLOAD, bytes_to_keep, 9, RECEIPT,
                             description, (size_t)count) != BRIDGE_WRITE_ARCHIVE ||
        bridge_atomic_kind(argv[1], original) != 1) return 13;
    const char *receipt = BRIDGE_TRASH_PATH_PREFIX "20261223T123456.123456789Z-0123456789abcdee.path";
    const char *payload = BRIDGE_TRASH_PATH_PREFIX "20261223T123456.123456789Z-0123456789abcdee.payload";
    if (bridge_atomic_write(argv[1], receipt, description, (size_t)count, &options) != BRIDGE_WRITE_OK ||
        bridge_trash_release(argv[1], original, payload, bytes_to_keep, 9, receipt,
                             description, (size_t)count) != BRIDGE_WRITE_ARCHIVE ||
        bridge_atomic_kind(argv[1], original) != 1) return 14;
    if (bridge_atomic_write(argv[1], payload, bytes_to_keep, 9, &options) != BRIDGE_WRITE_OK) return 19;
#if defined(_WIN32)
    struct held_files held = {argv[1], receipt, payload};
    if (bridge_trash_hold_windows(argv[1], receipt, payload, attempt_concurrent_write, &held) != 1)
        return 20;
#endif
    if (bridge_trash_release(argv[1], original, payload, bytes_to_keep, 9, receipt,
                             description, (size_t)count) != BRIDGE_WRITE_OK ||
        bridge_atomic_kind(argv[1], original) != 0) return 15;
    if (bridge_atomic_write(argv[1], original, "changed!!", 9, &ordinary) != BRIDGE_WRITE_OK ||
        bridge_trash_release(argv[1], original, payload, bytes_to_keep, 9, receipt,
                             description, (size_t)count) != BRIDGE_WRITE_CHANGED ||
        bridge_atomic_kind(argv[1], original) != 1) return 16;
    if (bridge_tw_read(argv[1], original, 0, &bytes, &n) != 0) return 17;
    const int unchanged = n == 9 && !memcmp(bytes, "changed!!", n);
    free(bytes);
    if (!unchanged) return 18;
    return 0;
}
