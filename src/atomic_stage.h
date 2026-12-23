#ifndef BRIDGE_ATOMIC_STAGE_H
#define BRIDGE_ATOMIC_STAGE_H
#include "atomic_path.h"

#if defined(BRIDGE_POSIX_MODES)
struct bridge_stage {
    int fd;
    char name[BRIDGE_STAGE_CAP];
};

int bridge_stage_open(int parent, uint64_t seed, struct bridge_stage *stage);
void bridge_stage_close(int parent, struct bridge_stage *stage);
#endif
#endif
