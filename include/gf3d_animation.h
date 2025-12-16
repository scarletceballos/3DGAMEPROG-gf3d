#ifndef __GF3D_ANIMATION_H__
#define __GF3D_ANIMATION_H__

#include "gf3d_vgraphics.h"
#include "entity.h"

// Update bone matrices for player idle animation
void gf3d_animation_update_player_idle(Entity* player, ModelViewProjection* mvp, float time_sec);

#endif
