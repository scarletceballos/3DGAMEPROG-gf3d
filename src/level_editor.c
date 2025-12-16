#include "level_editor.h"
#include "simple_logger.h"
#include "gfc_input.h"
#include "gf3d_camera.h"
#include "gf3d_mesh.h"
#include "gf3d_texture.h"
#include "gf2d_draw.h"
#include "gf2d_font.h"
#include "gf2d_mouse.h"
#include "main_menu.h"
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include <math.h>

static LevelEditor g_editor = {0};

// Entity type definitions
typedef struct {
    const char* name;
    const char* modelPath;
    GFC_Vector3D defaultScale;
    GFC_Color defaultColor;
} EntityTypeInfo;

static EntityTypeInfo g_entityTypes[EDITOR_ENTITY_COUNT] = {
    {"House", "models/houses/house2.obj", {9.5f, 9.5f, 10.5f}, {0.8f, 0.3f, 0.3f, 1.0f}},
    {"Guy", "models/people/guy.obj", {4.0f, 4.0f, 4.0f}, {0.3f, 1.0f, 0.3f, 1.0f}},
    {"Jump Pad", "models/jump_pad.obj", {4.0f, 4.0f, 4.0f}, {1.0f, 0.0f, 1.0f, 1.0f}},
    {"Crate", "models/primitives/cube.obj", {1.2f, 1.2f, 1.2f}, {0.55f, 0.27f, 0.07f, 1.0f}},
    {"Powerup", "models/primitives/cube.obj", {0.8f, 0.8f, 0.8f}, {1.0f, 1.0f, 0.0f, 1.0f}}
};

void level_editor_init() {
    memset(&g_editor, 0, sizeof(LevelEditor));
    g_editor.selectedType = EDITOR_ENTITY_HOUSE;
    g_editor.zOffset = 1.45f;
    g_editor.placementRotation = 0.0f;
    g_editor.showHelp = 1;
    slog("Level editor initialized");
}

void level_editor_start(MapType baseMap) {
    g_editor.active = 1;
    g_editor.placementPos = gfc_vector3d(0, 0, 1.45f);
    g_editor.zOffset = 1.45f;
    g_editor.spawnZones = 0;  // Ice/sticky zones disabled by default
    g_editor.saveConfirmTimer = 0;  // No save confirmation showing
    g_editor.spawnCrates = 0; // Disable random crates by default in editor
    g_editor.spawnJumpPads = 0; // Disable random jump pads by default in editor
    g_editor.clickDelayTimer = 30;  // 0.5 second delay at 60fps to prevent accidental click
    g_editor.tempEntities = NULL;
    g_editor.tempEntityCount = 0;
    
    // Free any existing level before creating new one
    if (g_editor.currentLevel) {
        level_loader_free(g_editor.currentLevel);
        g_editor.currentLevel = NULL;
    }
    
    // Create a new level with NO entities
    g_editor.currentLevel = (LevelData*)calloc(1, sizeof(LevelData));
    if (g_editor.currentLevel) {
        strcpy(g_editor.currentLevel->name, "My Custom Level");
        g_editor.currentLevel->baseMap = baseMap;
        g_editor.currentLevel->entityCount = 0;
        g_editor.currentLevel->entities = NULL;  // No entities by default
    }
    
    // Create preview entity that follows cursor (NOT added to level entities)
    if (!g_editor.previewEntity) {
        g_editor.previewEntity = entity_new();
        if (g_editor.previewEntity) {
            strcpy(g_editor.previewEntity->name, "EDITOR_PREVIEW");  // Special name to identify it
            EntityTypeInfo* typeInfo = &g_entityTypes[g_editor.selectedType];
            g_editor.previewEntity->mesh = gf3d_mesh_load(typeInfo->modelPath);
            g_editor.previewEntity->scale = typeInfo->defaultScale;
            g_editor.previewEntity->color = gfc_color(0.5f, 0.5f, 1.0f, 0.6f); // Semi-transparent blue
            // Keep _inuse = 1 so entity is valid and renders properly
        }
    }
    
    // Set camera to top-down view
    // Position camera high above the map looking straight down
    GFC_Vector3D cameraPos = gfc_vector3d(0, 0, 50);  // Camera 50 units above
    gf3d_camera_look_at(
        gfc_vector3d(0, 0, 0),              // Look at center of map at floor level
        &cameraPos                          // Camera position
    );
    
    slog("Level editor started with base map: %d", baseMap);
}

void level_editor_stop() {
    g_editor.active = 0;
    
    // Free any temporary entities spawned for editor visualization
    if (g_editor.tempEntities && g_editor.tempEntityCount > 0) {
        for (Uint32 i = 0; i < g_editor.tempEntityCount; ++i) {
            if (g_editor.tempEntities[i]) {
                entity_free(g_editor.tempEntities[i]);
            }
        }
        free(g_editor.tempEntities);
        g_editor.tempEntities = NULL;
        g_editor.tempEntityCount = 0;
    }

    if (g_editor.previewEntity) {
        entity_free(g_editor.previewEntity);
        g_editor.previewEntity = NULL;
    }
    
    if (g_editor.currentLevel) {
        level_loader_free(g_editor.currentLevel);
        g_editor.currentLevel = NULL;
    }
    
    slog("Level editor stopped");
}

void level_editor_reset_level() {
    // Reset the current level to empty (all entities removed)
    if (g_editor.currentLevel) {
        if (g_editor.currentLevel->entities) {
            free(g_editor.currentLevel->entities);
            g_editor.currentLevel->entities = NULL;
        }
        g_editor.currentLevel->entityCount = 0;
        slog("Level editor: level reset to empty state");
    }
}

int level_editor_is_active() {
    return g_editor.active;
}

const char* level_editor_get_entity_name(EditorEntityType type) {
    if (type >= 0 && type < EDITOR_ENTITY_COUNT) {
        return g_entityTypes[type].name;
    }
    return "Unknown";
}

Entity* level_editor_get_preview_entity() {
    return g_editor.previewEntity;
}

void level_editor_update(float deltaTime) {
    if (!g_editor.active) return;
    
    // Get mouse position in screen space
    GFC_Vector2D mousePos = gf2d_mouse_get_position();
    
    // Get camera position (looking straight down from above)
    GFC_Vector3D cameraPos = gf3d_camera_get_position();
    
    // For top-down view: camera is at some height looking down
    // Simple screen-to-world conversion:
    // Screen center (640, 360) maps to camera position (cameraPos.x, cameraPos.y)
    // Scale factor depends on camera height and FOV
    float screenWidth = 1280.0f;
    float screenHeight = 720.0f;
    float fov = 45.0f * 3.14159f / 180.0f;
    float cameraHeight = cameraPos.z;
    
    // Calculate the world units per pixel based on FOV and camera height
    // For a 45-degree FOV, at height h, the world covers 2*h units
    float worldHeight = 2.0f * cameraHeight * tanf(fov / 2.0f);
    float worldWidth = worldHeight * (screenWidth / screenHeight);
    float unitsPerPixelX = worldWidth / screenWidth;
    float unitsPerPixelY = worldHeight / screenHeight;
    
    // Convert screen coordinates to world offset from camera center
    float offsetX = (mousePos.x - screenWidth / 2.0f) * unitsPerPixelX;
    float offsetY = (mousePos.y - screenHeight / 2.0f) * unitsPerPixelY;
    
    // Camera is looking straight down, so we need to swap axes
    // Screen X (horizontal) maps to world Y
    // Screen Y (vertical) maps to world X
    g_editor.placementPos.x = cameraPos.x - offsetY;   // Screen vertical (Y) -> world X
    g_editor.placementPos.y = cameraPos.y - offsetX;   // Screen horizontal (X) -> world Y (negated for correct direction)
    g_editor.placementPos.z = g_editor.zOffset;
    
    // WASD for camera pan (moving left, right, forward, back)
    float panSpeed = 20.0f;
    if (gfc_input_key_pressed("w")) {
        gf3d_camera_walk_forward(panSpeed * deltaTime);
    }
    if (gfc_input_key_pressed("s")) {
        gf3d_camera_walk_forward(-panSpeed * deltaTime);
    }
    if (gfc_input_key_pressed("a")) {
        gf3d_camera_walk_right(-panSpeed * deltaTime);
    }
    if (gfc_input_key_pressed("d")) {
        gf3d_camera_walk_right(panSpeed * deltaTime);
    }
    
    // Mouse wheel for zoom in/out
    static int prev_wheel_up = 0, prev_wheel_down = 0;
    int wheel_up = gfc_input_command_pressed("panup");
    int wheel_down = gfc_input_command_pressed("pandown");
    
    if (wheel_up && !prev_wheel_up) {
        gf3d_camera_move_up(-5.0f);  // Zoom in (move camera down)
    }
    if (wheel_down && !prev_wheel_down) {
        gf3d_camera_move_up(5.0f);   // Zoom out (move camera up)
    }
    prev_wheel_up = wheel_up;
    prev_wheel_down = wheel_down;
    
    // Cycle through entity types with number keys
    static EditorEntityType prevType = EDITOR_ENTITY_HOUSE;
    if (gfc_input_key_pressed("1")) g_editor.selectedType = EDITOR_ENTITY_HOUSE;
    if (gfc_input_key_pressed("2")) g_editor.selectedType = EDITOR_ENTITY_GUY;
    if (gfc_input_key_pressed("3")) g_editor.selectedType = EDITOR_ENTITY_JUMP_PAD;
    if (gfc_input_key_pressed("4")) g_editor.selectedType = EDITOR_ENTITY_CRATE;
    if (gfc_input_key_pressed("5")) g_editor.selectedType = EDITOR_ENTITY_POWERUP;
    
    // Update preview entity if type changed
    if (g_editor.selectedType != prevType && g_editor.previewEntity) {
        EntityTypeInfo* typeInfo = &g_entityTypes[g_editor.selectedType];
        if (g_editor.previewEntity->mesh) {
            // Don't free - mesh is cached
        }
        g_editor.previewEntity->mesh = gf3d_mesh_load(typeInfo->modelPath);
        g_editor.previewEntity->scale = typeInfo->defaultScale;
        prevType = g_editor.selectedType;
    }
    
    // Update preview entity position to follow cursor
    if (g_editor.previewEntity) {
        g_editor.previewEntity->position = g_editor.placementPos;
        g_editor.previewEntity->rotation.z = g_editor.placementRotation;
    }
    
    // Adjust Z offset with PageUp/PageDown
    if (gfc_input_key_pressed("PAGEUP")) {
        g_editor.zOffset += 0.5f;
        slog("Z offset: %.2f", g_editor.zOffset);
    }
    if (gfc_input_key_pressed("PAGEDOWN")) {
        g_editor.zOffset -= 0.5f;
        if (g_editor.zOffset < 0.0f) g_editor.zOffset = 0.0f;
        slog("Z offset: %.2f", g_editor.zOffset);
    }
    
    // Rotate with R key
    static int prev_r_pressed = 0;
    int r_pressed = gfc_input_key_pressed("r");
    if (r_pressed && !prev_r_pressed) {
        g_editor.placementRotation += 45.0f;
        if (g_editor.placementRotation >= 360.0f) g_editor.placementRotation = 0.0f;
        slog("Rotation: %.2f", g_editor.placementRotation);
    }
    prev_r_pressed = r_pressed;
    
    // Decrement click delay timer
    if (g_editor.clickDelayTimer > 0) {
        g_editor.clickDelayTimer--;
    }
    
    // Place entity with left mouse button (only if delay timer has expired)
    static int prev_mouse_down = 0;
    int mouse_down = gf2d_mouse_button_state(0); // Left button
    if (mouse_down && !prev_mouse_down && g_editor.clickDelayTimer <= 0) {
        level_editor_place_entity();
    }
    prev_mouse_down = mouse_down;
    
    // Save with F5
    static int prev_f5 = 0;
    int f5_pressed = gfc_input_key_pressed("F5");
    if (f5_pressed && !prev_f5) {
        if (level_editor_save_level("levels/custom_level.json")) {
            g_editor.saveConfirmTimer = 120;  // Show confirmation for 2 seconds (60fps)
        }
    }
    prev_f5 = f5_pressed;
    
    // Toggle ice/sticky zones with Z key
    static int prev_z = 0;
    int z_pressed = gfc_input_key_pressed("z");
    if (z_pressed && !prev_z) {
        g_editor.spawnZones = !g_editor.spawnZones;
        slog("[EDITOR] Zone spawning %s", g_editor.spawnZones ? "ENABLED" : "DISABLED");
    }
    prev_z = z_pressed;

    // Toggle random crate spawn with C key
    static int prev_c = 0;
    int c_pressed = gfc_input_key_pressed("c");
    if (c_pressed && !prev_c) {
        g_editor.spawnCrates = !g_editor.spawnCrates;
        slog("[EDITOR] Crate random spawning %s", g_editor.spawnCrates ? "ENABLED" : "DISABLED");
    }
    prev_c = c_pressed;

    // Toggle random jump pad spawn with J key
    static int prev_j = 0;
    int j_pressed = gfc_input_key_pressed("j");
    if (j_pressed && !prev_j) {
        g_editor.spawnJumpPads = !g_editor.spawnJumpPads;
        slog("[EDITOR] Jump pad random spawning %s", g_editor.spawnJumpPads ? "ENABLED" : "DISABLED");
    }
    prev_j = j_pressed;
    
    // Toggle help with H
    static int prev_h = 0;
    int h_pressed = gfc_input_key_pressed("h");
    if (h_pressed && !prev_h) {
        g_editor.showHelp = !g_editor.showHelp;
    }
    prev_h = h_pressed;
    
    // Play test with P key
    static int prev_p = 0;
    int p_pressed = gfc_input_key_pressed("p");
    if (p_pressed && !prev_p) {
        level_editor_start_playtest();
    }
    prev_p = p_pressed;
    
    // Decrement save confirmation timer
    if (g_editor.saveConfirmTimer > 0) {
        g_editor.saveConfirmTimer--;
    }
}

void level_editor_place_entity() {
    if (!g_editor.currentLevel) return;
    
    // Allocate space for new entity
    Uint32 newCount = g_editor.currentLevel->entityCount + 1;
    LevelEntityDef* newEntities = (LevelEntityDef*)realloc(
        g_editor.currentLevel->entities,
        newCount * sizeof(LevelEntityDef)
    );
    
    if (!newEntities) {
        slog("Failed to allocate space for new entity");
        return;
    }
    
    g_editor.currentLevel->entities = newEntities;
    LevelEntityDef* def = &g_editor.currentLevel->entities[g_editor.currentLevel->entityCount];
    g_editor.currentLevel->entityCount = newCount;
    
    // Fill in entity definition
    EntityTypeInfo* typeInfo = &g_entityTypes[g_editor.selectedType];
    
    switch(g_editor.selectedType) {
        case EDITOR_ENTITY_HOUSE: strcpy(def->type, "house"); break;
        case EDITOR_ENTITY_GUY: strcpy(def->type, "guy"); break;
        case EDITOR_ENTITY_JUMP_PAD: strcpy(def->type, "jump_pad"); break;
        case EDITOR_ENTITY_CRATE: strcpy(def->type, "crate"); break;
        case EDITOR_ENTITY_POWERUP: strcpy(def->type, "powerup"); break;
        default: strcpy(def->type, "unknown"); break;
    }
    
    strcpy(def->model, typeInfo->modelPath);
    def->position = g_editor.placementPos;
    def->rotation = gfc_vector3d(0, 0, g_editor.placementRotation);
    def->scale = typeInfo->defaultScale;
    def->color = typeInfo->defaultColor;
    
    // Randomize powerup type if it's a powerup
    if (g_editor.selectedType == EDITOR_ENTITY_POWERUP) {
        def->powerupType = 1 + (rand() % 6);  // Random type 1-6
    } else {
        def->powerupType = 0;  // Not a powerup
    }
    
    // Spawn the entity immediately so it's visible in the editor
    extern float g_map_floor_z;
    Mesh* mesh = gf3d_mesh_load(def->model);
    if (mesh) {
        Entity* ent = entity_new();
        if (ent) {
            snprintf(ent->name, sizeof(ent->name), "%s_placed_%d", def->type, newCount - 1);
            ent->mesh = mesh;
            ent->position = def->position;
            ent->rotation = def->rotation;
            ent->scale = def->scale;
            ent->color = def->color;
            ent->bounds = mesh->bounds;
            ent->drawShadow = 0;  // No shadows in editor
            
            // Basic bounds setup for all types
            gfc_box_scale_local(&ent->bounds, ent->scale.x, ent->scale.y, ent->scale.z);
            gfc_box_translate_local(&ent->bounds, ent->position.x, ent->position.y, ent->position.z);
            
            // Track this temp entity so we can clean it before playtest
            Uint32 tcount = g_editor.tempEntityCount + 1;
            Entity** tmp = (Entity**)realloc(g_editor.tempEntities, tcount * sizeof(Entity*));
            if (tmp) {
                g_editor.tempEntities = tmp;
                g_editor.tempEntities[g_editor.tempEntityCount] = ent;
                g_editor.tempEntityCount = tcount;
            }

            slog("Spawned %s entity immediately for editor visibility", def->type);
        }
    }
    
    slog("Placed %s at (%.2f, %.2f, %.2f)", def->type, 
         def->position.x, def->position.y, def->position.z);
}

void level_editor_draw() {
    if (!g_editor.active) return;
    
    // Draw UI overlay with shadows for better visibility
    GFC_Vector2D textPos = {10, 10};
    GFC_Color white = gfc_color8(255, 255, 255, 255);
    GFC_Color yellow = gfc_color8(255, 255, 0, 255);
    GFC_Color green = gfc_color8(0, 255, 0, 255);
    GFC_Color cyan = gfc_color8(0, 255, 255, 255);
    GFC_Color shadow = gfc_color(0, 0, 0, 0.8f);
    
    // Title with thick shadow for visibility
    gf2d_font_draw_line_tag("=== LEVEL EDITOR (TOP-DOWN VIEW) ===", FT_H2, shadow, gfc_vector2d(textPos.x+3, textPos.y+3));
    gf2d_font_draw_line_tag("=== LEVEL EDITOR (TOP-DOWN VIEW) ===", FT_H2, white, textPos);
    textPos.y += 35;
    
    char buffer[256];
    snprintf(buffer, sizeof(buffer), "Selected: %s", 
             level_editor_get_entity_name(g_editor.selectedType));
    gf2d_font_draw_line_tag(buffer, FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
    gf2d_font_draw_line_tag(buffer, FT_H3, yellow, textPos);
    textPos.y += 25;
    
    snprintf(buffer, sizeof(buffer), "Entities: %d", 
             g_editor.currentLevel ? g_editor.currentLevel->entityCount : 0);
    gf2d_font_draw_line_tag(buffer, FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
    gf2d_font_draw_line_tag(buffer, FT_H3, cyan, textPos);
    textPos.y += 25;
    
    // Show save confirmation message
    if (g_editor.saveConfirmTimer > 0) {
        GFC_Color green = gfc_color8(0, 255, 0, 255);
        gf2d_font_draw_line_tag("Level Saved!", FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
        gf2d_font_draw_line_tag("Level Saved!", FT_H3, green, textPos);
        textPos.y += 25;
    }
    
    // Show zone spawning status
    snprintf(buffer, sizeof(buffer), "Ice/Sticky Zones: %s", 
             g_editor.spawnZones ? "ENABLED" : "DISABLED");
    GFC_Color zoneColor = g_editor.spawnZones ? gfc_color8(0, 255, 255, 255) : gfc_color8(128, 128, 128, 255);
    gf2d_font_draw_line_tag(buffer, FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
    gf2d_font_draw_line_tag(buffer, FT_H3, zoneColor, textPos);
    textPos.y += 25;

    // Show crate spawning status
    snprintf(buffer, sizeof(buffer), "Random Crates: %s", 
             g_editor.spawnCrates ? "ENABLED" : "DISABLED");
    GFC_Color crateColor = g_editor.spawnCrates ? gfc_color8(200, 160, 0, 255) : gfc_color8(128, 128, 128, 255);
    gf2d_font_draw_line_tag(buffer, FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
    gf2d_font_draw_line_tag(buffer, FT_H3, crateColor, textPos);
    textPos.y += 25;

    // Show jump pad spawning status
    snprintf(buffer, sizeof(buffer), "Random Jump Pads: %s", 
             g_editor.spawnJumpPads ? "ENABLED" : "DISABLED");
    GFC_Color padColor = g_editor.spawnJumpPads ? gfc_color8(255, 0, 255, 255) : gfc_color8(128, 128, 128, 255);
    gf2d_font_draw_line_tag(buffer, FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
    gf2d_font_draw_line_tag(buffer, FT_H3, padColor, textPos);
    textPos.y += 25;
    
    snprintf(buffer, sizeof(buffer), "Cursor Position: (%.1f, %.1f)", 
             g_editor.placementPos.x, g_editor.placementPos.y);
    gf2d_font_draw_line_tag(buffer, FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
    gf2d_font_draw_line_tag(buffer, FT_H3, white, textPos);
    textPos.y += 25;
    
    snprintf(buffer, sizeof(buffer), "Z-Height: %.2f", g_editor.zOffset);
    gf2d_font_draw_line_tag(buffer, FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
    gf2d_font_draw_line_tag(buffer, FT_H3, white, textPos);
    textPos.y += 25;
    
    snprintf(buffer, sizeof(buffer), "Rotation: %.0f°", g_editor.placementRotation);
    gf2d_font_draw_line_tag(buffer, FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
    gf2d_font_draw_line_tag(buffer, FT_H3, white, textPos);
    textPos.y += 35;
    
    if (g_editor.showHelp) {
        gf2d_font_draw_line_tag("--- CONTROLS ---", FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
        gf2d_font_draw_line_tag("--- CONTROLS ---", FT_H3, green, textPos);
        textPos.y += 30;
        
        gf2d_font_draw_line_tag("1-5: Select entity type", FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
        gf2d_font_draw_line_tag("1-5: Select entity type", FT_H3, white, textPos);
        textPos.y += 20;
        
        gf2d_font_draw_line_tag("Left Click: Place entity", FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
        gf2d_font_draw_line_tag("Left Click: Place entity", FT_H3, white, textPos);
        textPos.y += 20;
        
        gf2d_font_draw_line_tag("WASD: Pan camera", FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
        gf2d_font_draw_line_tag("WASD: Pan camera", FT_H3, white, textPos);
        textPos.y += 20;
        
        gf2d_font_draw_line_tag("Mouse Wheel: Zoom", FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
        gf2d_font_draw_line_tag("Mouse Wheel: Zoom", FT_H3, white, textPos);
        textPos.y += 20;
        
        gf2d_font_draw_line_tag("PgUp/PgDn: Adjust Z-height", FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
        gf2d_font_draw_line_tag("PgUp/PgDn: Adjust Z-height", FT_H3, white, textPos);
        textPos.y += 20;
        
        gf2d_font_draw_line_tag("R: Rotate", FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
        gf2d_font_draw_line_tag("R: Rotate", FT_H3, white, textPos);
        textPos.y += 20;
        
        gf2d_font_draw_line_tag("P: Play Test Level", FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
        gf2d_font_draw_line_tag("P: Play Test Level", FT_H3, yellow, textPos);
        textPos.y += 20;
        
        gf2d_font_draw_line_tag("F5: Save level", FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
        gf2d_font_draw_line_tag("F5: Save level", FT_H3, white, textPos);
        textPos.y += 20;
        
        gf2d_font_draw_line_tag("Z: Toggle ice/sticky zones", FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
        gf2d_font_draw_line_tag("Z: Toggle ice/sticky zones", FT_H3, white, textPos);
        textPos.y += 20;

        gf2d_font_draw_line_tag("C: Toggle random crates", FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
        gf2d_font_draw_line_tag("C: Toggle random crates", FT_H3, white, textPos);
        textPos.y += 20;

        gf2d_font_draw_line_tag("J: Toggle random jump pads", FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
        gf2d_font_draw_line_tag("J: Toggle random jump pads", FT_H3, white, textPos);
        textPos.y += 20;
        
        gf2d_font_draw_line_tag("ESC: Exit editor", FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
        gf2d_font_draw_line_tag("ESC: Exit editor", FT_H3, white, textPos);
        textPos.y += 20;
        
        gf2d_font_draw_line_tag("H: Toggle help", FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
        gf2d_font_draw_line_tag("H: Toggle help", FT_H3, white, textPos);
    } else {
        gf2d_font_draw_line_tag("Press H for help", FT_H3, shadow, gfc_vector2d(textPos.x+2, textPos.y+2));
        gf2d_font_draw_line_tag("Press H for help", FT_H3, green, textPos);
    }
    
    // Draw LARGE crosshair at mouse position for high visibility
    GFC_Vector2D mousePos = gf2d_mouse_get_position();
    GFC_Color red = gfc_color8(255, 0, 0, 255);
    GFC_Color brightYellow = gfc_color8(255, 255, 0, 255);
    
    // Draw thick crosshair (multiple lines for thickness)
    float crossSize = 20.0f;
    for (int offset = -1; offset <= 1; offset++) {
        // Horizontal line
        gf2d_draw_line(gfc_vector2d(mousePos.x - crossSize, mousePos.y + offset), 
                       gfc_vector2d(mousePos.x + crossSize, mousePos.y + offset), red);
        // Vertical line
        gf2d_draw_line(gfc_vector2d(mousePos.x + offset, mousePos.y - crossSize), 
                       gfc_vector2d(mousePos.x + offset, mousePos.y + crossSize), red);
    }
    
    // Draw larger circle around cursor
    float radius = 25.0f;
    int segments = 24;
    for (int i = 0; i < segments; i++) {
        float angle1 = (float)i / segments * 2.0f * 3.14159f;
        float angle2 = (float)(i + 1) / segments * 2.0f * 3.14159f;
        GFC_Vector2D p1 = gfc_vector2d(mousePos.x + cosf(angle1) * radius, 
                                       mousePos.y + sinf(angle1) * radius);
        GFC_Vector2D p2 = gfc_vector2d(mousePos.x + cosf(angle2) * radius, 
                                       mousePos.y + sinf(angle2) * radius);
        gf2d_draw_line(p1, p2, brightYellow);
    }
}

int level_editor_save_level(const char* filename) {
    if (!g_editor.currentLevel) {
        slog("No level to save");
        return 0;
    }
    
    int result = level_loader_save(filename, g_editor.currentLevel);
    if (result) {
        slog("Level saved successfully to %s", filename);
    }
    return result;
}

int level_editor_load_level(const char* filename) {
    if (g_editor.currentLevel) {
        level_loader_free(g_editor.currentLevel);
    }
    
    g_editor.currentLevel = level_loader_load(filename);
    if (g_editor.currentLevel) {
        slog("Level loaded successfully from %s", filename);
        return 1;
    }
    return 0;
}

void level_editor_start_playtest() {
    // Save current level first
    const char* playtest_file = "levels/playtest_level.json";
    if (level_editor_save_level(playtest_file)) {
        slog("[EDITOR] Starting playtest - level saved to %s", playtest_file);
        // Clear any temp entities spawned during editing to avoid duplicates
        if (g_editor.tempEntities && g_editor.tempEntityCount > 0) {
            for (Uint32 i = 0; i < g_editor.tempEntityCount; ++i) {
                if (g_editor.tempEntities[i]) {
                    entity_free(g_editor.tempEntities[i]);
                }
            }
            free(g_editor.tempEntities);
            g_editor.tempEntities = NULL;
            g_editor.tempEntityCount = 0;
        }
        
        // Mark entities as already spawned to prevent normal gameplay spawning
        extern void game_set_entities_spawned(int spawned);
        game_set_entities_spawned(1);
        
        // Set zone spawning based on editor toggle
        extern void game_set_zones_enabled(int enabled);
        game_set_zones_enabled(g_editor.spawnZones);
        slog("[EDITOR] Zone spawning %s for playtest", g_editor.spawnZones ? "ENABLED" : "DISABLED");

        // Set random crate/jump pad spawning based on editor toggles
        extern void game_set_random_crates_enabled(int enabled);
        extern void game_set_random_jump_pads_enabled(int enabled);
        game_set_random_crates_enabled(g_editor.spawnCrates);
        game_set_random_jump_pads_enabled(g_editor.spawnJumpPads);
        slog("[EDITOR] Random crates %s, random jump pads %s for playtest",
            g_editor.spawnCrates ? "ENABLED" : "DISABLED",
            g_editor.spawnJumpPads ? "ENABLED" : "DISABLED");
        
        // Spawn entities from current level before transitioning
        if (g_editor.currentLevel) {
            // Get map floor Z (assuming grassland for now)
            extern float g_map_floor_z;
            level_loader_spawn_entities(g_editor.currentLevel, g_map_floor_z, NULL);
            slog("[EDITOR] Spawned %d entities for playtest", g_editor.currentLevel->entityCount);
        }
        
        // Transition to gameplay state
        main_menu_set_state(GAME_STATE_GAMEPLAY);
        slog("[EDITOR] Transitioned to gameplay for playtest");
    } else {
        slog("[EDITOR] Failed to save level for playtest");
    }
}
