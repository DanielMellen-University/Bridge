/* Bridge's narrow native extension, without modifying the pinned Relic. */
#undef rl_builtin
#include "relic.h"
#include <string.h>

int bridge_builtin(const char *name, rl_value *out);

static int named(rl_value v, const char *name) {
    const rl_str *s;
    if (v.k != RL_STR) return 0;
    s = (const rl_str *)v.u.o;
    return s->len == strlen(name) && memcmp(s->data, name, s->len) == 0;
}

static int bridge_host_call(rl_ctx *cx, rl_fun *self, int argc,
                            const rl_value *argv, rl_value *out) {
    rl_value fallback;
    int status;
    (void)self;
    if (argc == 2 && named(argv[0], "bridge_permissions_supported")) {
        if (argv[1].k != RL_LIST || ((const rl_list *)argv[1].u.o)->n != 0)
            return rl_fail(cx, "bridge permissions capability takes no arguments");
#if defined(BRIDGE_POSIX_MODES)
        *out = rl_bool(1);
#else
        *out = rl_bool(0);
#endif
        return RL_OK;
    }
    if (!rl_builtin("host_call", &fallback))
        return rl_fail(cx, "Relic host_call is unavailable");
    status = rl_call(cx, fallback, argc, argv, out);
    rl_release(fallback);
    return status;
}

int bridge_builtin(const char *name, rl_value *out) {
    if (strcmp(name, "host_call") == 0) {
        *out = rl_fun_new(name, bridge_host_call, 2, NULL);
        return 1;
    }
    return rl_builtin(name, out);
}
