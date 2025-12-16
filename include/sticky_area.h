#ifndef __STICKY_AREA_H__
#define __STICKY_AREA_H__

#include "entity.h"

// Data for a sticky area
typedef struct {
    float spawn_time;
    float duration;
    float rise_height;
    int   active;
    float vx;
    float vy;
} StickyAreaData;

// Spawns a sticky area at a random position/size
void sticky_area_spawn_random();

// Call every frame to update all sticky areas
void sticky_area_think(Entity* self);

#endif
