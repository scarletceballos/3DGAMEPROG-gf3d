#ifndef GUY_WANDER_H
#define GUY_WANDER_H
#include "entity.h"

typedef struct GuyWanderData_S {
    Uint32 wander_last_update;
} GuyWanderData;

void guy_wander_think(Entity* self);

#endif