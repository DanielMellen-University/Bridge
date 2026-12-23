#include "relic.h"
#include "atomic_write.h"
#include "log_clock.h"
#include "log_codec.h"
#include "log_local.h"
#include "log_record.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static const rl_list *arguments(rl_value args, size_t count) {
    if (args.k != RL_LIST) return NULL;
    const rl_list *list = (const rl_list *)args.u.o;
    return list->n == count ? list : NULL;
}

static const rl_str *string(rl_value raw) {
    return raw.k == RL_STR ? (const rl_str *)raw.u.o : NULL;
}

static const char *path(rl_value raw) {
    const rl_str *s = string(raw);
    return s && s->len && !memchr(s->data, 0, s->len) ? s->data : NULL;
}

static void field(rl_value map, const char *key, const char *value) {
    rl_value k = rl_str_new(key, strlen(key)), v = rl_str_new(value, strlen(value));
    rl_map_set((rl_map *)map.u.o, (rl_str *)k.u.o, v);
    rl_release(k);
    rl_release(v);
}

int bridge_log_host_escape(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = arguments(args, 1);
    const rl_str *source;
    char escaped[BRIDGE_LOG_ESCAPE_BYTES + 1];
    if (!list || !(source = string(list->items[0]))) return rl_fail(cx, "sync log expects a text field");
    size_t length = bridge_log_escape(source->data, source->len, escaped);
    if (length == SIZE_MAX) return rl_fail(cx, "sync log field is empty or exceeds the entry limit");
    *out = rl_str_new(escaped, length);
    return RL_OK;
}

int bridge_log_host_stamp(rl_ctx *cx, rl_value args, rl_value *out) {
    struct bridge_log_stamp stamp;
    if (!arguments(args, 0) || bridge_log_clock(&stamp) != 0)
        return rl_fail(cx, "cannot get UTC time for the sync log");
    *out = rl_map_new();
    field(*out, "time", stamp.time);
    field(*out, "entry", stamp.name);
    return RL_OK;
}

int bridge_log_host_status(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = arguments(args, 1);
    const char *root, *label;
    int state;
    if (!list || !(root = path(list->items[0]))) return rl_fail(cx, "sync log needs a destination folder");
    state = bridge_log_private(root, 0);
    label = state == 1 ? "private" : state == 0 ? "missing" : "unsafe";
    *out = rl_str_new(label, strlen(label));
    return RL_OK;
}

int bridge_log_host_append(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = arguments(args, 3);
    const char *root, *entry, *label;
    const rl_str *body;
    if (!list || !(root = path(list->items[0])) || !(entry = path(list->items[1])) || !(body = string(list->items[2])))
        return rl_fail(cx, "sync log expects a destination, entry name, and operation text");
    int result = bridge_log_append(root, entry, body->data, body->len);
    if (result == BRIDGE_WRITE_OK) label = "ok";
    else if (result == BRIDGE_WRITE_DURABILITY_UNKNOWN) label = "published-uncertain";
    else if (result == BRIDGE_WRITE_METADATA) label = "private-metadata-unavailable";
    else return rl_fail(cx, "cannot append a complete sync log entry");
    *out = rl_str_new(label, strlen(label));
    return RL_OK;
}

int bridge_log_host_view(rl_ctx *cx, rl_value args, rl_value *out) {
    const rl_list *list = arguments(args, 2);
    const char *root;
    struct bridge_log_selection view = {0};
    size_t used = 0;
    char *joined;
    if (!list || !(root = path(list->items[0])) || list->items[1].k != RL_INT ||
        list->items[1].u.i < 1 || list->items[1].u.i > BRIDGE_LOG_VIEW_LIMIT)
        return rl_fail(cx, "sync log expects a destination and a limit of 1 to 100");
    view.limit = (size_t)list->items[1].u.i;
    if (bridge_log_find(root, &view) != 0)
        return rl_fail(cx, "cannot inspect the private sync log or its directory exceeds the scan limit");
    if (!view.count) {
        *out = rl_str_new("", 0);
        return RL_OK;
    }
    joined = malloc(BRIDGE_LOG_VIEW_BYTES);
    if (!joined) return rl_fail(cx, "could not allocate a bounded sync log view");
    for (size_t i = 0; i < view.count; ++i) {
        size_t written = 0, limit = BRIDGE_LOG_VIEW_BYTES - used;
        if (limit > BRIDGE_LOG_ENTRY_BYTES) limit = BRIDGE_LOG_ENTRY_BYTES;
        if (bridge_log_read(root, view.names[i], joined + used, limit, &written) != 0 ||
            !bridge_log_record_ok(joined + used, written)) {
            free(joined);
            return rl_fail(cx, "sync log entry is unsafe, damaged or exceeds the view limit");
        }
        used += written;
    }
    *out = rl_str_new(joined, used);
    free(joined);
    return RL_OK;
}
