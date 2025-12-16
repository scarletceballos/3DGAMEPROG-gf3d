#ifndef __LEVEL_EDITOR_H__
#define __LEVEL_EDITOR_H__

#include "gfc_types.h"
#include "gfc_vector.h"
#include "entity.h"
#include "level_loader.h"

/**
 * @brief Entity types available in the editor
 */
typedef enum {
    EDITOR_ENTITY_HOUSE = 0,
    EDITOR_ENTITY_GUY,
    EDITOR_ENTITY_JUMP_PAD,
    EDITOR_ENTITY_CRATE,
    EDITOR_ENTITY_POWERUP,
    EDITOR_ENTITY_COUNT
} EditorEntityType;

/**
 * @brief Editor state
 */
typedef struct {
    int active;
    EditorEntityType selectedType;
    GFC_Vector3D placementPos;
    float placementRotation;
    float zOffset;
    LevelData* currentLevel;
    Entity* previewEntity;
    int showHelp;
    int spawnZones;  // Toggle for spawning ice/sticky zones
    int saveConfirmTimer;  // Timer for showing save confirmation message
    int spawnCrates; // Toggle for random crate spawning during playtest
    int spawnJumpPads; // Toggle for random jump pad spawning during playtest
    int clickDelayTimer;  // Prevents accidental clicks when entering editor mode
    // Track temp entities spawned in-editor for visualization only
    Entity** tempEntities;
    Uint32 tempEntityCount;
} LevelEditor;

/**
 * @brief Initialize the level editor
 */
void level_editor_init();

/**
 * @brief Start the level editor with a base map
 * @param baseMap The map type to use as the base
 */
void level_editor_start(MapType baseMap);

/**
 * @brief Update the level editor (input, preview, etc.)
 * @param deltaTime Time since last frame
 */
void level_editor_update(float deltaTime);

/**
 * @brief Draw the level editor UI
 */
void level_editor_draw();

/**
 * @brief Stop the level editor
 */
void level_editor_stop();

/**
 * @brief Check if the editor is active
 * @return 1 if active, 0 otherwise
 */
int level_editor_is_active();

/**
 * @brief Place the currently selected entity at the current position
 */
void level_editor_place_entity();

/**
 * @brief Save the current level to a file
 * @param filename Path to save the level
 * @return 1 on success, 0 on failure
 */
int level_editor_save_level(const char* filename);

/**
 * @brief Load a level into the editor
 * @param filename Path to the level file
 * @return 1 on success, 0 on failure
 */
int level_editor_load_level(const char* filename);

/**
 * @brief Get the entity type name
 * @param type The entity type
 * @return String name of the entity type
 */
const char* level_editor_get_entity_name(EditorEntityType type);

/**
 * @brief Get the preview entity (for rendering)
 * @return Pointer to the preview entity, or NULL
 */
Entity* level_editor_get_preview_entity();

/**
 * @brief Start a playtest of the current level
 */
void level_editor_start_playtest();

#endif
