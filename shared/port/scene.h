#pragma once
// What stands in the world besides its chunks, from the sim: loose pickups,
// crates, the set-down tape deck, spilled doubloons, burning flares, chalk,
// balloons and confetti, bullet impacts, the hunter. For each,
// where it is and which way it faces, decided by the same calls the rules make
// (pickupAt, crateAt, balloonAt, ...), so what is drawn is what the sim
// tests. How each looks, and any bob or flicker, is render.cpp's.
//
// Metres in the sim's frame: the storey the player is on, y = 0 its floor.
#include "../sim/sim.h"
#include <cstdint>
#include <vector>

enum class SceneKind : uint8_t {
    AlmondWater, Doubloon, Battery, Tape, Key,   // loose pickups, on the floor or a shelf
    Revolver,                                    // the revolver, until the player has one
    Cigarettes,                                  // the casino's gold pack, until the player has it
    Crate, CrateOpen,                            // Level 1's supply crates
    Present,                                     // LEVEL FUN's presents (Sim::presentAt); `index` 0 wrapped, 1 opened, 2 a jack-in-the-box sprung
    Deck,                                        // the tape deck, set down (variant 1: playing)
    Coin,                                        // a doubloon spilled by the hunter
    Flare,                                       // burning; `amount` is its burn left, 0..1
    Chalk,                                       // an arrow on the floor (variant 1: yours)
    Balloon,                                     // variant: its party colour
    Confetti,                                    // variant: its party colour; `amount` its life
    Impact,                                      // a round's mark; `normal` the face it hit
    Hunter,                                      // variant: its EState
    Blood,                                       // a drop on the floor; `amount` its age 0..1, `yaw` and `variant` its shape
    EmptyCan,                                    // an empty can the player set down (Sim::cans); variant 1 knocked over
    Pack,                                        // the left pack (Sim::packSpot); `yaw` picks which way it faces
    Count,
};

struct SceneItem {
    SceneKind kind;
    Vec3 pos;                // its base (or centre, for balloons, confetti and flares)
    float yaw = 0;           // radians, core's convention: turning +x toward +z
    Vec3 normal{ 0, 1, 0 };
    float amount = 0;
    uint8_t variant = 0;
    int gi = 0, gk = 0;      // the cell a placement rule chose it in (pickups, crates, balloons)
    uint8_t index = 0;       // a table's balloons: 1 + its place in the bunch, else 0
    Vec3 anchor{};           // a table's balloons: where the strings are tied
};

// How far from the player each thing is listed: cells either side of the
// player's cell for what a cell rule places, metres for the rest.
constexpr int SCENE_CRATE_CELLS = 9;
constexpr int SCENE_PICKUP_CELLS = 7;
constexpr int SCENE_BALLOON_CELLS = 7;
constexpr int SCENE_BUNCH_CELLS = 6;
constexpr float SCENE_CHALK_M = 30;      // along each axis, a square
constexpr float SCENE_HUNTER_M = 45;

// Everything near the player. Crates through chalk come in the order
// render.cpp draws them, which matters for what blends over what. Non-const:
// the pickup and crate rules generate the chunks they read.
std::vector<SceneItem> simScene(Sim &sim);
