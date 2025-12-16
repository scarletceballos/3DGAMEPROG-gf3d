#include "gf3d_gltf_parse.h"
#include "gf3d_vgraphics.h"
#include "entity.h"
#include "simple_logger.h"
#include <string.h>
#include <math.h>

// Helper: update bone matrices for idle animation from player.gltf
#include "gf3d_gltf_parse.h"
#include "simple_json.h"

static GLTF* s_player_gltf = NULL;
static int s_bone_count = 0;
static int s_loaded = 0;

// Loads player.gltf and caches skin/animation info
static void load_player_gltf() {
    if (s_loaded) return;
    s_player_gltf = gf3d_gltf_load("models/player/player.gltf");
    if (!s_player_gltf) {
        slog("Failed to load player.gltf for animation");
        return;
    }
    // Get bone count from skin.joints
    // Workaround: If sj_object_get_value is not resolving, try casting or using sj_object_get_value_as_string
    SJson* skins = NULL;
    skins = sj_object_get_value(s_player_gltf->json, "skins");
    if (!skins) {
        // Try alternate: get as string then parse
        const char* skins_str = sj_object_get_value_as_string(s_player_gltf->json, "skins");
        if (skins_str) {
            skins = sj_load(skins_str);
        }
    }
    if (skins) {
        SJson* skin = sj_array_get_nth(skins, 0);
        SJson* joints = NULL;
        joints = sj_object_get_value(skin, "joints");
        if (!joints) {
            const char* joints_str = sj_object_get_value_as_string(skin, "joints");
            if (joints_str) {
                joints = sj_load(joints_str);
            }
        }
        s_bone_count = sj_array_get_count(joints);
    }
    s_loaded = 1;
    slog("Loaded player.gltf: bone_count=%d", s_bone_count);
}

void gf3d_animation_update_player_idle(Entity* player, ModelViewProjection* mvp, float time_sec) {
    if (!player || !mvp) return;
    load_player_gltf();
    if (!s_player_gltf || s_bone_count <= 0) {
        for (int i = 0; i < MAX_BONES; ++i) gfc_matrix4_identity(mvp->bones[i]);
        return;
    }

    // Parse animations from glTF
    SJson* animations = sj_object_get_value(s_player_gltf->json, "animations");
    if (!animations) {
        // fallback: identity bones
        for (int i = 0; i < s_bone_count; ++i) gfc_matrix4_identity(mvp->bones[i]);
        return;
    }
    SJson* idle_anim = sj_array_get_nth(animations, 0); // Assume first animation is idle
    SJson* channels = sj_object_get_value(idle_anim, "channels");
    SJson* samplers = sj_object_get_value(idle_anim, "samplers");
    if (!channels || !samplers) {
        for (int i = 0; i < s_bone_count; ++i) gfc_matrix4_identity(mvp->bones[i]);
        return;
    }

    // For each bone, set transform from animation
    for (int bone_i = 0; bone_i < s_bone_count; ++bone_i) {
        // Find channel for this bone
        int found = 0;
        for (int ch_i = 0; ch_i < sj_array_get_count(channels); ++ch_i) {
            SJson* channel = sj_array_get_nth(channels, ch_i);
            SJson* target = sj_object_get_value(channel, "target");
            if (!target) continue;
            SJson* node = sj_object_get_value(target, "node");
            if (!node) continue;
            int node_index = 0;
            sj_get_integer_value(node, &node_index);
            if (node_index != bone_i) continue;
            // Get sampler index
            SJson* sampler_idx_json = sj_object_get_value(channel, "sampler");
            int sampler_idx = 0;
            sj_get_integer_value(sampler_idx_json, &sampler_idx);
            SJson* sampler = sj_array_get_nth(samplers, sampler_idx);
            if (!sampler) continue;
            SJson* input = sj_object_get_value(sampler, "input"); // keyframe times
            SJson* output = sj_object_get_value(sampler, "output"); // transforms
            if (!input || !output) continue;
            // Find keyframes
            int key_count = sj_array_get_count(input);
            float prev_time = 0, next_time = 0;
            int prev_idx = 0, next_idx = 0;
            for (int k = 0; k < key_count; ++k) {
                float kf_time = 0.0f;
                sj_get_float_value(sj_array_get_nth(input, k), &kf_time);
                if (kf_time <= time_sec) {
                    prev_time = kf_time;
                    prev_idx = k;
                }
                if (kf_time > time_sec) {
                    next_time = kf_time;
                    next_idx = k;
                    break;
                }
            }
            // Interpolate transform
            SJson* prev_out = sj_array_get_nth(output, prev_idx);
            SJson* next_out = sj_array_get_nth(output, next_idx);
            // For simplicity, assume output is TRS (translation, rotation, scale)
            // You may need to adapt this for your glTF structure
            GFC_Vector3D prev_pos = {0}, next_pos = {0};
            GFC_Vector3D prev_rot = {0}, next_rot = {0};
            GFC_Vector3D prev_scale = {1,1,1}, next_scale = {1,1,1};
            // Parse prev_out and next_out (assume arrays)
            if (prev_out && next_out) {
                sj_get_float_value(sj_array_get_nth(prev_out, 0), &prev_pos.x);
                sj_get_float_value(sj_array_get_nth(prev_out, 1), &prev_pos.y);
                sj_get_float_value(sj_array_get_nth(prev_out, 2), &prev_pos.z);
                sj_get_float_value(sj_array_get_nth(next_out, 0), &next_pos.x);
                sj_get_float_value(sj_array_get_nth(next_out, 1), &next_pos.y);
                sj_get_float_value(sj_array_get_nth(next_out, 2), &next_pos.z);
                // TODO: Parse rotation and scale if present
            }
            float t = (next_time - prev_time) > 0 ? (time_sec - prev_time) / (next_time - prev_time) : 0;
            GFC_Vector3D interp_pos = {
                prev_pos.x + (next_pos.x - prev_pos.x) * t,
                prev_pos.y + (next_pos.y - prev_pos.y) * t,
                prev_pos.z + (next_pos.z - prev_pos.z) * t
            };
            // Compose matrix
            gfc_matrix4_identity(mvp->bones[bone_i]);
            mvp->bones[bone_i][3][0] = interp_pos.x;
            mvp->bones[bone_i][3][1] = interp_pos.y;
            mvp->bones[bone_i][3][2] = interp_pos.z;
            found = 1;
            break;
        }
        if (!found) {
            gfc_matrix4_identity(mvp->bones[bone_i]);
        }
    }
}
