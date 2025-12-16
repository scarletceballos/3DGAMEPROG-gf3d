#ifndef __GF2D_VIDEO_H__
#define __GF2D_VIDEO_H__

#include "gf2d_sprite.h"

/**
 * @brief Video player structure for menu backgrounds
 */
typedef struct VideoPlayer_S {
    void* decoder;              // Opaque decoder handle
    Sprite* current_frame;      // Current decoded frame as sprite
    char filepath[256];         // Path to video file
    float current_time;         // Current playback time
    float duration;             // Total video duration
    int is_playing;             // Is video currently playing
    int loop;                   // Should video loop
} VideoPlayer;

/**
 * @brief Initialize video playback system
 */
void gf2d_video_init();

/**
 * @brief Close video playback system
 */
void gf2d_video_close();

/**
 * @brief Load a video file for playback
 * @param filepath Path to video file (MP4, etc)
 * @param loop Whether to loop playback
 * @return VideoPlayer pointer or NULL on failure
 */
VideoPlayer* gf2d_video_load(const char* filepath, int loop);

/**
 * @brief Free video player resources
 * @param player VideoPlayer to free
 */
void gf2d_video_free(VideoPlayer* player);

/**
 * @brief Update video playback and decode next frame
 * @param player VideoPlayer to update
 * @param dt Delta time in seconds
 */
void gf2d_video_update(VideoPlayer* player, float dt);

/**
 * @brief Get current video frame as a sprite for rendering
 * @param player VideoPlayer
 * @return Sprite pointer to current frame or NULL
 */
Sprite* gf2d_video_get_frame(VideoPlayer* player);

/**
 * @brief Start/resume video playback
 * @param player VideoPlayer to play
 */
void gf2d_video_play(VideoPlayer* player);

/**
 * @brief Pause video playback
 * @param player VideoPlayer to pause
 */
void gf2d_video_pause(VideoPlayer* player);

/**
 * @brief Seek to specific time in video
 * @param player VideoPlayer
 * @param time_seconds Time to seek to
 */
void gf2d_video_seek(VideoPlayer* player, float time_seconds);

#endif
