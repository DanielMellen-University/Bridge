#include "trash_recovery.h"
#include "trash_native.h"
#include "two_way_native.h"
#include "two_way_digest.h"
#include "atomic_path.h"
#include "atomic_write.h"
#include "log_codec.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct recovery {
    const char *root, *original, *payload_path, *bytes, *receipt_path, *description;
    size_t length, description_length;
};

static unsigned char ascii_lower(unsigned char ch) {
    return ch >= 'A' && ch <= 'Z' ? (unsigned char)(ch - 'A' + 'a') : ch;
}

static int part_starts(const char *part, const char *literal, size_t n) {
    for (size_t i = 0; i < n; ++i)
        if (ascii_lower((unsigned char)part[i]) != (unsigned char)literal[i]) return 0;
    return 1;
}

static int original_ok(const char *relative) {
#if defined(_WIN32)
    if (!bridge_atomic_relative(relative, 1)) return 0;
#else
    if (!bridge_atomic_relative(relative, 0)) return 0;
#endif
    const char *component = relative;
    for (;;) {
        const char *slash = strchr(component, '/');
        size_t n = slash ? (size_t)(slash - component) : strlen(component);
        if (component == relative && n == 7 && part_starts(component, ".bridge", 7)) return 0;
        const size_t prefix = sizeof BRIDGE_STAGE_PREFIX - 1;
        if (n == prefix + 16 && part_starts(component, BRIDGE_STAGE_PREFIX, prefix)) {
            int reserved = 1;
            for (size_t i = prefix; i < n; ++i)
                if (!strchr("0123456789abcdef", ascii_lower((unsigned char)component[i]))) reserved = 0;
            if (reserved) return 0;
        }
        if (!slash) return 1;
        component = slash + 1;
    }
}

static int valid_receipt(const char *original, const struct recovery *proof) {
    char path[BRIDGE_LOG_ESCAPE_BYTES + 1];
    char digest[BRIDGE_DIGEST_HEX_LENGTH + 1] = "-";
    char expected[BRIDGE_TRASH_RECEIPT_LIMIT];
    if (!original_ok(original) || proof->length > BRIDGE_TW_FILE_LIMIT ||
        proof->description_length >= sizeof expected ||
        bridge_log_escape(original, strlen(original), path) == SIZE_MAX) return 0;
    if (proof->bytes && bridge_digest_hex(proof->bytes, proof->length, digest) != 0) return 0;
    const int n = snprintf(expected, sizeof expected, "bridge-trash 1\nkind %s\npath %s\nsize %zu\nsha256 %s\n",
                           proof->bytes ? "file" : "dir", path, proof->length, digest);
    return n > 0 && (size_t)n < sizeof expected && (size_t)n == proof->description_length &&
           !memcmp(expected, proof->description, (size_t)n);
}

static int same_private_file(const char *root, const char *path, const char *expected, size_t length) {
    char *found;
    size_t found_length;
    if (bridge_tw_read(root, path, 1, &found, &found_length) != 0) return 0;
    const int same = found_length == length && !memcmp(found, expected, length);
    free(found);
    return same;
}

static int check_recovery(void *cookie) {
    const struct recovery *proof = cookie;
    return bridge_trash_private(proof->root, 0) == 1 &&
           same_private_file(proof->root, proof->receipt_path, proof->description, proof->description_length) &&
           (!proof->bytes || same_private_file(proof->root, proof->payload_path, proof->bytes, proof->length));
}

static int release_checked(void *cookie) {
    struct recovery *proof = cookie;
    return bridge_tw_remove_checked(proof->root, proof->original, proof->bytes, proof->length,
                                    check_recovery, proof);
}

int bridge_trash_release(const char *root, const char *original, const char *payload_path,
                         const char *bytes, size_t length, const char *receipt_path,
                         const char *description, size_t description_length) {
    struct recovery proof = {root, original, payload_path, bytes, receipt_path, description, length, description_length};
    if (!root || !*root || !original || !receipt_path || !description ||
        bridge_trash_path_kind(receipt_path) != BRIDGE_TRASH_RECEIPT ||
        (bytes ? (!payload_path || !bridge_trash_same_attempt(receipt_path, payload_path)) : (length || payload_path)) ||
        !valid_receipt(original, &proof)) return BRIDGE_WRITE_ARCHIVE;
#if defined(_WIN32)
    return bridge_trash_hold_windows(root, receipt_path, payload_path, release_checked, &proof);
#else
    return release_checked(&proof);
#endif
}
