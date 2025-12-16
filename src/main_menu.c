#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "simple_logger.h"
#include "gfc_types.h"
#include "gfc_vector.h"
#include "gfc_input.h"
#include "main_menu.h"
#include "entity.h"
#include "people.h"
#include "house.h"
#include "gf3d_texture.h"
#include "gf3d_mesh.h"
#include "camera_entity.h"
#include "gf2d_sprite.h"

// Note: For now using PNG fallback. TODO: Implement gf2d_video.h with FFmpeg/libvlc
// Video file: mainmenuthings/spritesheet/MAINMENU00000646.mp4

// Global main menu state
static MainMenuState g_menu_state = {
    .current_state = GAME_STATE_MAIN_MENU,
    .selected_map = MAP_GRASSLAND,
    .map_selection_confirmed = 0,
    .camera_transition_time = 3.0f,
    .camera_transition_elapsed = 0.0f,
    .falling_entities_spawned = 0,
    .player_falling_to_map = 0
};

// Global for current menu map rendering
static Mesh* g_current_menu_map_mesh = NULL;
static Texture* g_current_menu_map_texture = NULL;
static Entity* g_menu_map_entity = NULL;

// Tags for entities spawned during main menu
#define MENU_ENTITY_TAG "menu_entity"

// Background animation system
#define MENU_BG_FRAME_COUNT 418
#define MENU_BG_FIRST_FRAME 216000
#define MENU_BG_FPS 30.0f
#define MENU_BG_CACHE_SIZE 10  // Only cache 10 frames at a time for minimal RAM
static Sprite* g_menu_bg_frame_cache[MENU_BG_CACHE_SIZE] = {0};
static int g_menu_bg_cache_start = 0;  // First frame number in cache
static int g_menu_bg_frames_loaded = 0;
static float g_menu_bg_frame_time = 0.0f;

/**
 * @brief Spawn falling entities for a given map above the player
 * Entities will be positioned high in the sky and fall down with slow spin
 */
static void spawn_menu_falling_entities(MapType map_type, float player_x, float player_y, float player_z) {
    const MapDefinition* map_def = map_manager_get_definition(map_type);
    if (!map_def) {
        slog("[MENU] Failed to get map definition for map type %d", map_type);
        return;
    }

    slog("[MENU] Spawning falling entities for map: %s (house_count=%d, people_count=%d)", 
         map_def->name, map_def->house_count, map_def->people_count);

    // Load textures for entities
    Texture* tempTexture = gf3d_texture_load("images/default.png");
    if (!tempTexture) {
        slog("[MENU] Warning: default texture not found, entities may not render properly");
    }

    // Spawn houses with falling animation at fixed world coordinates
    for (int i = 0; i < map_def->house_count; i++) {
        float offset_x = (float)(rand() % 40) - 20.0f;  // -20 to +20 offset for spread
        float offset_y = (float)(rand() % 40) - 20.0f;
        float spawn_z = 30.0f + (float)(i % 3) * 8.0f;  // High up, staggered (absolute world Z)

        GFC_Vector3D spawn_pos = gfc_vector3d(
            offset_x,    // Absolute world X
            offset_y,    // Absolute world Y
            spawn_z
        );

        Entity* house = entity_new();
        if (house) {
            gfc_line_cpy(house->name, "house_menu");
            strcat(house->name, "_");
            strcat(house->name, MENU_ENTITY_TAG);
            
            house->position = spawn_pos;
            house->scale = gfc_vector3d(0.5f, 0.5f, 0.5f);
            house->color = gfc_color(1.0f, 0.7f, 0.3f, 1.0f);  // Orange-ish
            house->velocity = gfc_vector3d(0, 0, -15.0f);  // Fall speed
            house->rotation = gfc_vector3d(0, 0, 0);
            
            // Load house mesh
            house->mesh = gf3d_mesh_load("models/houses/house2.obj");
            house->texture = tempTexture;
            
            g_menu_state.falling_entities_spawned++;
            slog("[MENU] Spawned house entity at (%.1f, %.1f, %.1f)", spawn_pos.x, spawn_pos.y, spawn_pos.z);
        }
    }

    // Spawn people with falling animation at fixed world coordinates
    for (int i = 0; i < map_def->people_count; i++) {
        float offset_x = (float)(rand() % 40) - 20.0f;  // -20 to +20 offset for spread
        float offset_y = (float)(rand() % 40) - 20.0f;
        float spawn_z = 30.0f + (float)(i % 3) * 8.0f;  // High up, staggered (absolute world Z)

        GFC_Vector3D spawn_pos = gfc_vector3d(
            offset_x,    // Absolute world X
            offset_y,    // Absolute world Y
            spawn_z
        );

        Entity* person = entity_new();
        if (person) {
            gfc_line_cpy(person->name, "guy_menu");
            strcat(person->name, "_");
            strcat(person->name, MENU_ENTITY_TAG);
            
            person->position = spawn_pos;
            person->scale = gfc_vector3d(0.3f, 0.3f, 0.3f);
            person->color = gfc_color(0.2f, 0.5f, 1.0f, 1.0f);  // Blue-ish
            person->velocity = gfc_vector3d(0, 0, -15.0f);  // Fall speed
            person->rotation = gfc_vector3d(0, 0, 0);
            
            // Load person mesh
            person->mesh = gf3d_mesh_load("models/people/guy.obj");
            person->texture = tempTexture;
            
            g_menu_state.falling_entities_spawned++;
            slog("[MENU] Spawned person entity at (%.1f, %.1f, %.1f)", spawn_pos.x, spawn_pos.y, spawn_pos.z);
        }
    }

    slog("[MENU] Total falling entities spawned: %d", g_menu_state.falling_entities_spawned);
}

/**
 * @brief Load and display the map for the current menu selection
 */
static void load_menu_map(MapType map) {
    // Clean up previous map
    if (g_current_menu_map_mesh) {
        gf3d_mesh_free(g_current_menu_map_mesh);
        g_current_menu_map_mesh = NULL;
    }
    if (g_current_menu_map_texture) {
        gf3d_texture_free(g_current_menu_map_texture);
        g_current_menu_map_texture = NULL;
    }
    if (g_menu_map_entity) {
        entity_free(g_menu_map_entity);
        g_menu_map_entity = NULL;
    }
    
    // Load new map
    const MapDefinition* map_def = map_manager_get_definition(map);
    if (!map_def) {
        slog("[MENU] Failed to get map definition for map type %d", map);
        return;
    }
    
    g_current_menu_map_mesh = gf3d_mesh_load(map_def->meshPath);
    g_current_menu_map_texture = gf3d_texture_load(map_def->texturePath);
    
    if (g_current_menu_map_mesh && g_current_menu_map_texture) {
        g_menu_map_entity = entity_new();
        if (g_menu_map_entity) {
            gfc_line_cpy(g_menu_map_entity->name, "menu_map");
            g_menu_map_entity->mesh = g_current_menu_map_mesh;
            g_menu_map_entity->texture = g_current_menu_map_texture;
            g_menu_map_entity->position = gfc_vector3d(0, 0, 0);
            g_menu_map_entity->scale = gfc_vector3d(1, 1, 1);
            g_menu_map_entity->color = GFC_COLOR_WHITE;
            slog("[MENU] Loaded map mesh for %s", map_def->name);
        }
    } else {
        slog("[MENU] Failed to load map mesh or texture");
    }
}

/**
 * @brief Get the menu map entity for rendering
 */
Entity* main_menu_get_map_entity() {
    return g_menu_map_entity;
}

/**
 * @brief Apply spinning animation to falling entities
 */
static void update_falling_entities_animation(float dt) {
    Entity* all_entities = entity_system_get_all_entities();
    Uint32 max_entities = entity_system_get_max();
    
    for (Uint32 i = 0; i < max_entities; ++i) {
        if (!all_entities[i]._inuse) continue;
        
        // Check if this is a menu entity
        if (strstr(all_entities[i].name, MENU_ENTITY_TAG) == NULL) continue;
        
        // Apply slow spin animation
        float spin_speed = 1.5f;  // radians per second
        all_entities[i].rotation.x += spin_speed * dt;
        all_entities[i].rotation.y += spin_speed * dt * 0.7f;
        all_entities[i].rotation.z += spin_speed * dt * 0.5f;
        
        // Apply gravity-like falling
        all_entities[i].position.z += all_entities[i].velocity.z * dt;
        
        // Remove entity if it falls too far below zero
        if (all_entities[i].position.z < -50.0f) {
            entity_free(&all_entities[i]);
            slog("[MENU] Falling entity '%s' removed (fell too far)", all_entities[i].name);
        }
    }
}

/**
 * @brief Clean up all menu entities
 */
static void cleanup_menu_entities() {
    Entity* all_entities = entity_system_get_all_entities();
    Uint32 max_entities = entity_system_get_max();
    
    int cleanup_count = 0;
    for (Uint32 i = 0; i < max_entities; ++i) {
        if (!all_entities[i]._inuse) continue;
        
        // Check if this is a menu entity
        if (strstr(all_entities[i].name, MENU_ENTITY_TAG) != NULL) {
            entity_free(&all_entities[i]);
            cleanup_count++;
        }
    }
    
    slog("[MENU] Cleaned up %d menu entities", cleanup_count);
    g_menu_state.falling_entities_spawned = 0;
}

/**
 * @brief Position camera for main menu view (elevated, positioned to see falling entities)
 * Camera positioned back and high to view falling entities cascading down
 */
static void position_menu_camera(Entity* player_entity) {
    if (!player_entity) return;
    
    Entity* camera = camera_entity_get();
    if (!camera) return;
    
    // Position camera to show player on right side of screen
    // Camera positioned to the left and facing right
    float distance = 8.0f;       // Distance from player
    float height = 4.0f;         // Eye height
    float angle = 0.0f;          // Angle (0 = looking right)
    
    camera_entity_set_follow_params(camera, height, distance, angle);
    slog("[MENU] Camera positioned for menu (distance=%.1f, height=%.1f)", distance, height);
}

/**
 * @brief Position camera for gameplay (standard gameplay distance)
 */
static void position_gameplay_camera(Entity* player_entity) {
    if (!player_entity) return;
    
    Entity* camera = camera_entity_get();
    if (!camera) return;
    
    // Standard gameplay camera position
    float distance = 16.0f;       // Farther for gameplay
    float height = 5.0f;          // Higher for better view
    float angle = GFC_PI * 0.5f;  // Same angle or adjust as needed
    
    camera_entity_set_follow_params(camera, height, distance, angle);
    slog("[MENU] Camera repositioned for gameplay");
}

static void update_menu_fade(float dt) {
    if (g_menu_state.fade_direction == 0) return;
    float speed = 1.0f; // seconds to full fade
    g_menu_state.fade_value += g_menu_state.fade_direction * (dt / speed);
    if (g_menu_state.fade_value >= 1.0f) {
        g_menu_state.fade_value = 1.0f;
        g_menu_state.fade_direction = 0;
    } else if (g_menu_state.fade_value <= 0.0f) {
        g_menu_state.fade_value = 0.0f;
        g_menu_state.fade_direction = 0;
    }
}

/**
 * @brief Load all background animation frames
 */
/**
 * @brief Load a single frame into the cache at a specific cache index
 */
static void load_frame_into_cache(int frame_num, int cache_idx) {
    if (cache_idx < 0 || cache_idx >= MENU_BG_CACHE_SIZE) return;
    
    // Free existing sprite at this cache slot
    if (g_menu_bg_frame_cache[cache_idx]) {
        gf2d_sprite_free(g_menu_bg_frame_cache[cache_idx]);
        g_menu_bg_frame_cache[cache_idx] = NULL;
    }
    
    // Load new frame
    char path[256];
    snprintf(path, sizeof(path), "mainmenuthings/spritesheet/MAINMENU%08d.png", MENU_BG_FIRST_FRAME + frame_num);
    g_menu_bg_frame_cache[cache_idx] = gf2d_sprite_load_image(path);
    if (!g_menu_bg_frame_cache[cache_idx]) {
        slog("[MENU BG] Error: failed to load frame %d from %s", frame_num, path);
    }
}

/**
 * @brief Initialize the frame cache with the first batch of frames
 */
static void load_menu_background_frames() {
    if (g_menu_bg_frames_loaded) return;
    
    slog("[MENU BG] Loading initial %d frames into cache (starting from frame %d)...", MENU_BG_CACHE_SIZE, MENU_BG_FIRST_FRAME);
    
    g_menu_bg_cache_start = 0;
    int loaded = 0;
    for (int i = 0; i < MENU_BG_CACHE_SIZE; i++) {
        load_frame_into_cache(i, i);
        if (g_menu_bg_frame_cache[i]) {
            loaded++;
            if (i == 0) {
                slog("[MENU BG] First frame loaded successfully: %dx%d", 
                    g_menu_bg_frame_cache[0]->frameWidth, 
                    g_menu_bg_frame_cache[0]->frameHeight);
            }
        } else {
            slog("[MENU BG] ERROR: Frame %d failed to load", i);
        }
    }
    
    g_menu_bg_frames_loaded = 1;
    slog("[MENU BG] Cache initialized: %d/%d frames loaded", loaded, MENU_BG_CACHE_SIZE);
}

/**
 * @brief Free all background animation frames
 */
static void free_menu_background_frames() {
    if (!g_menu_bg_frames_loaded) return;
    
    for (int i = 0; i < MENU_BG_CACHE_SIZE; i++) {
        if (g_menu_bg_frame_cache[i]) {
            gf2d_sprite_free(g_menu_bg_frame_cache[i]);
            g_menu_bg_frame_cache[i] = NULL;
        }
    }
    
    g_menu_bg_frames_loaded = 0;
    slog("[MENU BG] Background frame cache freed");
}

void main_menu_init() {
    slog("[MENU] Initializing main menu system");
    
    // Load background animation
    load_menu_background_frames();
    
    // Reset state
    g_menu_state.current_state = GAME_STATE_MAIN_MENU;
    g_menu_state.selected_map = MAP_GRASSLAND;
    g_menu_state.map_selection_confirmed = 0;
    g_menu_state.camera_transition_elapsed = 0.0f;
    g_menu_state.falling_entities_spawned = 0;
    g_menu_state.player_falling_to_map = 0;
    g_menu_state.fade_value = 0.0f;
    g_menu_state.fade_direction = 0;
    
    // Play main menu music
    play_main_menu_music();
    
    slog("[MENU] Main menu system initialized");
}

void main_menu_close() {
    slog("[MENU] Closing main menu system");
    cleanup_menu_entities();
    free_menu_background_frames();
    
    // Clean up menu map
    if (g_current_menu_map_mesh) {
        gf3d_mesh_free(g_current_menu_map_mesh);
        g_current_menu_map_mesh = NULL;
    }
    if (g_current_menu_map_texture) {
        gf3d_texture_free(g_current_menu_map_texture);
        g_current_menu_map_texture = NULL;
    }
    if (g_menu_map_entity) {
        entity_free(g_menu_map_entity);
        g_menu_map_entity = NULL;
    }
    slog("[MENU] Main menu system closed");
}

void main_menu_update(float dt, Entity* dino1_entity) {
    if (!dino1_entity) return;

    // Advance background animation
    if (g_menu_state.current_state == GAME_STATE_MAIN_MENU || g_menu_state.current_state == GAME_STATE_MAP_CONFIRM) {
        g_menu_bg_frame_time += dt;
    }

    // Track state changes so we only reposition gameplay camera once
    static GameState prev_state = GAME_STATE_MAIN_MENU;
    static int gameplay_camera_initialized = 0;

    if (prev_state != g_menu_state.current_state) {
        // Reset the one-shot camera setup when entering gameplay
        if (g_menu_state.current_state == GAME_STATE_GAMEPLAY) {
            gameplay_camera_initialized = 0;
        }
        // When returning to main menu, also reset the flag
        if (g_menu_state.current_state == GAME_STATE_MAIN_MENU) {
            gameplay_camera_initialized = 0;
        }
        prev_state = g_menu_state.current_state;
    }
    
    switch (g_menu_state.current_state) {
        case GAME_STATE_MAIN_MENU:
            // Position camera to show player on right side
            position_menu_camera(dino1_entity);
            
            // Handle map selection input (number keys 1, 2, 3)
            static int prev_map1_pressed = 0;
            static int prev_map2_pressed = 0;
            static int prev_map3_pressed = 0;
            static int prev_quit_pressed = 0;
            static int prev_editor_pressed = 0;
            
            int map1_pressed = gfc_input_key_pressed("1");
            int map2_pressed = gfc_input_key_pressed("2");
            int map3_pressed = gfc_input_key_pressed("3");
            int quit_pressed = gfc_input_key_pressed("q");
            int editor_pressed = gfc_input_key_pressed("e");
            
            if (map1_pressed && !prev_map1_pressed) {
                g_menu_state.selected_map = MAP_GRASSLAND;
                g_menu_state.map_selection_confirmed = 1;
                slog("[MENU] Map 1 (Cityland) selected");
            }
            if (map2_pressed && !prev_map2_pressed) {
                g_menu_state.selected_map = MAP_SNOWGLOBE;
                g_menu_state.map_selection_confirmed = 1;
                slog("[MENU] Map 2 (Snowland) selected");
            }
            if (map3_pressed && !prev_map3_pressed) {
                g_menu_state.selected_map = MAP_SKYLAND;
                g_menu_state.map_selection_confirmed = 1;
                slog("[MENU] Map 3 (Skyland) selected");
            }
            if (quit_pressed && !prev_quit_pressed) {
                slog("[MENU] Quit requested");
                exit(0);  // Exit game
            }
            if (editor_pressed && !prev_editor_pressed) {
                g_menu_state.current_state = GAME_STATE_LEVEL_EDITOR;
                g_menu_state.selected_map = MAP_GRASSLAND;  // Default to Grassland for editor
                slog("[MENU] Level Editor mode activated");
            }
            
            prev_map1_pressed = map1_pressed;
            prev_map2_pressed = map2_pressed;
            prev_map3_pressed = map3_pressed;
            prev_quit_pressed = quit_pressed;
            prev_editor_pressed = editor_pressed;
            
            // If map was selected, transition to confirmation UI
            if (g_menu_state.map_selection_confirmed) {
                g_menu_state.current_state = GAME_STATE_MAP_CONFIRM;
                slog("[MENU] Map selected, ready to confirm");
            }
            break;
            
        case GAME_STATE_MAP_CONFIRM:
            // Player must confirm selection by pressing Enter
            static int prev_confirm_pressed = 0;
            static int prev_back_pressed = 0;
            int confirm_pressed = gfc_input_key_pressed("RETURN");
            int back_pressed = gfc_input_key_pressed("ESCAPE");
            
            if (confirm_pressed && !prev_confirm_pressed) {
                // Start gameplay with countdown
                g_menu_state.current_state = GAME_STATE_GAMEPLAY;
                g_menu_state.countdown_timer = 3.0f;
                g_menu_state.countdown_active = 1;
                slog("[MENU] Map confirmed! Starting 3-second countdown");
            }
            if (back_pressed && !prev_back_pressed) {
                // Go back to map selection
                g_menu_state.current_state = GAME_STATE_MAIN_MENU;
                g_menu_state.map_selection_confirmed = 0;
                slog("[MENU] Returned to map selection");
            }
            
            prev_confirm_pressed = confirm_pressed;
            prev_back_pressed = back_pressed;
            break;
            
        case GAME_STATE_GAMEPLAY:
            // Handle countdown
            if (g_menu_state.countdown_active) {
                g_menu_state.countdown_timer -= dt;
                if (g_menu_state.countdown_timer <= 0.0f) {
                    g_menu_state.countdown_active = 0;
                    g_menu_state.countdown_timer = 0.0f;
                    slog("[MENU] Countdown complete! Gameplay starting");
                }
            }

            // Gameplay camera should only be positioned once on entry
            if (!gameplay_camera_initialized) {
                position_gameplay_camera(dino1_entity);
                gameplay_camera_initialized = 1;
                slog("[MENU] Gameplay camera positioned once on entry");
            }
            break;
            
        case GAME_STATE_LEVEL_EDITOR:
            // Editor handles its own camera and input
            // ESC to exit back to menu
            {
                static int prev_esc = 0;
                int esc_pressed = gfc_input_key_pressed("ESCAPE");
                if (esc_pressed && !prev_esc) {
                    g_menu_state.current_state = GAME_STATE_MAIN_MENU;
                    slog("[MENU] Exited level editor, returned to main menu");
                }
                prev_esc = esc_pressed;
            }
            break;
            
        case GAME_STATE_RESULTS:
            // Results screen
            break;
    }
}

GameState main_menu_get_state() {
    return g_menu_state.current_state;
}

void main_menu_set_state(GameState state) {
    g_menu_state.current_state = state;
    slog("[MENU] State changed to: %d", state);
}

MapType main_menu_get_selected_map() {
    return g_menu_state.selected_map;
}

void main_menu_set_selected_map(MapType map) {
    g_menu_state.selected_map = map;
    slog("[MENU] Selected map set to: %d", map);
}

void main_menu_start_gameplay_transition() {
    if (g_menu_state.current_state == GAME_STATE_MAP_CONFIRM) {
        g_menu_state.current_state = GAME_STATE_GAMEPLAY;
        g_menu_state.player_falling_to_map = 1;
        g_menu_state.camera_transition_elapsed = 0.0f;
        slog("[MENU] Gameplay transition started manually");
    }
}

int main_menu_is_transition_complete() {
    return !g_menu_state.player_falling_to_map;
}

void main_menu_cleanup_entities() {
    cleanup_menu_entities();
}

int main_menu_is_countdown_active() {
    return g_menu_state.countdown_active;
}

float main_menu_get_countdown() {
    return g_menu_state.countdown_timer;
}

MainMenuState* main_menu_get_state_ptr() {
    return &g_menu_state;
}

Sprite* main_menu_get_background_frame() {
    if (!g_menu_bg_frames_loaded) {
        return NULL;
    }
    
    // Calculate current frame based on time
    float frame_duration = 1.0f / MENU_BG_FPS;
    int current_frame = (int)(g_menu_bg_frame_time / frame_duration) % MENU_BG_FRAME_COUNT;
    
    // Calculate which cache slot this frame should be in
    int cache_idx = current_frame - g_menu_bg_cache_start;
    
    // Incremental cache update: only load next frame when approaching edge
    if (cache_idx >= MENU_BG_CACHE_SIZE - 1) {
        // Load just the next frame (incremental, not full reload)
        int next_frame = (g_menu_bg_cache_start + MENU_BG_CACHE_SIZE) % MENU_BG_FRAME_COUNT;
        
        // Free oldest frame in cache
        if (g_menu_bg_frame_cache[0]) {
            gf2d_sprite_free(g_menu_bg_frame_cache[0]);
        }
        
        // Shift cache forward by one
        for (int i = 0; i < MENU_BG_CACHE_SIZE - 1; i++) {
            g_menu_bg_frame_cache[i] = g_menu_bg_frame_cache[i + 1];
        }
        
        // Load new frame at end
        g_menu_bg_frame_cache[MENU_BG_CACHE_SIZE - 1] = NULL;
        load_frame_into_cache(next_frame, MENU_BG_CACHE_SIZE - 1);
        
        // Advance cache window
        g_menu_bg_cache_start++;
        cache_idx = current_frame - g_menu_bg_cache_start;
    } else if (cache_idx < 0) {
        // Wrap-around case: reset cache at current frame
        for (int i = 0; i < MENU_BG_CACHE_SIZE; i++) {
            if (g_menu_bg_frame_cache[i]) {
                gf2d_sprite_free(g_menu_bg_frame_cache[i]);
            }
        }
        g_menu_bg_cache_start = current_frame;
        for (int i = 0; i < MENU_BG_CACHE_SIZE; i++) {
            int frame_num = (g_menu_bg_cache_start + i) % MENU_BG_FRAME_COUNT;
            load_frame_into_cache(frame_num, i);
        }
        cache_idx = 0;
    }
    
    // Return cached frame (safe bounds check)
    if (cache_idx >= 0 && cache_idx < MENU_BG_CACHE_SIZE && g_menu_bg_frame_cache[cache_idx]) {
        return g_menu_bg_frame_cache[cache_idx];
    }
    
    return g_menu_bg_frame_cache[0];
}
