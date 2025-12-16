#include "gfc_primitives.h"
#include <string.h>
#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include "simple_json.h"
#include "simple_logger.h"
#include "gfc_input.h"
#include "gfc_config_def.h"
#include "gfc_vector.h"
#include "gfc_matrix.h"
#include "gfc_audio.h"
#include <SDL_mixer.h>
#include "gfc_string.h"
#include "gfc_actions.h"
#include "gfc_text.h"
#include "gf2d_sprite.h"
#include "gf2d_font.h"
#include "gf2d_draw.h"
#include "gf2d_actor.h"
#include "gf2d_mouse.h"
#include "gf3d_vgraphics.h"
#include "gf3d_pipeline.h"
#include "gf3d_swapchain.h"
#include "gf3d_camera.h"
#include "map_debug.h"
#include "gf3d_obj_load.h"
#include "gf3d_texture.h"
#include "gf3d_particle.h"
#include "../include/entity.h"
#include "camera_entity.h"
#include "world.h"
#include "monster.h"
#include "collision.h"
#include "powerup.h"
#include "crate.h"
#include "ice_area.h"
#include "sticky_area.h"
#include "ice_zone.h"
#include "draw_ice_area.h"
#include "energy_orb.h"
#include "map_manager.h"
#include "main_menu.h"
#include "level_editor.h"
#include "level_loader.h"

// Crate entity data
typedef struct {
    int state; // 0 = alive, 1 = broken, 2 = removed
} CrateData;


// Global pointer to current world for crate/powerup logic
World* g_world_ptr = NULL;

// Score and multiplier UI globals
int g_player_score = 0;
float g_player_multiplier = 1.0f;

// Result tracking (spawn/destroy counters)
int g_total_people_spawned = 0;
int g_total_people_destroyed = 0;
int g_total_houses_spawned = 0;
int g_total_houses_destroyed = 0;

// Crate spawning system: minimum 4 crates with 3.2-second respawn cooldown
static int g_crate_count = 0;                           // Current number of active crates
Uint32 g_next_crate_spawn_time = 0;                     // Time when next crate can spawn (accessible to crate.c)
static const int TARGET_CRATE_COUNT = 4;                // Target number of crates to maintain
static const int CRATE_RESPAWN_COOLDOWN_MS = 3200;      // 3.2 seconds in milliseconds

// Timer state visible to HUD
int g_timer_expired = 0;

// Music state (per-map BGM)
static Mix_Music* g_map_music[MAP_COUNT] = {0};
static Mix_Music* g_main_menu_music = NULL;
static Mix_Music* g_current_music = NULL;
static int g_music_muted = 0;
static int g_music_volume = (int)(MIX_MAX_VOLUME * 0.40f); // 40% volume

// Current map tracking
static MapType g_current_map = MAP_GRASSLAND;

// Helper: check if two entities' bounding boxes overlap (AABB)
static inline int entity_bounds_overlap(Entity* a, Entity* b) {
    if (!a || !b) return 0;
    return gfc_box_overlap(a->bounds, b->bounds) ? 1 : 0;
}

// Helper: scale a GFC_Box in-place
void gfc_box_scale_local(GFC_Box* box, float sx, float sy, float sz) {
    if (!box) return;
    // Only scale the size, not the min corner
    box->w *= sx;
    box->h *= sy;
    box->d *= sz;
}

// Debug: log player bounding box every frame
static void log_all_entity_bounds() {
    Entity* ents = entity_system_get_all_entities();
    Uint32 max = entity_system_get_count();
    for (Uint32 i = 0; i < max; ++i) {
        if (!ents[i]._inuse) continue;
        slog("[ENTITY BOUNDS] %s pos=(%.2f %.2f %.2f) box=[%.2f %.2f %.2f %.2f %.2f %.2f]", ents[i].name, ents[i].position.x, ents[i].position.y, ents[i].position.z, ents[i].bounds.x, ents[i].bounds.y, ents[i].bounds.z, ents[i].bounds.w, ents[i].bounds.h, ents[i].bounds.d);
    }
}

// Helper: translate a GFC_Box in-place
void gfc_box_translate_local(GFC_Box* box, float tx, float ty, float tz) {
    if (!box) return;
    box->x += tx;
    box->y += ty;
    box->z += tz;
}

// Returns 1 if the entity is inside any ice_area zone, 0 otherwise
static inline int entity_in_ice_area(Entity* entity) {
    if (!entity) return 0;
    Entity* ents = entity_system_get_all_entities();
    Uint32 ent_max = entity_system_get_count();
    for (Uint32 i = 0; i < ent_max; ++i) {
        if (!ents[i]._inuse) continue;
        if (strncmp(ents[i].name, "ice_area", 8) != 0 && strncmp(ents[i].name, "ice_zone", 8) != 0) continue;
        GFC_Box ice_box;
        ice_box.x = ents[i].position.x - ents[i].scale.x * 0.5f;
        ice_box.y = ents[i].position.y - ents[i].scale.y * 0.5f;
        ice_box.z = ents[i].position.z - ents[i].scale.z * 0.5f;
        ice_box.w = ents[i].scale.x;
        ice_box.h = ents[i].scale.y;
        ice_box.d = ents[i].scale.z;
        if (gfc_box_overlap(ice_box, entity->bounds)) {
            return 1;
        }
    }
    return 0;
}

// Returns 1 if the entity is inside any sticky_area zone, 0 otherwise
static inline int entity_in_sticky_area(Entity* entity) {
    if (!entity) return 0;
    Entity* ents = entity_system_get_all_entities();
    Uint32 ent_max = entity_system_get_count();
    for (Uint32 i = 0; i < ent_max; ++i) {
        if (!ents[i]._inuse) continue;
        if (strncmp(ents[i].name, "sticky_area", 11) != 0) continue;
        GFC_Box sticky_box;
        sticky_box.x = ents[i].position.x - ents[i].scale.x * 0.5f;
        sticky_box.y = ents[i].position.y - ents[i].scale.y * 0.5f;
        sticky_box.z = ents[i].position.z - ents[i].scale.z * 0.5f;
        sticky_box.w = ents[i].scale.x;
        sticky_box.h = ents[i].scale.y;
        sticky_box.d = ents[i].scale.z;
        if (gfc_box_overlap(sticky_box, entity->bounds)) {
            return 1;
        }
    }
    return 0;
}

extern int __DEBUG;

static int _done = 0;
static int mouse_locked = 1;
static int g_game_paused = 0;
static int g_gameplay_entities_spawned = 0;
static int g_zones_spawn_enabled = 1;  // Control ice/sticky zone spawning
static int g_random_crates_enabled = 1; // Control random crate spawning
static int g_random_jump_pads_enabled = 1; // Control random jump pad spawning
// When true, defer gameplay entity cleanup to the start of the next frame to avoid freeing resources
// that were referenced by the current frame's command buffers.
static int g_defer_menu_cleanup = 0;
static int g_map_loaded = 0;  // Track if map is loaded for gameplay
static Uint32 frame_delay = 33;
static float fps = 0;
// More than simple map bounds in world space (computed from map mesh bounds and entity transform)
float g_map_min_x = -76.0f;
float g_map_max_x = 76.0f;
float g_map_min_y = -76.0f;
float g_map_max_y = 76.0f;
// Debug: global Z offset for floor collision
float debug_z_offset = 0.0f;
// Global flag: tracks if player is providing input (read by entity.c friction code)
int player_input_active = 0;
float player_z_offset = -1.8f; // Persistent Z offset for player model (tune as needed)
// Inward padding so clamps land safely inside walls (tunable at runtime)
static float g_map_pad = 0.0f;
// Additional percentage-based shrink applied to each axis extent
static float g_map_shrink_pct = 0.0f;
// Player grounded state (for jumping)
static int g_dino_on_ground = 0;
// Player attack spin state
int g_dino_attack_active = 0;
static int g_dino_attack_frames_left = 0;
static float g_dino_attack_spin_per_frame = 0.0f; // radians per frame
// Power slap: next 3 hits have double knockback
static int g_power_slap_hits_left = 0;
// Chain slap: next 3 attacks bounce to up to 3 nearby targets
// Chain slap: next attack bounces to up to 3 nearby targets
static int g_power_chain_attacks_left = 0;
static const int CHAIN_SLAP_BOUNCES = 3;
static const float CHAIN_SLAP_RADIUS = 32.0f;
// Thunder clap: next attack hits all targets on screen
static int g_power_thunder_ready = 0;
// Slow-motion: everything is 50% slower for 10 seconds
static int g_power_slow_active = 0;
static Uint32 g_power_slow_end_time = 0;
#define SLOW_MOTION_DURATION_MS 10000
#define SLOW_MOTION_FACTOR 0.5f
// Speed Boost: player moves faster for 10 seconds
static int g_power_speed_active = 0;
static Uint32 g_power_speed_end_time = 0;
#define SPEED_BOOST_DURATION_MS 10000
#define SPEED_BOOST_FACTOR 3.0f
// HUD: last collected power-up display
#define POWERUP_HUD_MSG_MAX 64
static char g_powerup_hud_msg[POWERUP_HUD_MSG_MAX] = "";
static Uint32 g_powerup_hud_msg_time = 0;
static const Uint32 POWERUP_HUD_MSG_DURATION = 12000; // ms

// Helper: clear gameplay entities when returning to main menu, but keep player/camera alive
static void cleanup_gameplay_entities_for_menu(Entity* player_entity, Entity* camera_entity) {
    Entity* ents = entity_system_get_all_entities();
    Uint32 ent_max = entity_system_get_max();
    for (Uint32 i = 0; i < ent_max; ++i) {
        if (!ents[i]._inuse) continue;
        if (&ents[i] == player_entity) continue;
        if (&ents[i] == camera_entity) continue;
        entity_free(&ents[i]);
    }
    g_gameplay_entities_spawned = 0;
    g_timer_expired = 0;
}

// Helper: reset all game session state variables when returning to menu
static void reset_game_session_state(void) {
    extern int g_player_score;
    extern int g_total_people_destroyed;
    extern int g_total_people_spawned;
    extern int g_total_houses_destroyed;
    extern int g_total_houses_spawned;
    extern Uint32 g_next_crate_spawn_time;
    
    // Reset score and stats
    g_player_score = 0;
    g_total_people_destroyed = 0;
    g_total_people_spawned = 0;
    g_total_houses_destroyed = 0;
    g_total_houses_spawned = 0;
    
    // Reset crate spawn tracking
    g_crate_count = 0;
    g_next_crate_spawn_time = 0;
    
    // Reset timer and pause state
    g_timer_expired = 0;
    g_game_paused = 0;
    
    // Force gameplay init to run on next entry
    g_gameplay_entities_spawned = 0;
    
    slog("[SESSION RESET] All game state variables reset for new session");
}

// Helper: manage crate spawning to maintain at least 4 crates with 3.2-second respawn cooldown
static void crate_spawn_managed(float minX, float maxX, float minY, float maxY) {
    // Count current active crates in the entity system
    Entity* ents = entity_system_get_all_entities();
    Uint32 ent_max = entity_system_get_count();
    int current_crate_count = 0;
    for (Uint32 i = 0; i < ent_max; ++i) {
        if (!ents[i]._inuse) continue;
        if (strncmp(ents[i].name, "crate", 5) == 0) {
            current_crate_count++;
        }
    }
    g_crate_count = current_crate_count;
    
    // Check if we need to spawn more crates
    Uint32 now = SDL_GetTicks();
    int needs_crate = (current_crate_count < TARGET_CRATE_COUNT);
    
    if (!needs_crate) {
        return;  // Already at target count
    }
    
    // Check if we can spawn based on cooldown timer
    int can_spawn = 1;
    if (g_next_crate_spawn_time > 0 && now < g_next_crate_spawn_time) {
        can_spawn = 0;  // Still in cooldown period
    }
    
    // Spawn a new crate if conditions are met
    if (can_spawn) {
        float spawnX = minX + (float)rand() / (float)RAND_MAX * (maxX - minX);
        float spawnY = minY + (float)rand() / (float)RAND_MAX * (maxY - minY);
        GFC_Vector3D spawnPos = gfc_vector3d(spawnX, spawnY, 0);
        GFC_Vector3D spawnScale = gfc_vector3d(1.0f, 1.0f, 1.0f);
        GFC_Color spawnColor = gfc_color(0.59f, 0.29f, 0.0f, 1.0f);  // Brown
        
        Entity* new_crate = crate_spawn(spawnPos, spawnScale, spawnColor);
        if (new_crate) {
            g_crate_count++;
            // Set next spawn time only if not filling initial set
            if (current_crate_count > 0) {
                g_next_crate_spawn_time = now + CRATE_RESPAWN_COOLDOWN_MS;
            }
            slog("[CRATE SPAWN] Spawned crate %d/%d at (%.2f, %.2f)", g_crate_count, TARGET_CRATE_COUNT, spawnX, spawnY);
        }
    }
}

// Helper: get power-up name string
const char* powerup_type_name(PowerupType type) {
    switch (type) {
        case POWERUP_SLAP:    return "Power Slap: Double Knockback (3x)";
        case POWERUP_CHAIN:   return "Chain Slap: Bounce Hits";
        case POWERUP_THUNDER: return "Thunder Clap: Area Hit";
        case POWERUP_GOLDEN:  return "Golden Touch: 2x Bonus";
        case POWERUP_SLOW:    return "Slow Motion: 50% Slower";
        case POWERUP_SPEED:   return "Speed Boost: Faster!";
        default:              return "Unknown Power-Up";
    }
}
// transient particle effect timers
static int g_attack_burst_frames = 0;
static int g_landing_puff_frames = 0;

// Mouse wheel accumulation via SDL event watch (avoids other systems consuming events)
static int g_wheel_steps_accum = 0;
static int sdl_wheel_watch(void* userdata, SDL_Event* event)
{
    if (!event) return 1;
    if (event->type == SDL_MOUSEWHEEL) {
        g_wheel_steps_accum += event->wheel.y;
    }
    return 1; // do not filter out the event
}

// Start/refresh BGM for the selected map
static void play_map_bgm(MapType map) {
    const MapDefinition* def = map_manager_get_definition(map);
    if (!def) return;

    // Stop any current music
    if (Mix_PlayingMusic()) {
        Mix_HaltMusic();
    }
    g_current_music = NULL;

    // Placeholder: no track yet
    if (!def->bgmPath || def->bgmPath[0] == '\0') {
        slog("[BGM] %s has no BGM yet (placeholder)", def->name);
        return;
    }

    int idx = (int)map;
    if (!g_map_music[idx]) {
        g_map_music[idx] = gfc_sound_load_music(def->bgmPath);
        if (!g_map_music[idx]) {
            slog("[BGM] Failed to load '%s' for map %s", def->bgmPath, def->name);
            return;
        }
    }

    g_current_music = g_map_music[idx];
    Mix_VolumeMusic(g_music_muted ? 0 : g_music_volume);
    if (Mix_PlayMusic(g_current_music, -1) == -1) {
        slog("[BGM] PlayMusic failed for map %s: %s", def->name, Mix_GetError());
    } else {
        slog("[BGM] Playing '%s' for map %s", def->bgmPath, def->name);
    }
}

void play_main_menu_music() {
    // Stop any current music
    if (Mix_PlayingMusic()) {
        Mix_HaltMusic();
    }
    g_current_music = NULL;

    // Load main menu music if not already loaded
    if (!g_main_menu_music) {
        g_main_menu_music = gfc_sound_load_music("sounds/music/mainmenu.wav");
        if (!g_main_menu_music) {
            slog("[BGM] Failed to load main menu music: sounds/music/mainmenu.wav");
            return;
        }
    }

    g_current_music = g_main_menu_music;
    // Set menu music to 40% volume
    int menu_volume = (int)(MIX_MAX_VOLUME * 0.40f);
    Mix_VolumeMusic(g_music_muted ? 0 : menu_volume);
    if (Mix_PlayMusic(g_current_music, -1) == -1) {
        slog("[BGM] PlayMusic failed for main menu: %s", Mix_GetError());
    } else {
        slog("[BGM] Playing main menu music at volume %d", menu_volume);
    }
}

// Forward declaration: compute playable bounds; prefer terrain mesh over map AABB
static void compute_map_world_bounds_from_entity(Entity *mapEntity, World *world);
static void apply_map_bounds_clamps(void);  // Apply custom front-building clamps after bounds computation

void parse_arguments(int argc, char* argv[]);
void game_frame_delay();

void exitGame()
{
    _done = 1;
}

// Debug: global pointer to map mesh for jump pad debug
#include "gf3d_mesh.h"
Mesh* g_map_mesh_debug = NULL;
static Mesh* g_menu_sky_mesh = NULL;
static Texture* g_menu_sky_texture = NULL;

// Global map entity and resources
static Mesh* g_current_map_mesh = NULL;
static Texture* g_current_map_texture = NULL;
static Entity* g_current_map_entity = NULL;
static Mesh* g_skybox_mesh = NULL;
static Texture* g_skybox_texture = NULL;
static Entity* g_skybox_entity = NULL;
static GFC_Vector3D g_map_respawn_point = {0};
static float g_map_fall_reset_z = -1000.0f;

// Utility: find the max Z of a specific OBJ object name (returns NAN on failure)
static float find_object_max_z(const char* filepath, const char* object_name) {
    if (!filepath || !object_name) return NAN;
    FILE* fp = fopen(filepath, "r");
    if (!fp) {
        slog("[MAP] Failed to open OBJ for floor scan: %s", filepath);
        return NAN;
    }
    char line[512];
    char current_obj[256] = {0};
    int in_target = 0;
    float zMax = -1e9f;
    while (fgets(line, sizeof(line), fp)) {
        if (line[0] == 'o' && line[1] == ' ') {
            if (sscanf(line + 2, "%255s", current_obj) == 1) {
                in_target = (strcmp(current_obj, object_name) == 0);
            } else {
                in_target = 0;
            }
            continue;
        }
        if (in_target && line[0] == 'v' && line[1] == ' ') {
            float x, y, z;
            if (sscanf(line + 2, "%f %f %f", &x, &y, &z) == 3) {
                if (z > zMax) zMax = z;
            }
        }
    }
    fclose(fp);
    if (zMax <= -1e8f) return NAN;
    return zMax;
}

/**
 * @brief Load a map based on the map type and set up the map entity
 * @param map_type The type of map to load
 * @param map_entity_ptr Pointer to receive the map entity
 * @param map_floor_z_ptr Pointer to receive the computed floor Z
 * @return 1 if successful, 0 otherwise
 */
static int load_map_by_type(MapType map_type, Entity** map_entity_ptr, float* map_floor_z_ptr) {
    if (!map_entity_ptr || !map_floor_z_ptr) {
        slog("[ERROR] Invalid pointers passed to load_map_by_type");
        return 0;
    }
    
    // Clean up previous map and skybox
    if (g_current_map_mesh) {
        gf3d_mesh_free(g_current_map_mesh);
        g_current_map_mesh = NULL;
    }
    if (g_current_map_texture) {
        gf3d_texture_free(g_current_map_texture);
        g_current_map_texture = NULL;
    }
    if (g_current_map_entity) {
        entity_free(g_current_map_entity);
        g_current_map_entity = NULL;
    }
    if (g_skybox_mesh) {
        gf3d_mesh_free(g_skybox_mesh);
        g_skybox_mesh = NULL;
    }
    if (g_skybox_texture) {
        gf3d_texture_free(g_skybox_texture);
        g_skybox_texture = NULL;
    }
    if (g_skybox_entity) {
        entity_free(g_skybox_entity);
        g_skybox_entity = NULL;
    }
    
    // Get map definition
    const MapDefinition* map_def = map_manager_get_definition(map_type);
    if (!map_def) {
        slog("[ERROR] Failed to get map definition for type %d", map_type);
        return 0;
    }
    
    slog("[MAP] Loading map: %s from %s", map_def->name, map_def->meshPath);
    
    // Load mesh and texture
    Uint32 mesh_load_start = SDL_GetTicks();
    g_current_map_mesh = gf3d_mesh_load(map_def->meshPath);
    Uint32 mesh_load_time = SDL_GetTicks() - mesh_load_start;
    if (!g_current_map_mesh) {
        slog("[ERROR] Failed to load map mesh: %s", map_def->meshPath);
        return 0;
    }
    slog("[MAP] Mesh loaded in %u ms", mesh_load_time);
    
    Uint32 tex_load_start = SDL_GetTicks();
    g_current_map_texture = gf3d_texture_load(map_def->texturePath);
    Uint32 tex_load_time = SDL_GetTicks() - tex_load_start;
    if (!g_current_map_texture) {
        slog("[WARN] Failed to load map texture: %s, using default", map_def->texturePath);
        g_current_map_texture = gf3d_texture_load("images/default.png");
    }
    slog("[MAP] Texture loaded in %u ms", tex_load_time);
    
    // Load skybox if defined for this map
    if (map_def->skyboxMeshPath) {
        Uint32 skybox_mesh_start = SDL_GetTicks();
        g_skybox_mesh = gf3d_mesh_load(map_def->skyboxMeshPath);
        Uint32 skybox_mesh_time = SDL_GetTicks() - skybox_mesh_start;
        if (!g_skybox_mesh) {
            slog("[WARN] Failed to load skybox mesh: %s", map_def->skyboxMeshPath);
        } else {
            slog("[MAP] Skybox mesh loaded in %u ms", skybox_mesh_time);
        }
    }
    if (map_def->skyboxTexturePath && g_skybox_mesh) {
        Uint32 skybox_tex_start = SDL_GetTicks();
        g_skybox_texture = gf3d_texture_load(map_def->skyboxTexturePath);
        Uint32 skybox_tex_time = SDL_GetTicks() - skybox_tex_start;
        if (!g_skybox_texture) {
            slog("[WARN] Failed to load skybox texture: %s, using default", map_def->skyboxTexturePath);
            g_skybox_texture = gf3d_texture_load("images/default.png");
        }
        slog("[MAP] Skybox texture loaded in %u ms", skybox_tex_time);
    }
    
    // Create skybox entity if mesh was loaded
    if (g_skybox_mesh) {
        g_skybox_entity = entity_new();
        if (!g_skybox_entity) {
            slog("[ERROR] Failed to allocate skybox entity");
            gf3d_mesh_free(g_skybox_mesh);
            if (g_skybox_texture) gf3d_texture_free(g_skybox_texture);
            g_skybox_mesh = NULL;
            g_skybox_texture = NULL;
        } else {
            gfc_line_cpy(g_skybox_entity->name, "skybox");
            g_skybox_entity->mesh = g_skybox_mesh;
            g_skybox_entity->texture = g_skybox_texture ? g_skybox_texture : gf3d_texture_load("images/default.png");
            g_skybox_entity->position = gfc_vector3d(0, 0, 0);
            g_skybox_entity->rotation = gfc_vector3d(0, 0, 0);
            g_skybox_entity->scale = gfc_vector3d(1.0f, 1.0f, 1.0f);
            g_skybox_entity->color = GFC_COLOR_WHITE;
            slog("[MAP] Skybox entity created");
        }
    }
    
    // Create map entity
    g_current_map_entity = entity_new();
    if (!g_current_map_entity) {
        slog("[ERROR] Failed to allocate map entity");
        gf3d_mesh_free(g_current_map_mesh);
        if (g_current_map_texture) gf3d_texture_free(g_current_map_texture);
        g_current_map_mesh = NULL;
        g_current_map_texture = NULL;
        return 0;
    }
    
    // Setup entity
    gfc_line_cpy(g_current_map_entity->name, "map");
    g_current_map_entity->mesh = g_current_map_mesh;
    g_current_map_entity->texture = g_current_map_texture;
    g_current_map_entity->position = map_def->position;
    g_current_map_entity->rotation = gfc_vector3d(0, 0, 0);
    g_current_map_entity->scale = map_def->scale;
    g_current_map_entity->color = GFC_COLOR_WHITE;
    
    g_map_mesh_debug = g_current_map_mesh;  // Update debug pointer
    
    // Compute floor Z
    float floorZ = 0.0f;
    int zBuckets = 256;
    float zMin = 1e9f, zMax = -1e9f;
    
    // First pass: find min/max Z
    for (Uint32 pi = 0; pi < gfc_list_get_count(g_current_map_mesh->primitives); ++pi) {
        MeshPrimitive* prim = gfc_list_get_nth(g_current_map_mesh->primitives, pi);
        if (!prim || !prim->objData) continue;
        for (Uint32 vi = 0; vi < prim->objData->face_vert_count; ++vi) {
            float z = prim->objData->faceVertices[vi].vertex.z * g_current_map_entity->scale.z + g_current_map_entity->position.z;
            if (z < zMin) zMin = z;
            if (z > zMax) zMax = z;
        }
    }

    // Some maps (e.g., floating islands) want the top surface as "floor" for spawns
    if (map_def->use_highest_z_as_floor) {
        float targetZMax = zMax;
        if (map_def->floor_object_name) {
            float objMax = find_object_max_z(map_def->meshPath, map_def->floor_object_name);
            if (!isnan(objMax)) {
                targetZMax = objMax * g_current_map_entity->scale.z + g_current_map_entity->position.z;
                slog("[MAP] Floor sampling using object '%s': rawZ=%.3f scaledZ=%.3f", map_def->floor_object_name, objMax, targetZMax);
            } else {
                slog("[MAP] Floor object '%s' not found; falling back to mesh max Z", map_def->floor_object_name);
            }
        }
        floorZ = targetZMax + map_def->floor_offset;
        *map_floor_z_ptr = floorZ;
        *map_entity_ptr = g_current_map_entity;
        g_current_map_entity->bounds.z = floorZ;
        g_map_respawn_point = gfc_vector3d(map_def->position.x, map_def->position.y, floorZ + 2.5f);
        g_map_fall_reset_z = floorZ - (5.0f * map_def->scale.z); // allow some margin before respawn
        slog("[MAP] Using highest Z as floor: %.3f (offset %.3f)", floorZ, map_def->floor_offset);
        return 1;
    }
    
    // Second pass: histogram to find mode
    float span = (zMax - zMin);
    if (span <= 1e-4f) {
        // Degenerate or flat mesh: treat current zMin as floor directly
        float floorZ_flat = zMin;
        *map_floor_z_ptr = floorZ_flat;
        *map_entity_ptr = g_current_map_entity;
        g_current_map_entity->position.z = floorZ_flat;
        g_current_map_entity->bounds.z = floorZ_flat;
        slog("[MAP] Flat mesh detected; floorZ=%.3f", floorZ_flat);
        return 1;
    }
    float bucketSize = span / (float)zBuckets;
    int* hist = (int*)calloc(zBuckets, sizeof(int));
    for (Uint32 pi = 0; pi < gfc_list_get_count(g_current_map_mesh->primitives); ++pi) {
        MeshPrimitive* prim = gfc_list_get_nth(g_current_map_mesh->primitives, pi);
        if (!prim || !prim->objData) continue;
        for (Uint32 vi = 0; vi < prim->objData->face_vert_count; ++vi) {
            float z = prim->objData->faceVertices[vi].vertex.z * g_current_map_entity->scale.z + g_current_map_entity->position.z;
            int bucket = (int)((z - zMin) / bucketSize);
            if (bucket < 0) bucket = 0;
            if (bucket >= zBuckets) bucket = zBuckets - 1;
            hist[bucket]++;
        }
    }
    int maxCount = 0, modeBucket = 0;
    for (int i = 0; i < zBuckets; ++i) {
        if (hist[i] > maxCount) { maxCount = hist[i]; modeBucket = i; }
    }
    free(hist);
    
    floorZ = zMin + modeBucket * bucketSize;
    *map_floor_z_ptr = floorZ;
    *map_entity_ptr = g_current_map_entity;
    g_map_respawn_point = gfc_vector3d(map_def->position.x, map_def->position.y, floorZ + 2.5f);
    g_map_fall_reset_z = floorZ - (5.0f * map_def->scale.z);
    
    slog("[MAP] Map loaded successfully: %s (floor Z: %.3f)", map_def->name, floorZ);
    return 1;
}

int main(int argc, char* argv[])
{
    //local variables
    World* world;
    Mesh* mesh;
    Texture* texture;
    Mesh* mapMesh = NULL;
    Texture* mapTexture = NULL;
    Entity* mapEntity = NULL;
    Monster* dino1 = NULL;
    Entity* camera_entity = NULL;
    GFC_Vector3D lightPos = { 8, 15, 12 };
        int prev_pageup = 0, prev_pagedown = 0;
    //initialization    
    parse_arguments(argc, argv);
    init_logger("gf3d.log", 0);
    slog("gf3d begin");
    //gfc init
    gfc_input_init("config/input.cfg");

    // Audio system init and background music
    gfc_audio_init(32, 1, 1); // maxSounds=32, enableMP3=1, enableOgg=1
    g_music_muted = 0;
        GFC_Sound *jump_sfx = gfc_sound_load("sounds/jump.wav", 1.0f, -1); // Ensure max volume
        if (!jump_sfx || !jump_sfx->sound) {
            slog("Failed to load jump sound effect");
        } else {
            slog("Jump sound effect loaded");
        }
        // Load punch sound effects (two variants)
        GFC_Sound *punch1_sfx = gfc_sound_load("sounds/punch-1.wav", 1.0f, -1);
        GFC_Sound *punch2_sfx = gfc_sound_load("sounds/punch-2.wav", 1.0f, -1);
        if ((!punch1_sfx || !punch1_sfx->sound) || (!punch2_sfx || !punch2_sfx->sound)) {
            slog("Failed to load one or both punch sound effects");
        } else {
            slog("Punch sound effects loaded");
        }
        // Load slide sound effects (three variants)
        GFC_Sound *slide1_sfx = gfc_sound_load("sounds/punch-physics-slide-1.ogg", 1.0f, -1);
        GFC_Sound *slide2_sfx = gfc_sound_load("sounds/punch-physics-slide-2.ogg", 1.0f, -1);
        GFC_Sound *slide3_sfx = gfc_sound_load("sounds/punch-physics-slide-3.ogg", 1.0f, -1);
        if ((!slide1_sfx || !slide1_sfx->sound) || (!slide2_sfx || !slide2_sfx->sound) || (!slide3_sfx || !slide3_sfx->sound)) {
            slog("Failed to load one or more slide sound effects");
        } else {
            slog("Slide sound effects loaded");
        }
    // Setup controls for cam rotation with arrow keys 
    gfc_input_command_add_key("panleft", "LEFT");
    gfc_input_command_add_key("panright", "RIGHT");
    // Fallback keys cause sometimes these keys do not register

    // WASD movement will work with this
    gfc_input_command_add_key("walkleft", "a");
    gfc_input_command_add_key("walkright", "d");
    gfc_input_command_add_key("walkforward", "w");
    gfc_input_command_add_key("walkback", "s");
    // exit for later
    gfc_input_command_add_key("exit", "ESCAPE");
    // Toggle fullscreen
    gfc_input_command_add_key("togglefullscreen", "RETURN");
    // Mute music
    gfc_input_command_add_key("mute_music", "m");
    // DEBUG: hotkeys to adjust map bounds padding at runtime to find right bound space
    gfc_input_command_add_key("boundspadinc", "]");
    gfc_input_command_add_key("boundspaddec", "[");
    // DEBUG: hotkeys to adjust percentage shrink at runtime; see what size works best with world
    gfc_input_command_add_key("boundsshrinkinc", "9");
    gfc_input_command_add_key("boundsshrinkdec", "8");
    // DEBUG: map switching hotkey
    gfc_input_command_add_key("nextmap", "TAB");
    // Log bindings for movement and camera 
    {
        GFC_TextWord label = {0};
        if (gfc_input_get_command_key_label("walkforward", label)) slog("Bind: walkforward=%s", label);
        if (gfc_input_get_command_key_label("walkback", label))    slog("Bind: walkback=%s", label);
        if (gfc_input_get_command_key_label("walkleft", label))    slog("Bind: walkleft=%s", label);
        if (gfc_input_get_command_key_label("walkright", label))   slog("Bind: walkright=%s", label);
        if (gfc_input_get_command_key_label("panleft", label))     slog("Bind: panleft=%s", label);
        if (gfc_input_get_command_key_label("panright", label))    slog("Bind: panright=%s", label);
    }
    gfc_config_def_init();
    gfc_action_init(1024);
    //gf3d init
    gf3d_vgraphics_init("config/setup.cfg");
    gf2d_font_init("config/font.cfg");
    gf2d_actor_init(1000);
    // particles init
    gf3d_particle_manager_init(2048);

    //entity system init
    entity_system_init(60);
    monster_system_init(20); // Increase from 5 to 20 for more digis
    
    // Map system init
    map_manager_init();

    // Skybox resources for menu/background
    g_menu_sky_mesh = gf3d_mesh_load("models/sky/sky.obj");
    g_menu_sky_texture = gf3d_texture_load("models/sky/sky.png");
    if (!g_menu_sky_mesh || !g_menu_sky_texture) {
        slog("[MENU] Failed to load skybox resources");
    }
    
    // Main menu system init
    main_menu_init();

    //game init
    srand(SDL_GetTicks());
    slog_sync();
    slog("Mouse Actor is loading");
    gf2d_mouse_load("actors/mouse.actor");
    slog("Mouse actor loaded - cursor visible by default for main menu");
    // Don't lock mouse at start - allow user to interact with menu
    SDL_SetRelativeMouseMode(SDL_FALSE);
    mouse_locked = 0;
    // Capture mouse wheel events even if other systems poll SDL events
    SDL_AddEventWatch(sdl_wheel_watch, NULL);
    slog("Mouse wheel watch attached");
    
    // Skip loading separate terrain; collision will use map-based floor box
    world = NULL;
    slog("Skipping terrain load; using map floor collision box");
    
    // Load entity assets
    slog("Loading dino mesh and texture...");
    mesh = gf3d_mesh_load("models/player/player.obj");
    texture = gf3d_texture_load("models/player/blob_texture.png");
    if (!texture)
    {
        slog("Failed to load model texture, using default texture");
    }
    if (!mesh) {
        slog("Failed to load dino mesh!");
    } else {
        slog("mesh loaded successfully");
        // We'll set dino's Z after computing map floor
    }


// Global to store the computed map floor Z
float g_map_floor_z = 0.0f;



    
    // Map will be loaded dynamically when player selects it from the menu
    // For now, initialize to NULL - map will load in GAME_STATE_GAMEPLAY
    slog("Deferring map load until player selects map from main menu");
    mapMesh = NULL;
    mapTexture = NULL;
    mapEntity = NULL;
    g_map_floor_z = 0.0f;

    // Spawn dino (player) - will be repositioned when map loads
    // Use a default Z for now, will be adjusted when the actual map loads
    if (mesh && texture) {
        // For the menu, start with Z at 0 - will be repositioned to the actual map floor when map loads
        float dino_spawn_z = 2.0f; // Temporary position for menu
        dino1 = monster_new(mesh, texture, gfc_vector3d(0, 0, dino_spawn_z));
        if (dino1) {
            slog("Dino(player) created successfully (menu position)");
            if (dino1->entity && dino1->entity->mesh) {
                dino1->entity->scale = gfc_vector3d(1.0f, 1.0f, 1.0f);
                float expand = 1.5f;
                float boxW = dino1->entity->scale.x * expand;
                float boxH = dino1->entity->scale.y * expand;
                float boxD = dino1->entity->scale.z * expand;
                dino1->entity->bounds.x = dino1->entity->position.x - boxW/2.0f;
                dino1->entity->bounds.y = dino1->entity->position.y - boxH/2.0f;
                dino1->entity->bounds.z = dino1->entity->position.z - boxD/2.0f;
                dino1->entity->bounds.w = boxW;
                dino1->entity->bounds.h = boxH;
                dino1->entity->bounds.d = boxD;
                dino1->entity->static_bounds = 1;
            }
            slog("Spawning camera entity to follow player");
            camera_entity = camera_entity_spawn(
                gfc_vector3d(0, -20, 10),
                dino1->entity
            );
            if (camera_entity) {
                slog("Camera player follower created and working");
            }
        }
        energy_orb_spawn(gfc_vector3d(0, 0, 2.0f), ENERGY_ORB_SMALL);
    }


    // Spawn houses using new house module
    #include "house.h"
    // Houses are large (scale 9.5), so use much more padding to keep them fully on map
    float house_minX = g_map_min_x + 30.0f, house_maxX = g_map_max_x - 30.0f;
    float house_minY = g_map_min_y + 30.0f, house_maxY = g_map_max_y - 30.0f;
    Texture* tempTexture = gf3d_texture_load("images/default.png");
    
    // Note: Don't spawn gameplay entities yet - wait until player starts gameplay from menu
    // They will be spawned when transitioning from GAME_STATE_MAP_CONFIRM to GAME_STATE_GAMEPLAY
    float minX = g_map_min_x + 20.0f, maxX = g_map_max_x - 20.0f;
    float minY = g_map_min_y + 20.0f, maxY = g_map_max_y - 20.0f;

    // Spawn jump pads (medium, orange, center and random)
    #include "jump_pad.h"
    #include "powerup.h"
    slog("[JUMP PAD] minX=%.2f maxX=%.2f minY=%.2f maxY=%.2f floorZ=%.2f", minX, maxX, minY, maxY, g_map_floor_z);
    Texture* jumpPadTexture = gf3d_texture_load("images/jump_pad.png");
    Texture* powerupTexture = gf3d_texture_load("images/default.png");

    // Spawn up to 6 random crates in the world at a time
    #define MAX_CRATES 6
    GFC_Vector3D crate_scale = gfc_vector3d(1.2f, 1.2f, 1.2f);
    GFC_Color crate_brown = gfc_color(0.55f, 0.27f, 0.07f, 1.0f);

    // Track game start time for HUD timer
    Uint32 game_start_ticks = SDL_GetTicks();
    slog("Entering main game loop");
    int frame_count = 0;
    // Set global world pointer for crate/powerup logic
    g_world_ptr = world;
    
    // Track previous state for transitions
    static GameState prev_game_state = GAME_STATE_MAIN_MENU;
    
    // Track pause timing
    static Uint32 pause_start_ticks = 0;
    static Uint32 total_pause_time = 0;
    
    while (!_done)
    {
        // Handle pause time accumulation
        static int was_paused = 0;
        if (g_game_paused && !was_paused) {
            // Just paused - record start time
            pause_start_ticks = SDL_GetTicks();
            was_paused = 1;
        } else if (!g_game_paused && was_paused) {
            // Just unpaused - add to total pause time
            total_pause_time += SDL_GetTicks() - pause_start_ticks;
            was_paused = 0;
        }
        
        // Calculate elapsed time, excluding pause durations
        Uint32 elapsed_ms = SDL_GetTicks() - game_start_ticks - total_pause_time;
        GameState current_game_state = main_menu_get_state();
        
        // Detect state change
        int state_changed = (current_game_state != prev_game_state);
        if (state_changed) {
            slog("[STATE] Transitioning from %d to %d", prev_game_state, current_game_state);
            prev_game_state = current_game_state;
        }

        // If we requested a return to the main menu last frame, clean up gameplay entities now
        if (g_defer_menu_cleanup) {
            cleanup_gameplay_entities_for_menu(dino1 ? dino1->entity : NULL, camera_entity);
            // Reset session globals so next game starts clean
            reset_game_session_state();
            // Reset timer start and pause tracking so elapsed_ms starts fresh next game
            game_start_ticks = SDL_GetTicks();
            pause_start_ticks = 0;
            total_pause_time = 0;
            was_paused = 0;
            // Reset map loaded flag and map entity pointer so map will reload on next game
            g_map_loaded = 0;
            mapEntity = NULL;
            g_defer_menu_cleanup = 0;
        }
        
        // Spawn jump pads at interval (logic inside function)
            // --- Mute music logic ---
            static int prev_mute_pressed = 0;
            int mute_pressed = gfc_input_command_pressed("mute_music") || gfc_input_key_pressed("m");
            if (mute_pressed && !prev_mute_pressed) {
                g_music_muted = !g_music_muted;
                Mix_VolumeMusic(g_music_muted ? 0 : g_music_volume);
                slog("Music %s", g_music_muted ? "muted" : "unmuted");
            }
            prev_mute_pressed = mute_pressed;
        
        // Gameplay-only spawns/debug proximity checks
        if (current_game_state == GAME_STATE_GAMEPLAY && g_gameplay_entities_spawned && !g_game_paused) {
            if (g_random_jump_pads_enabled) {
                jump_pad_spawn_all(minX, maxX, minY, maxY, g_map_floor_z, jumpPadTexture);
            }
            if (g_random_crates_enabled) {
                crate_spawn_managed(minX, maxX, minY, maxY);
            }
            // Only log player and power-up bounds if they are close
            Entity* ents_dbg = entity_system_get_all_entities();
            Uint32 ents_dbg_count = entity_system_get_count();
            for (Uint32 dbg_i = 0; dbg_i < ents_dbg_count; ++dbg_i) {
                if (!ents_dbg[dbg_i]._inuse) continue;
                if (strncmp(ents_dbg[dbg_i].name, "monster", 7) == 0) {
                    for (Uint32 dbg_j = 0; dbg_j < ents_dbg_count; ++dbg_j) {
                        if (!ents_dbg[dbg_j]._inuse) continue;
                        if (strncmp(ents_dbg[dbg_j].name, "powerup", 7) == 0) {
                            float dx = ents_dbg[dbg_i].position.x - ents_dbg[dbg_j].position.x;
                            float dy = ents_dbg[dbg_i].position.y - ents_dbg[dbg_j].position.y;
                            float dz = ents_dbg[dbg_i].position.z - ents_dbg[dbg_j].position.z;
                            float dist = sqrtf(dx*dx + dy*dy + dz*dz);
                            if (dist < 5.0f) {
                                slog("[DEBUG CLOSE] Player bounds: [%.2f %.2f %.2f %.2f %.2f %.2f] pos=(%.2f %.2f %.2f)",
                                    ents_dbg[dbg_i].bounds.x, ents_dbg[dbg_i].bounds.y, ents_dbg[dbg_i].bounds.z, ents_dbg[dbg_i].bounds.w, ents_dbg[dbg_i].bounds.h, ents_dbg[dbg_i].bounds.d,
                                    ents_dbg[dbg_i].position.x, ents_dbg[dbg_i].position.y, ents_dbg[dbg_i].position.z);
                                slog("[DEBUG CLOSE] Powerup bounds: [%.2f %.2f %.2f %.2f %.2f %.2f] pos=(%.2f %.2f %.2f)",
                                    ents_dbg[dbg_j].bounds.x, ents_dbg[dbg_j].bounds.y, ents_dbg[dbg_j].bounds.z, ents_dbg[dbg_j].bounds.w, ents_dbg[dbg_j].bounds.h, ents_dbg[dbg_j].bounds.d,
                                    ents_dbg[dbg_j].position.x, ents_dbg[dbg_j].position.y, ents_dbg[dbg_j].position.z);
                            }
                        }
                    }
                }
            }
        }
        // Constantly check if things are being sent though input
        if (frame_count < 5) slog("Frame %d: Starting input update", frame_count);
        gfc_input_update();
        if (frame_count < 5) slog("Frame %d: Starting mouse update", frame_count);
        gf2d_mouse_update(); 
        if (frame_count < 5) slog("Frame %d: Starting font update", frame_count);
        gf2d_font_update();

        // Read and reset accumulated mouse wheel steps (captured by event watch)
        int wheel_steps = g_wheel_steps_accum;
        g_wheel_steps_accum = 0;

        // ===== MAIN MENU STATE MANAGEMENT =====
        
        // Update main menu logic
        if (current_game_state == GAME_STATE_MAIN_MENU || 
            current_game_state == GAME_STATE_MAP_CONFIRM ||
            current_game_state == GAME_STATE_GAMEPLAY ||
            current_game_state == GAME_STATE_LEVEL_EDITOR) {
            main_menu_update(0.016f, dino1 ? dino1->entity : NULL);  // ~60fps deltatime
        }
        
        // ===== LEVEL EDITOR STATE MANAGEMENT =====
        static int editor_initialized = 0;
        static int editor_map_loaded = 0;
        static GameState editor_prev_state = GAME_STATE_MAIN_MENU;
        
        if (current_game_state == GAME_STATE_LEVEL_EDITOR) {
            // Detect transition FROM gameplay TO editor (returning from playtest)
            int returning_from_gameplay = (editor_prev_state == GAME_STATE_GAMEPLAY && 
                                          current_game_state == GAME_STATE_LEVEL_EDITOR);
            
            // Initialize editor on first frame
            if (!editor_initialized) {
                // Clean up any lingering gameplay entities before entering editor
                cleanup_gameplay_entities_for_menu(dino1 ? dino1->entity : NULL, camera_entity);
                g_timer_expired = 0;
                g_game_paused = 0;
                
                level_editor_init();
                level_editor_start(MAP_GRASSLAND);
                
                // Show cursor for editor (MUST do this before any input handling)
                gf2d_mouse_show();
                SDL_SetRelativeMouseMode(SDL_FALSE);
                mouse_locked = 0;
                
                editor_initialized = 1;
                editor_map_loaded = 0;  // Force map reload
                slog("[EDITOR] Level editor initialized and started");
            } else if (returning_from_gameplay) {
                // Returning from playtest: reset to blank level
                slog("[EDITOR] Returning from playtest - resetting level");
                extern void level_editor_reset_level(void);
                level_editor_reset_level();
            }
            
            // Always ensure map is loaded (in case we came from gameplay)
            if (!editor_map_loaded || !mapEntity || g_current_map != MAP_GRASSLAND) {
                g_current_map = MAP_GRASSLAND;
                load_map_by_type(MAP_GRASSLAND, &mapEntity, &g_map_floor_z);
                editor_map_loaded = 1;
                slog("[EDITOR] Grassland map loaded for editor");
            }
            
            // Update editor
            level_editor_update(0.016f);
            
        } else {
            // Clean up editor when leaving editor state
            if (editor_initialized) {
                level_editor_stop();
                editor_initialized = 0;
                editor_map_loaded = 0;
                slog("[EDITOR] Level editor stopped");
            }
        }
        
        editor_prev_state = current_game_state;
        
        // Check if transitioning from MENU/CONFIRM to GAMEPLAY
        // Also force respawn if reset_game_session_state was called
        if (current_game_state == GAME_STATE_GAMEPLAY && !g_gameplay_entities_spawned) {
            // First, load the selected map if not already loaded
            // Reset map_loaded if we're starting a fresh game session
            static GameState prev_state = GAME_STATE_MAIN_MENU;
            if (prev_state != GAME_STATE_GAMEPLAY) {
                g_map_loaded = 0;  // Reset when entering gameplay from another state
                g_timer_expired = 0;  // Reset timer
                g_game_paused = 0;    // Reset pause state
            }
            prev_state = GAME_STATE_GAMEPLAY;
            
            // Load map if not loaded OR if mapEntity is NULL (was freed)
            if (!g_map_loaded || !mapEntity) {
                MapType selected_map = main_menu_get_selected_map();
                slog("[GAMEPLAY] Loading selected map: %d", selected_map);
                g_current_map = selected_map;  // Update current map tracking
                
                if (load_map_by_type(selected_map, &mapEntity, &g_map_floor_z)) {
                    slog("[GAMEPLAY] Map loaded successfully, floor Z: %.3f", g_map_floor_z);
                    g_map_loaded = 1;
                    
                    // Reposition player to the actual map floor
                    if (dino1 && dino1->entity) {
                        float new_z = g_map_floor_z + player_z_offset;
                        dino1->entity->position.z = new_z;
                        slog("[GAMEPLAY] Player repositioned to Z: %.3f", new_z);
                    }
                    
                    // Update world bounds based on the newly loaded map
                    if (mapEntity) {
                        compute_map_world_bounds_from_entity(mapEntity, world);
                    }
                } else {
                    slog("[ERROR] Failed to load selected map, using default");
                    // Fallback to grassland
                    g_current_map = MAP_GRASSLAND;
                    load_map_by_type(MAP_GRASSLAND, &mapEntity, &g_map_floor_z);
                    g_map_loaded = 1;
                }
            }
            
            // Spawn all gameplay entities now
            slog("[MENU] Transitioning to gameplay - spawning entities");
            // Recalculate spawn bounds after map bounds are finalized
            float house_spawn_minX = g_map_min_x + 30.0f, house_spawn_maxX = g_map_max_x - 30.0f;
            float house_spawn_minY = g_map_min_y + 30.0f, house_spawn_maxY = g_map_max_y - 30.0f;
            float entity_spawn_minX = g_map_min_x + 20.0f, entity_spawn_maxX = g_map_max_x - 20.0f;
            float entity_spawn_minY = g_map_min_y + 20.0f, entity_spawn_maxY = g_map_max_y - 20.0f;
            
            slog("[SPAWN] Recalculated bounds for %s: house X[%.2f, %.2f] Y[%.2f, %.2f]; entities X[%.2f, %.2f] Y[%.2f, %.2f]",
                map_manager_get_name(g_current_map),
                house_spawn_minX, house_spawn_maxX, house_spawn_minY, house_spawn_maxY,
                entity_spawn_minX, entity_spawn_maxX, entity_spawn_minY, entity_spawn_maxY);
            
            house_spawn_all(house_spawn_minX, house_spawn_maxX, house_spawn_minY, house_spawn_maxY, g_map_floor_z, tempTexture);
            #include "people.h"
            people_spawn_all(entity_spawn_minX, entity_spawn_maxX, entity_spawn_minY, entity_spawn_maxY, g_map_floor_z, tempTexture);
            
            // Spawn fixed ice zones at ICESPOT locations for the snow map
            ice_zone_spawn_fixed_locations(g_current_map, g_map_floor_z);
            
            g_gameplay_entities_spawned = 1;
            
            // Don't play music yet - wait for countdown to complete
            // play_map_bgm(g_current_map);
            
            // Reset game timer and pause tracking for actual gameplay
            game_start_ticks = SDL_GetTicks();
            pause_start_ticks = 0;
            total_pause_time = 0;
            was_paused = 0;
        }
        
        // Start music when countdown is complete (not during countdown)
        static int countdown_music_started = 0;
        if (current_game_state == GAME_STATE_GAMEPLAY && g_gameplay_entities_spawned) {
            int countdown_active = main_menu_is_countdown_active();
            if (!countdown_active && !countdown_music_started) {
                // Countdown just finished, start the map music now
                slog("[MUSIC] Countdown complete, starting map BGM");
                play_map_bgm(g_current_map);
                countdown_music_started = 1;
            }
        } else if (current_game_state != GAME_STATE_GAMEPLAY) {
            // Reset flag when leaving gameplay so music can start again next game
            countdown_music_started = 0;
        }

        // Pause toggle (gameplay only, ignore during countdown)
        // Use frame counter to debounce pause input (require 10 frames between toggles)
        static Uint32 last_pause_frame = 0;
        Uint32 current_frame = SDL_GetTicks() / 16; // ~60 fps
        int pause_pressed = gfc_input_command_pressed("pause") || gfc_input_key_pressed("ESCAPE");
        if (current_game_state == GAME_STATE_GAMEPLAY) {
            if (!main_menu_is_countdown_active() && pause_pressed && (current_frame - last_pause_frame > 10)) {
                g_game_paused = !g_game_paused;
                last_pause_frame = current_frame;
                if (g_game_paused) {
                    SDL_SetRelativeMouseMode(SDL_FALSE);
                    gf2d_mouse_show();
                    mouse_locked = 0;
                    slog("[PAUSE] Game paused");
                } else {
                    mouse_locked = 1;
                    gf2d_mouse_hide();
                    slog("[PAUSE] Game resumed");
                }
            }
        } else {
            g_game_paused = 0; // leaving gameplay clears pause
        }
        
        // Manage cursor visibility based on game state
        if (current_game_state == GAME_STATE_MAIN_MENU || current_game_state == GAME_STATE_MAP_CONFIRM || g_game_paused) {
            if (gf2d_mouse_hidden()) {
                gf2d_mouse_show();
            }
            SDL_SetRelativeMouseMode(SDL_FALSE);
            mouse_locked = 0;
        } else if (current_game_state == GAME_STATE_LEVEL_EDITOR) {
            // ALWAYS show cursor in level editor
            gf2d_mouse_show();
            SDL_SetRelativeMouseMode(SDL_FALSE);
            mouse_locked = 0;
        } else if (current_game_state == GAME_STATE_GAMEPLAY) {
            // Always hide cursor during gameplay; re-hide if it was unlocked
            if (!gf2d_mouse_hidden()) {
                gf2d_mouse_hide();
            }
            // Leave relative mouse mode under camera control (RMB), not forced here
            mouse_locked = 1;
        }

        // log to make sure inputs are being pressed
        Uint8 key_w = gfc_input_key_down("w");
        Uint8 key_a = gfc_input_key_down("a");
        Uint8 key_s = gfc_input_key_down("s");
        Uint8 key_d = gfc_input_key_down("d");
        const Uint8* keys = SDL_GetKeyboardState(NULL);
        
        // Debug: number keys 1-6 spawn each power-up at player position (GAMEPLAY ONLY)
        if (current_game_state == GAME_STATE_GAMEPLAY) {
            if (dino1 && dino1->entity) {
                // Debug key cooldowns (per key)
                static Uint32 powerup_key_last_time[6] = {0};
                Uint32 now = SDL_GetTicks();

                float px = dino1->entity->position.x;
                float py = dino1->entity->position.y;
                float pz = dino1->entity->position.z;
                float facing = dino1->entity->rotation.z;
                float spawn_dist = 6.0f;
                float fx = -sinf(facing);
                float fy =  cosf(facing);
                float spawn_x = px + fx * spawn_dist;
                float spawn_y = py + fy * spawn_dist;
                Texture* powerupTexture = gf3d_texture_load("images/default.png");

                // Count active power-ups
                int powerup_count = 0;
                Entity* ents = entity_system_get_all_entities();
                Uint32 ent_max = entity_system_get_count();
                for (Uint32 i = 0; i < ent_max; ++i) {
                    if (!ents[i]._inuse) continue;
                    if (strncmp(ents[i].name, "powerup", 7) == 0) powerup_count++;
                }

                // Only allow up to 3 power-ups at a time
                if (powerup_count < 3) {
                    // 1-second cooldown for each debug key
                    if (keys[SDL_SCANCODE_1]) {
                        slog("[DEBUG] 1 key pressed. dino1=%p dino1->entity=%p powerup_count=%d now=%u last=%u", dino1, dino1 ? dino1->entity : NULL, powerup_count, now, powerup_key_last_time[0]);
                        if (now - powerup_key_last_time[0] > 1000) {
                            slog("[DEBUG] Spawning POWERUP_SLAP at player position");
                            powerup_spawn_near_player(dino1->entity, g_map_floor_z, powerupTexture, POWERUP_SLAP);
                            powerup_key_last_time[0] = now;
                        }
                    }
                    if (keys[SDL_SCANCODE_2]) {
                        if (now - powerup_key_last_time[1] > 1000) {
                            slog("[DEBUG] Spawning POWERUP_CHAIN at player position");
                            powerup_spawn_near_player(dino1->entity, g_map_floor_z, powerupTexture, POWERUP_CHAIN);
                            powerup_key_last_time[1] = now;
                        }
                    }
                    if (keys[SDL_SCANCODE_3]) {
                        if (now - powerup_key_last_time[2] > 1000) {
                            slog("[DEBUG] Spawning POWERUP_THUNDER at player position");
                            powerup_spawn_near_player(dino1->entity, g_map_floor_z, powerupTexture, POWERUP_THUNDER);
                            powerup_key_last_time[2] = now;
                        }
                    }
                    if (keys[SDL_SCANCODE_4]) {
                        if (now - powerup_key_last_time[3] > 1000) {
                            slog("[DEBUG] Spawning POWERUP_SLOW at player position");
                            powerup_spawn_near_player(dino1->entity, g_map_floor_z, powerupTexture, POWERUP_SLOW);
                            powerup_key_last_time[3] = now;
                        }
                    }
                }
            }
        }
        Uint8 cmd_wf = gfc_input_command_down("walkforward");
        Uint8 cmd_wb = gfc_input_command_down("walkback");
        Uint8 cmd_wl = gfc_input_command_down("walkleft");
        Uint8 cmd_wr = gfc_input_command_down("walkright");
        Uint8 cmd_pl = gfc_input_command_down("panleft");
        Uint8 cmd_pr = gfc_input_command_down("panright");
        int mouse_lmb = gf2d_mouse_button_state(0); // Use state instead of pressed since mouse is hidden
        player_input_active = (key_w || key_a || key_s || key_d || cmd_wf || cmd_wb || cmd_wl || cmd_wr);
        if (key_w || key_a || key_s || key_d || cmd_wf || cmd_wb || cmd_wl || cmd_wr || cmd_pl || cmd_pr || mouse_lmb)
        {
            slog("Input active: keys[w=%i a=%i s=%i d=%i] cmds[wf=%i wb=%i wl=%i wr=%i pl=%i pr=%i] mouse[lmb=%i]",
                 key_w,key_a,key_s,key_d, cmd_wf,cmd_wb,cmd_wl,cmd_wr, cmd_pl,cmd_pr, mouse_lmb);
        }
            // Debug: Levitate player up/down with Page Up/Page Down keys (persistent offset, only on key press)
            const Uint8* keystate = SDL_GetKeyboardState(NULL);
            float z_step = 0.05f;
            int cur_pageup = keystate[SDL_SCANCODE_PAGEUP];
            int cur_pagedown = keystate[SDL_SCANCODE_PAGEDOWN];
            if (cur_pageup && !prev_pageup) debug_z_offset += z_step;
            if (cur_pagedown && !prev_pagedown) debug_z_offset -= z_step;
            prev_pageup = cur_pageup;
            prev_pagedown = cur_pagedown;
            // No longer apply offset to player Z directly; now applied in entity_get_floor_position
            if ((cur_pageup || cur_pagedown) && dino1 && dino1->entity) {
                slog("DEBUG: Floor Z offset: %.3f", debug_z_offset);
            }
        
        // Only run world updates while actively in gameplay and not paused
        int gameplay_active = (current_game_state == GAME_STATE_GAMEPLAY && !g_game_paused);
        if (gameplay_active) {
            // Update all thinking, entity
            entity_system_think_all();
            // Apply ice/slippery effect to entities inside ice areas
            Entity* ents = entity_system_get_all_entities();
            Uint32 ent_max = entity_system_get_count();
            for (Uint32 i = 0; i < ent_max; ++i) {
                if (!ents[i]._inuse) continue;
                if (strncmp(ents[i].name, "ice_area", 8) != 0) continue;
                // The ice area box should be centered at position and match the scale
                GFC_Box ice_box;
                ice_box.x = ents[i].position.x - ents[i].scale.x * 0.5f;
                ice_box.y = ents[i].position.y - ents[i].scale.y * 0.5f;
                ice_box.z = ents[i].position.z - ents[i].scale.z * 0.5f;
                ice_box.w = ents[i].scale.x;
                ice_box.h = ents[i].scale.y;
                ice_box.d = ents[i].scale.z;
                slog("[ICE DEBUG] Ice area box: pos=(%.2f, %.2f, %.2f) size=(%.2f, %.2f, %.2f)", ice_box.x, ice_box.y, ice_box.z, ice_box.w, ice_box.h, ice_box.d);
                // For each entity, check overlap and apply slipperiness
                for (Uint32 j = 0; j < ent_max; ++j) {
                    if (!ents[j]._inuse) continue;
                    if (strncmp(ents[j].name, "ice_area", 8) == 0) continue;
                    int isPlayer = (strncmp(ents[j].name, "monster", 7) == 0);
                    slog("[ICE DEBUG] Entity[%u] name=%s pos=(%.2f, %.2f, %.2f) bounds=(%.2f, %.2f, %.2f, %.2f, %.2f, %.2f)", j, ents[j].name, ents[j].position.x, ents[j].position.y, ents[j].position.z, ents[j].bounds.x, ents[j].bounds.y, ents[j].bounds.z, ents[j].bounds.w, ents[j].bounds.h, ents[j].bounds.d);
                    int inIceZone = gfc_box_overlap(ice_box, ents[j].bounds);
                    slog("[ICE DEBUG] Entity[%u] name=%s inIceZone=%d", j, ents[j].name, inIceZone);
                    if (inIceZone) {
                        // Apply slippery effect: reduce friction, increase velocity persistence
                        // Only affect player, house, and people entities
                        if (
                            isPlayer ||
                            strncmp(ents[j].name, "house", 5) == 0 ||
                            strncmp(ents[j].name, "guy", 3) == 0
                        ) {
                            ents[j].velocity.x *= 2.5f; // much more slippery
                            ents[j].velocity.y *= 2.5f;
                            ents[j].velocity.z *= 1.5f; // more vertical slip
                            if (isPlayer) {
                                slog("[ICE ZONE] Player is inside the ice zone at (%.2f, %.2f, %.2f)", ents[j].position.x, ents[j].position.y, ents[j].position.z);
                            }
                        }
                    } else if (isPlayer) {
                        slog("[ICE ZONE] Player is NOT in the ice zone at (%.2f, %.2f, %.2f)", ents[j].position.x, ents[j].position.y, ents[j].position.z);
                    }
                }
            }
            // Apply sticky effect to entities inside sticky areas
            for (Uint32 i = 0; i < ent_max; ++i) {
                if (!ents[i]._inuse) continue;
                if (strncmp(ents[i].name, "sticky_area", 11) != 0) continue;
                // The sticky area box should be centered at position and match the scale
                GFC_Box sticky_box;
                sticky_box.x = ents[i].position.x - ents[i].scale.x * 0.5f;
                sticky_box.y = ents[i].position.y - ents[i].scale.y * 0.5f;
                sticky_box.z = ents[i].position.z - ents[i].scale.z * 0.5f;
                sticky_box.w = ents[i].scale.x;
                sticky_box.h = ents[i].scale.y;
                sticky_box.d = ents[i].scale.z;
                // For each entity, check overlap and apply sticky effect
                for (Uint32 j = 0; j < ent_max; ++j) {
                    if (!ents[j]._inuse) continue;
                    if (strncmp(ents[j].name, "sticky_area", 11) == 0) continue;
                    if (gfc_box_overlap(sticky_box, ents[j].bounds)) {
                        // Only affect player, house, and people entities
                        if (
                            strncmp(ents[j].name, "monster", 7) == 0 ||
                            strncmp(ents[j].name, "house", 5) == 0 ||
                            strncmp(ents[j].name, "guy", 3) == 0
                        ) {
                            ents[j].velocity.x *= 0.03f; // extremely slow
                            ents[j].velocity.y *= 0.03f;
                            ents[j].velocity.z *= 0.10f; // vertical movement nearly stopped
                            ents[j].can_jump = 0; // jumping disabled
                        }
                    }
                }
            }
            
            // NOTE: We rely on entity.c friction system to manage velocity
            // DO NOT zero lateral velocity here - knockback from crates needs to persist
            // The friction code in entity.c will handle stopping lateral velocity when
            // the player is on ground with no input via the player_input_active flag
            
            entity_system_update_all();

            // Respawn player and wandering entities if they fall off the islands
            Entity* ents_all = entity_system_get_all_entities();
            Uint32 ents_all_max = entity_system_get_count();
            for (Uint32 r = 0; r < ents_all_max; ++r) {
                if (!ents_all[r]._inuse) continue;
                int is_player = (strncmp(ents_all[r].name, "monster", 7) == 0);
                int is_wanderer = (strncmp(ents_all[r].name, "guy", 3) == 0);
                if (!is_player && !is_wanderer) continue;
                if (ents_all[r].position.z < g_map_fall_reset_z) {
                    ents_all[r].position = g_map_respawn_point;
                    ents_all[r].velocity = gfc_vector3d(0,0,0);
                    // Keep bounds consistent after teleport
                    float halfW = ents_all[r].bounds.w * 0.5f;
                    float halfH = ents_all[r].bounds.h * 0.5f;
                    float halfD = ents_all[r].bounds.d * 0.5f;
                    ents_all[r].bounds.x = g_map_respawn_point.x - halfW;
                    ents_all[r].bounds.y = g_map_respawn_point.y - halfH;
                    ents_all[r].bounds.z = g_map_respawn_point.z - halfD;
                    slog("[RESPAWN] %s fell below %.2f and was returned to island center (%.2f, %.2f, %.2f)",
                         ents_all[r].name, g_map_fall_reset_z, g_map_respawn_point.x, g_map_respawn_point.y, g_map_respawn_point.z);
                }
            }
        }
        
        // ===== ONLY PROCESS GAMEPLAY WHEN NOT IN MENU STATES =====
        if (main_menu_get_state() == GAME_STATE_GAMEPLAY) {
        
        if (frame_count < 5) {
            slog("[GAMEPLAY BLOCK] Entered GAMEPLAY state block - camera controls SHOULD be active");
        }

        if (g_game_paused) {
            goto gameplay_paused_skip;
        }
        
        // Skip gameplay physics/movement during countdown
        int countdown_active = main_menu_is_countdown_active();
        
        // Player movement: WASD moves the dino on the ground plane (XY), Z controlled by gravity/jump with floor collision
        if (dino1 && dino1->entity && !countdown_active)
        {
            float moveSpeed = 0.42f; // units/frame (20% increase)
            if (g_power_speed_active && SDL_GetTicks() < g_power_speed_end_time) {
                moveSpeed *= SPEED_BOOST_FACTOR;
            } else if (g_power_speed_active) {
                g_power_speed_active = 0;
            }

            // Power-up pickup logic (Speed Boost)
            Entity* ents = entity_system_get_all_entities();
            Uint32 ent_max = entity_system_get_count();
            for (Uint32 i = 0; i < ent_max; ++i) {
                if (!ents[i]._inuse) continue;
                if (strncmp(ents[i].name, "powerup", 7) == 0) {
                    PowerupData* pdata = (PowerupData*)ents[i].data;
                    if (!pdata) continue;
                    if (pdata->type == POWERUP_SPEED && entity_bounds_overlap(dino1->entity, &ents[i])) {
                        g_power_speed_active = 1;
                        g_power_speed_end_time = SDL_GetTicks() + SPEED_BOOST_DURATION_MS;
                        snprintf(g_powerup_hud_msg, POWERUP_HUD_MSG_MAX, "Speed Boost! (10s)");
                        g_powerup_hud_msg_time = SDL_GetTicks();
                        ents[i]._inuse = 0; // Remove power-up
                        slog("[POWERUP] Picked up SPEED BOOST");
                    }
                }
            }

            // Debug: number keys 1-6 spawn each power-up at player position
            // Make sure now and powerup_key_last_time are in scope
            static Uint32 powerup_key_last_time[6] = {0};
            Uint32 now = SDL_GetTicks();
            if (keys[SDL_SCANCODE_5]) {
                if (now - powerup_key_last_time[4] > 1000) {
                    slog("[DEBUG] Spawning POWERUP_SPEED at player position");
                    powerup_spawn_near_player(dino1->entity, g_map_floor_z, powerupTexture, POWERUP_SPEED);
                    powerup_key_last_time[4] = now;
                }
            }
            const float FOOT_OFFSET = 0.2f; // small lift to avoid z-fighting
            // TODO: get collision flooring to work with world map
            const float GRAVITY = -0.23f;    // units/frame^2 (increase for faster fall)
            const float JUMP_IMPULSE = 4.13f; // reduced from 8.5 for lower jump height

            GFC_Vector3D p = dino1->entity->position;
            GFC_Vector3D prev = p;
            int was_on_ground = g_dino_on_ground;
            // Camera-relative movement on the XY plane
            int in_left  = (gfc_input_command_down("walkleft")    || gfc_input_key_down("a")) ? 1 : 0;
            int in_right = (gfc_input_command_down("walkright")   || gfc_input_key_down("d")) ? 1 : 0;
            int in_fwd   = (gfc_input_command_down("walkforward") || gfc_input_key_down("w")) ? 1 : 0;
            int in_back  = (gfc_input_command_down("walkback")    || gfc_input_key_down("s")) ? 1 : 0;

            int axis_right = in_right - in_left; // +1 right, -1 left
            int axis_fwd   = in_fwd   - in_back; // +1 forward, -1 back

            if (axis_right || axis_fwd) {
                Entity* cam_e = camera_entity_get();
                float cam_a = cam_e ? camera_entity_get_angle(cam_e) : 0.0f;
                // Build camera-space basis on ground plane
                float fx = -sinf(cam_a); // forward X
                float fy =  cosf(cam_a); // forward Y
                float rx =  cosf(cam_a); // right X
                float ry =  sinf(cam_a); // right Y
                float dx = (rx * axis_right + fx * axis_fwd) * moveSpeed;
                float dy = (ry * axis_right + fy * axis_fwd) * moveSpeed;
                p.x += dx;
                p.y += dy;
            }
            
            // Attack trigger: left mouse click starts a quick spin attack
            // Use state check + manual edge detection since mouse is hidden (gf2d_mouse_button_pressed returns 0 when hidden)
            static int lmb_last_state = 0;
            int lmb_state = gf2d_mouse_button_state(0);
            int lmb_pressed = (lmb_state && !lmb_last_state);
            lmb_last_state = lmb_state;
            
            if (lmb_pressed) slog("LMB pressed detected! attack_active=%d", g_dino_attack_active);
            if (!g_dino_attack_active && lmb_pressed)
            {
                g_dino_attack_active = 1;
                g_dino_attack_frames_left = 12; // quick spin over ~12 frames
                g_dino_attack_spin_per_frame = (float)(2.0 * GFC_PI) / (float)g_dino_attack_frames_left; // one full rotation
                slog("Attack: spin start (%d frames, %.3f rad/frame)", g_dino_attack_frames_left, g_dino_attack_spin_per_frame);
                g_attack_burst_frames = 1; // trigger a one-frame burst in render
                // Play punch-1 (whiff) sound on attack start
                if (punch1_sfx && punch1_sfx->sound) {
                    Mix_VolumeChunk(punch1_sfx->sound, MIX_MAX_VOLUME);
                    Mix_PlayChannel(-1, punch1_sfx->sound, 0);
                }
            }

            // Floor detection via downward ray against world + map geometry
            GFC_Vector3D floorContact = {0};
            float floorZ = 0.0f;
            if (entity_get_floor_position(dino1->entity, world, &floorContact)) {
                floorZ = floorContact.z + FOOT_OFFSET;
            } else {
                // Fallback to plane at z=0
                floorZ = 0.0f + FOOT_OFFSET;
            }

            // jumping
            if ((gfc_input_command_pressed("jump") || gfc_input_key_pressed("SPACE")) && g_dino_on_ground)
            {
                dino1->entity->velocity.z = JUMP_IMPULSE;
                g_dino_on_ground = 0;
                slog("Jump! vz=%.2f", dino1->entity->velocity.z);
                    if (jump_sfx && jump_sfx->sound) {
                        slog("Playing jump sound (Mix_Chunk*=%p)", jump_sfx->sound);
                        Mix_VolumeChunk(jump_sfx->sound, MIX_MAX_VOLUME); // Set chunk volume to max
                        Mix_PlayChannel(-1, jump_sfx->sound, 0); // Play jump sound once
                    }
            }

            // Apply gravity & vertical movement only when countdown is not active
            if (!countdown_active) {
                dino1->entity->velocity.z += GRAVITY;
                p.z += dino1->entity->velocity.z;
            }

            // Floor collision clamp
            if (p.z < floorZ)
            {
                p.z = floorZ;
                if (dino1->entity->velocity.z < 0) dino1->entity->velocity.z = 0;
                if (!g_dino_on_ground) slog("Landed at z=%.2f (floorZ=%.2f)", p.z, floorZ);
                g_dino_on_ground = 1;
                if (!was_on_ground) { g_landing_puff_frames = 6; }
            }
            else
            {
                g_dino_on_ground = 0;
            }

            dino1->entity->position = p;
            // Spin attack animation: overrides facing rotation while active
            if (g_dino_attack_active && g_dino_attack_frames_left > 0)
            {
                dino1->entity->rotation.z += g_dino_attack_spin_per_frame;
                g_dino_attack_frames_left--;
                if (g_dino_attack_frames_left <= 0)
                {
                    g_dino_attack_active = 0;
                    slog("Attack: spin end");
                }
            }
            // Face the direction of movement when not attacking; rotate around Z to match planar movement
            float dx = p.x - prev.x;
            float dy = p.y - prev.y;
            if (!g_dino_attack_active && ((dx != 0.0f) || (dy != 0.0f)))
            {
                // invert Y to fix front/back movement without affecting left/right
                float angle = atan2f(dx, -dy);
                dino1->entity->rotation.z = angle;
                slog("Dino facing: rot.z=%.3f rad", angle);
            }
            if ((p.x != prev.x) || (p.y != prev.y) || (p.z != prev.z))
            {
                slog("Dino moved: pos=(%.2f, %.2f, %.2f)", p.x, p.y, p.z);
            }
        }

        // Handle camera rotation: hold RMB and move mouse to rotate
        Entity* cam_ent = camera_entity_get();
        if (cam_ent) {
            static int camera_debug_logged = 0;
            if (!camera_debug_logged) {
                slog("[CAMERA] cam_ent found, camera controls should work");
                camera_debug_logged = 1;
            }
            
            static int rmb_last_state = 0;
            static int relative_mode_enabled = 0;
            // Use SDL button mask directly (SDL_BUTTON_RIGHT), gf2d maps don't align for RMB
            int rmb_state = (SDL_GetMouseState(NULL, NULL) & SDL_BUTTON(SDL_BUTTON_RIGHT)) != 0;

            // Toggle SDL relative mouse mode on RMB press/release for unconstrained rotation
            if (rmb_state && !rmb_last_state) {
                if (!relative_mode_enabled) {
                    SDL_SetRelativeMouseMode(SDL_TRUE);
                    relative_mode_enabled = 1;
                    slog("Camera: RMB engage, relative mouse ON");
                }
            } else if (!rmb_state && rmb_last_state) {
                if (relative_mode_enabled) {
                    SDL_SetRelativeMouseMode(SDL_FALSE);
                    relative_mode_enabled = 0;
                    slog("Camera: RMB release, relative mouse OFF");
                }
            }

            if (rmb_state) {
                // RMB held: rotate camera based on horizontal mouse relative movement
                int relx = 0, rely = 0;
                SDL_GetRelativeMouseState(&relx, &rely);
                if (relx != 0) {
                    float rotation_speed = 0.005f; // sensitivity tuning
                    float delta = -(float)relx * rotation_speed;
                    camera_entity_adjust_angle(cam_ent, delta);
                    slog("[CAMERA RMB-ROTATE] dx=%d (delta=%.4f)", relx, delta);
                    // Re-think camera immediately to apply changes this frame
                    camera_entity_think(cam_ent);
                }
                if (rely != 0) {
                    // Adjust camera height with vertical mouse while RMB held
                    float height_speed = 0.02f; // sensitivity for height adjust
                    float hdelta = -(float)rely * height_speed; // mouse up => increase height
                    camera_entity_adjust_height(cam_ent, hdelta);
                    slog("[CAMERA RMB-HEIGHT] dy=%d (delta=%.3f)", rely, hdelta);
                    // Re-think camera immediately to apply changes this frame
                    camera_entity_think(cam_ent);
                }
            }

            rmb_last_state = rmb_state;

            // Fallback: arrow keys still work for camera rotation
            if (gfc_input_command_down("panleft")) {
                camera_entity_adjust_angle(cam_ent, 0.02f);
                slog("[CAMERA ARROW-LEFT] rotating left");
                // Re-think camera immediately to apply changes this frame
                camera_entity_think(cam_ent);
            }
            if (gfc_input_command_down("panright")) {
                camera_entity_adjust_angle(cam_ent, -0.02f);
                slog("[CAMERA ARROW-RIGHT] rotating right");
                // Re-think camera immediately to apply changes this frame
                camera_entity_think(cam_ent);
            }
            // Mouse wheel zoom
            if (wheel_steps != 0) {
                float wheel_zoom_speed = 1.2f; // distance units per wheel step
                float d = -(float)wheel_steps * wheel_zoom_speed; // up => zoom in (reduce distance)
                camera_entity_adjust_distance(cam_ent, d);
                slog("[CAMERA WHEEL] steps=%d (delta=%.3f) distance=%.1f", wheel_steps, d, 
                     ((CameraEntityData*)cam_ent->data)->followDistance);
                // Re-think camera immediately to apply changes this frame
                camera_entity_think(cam_ent);
            }
            // No arrow up/down height fallback per current controls preference

            // Safety: ensure relative mode is disabled if exiting while held
            if (_done && relative_mode_enabled) {
                SDL_SetRelativeMouseMode(SDL_FALSE);
                relative_mode_enabled = 0;
            }
        }

        // Check for entity collisions
        Entity* entityList = entity_system_get_all_entities();
        static int player_energy = 0;
        if (entityList) {
            for (int i = 0; i < entity_system_get_count(); i++) {
                if (!entityList[i]._inuse) continue;
                // Check collision with other entities, including map (floor) for all
                for (int j = i + 1; j < entity_system_get_count(); j++) {
                    if (!entityList[j]._inuse) continue;
                    // Prevent physics/collision effects for ice_area and sticky_area
                    int i_is_ice = (strncmp(entityList[i].name, "ice_area", 8) == 0);
                    int j_is_ice = (strncmp(entityList[j].name, "ice_area", 8) == 0);
                    int i_is_sticky = (strncmp(entityList[i].name, "sticky_area", 11) == 0);
                    int j_is_sticky = (strncmp(entityList[j].name, "sticky_area", 11) == 0);
                    if (i_is_ice || j_is_ice || i_is_sticky || j_is_sticky) {
                        // Do not apply any physics/collision effects to ice_area or sticky_area
                        continue;
                    }
                    // Player consumes energy orb
                    int i_is_player = (strncmp(entityList[i].name, "monster", 7) == 0);
                    int j_is_player = (strncmp(entityList[j].name, "monster", 7) == 0);
                    int i_is_orb = (strncmp(entityList[i].name, "energy_orb", 10) == 0);
                    int j_is_orb = (strncmp(entityList[j].name, "energy_orb", 10) == 0);
                    if (i_is_player && j_is_orb && entityList[j]._inuse && entity_bounds_overlap(&entityList[i], &entityList[j])) {
                        // Consume orb
                        player_energy++;
                        slog("[ORB] Player consumed orb at (%.2f, %.2f, %.2f). Energy: %d", entityList[j].position.x, entityList[j].position.y, entityList[j].position.z, player_energy);
                        entityList[j]._inuse = 0;
                        continue;
                    } else if (j_is_player && i_is_orb && entityList[i]._inuse && entity_bounds_overlap(&entityList[j], &entityList[i])) {
                        // Consume orb
                        player_energy++;
                        slog("[ORB] Player consumed orb at (%.2f, %.2f, %.2f). Energy: %d", entityList[i].position.x, entityList[i].position.y, entityList[i].position.z, player_energy);
                        entityList[i]._inuse = 0;
                        continue;
                    }
                    if (collision_entity_intersect(&entityList[i], &entityList[j])) {
                        // Restore full collision logic for all other entities
                        slog("[COLLISION] i=%d (%s) <-> j=%d (%s)", i, entityList[i].name, j, entityList[j].name);
                        // Identify jump pad entities
                        int i_is_jump_pad = (strncmp(entityList[i].name, "jump_pad", 8) == 0);
                        int j_is_jump_pad = (strncmp(entityList[j].name, "jump_pad", 8) == 0);
                        int i_is_player = (strncmp(entityList[i].name, "monster", 7) == 0);
                        int j_is_player = (strncmp(entityList[j].name, "monster", 7) == 0);
                        int i_is_future_player = (strncmp(entityList[i].name, "future_player", 13) == 0);
                        int j_is_future_player = (strncmp(entityList[j].name, "future_player", 13) == 0);
                        int i_is_map = (strncmp(entityList[i].name, "map", 3) == 0);
                        int j_is_map = (strncmp(entityList[j].name, "map", 3) == 0);
                        int i_is_target = (strncmp(entityList[i].name, "house", 5) == 0 || strncmp(entityList[i].name, "guy", 3) == 0);
                        int j_is_target = (strncmp(entityList[j].name, "house", 5) == 0 || strncmp(entityList[j].name, "guy", 3) == 0);
                        int i_is_powerup = (strncmp(entityList[i].name, "powerup", 7) == 0);
                        int j_is_powerup = (strncmp(entityList[j].name, "powerup", 7) == 0);

                        // Jump pad launch effect: monster player collides with jump pad
                        int j_is_bounceable = (j_is_player || j_is_target);
                        int i_is_bounceable = (i_is_player || i_is_target);
                        if (i_is_jump_pad && j_is_bounceable && !(j_is_map || j_is_powerup || j_is_jump_pad)) {
                            entityList[j].velocity.z = 8.0f; // Launch entity upward
                            if (j_is_player && jump_sfx && jump_sfx->sound) {
                                slog("Playing jump sound (jump pad launch)");
                                Mix_VolumeChunk(jump_sfx->sound, MIX_MAX_VOLUME);
                                Mix_PlayChannel(-1, jump_sfx->sound, 0);
                            }
                            continue;
                        } else if (j_is_jump_pad && i_is_bounceable && !(i_is_map || i_is_powerup || i_is_jump_pad)) {
                            entityList[i].velocity.z = 8.0f; // Launch entity upward
                            if (i_is_player && jump_sfx && jump_sfx->sound) {
                                slog("Playing jump sound (jump pad launch)");
                                Mix_VolumeChunk(jump_sfx->sound, MIX_MAX_VOLUME);
                                Mix_PlayChannel(-1, jump_sfx->sound, 0);
                            }
                            continue;
                        }

                        // Power-up pickup: player collides with power-up
                        if (i_is_player && j_is_powerup && entityList[j]._inuse) {
                            PowerupData* pdata = (PowerupData*)entityList[j].data;
                            slog("[POWERUP PICKUP DEBUG] Player entity %d (%s) overlapped powerup entity %d (type %d) bounds: player [%.2f %.2f %.2f %.2f %.2f %.2f], powerup [%.2f %.2f %.2f %.2f %.2f %.2f]", i, entityList[i].name, j, pdata ? pdata->type : -1, entityList[i].bounds.x, entityList[i].bounds.y, entityList[i].bounds.z, entityList[i].bounds.w, entityList[i].bounds.h, entityList[i].bounds.d, entityList[j].bounds.x, entityList[j].bounds.y, entityList[j].bounds.z, entityList[j].bounds.w, entityList[j].bounds.h, entityList[j].bounds.d);
                            if (pdata) {
                                if (pdata->type == POWERUP_SLAP) {
                                    g_power_slap_hits_left = 3;
                                    slog("[POWERUP] Power Slap activated: next 3 hits double knockback");
                                } else if (pdata->type == POWERUP_CHAIN) {
                                    g_power_chain_attacks_left = 1;
                                    slog("[POWERUP] Chain Slap activated: next attack bounces to 3 targets");
                                } else if (pdata->type == POWERUP_THUNDER) {
                                    g_power_thunder_ready = 1;
                                    slog("[POWERUP] Thunder Clap activated: next attack hits all targets!");
                                } else if (pdata->type == POWERUP_SLOW) {
                                    g_power_slow_active = 1;
                                    g_power_slow_end_time = SDL_GetTicks() + SLOW_MOTION_DURATION_MS;
                                    slog("[POWERUP] Slow Motion activated: everything is 50%% slower for 10 seconds");
                                }
                                snprintf(g_powerup_hud_msg, POWERUP_HUD_MSG_MAX, "%s", powerup_type_name(pdata->type));
                                g_powerup_hud_msg_time = SDL_GetTicks();
                            } else {
                                slog("[POWERUP PICKUP DEBUG] Powerup data is NULL (should not happen)");
                            }
                            entityList[j]._inuse = 0;
                            slog("[POWERUP] Player picked up power-up type %d (entity j)", pdata ? pdata->type : -1);
                            continue;
                        } else if (j_is_player && i_is_powerup && entityList[i]._inuse) {
                            PowerupData* pdata = (PowerupData*)entityList[i].data;
                            if (pdata) {
                                if (pdata->type == POWERUP_SLAP) {
                                    g_power_slap_hits_left = 3;
                                    slog("[POWERUP] Power Slap activated: next 3 hits double knockback");
                                } else if (pdata->type == POWERUP_CHAIN) {
                                    g_power_chain_attacks_left = 1;
                                    slog("[POWERUP] Chain Slap activated: next attack bounces to 3 targets");
                                } else if (pdata->type == POWERUP_THUNDER) {
                                    g_power_thunder_ready = 1;
                                    slog("[POWERUP] Thunder Clap activated: next attack hits all targets!");
                                } else if (pdata->type == POWERUP_SLOW) {
                                    g_power_slow_active = 1;
                                    g_power_slow_end_time = SDL_GetTicks() + SLOW_MOTION_DURATION_MS;
                                    slog("[POWERUP] Slow Motion activated: everything is 50%% slower for 10 seconds");
                                }
                                snprintf(g_powerup_hud_msg, POWERUP_HUD_MSG_MAX, "%s", powerup_type_name(pdata->type));
                                g_powerup_hud_msg_time = SDL_GetTicks();
                            }
                            entityList[i]._inuse = 0;
                            slog("[POWERUP] Player picked up power-up type %d (entity i)", pdata ? pdata->type : -1);
                            continue;
                        }

                        // Prevent push/attack logic for jump pads
                        if (i_is_jump_pad || j_is_jump_pad) {
                            continue;
                        }
                        // Prevent push/attack logic for power-ups (player should go through)
                        if (i_is_powerup || j_is_powerup) {
                            continue;
                        }

                        // Only push if at least one is not the map (so trees, player, houses, etc. get pushed by the floor)
                        if (i_is_map && j_is_map) continue;

                        GFC_Vector3D diff = gfc_vector3d_subbed(entityList[i].position, entityList[j].position);
                        diff.z = 0.0f; // do not push up/down
                        if (diff.x != 0.0f || diff.y != 0.0f) {
                            gfc_vector3d_normalize(&diff);
                        }

                        // Player attack: if player is attacking and collides with house/person/crate, apply effects
                        float attack_impulse = 2.5f;
                        float actual_attack_impulse = attack_impulse;
                        // Crate break logic: break crate if monster player attacks and collides
                        int i_is_crate = (strncmp(entityList[i].name, "crate", 5) == 0);
                        int j_is_crate = (strncmp(entityList[j].name, "crate", 5) == 0);
                        if (g_dino_attack_active) {
                            // Break crate if monster player collides with it; let crate.c handle powerup spawn
                            if (i_is_player && j_is_crate && entityList[j]._inuse) {
                                if (entityList[j].data) {
                                    CrateData* cdata = (CrateData*)entityList[j].data;
                                    slog("[CRATE ATTACK TRACE] Attempting to break crate '%s' at (%.2f, %.2f, %.2f): state=%d", entityList[j].name, entityList[j].position.x, entityList[j].position.y, entityList[j].position.z, cdata->state);
                                    if (cdata->state == 0) {
                                        cdata->state = 1;
                                        slog("[CRATE] Player attack detected: crate '%s' at (%.2f, %.2f, %.2f) marked as broken", entityList[j].name, entityList[j].position.x, entityList[j].position.y, entityList[j].position.z);
                                        // Play punch-2 (hit) sound when hitting crate
                                        if (punch2_sfx && punch2_sfx->sound) {
                                            Mix_VolumeChunk(punch2_sfx->sound, MIX_MAX_VOLUME);
                                            Mix_PlayChannel(-1, punch2_sfx->sound, 0);
                                        }
                                    }
                                }
                                continue;
                            } else if (j_is_player && i_is_crate && entityList[i]._inuse) {
                                if (entityList[i].data) {
                                    CrateData* cdata = (CrateData*)entityList[i].data;
                                    slog("[CRATE ATTACK TRACE] Attempting to break crate '%s' at (%.2f, %.2f, %.2f): state=%d", entityList[i].name, entityList[i].position.x, entityList[i].position.y, entityList[i].position.z, cdata->state);
                                    if (cdata->state == 0) {
                                        cdata->state = 1;
                                        slog("[CRATE] Player attack detected: crate '%s' at (%.2f, %.2f, %.2f) marked as broken", entityList[i].name, entityList[i].position.x, entityList[i].position.y, entityList[i].position.z);
                                        // Play punch-2 (hit) sound when hitting crate
                                        if (punch2_sfx && punch2_sfx->sound) {
                                            Mix_VolumeChunk(punch2_sfx->sound, MIX_MAX_VOLUME);
                                            Mix_PlayChannel(-1, punch2_sfx->sound, 0);
                                        }
                                    }
                                }
                                continue;
                            }
                            int did_thunder = 0;
                            if (g_power_thunder_ready > 0) {
                                int player_idx = -1;
                                if (i_is_player && j_is_target) player_idx = i;
                                else if (j_is_player && i_is_target) player_idx = j;
                                if (player_idx >= 0) {
                                    int hits = 0;
                                    for (int k = 0; k < entity_system_get_count(); ++k) {
                                        if (!entityList[k]._inuse) continue;
                                        if (!(strncmp(entityList[k].name, "house", 5) == 0 || strncmp(entityList[k].name, "guy", 3) == 0)) continue;
                                        float angle = ((float)rand() / (float)RAND_MAX) * 2.0f * (float)GFC_PI;
                                        float nx = cosf(angle);
                                        float ny = sinf(angle);
                                        float thunder_impulse = actual_attack_impulse * 5.0f;
                                        entityList[k].velocity.x += nx * thunder_impulse;
                                        entityList[k].velocity.y += ny * thunder_impulse;
                                        hits++;
                                    }
                                    slog("[POWERUP] Thunder Clap: scattered %d targets!", hits);
                                    g_power_thunder_ready = 0;
                                    did_thunder = 1;
                                }
                            }
                            if (g_power_slap_hits_left > 0) {
                                actual_attack_impulse *= 2.0f;
                                g_power_slap_hits_left--;
                                if (g_power_slap_hits_left == 0) {
                                    slog("[POWERUP] Power Slap effect expired");
                                }
                            }
                            int did_chain = 0;
                            if (g_power_chain_attacks_left > 0) {
                                if (did_thunder) continue;
                                int main_target = -1;
                                int player_idx = -1;
                                if (i_is_player && j_is_target) { main_target = j; player_idx = i; }
                                else if (j_is_player && i_is_target) { main_target = i; player_idx = j; }
                                if (main_target >= 0 && player_idx >= 0) {
                                    entityList[main_target].velocity.x += (main_target == j ? -diff.x : diff.x) * actual_attack_impulse;
                                    entityList[main_target].velocity.y += (main_target == j ? -diff.y : diff.y) * actual_attack_impulse;
                                    int bounces = 0;
                                    for (int k = 0; k < entity_system_get_count(); ++k) {
                                        if (k == main_target || k == player_idx) continue;
                                        if (!entityList[k]._inuse) continue;
                                        if (!(strncmp(entityList[k].name, "house", 5) == 0 || strncmp(entityList[k].name, "guy", 3) == 0)) continue;
                                        float dx = entityList[k].position.x - entityList[main_target].position.x;
                                        float dy = entityList[k].position.y - entityList[main_target].position.y;
                                        float dist2 = dx*dx + dy*dy;
                                        if (dist2 > CHAIN_SLAP_RADIUS*CHAIN_SLAP_RADIUS) continue;
                                        float dist = sqrtf(dist2);
                                        float nx = (dist > 0.01f) ? dx/dist : 1.0f;
                                        float ny = (dist > 0.01f) ? dy/dist : 0.0f;
                                        float chain_impulse = actual_attack_impulse * 0.7f;
                                        entityList[k].velocity.x += nx * chain_impulse;
                                        entityList[k].velocity.y += ny * chain_impulse;
                                        bounces++;
                                        if (bounces >= CHAIN_SLAP_BOUNCES) break;
                                    }
                                    slog("[POWERUP] Chain Slap: bounced to %d targets", bounces);
                                    g_power_chain_attacks_left--;
                                    if (g_power_chain_attacks_left == 0) {
                                        slog("[POWERUP] Chain Slap effect expired");
                                    }
                                    did_chain = 1;
                                }
                            }
                            if (!did_chain) {
                                // Player attacks target (house or guy)
                                if (i_is_player && j_is_target) {
                                    entityList[j].velocity.x -= diff.x * actual_attack_impulse;
                                    entityList[j].velocity.y -= diff.y * actual_attack_impulse;
                                    // Play punch-2 (hit) sound when hitting target
                                    if (punch2_sfx && punch2_sfx->sound) {
                                        Mix_VolumeChunk(punch2_sfx->sound, MIX_MAX_VOLUME);
                                        Mix_PlayChannel(-1, punch2_sfx->sound, 0);
                                    }
                                    // Reduce health and check for destruction
                                    static Uint32 last_destroy_time = 0;
                                    Uint32 now = SDL_GetTicks();
                                    if (!g_timer_expired && entityList[j].health > 0) {
                                        // Calculate player attack power based on orbs collected
                                        int base_hits = 5;
                                        int orb_bonus = g_player_score / 200; // Every 200 points (2 orbs), reduce hits by 1
                                        int required_hits = base_hits - orb_bonus;
                                        if (required_hits < 1) required_hits = 1;
                                        entityList[j].health -= 1;
                                        slog("[ATTACK] Player hit %s, health now %d (needs %d hits to destroy)", entityList[j].name, entityList[j].health, required_hits);
                                        // Play random slide sound if entity is still alive after hit
                                        if (entityList[j].health > 0) {
                                            int slide_pick = rand() % 3;
                                            GFC_Sound* slide_sfx = (slide_pick == 0) ? slide1_sfx : (slide_pick == 1) ? slide2_sfx : slide3_sfx;
                                            if (slide_sfx && slide_sfx->sound) {
                                                Mix_VolumeChunk(slide_sfx->sound, MIX_MAX_VOLUME);
                                                Mix_PlayChannel(-1, slide_sfx->sound, 0);
                                            }
                                        }
                                        if (entityList[j].health <= 0) {
                                            slog("[DESTROY] %s destroyed by player", entityList[j].name);
                                            // Drop orb at entity position, but always above the map floor
                                            GFC_Vector3D orb_pos = entityList[j].position;
                                            orb_pos.z = g_map_floor_z + 2.0f; // Always above map floor
                                            int points = 0;
                                            if (strncmp(entityList[j].name, "guy", 3) == 0) {
                                                energy_orb_spawn(orb_pos, ENERGY_ORB_MEDIUM);
                                                points = 100;
                                                g_total_people_destroyed++;
                                            } else if (strncmp(entityList[j].name, "house", 5) == 0) {
                                                energy_orb_spawn(orb_pos, ENERGY_ORB_LARGE);
                                                points = 250;
                                                g_total_houses_destroyed++;
                                            }
                                            // Multiplier logic: if destroyed within 2 seconds of last, increase multiplier
                                            if (last_destroy_time > 0 && (now - last_destroy_time) < 2000) {
                                                g_player_multiplier += 0.5f;
                                                if (g_player_multiplier > 10.0f) g_player_multiplier = 10.0f;
                                            } else {
                                                g_player_multiplier = 1.0f;
                                            }
                                            last_destroy_time = now;
                                            g_player_score += (int)(points * g_player_multiplier);
                                            slog("[SCORE] +%d points (x%.1f multiplier) | Total: %d", points, g_player_multiplier, g_player_score);
                                            entityList[j]._inuse = 0;
                                        }
                                    }
                                } else if (j_is_player && i_is_target) {
                                    entityList[i].velocity.x += diff.x * actual_attack_impulse;
                                    entityList[i].velocity.y += diff.y * actual_attack_impulse;
                                    // Play punch-2 (hit) sound when hitting target
                                    if (punch2_sfx && punch2_sfx->sound) {
                                        Mix_VolumeChunk(punch2_sfx->sound, MIX_MAX_VOLUME);
                                        Mix_PlayChannel(-1, punch2_sfx->sound, 0);
                                    }
                                    // Reduce health and check for destruction
                                    if (!g_timer_expired && entityList[i].health > 0) {
                                        entityList[i].health--;
                                        slog("[ATTACK] Player hit %s, health now %d", entityList[i].name, entityList[i].health);
                                        // Play random slide sound if entity is still alive after hit
                                        if (entityList[i].health > 0) {
                                            int slide_pick = rand() % 3;
                                            GFC_Sound* slide_sfx = (slide_pick == 0) ? slide1_sfx : (slide_pick == 1) ? slide2_sfx : slide3_sfx;
                                            if (slide_sfx && slide_sfx->sound) {
                                                Mix_VolumeChunk(slide_sfx->sound, MIX_MAX_VOLUME);
                                                Mix_PlayChannel(-1, slide_sfx->sound, 0);
                                            }
                                        }
                                        if (entityList[i].health <= 0) {
                                            slog("[DESTROY] %s destroyed by player", entityList[i].name);
                                            // Drop orb at entity position, but always above the map floor
                                            GFC_Vector3D orb_pos = entityList[i].position;
                                            orb_pos.z = g_map_floor_z + 2.0f; // Always above map floor
                                            if (strncmp(entityList[i].name, "guy", 3) == 0) {
                                                energy_orb_spawn(orb_pos, ENERGY_ORB_MEDIUM);
                                                g_total_people_destroyed++;
                                            } else if (strncmp(entityList[i].name, "house", 5) == 0) {
                                                energy_orb_spawn(orb_pos, ENERGY_ORB_LARGE);
                                                g_total_houses_destroyed++;
                                            }
                                            entityList[i]._inuse = 0;
                                        }
                                    }
                                }
                            }
                        }

                        // Inelastic collision: average velocities (if neither is map)
                        if (!i_is_map && !j_is_map) {
                            float avg_vx = 0.5f * (entityList[i].velocity.x + entityList[j].velocity.x);
                            float avg_vy = 0.5f * (entityList[i].velocity.y + entityList[j].velocity.y);
                            float avg_vz = 0.5f * (entityList[i].velocity.z + entityList[j].velocity.z);
                            entityList[i].velocity.x = avg_vx;
                            entityList[i].velocity.y = avg_vy;
                            entityList[i].velocity.z = avg_vz;
                            entityList[j].velocity.x = avg_vx;
                            entityList[j].velocity.y = avg_vy;
                            entityList[j].velocity.z = avg_vz;
                        }

                        // If one is the map, apply a smaller lateral nudge; no vertical change
                        float pushScale = (i_is_map || j_is_map) ? 0.5f : 1.0f;
                        GFC_Vector3D push; gfc_vector3d_scale(push, diff, pushScale);
                        // Don't move houses or people during collision - they're static obstacles
                        int i_is_house = strncmp(entityList[i].name, "house", 5) == 0;
                        int j_is_house = strncmp(entityList[j].name, "house", 5) == 0;
                        int i_is_guy = strncmp(entityList[i].name, "guy", 3) == 0;
                        int j_is_guy = strncmp(entityList[j].name, "guy", 3) == 0;
                        if (!i_is_house && !i_is_guy) entityList[i].position = gfc_vector3d_added(entityList[i].position, push);
                        if (!j_is_house && !j_is_guy) entityList[j].position = gfc_vector3d_subbed(entityList[j].position, push);
                    }
                }
                
                // Clamp to dynamic world bounds with a small player radius so we don't clip into walls
                float ox = entityList[i].position.x;
                float oy = entityList[i].position.y;
                // Clamp so the player's edge never crosses the wall (center always inside)
                const float PLAYER_RADIUS = 4.0f;
                // Per-side wall thickness offsets (tune as needed)
                const float WALL_LEFT_OFFSET   = 5.5f;
                const float WALL_RIGHT_OFFSET  = 5.5f;
                const float WALL_BOTTOM_OFFSET = 5.5f;
                const float WALL_TOP_OFFSET    = 5.5f;
                float effMinX = g_map_min_x + PLAYER_RADIUS + WALL_LEFT_OFFSET;
                float effMaxX = g_map_max_x - PLAYER_RADIUS - WALL_RIGHT_OFFSET;
                float effMinY = g_map_min_y + PLAYER_RADIUS + WALL_BOTTOM_OFFSET;
                float effMaxY = g_map_max_y - PLAYER_RADIUS - WALL_TOP_OFFSET;
                // Clamp after all movement, so player never visually reaches the wall
                int hit_wall = 0;
                if (entityList[i].position.x < effMinX) {
                    entityList[i].position.x = effMinX;
                    entityList[i].velocity.x = 0;
                    hit_wall = 1;
                    slog("WALL COLLISION: ent='%s' hit XMIN (%.2f)", entityList[i].name, effMinX);
                }
                if (entityList[i].position.x > effMaxX) {
                    entityList[i].position.x = effMaxX;
                    entityList[i].velocity.x = 0;
                    hit_wall = 1;
                    slog("WALL COLLISION: ent='%s' hit XMAX (%.2f)", entityList[i].name, effMaxX);
                }
                if (entityList[i].position.y < effMinY) {
                    entityList[i].position.y = effMinY;
                    entityList[i].velocity.y = 0;
                    hit_wall = 1;
                    slog("WALL COLLISION: ent='%s' hit YMIN (%.2f)", entityList[i].name, effMinY);
                }
                if (entityList[i].position.y > effMaxY) {
                    entityList[i].position.y = effMaxY;
                    entityList[i].velocity.y = 0;
                    hit_wall = 1;
                    slog("WALL COLLISION: ent='%s' hit YMAX (%.2f)", entityList[i].name, effMaxY);
                }
            }
        }

        // Runtime tuning: adjust padding and recompute bounds; logs are emitted on change
        if (gfc_input_command_pressed("boundspadinc") || gfc_input_key_pressed("]")) {
            g_map_pad += 0.5f;
            if (mapEntity) compute_map_world_bounds_from_entity(mapEntity, world);
        }
        if (gfc_input_command_pressed("boundspaddec") || gfc_input_key_pressed("[")) {
            g_map_pad -= 0.5f; if (g_map_pad < 0.0f) g_map_pad = 0.0f;
            if (mapEntity) compute_map_world_bounds_from_entity(mapEntity, world);
        }
        if (gfc_input_command_pressed("boundsshrinkinc") || gfc_input_key_pressed("9")) {
            g_map_shrink_pct += 0.01f; if (g_map_shrink_pct > 0.25f) g_map_shrink_pct = 0.25f;
            if (mapEntity) compute_map_world_bounds_from_entity(mapEntity, world);
        }
        if (gfc_input_command_pressed("boundsshrinkdec") || gfc_input_key_pressed("8")) {
            g_map_shrink_pct -= 0.01f; if (g_map_shrink_pct < 0.0f) g_map_shrink_pct = 0.0f;
            if (mapEntity) compute_map_world_bounds_from_entity(mapEntity, world);
        }
        
        gameplay_paused_skip: ;
        }  // END OF GAMEPLAY PHYSICS BLOCK - rendering now runs for all states

        gf3d_camera_update_view();
        if (frame_count < 5) slog("Frame %d: Starting render", frame_count);
        gf3d_vgraphics_render_start();
        // reset particle pipes at start of frame's render
        gf3d_particle_reset_pipes();
        
        // Update skybox position to follow camera
        if (g_skybox_entity) {
            GFC_Vector3D cam_pos = gf3d_camera_get_position();
            g_skybox_entity->position = cam_pos;
            GFC_Matrix4 skyboxMatrix;
            gfc_matrix4_from_vectors(skyboxMatrix, g_skybox_entity->position, g_skybox_entity->rotation, g_skybox_entity->scale);
            gf3d_mesh_sky_draw(g_skybox_mesh, skyboxMatrix, GFC_COLOR_WHITE, g_skybox_texture);
        }
        
        // Declare entity list for use throughout rendering
        Entity* entityList = entity_system_get_all_entities();
        Uint32 max_entities = entity_system_get_max();

        // Draw terrain to visualize floor coverage
        // Terrain draw disabled (no terrain)

        if (main_menu_get_state() == GAME_STATE_GAMEPLAY) {
            if (frame_count < 5) slog("Frame %d: Drawing entities", frame_count);
            // Draw all entities and gameplay effects only during gameplay
            entity_system_draw_all(lightPos, GFC_COLOR_WHITE);
            draw_ice_areas();

            // Always-on debug: draw all entity bounding boxes as transparent cubes

            // Particles: draw any scheduled effects (attack burst, trail, landing puff)
            if (dino1 && dino1->entity)
            {
                GFC_Vector3D dp = dino1->entity->position;
                // One-shot burst on attack start
                if (g_attack_burst_frames > 0)
                {
                    for (int i = 0; i < 18; ++i) {
                        float t = (float)i / 18.0f;
                        float ang = t * 2.0f * (float)GFC_PI;
                        GFC_Vector3D pp = dp;
                        pp.x += cosf(ang) * 0.7f;
                        pp.y += sinf(ang) * 0.7f;
                        pp.z += 0.4f;
                        GFC_Color c = gfc_color(1.0f, 0.8f * (1.0f - t), 0.2f + 0.6f * t, 1.0f);
                        gf3d_particle_draw(gf3d_particle(pp, c, 10.0f));
                    }
                    g_attack_burst_frames = 0;
                }

                // Continuous short trail while spinning
                if (g_dino_attack_active)
                {
                    for (int i = 0; i < 10; ++i) {
                        float t = (float)i / 10.0f;
                        float ang = dino1->entity->rotation.z + t * 2.0f * (float)GFC_PI;
                        GFC_Vector3D pp = dp;
                        pp.x += cosf(ang) * 0.9f;
                        pp.y += sinf(ang) * 0.9f;
                        pp.z += 0.5f;
                        gf3d_particle_draw(gf3d_particle(pp, GFC_COLOR_YELLOW, 8.0f));
                    }
                }

                // Landing puff decay over a few frames
                if (g_landing_puff_frames > 0)
                {
                    int rings = 2;
                    float base = (float)g_landing_puff_frames;
                    for (int r = 0; r < rings; ++r) {
                        float radius = 0.3f + 0.15f * (float)r + (6.0f - base) * 0.03f;
                        for (int i = 0; i < 10; ++i) {
                            float t = (float)i / 10.0f;
                            float ang = t * 2.0f * (float)GFC_PI;
                            GFC_Vector3D pp = dp;
                            pp.x += cosf(ang) * radius;
                            pp.y += sinf(ang) * radius;
                            pp.z += 0.1f;
                            GFC_Color dust = gfc_color(0.65f, 0.58f, 0.5f, 1.0f);
                            gf3d_particle_draw(gf3d_particle(pp, dust, 6.0f));
                        }
                    }
                    g_landing_puff_frames = 0;
                }
            }
        }

        if (frame_count < 5) slog("Frame %d: Drawing UI", frame_count);
        // UI elements (top-left controls)
        if (!g_timer_expired) {
            // HUD: show last collected power-up in bottom left for a few seconds
            if (g_powerup_hud_msg[0] && SDL_GetTicks() - g_powerup_hud_msg_time < POWERUP_HUD_MSG_DURATION) {
                // Draw a shadow for better visibility
                gf2d_font_draw_line_tag(g_powerup_hud_msg, FT_H1, gfc_color(0,0,0,0.7f), gfc_vector2d(24, 604));
                // Draw the main text in bold yellow, higher on the screen, larger font
                gf2d_font_draw_line_tag(g_powerup_hud_msg, FT_H1, gfc_color(1,0.95f,0.2f,1), gfc_vector2d(20, 600));
            }
            // HUD: show slow-motion cooldown in bottom left if active
            if (g_power_slow_active) {
                Uint32 now = SDL_GetTicks();
                float seconds_left = (g_power_slow_end_time > now) ? (g_power_slow_end_time - now) / 1000.0f : 0.f;
                char slowBuf[64];
                snprintf(slowBuf, sizeof(slowBuf), "Slow Motion: %.1fs left", seconds_left);
                gf2d_font_draw_line_tag(slowBuf, FT_H2, gfc_color(0.7f,0.7f,0.7f,1), gfc_vector2d(20, 630));
            }
            // HUD: show speed boost cooldown in bottom left if active
            if (g_power_speed_active) {
                Uint32 now = SDL_GetTicks();
                float seconds_left = (g_power_speed_end_time > now) ? (g_power_speed_end_time - now) / 1000.0f : 0.0f;
                if (seconds_left > 0.0f) {
                    char speedBuf[64];
                    snprintf(speedBuf, sizeof(speedBuf), "Speed Boost: %.1fs left", seconds_left);
                    gf2d_font_draw_line_tag(speedBuf, FT_H2, gfc_color(0.2f,0.9f,0.2f,1), gfc_vector2d(20, 660));
                }
            }

            // HUD: show ice zone status in bottom left
            static int player_was_in_ice = 0;
            int player_in_ice = 0;
            int player_in_sticky = 0;
            if (dino1 && dino1->entity) {
                Entity* ents = entity_system_get_all_entities();
                Uint32 ent_max = entity_system_get_count();
                for (Uint32 i = 0; i < ent_max; ++i) {
                    if (!ents[i]._inuse) continue;
                    // ICE ZONE DETECTION
                    if (strncmp(ents[i].name, "ice_area", 8) == 0) {
                        GFC_Box ice_box;
                        ice_box.x = ents[i].position.x - ents[i].scale.x * 0.5f;
                        ice_box.y = ents[i].position.y - ents[i].scale.y * 0.5f;
                        ice_box.z = ents[i].position.z - ents[i].scale.z * 0.5f;
                        ice_box.w = ents[i].scale.x;
                        ice_box.h = ents[i].scale.y;
                        ice_box.d = ents[i].scale.z;
                        if (gfc_box_overlap(ice_box, dino1->entity->bounds)) {
                            player_in_ice = 1;
                        }
                    }
                    // STICKY ZONE DETECTION
                    if (strncmp(ents[i].name, "sticky_area", 11) == 0) {
                        GFC_Box sticky_box;
                        sticky_box.x = ents[i].position.x - ents[i].scale.x * 0.5f;
                        sticky_box.y = ents[i].position.y - ents[i].scale.y * 0.5f;
                        sticky_box.z = ents[i].position.z - ents[i].scale.z * 0.5f;
                        sticky_box.w = ents[i].scale.x;
                        sticky_box.h = ents[i].scale.y;
                        sticky_box.d = ents[i].scale.z;
                        if (gfc_box_overlap(sticky_box, dino1->entity->bounds)) {
                            player_in_sticky = 1;
                        }
                    }
                }
            }
            static int ice_zone_first_entry = 1;
            static int sticky_zone_first_entry = 1;
            if (player_in_ice) {
                if (ice_zone_first_entry) {
                    gf2d_font_draw_line_tag("youre in the ice zone!", FT_H2, gfc_color(0.2f,0.5f,1.0f,1), gfc_vector2d(20, 690));
                    ice_zone_first_entry = 0;
                } else {
                    gf2d_font_draw_line_tag("ice zone: slip and slide!", FT_H2, gfc_color(0.2f,0.5f,1.0f,1), gfc_vector2d(20, 690));
                }
            } else {
                ice_zone_first_entry = 1;
            }
            if (player_in_sticky) {
                if (sticky_zone_first_entry) {
                    gf2d_font_draw_line_tag("youre in the sticky zone!", FT_H2, gfc_color(0.9f,0.2f,0.7f,1), gfc_vector2d(20, 720));
                    sticky_zone_first_entry = 0;
                } else {
                    gf2d_font_draw_line_tag("sticky zone: slow and stuck!", FT_H2, gfc_color(0.9f,0.2f,0.7f,1), gfc_vector2d(20, 720));
                }
            } else {
                sticky_zone_first_entry = 1;
            }
            // Apply colored tint overlays for comedic effect
            if (player_in_ice) {
                gf2d_sprite_draw_fullscreen_tint(gfc_color(0.2f,0.5f,1.0f,0.35f)); // blue tint
            }
            if (player_in_sticky) {
                gf2d_sprite_draw_fullscreen_tint(gfc_color(1.0f,0.5f,0.1f,0.35f)); // orange tint
            }
        }
        
        // ===== CONTROLS HUD - ONLY SHOW DURING GAMEPLAY =====
        if (main_menu_get_state() == GAME_STATE_GAMEPLAY) {
            gf2d_font_draw_line_tag("Controls", FT_H3, gfc_color(0,0,0,0.7f), gfc_vector2d(13, 13));
            gf2d_font_draw_line_tag("Controls", FT_H3, GFC_COLOR_WHITE, gfc_vector2d(10, 10));
            gf2d_font_draw_line_tag("WASD: Move", FT_H3, gfc_color(0,0,0,0.7f), gfc_vector2d(13, 73));
            gf2d_font_draw_line_tag("WASD: Move", FT_H3, GFC_COLOR_GREEN, gfc_vector2d(10, 70));
            {
                int rmb_ui = (SDL_GetMouseState(NULL, NULL) & SDL_BUTTON(SDL_BUTTON_RIGHT)) != 0;
                if (rmb_ui) {
                    gf2d_font_draw_line_tag("SPACE: Jump | LMB: Attack | RMB+Drag: Rotate | Wheel: Zoom", FT_H3, gfc_color(0,0,0,0.7f), gfc_vector2d(13, 103));
                    gf2d_font_draw_line_tag("SPACE: Jump | LMB: Attack | RMB+Drag: Rotate | Wheel: Zoom", FT_H3, GFC_COLOR_CYAN, gfc_vector2d(10, 100));
                } else {
                    gf2d_font_draw_line_tag("SPACE: Jump | LMB: Attack | RMB: Look", FT_H3, gfc_color(0,0,0,0.7f), gfc_vector2d(13, 103));
                    gf2d_font_draw_line_tag("SPACE: Jump | LMB: Attack | RMB: Look", FT_H3, GFC_COLOR_CYAN, gfc_vector2d(10, 100));
                }
            }
        }

        // UI elements (top-right world/gameplay HUD)
        GFC_Vector2D res = gf3d_vgraphics_get_view_extent_as_vector2d();
        
        // Debug: Log game state
        GameState current_menu_state = main_menu_get_state();
            // ===== MAIN MENU UI RENDERING =====
            if (current_menu_state == GAME_STATE_MAIN_MENU) {
            
            // Ensure mouse cursor is visible and enabled at START
            // Fix hidden counter by showing multiple times to reset any previous hide() calls
            SDL_ShowCursor(SDL_DISABLE);  // Hide OS cursor so only 2D sprite shows
            while (gf2d_mouse_hidden()) {
                gf2d_mouse_show();
            }
            
            // Draw animated background first (fullscreen scaled to window resolution)
            Sprite* bg_frame = main_menu_get_background_frame();
            if (bg_frame) {
                GFC_Vector2D scale = gfc_vector2d(1280.0f / bg_frame->frameWidth, 720.0f / bg_frame->frameHeight);
                gf2d_sprite_draw(bg_frame, gfc_vector2d(0, 0), &scale, NULL, NULL, NULL, NULL, NULL, 0);
            }
            
            // Get mouse state
            GFC_Vector2D mouse_pos = gf2d_mouse_get_position();
            int mouse_clicked = gf2d_mouse_button_pressed(0);  // Left mouse button
            
            // Draw semi-transparent black overlay on left half of screen for better readability
            gf2d_draw_rect_filled(gfc_rect(0.0f, 0.0f, 640.0f, 720.0f), gfc_color(0.0f, 0.0f, 0.0f, 0.75f));
            
            float left_margin = 50.0f;
            float top_margin = 100.0f;
            float line_height = 80.0f;
            
            // Main menu title
            char title[64];
            snprintf(title, sizeof(title), "SLAPATROMI");
            gf2d_font_draw_line_tag(title, FT_H1, gfc_color(0.2f,0.2f,0.2f,1.0f), gfc_vector2d(left_margin+3, top_margin+3));
            gf2d_font_draw_line_tag(title, FT_H1, GFC_COLOR_WHITE, gfc_vector2d(left_margin, top_margin));
            
            // Map options with click detection
            const char* map_names[] = {"Cityland", "Snowland", "Skyland"};
            for (int i = 0; i < 3; i++) {
                char map_line[128];
                snprintf(map_line, sizeof(map_line), "%d. %s", i+1, map_names[i]);
                
                // Calculate button position and bounds
                GFC_Vector2D button_pos = gfc_vector2d(left_margin, top_margin+line_height*(i+1));
                GFC_Vector2D button_bounds = gf2d_font_get_bounds_tag(map_line, FT_H2);
                
                // Check if mouse is hovering over this button
                int is_hovered = (mouse_pos.x >= button_pos.x && 
                                 mouse_pos.x < button_pos.x + button_bounds.x &&
                                 mouse_pos.y >= button_pos.y && 
                                 mouse_pos.y < button_pos.y + button_bounds.y);
                
                // Determine color: green if selected, yellow if hovered, white otherwise
                GFC_Color color = (main_menu_get_selected_map() == i) ? GFC_COLOR_GREEN : 
                                 (is_hovered ? GFC_COLOR_YELLOW : GFC_COLOR_WHITE);
                
                gf2d_font_draw_line_tag(map_line, FT_H2, gfc_color(0.2f,0.2f,0.2f,1.0f), gfc_vector2d(left_margin+3, top_margin+line_height*(i+1)+3));
                gf2d_font_draw_line_tag(map_line, FT_H2, color, button_pos);
                
                // Handle click on this button
                if (is_hovered && mouse_clicked) {
                    main_menu_get_state_ptr()->selected_map = i;
                    main_menu_get_state_ptr()->map_selection_confirmed = 1;
                    main_menu_get_state_ptr()->current_state = GAME_STATE_MAP_CONFIRM;
                    slog("[MENU] Map %d (%s) selected via click", i+1, map_names[i]);
                }
            }
            
            // Quit option with click detection
            char quit_line[64];
            snprintf(quit_line, sizeof(quit_line), "Q. Quit");
            
            // Level Editor option with click detection
            char editor_line[64];
            snprintf(editor_line, sizeof(editor_line), "E. Level Editor");
            
            // Calculate button position and bounds for editor
            GFC_Vector2D editor_pos = gfc_vector2d(left_margin, top_margin+line_height*4);
            GFC_Vector2D editor_bounds = gf2d_font_get_bounds_tag(editor_line, FT_H2);
            
            // Check if mouse is hovering over editor button
            int editor_hovered = (mouse_pos.x >= editor_pos.x && 
                                 mouse_pos.x < editor_pos.x + editor_bounds.x &&
                                 mouse_pos.y >= editor_pos.y && 
                                 mouse_pos.y < editor_pos.y + editor_bounds.y);
            
            // Determine color: bright cyan if hovered, cyan otherwise
            GFC_Color editor_color = editor_hovered ? GFC_COLOR_WHITE : GFC_COLOR_CYAN;
            
            gf2d_font_draw_line_tag(editor_line, FT_H2, gfc_color(0.2f,0.2f,0.2f,1.0f), gfc_vector2d(left_margin+3, top_margin+line_height*4+3));
            gf2d_font_draw_line_tag(editor_line, FT_H2, editor_color, editor_pos);
            
            // Handle click on editor button
            if (editor_hovered && mouse_clicked) {
                main_menu_get_state_ptr()->current_state = GAME_STATE_LEVEL_EDITOR;
                main_menu_get_state_ptr()->selected_map = MAP_GRASSLAND;
                slog("[MENU] Level Editor selected via click");
            }
            
            // Calculate button position and bounds
            GFC_Vector2D quit_pos = gfc_vector2d(left_margin, top_margin+line_height*5);
            GFC_Vector2D quit_bounds = gf2d_font_get_bounds_tag(quit_line, FT_H2);
            
            // Check if mouse is hovering over quit button
            int quit_hovered = (mouse_pos.x >= quit_pos.x && 
                               mouse_pos.x < quit_pos.x + quit_bounds.x &&
                               mouse_pos.y >= quit_pos.y && 
                               mouse_pos.y < quit_pos.y + quit_bounds.y);
            
            // Determine color: bright red if hovered, dim red otherwise
            GFC_Color quit_color = quit_hovered ? GFC_COLOR_WHITE : GFC_COLOR_RED;
            
            gf2d_font_draw_line_tag(quit_line, FT_H2, gfc_color(0.2f,0.2f,0.2f,1.0f), gfc_vector2d(left_margin+3, top_margin+line_height*5+3));
            gf2d_font_draw_line_tag(quit_line, FT_H2, quit_color, quit_pos);
            
            // Handle click on quit button
            if (quit_hovered && mouse_clicked) {
                slog("[MENU] Quit selected via click");
                exit(0);
            }
            
            // Draw the 2D mouse cursor sprite (MUST be last, on top of everything)
            gf2d_mouse_draw();
        }
        else if (main_menu_get_state() == GAME_STATE_MAP_CONFIRM) {
            // Get mouse state for click detection
            GFC_Vector2D mouse_pos = gf2d_mouse_get_position();
            int mouse_clicked = gf2d_mouse_button_pressed(0);  // Left mouse button
            
            // Draw semi-transparent overlay for confirmation dialog
            gf2d_sprite_draw_fullscreen_tint(gfc_color(0.0f, 0.0f, 0.0f, 0.6f));
            
            float left_margin = 50.0f;
            float top_margin = 200.0f;
            
            MapType selected = main_menu_get_selected_map();
            const char* map_names[] = {"Cityland", "Snowland", "Skyland"};
            
            // Confirmation dialog
            char confirm_text[128];
            snprintf(confirm_text, sizeof(confirm_text), "Start %s?", map_names[selected]);
            gf2d_font_draw_line_tag(confirm_text, FT_H1, gfc_color(0.2f,0.2f,0.2f,1.0f), gfc_vector2d(left_margin+3, top_margin+3));
            gf2d_font_draw_line_tag(confirm_text, FT_H1, GFC_COLOR_GREEN, gfc_vector2d(left_margin, top_margin));
            
            // Confirm button with click detection
            char instr[128];
            snprintf(instr, sizeof(instr), "Press ENTER to confirm");
            
            // Calculate button position and bounds
            GFC_Vector2D confirm_pos = gfc_vector2d(left_margin, top_margin+80);
            GFC_Vector2D confirm_bounds = gf2d_font_get_bounds_tag(instr, FT_H2);
            
            // Check if mouse is hovering over confirm button
            int confirm_hovered = (mouse_pos.x >= confirm_pos.x && 
                                  mouse_pos.x < confirm_pos.x + confirm_bounds.x &&
                                  mouse_pos.y >= confirm_pos.y && 
                                  mouse_pos.y < confirm_pos.y + confirm_bounds.y);
            
            // Determine color: bright cyan if hovered, white otherwise
            GFC_Color confirm_color = confirm_hovered ? GFC_COLOR_CYAN : GFC_COLOR_WHITE;
            
            gf2d_font_draw_line_tag(instr, FT_H2, gfc_color(0.2f,0.2f,0.2f,1.0f), gfc_vector2d(left_margin+3, top_margin+80+3));
            gf2d_font_draw_line_tag(instr, FT_H2, confirm_color, confirm_pos);
            
            // Handle click on confirm button
            if (confirm_hovered && mouse_clicked) {
                main_menu_get_state_ptr()->current_state = GAME_STATE_GAMEPLAY;
                main_menu_get_state_ptr()->countdown_timer = 3.0f;
                main_menu_get_state_ptr()->countdown_active = 1;
                slog("[MENU] Map confirmed via click! Starting 3-second countdown");
            }
            
            // Back button with click detection
            char back_line[64];
            snprintf(back_line, sizeof(back_line), "Press ESC to go back");
            
            // Calculate button position and bounds
            GFC_Vector2D back_pos = gfc_vector2d(left_margin, top_margin+160);
            GFC_Vector2D back_bounds = gf2d_font_get_bounds_tag(back_line, FT_H2);
            
            // Check if mouse is hovering over back button
            int back_hovered = (mouse_pos.x >= back_pos.x && 
                               mouse_pos.x < back_pos.x + back_bounds.x &&
                               mouse_pos.y >= back_pos.y && 
                               mouse_pos.y < back_pos.y + back_bounds.y);
            
            // Determine color: bright yellow if hovered, dim yellow otherwise
            GFC_Color back_color = back_hovered ? GFC_COLOR_WHITE : GFC_COLOR_YELLOW;
            
            gf2d_font_draw_line_tag(back_line, FT_H2, gfc_color(0.2f,0.2f,0.2f,1.0f), gfc_vector2d(left_margin+3, top_margin+160+3));
            gf2d_font_draw_line_tag(back_line, FT_H2, back_color, back_pos);
            
            // Handle click on back button
            if (back_hovered && mouse_clicked) {
                main_menu_get_state_ptr()->current_state = GAME_STATE_MAIN_MENU;
                main_menu_get_state_ptr()->map_selection_confirmed = 0;
                slog("[MENU] Returned to map selection via click");
            }
        }

        // Global fade overlay (menu transitions)
        MainMenuState* menu_state_ptr = main_menu_get_state_ptr();
        if (menu_state_ptr && menu_state_ptr->fade_value > 0.0f) {
            gf2d_sprite_draw_fullscreen_tint(gfc_color(0.0f, 0.0f, 0.0f, menu_state_ptr->fade_value));
        }
        
        if (g_timer_expired) {
            // Only show results HUD, skip gameplay HUD
            float cx = res.x * 0.5f;
            float cy = res.y * 0.5f;
            char title[64];
            snprintf(title, sizeof(title), "Results");
            GFC_Vector2D b;
            b = gf2d_font_get_bounds_tag(title, FT_H1);
            float xpos = cx - (b.x * 0.5f);
            gf2d_font_draw_line_tag(title, FT_H1, gfc_color(0,0,0,0.7f), gfc_vector2d(xpos+3, cy-70+3));
            gf2d_font_draw_line_tag(title, FT_H1, GFC_COLOR_CYAN, gfc_vector2d(xpos,   cy-70));

            char scoreRes[128];
            snprintf(scoreRes, sizeof(scoreRes), "Total Score: %d", g_player_score);
            b = gf2d_font_get_bounds_tag(scoreRes, FT_H2);
            xpos = cx - (b.x * 0.5f);
            gf2d_font_draw_line_tag(scoreRes, FT_H2, gfc_color(0,0,0,0.7f), gfc_vector2d(xpos+3, cy-30+3));
            gf2d_font_draw_line_tag(scoreRes, FT_H2, GFC_COLOR_GREEN, gfc_vector2d(xpos,   cy-30));

            char peopleRes[128];
            snprintf(peopleRes, sizeof(peopleRes), "People killed: %d/%d", g_total_people_destroyed, g_total_people_spawned);
            b = gf2d_font_get_bounds_tag(peopleRes, FT_H3);
            xpos = cx - (b.x * 0.5f);
            gf2d_font_draw_line_tag(peopleRes, FT_H3, gfc_color(0,0,0,0.7f), gfc_vector2d(xpos+3, cy+6+3));
            gf2d_font_draw_line_tag(peopleRes, FT_H3, GFC_COLOR_YELLOW, gfc_vector2d(xpos,   cy+6));

            char houseRes[128];
            snprintf(houseRes, sizeof(houseRes), "Houses destroyed: %d/%d", g_total_houses_destroyed, g_total_houses_spawned);
            b = gf2d_font_get_bounds_tag(houseRes, FT_H3);
            xpos = cx - (b.x * 0.5f);
            gf2d_font_draw_line_tag(houseRes, FT_H3, gfc_color(0,0,0,0.7f), gfc_vector2d(xpos+3, cy+42+3));
            gf2d_font_draw_line_tag(houseRes, FT_H3, GFC_COLOR_YELLOW, gfc_vector2d(xpos,   cy+42));
            
            // Menu options for results screen - hide "Next Map" if on Skyland (final map)
            char menuLine1[128];
            if (g_current_map == MAP_SKYLAND) {
                // Skyland is the final map, no "Next Map" option
                snprintf(menuLine1, sizeof(menuLine1), "Press B for Main Menu");
            } else {
                snprintf(menuLine1, sizeof(menuLine1), "Press N for Next Map or B for Main Menu");
            }
            b = gf2d_font_get_bounds_tag(menuLine1, FT_H3);
            xpos = cx - (b.x * 0.5f);
            gf2d_font_draw_line_tag(menuLine1, FT_H3, gfc_color(0,0,0,0.7f), gfc_vector2d(xpos+3, cy+90+3));
            gf2d_font_draw_line_tag(menuLine1, FT_H3, GFC_COLOR_WHITE, gfc_vector2d(xpos,   cy+90));
            
            // Handle results screen input
            static int prev_nextmap_pressed = 0;
            static int prev_mainmenu_pressed = 0;
            int nextmap_pressed = gfc_input_key_pressed("n");
            int mainmenu_pressed = gfc_input_key_pressed("b");
            
            // Only allow Next Map if not on Skyland (final map)
            if (nextmap_pressed && !prev_nextmap_pressed && g_current_map != MAP_SKYLAND) {
                // Cycle to next map and start gameplay
                MapType next_map = (g_current_map + 1) % MAP_COUNT;
                main_menu_set_selected_map(next_map);
                g_current_map = next_map;
                // Reset gameplay spawn state so gameplay init path runs
                g_gameplay_entities_spawned = 0;
                // Clear results and reset timer tracking
                g_timer_expired = 0;
                // Reset pause timing and schedule fresh gameplay init
                game_start_ticks = SDL_GetTicks();
                pause_start_ticks = 0;
                total_pause_time = 0;
                was_paused = 0;
                main_menu_set_state(GAME_STATE_GAMEPLAY);
                slog("[RESULTS] Next Map requested -> %s", map_manager_get_name(next_map));
                prev_nextmap_pressed = 1;
            }
            prev_nextmap_pressed = nextmap_pressed;
            
            if (mainmenu_pressed && !prev_mainmenu_pressed) {
                // Return to main menu; defer gameplay cleanup to next frame
                g_defer_menu_cleanup = 1;
                g_timer_expired = 0;
                main_menu_set_state(GAME_STATE_MAIN_MENU);
                play_main_menu_music();
                slog("[RESULTS] Main Menu requested");
                prev_mainmenu_pressed = 1;
            }
            prev_mainmenu_pressed = mainmenu_pressed;
            
            // Skip further HUD drawing when results are shown
            goto HUD_DONE;
        }
        else if (main_menu_get_state() == GAME_STATE_LEVEL_EDITOR) {
            // ===== LEVEL EDITOR 3D RENDERING =====
            // Draw the map entity for the editor background
            if (mapEntity && mapEntity->mesh && mapEntity->texture) {
                GFC_Matrix4 modelMat;
                gfc_matrix4_from_vectors(
                    modelMat,
                    mapEntity->position,
                    mapEntity->rotation,
                    mapEntity->scale);
                
                gf3d_mesh_draw(
                    mapEntity->mesh,
                    modelMat,
                    mapEntity->color,
                    mapEntity->texture,
                    lightPos,
                    GFC_COLOR_WHITE
                );
            }
            
            // Draw all placed entities in the editor
            entity_system_draw_all(lightPos, GFC_COLOR_WHITE);
            
            // Draw preview entity at cursor position
            Entity* previewEntity = level_editor_get_preview_entity();
            if (previewEntity && previewEntity->mesh) {
                GFC_Matrix4 previewMat;
                gfc_matrix4_from_vectors(
                    previewMat,
                    previewEntity->position,
                    previewEntity->rotation,
                    previewEntity->scale);
                
                gf3d_mesh_draw(
                    previewEntity->mesh,
                    previewMat,
                    previewEntity->color,
                    previewEntity->texture,
                    lightPos,
                    GFC_COLOR_WHITE
                );
            }
            
            // Skip further HUD drawing in editor mode
            goto HUD_DONE;
        }

        // ===== GAMEPLAY HUD - ONLY SHOW DURING GAMEPLAY =====
        if (main_menu_get_state() == GAME_STATE_GAMEPLAY) {

        // Gameplay HUD (visible until timer expires)
        // Count guy/people and house entities within map area
        int guy_count = 0, house_count = 0;
        for (int i = 0; i < max_entities; ++i) {
            if (!entityList[i]._inuse) continue;
            // Skip editor preview entity
            if (strcmp(entityList[i].name, "EDITOR_PREVIEW") == 0) continue;
            float x = entityList[i].position.x;
            float y = entityList[i].position.y;
            // Check if within map bounds
            if (x >= g_map_min_x && x <= g_map_max_x && y >= g_map_min_y && y <= g_map_max_y) {
                if (strncmp(entityList[i].name, "guy", 3) == 0) guy_count++;
                if (strncmp(entityList[i].name, "house", 5) == 0) house_count++;
            }
        }

        // Top-right HUD position
        float hud_x = res.x - 250.0f;
        float hud_y = 30.0f;

        // Display current map name (debug info)
        char mapBuf[64];
        snprintf(mapBuf, sizeof(mapBuf), "Map: %s (Press TAB)", map_manager_get_name(g_current_map));
        gf2d_font_draw_line_tag(mapBuf, FT_H3, gfc_color(0,0,0,0.7f), gfc_vector2d(hud_x+3, hud_y - 35));
        gf2d_font_draw_line_tag(mapBuf, FT_H3, GFC_COLOR_MAGENTA, gfc_vector2d(hud_x, hud_y - 38));

        // Countdown display (center screen when active)
        if (main_menu_is_countdown_active()) {
            float countdown = main_menu_get_countdown();
            // Fade from black to clear over the countdown duration (3s)
            float alpha = countdown / 3.0f;
            if (alpha > 1.0f) alpha = 1.0f;
            if (alpha < 0.0f) alpha = 0.0f;
            gf2d_sprite_draw_fullscreen_tint(gfc_color(0.0f, 0.0f, 0.0f, alpha));

            int countdown_int = (int)ceilf(countdown);
            if (countdown_int < 1) countdown_int = 1; // Show at least 1
            
            char countdownBuf[32];
            snprintf(countdownBuf, sizeof(countdownBuf), "%d", countdown_int);
            
            GFC_Vector2D bounds = gf2d_font_get_bounds_tag(countdownBuf, FT_H1);
            float cx = res.x * 0.5f - bounds.x * 0.5f;
            float cy = res.y * 0.5f - bounds.y * 0.5f;
            
            // Large centered countdown number
            gf2d_font_draw_line_tag(countdownBuf, FT_H1, gfc_color(0,0,0,0.8f), gfc_vector2d(cx+5, cy+5));
            gf2d_font_draw_line_tag(countdownBuf, FT_H1, GFC_COLOR_GREEN, gfc_vector2d(cx, cy));
        }

        // Timer display (top-right HUD)
        // Use existing elapsed_ms from main loop
        int seconds_left = 0;
        int minutes_left = 0;
        if (elapsed_ms < (90 * 1000)) {
            // Only count down after countdown finishes
            int adjusted_ms = elapsed_ms;
            if (main_menu_is_countdown_active()) {
                // Freeze timer during countdown
                adjusted_ms = 0;
            }
            
            int total_seconds = 90 - (adjusted_ms / 1000);
            if (total_seconds < 0) total_seconds = 0;
            minutes_left = total_seconds / 60;
            seconds_left = total_seconds % 60;
        }
        char timerBuf[32];
        snprintf(timerBuf, sizeof(timerBuf), "Time Left: %d:%02d", minutes_left, seconds_left);
        gf2d_font_draw_line_tag(timerBuf, FT_H2, gfc_color(0,0,0,0.7f), gfc_vector2d(hud_x+3, hud_y));
        gf2d_font_draw_line_tag(timerBuf, FT_H2, GFC_COLOR_CYAN, gfc_vector2d(hud_x, hud_y - 3));

        char guyBuf[64];
        snprintf(guyBuf, sizeof(guyBuf), "People: %d", guy_count);
        gf2d_font_draw_line_tag(guyBuf, FT_H3, gfc_color(0,0,0,0.7f), gfc_vector2d(hud_x+3, hud_y+33));
        gf2d_font_draw_line_tag(guyBuf, FT_H3, GFC_COLOR_YELLOW, gfc_vector2d(hud_x, hud_y + 30));

        char houseBuf[64];
        snprintf(houseBuf, sizeof(houseBuf), "Houses: %d", house_count);
        gf2d_font_draw_line_tag(houseBuf, FT_H3, gfc_color(0,0,0,0.7f), gfc_vector2d(hud_x+3, hud_y+88));
        gf2d_font_draw_line_tag(houseBuf, FT_H3, GFC_COLOR_YELLOW, gfc_vector2d(hud_x, hud_y + 85));

        // Score and multiplier UI (bottom right)
        // --- Rotating HUD Cube ---
        static Mesh* hud_cube_mesh = NULL;
        static float hud_cube_angle_x = 0.0f, hud_cube_angle_y = 0.0f, hud_cube_angle_z = 0.0f;
        static float hud_cube_rot_speed = 0.5f; // radians/sec (idle)
        static Uint32 last_hit_time = 0;
        static float hit_rot_boost = 0.0f;
        if (!hud_cube_mesh) {
            hud_cube_mesh = gf3d_mesh_load("models/primitives/cube.obj");
        }
        // Detect player hit (attack)
        extern int g_dino_attack_active;
        if (g_dino_attack_active) {
            Uint32 now = SDL_GetTicks();
            if (now - last_hit_time > 100) { // Only boost once per hit
                last_hit_time = now;
                // Randomize axis and boost speed based on multiplier
                hud_cube_rot_speed = 2.0f + g_player_multiplier * 1.5f;
                hit_rot_boost = hud_cube_rot_speed;
                // Randomize direction
                hud_cube_angle_x += ((float)(rand()%360) / 180.0f * M_PI);
                hud_cube_angle_y += ((float)(rand()%360) / 180.0f * M_PI);
                hud_cube_angle_z += ((float)(rand()%360) / 180.0f * M_PI);
            }
        } else {
            // Idle: slow rotation
            hud_cube_rot_speed = 0.5f;
        }
        // Animate rotation
        float dt = frame_delay / 1000.0f;
        hud_cube_angle_x += hud_cube_rot_speed * dt;
        hud_cube_angle_y += hud_cube_rot_speed * 0.7f * dt;
        hud_cube_angle_z += hud_cube_rot_speed * 0.5f * dt;
        // Clamp angles
        if (hud_cube_angle_x > 2*M_PI) hud_cube_angle_x -= 2*M_PI;
        if (hud_cube_angle_y > 2*M_PI) hud_cube_angle_y -= 2*M_PI;
        if (hud_cube_angle_z > 2*M_PI) hud_cube_angle_z -= 2*M_PI;
        // Draw cube in HUD (bottom right)
        float score_ui_x = res.x - 250.0f;
        float score_ui_y = res.y - 60.0f;
        GFC_Matrix4 cube_model, temp_model;
        gfc_matrix4_identity(cube_model);
        gfc_matrix4_translate(temp_model, cube_model, gfc_vector3d(30.0f, res.y - 60.0f, 0.0f));
        gfc_matrix4_scale(cube_model, temp_model, gfc_vector3d(30.0f, 30.0f, 30.0f));
        gfc_matrix4_rotate(temp_model, cube_model, hud_cube_angle_x, gfc_vector3d(1,0,0));
        gfc_matrix4_rotate(cube_model, temp_model, hud_cube_angle_y, gfc_vector3d(0,1,0));
        gfc_matrix4_rotate(temp_model, cube_model, hud_cube_angle_z, gfc_vector3d(0,0,1));
        if (hud_cube_mesh) {
            gf3d_mesh_draw(hud_cube_mesh, temp_model, GFC_COLOR_WHITE, NULL, gfc_vector3d(0,0,100), GFC_COLOR_WHITE);
        }
        char scoreBuf[64];
        snprintf(scoreBuf, sizeof(scoreBuf), "Score: %d", g_player_score); // g_player_score should be defined globally
        gf2d_font_draw_line_tag(scoreBuf, FT_H2, gfc_color(0,0,0,0.7f), gfc_vector2d(score_ui_x+3, score_ui_y+3));
        gf2d_font_draw_line_tag(scoreBuf, FT_H2, GFC_COLOR_GREEN, gfc_vector2d(score_ui_x, score_ui_y));

        char multBuf[64];
        snprintf(multBuf, sizeof(multBuf), "Multiplier: x%.1f", g_player_multiplier); // g_player_multiplier should be defined globally
        gf2d_font_draw_line_tag(multBuf, FT_H2, gfc_color(0,0,0,0.7f), gfc_vector2d(score_ui_x+3, score_ui_y+33));
        gf2d_font_draw_line_tag(multBuf, FT_H2, GFC_COLOR_YELLOW, gfc_vector2d(score_ui_x, score_ui_y+30));        }  // END OF GAMEPLAY HUD BLOCK

        HUD_DONE: ;
        
        // ===== LEVEL EDITOR UI OVERLAY =====
        if (main_menu_get_state() == GAME_STATE_LEVEL_EDITOR) {
            level_editor_draw();
        }
        
        // Pause overlay UI (gameplay only)
        // Check both conditions at render time - if state has changed, skip pause menu
        GameState pause_check_state = main_menu_get_state();
        if (pause_check_state == GAME_STATE_GAMEPLAY && g_game_paused) {
            GFC_Vector2D res = gf3d_vgraphics_get_view_extent_as_vector2d();
            GFC_Vector2D mouse_pos = gf2d_mouse_get_position();
            // Get mouse state - use SDL directly for reliability
            int mouse_clicked = SDL_GetMouseState(NULL, NULL) & SDL_BUTTON(SDL_BUTTON_LEFT);

            gf2d_sprite_draw_fullscreen_tint(gfc_color(0.0f, 0.0f, 0.0f, 0.65f));

            const char* options[] = {"Resume", "Main Menu", "Quit"};
            const int option_count = 3;
            float line_height = 70.0f;
            float title_y = res.y * 0.25f;
            float start_y = title_y + 80.0f;
            float center_x = res.x * 0.5f;

            // Title
            const char* title = "Paused";
            GFC_Vector2D title_bounds = gf2d_font_get_bounds_tag(title, FT_H1);
            gf2d_font_draw_line_tag(title, FT_H1, gfc_color(0,0,0,0.7f), gfc_vector2d(center_x - title_bounds.x/2 + 3, title_y + 3));
            gf2d_font_draw_line_tag(title, FT_H1, GFC_COLOR_WHITE, gfc_vector2d(center_x - title_bounds.x/2, title_y));

            // Track previous mouse state for click detection (single frame click)
            static int prev_mouse_clicked = 0;
            int mouse_just_clicked = (mouse_clicked && !prev_mouse_clicked);
            prev_mouse_clicked = mouse_clicked;

            for (int i = 0; i < option_count; ++i) {
                const char* text = options[i];
                GFC_Vector2D bounds = gf2d_font_get_bounds_tag(text, FT_H2);
                GFC_Vector2D pos = gfc_vector2d(center_x - bounds.x/2, start_y + i * line_height);
                int hovered = (mouse_pos.x >= pos.x && mouse_pos.x <= pos.x + bounds.x && mouse_pos.y >= pos.y && mouse_pos.y <= pos.y + bounds.y);
                GFC_Color color = hovered ? GFC_COLOR_YELLOW : GFC_COLOR_WHITE;

                gf2d_font_draw_line_tag(text, FT_H2, gfc_color(0,0,0,0.7f), gfc_vector2d(pos.x + 3, pos.y + 3));
                gf2d_font_draw_line_tag(text, FT_H2, color, pos);

                if (hovered && mouse_just_clicked) {
                    slog("[PAUSE] Option %d (%s) clicked! hovered=%d mouse_just_clicked=%d", i, text, hovered, mouse_just_clicked);
                    switch (i) {
                        case 0: // Resume
                            g_game_paused = 0;
                            mouse_locked = 1;
                            gf2d_mouse_hide();
                            slog("[PAUSE] Resumed via menu");
                            break;
                        case 1: // Main Menu
                            slog("[PAUSE] Button click detected - Main Menu chosen");
                            slog("[PAUSE] Before transition: state=%d, g_game_paused=%d", main_menu_get_state(), g_game_paused);
                            g_game_paused = 0;
                            last_pause_frame = SDL_GetTicks() / 16; // Debounce pause toggle
                            // Defer cleanup until next frame to avoid freeing resources referenced by in-flight command buffers
                            g_defer_menu_cleanup = 1;
                            main_menu_set_state(GAME_STATE_MAIN_MENU);
                            slog("[PAUSE] After set_state: state=%d", main_menu_get_state());
                            main_menu_get_state_ptr()->map_selection_confirmed = 0;
                            main_menu_get_state_ptr()->countdown_active = 0;
                            SDL_SetRelativeMouseMode(SDL_FALSE);
                            mouse_locked = 0;
                            gf2d_mouse_show();
                            play_main_menu_music();
                            slog("[PAUSE] Returning to main menu (gameplay cleared)");
                            // Skip rest of pause rendering for this frame
                            break;
                        case 2: // Quit
                            _done = 1;
                            slog("[PAUSE] Quit selected");
                            break;
                    }
                }
            }
        }

        // System status
        char entityCount[64];
        
        // console view that things are rendering
        if (frame_count < 5) slog("Frame %d: Drawing mouse", frame_count);
        gf2d_mouse_draw(); // Draw mouse cursor (visible in menu, hidden in gameplay)
        // submit particle draw commands for this frame
        gf3d_particle_submit_pipe_commands();
        if (frame_count < 5) slog("Frame %d: Ending render", frame_count);
        gf3d_vgraphics_render_end();

        // ===== GAMEPLAY-SPECIFIC POST-RENDER LOGIC =====
        if (main_menu_get_state() == GAME_STATE_GAMEPLAY) {
        
        // Camera rotation around player after timer ends
        static float camera_orbit_angle = 0.0f;
        Entity* cam_ent = camera_entity_get();
        
        // Only check timer expiration when game is not paused
        if (!g_game_paused && elapsed_ms >= (90 * 1000)) {
            g_timer_expired = 1;
        }
        if (g_timer_expired) {
            Entity* player_ent = NULL;
            for (Uint32 i = 0; i < max_entities; ++i) {
                if (!entityList[i]._inuse) continue;
                if (strncmp(entityList[i].name, "monster", 7) == 0) {
                    player_ent = &entityList[i];
                    break;
                }
            }
            if (cam_ent && player_ent) {
                // Orbit camera around player in XY plane (horizontal), fixed height above
                camera_orbit_angle += 0.02f; // radians per frame (faster rotation)
                if (camera_orbit_angle > 2 * M_PI) camera_orbit_angle -= 2 * M_PI;
                float orbit_radius = 25.0f; // Distance from player
                float orbit_height = 15.0f; // Height above player
                float px = player_ent->position.x;
                float py = player_ent->position.y;
                float pz = player_ent->position.z;
                // Orbit in XY plane (horizontal circle around player)
                float cam_x = px + orbit_radius * cosf(camera_orbit_angle);
                float cam_y = py + orbit_radius * sinf(camera_orbit_angle);
                float cam_z = pz + orbit_height;
                cam_ent->position.x = cam_x;
                cam_ent->position.y = cam_y;
                cam_ent->position.z = cam_z;
                // Update camera data to reflect manual control
                if (cam_ent->data) {
                    CameraEntityData* cam_data = (CameraEntityData*)cam_ent->data;
                    cam_data->followDistance = orbit_radius;
                    cam_data->followHeight = orbit_height;
                }
            }
            // Play victory music (placeholder) once when timer expires
            static int victory_music_played = 0;
            if (!victory_music_played) {
                Mix_Music* victory_music = gfc_sound_load_music("sounds/music/cityland_results_music.wav");
                if (victory_music) {
                    Mix_HaltMusic();
                    Mix_PlayMusic(victory_music, 0); // Play once
                    Mix_VolumeMusic(g_music_muted ? 0 : g_music_volume); // Mute if bgm is muted (40% volume)
                    slog("Victory music played (placeholder) at bgm volume, muted=%d", g_music_muted);
                } else {
                    slog("Victory music placeholder not found");
                }
                victory_music_played = 1;
            }
        }

        // Draw tint overlays AFTER Vulkan render so they are visible
        // Only show tint if camera is zoomed in close enough
        float cam_dist = 0.0f;
        int player_in_ice = 0;
        int player_in_sticky = 0;
        if (dino1 && dino1->entity) {
            player_in_ice = entity_in_ice_area(dino1->entity);
            player_in_sticky = entity_in_sticky_area(dino1->entity);
        }
        if (cam_ent && cam_ent->data) {
            cam_dist = ((CameraEntityData*)cam_ent->data)->followDistance;
        }
        const float ZOOM_TINT_THRESHOLD = 8.0f; // Show tint if camera is closer than this
        if (cam_dist > 0.0f && cam_dist <= ZOOM_TINT_THRESHOLD) {
            if (player_in_ice) {
                gf2d_sprite_draw_fullscreen_tint(gfc_color(0.2f,0.5f,1.0f,0.35f)); // blue tint
            }
            if (player_in_sticky) {
                gf2d_sprite_draw_fullscreen_tint(gfc_color(1.0f,0.5f,0.1f,0.35f)); // orange tint
            }
        }

        // --- ICE AREA RANDOM SPAWN LOGIC (disabled on snow map: fixed ICESPOT zones instead) ---
        static float ice_area_next_spawn_time = -1.0f;
        if (g_zones_spawn_enabled && g_current_map != MAP_SNOWGLOBE) {
            if (ice_area_next_spawn_time < 0.0f) {
                // Set first spawn to a random time between 2 and 6 seconds after game start (more intense)
                ice_area_next_spawn_time = SDL_GetTicks() / 1000.0f + (2.0f + ((float)rand() / RAND_MAX) * 4.0f);
            }
            if (SDL_GetTicks() / 1000.0f > ice_area_next_spawn_time) {
                ice_area_spawn_random();
                ice_area_next_spawn_time = SDL_GetTicks() / 1000.0f + (6.0f + ((float)rand() / RAND_MAX) * 4.0f); // spawn every 6-10 seconds
            }
        }

        // --- STICKY AREA RANDOM SPAWN LOGIC ---
        static float sticky_area_next_spawn_time = -1.0f;
        if (g_zones_spawn_enabled) {
            if (sticky_area_next_spawn_time < 0.0f) {
                // Set first spawn to a random time between 3 and 8 seconds after game start (more intense)
                sticky_area_next_spawn_time = SDL_GetTicks() / 1000.0f + (3.0f + ((float)rand() / RAND_MAX) * 5.0f);
            }
            if (SDL_GetTicks() / 1000.0f > sticky_area_next_spawn_time) {
                sticky_area_spawn_random();
                sticky_area_next_spawn_time = SDL_GetTicks() / 1000.0f + (8.0f + ((float)rand() / RAND_MAX) * 5.0f); // spawn every 8-13 seconds
            }
        }
        
        }  // END OF GAMEPLAY POST-RENDER BLOCK

        if (gfc_input_command_down("exit")) _done = 1; // exit condition

        // Unlock mouse if ESC is pressed, but only outside gameplay
        if (current_game_state != GAME_STATE_GAMEPLAY && gfc_input_command_pressed("exit") && mouse_locked) {
            SDL_SetRelativeMouseMode(SDL_FALSE);
            mouse_locked = 0;
            slog("Mouse unlocked (ESC pressed)");
        }

        // Relock mouse if user clicks in window and it's unlocked (outside gameplay)
        if (current_game_state != GAME_STATE_GAMEPLAY && !mouse_locked && gf2d_mouse_button_pressed(0)) {
            SDL_SetRelativeMouseMode(SDL_TRUE);
            mouse_locked = 1;
            slog("Mouse relocked (LMB click)");
        }
        
        // Toggle fullscreen with Alt+Enter
        if ((gfc_input_command_pressed("togglefullscreen") || gfc_input_key_pressed("RETURN")) && (SDL_GetModState() & KMOD_ALT)) {
            SDL_Window* win = gf3d_vgraphics_get_window();
            if (win) {
                Uint32 flags = SDL_GetWindowFlags(win);
                if (flags & SDL_WINDOW_FULLSCREEN_DESKTOP) {
                    SDL_SetWindowFullscreen(win, 0);
                    slog("Toggled to windowed mode");
                } else {
                    SDL_SetWindowFullscreen(win, SDL_WINDOW_FULLSCREEN_DESKTOP);
                    slog("Toggled to fullscreen mode");
                }
            }
        }
        if (frame_count < 5) slog("Frame %d: Frame delay", frame_count);
        game_frame_delay();
        frame_count++;
    }
    vkDeviceWaitIdle(gf3d_vgraphics_get_default_logical_device());
    // Cleanup event watch
    SDL_DelEventWatch(sdl_wheel_watch, NULL);
    
    //cleanup
    if (world) {
        world_free(world);
    }
    slog("gf3d program end");
    exit(0);
    // slog_sync(); // test things
    // return  0;    // test things
}

void parse_arguments(int argc, char* argv[])
{
    int a;
    for (a = 1; a < argc; a++) {
        if (strcmp(argv[a], "--debug") == 0) {
            __DEBUG = 1;
        }
    }
}

void game_set_entities_spawned(int spawned) {
    g_gameplay_entities_spawned = spawned;
}

void game_set_zones_enabled(int enabled) {
    g_zones_spawn_enabled = enabled;
}

void game_set_random_crates_enabled(int enabled) {
    g_random_crates_enabled = enabled;
}

void game_set_random_jump_pads_enabled(int enabled) {
    g_random_jump_pads_enabled = enabled;
}

void game_frame_delay()
{
    Uint32 diff;
    static Uint32 now;
    static Uint32 then;
    then = now;
    slog_sync();// make sure logs get written when we have time to write it
    now = SDL_GetTicks();
    diff = (now - then);
    Uint32 delay = frame_delay;
    if (g_power_slow_active) {
        Uint32 tnow = SDL_GetTicks();
        if (tnow >= g_power_slow_end_time) {
            g_power_slow_active = 0;
            slog("[POWERUP] Slow Motion expired");
        } else {
            delay = (Uint32)(frame_delay / SLOW_MOTION_FACTOR);
        }
    }
    if (diff < delay)
    {
        SDL_Delay(delay - diff);
    }
    fps = 1000.0/fmax(SDL_GetTicks() - then,0.001);
//     slog("fps: %f",fps);
}
/*eol@eof*/

// Helper: compute world-space bounds from map entity and its mesh bounds, using current padding
// Extra asymmetrical margins to keep player away from top/right walls specifically
static float g_edge_margin_top = 0.0f;   // keep exact
static float g_edge_margin_right = 0.0f; // keep exact

static void compute_map_world_bounds_from_entity(Entity *mapEntity, World *world)
{
    if (!mapEntity || !mapEntity->mesh) return;
    // Prefer terrain's bounds (rectangle of floor) if available; else fallback to map mesh AABB
    GFC_Box b;
    if (world && world->terrain) {
        b = world->terrain->bounds;
    } else {
        b = mapEntity->mesh->bounds; // b.x/y/z = min corner, b.w/h/d = size
    }
    const GFC_Vector3D s = mapEntity->scale;
    const GFC_Vector3D p = mapEntity->position;
    // No rotation assumed for map entity
    const float extentX = (b.w) * s.x;
    const float extentY = (b.h) * s.y;
    const float shrinkX = extentX * g_map_shrink_pct;
    const float shrinkY = extentY * g_map_shrink_pct;
    g_map_min_x = p.x + (b.x) * s.x + g_map_pad + shrinkX;
    g_map_max_x = p.x + (b.x + b.w) * s.x - g_map_pad - shrinkX - g_edge_margin_right;
    g_map_min_y = p.y + (b.y) * s.y + g_map_pad + shrinkY;
    g_map_max_y = p.y + (b.y + b.h) * s.y - g_map_pad - shrinkY - g_edge_margin_top;
    // Ensure min <= max even at extreme shrink values
    if (g_map_min_x > g_map_max_x) { float mid = (g_map_min_x + g_map_max_x) * 0.5f; g_map_min_x = g_map_max_x = mid; }
    if (g_map_min_y > g_map_max_y) { float mid = (g_map_min_y + g_map_max_y) * 0.5f; g_map_min_y = g_map_max_y = mid; }

    // Apply any custom bounds clamps (e.g., front building walls)
    apply_map_bounds_clamps();
    
    slog("Map world bounds: X:[%.2f, %.2f] Y:[%.2f, %.2f] (exact, no shrink)",
        g_map_min_x, g_map_max_x, g_map_min_y, g_map_max_y);
}

/**
 * apply_map_bounds_clamps: Apply custom per-map clamping to prevent entities from passing through the game floor edges.
 * Creates a single rectangular bounding box that matches the actual game floor polygon bounds.
 * Called after compute_map_world_bounds_from_entity() to ensure clamps are always applied.
 */
static void apply_map_bounds_clamps(void)
{
    if (g_current_map == MAP_GRASSLAND) {
        // GAMEFLOOR bounds from map.obj (before scale):
        // X: [-37.520527, 37.554108]
        // Y: [-40.814079, 46.962906]
        // Map scale: 2.55x in both X and Y
        // Scaled bounds: X: [-95.677, 95.76], Y: [-104.07, 119.75]
        // Safety padding: PLAYER_RADIUS(4.0) + wall offset(5.5) = 9.5 units
        const float safety_pad = 9.5f;
        
        // World-space game floor bounds (scaled by 2.55x)
        const float floor_min_x = -37.520527f * 2.55f;  // ~-95.68
        const float floor_max_x = 37.554108f * 2.55f;   // ~95.76
        const float floor_min_y = -40.814079f * 2.55f;  // ~-104.07
        const float floor_max_y = 46.962906f * 2.55f;   // ~119.75
        
        // Apply safety padding to match floor edges
        g_map_min_x = floor_min_x + safety_pad;  // ~-86.18
        g_map_max_x = floor_max_x - safety_pad;  // ~86.26
        g_map_min_y = floor_min_y + safety_pad;  // ~-94.57
        g_map_max_y = floor_max_y - safety_pad;  // ~110.25
    }
    else if (g_current_map == MAP_SNOWGLOBE) {
        // FLOOR XY bounds from snowglobenew.obj scaled by 6.0:
        // X: [-60.943, 59.938]
        // Y: [-57.015, 57.015]
        // Safety padding: PLAYER_RADIUS(4.0) + wall offset(1.0) = 5.0 units
        const float safety_pad = 5.0f;
        
        const float floor_min_x = -60.943f;
        const float floor_max_x = 59.938f;
        const float floor_min_y = -57.015f;
        const float floor_max_y = 57.015f;
        
        // Apply safety padding to keep entities inside the scaled FLOOR geometry
        g_map_min_x = floor_min_x + safety_pad;  // ~-55.94
        g_map_max_x = floor_max_x - safety_pad;  // ~54.94
        g_map_min_y = floor_min_y + safety_pad;  // ~-52.02
        g_map_max_y = floor_max_y - safety_pad;  // ~52.02
    }
}
