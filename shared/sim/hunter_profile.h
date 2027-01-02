#pragma once
#include "../core/level_rules.h"
// What sets the hunters apart. They share one set of behaviours (hunters.cpp),
// and everything that depends on which one it is comes from here. Each has a
// weakness the player can use, and `noticed` is how the HUD tells them.
struct HunterProfile {
    const char *name;
    float speed, rush;    // chase, m/s: 25 m away, and how much faster beside the player. Walking is 3.6, a sprint 6.8
    float sight;          // m in a chase, in the light
    float darkSight;      // m in a chase, with the player in shadow
    float hearing;        // times how far each noise carries
    float trail;          // s he still knows where the player is once out of sight, unless they hide
    float pause;          // s he stands where he lost them
    float rushTime;       // s he then runs the way they went
    float searchTime;     // s of looking before he gives up
    float stepPitch;      // of his footsteps
    bool  dims;           // the lights go down round him
    bool  shunsLight;     // the Smiler's rules (smilerBarred)
    const char *noticed;
};

enum class Hunter : unsigned char { Clark, Smiler, Partygoer, Animation };

inline constexpr HunterProfile HUNTERS[] = {
    // The plain one, met first. His lantern, his parrot and his pistol are his own.
    { "PIRATE CLARK",  3.3f, 1.0f, 30.0f,  9.0f, 1.0f,  0.0f, 2.0f, 4.0f, 10.0f, 0.66f, true,  false,
      "he has noticed you · look away, get out of his sight" },
    // All ears. When it loses the player it stops to listen, so creep away: it hardly sees in the dark.
    { "A SMILER",      3.3f, 1.0f, 30.0f,  4.0f, 1.4f,  0.0f, 5.0f, 0.0f, 13.0f, 0.66f, false, true,
      "it can hear you · crouch and creep away" },
    // All eyes, and quick, but it hardly hears over the party and soon loses interest.
    { "THE PARTYGOER", 4.0f, 1.2f, 40.0f, 16.0f, 0.5f,  0.0f, 1.0f, 4.0f,  6.0f, 0.66f, true,  false,
      "it has seen you · get round a corner, it won't hear you go" },
    // Slow enough to walk away from, and a corner does not shake it.
    { "AN ANIMATION",  2.5f, 0.5f, 30.0f,  9.0f, 1.0f, 12.0f, 2.0f, 4.0f, 10.0f, 1.35f, true,  false,
      "it's slow, but it won't lose you · get to a house" },
};

// The Poolrooms have no hunter; theirs is never read in play.
inline constexpr Hunter HUNTER_OF[NLEVELS] = { Hunter::Clark,  Hunter::Smiler, Hunter::Smiler,   Hunter::Partygoer,
                                               Hunter::Smiler, Hunter::Smiler, Hunter::Animation };
