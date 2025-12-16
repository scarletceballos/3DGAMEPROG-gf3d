#include "energy_orb.h"
#include "simple_logger.h"
#include <stdlib.h>


// Forward declaration for update
void energy_orb_update(Entity* self);

Entity* energy_orb_spawn(GFC_Vector3D position, EnergyOrbSize size) {
    Entity* ent = entity_new();
    if (!ent) return NULL;
    gfc_line_cpy(ent->name, "energy_orb");
    ent->scale = gfc_vector3d(1, 1, 1);
    switch (size) {
        case ENERGY_ORB_SMALL:
            ent->scale = gfc_vector3d(0.5f, 0.5f, 0.5f);
            break;
        case ENERGY_ORB_MEDIUM:
            ent->scale = gfc_vector3d(1.0f, 1.0f, 1.0f);
            break;
        case ENERGY_ORB_LARGE:
            ent->scale = gfc_vector3d(1.5f, 1.5f, 1.5f);
            break;
    }
    extern float g_map_floor_z;
    position.z = g_map_floor_z + 2.0f;
    ent->position = position;
    ent->color = gfc_color(1, 1, 1, 1); // white
    ent->drawShadow = 0;
    EnergyOrbData* data = calloc(1, sizeof(EnergyOrbData));
    data->size = size;
    data->energy_amount = (int)size;
    ent->data = data;
    // Use a sphere mesh for the orb
    ent->mesh = gf3d_mesh_load("models/primitives/sphere.obj");
    ent->texture = NULL;
    ent->bounds = ent->mesh->bounds;
    gfc_box_scale_local(&ent->bounds, ent->scale.x, ent->scale.y, ent->scale.z);
    gfc_box_translate_local(&ent->bounds, ent->position.x, ent->position.y, ent->position.z);
    ent->doGenericUpdate = 1;
    ent->update = energy_orb_update;
    // Store base Z for animation
    ent->custom_float1 = position.z;
    slog("[ENERGY ORB] Spawned at (%.2f, %.2f, %.2f) size=%d energy=%d", position.x, position.y, position.z, size, data->energy_amount);
    return ent;
}

// Simple up/down gravity animation using sine wave
#include <SDL.h>
void energy_orb_update(Entity* self) {
    if (!self) return;
    float time = SDL_GetTicks() / 1000.0f;
    float amplitude = 0.5f; // up/down range
    float speed = 1.2f;     // oscillation speed
    float base_z = self->custom_float1;
    float new_z = base_z + amplitude * sinf(time * speed);
    float dz = new_z - self->position.z;
    self->position.z = new_z;
    // Update bounds to match new position
    gfc_box_translate_local(&self->bounds, 0, 0, dz);
}
