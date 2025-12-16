#include <SDL.h>

// Expose an SDL_Renderer for gf2d_draw.* calls.
// If your app already has an SDL_Renderer, replace this with that instance.
static SDL_Renderer* s_renderer = NULL;

void gf2d_graphics_set_renderer(SDL_Renderer* r)
{
    s_renderer = r;
}

SDL_Renderer* gf2d_graphics_get_renderer(void)
{
    return s_renderer;
}
