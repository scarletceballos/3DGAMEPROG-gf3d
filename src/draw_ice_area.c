// Draw a semi-transparent blue rectangle for each ice area entity
#include "../include/entity.h"
#include "simple_logger.h"
#include <SDL.h>
#include <math.h>
#include "gf2d_sprite.h"
#include "gf3d_particle.h"
#include "draw_ice_area.h"
#include "ice_area.h"
static Sprite* flare_sprite = NULL;

void draw_ice_areas() {
    Entity* ents = entity_system_get_all_entities();
    Uint32 ent_max = entity_system_get_count();
    if (!flare_sprite) {
        flare_sprite = gf2d_sprite_load_image("images/flare.png");
        if (!flare_sprite) {
            slog("[ICE_AREA] ERROR: flare.png sprite failed to load!");
            return;
        }
    }
    for (Uint32 i = 0; i < ent_max; ++i) {
        if (!ents[i]._inuse) continue;
        if (strncmp(ents[i].name, "ice_area", 8) != 0) continue;
        IceAreaData* data = (IceAreaData*)ents[i].data;
        GFC_Vector3D center = ents[i].position;
        float area_radius = ents[i].scale.x * 0.5f;
        int num_particles = 14;
        for (int p = 0; p < num_particles; ++p) {
            float t = (float)p / num_particles;
            float ang = t * 2.0f * 3.14159f;
            GFC_Vector3D particle_pos = center;
            particle_pos.x += area_radius * cosf(ang);
            particle_pos.y += area_radius * sinf(ang);
            particle_pos.z += ents[i].position.z + 0.2f * t;
            GFC_Color particle_color = gfc_color(0.3f, 0.7f, 1.0f, ents[i].color.a * (0.7f + 0.3f * t));
            float size = 2.0f + 2.0f * t;
            Particle part = gf3d_particle(particle_pos, particle_color, size);
            gf3d_particle_draw_sprite(part, flare_sprite, 0);
        }
        // Falling snow using flare texture, tied to area lifetime
        float rise = (data ? data->rise_height : 0.0f);
        float time = SDL_GetTicks() * 0.001f;
        int snow_count = 26;
        for (int s = 0; s < snow_count; ++s) {
            float seed = (float)(s * 23 + (int)center.x * 7 + (int)center.y * 13);
            float ux = sinf(seed * 12.9898f) * 43758.5453f;
            float uy = sinf(seed * 78.233f) * 12345.6789f;
            ux = ux - floorf(ux);
            uy = uy - floorf(uy);
            ux = ux * 2.0f - 1.0f;
            uy = uy * 2.0f - 1.0f;
            float sway = sinf(time * 0.8f + s * 0.35f) * 0.5f;
            GFC_Vector3D snow_pos = center;
            snow_pos.x += ux * area_radius * 0.9f + sway;
            snow_pos.y += uy * area_radius * 0.9f + sway * 0.4f;
            float fall_phase = fmodf(time * 0.45f + s * 0.12f, 1.0f);
            snow_pos.z += rise + 3.0f + (1.0f - fall_phase) * 4.0f - fall_phase * 5.0f;
            GFC_Color snow_col = gfc_color(0.82f, 0.92f, 1.0f, ents[i].color.a * 0.55f);
            float snow_size = 1.1f + 0.7f * (1.0f - fall_phase);
            gf3d_particle_draw_sprite(gf3d_particle(snow_pos, snow_col, snow_size), flare_sprite, 0);
        }
    }
}
