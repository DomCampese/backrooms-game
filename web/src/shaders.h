#pragma once
// GLSL sources for the two shaders: the world (procedural room lighting,
// flashlight cone, flare point light, fog) and the post pass (grain,
// vignette, chromatic aberration).
#include <string>

extern const char *WORLD_VS;
extern const char *POST_FS;
extern const char *EXPO_FS;   // the eye's exposure, one pixel a frame
extern const char *SPRITE_FS; // raylib-shader draws into a scene of light
extern const char *TONE_FS;   // the scene as a picture, for the camcorder's reel
extern const char *TAPE_FS;   // the camcorder's tape, played back on the death card
// The world fragment shader with core's numbers written in (PANEL_HALF and
// the storey hash offset).
// Load this, never the template it is built from.
std::string worldFragmentShader();
