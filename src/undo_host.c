#include "relic.h"
#include "atomic_write.h"
#include "undo_native.h"
#include "two_way_native.h"
#include "trash_recovery.h"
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
    if (bytes->len > ((kind == BRIDGE_UNDO_POINTER || kind == BRIDGE_UNDO_CLAIM) ? 1024u : BRIDGE_TW_FILE_LIMIT))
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

struct baseline_escrow {
    const char *root, *baseline, *escrow, *expected;
    size_t length;
};

static int check_escrow(void *cookie) {
    const struct baseline_escrow *state = cookie;
    char *contents;
    size_t length;
    if (bridge_undo_private(state->root, 0) != 1 ||
        bridge_tw_read(state->root, state->escrow, 1, &contents, &length) != 0) return 0;
    const int same = length == state->length && !memcmp(contents, state->expected, length);
    free(contents);
    return same;
}

static int retire_exact_baseline(void *cookie) {
    struct baseline_escrow *state = cookie;
    return bridge_tw_remove_checked(state->root, state->baseline, state->expected, state->length, check_escrow, state);
}

/* A first saved sync may have created its record. Retiring that
 * metadata needs the exact escrowed post-record, never an arbitrary path. */
int bridge_undo_host_retire_baseline(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = args_list(args, 4);
    const char *root, *baseline, *escrow;
    if (!list || !(root = path(list->items[0])) || !(baseline = path(list->items[1])) ||
        !(escrow = path(list->items[2])) || list->items[3].k != RL_STR ||
        (strcmp(baseline, ".bridge/last-sync.txt") && strcmp(baseline, ".bridge/log/two-way-last-sync.txt")) ||
        bridge_undo_path_kind(escrow) != BRIDGE_UNDO_BASELINE_AFTER)
        return rl_fail(cx, "undo can retire only its exact escrowed last-sync metadata");
    const rl_str *expected = (const rl_str *)list->items[3].u.o;
    if (expected->len > BRIDGE_TW_FILE_LIMIT)
        return rl_fail(cx, "post-sync baseline exceeds the recovery limit");
    struct baseline_escrow state = {root, baseline, escrow, expected->data, expected->len};
#if defined(_WIN32)
    const int result = bridge_trash_hold_windows(root, escrow, NULL, retire_exact_baseline, &state);
#else
    const int result = retire_exact_baseline(&state);
#endif
    if (result == BRIDGE_WRITE_OK) return label(out, "ok");
    if (result == BRIDGE_WRITE_DURABILITY_UNKNOWN) return label(out, "removed-uncertain");
    return rl_fail(cx, "current last-sync metadata was changed, unsafe or no longer escrowed");
}
