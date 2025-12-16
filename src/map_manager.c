#include "map_manager.h"
#include "simple_logger.h"

// Map definitions
static MapDefinition map_definitions[MAP_COUNT] = {
    {
        .type = MAP_GRASSLAND,
        .name = "Cityland",
        .meshPath = "models/map/map.obj",
        .texturePath = "models/map/textures/CITYFLOOR.png",
        .bgmPath = "sounds/music/bgm.ogg",
        .scale = {2.55f, 2.55f, 3.0f},
        .position = {0.0f, 0.0f, 0.0f},
        .floor_offset = 0.0f,
        .use_highest_z_as_floor = 0,
        .floor_object_name = NULL,
        .skyboxMeshPath = "models/sky/sky.obj",
        .skyboxTexturePath = "models/sky/sky.png",
        .house_count = 12,
        .people_count = 15
    },
    {
        .type = MAP_SNOWGLOBE,
        .name = "Snowland",
        // Full snow globe mesh
        .meshPath = "models/snowmap/source/snowglobenew.obj",
        .texturePath = "images/default.png", // Temporary texture
        .bgmPath = "sounds/music/winterbgm.wav",
        .scale = {6.0f, 6.0f, 6.0f},
        .position = {0.0f, 0.0f, 0.0f},
        .floor_offset = 0.0f,
        .use_highest_z_as_floor = 0,
        .floor_object_name = NULL,
        .skyboxMeshPath = "models/sky/sky.obj",
        .skyboxTexturePath = "models/sky/sky.png",
        .house_count = 12,
        .people_count = 15
    },
    {
        .type = MAP_SKYLAND,
        .name = "Skyworld",
        .meshPath = "models/skyworld/skyworld.obj",
        .texturePath = "models/skyworld/floating_island/textures/Groundlush_baseColor.png",
        .bgmPath = NULL, // Placeholder: add skyworld BGM when available
        .scale = {3.0f, 3.0f, 3.0f},
        .position = {0.0f, 0.0f, 0.0f},
        .floor_offset = -0.2f,
        .use_highest_z_as_floor = 1,
        .floor_object_name = "Island",
        .skyboxMeshPath = "models/sky/sky.obj",
        .skyboxTexturePath = "models/sky/sky.png",
        .house_count = 12,
        .people_count = 15
    }
};

void map_manager_init() {
    slog("Map manager initialized with %d maps", MAP_COUNT);
    for (int i = 0; i < MAP_COUNT; i++) {
        slog("  [%d] %s - %s", i, map_definitions[i].name, map_definitions[i].meshPath);
    }
}

const MapDefinition* map_manager_get_definition(MapType type) {
    if (type < 0 || type >= MAP_COUNT) {
        slog("Invalid map type: %d", type);
        return NULL;
    }
    return &map_definitions[type];
}

const char* map_manager_get_name(MapType type) {
    const MapDefinition* def = map_manager_get_definition(type);
    if (def) {
        return def->name;
    }
    return "Unknown";
}
