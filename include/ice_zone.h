#ifndef __ICE_ZONE_H__
#define __ICE_ZONE_H__

#include "entity.h"
#include "map_manager.h"

// Spawn fixed ice zones at ICESPOT locations for the snow map
// Should be called once per gameplay session when loading MAP_SNOWGLOBE
void ice_zone_spawn_fixed_locations(MapType current_map, float floor_z);

#endif
