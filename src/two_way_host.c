#include "relic.h"
#include "atomic_write.h"
#include "conflict_vault.h"
#include "trash_native.h"
#include "trash_recovery.h"
#include "two_way_native.h"
#include "two_way_digest.h"
#include "log_local.h"
#include <stdlib.h>
#include <string.h>

static const rl_list *arguments(rl_value args, size_t count) {
    if (args.k != RL_LIST) return NULL;
    const rl_list *list = (const rl_list *)args.u.o;
    return list->n == count ? list : NULL;
}

static const char *path(rl_value value, int allow_empty) {
    if (value.k != RL_STR) return NULL;
    const rl_str *s = (const rl_str *)value.u.o;
    return (s->len || allow_empty) && !memchr(s->data, 0, s->len) ? s->data : NULL;
}

static void field(rl_value map, const char *key, const char *text) {
    rl_value k = rl_str_new(key, strlen(key)), v = rl_str_new(text, strlen(text));
    rl_map_set((rl_map *)map.u.o, (rl_str *)k.u.o, v);
    rl_release(k);
    rl_release(v);
}

int bridge_tw_host_pair(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = arguments(args, 2);
    const char *left, *right;
    struct bridge_root_pair pair;
    if (!list || !(left = path(list->items[0], 0)) || !(right = path(list->items[1], 0)))
        return rl_fail(cx, "two-way root check expects two local folder paths");
    if (!bridge_digest_supported())
        return rl_fail(cx, "two-way sync requires the system digest provider");
    if (bridge_tw_pair(left, right, &pair) != 0)
        return rl_fail(cx, "two-way roots must be distinct, existing, non-overlapping ordinary folders");
    *out = rl_map_new();
    field(*out, "left", pair.left);
    field(*out, "right", pair.right);
    return RL_OK;
}

int bridge_tw_host_digest(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = arguments(args, 1);
    char digest[BRIDGE_DIGEST_HEX_LENGTH + 1];
    if (!list || list->items[0].k != RL_STR) return rl_fail(cx, "digest expects bytes");
    const rl_str *bytes = (const rl_str *)list->items[0].u.o;
    if (bridge_digest_hex(bytes->data, bytes->len, digest) != 0)
        return rl_fail(cx, "could not compute the content digest");
    *out = rl_str_new(digest, BRIDGE_DIGEST_HEX_LENGTH);
    return RL_OK;
}

int bridge_tw_host_read(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = arguments(args, 3);
    const char *root, *relative;
    char *bytes;
    size_t length;
    if (!list || !(root = path(list->items[0], 0)) || !(relative = path(list->items[1], 0)) ||
        list->items[2].k != RL_BOOL) return rl_fail(cx, "two-way read expects root, relative path and privacy flag");
    if (bridge_tw_read(root, relative, list->items[2].u.b, &bytes, &length) != 0)
        return rl_fail(cx, "file changed, is protected or exceeds the bounded snapshot size");
    *out = rl_str_new(bytes, length);
    free(bytes);
    return RL_OK;
}

static int append_name(const char *name, void *context) {
    rl_list *out = context;
    rl_value value = rl_str_new(name, strlen(name));
    rl_list_push(out, value);
    rl_release(value);
    return 0;
}

int bridge_tw_host_list(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = arguments(args, 2);
    const char *root, *relative;
    if (!list || !(root = path(list->items[0], 0)) || !(relative = path(list->items[1], 1)))
        return rl_fail(cx, "two-way list expects root and relative directory");
    rl_value names = rl_list_new(16);
    if (bridge_tw_list(root, relative, append_name, names.u.o) != 0) {
        rl_release(names);
        return rl_fail(cx, "cannot safely enumerate the directory");
    }
    *out = names;
    return RL_OK;
}

int bridge_tw_host_prepare(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = arguments(args, 1);
    const char *root;
    if (!list || !(root = path(list->items[0], 0)) || bridge_log_private(root, 1) != 1)
        return rl_fail(cx, "cannot prepare private two-way sync metadata");
    *out = rl_none();
    return RL_OK;
}

int bridge_tw_host_remove(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = arguments(args, 3);
    const char *root, *relative, *label;
    const rl_str *bytes = NULL;
    if (!list || !(root = path(list->items[0], 0)) || !(relative = path(list->items[1], 0)) ||
        (list->items[2].k != RL_NONE && list->items[2].k != RL_STR))
        return rl_fail(cx, "two-way removal expects root, relative path and expected bytes or an empty-folder request");
    if (list->items[2].k == RL_STR) bytes = (const rl_str *)list->items[2].u.o;
    int result = bridge_tw_remove(root, relative, bytes ? bytes->data : NULL, bytes ? bytes->len : 0);
    if (result == BRIDGE_WRITE_OK) label = "ok";
    else if (result == BRIDGE_WRITE_CHANGED) label = "changed";
    else if (result == BRIDGE_WRITE_DURABILITY_UNKNOWN) label = "removed-uncertain";
    else if (result == BRIDGE_WRITE_RETENTION) label = "retained-in-private-stage";
    else return rl_fail(cx, "cannot safely remove the expected file or empty folder");
    *out = rl_str_new(label, strlen(label));
    return RL_OK;
}

int bridge_tw_host_size(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = arguments(args, 1);
    if (!list || list->items[0].k != RL_STR) return rl_fail(cx, "byte size expects bytes");
    const rl_str *bytes = (const rl_str *)list->items[0].u.o;
    *out = rl_int((long long)bytes->len);
    return RL_OK;
}

int bridge_tw_host_conflict_vault(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = arguments(args, 2);
    const char *root;
    if (!list || !(root = path(list->items[0], 0)) || list->items[1].k != RL_BOOL)
        return rl_fail(cx, "conflict vault expects root and a create flag");
    const int result = bridge_conflict_private(root, list->items[1].u.b);
    const char *status = result == 1 ? "private" : result == 0 ? "missing" : "unsafe";
    *out = rl_str_new(status, strlen(status));
    return RL_OK;
}

int bridge_tw_host_trash_vault(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = arguments(args, 2);
    const char *root;
    if (!list || !(root = path(list->items[0], 0)) || list->items[1].k != RL_BOOL)
        return rl_fail(cx, "trash vault expects root and a create flag");
    const int result = bridge_trash_private(root, list->items[1].u.b);
    const char *status = result == 1 ? "private" : result == 0 ? "missing" : "unsafe";
    *out = rl_str_new(status, strlen(status));
    return RL_OK;
}

int bridge_tw_host_trash_release(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = arguments(args, 6);
    const char *root, *original, *payload = NULL, *receipt, *label;
    const rl_str *bytes = NULL, *description;
    if (!list || !(root = path(list->items[0], 0)) || !(original = path(list->items[1], 0)) ||
        !(receipt = path(list->items[4], 0)) || list->items[5].k != RL_STR ||
        (list->items[3].k != RL_NONE && list->items[3].k != RL_STR))
        return rl_fail(cx, "trash retirement requires root, original path and matching protected recovery");
    if (list->items[3].k == RL_STR) {
        bytes = (const rl_str *)list->items[3].u.o;
        if (!(payload = path(list->items[2], 0)))
            return rl_fail(cx, "regular file retirement requires its matching payload path");
    } else if (list->items[2].k != RL_NONE) {
        return rl_fail(cx, "empty directory retirement requires only its receipt");
    }
    description = (const rl_str *)list->items[5].u.o;
    int result = bridge_trash_release(root, original, payload, bytes ? bytes->data : NULL,
                                      bytes ? bytes->len : 0, receipt, description->data, description->len);
    if (result == BRIDGE_WRITE_OK) label = "ok";
    else if (result == BRIDGE_WRITE_CHANGED) label = "changed";
    else if (result == BRIDGE_WRITE_ARCHIVE) label = "recovery-no-longer-verified";
    else if (result == BRIDGE_WRITE_DURABILITY_UNKNOWN) label = "removed-uncertain";
    else if (result == BRIDGE_WRITE_RETENTION) label = "retained-in-private-stage";
    else return rl_fail(cx, "cannot safely retire the expected file or empty directory");
    *out = rl_str_new(label, strlen(label));
    return RL_OK;
}
