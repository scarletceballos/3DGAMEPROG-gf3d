#include "gf2d_draw.h"
#include "gfc_vector.h"
#include "gfc_color.h"
#include <SDL.h>

static SDL_Color to_sdl_color(GFC_Color c)
{
    SDL_Color sc;
    sc.r = (Uint8)(c.r * 255.0f);
    sc.g = (Uint8)(c.g * 255.0f);
    sc.b = (Uint8)(c.b * 255.0f);
    sc.a = (Uint8)(c.a * 255.0f);
    return sc;
}

void gf2d_draw_line(GFC_Vector2D p1,GFC_Vector2D p2, GFC_Color color)
{
    SDL_Renderer* r = gf2d_graphics_get_renderer();
    if (!r) return;
    SDL_Color sc = to_sdl_color(color);
    SDL_SetRenderDrawColor(r, sc.r, sc.g, sc.b, sc.a);
    SDL_RenderDrawLine(r, (int)p1.x, (int)p1.y, (int)p2.x, (int)p2.y);
    SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
}

void gf2d_draw_rect_filled(GFC_Rect rect, GFC_Color color)
{
    SDL_Renderer* r = gf2d_graphics_get_renderer();
    if (!r) return;
    SDL_Color sc = to_sdl_color(color);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, sc.r, sc.g, sc.b, sc.a);
    SDL_Rect sdl_rect = {(int)rect.x, (int)rect.y, (int)rect.w, (int)rect.h};
    SDL_RenderFillRect(r, &sdl_rect);
    SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
}

