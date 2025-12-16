#include "../include/entity.h"
#include "guy_wander.h"
#include <stdlib.h>
#include <math.h>
#include <SDL.h>

// Simple wandering AI for people entities
void guy_wander_think(Entity* self) {
    if (!self) return;
    GuyWanderData* wander = (GuyWanderData*)self->data;
    if (!wander) return;
    Uint32 now = SDL_GetTicks();
    if (now - wander->wander_last_update > 1000) {
        float angle = ((float)rand() / RAND_MAX) * 2.0f * (float)GFC_PI;
        float speed = 0.7f + ((float)rand() / RAND_MAX) * 1.2f;
        self->velocity.x = cosf(angle) * speed;
        self->velocity.y = sinf(angle) * speed;
        wander->wander_last_update = now;
    }
}