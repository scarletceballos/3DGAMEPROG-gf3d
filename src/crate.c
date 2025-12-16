#include "crate.h"
#include "simple_logger.h"
#include "physics.h"
#include "powerup.h"
#include "gfc_audio.h"
#include <stdlib.h>
#include <SDL.h>

// Crate entity data
typedef struct {
    int state; // 0 = alive, 1 = broken, 2 = removed
} CrateData;

// External: track crate destruction for respawn scheduling in game.c
extern Uint32 g_next_crate_spawn_time;

static void crate_free(Entity* self) {
    if (!self) return;
    physics_unregister_entity(self);
    if (self->data) free(self->data);
}

// Pass world pointer to crate_think for correct floor queries
extern World* g_world_ptr;
static void crate_think(Entity* self) {
    if (!self || !self->data) return;
    CrateData* data = (CrateData*)self->data;
    slog("[CRATE THINK] Called for crate at (%.2f, %.2f, %.2f), state=%d, _inuse=%d", self->position.x, self->position.y, self->position.z, data->state, self->_inuse);
    // Always update bounds for debug and easier collision
    if (self->mesh) {
        self->bounds = self->mesh->bounds; // Reset to original mesh bounds
        float expand = 1.5f; // Increased from 1.2 for easier collision
        gfc_box_scale_local(&self->bounds, self->scale.x * expand, self->scale.y * expand, self->scale.z * expand);
        gfc_box_translate_local(&self->bounds, self->position.x, self->position.y, self->position.z);
    }
    if (data->state == 2) return;
    // Unconditional crate removal and powerup spawn when state==1 (broken)
    static GFC_Sound* crate_destroy_sound;
    if (crate_destroy_sound == NULL) crate_destroy_sound = NULL;
    if (!crate_destroy_sound) {
        crate_destroy_sound = gfc_sound_load("sounds/crate-break.ogg", 1.0f, -1);
        if (!crate_destroy_sound) {
            slog("Failed to load crate destroy sound effect");
        }
    }
    if (data->state == 1) {
        // Schedule next crate spawn with cooldown
        g_next_crate_spawn_time = SDL_GetTicks() + 3200;  // 3.2 seconds from now
        
        if (crate_destroy_sound && crate_destroy_sound->sound) {
            slog("[CRATE] Playing crate destroy sound");
            Mix_VolumeChunk(crate_destroy_sound->sound, MIX_MAX_VOLUME);
            Mix_PlayChannel(-1, crate_destroy_sound->sound, 0);
        } else {
            slog("[CRATE] Crate destroy sound not available (sound=%p)", crate_destroy_sound ? crate_destroy_sound->sound : NULL);
        }
        if (rand() % 2 == 0) {
            // Spawn orb (powerup)
            Texture* powerupTexture = gf3d_texture_load("images/default.png");
            PowerupType type = (PowerupType)(1 + rand() % (POWERUP_MAX - 1));
            Mesh* mesh = gf3d_mesh_load("models/primitives/cube.obj");
            Entity* powerup = entity_new();
            if (powerup && mesh) {
                gfc_line_cpy(powerup->name, "powerup");
                powerup->mesh = mesh;
                powerup->texture = powerupTexture;
                powerup->scale = gfc_vector3d(0.8f, 0.8f, 0.8f);
                // Place powerup at crate's (x, y), clamp Z to floor using entity_get_floor_position
                GFC_Vector3D powerup_pos = self->position;
                GFC_Vector3D floorContact = {0};
                float powerup_z = powerup_pos.z;
                Entity tempPowerupEntity = {0};
                tempPowerupEntity.position = gfc_vector3d(powerup_pos.x, powerup_pos.y, 0);
                tempPowerupEntity.scale = gfc_vector3d(0.8f, 0.8f, 0.8f);
                if (entity_get_floor_position(&tempPowerupEntity, g_world_ptr, &floorContact)) {
                    powerup_z = floorContact.z + (mesh->bounds.d * 0.8f * 0.5f) + 0.06f;
                }
                // Raise powerup Z by 0.5 units above crate for easier pickup
                powerup->position = gfc_vector3d(powerup_pos.x, powerup_pos.y, powerup_z + 0.5f);
                powerup->rotation = gfc_vector3d(0, 0, 0);
                PowerupData* pdata = calloc(1, sizeof(PowerupData));
                if (pdata) {
                    pdata->type = type;
                    pdata->spawn_time = SDL_GetTicks() / 1000.0f;
                    pdata->active = 1;
                    powerup->data = pdata;
                }
                switch (type) {
                    case POWERUP_SLAP:    powerup->color = gfc_color(1.0f, 0.5f, 0.0f, 1.0f); break;
                    case POWERUP_CHAIN:   powerup->color = gfc_color(1.0f, 0.0f, 0.0f, 1.0f); break;
                    case POWERUP_THUNDER: powerup->color = gfc_color(0.2f, 0.4f, 1.0f, 1.0f); break;
                    case POWERUP_GOLDEN:  powerup->color = gfc_color(1.0f, 0.7f, 0.2f, 1.0f); break;
                    case POWERUP_SLOW:    powerup->color = gfc_color(0.5f, 0.5f, 0.5f, 1.0f); break;
                    case POWERUP_SPEED:   powerup->color = gfc_color(0.0f, 1.0f, 0.3f, 1.0f); break;
                    default:              powerup->color = gfc_color(1, 1, 1, 1); break;
                }
                powerup->bounds = mesh->bounds;
                gfc_box_scale_local(&powerup->bounds, powerup->scale.x, powerup->scale.y, powerup->scale.z);
                gfc_box_translate_local(&powerup->bounds, powerup->position.x, powerup->position.y, powerup->position.z);
                powerup->drawShadow = 0;
                powerup->doGenericUpdate = 1;
                powerup->think = powerup_think;
                powerup->static_bounds = 0;
                slog("[CRATE] Powerup spawned at (%.2f, %.2f, %.2f)", powerup->position.x, powerup->position.y, powerup->position.z);
                slog("[CRATE] Powerup entity created for destroyed crate at (%.2f, %.2f, %.2f)", self->position.x, self->position.y, self->position.z);
            }
            slog("[CRATE] Broken! Spawned powerup type %d", type);
        } else {
            // Heavy knockback to player
            Entity* ents = entity_system_get_all_entities();
            Uint32 ent_max = entity_system_get_count();
            for (Uint32 i = 0; i < ent_max; ++i) {
                if (!ents[i]._inuse) continue;
                if (strncmp(ents[i].name, "monster", 7) == 0) {
                    float dx = ents[i].position.x - self->position.x;
                    float dy = ents[i].position.y - self->position.y;
                    float len = sqrtf(dx*dx + dy*dy);
                    if (len < 0.01f) len = 0.01f;
                    dx /= len; dy /= len;
                    float knockback = 8.0f; // heavy knockback
                    ents[i].velocity.x += dx * knockback;
                    ents[i].velocity.y += dy * knockback;
                    slog("[CRATE] Heavy knockback applied to player at (%.2f, %.2f)", ents[i].position.x, ents[i].position.y);
                }
            }
        }
        slog("[CRATE] Crate entity at (%.2f, %.2f, %.2f) removed from world", self->position.x, self->position.y, self->position.z);
        slog("[CRATE DESTROYED] Crate at (%.2f, %.2f, %.2f) is now destroyed and removed (_inuse=0)", self->position.x, self->position.y, self->position.z);
        data->state = 2;
        self->_inuse = 0;
        return;
    }
}

Entity* crate_spawn(GFC_Vector3D position, GFC_Vector3D scale, GFC_Color color) {
    Mesh* mesh = gf3d_mesh_load("models/primitives/cube.obj");
    Texture* texture = gf3d_texture_load("images/default.png");
    if (!mesh) return NULL;
    Entity* ent = entity_new();
    if (!ent) return NULL;
    gfc_line_cpy(ent->name, "crate");
    ent->mesh = mesh;
    ent->texture = texture;
    ent->scale = scale;
    ent->rotation = gfc_vector3d(0,0,0);
    // Use a classic brown for wood crate
    ent->color = gfc_color(0.59f, 0.29f, 0.0f, 1.0f);
    ent->drawShadow = 0;
    ent->think = crate_think;
    ent->update = NULL;
    ent->free = crate_free;
    ent->doGenericUpdate = 1;
    ent->static_bounds = 0;
    // Compute Z like powerup: padZ = map_floor_z + (mesh->bounds.d * scale * 0.5f) + 0.06f
    extern float g_map_floor_z;
    float padZ = g_map_floor_z + (mesh->bounds.d * scale.z * 0.5f) + 0.06f;
    ent->position = gfc_vector3d(position.x, position.y, padZ);
    // Set bounds to match the full mesh, scaled and centered at the crate's position
    ent->bounds = mesh->bounds;
    // Expand bounds by 20% for easier hit detection
    float expand = 1.2f;
    gfc_box_scale_local(&ent->bounds, scale.x * expand, scale.y * expand, scale.z * expand);
    gfc_box_translate_local(&ent->bounds, ent->position.x, ent->position.y, ent->position.z);
    CrateData* data = calloc(1, sizeof(CrateData));
    ent->data = data;
    slog("[CRATE] Spawned crate entity with think function and update enabled");
    // Register in physics
    physics_register_entity(ent, mesh, scale, 1);
    return ent;
}
