#include "log_record.h"
#include "log_codec.h"
#include "log_name.h"
#include <string.h>

struct line { const char *text; size_t size; };

static int next(struct line *line, const char **at, const char *end) {
    const char *newline = memchr(*at, '\n', (size_t)(end - *at));
    if (!newline) return 0;
    line->text = *at;
    line->size = (size_t)(newline - *at);
    *at = newline + 1;
    return 1;
}

static int matches(struct line line, const char *s) {
    size_t n = strlen(s);
    return n == line.size && memcmp(s, line.text, n) == 0;
}

static int consume(struct line *line, const char *prefix) {
    size_t n = strlen(prefix);
    if (line->size < n || memcmp(line->text, prefix, n) != 0) return 0;
    line->text += n;
    line->size -= n;
    return 1;
}

static int counted(struct line count, size_t expected) {
    size_t value = 0;
    if (!count.size || count.size > 4 || (count.size > 1 && count.text[0] == '0')) return 0;
    for (size_t i = 0; i < count.size; ++i) {
        if (count.text[i] < '0' || count.text[i] > '9') return 0;
        value = value * 10 + (size_t)(count.text[i] - '0');
    }
    return value == expected;
}

int bridge_log_record_ok(const char *bytes, size_t size) {
    const char *at = bytes, *end;
    struct line l;
    size_t count = 0;
    if (!size || size > BRIDGE_LOG_ENTRY_BYTES) return 0;
    end = bytes + size;
    if (!next(&l, &at, end) || !matches(l, "bridge-sync-log 1")) return 0;
    if (!next(&l, &at, end) || !consume(&l, "time ") || !bridge_log_time_ok(l.text, l.size)) return 0;
    if (!next(&l, &at, end) || !consume(&l, "source ") || !bridge_log_safe_field(l.text, l.size)) return 0;
    if (!next(&l, &at, end) || !consume(&l, "destination ") || !bridge_log_safe_field(l.text, l.size)) return 0;
    if (!next(&l, &at, end)) return 0;
    int two_way = matches(l, "mode two-way");
    int conflicts = matches(l, "mode two-way-conflicts");
    int undo = matches(l, "mode undo");
    if (!(two_way || conflicts || undo || matches(l, "mode content") || matches(l, "mode permissions"))) return 0;
    if (!next(&l, &at, end)) return 0;
    if (undo) {
        if (!(matches(l, "outcome undone") || matches(l, "outcome incomplete") ||
              matches(l, "outcome verify-error") || matches(l, "outcome baseline-error"))) return 0;
    } else if (conflicts) {
        if (!(matches(l, "outcome conflict-kept") || matches(l, "outcome incomplete") ||
              matches(l, "outcome verify-error"))) return 0;
    } else if (!(matches(l, "outcome complete") || matches(l, "outcome incomplete") ||
                 matches(l, "outcome verify-error") || matches(l, "outcome baseline-error") ||
                 matches(l, "outcome baseline-uncertain"))) return 0;
    while (next(&l, &at, end)) {
        if (consume(&l, "end ")) return at == end && counted(l, count);
        if (!consume(&l, "change ") || ++count > BRIDGE_LOG_ACTION_LIMIT) return 0;
        if (undo) {
            if (!consume(&l, "restore-left ") && !consume(&l, "restore-right ") &&
                !consume(&l, "retire-left ") && !consume(&l, "retire-right ")) return 0;
        } else if (conflicts) {
            if (!consume(&l, "archive-left ") && !consume(&l, "archive-right ")) return 0;
        } else if (two_way) {
            if (!consume(&l, "to-left ") && !consume(&l, "to-right ") &&
                !consume(&l, "remove-left ") && !consume(&l, "remove-right ")) return 0;
        } else if (!consume(&l, "copy ") && !consume(&l, "update ") && !consume(&l, "mkdir ") &&
                   !consume(&l, "chmod ") && !consume(&l, "create-root ")) return 0;
        if (!bridge_log_safe_field(l.text, l.size)) return 0;
    }
    return 0;
}
