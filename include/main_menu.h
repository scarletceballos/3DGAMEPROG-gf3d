#ifndef __MAIN_MENU_H__
#define __MAIN_MENU_H__

#include "gfc_types.h"
#include "gfc_vector.h"
#include "map_manager.h"
#include "entity.h"
#include "gf2d_sprite.h"

/**
 * @brief Game states for the state machine
 */
typedef enum {
    GAME_STATE_MAIN_MENU = 0,      // Main menu with falling entities
    GAME_STATE_MAP_CONFIRM = 1,    // Confirmation UI after map selection
    GAME_STATE_GAMEPLAY = 2,       // Active gameplay
    GAME_STATE_RESULTS = 3,        // Results screen after timer expires
    GAME_STATE_LEVEL_EDITOR = 4    // Level editor mode
} GameState;

/**
 * @brief Main menu state structure
 */
typedef struct {
    GameState current_state;
    MapType selected_map;           // Currently selected map
    int map_selection_confirmed;    // 1 = first selection done, 0 = awaiting map choice
    float camera_transition_time;   // Time in seconds for camera to transition to gameplay position
    float camera_transition_elapsed;// Elapsed transition time
    int falling_entities_spawned;   // Number of entities spawned for main menu
    int player_falling_to_map;      // 1 = player is falling from menu to gameplay position
    float fade_value;               // 0..1 overlay fade alpha
    int fade_direction;             // -1 fading out, 0 idle, 1 fading in
    float countdown_timer;          // 3-second countdown before gameplay starts
    int countdown_active;           // 1 = countdown in progress, 0 = gameplay active
} MainMenuState;

/**
 * @brief Initialize the main menu system
 * Spawns initial falling entities for map1
 */
void main_menu_init();

/**
 * @brief Shutdown the main menu system
 */
void main_menu_close();

/**
 * @brief Update main menu logic each frame
 * Handles input, entity spawning, camera positioning, transitions
 * @param dt delta time in seconds
 * @param dino1_entity pointer to player entity (for camera targeting)
 */
void main_menu_update(float dt, Entity* dino1_entity);

/**
 * @brief Get the current game state
 * @return current GameState
 */
GameState main_menu_get_state();

/**
 * @brief Set the game state
 * @param state new GameState
 */
void main_menu_set_state(GameState state);

/**
 * @brief Get the currently selected map
 * @return MapType of selected map
 */
MapType main_menu_get_selected_map();

/**
 * @brief Set the currently selected map
 * @param map MapType to set as selected
 */
void main_menu_set_selected_map(MapType map);

/**
 * @brief Start the transition from menu to gameplay
 * Initiates player fall and camera animation
 */
void main_menu_start_gameplay_transition();

/**
 * @brief Check if camera transition is complete
 * @return 1 if transition finished, 0 otherwise
 */
int main_menu_is_transition_complete();

/**
 * @brief Clean up menu entities (falling entities, etc)
 * Called when starting actual gameplay
 */
void main_menu_cleanup_entities();

/**
 * @brief Get the main menu state structure (for direct access if needed)
 * @return pointer to MainMenuState
 */
MainMenuState* main_menu_get_state_ptr();

/**
 * @brief Get the menu map entity (for rendering the currently selected map)
 * @return pointer to Entity that represents the map, or NULL if not loaded
 */
Entity* main_menu_get_map_entity();

/**
 * @brief Check if countdown is active
 * @return 1 if countdown is active, 0 otherwise
 */
int main_menu_is_countdown_active();

/**
 * @brief Get current countdown value
 * @return countdown timer value (0-3 seconds)
 */
float main_menu_get_countdown();

/**
 * @brief Play the main menu music (defined in game.c)
 */
extern void play_main_menu_music();

/**
 * @brief Play a map's background music (defined in game.c)
 * @param map the map type to play music for
 */
extern void play_map_bgm(MapType map);

/**
 * @brief Get the menu map entity for rendering
 * @return pointer to menu map entity or NULL
 */
Entity* main_menu_get_map_entity();

/**
 * @brief Get current background animation frame texture
 * @return Texture pointer for current frame, or NULL if not loaded
 */
Sprite* main_menu_get_background_frame();

#endif // __MAIN_MENU_H__
