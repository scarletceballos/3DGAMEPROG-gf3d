#ifndef __LEVEL_LOADER_H__
#define __LEVEL_LOADER_H__

#include "gfc_types.h"
#include "gfc_vector.h"
#include "gfc_color.h"
#include "entity.h"
#include "map_manager.h"

/**
 * @brief Structure to hold level entity definitions
 */
typedef struct {
    char type[32];          // "house", "guy", "jump_pad", "crate", "powerup"
    GFC_Vector3D position;
    GFC_Vector3D rotation;
    GFC_Vector3D scale;
    GFC_Color color;
    char model[256];
    int powerupType;        // For powerup entities: 1-6 (POWERUP_SLAP to POWERUP_SPEED)
} LevelEntityDef;

/**
 * @brief Structure to hold complete level data
 */
typedef struct {
    char name[64];
    MapType baseMap;
    Uint32 entityCount;
    LevelEntityDef* entities;
} LevelData;

/**
 * @brief Load a level from a JSON file
 * @param filename Path to the level JSON file
 * @return LevelData pointer on success, NULL on failure
 */
LevelData* level_loader_load(const char* filename);

/**
 * @brief Free level data
 * @param level The level data to free
 */
void level_loader_free(LevelData* level);

/**
 * @brief Spawn all entities from a level definition
 * @param level The level data to spawn from
 * @param map_floor_z The map floor Z coordinate
 * @param defaultTexture Default texture to use for entities
 */
void level_loader_spawn_entities(LevelData* level, float map_floor_z, Texture* defaultTexture);

/**
 * @brief Save a level to a JSON file
 * @param filename Path to save the level JSON file
 * @param level The level data to save
 * @return 1 on success, 0 on failure
 */
int level_loader_save(const char* filename, LevelData* level);

#endif
