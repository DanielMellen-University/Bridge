#include "relic.h"
#include "atomic_write.h"
#include "undo_native.h"
#include "two_way_native.h"
#include <stdlib.h>
#include <string.h>

static const rl_list *args_list(rl_value args, size_t n) {
    if (args.k != RL_LIST) return NULL;
    const rl_list *list = (const rl_list *)args.u.o;
    return list->n == n ? list : NULL;
}

static const char *path(rl_value value) {
    if (value.k != RL_STR) return NULL;
    const rl_str *s = (const rl_str *)value.u.o;
    return s->len && !memchr(s->data, 0, s->len) ? s->data : NULL;
}

static int label(rl_value *out, const char *result) {
    *out = rl_str_new(result, strlen(result));
    return RL_OK;
}

int bridge_undo_host_status(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = args_list(args, 2);
    const char *root;
    if (!list || !(root = path(list->items[0])) || list->items[1].k != RL_BOOL)
        return rl_fail(cx, "undo vault expects root and create flag");
    int status = bridge_undo_private(root, list->items[1].u.b);
    return label(out, status == 1 ? "private" : status == 0 ? "missing" : "unsafe");
}

int bridge_undo_host_identity(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = args_list(args, 3);
    const char *root, *relative;
    char id[BRIDGE_UNDO_ID_CAP];
    if (!list || !(root = path(list->items[0])) || !(relative = path(list->items[1])) ||
        list->items[2].k != RL_BOOL ||
        bridge_undo_identity(root, relative, list->items[2].u.b, id) != 0)
        return rl_fail(cx, "cannot get unchanged native identity for an ordinary undo path");
    return label(out, id);
}

int bridge_undo_host_write(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = args_list(args, 4);
    const char *root, *relative;
    struct bridge_write_options opts = {
#if defined(BRIDGE_POSIX_MODES)
        0600,
#else
        -1,
#endif
        1, NULL, NULL, NULL, BRIDGE_UNDO_PRIVATE_WRITE, NULL, 0
    };
    if (!list || !(root = path(list->items[0])) || !(relative = path(list->items[1])) ||
        list->items[2].k != RL_STR || (list->items[3].k != RL_NONE && list->items[3].k != RL_STR) ||
        !bridge_undo_path_kind(relative))
        return rl_fail(cx, "undo history publication expects a validated artifact and bytes");
    const rl_str *bytes = (const rl_str *)list->items[2].u.o;
    const int kind = bridge_undo_path_kind(relative);
    if (bytes->len > (kind == BRIDGE_UNDO_POINTER ? 1024u : BRIDGE_TW_FILE_LIMIT))
        return rl_fail(cx, "undo history artifact exceeds the byte limit");
    if (list->items[3].k == RL_STR) {
        const rl_str *before = (const rl_str *)list->items[3].u.o;
        if (kind != BRIDGE_UNDO_POINTER || before->len > 1024u)
            return rl_fail(cx, "only the small latest pointer may be replaced");
        opts.expected = before->data;
        opts.expected_length = before->len;
        opts.fresh = 0;
    }
    int result = bridge_atomic_write(root, relative, bytes->data, bytes->len, &opts);
    if (result == BRIDGE_WRITE_OK) return label(out, "ok");
    if (result == BRIDGE_WRITE_DURABILITY_UNKNOWN) return label(out, "published-uncertain");
    if (result == BRIDGE_WRITE_CHANGED) return label(out, "changed");
    return rl_fail(cx, "could not publish protected undo history without overwrite");
}
