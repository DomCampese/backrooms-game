#pragma once
#include <cstdint>
// The level's hunter (Clark, a Smiler or the Partygoer) and the theater's
// Usher. The state machines are Sim::updateEntity and Sim::updateUsher.

enum class EState { Hidden, Stalk, Chase, Flee, Die };

// The theater's Usher patrols the auditoriums with a torch. It never attacks:
// when its beam holds the player it blows a whistle that brings the hunter
// running. Sim::updateUsher has the rules.
enum class UState { Gone, Patrol, Spot, Down };
struct Usher {
    UState st = UState::Gone;
    float x = 0, z = 0, dispY = 0;
    float vx = 0, vz = 0;        // world velocity, for its heading
    float beamYaw = 0;           // where the torch points: (cos, sin) on the ground plane
    float wpx = 0, wpz = 0;      // next cell on its route
    float roamX = 0, roamZ = 0;  // where it is walking to
    double nextRoam = 0, repathT = 0, nextSpawn = 0;
    float life = 0;              // s in the current state
    float caught = 0;            // s the player has been held in the beam
    float whistleCd = 0;         // s before it can whistle again
    float gait = 0;              // footfall count, as Entity::gait
    int hp = 2;
    float paidT = 0;             // s left of a tip (Sim::tipUsher): it looks the other way
};
struct Entity {
    float vx = 0, vz = 0;        // world velocity, for the sprite's lean
    EState st = EState::Hidden;
    float x = 0, z = 0;
    double nextSpawn = 12.0;
    float gaze = 0, life = 0;
    // Suspicion (Sim::stalkSuspicion, slice 3 of docs/hunter-ai.md): 0..1 in
    // a stalk, raised by sight of the player and their noise, lowered by time;
    // at 1 he chases. Looking: he walks to (lookX, lookZ), a noise that is not
    // the player's own or the spot he glimpsed them, and stands there lookT s.
    float sus = 0;
    bool looking = false, alerted = false;
    float lookX = 0, lookZ = 0, lookT = 0, lookFor = 0;
    // Where he last saw or heard the player, and s since then. In a chase
    // without contact he walks there and searches (Sim::hunterChase).
    float lastX = 0, lastZ = 0, lostT = 0;
    float trailLeft = 0;       // s he still follows the player out of sight (HunterProfile::trail)
    float doorT = 0;   // s he has stood at the shut door in front of him
    // The door he is at (doorT > 0), and the shoves a held door has taken and
    // will take before he gives up (Sim::hunterOpensDoor).
    int doorI = 0, doorK = 0; bool doorWest = false;
    int shoves = 0, shovesToQuit = 0;
    // His search (search.cpp): the last place he saw or heard the player, a
    // point trailing behind it that gives the way they were going, and s left
    // standing at the cover he is checking now.
    float searchX = 0, searchZ = 0;
    float fromX = 0, fromZ = 0;
    float faceX = 1, faceZ = 0;   // the way he is walking in a chase, which is the way he looks
    float checkT = 0;
    float trailT = -1;   // bloodClock of the newest blood drop he has followed
    bool atCover = false;
    float dispY = 0;   // smoothed floor height, so he does not jump on stairs
    float litT = 0;      // s a Smiler has stood in light; past SMILER_BURN it goes
    float lunge = 0;     // s left in a lunge (LUNGE_TIME); only a lunge can catch the player
    float lungeCd = 0;   // s before he can lunge again
    float stagger = 0; // s of slowdown after being shot; he does not flee
    // Guarding the way out (Sim::spawnHunter with wayOpen): a stalk that stays
    // within GUARD_LEASH of (guardX, guardZ) beside the nearest exit instead of
    // following the player.
    bool guarding = false;
    float guardX = 0, guardZ = 0;
    // Footfall count: +1 per stride, so an integer is a footfall. Drives both the
    // walk-cycle frame and the footstep sound, so they stay in step. Same
    // scheme as the player's bobPhase.
    float gait = 0;
    int hp = 3;
    float wpx = 0, wpz = 0;   // chase waypoint: next cell centre on the path to the player
    double repathT = 0;       // when to recompute the route
};

// What he has looked at since he lost the player: a window of cells round the
// last place he knew they were (Sim::updateSearch, search.cpp).
struct HunterSearch {
    static constexpr int R = 14, WIN = 2 * R + 1;
    bool open = false, arrived = false;   // arrived: he has been to the last place
    int i0 = 0, k0 = 0;              // the window's corner cell
    int target = -1;                 // the cell he is walking to look at
    float lookT = 0;
    float rushT = 0;                 // s left of running the way he thinks they went
    int16_t dist[WIN * WIN] = {};    // cells of walking from the last place, -1 out of reach
    bool looked[WIN * WIN] = {}, cover[WIN * WIN] = {};
    int index(int i, int k) const {
        return i < i0 || k < k0 || i >= i0 + WIN || k >= k0 + WIN ? -1 : (k - k0) * WIN + (i - i0);
    }
};
