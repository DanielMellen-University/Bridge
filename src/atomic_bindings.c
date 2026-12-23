#include "relic.h"
#include "atomic_write.h"
#include "conflict_vault.h"
#include "trash_native.h"
#include "two_way_native.h"
#include <string.h>
#if defined(BRIDGE_TEST_ATOMIC_ABORT)
#include <stdlib.h>
#endif

static const rl_list *arguments(rl_value args, size_t count) {
    const rl_list *list;
    if (args.k != RL_LIST) return NULL;
    list = (const rl_list *)args.u.o;
    return list->n == count ? list : NULL;
}

static const char *path(rl_value value) {
    const rl_str *text;
    if (value.k != RL_STR) return NULL;
    text = (const rl_str *)value.u.o;
    return text->len && !memchr(text->data, 0, text->len) ? text->data : NULL;
}

int bridge_atomic_host_mkdir(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = arguments(args, 2);
    const char *root, *relative;
    if (!list || !(root = path(list->items[0])) || !(relative = path(list->items[1])))
        return rl_fail(cx, "atomic directory creation expects root and relative path");
    if (bridge_atomic_mkdir(root, relative) != 0)
        return rl_fail(cx, "cannot safely create destination folder");
    *out = rl_none();
    return RL_OK;
}

#if defined(BRIDGE_TEST_ATOMIC_ABORT)
/* Only the standalone CTest fixture can stop itself at this hook. */
static const char *publication_scope(void *cookie) {
    const int mode = *(const int *)cookie;
    if (mode == 2) return "conflict";
    if (mode == 3) return "trash-receipt";
    if (mode == 4) return "trash-payload";
    return mode ? "record" : "data";
}

static int confirm_publish_directory(void *cookie) {
    const char *selected = getenv("BRIDGE_TEST_DURABILITY_UNCERTAIN");
    const char *scope = publication_scope(cookie);
    return !selected || strcmp(selected, scope) != 0;
}

static void stop_at_phase(const char *phase, void *cookie) {
    const char *selected = getenv("BRIDGE_TEST_INTERRUPT");
    const char *scope = publication_scope(cookie);
    const size_t len = strlen(scope);
    if (selected && strncmp(selected, scope, len) == 0 && selected[len] == '-' &&
        strcmp(selected + len + 1, phase) == 0)
        _Exit(97);
}
#endif

static int host_write(rl_ctx *cx, rl_value args, rl_value *out, int checked) {
    const rl_list *list = arguments(args, checked ? 7 : 6);
    const char *root, *relative;
    const rl_str *bytes;
    struct bridge_write_options options = {-1, 0, NULL, NULL, NULL, 0, NULL, 0};
    int result;
    const char *label;
    if (!list || !(root = path(list->items[0])) || !(relative = path(list->items[1])) ||
        list->items[2].k != RL_STR || list->items[3].k != RL_INT ||
        list->items[3].u.i < -1 || list->items[3].u.i > 0777 ||
        list->items[4].k != RL_BOOL || list->items[5].k != RL_BOOL)
        return rl_fail(cx, "atomic write expects root, relative path, bytes, ordinary mode and flags");
    bytes = (const rl_str *)list->items[2].u.o;
    options.mode = (int)list->items[3].u.i;
    options.fresh = list->items[4].u.b;
    if (checked) {
        options.owner_private = list->items[5].u.b;
        rl_value before = list->items[6];
        if (!options.fresh && before.k == RL_STR) {
            const rl_str *expected = (const rl_str *)before.u.o;
            options.expected = expected->data;
            options.expected_length = expected->len;
        } else if (!options.fresh || before.k != RL_NONE) {
            return rl_fail(cx, "checked write needs prior bytes for updates or none for new paths");
        }
    }
#if defined(BRIDGE_TEST_ATOMIC_ABORT)
    int is_record = list->items[5].u.b;
    options.checkpoint = stop_at_phase;
    options.cookie = &is_record;
    options.confirm_directory = confirm_publish_directory;
#endif
    result = bridge_atomic_write(root, relative, bytes->data, bytes->len, &options);
    if (result == BRIDGE_WRITE_OK) label = "ok";
    else if (result == BRIDGE_WRITE_DURABILITY_UNKNOWN) label = "published-uncertain";
    else if (result == BRIDGE_WRITE_CHANGED) label = "changed";
    else if (result == BRIDGE_WRITE_METADATA) label = "unsupported-metadata";
    else return rl_fail(cx, "cannot safely publish destination bytes");
    *out = rl_str_new(label, strlen(label));
    return RL_OK;
}

int bridge_atomic_host_write(rl_ctx *cx, rl_value args, rl_value *out) {
    return host_write(cx, args, out, 0);
}

int bridge_atomic_host_checked_write(rl_ctx *cx, rl_value args, rl_value *out) {
    return host_write(cx, args, out, 1);
}

int bridge_atomic_host_conflict_write(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = arguments(args, 3);
    const char *root, *relative, *label;
    struct bridge_write_options opts = {
#if defined(BRIDGE_POSIX_MODES)
        0600,
#else
        -1,
#endif
        1, NULL, NULL, NULL, BRIDGE_CONFLICT_PRIVATE_WRITE, NULL, 0
    };
    if (!list || !(root = path(list->items[0])) || !(relative = path(list->items[1])) ||
        list->items[2].k != RL_STR || !bridge_conflict_path_ok(relative))
        return rl_fail(cx, "conflict publication expects root, generated archive path and bytes");
    const rl_str *bytes = (const rl_str *)list->items[2].u.o;
    if (bytes->len > BRIDGE_TW_FILE_LIMIT)
        return rl_fail(cx, "conflict archive exceeds the bounded file size");
#if defined(BRIDGE_TEST_ATOMIC_ABORT)
    int scope = 2;
    opts.checkpoint = stop_at_phase;
    opts.cookie = &scope;
    opts.confirm_directory = confirm_publish_directory;
#endif
    const int result = bridge_atomic_write(root, relative, bytes->data, bytes->len, &opts);
    if (result == BRIDGE_WRITE_OK) label = "ok";
    else if (result == BRIDGE_WRITE_DURABILITY_UNKNOWN) label = "published-uncertain";
    else if (result == BRIDGE_WRITE_METADATA) label = "unsupported-metadata";
    else return rl_fail(cx, "cannot exclusively publish a protected conflict copy");
    *out = rl_str_new(label, strlen(label));
    return RL_OK;
}

int bridge_atomic_host_trash_write(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = arguments(args, 3);
    const char *root, *relative;
    struct bridge_write_options opts = {
#if defined(BRIDGE_POSIX_MODES)
        0600,
#else
        -1,
#endif
        1, NULL, NULL, NULL, BRIDGE_TRASH_PRIVATE_WRITE, NULL, 0
    };
    if (!list || !(root = path(list->items[0])) || !(relative = path(list->items[1])) ||
        list->items[2].k != RL_STR)
        return rl_fail(cx, "trash publication expects root, generated recovery path and bytes");
    int kind = bridge_trash_path_kind(relative);
    const rl_str *bytes = (const rl_str *)list->items[2].u.o;
    if (!kind || bytes->len > (kind == BRIDGE_TRASH_RECEIPT ? BRIDGE_TRASH_RECEIPT_LIMIT : BRIDGE_TW_FILE_LIMIT))
        return rl_fail(cx, "trash recovery path or size is invalid");
#if defined(BRIDGE_TEST_ATOMIC_ABORT)
    int scope = kind == BRIDGE_TRASH_RECEIPT ? 3 : 4;
    opts.checkpoint = stop_at_phase;
    opts.cookie = &scope;
    opts.confirm_directory = confirm_publish_directory;
#endif
    int result = bridge_atomic_write(root, relative, bytes->data, bytes->len, &opts);
    const char *label;
    if (result == BRIDGE_WRITE_OK) label = "ok";
    else if (result == BRIDGE_WRITE_DURABILITY_UNKNOWN) label = "published-uncertain";
    else if (result == BRIDGE_WRITE_METADATA) label = "unsupported-metadata";
    else return rl_fail(cx, "cannot exclusively publish a protected trash entry");
    *out = rl_str_new(label, strlen(label));
    return RL_OK;
}

int bridge_atomic_host_kind(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = arguments(args, 2);
    const char *root, *relative;
    static const char *const kinds[] = {"unsafe", "missing", "file", "dir"};
    const char *name;
    if (!list || !(root = path(list->items[0])) || !(relative = path(list->items[1])))
        return rl_fail(cx, "atomic path inspection expects root and relative path");
    name = kinds[bridge_atomic_kind(root, relative) + 1];
    *out = rl_str_new(name, strlen(name));
    return RL_OK;
}
