#include "ice_zone.h"
#include "simple_logger.h"
#include <stdlib.h>
#include <stdio.h>

/**
 * Spawn fixed ice zones at ICESPOT locations for the snow map.
 * 
 * ICESPOT locations extracted from snowglobenew.obj (unscaled):
 * - ICESPOT_1: center (5.01, 4.18, 1.66), radius 2.41
 * - ICESPOT_2: center (4.53, -3.89, 1.74), radius 1.86
 * 
 * With 3x scale: multiply center positions and radii by 3.0
 */
void ice_zone_spawn_fixed_locations(MapType current_map, float floor_z) {
    // Only spawn ice zones on the snow map
    if (current_map != MAP_SNOWGLOBE) {
        return;
    }
    
    // Scale factor for the snow map (from map_manager.c)
    float scale = 6.0f;
    
    // ICESPOT locations (unscaled from OBJ)
    typedef struct {
        float center_x;
        float center_y;
        float radius;
    } IceSpot;
    
    IceSpot spots[] = {
        { 5.01f, 4.18f, 2.41f },    // ICESPOT_1
        { 4.53f, -3.89f, 1.86f },   // ICESPOT_2
    };
    int num_spots = sizeof(spots) / sizeof(IceSpot);
    
    slog("[ICE_ZONE] Spawning %d fixed ice zones for snow map", num_spots);
    
    for (int i = 0; i < num_spots; i++) {
        Entity* ent = entity_new();
        if (!ent) {
            slog("[ERROR] Failed to allocate ice zone entity");
            continue;
        }
        
        // Apply 3x scale to center and radius
        float scaled_x = spots[i].center_x * scale;
        float scaled_y = spots[i].center_y * scale;
        float scaled_radius = spots[i].radius * scale;
        
        // Create distinctive name for tracking
        snprintf(ent->name, sizeof(ent->name), "ice_zone_%d", i + 1);
        
        // Position at floor level
        ent->position = gfc_vector3d(scaled_x, scaled_y, floor_z);
        
        // Load sphere mesh for visual representation
        Mesh* iceMesh = gf3d_mesh_load("models/primitives/sphere.obj");
        ent->mesh = iceMesh;
        ent->texture = NULL;
        
        // Scale to match radius (2D circle at top view, with reduced Z for dome shape)
        ent->scale = gfc_vector3d(scaled_radius * 2.0f, scaled_radius * 2.0f, scaled_radius);
        
        ent->rotation = gfc_vector3d(0, 0, 0);
        
        // Semi-transparent blue color (same as ice_area)
        ent->color = gfc_color(0.2f, 0.5f, 1.0f, 0.2f);
        
        ent->drawShadow = 0;
        
        // No movement or physics for ice zones
        ent->velocity = gfc_vector3d(0, 0, 0);
        ent->acceleration = gfc_vector3d(0, 0, 0);
        ent->think = NULL;
        ent->update = NULL;
        ent->doGenericUpdate = 0;
        ent->static_bounds = 1;
        
        // No custom data needed for fixed zones (unlike ice_area)
        ent->data = NULL;
        
        slog("[ICE_ZONE] Spawned ice_zone_%d at (%.2f, %.2f, %.2f) with radius %.2f (scaled from %.2f, %.2f, %.2f)",
             i + 1,
             scaled_x, scaled_y, floor_z,
             scaled_radius,
             spots[i].center_x, spots[i].center_y, spots[i].radius);
    }
    
    slog("[ICE_ZONE] Fixed ice zones spawning complete");
}
