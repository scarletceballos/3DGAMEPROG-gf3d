#ifndef __MAP_MANAGER_H__
#define __MAP_MANAGER_H__

#include "gf3d_mesh.h"
#include "gf3d_texture.h"
#include "entity.h"
#include "gfc_vector.h"

// Map definitions
typedef enum {
    MAP_GRASSLAND = 0,  // Cityland (houses/people)
    MAP_SNOWGLOBE = 1,  // Snowland
    MAP_SKYLAND   = 2,  // Skyland
    MAP_COUNT     = 3
} MapType;

typedef struct {
    MapType type;
    const char* name;
    const char* meshPath;
    const char* texturePath;
    const char* bgmPath; // Optional BGM for this map (NULL = placeholder/no track yet)
    GFC_Vector3D scale;
    GFC_Vector3D position;
    float floor_offset;           // Applied after floor detection to nudge spawn height
    int use_highest_z_as_floor;   // When true, use the highest Z (plus floor_offset) instead of histogram mode
    const char* floor_object_name; // Optional OBJ object name to sample for floor (e.g., "Island")
    const char* skyboxMeshPath;   // Optional skybox mesh (follows camera)
    const char* skyboxTexturePath; // Optional skybox texture
    int house_count;
    int people_count;
} MapDefinition;

/**
 * @brief Initialize map manager with all map definitions
 */
void map_manager_init();

/**
 * @brief Get map definition by type
 * @param type the map type to retrieve
 * @return pointer to map definition or NULL
 */
const MapDefinition* map_manager_get_definition(MapType type);

/**
 * @brief Get the name of a map type
 * @param type the map type
 * @return string name of the map
 */
const char* map_manager_get_name(MapType type);

#endif
