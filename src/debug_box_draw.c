#include "debug_box_draw.h"
#include "gf3d_draw.h"

// Draws a solid cube at the given box position, size, and color
void debug_draw_box(GFC_Box* box, GFC_Color color) {
    if (!box) return;
    // Center the cube on the box center
    GFC_Vector3D position = {
        box->x + box->w/2.0f,
        box->y + box->h/2.0f,
        box->z + box->d/2.0f
    };
    GFC_Vector3D rotation = { 0, 0, 0 };
    GFC_Vector3D scale = { 1, 1, 1 };
    gf3d_draw_cube_solid(*box, position, rotation, scale, color);
}
