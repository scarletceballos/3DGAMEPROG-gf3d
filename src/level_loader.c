#include "level_loader.h"
#include "simple_logger.h"
#include "simple_json.h"
#include "gf3d_mesh.h"
#include "gf3d_texture.h"
#include "jump_pad.h"
#include "crate.h"
#include "powerup.h"
#include "guy_wander.h"
#include <stdlib.h>
#include <string.h>
#include <SDL.h>

static MapType parse_map_type(const char* str) {
    if (!str) return MAP_GRASSLAND;
    if (strcmp(str, "MAP_GRASSLAND") == 0) return MAP_GRASSLAND;
    if (strcmp(str, "MAP_SNOWGLOBE") == 0) return MAP_SNOWGLOBE;
    if (strcmp(str, "MAP_SKYLAND") == 0) return MAP_SKYLAND;
    return MAP_GRASSLAND;
}

static const char* map_type_to_string(MapType type) {
    switch(type) {
        case MAP_GRASSLAND: return "MAP_GRASSLAND";
        case MAP_SNOWGLOBE: return "MAP_SNOWGLOBE";
        case MAP_SKYLAND: return "MAP_SKYLAND";
        default: return "MAP_GRASSLAND";
    }
}

LevelData* level_loader_load(const char* filename) {
    if (!filename) {
        slog("level_loader_load: filename is NULL");
        return NULL;
    }
    
    slog("Loading level from: %s", filename);
    SJson* json = sj_load(filename);
    if (!json) {
        slog("Failed to load level file: %s", filename);
        return NULL;
    }
    
    SJson* levelObj = sj_object_get_value(json, "level");
    if (!levelObj) {
        slog("Level file missing 'level' object");
        sj_free(json);
        return NULL;
    }
    
    LevelData* level = (LevelData*)calloc(1, sizeof(LevelData));
    if (!level) {
        slog("Failed to allocate level data");
        sj_free(json);
        return NULL;
    }
    
    // Parse level metadata
    const char* name = sj_get_string_value(sj_object_get_value(levelObj, "name"));
    if (name) strncpy(level->name, name, 63);
    
    
    const char* baseMap = sj_get_string_value(sj_object_get_value(levelObj, "baseMap"));
    level->baseMap = parse_map_type(baseMap);
    
    // Parse entities array
    SJson* entitiesArray = sj_object_get_value(levelObj, "entities");
    if (entitiesArray && entitiesArray->sjtype == SJVT_Array) {
        level->entityCount = sj_array_get_count(entitiesArray);
        level->entities = (LevelEntityDef*)calloc(level->entityCount, sizeof(LevelEntityDef));
        
        for (Uint32 i = 0; i < level->entityCount; i++) {
            SJson* entObj = sj_array_get_nth(entitiesArray, i);
            if (!entObj) continue;
            
            const char* type = sj_get_string_value(sj_object_get_value(entObj, "type"));
            if (type) strncpy(level->entities[i].type, type, 31);
            
            const char* model = sj_get_string_value(sj_object_get_value(entObj, "model"));
            if (model) strncpy(level->entities[i].model, model, 255);
            
            SJson* posArray = sj_object_get_value(entObj, "position");
            if (posArray && sj_array_get_count(posArray) >= 3) {
                sj_get_float_value(sj_array_get_nth(posArray, 0), &level->entities[i].position.x);
                sj_get_float_value(sj_array_get_nth(posArray, 1), &level->entities[i].position.y);
                sj_get_float_value(sj_array_get_nth(posArray, 2), &level->entities[i].position.z);
            }
            
            SJson* rotArray = sj_object_get_value(entObj, "rotation");
            if (rotArray && sj_array_get_count(rotArray) >= 3) {
                sj_get_float_value(sj_array_get_nth(rotArray, 0), &level->entities[i].rotation.x);
                sj_get_float_value(sj_array_get_nth(rotArray, 1), &level->entities[i].rotation.y);
                sj_get_float_value(sj_array_get_nth(rotArray, 2), &level->entities[i].rotation.z);
            }
            
            SJson* scaleArray = sj_object_get_value(entObj, "scale");
            if (scaleArray && sj_array_get_count(scaleArray) >= 3) {
                sj_get_float_value(sj_array_get_nth(scaleArray, 0), &level->entities[i].scale.x);
                sj_get_float_value(sj_array_get_nth(scaleArray, 1), &level->entities[i].scale.y);
                sj_get_float_value(sj_array_get_nth(scaleArray, 2), &level->entities[i].scale.z);
            }
            
            SJson* colorArray = sj_object_get_value(entObj, "color");
            if (colorArray && sj_array_get_count(colorArray) >= 4) {
                sj_get_float_value(sj_array_get_nth(colorArray, 0), &level->entities[i].color.r);
                sj_get_float_value(sj_array_get_nth(colorArray, 1), &level->entities[i].color.g);
                sj_get_float_value(sj_array_get_nth(colorArray, 2), &level->entities[i].color.b);
                sj_get_float_value(sj_array_get_nth(colorArray, 3), &level->entities[i].color.a);
            }
            
            // Load powerup type if present
            sj_get_integer_value(sj_object_get_value(entObj, "powerupType"), &level->entities[i].powerupType);
        }
    }
    
        slog("Level loaded: %s (%d entities)", level->name, level->entityCount);
    sj_free(json);
    return level;
}

void level_loader_free(LevelData* level) {
    if (!level) return;
    if (level->entities) free(level->entities);
    free(level);
}

void level_loader_spawn_entities(LevelData* level, float map_floor_z, Texture* defaultTexture) {
    if (!level || !level->entities) return;
    
    extern int g_total_houses_spawned;
    extern int g_total_people_spawned;
    
    
    for (Uint32 i = 0; i < level->entityCount; i++) {
        LevelEntityDef* def = &level->entities[i];

        // Ensure entities start above the detected map floor to avoid spawning inside geometry
        float min_spawn_z = map_floor_z + 0.5f;
        if (def->position.z < min_spawn_z) {
            def->position.z = min_spawn_z;
        }
        
        Mesh* mesh = gf3d_mesh_load(def->model);
        if (!mesh) {
            slog("Failed to load mesh: %s", def->model);
            continue;
        }
        
        Entity* ent = entity_new();
        if (!ent) {
            slog("Failed to allocate entity");
            gf3d_mesh_free(mesh);
            continue;
        }
        
        // Set up entity based on type
        snprintf(ent->name, sizeof(ent->name), "%s%d", def->type, i);
        ent->mesh = mesh;
        ent->texture = defaultTexture;
        ent->position = def->position;
        ent->rotation = def->rotation;
        ent->scale = def->scale;
        ent->color = def->color;
        ent->bounds = mesh->bounds;
        
        // Type-specific setup
        if (strcmp(def->type, "house") == 0) {
            ent->health = 3;
            ent->custom_float1 = def->position.z;
            gfc_box_scale_local(&ent->bounds, ent->scale.x * 1.3f, ent->scale.y * 1.3f, ent->scale.z * 1.3f);
            gfc_box_translate_local(&ent->bounds, ent->position.x, ent->position.y, ent->position.z);
            g_total_houses_spawned++;
        } 
        else if (strcmp(def->type, "guy") == 0) {
            ent->health = 1;
            ent->custom_float1 = def->position.z;
            
            float boxScale = 1.5f;
            gfc_box_scale_local(&ent->bounds, ent->scale.x * boxScale, ent->scale.y * boxScale, ent->scale.z * (boxScale + 0.3f));
            float boxVerticalOffset = ent->scale.z * 0.5f;
            gfc_box_translate_local(&ent->bounds, ent->position.x, ent->position.y, ent->position.z + boxVerticalOffset);
            
            // Add wandering AI
            GuyWanderData* wander = calloc(1, sizeof(GuyWanderData));
            wander->wander_last_update = SDL_GetTicks();
            ent->data = wander;
            ent->think = guy_wander_think;
            ent->doGenericUpdate = 1;
            g_total_people_spawned++;
        }
        else if (strcmp(def->type, "jump_pad") == 0) {
            // Jump pad setup
            ent->health = 1;
            ent->color = gfc_color(1.0f, 0.0f, 1.0f, 1.0f); // Magenta
            ent->drawShadow = 0;
            ent->doGenericUpdate = 1;
            ent->think = jump_pad_think;
            
            // Scale bounds with the pad
            float padScale = ent->scale.x;
            gfc_box_scale_local(&ent->bounds, padScale * 1.2f, padScale * 1.2f, padScale * 1.2f);
            gfc_box_translate_local(&ent->bounds, ent->position.x, ent->position.y, ent->position.z);
            
            // Store spawn time for auto-destruction after 25 seconds
            ent->data = malloc(sizeof(float));
            if (ent->data) {
                *(float*)ent->data = SDL_GetTicks() / 1000.0f;
            }
            slog("[JUMP PAD] Placed jump pad at (%.2f, %.2f, %.2f)", ent->position.x, ent->position.y, ent->position.z);
        }
        else if (strcmp(def->type, "crate") == 0) {
            // Use crate_spawn function for proper setup
            entity_free(ent); // Free the entity we created
            gf3d_mesh_free(mesh); // Free the mesh we loaded
            
            // Fix Z position to prevent sinking
            GFC_Vector3D cratePos = def->position;
            cratePos.z = map_floor_z + 0.6f; // Spawn slightly above floor
            
            ent = crate_spawn(cratePos, def->scale, def->color);
            if (ent) {
                slog("[CRATE] Placed crate at (%.2f, %.2f, %.2f)", ent->position.x, ent->position.y, ent->position.z);
            }
            continue; // Skip the common logging at the end
        }
        else if (strcmp(def->type, "powerup") == 0) {
            // Powerup setup with random type
            ent->drawShadow = 0;
            ent->doGenericUpdate = 1;
            ent->think = powerup_think;
            ent->static_bounds = 1;
            
            // Fix Z position
            float powerupZ = map_floor_z + (mesh->bounds.d * ent->scale.z * 0.5f) + 0.5f;
            ent->position.z = powerupZ;
            
            // Create powerup data with type from definition (or randomize if not set)
            PowerupData* pdata = calloc(1, sizeof(PowerupData));
            if (pdata) {
                pdata->type = (def->powerupType > 0) ? def->powerupType : (1 + (rand() % 6));
                pdata->spawn_time = SDL_GetTicks() / 1000.0f;
                pdata->active = 1;
                ent->data = pdata;
                
                // Set color based on type
                switch(pdata->type) {
                    case POWERUP_SLAP:      ent->color = gfc_color(1.0f, 0.5f, 0.0f, 1.0f); break; // Orange
                    case POWERUP_CHAIN:     ent->color = gfc_color(1.0f, 0.0f, 0.0f, 1.0f); break; // Red
                    case POWERUP_THUNDER:   ent->color = gfc_color(0.0f, 0.5f, 1.0f, 1.0f); break; // Blue
                    case POWERUP_GOLDEN:    ent->color = gfc_color(1.0f, 1.0f, 0.0f, 1.0f); break; // Yellow
                    case POWERUP_SLOW:      ent->color = gfc_color(0.5f, 0.5f, 0.5f, 1.0f); break; // Grey
                    case POWERUP_SPEED:     ent->color = gfc_color(0.0f, 1.0f, 0.0f, 1.0f); break; // Green
                    default:                ent->color = gfc_color(1.0f, 1.0f, 1.0f, 1.0f); break;
                }
            }
            
            // Scale bounds with expand factor
            gfc_box_scale_local(&ent->bounds, ent->scale.x * 1.5f, ent->scale.y * 1.5f, ent->scale.z * 1.5f);
            gfc_box_translate_local(&ent->bounds, ent->position.x, ent->position.y, ent->position.z);
            
            slog("[POWERUP] Placed powerup type %d at (%.2f, %.2f, %.2f)", 
                 pdata ? pdata->type : 0, ent->position.x, ent->position.y, ent->position.z);
        }
        
        slog("Spawned %s at (%.2f, %.2f, %.2f)", def->type, def->position.x, def->position.y, def->position.z);
    }
}

int level_loader_save(const char* filename, LevelData* level) {
    if (!filename || !level) return 0;
    
    FILE* fp = fopen(filename, "w");
    if (!fp) {
        slog("Failed to open file for writing: %s", filename);
        return 0;
    }
    
    fprintf(fp, "{\n");
    fprintf(fp, "    \"level\": {\n");
    fprintf(fp, "        \"name\": \"%s\",\n", level->name);
    fprintf(fp, "        \"baseMap\": \"%s\",\n", map_type_to_string(level->baseMap));
    fprintf(fp, "        \"entities\": [\n");
    
    for (Uint32 i = 0; i < level->entityCount; i++) {
        LevelEntityDef* def = &level->entities[i];
        fprintf(fp, "            {\n");
        fprintf(fp, "                \"type\": \"%s\",\n", def->type);
        fprintf(fp, "                \"position\": [%.2f, %.2f, %.2f],\n", 
                def->position.x, def->position.y, def->position.z);
        fprintf(fp, "                \"rotation\": [%.2f, %.2f, %.2f],\n", 
                def->rotation.x, def->rotation.y, def->rotation.z);
        fprintf(fp, "                \"scale\": [%.2f, %.2f, %.2f],\n", 
                def->scale.x, def->scale.y, def->scale.z);
        fprintf(fp, "                \"color\": [%.2f, %.2f, %.2f, %.2f],\n", 
                def->color.r, def->color.g, def->color.b, def->color.a);
        fprintf(fp, "                \"model\": \"%s\"", def->model);
        
        // Add powerupType if it's a powerup
        if (def->powerupType > 0) {
            fprintf(fp, ",\n                \"powerupType\": %d\n", def->powerupType);
        } else {
            fprintf(fp, "\n");
        }
        
        fprintf(fp, "            }%s\n", (i < level->entityCount - 1) ? "," : "");
    }
    
    fprintf(fp, "        ]\n");
    fprintf(fp, "    }\n");
    fprintf(fp, "}\n");
    
    fclose(fp);
    slog("Level saved to: %s", filename);
    return 1;
}
