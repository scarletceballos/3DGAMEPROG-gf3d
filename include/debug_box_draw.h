#ifndef DEBUG_BOX_DRAW_H
#define DEBUG_BOX_DRAW_H
#include "gfc_types.h"
#include "gfc_color.h"
#include "gfc_primitives.h"
#include "gfc_vector.h"
#include "gf3d_mesh.h"
#include "gf3d_pipeline.h"
#include "gf3d_camera.h"

// Draws a wireframe box at the given position, size, and color
void debug_draw_box(GFC_Box* box, GFC_Color color);

#endif // DEBUG_BOX_DRAW_H
