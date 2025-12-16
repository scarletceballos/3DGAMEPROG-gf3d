#include "sticky_area.h"
#include "simple_logger.h"
#include <stdlib.h>
#include <time.h>

#define STICKY_AREA_MIN_SIZE 8.0f
#define STICKY_AREA_MAX_SIZE 32.0f
#define STICKY_AREA_RISE_SPEED 0.44f
#define STICKY_AREA_ALPHA 0.45f
#define STICKY_AREA_DURATION 8.6f

extern float g_map_min_x;
extern float g_map_max_x;
extern float g_map_min_y;
extern float g_map_max_y;

void sticky_area_think(Entity* self) {
    if (!self || !self->data) return;
    StickyAreaData* data = (StickyAreaData*)self->data;
    float now = SDL_GetTicks() / 1000.0f;
    float t = now - data->spawn_time;
    if (t > data->duration) {
        self->_inuse = 0;
        return;
    }
    // Always keep at max Z scale after rising
    float max_rise = 6.5f;
    float rise = t * STICKY_AREA_RISE_SPEED;
    if (rise > max_rise) rise = max_rise;
    data->rise_height = max_rise;
    self->scale.z = 1.2f + max_rise;
    self->position.z = max_rise;
    // Move across the map like a storm
    if (data->active) {
        float angle = ((float)rand() / RAND_MAX) * 2.0f * (float)GFC_PI;
        float speed = 0.7f + ((float)rand() / RAND_MAX) * 1.0f; // 0.7-1.7 units/sec (slower than ice)
        data->active = 0;
        data->vx = cosf(angle) * speed;
        data->vy = sinf(angle) * speed;
    }
    self->position.x += data->vx * (1.0f/60.0f);
    self->position.y += data->vy * (1.0f/60.0f);
    // Bounce off map edges instead of sticking to corners
    if (self->position.x < g_map_min_x) {
        self->position.x = g_map_min_x;
        data->vx = -data->vx;
    }
    if (self->position.x > g_map_max_x) {
        self->position.x = g_map_max_x;
        data->vx = -data->vx;
    }
    if (self->position.y < g_map_min_y) {
        self->position.y = g_map_min_y;
        data->vy = -data->vy;
    }
    if (self->position.y > g_map_max_y) {
        self->position.y = g_map_max_y;
        data->vy = -data->vy;
    }
    slog("[STICKY_AREA] Storm: pos=(%.2f, %.2f, %.2f) vel=(%.2f, %.2f)", self->position.x, self->position.y, self->position.z, data->vx, data->vy);
    slog_sync();
    self->color = gfc_color(1.0f, 0.5f, 0.1f, STICKY_AREA_ALPHA); // semi-transparent orange
}

void sticky_area_spawn_random() {
    Entity* ent = entity_new();
    if (!ent) return;
    gfc_line_cpy(ent->name, "sticky_area");
    float size = STICKY_AREA_MIN_SIZE + ((float)rand() / RAND_MAX) * (STICKY_AREA_MAX_SIZE - STICKY_AREA_MIN_SIZE);
    size *= 2.0f; // double size for intensity
    float x = g_map_min_x + ((float)rand() / RAND_MAX) * (g_map_max_x - g_map_min_x - size);
    float y = g_map_min_y + ((float)rand() / RAND_MAX) * (g_map_max_y - g_map_min_y - size);
    ent->position = gfc_vector3d(x + size/2, y + size/2, 0);
    slog("[STICKY_AREA] Spawned at (%.2f, %.2f, %.2f) size=%.2f (SPHERE)", ent->position.x, ent->position.y, ent->position.z, size);
    slog_sync();
    Mesh* stickyMesh = gf3d_mesh_load("models/primitives/sphere.obj");
    ent->mesh = stickyMesh;
    ent->texture = NULL;
    ent->scale = gfc_vector3d(size, size, size * 0.5f); // Half-sphere dome, see-through outline
    ent->rotation = gfc_vector3d(0,0,0);
    ent->color = gfc_color(0.7f, 0.5f, 0.1f, 0.15f); // Very transparent orange outline
    ent->drawShadow = 0;
    ent->think = sticky_area_think;
    ent->doGenericUpdate = 1;
    ent->velocity = gfc_vector3d(0,0,0);
    ent->acceleration = gfc_vector3d(0,0,0);
    ent->update = NULL;
    ent->static_bounds = 1;
    StickyAreaData* data = calloc(1, sizeof(StickyAreaData));
    data->spawn_time = SDL_GetTicks() / 1000.0f;
    data->duration = STICKY_AREA_DURATION;
    data->rise_height = 0;
    data->active = 1;
    data->vx = 0.0f;
    data->vy = 0.0f;
    ent->data = data;
}
