#ifndef BRIDGE_ATOMIC_PATH_H
#define BRIDGE_ATOMIC_PATH_H
#include <stddef.h>
#include <stdint.h>

#define BRIDGE_STAGE_PREFIX ".bridge-stage-"
#define BRIDGE_STAGE_CAP (sizeof BRIDGE_STAGE_PREFIX + 16)

int bridge_atomic_relative(const char *path, int windows);
void bridge_stage_name(char name[BRIDGE_STAGE_CAP], uint64_t value);
#endif
