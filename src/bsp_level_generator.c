#include "bsp_level_generator.h"
#include "simple_logger.h"
#include "house.h"
#include "people.h"
#include "jump_pad.h"
#include <stdlib.h>
#include <math.h>

/**
 * ALGORITHM OVERVIEW:
 * 
 * Binary Space Partitioning (BSP) recursively splits a rectangular space:
 * 1. Start with full map bounds
 * 2. Choose random split (horizontal or vertical)
 * 3. Split with slight variance for organic feel
 * 4. Recurse on left/right subtrees
 * 5. Stop when max depth reached or region too small
 * 6. Leaf nodes become "rooms" where entities spawn
 */

// Forward declarations
static BSPNode* bsp_partition(BSPRect bounds, int depth, int max_depth);
static void bsp_spawn_room(BSPNode* node, float floor_z, Texture* texture);

/**
 * Recursively partition space
 */
static BSPNode* bsp_partition(BSPRect bounds, int depth, int max_depth) {
    // Allocate new node
    BSPNode* node = (BSPNode*)malloc(sizeof(BSPNode));
    if (!node) {
        slog("[BSP ERROR] Failed to allocate BSP node");
        return NULL;
    }
    
    node->bounds = bounds;
    node->left = NULL;
    node->right = NULL;
    node->room_id = depth;
    
    // BASE CASE: reached max depth or too small to split
    if (depth >= max_depth || bounds.width < 20.0f || bounds.height < 20.0f) {
        node->is_leaf = 1;
        slog("[BSP] Created leaf room at depth %d: x=%.1f, y=%.1f, w=%.1f, h=%.1f", 
             depth, bounds.x, bounds.y, bounds.width, bounds.height);
        return node;
    }
    
    // RECURSIVE CASE: split space
    node->is_leaf = 0;
    
    // Randomly choose split direction (50/50)
    int split_horizontal = (rand() % 2) == 0;
    
    if (split_horizontal) {
        // Split vertically (split Y coordinate)
        // Place split at 40-60% of height with random variance
        float split_ratio = 0.4f + (rand() % 20) * 0.01f; // 0.4 to 0.6
        float split_y = bounds.y + bounds.height * split_ratio;
        
        // Create two child regions
        BSPRect left_bounds = {
            bounds.x,
            bounds.y,
            bounds.width,
            split_y - bounds.y
        };
        BSPRect right_bounds = {
            bounds.x,
            split_y,
            bounds.width,
            bounds.y + bounds.height - split_y
        };
        
        // Recurse
        node->left = bsp_partition(left_bounds, depth + 1, max_depth);
        node->right = bsp_partition(right_bounds, depth + 1, max_depth);
        
    } else {
        // Split horizontally (split X coordinate)
        float split_ratio = 0.4f + (rand() % 20) * 0.01f;
        float split_x = bounds.x + bounds.width * split_ratio;
        
        BSPRect left_bounds = {
            bounds.x,
            bounds.y,
            split_x - bounds.x,
            bounds.height
        };
        BSPRect right_bounds = {
            split_x,
            bounds.y,
            bounds.x + bounds.width - split_x,
            bounds.height
        };
        
        node->left = bsp_partition(left_bounds, depth + 1, max_depth);
        node->right = bsp_partition(right_bounds, depth + 1, max_depth);
    }
    
    return node;
}

/**
 * Generate level with BSP algorithm
 */
BSPNode* bsp_generate_level(float width, float height, int max_depth) {
    if (width <= 0 || height <= 0 || max_depth <= 0) {
        slog("[BSP ERROR] Invalid parameters: width=%.1f, height=%.1f, max_depth=%d", 
             width, height, max_depth);
        return NULL;
    }
    
    slog("[BSP] Starting level generation: width=%.1f, height=%.1f, max_depth=%d", 
         width, height, max_depth);
    
    BSPRect initial_bounds = {0.0f, 0.0f, width, height};
    BSPNode* root = bsp_partition(initial_bounds, 0, max_depth);
    
    if (root) {
        int room_count = bsp_count_leaves(root);
        slog("[BSP] Level generation complete: %d rooms created", room_count);
    }
    
    return root;
}

/**
 * Spawn entities in a single room (leaf node)
 */
static void bsp_spawn_room(BSPNode* node, float floor_z, Texture* texture) {
    if (!node || !node->is_leaf || !texture) return;
    
    BSPRect room = node->bounds;
    
    // Add safety margin so entities don't spawn on edges
    float margin = 2.0f;
    float min_x = room.x + margin;
    float max_x = room.x + room.width - margin;
    float min_y = room.y + margin;
    float max_y = room.y + room.height - margin;
    
    // Ensure valid bounds
    if (min_x >= max_x || min_y >= max_y) return;
    
    // HOUSE: Center of room
    float house_x = room.x + room.width / 2.0f;
    float house_y = room.y + room.height / 2.0f;
    slog("[BSP] Spawning house in room at (%.1f, %.1f)", house_x, house_y);
    house_spawn(house_x, house_y, floor_z, texture);
    
    // NPCs: 1-3 scattered in room
    int npc_count = 1 + (rand() % 3); // 1, 2, or 3 NPCs
    for (int i = 0; i < npc_count; i++) {
        float npc_x = min_x + (rand() % (int)(max_x - min_x));
        float npc_y = min_y + (rand() % (int)(max_y - min_y));
        slog("[BSP] Spawning NPC %d/%d at (%.1f, %.1f)", i+1, npc_count, npc_x, npc_y);
        people_spawn(npc_x, npc_y, floor_z, texture);
    }
    
    // OCCASIONAL JUMP PAD: 25% chance
    if ((rand() % 4) == 0) {
        float pad_x = min_x + (rand() % (int)(max_x - min_x));
        float pad_y = min_y + (rand() % (int)(max_y - min_y));
        slog("[BSP] Spawning jump pad at (%.1f, %.1f)", pad_x, pad_y);
        // Note: You'll need to implement or use existing jump_pad_spawn function
        // jump_pad_spawn(pad_x, pad_y, floor_z, texture);
    }
}

/**
 * Recursively spawn entities for all leaf rooms
 */
void bsp_spawn_entities_from_tree(BSPNode* root, float floor_z, Texture* texture) {
    if (!root) return;
    
    if (root->is_leaf) {
        // This is a room - spawn entities here
        bsp_spawn_room(root, floor_z, texture);
    } else {
        // Internal node - recurse to children
        bsp_spawn_entities_from_tree(root->left, floor_z, texture);
        bsp_spawn_entities_from_tree(root->right, floor_z, texture);
    }
}

/**
 * Recursively free tree nodes
 */
void bsp_free_tree(BSPNode* node) {
    if (!node) return;
    
    // Post-order traversal: free children first, then node
    bsp_free_tree(node->left);
    bsp_free_tree(node->right);
    
    free(node);
}

/**
 * Count leaf nodes (rooms) in tree
 */
int bsp_count_leaves(BSPNode* root) {
    if (!root) return 0;
    
    if (root->is_leaf) {
        return 1;
    } else {
        return bsp_count_leaves(root->left) + bsp_count_leaves(root->right);
    }
}

/**
 * DEBUG: Print tree structure to log
 */
void bsp_debug_print_tree(BSPNode* node, int depth) {
    if (!node) return;
    
    char indent[64] = "";
    for (int i = 0; i < depth; i++) strcat(indent, "  ");
    
    if (node->is_leaf) {
        slog("%s[LEAF] Room at (%.1f, %.1f) size (%.1f x %.1f)",
             indent, node->bounds.x, node->bounds.y, 
             node->bounds.width, node->bounds.height);
    } else {
        slog("%s[SPLIT] Node at (%.1f, %.1f) size (%.1f x %.1f)",
             indent, node->bounds.x, node->bounds.y,
             node->bounds.width, node->bounds.height);
        bsp_debug_print_tree(node->left, depth + 1);
        bsp_debug_print_tree(node->right, depth + 1);
    }
}
