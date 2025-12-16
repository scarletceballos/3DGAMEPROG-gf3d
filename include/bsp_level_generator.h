#ifndef __BSP_LEVEL_GENERATOR_H__
#define __BSP_LEVEL_GENERATOR_H__

#include "gfc_types.h"
#include "gfc_vector.h"
#include "entity.h"

/**
 * @brief Represents a rectangular region in the level
 */
typedef struct {
    float x;        // Left boundary
    float y;        // Bottom boundary
    float width;    // Horizontal size
    float height;   // Vertical size
} BSPRect;

/**
 * @brief Node in the BSP tree
 */
typedef struct BSPNode {
    BSPRect bounds;         // This node's rectangular region
    struct BSPNode* left;   // Left subtree (or bottom-left quadrant)
    struct BSPNode* right;  // Right subtree (or top-right quadrant)
    int is_leaf;            // 1 if leaf node (room), 0 if internal (split)
    int room_id;            // Unique ID for this room
} BSPNode;

/**
 * @brief Generate a procedural level using Binary Space Partitioning
 * 
 * Recursively splits the level space into rectangular regions.
 * Creates a balanced tree structure that guarantees playable layouts.
 * 
 * @param width Total map width
 * @param height Total map height
 * @param max_depth Maximum recursion depth (higher = more rooms, more complex)
 * @return Root node of generated BSP tree, or NULL on error
 * 
 * RECOMMENDED PARAMETERS:
 * - width=100, height=100, max_depth=4 (good for gameplay)
 * - Depth 3 = 7-15 rooms, Depth 4 = 15-30 rooms
 */
BSPNode* bsp_generate_level(float width, float height, int max_depth);

/**
 * @brief Spawn game entities based on BSP tree structure
 * 
 * Traverses the tree and places entities in each leaf room:
 * - 1 house in room center
 * - 2-3 NPCs scattered in room
 * - Occasional jump pads
 * 
 * @param root Root of BSP tree
 * @param floor_z Z-height to place entities on
 * @param texture Texture for entities
 */
void bsp_spawn_entities_from_tree(BSPNode* root, float floor_z, Texture* texture);

/**
 * @brief Free BSP tree and all nodes (cleanup)
 * @param node Root node to free
 */
void bsp_free_tree(BSPNode* node);

/**
 * @brief Get human-readable stats about generated tree
 * @param root Root node
 * @return Number of leaf rooms generated
 */
int bsp_count_leaves(BSPNode* root);

#endif
