#include "ice_area.h"
#include "simple_logger.h"
#include <stdlib.h>
#include <time.h>

#define ICE_AREA_MIN_SIZE 8.0f
#define ICE_AREA_MAX_SIZE 32.0f
#define ICE_AREA_MIN_DURATION 6.0f
#define ICE_AREA_MAX_DURATION 14.0f
#define ICE_AREA_RISE_SPEED 0.44f // Accelerated by 80% from 0.08f
#define ICE_AREA_ALPHA 0.45f

extern float g_map_min_x;
extern float g_map_max_x;
extern float g_map_min_y;
extern float g_map_max_y;

void ice_area_think(Entity* self) {
    if (!self || !self->data) return;
    IceAreaData* data = (IceAreaData*)self->data;
    float now = SDL_GetTicks() / 1000.0f;
    float t = now - data->spawn_time;
    if (t > data->duration) {
        self->_inuse = 0;
        return;
    }
    // Always keep at max Z scale after rising
    float max_rise = 6.5f;
    float rise = t * ICE_AREA_RISE_SPEED;
    if (rise > max_rise) rise = max_rise;
    data->rise_height = max_rise;
    self->scale.z = 1.2f + max_rise; // Maintain max Z scale
    self->position.z = max_rise;
    // Move across the map like a snow storm
    // Pick a direction at spawn and move at constant speed
    if (data->active) {
        // On first think, pick a random direction and speed
        float angle = ((float)rand() / RAND_MAX) * 2.0f * (float)GFC_PI;
        float speed = 2.0f + ((float)rand() / RAND_MAX) * 3.0f; // 2-5 units/sec
        data->active = 0;
        data->vx = cosf(angle) * speed;
        data->vy = sinf(angle) * speed;
    }
    self->position.x += data->vx * (1.0f/60.0f); // Assume ~60fps
    self->position.y += data->vy * (1.0f/60.0f);
    // Clamp to map bounds
    if (self->position.x < g_map_min_x) self->position.x = g_map_min_x;
    if (self->position.x > g_map_max_x) self->position.x = g_map_max_x;
    if (self->position.y < g_map_min_y) self->position.y = g_map_min_y;
    if (self->position.y > g_map_max_y) self->position.y = g_map_max_y;
    slog("[ICE_AREA] Storm: pos=(%.2f, %.2f, %.2f) vel=(%.2f, %.2f)", self->position.x, self->position.y, self->position.z, data->vx, data->vy);
    slog_sync();
    // Color: fully opaque blue
    self->color = gfc_color(0.2f, 0.5f, 1.0f, ICE_AREA_ALPHA); // semi-transparent blue
}

void ice_area_spawn_random() {
    Entity* ent = entity_new();
    if (!ent) return;
    gfc_line_cpy(ent->name, "ice_area");
    float size = ICE_AREA_MIN_SIZE + ((float)rand() / RAND_MAX) * (ICE_AREA_MAX_SIZE - ICE_AREA_MIN_SIZE);
    // Make area much larger and round
    size *= 2.0f; // double size for intensity
    float x = g_map_min_x + ((float)rand() / RAND_MAX) * (g_map_max_x - g_map_min_x - size);
    float y = g_map_min_y + ((float)rand() / RAND_MAX) * (g_map_max_y - g_map_min_y - size);
    ent->position = gfc_vector3d(x + size/2, y + size/2, 0);
    slog("[ICE_AREA] Spawned at (%.2f, %.2f, %.2f) size=%.2f (SPHERE)", ent->position.x, ent->position.y, ent->position.z, size);
    slog_sync();
    Mesh* iceMesh = gf3d_mesh_load("models/primitives/sphere.obj");
    ent->mesh = iceMesh;
    ent->texture = NULL;
    ent->scale = gfc_vector3d(size, size, size * 0.5f); // Half-sphere dome, see-through outline
    ent->rotation = gfc_vector3d(0,0,0);
    ent->color = gfc_color(0.2f, 0.5f, 1.0f, 0.15f); // Very transparent blue outline
    ent->drawShadow = 0;
    ent->think = ice_area_think;
    ent->doGenericUpdate = 1;
    ent->velocity = gfc_vector3d(0,0,0); // Prevent movement by physics
    ent->acceleration = gfc_vector3d(0,0,0); // Prevent acceleration
    ent->update = NULL; // Prevent custom update logic
    ent->static_bounds = 1; // Already set, but ensure physics doesn't move it
    IceAreaData* data = calloc(1, sizeof(IceAreaData));
    data->spawn_time = SDL_GetTicks() / 1000.0f;
    data->duration = 9.0f; // always active for 9 seconds
    data->rise_height = 0;
    data->active = 1;
    data->vx = 0.0f;
    data->vy = 0.0f;
    ent->data = data;
}
