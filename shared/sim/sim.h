#pragma once
// The game's state and rules, apart from how they are drawn and heard. The
// platform (Game, web/src/game.cpp) owns one Sim: each tick it fills an
// InputFrame, calls step() with the clamped frame time and the clock, plays
// `audio` in order, and draws from the state here. See docs/migration.md.
#include "hunter_profile.h"
#include "sim_math.h"
#include "input_frame.h"
#include "audio_events.h"
#include "entity.h"
#include "weapon_timing.h"
#include "../core/hash.h"
#include "../core/portable_math.h"
#include "../core/level_rules.h"
#include "../core/world.h"
#include "../core/layout.h"
#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

// A thrown flare: flies, bounces off walls, then burns on the floor.
struct FlareProj {
    bool active = false, flying = false;
    bool onStorey = true;    // burning on the storey you are on, not one seen through an opening
    float x = 0, y = 0, z = 0, vx = 0, vy = 0, vz = 0, burn = 0;
};

// The tape player. Playing a tape restores sanity. A playing deck is a noise
// the hunter hears (TAPE_NOISE), so one set down while playing draws him to it.
struct TapeDeck {
    bool carried = true;      // carried, or lying where it was set down
    bool playing = false;
    float t = 0;              // seconds of tape left to run
    float x = 0, y = 0, z = 0, vx = 0, vy = 0, vz = 0;
    bool flying = false;      // still in the air after being thrown
    float yaw = 0;            // heading it was set down at
    float reel = 0;           // hub rotation, radians
};

// The held item. Keys 1/2/4/5/6 pick one; the wheel cycles in this order. A
// run starts empty-handed, the revolver is skipped until it is found, and the
// cigarettes until they are found and everywhere but the casino.
enum Weapon {
    WEAPON_HANDS = 0,
    WEAPON_REVOLVER,
    WEAPON_FLARE,
    WEAPON_DECK,
    WEAPON_CIGS,
    WEAPON_COUNT,
};

// A loose item lying in a cell. Which one a cell holds is a pure function of
// the cell and the seed (Sim::pickupAt), so drawing and collecting agree
// without storing anything.
enum class Pickup { None, AlmondWater, Doubloon, Battery, Tape, Key, Revolver, Cigarettes };

// Balloon and confetti colours are indices into LEVEL FUN's palette, which the
// platform draws with (PARTY, web/src/util.h, must have this many entries).
constexpr int PARTY_COLOURS = 5;

// The Manila Room's notes: pages of up to four lines.
constexpr int MANILA_NOTE_COUNT = 3;
extern const char *const MANILA_NOTES[MANILA_NOTE_COUNT][4];
// The notes pinned to walls (notes.cpp): how many a level's list has, and
// note `text`'s four lines ("" for an unused line).
int wallNoteCount(int level);
const char *wallNoteLine(int level, int text, int line);

// A chalk arrow. `mine` is false for the two pre-placed on each level;
// `storey` is the floor it was drawn on.
struct ChalkMark { Vec3 pos; float yaw; bool mine; int storey = 0; };

// The player's bests. They outlive every descent; the platform loads and
// saves them.
// What a death left for the next run (pack.cpp; docs/run-structure.md,
// slice 4). It is kept with the records, so it outlives closing the game.
struct LeftPack {
    int level = -1;           // the level the run died on; -1: no pack
    int coins = 0, almond = 0, tapes = 0, keys = 0;
    bool revolver = false;
    int cells = 0;            // cells of path from the arrival cell to put it at
    bool any() const { return coins > 0 || almond > 0 || tapes > 0 || keys > 0 || revolver; }
};

struct Records {
    int escapes = 0, kills = 0, metres = 0, wins = 0, tapes = 0;
    int deepest = 0;          // deepest level reached
    int longestRun = 0;       // seconds
    LeftPack pack;
};

// Where a ray first meets solid level geometry. The level's triangles belong
// to the platform, so it answers (MeshTracer, game.cpp).
struct SolidTracer {
    virtual ~SolidTracer() = default;
    // Shortens `nearest` to the first hit no farther than it and sets `normal`;
    // false if nothing solid is that close.
    virtual bool nearestSolid(const Ray3 &ray, float &nearest, Vec3 &normal) = 0;
};

// Whether light passes between two points, by cell walls alone (ambush.cpp).
bool cellSight(World &w, float ax, float az, float bx, float bz);

struct Sim {
    struct Mannequin {
        bool active = false, pinned = false, warded = false;
        Vec3 pos{};
        int storey = 0, pose = 0;
        float grace = 0, lost = 0, gait = 0, stagger = 0, yaw = 0;
        double nextSpawn = 150;
    } mannequin;
    bool spawnMannequin(double now);
    void updateMannequin(const InputFrame &in, float dt, double now);
    // ---- tuning
    static constexpr float PR = 0.34f;          // player radius
    static constexpr float SQUEEZE_R = 0.12f;   // player radius while squeezing
    static constexpr float EYE_H = 1.62f;       // eye above the feet, standing
    static constexpr float FLOAT_PY = WATER_Y - 1.35f;   // feet of a swimmer floating at the surface
    static constexpr int   MAXFLARES = 3;
    static constexpr float FLAREBURN = 9.0f;    // s
    static constexpr float FLAREFADE = 1.5f;    // s of guttering at the end of a burn
    static constexpr float FLAREFALL = 0.05f;   // how fast a fire's presence falls off with distance
    static constexpr double FLARE_REGEN = 75;   // s to scavenge a fresh flare
    // Distant one-shots: first at LEAD..LEAD+SPAN s after entering a level,
    // then every GAP..GAP+SPAN s, scaled by 0.45 + 0.55 * sanity.
    static constexpr double DISTANT_LEAD = 20, DISTANT_GAP = 35, DISTANT_SPAN = 50;
    // Exits can be heard: a tone from the nearest WALL_EXIT edge within
    // EXIT_HEAR_M, at (1 - d / EXIT_HEAR_M)^2, times EXIT_THROUGH with a wall
    // in the way.
    static constexpr float EXIT_HEAR_M = 64.0f;
    static constexpr double EXIT_SCAN_GAP = 0.25;   // s between scans for the nearest exit
    static constexpr float EXIT_THROUGH = 0.4f;
    static constexpr float MUSIC_PLAY_MIN = 20.0f, MUSIC_PLAY_SPAN = 20.0f;
    static constexpr float MUSIC_STOP_MIN = 6.0f, MUSIC_STOP_SPAN = 3.0f;
    static constexpr float MUSIC_FIRST = 25.0f;   // s of music on arrival before the first stop, at least
    static constexpr float MUSIC_GRACE = 0.8f;    // s to stop moving after the music stops
    static constexpr float MUSIC_STILL = 0.6f;    // m/s: slower than this counts as standing still
    static constexpr float MUSIC_MASK = 0.6f;     // footstep noise radius while the music plays
    // In an auditorium (Sim::updateFilm), a shot at FILM_LOUD level or over
    // covers footsteps: loudestNoise's footstep radius is scaled by
    // FILM_MASK. A dark shot (FILM_DARK) is quiet, and the radius is scaled
    // by FILM_HUSH instead. Shots, doors, flares and the deck are not scaled.
    static constexpr float FILM_LOUD = 0.8f, FILM_MASK = 0.5f, FILM_HUSH = 1.4f;
    // The audience (Sim::updateAudience, place.cpp). In a dark shot the
    // seated figures turn to the room: a player standing in the auditorium
    // (crouchCur under AUDIENCE_CROUCH, not hidden) for AUDIENCE_GRACE s is
    // shushed, once a shot. The shush is AUDIENCE_NOISE m at the player for
    // AUDIENCE_NOISE_TIME s, and a hidden hunter's spawn comes forward to
    // AUDIENCE_CALL s at most.
    static constexpr float AUDIENCE_CROUCH = 0.5f, AUDIENCE_GRACE = 0.7f;
    static constexpr float AUDIENCE_NOISE = 24.0f, AUDIENCE_NOISE_TIME = 1.0f, AUDIENCE_CALL = 8.0f;
    static constexpr int   MAXAMMO = 6;
    // Breath: BREATH_TIME s with the head under water empties it, and
    // BREATH_REFILL s with the head out fills it. Empty, the player loses
    // DROWN_HIT health every DROWN_TICK s, so drowning kills in about 4 s.
    static constexpr float BREATH_TIME = 18.0f;
    static constexpr float BREATH_REFILL = 3.0f;
    static constexpr float DROWN_TICK = 1.0f;
    static constexpr float DROWN_HIT = 0.26f;
    static constexpr float GASP_BELOW = 0.6f;    // surfacing below this much breath gasps
    // Holding the breath (Sim::updateBreath): the jump key held while hidden.
    // It empties the breath in HOLD_TIME s. While held, the player makes no
    // sound standing still and the hunter cannot find them in their cover;
    // not held, their breathing lets him find them from FIND_REACH. Letting go below HOLD_QUIET, or
    // running out, is a gasp heard GASP_NOISE m away for GASP_NOISE_TIME s,
    // and the breath cannot be held again until it is back above HOLD_AGAIN.
    static constexpr float HOLD_TIME = 7.0f;   // under Clark's searchTime, so it must be timed
    static constexpr float HOLD_QUIET = 0.3f;
    static constexpr float HOLD_AGAIN = 0.5f;
    // The HUD says to hold it once he is this close (breathCue). Under 3.5 m
    // is too late to react before FIND_REACH; from 5 m it runs out first.
    static constexpr float HOLD_CUE = 4.0f;
    static constexpr float GASP_NOISE = 12.0f;
    static constexpr float GASP_NOISE_TIME = 0.6f;
    // Panting (Sim::updatePanting, player.cpp). exertion rises to 1 over
    // PANT_BUILD s of sprinting and falls to 0 over PANT_RECOVER s
    // otherwise. Over PANT_FROM, out of the water and not sprinting, the
    // player pants: a noise of PANT_NOISE x exertion m at the player
    // (gatherNoises), and Sfx::Pant every PANT_GAP_SLOW..PANT_GAP_FAST s.
    // At full exertion that is 7 m, over the 2.25 m of standing crouched, so
    // a searching hunter hears a player who sprinted into cover. Holding the
    // breath silences it, but empties the breath faster: HOLD_TIME x
    // (1 - PANT_HOLD_CUT x exertion): about 4 s from full exertion, which
    // keeps falling while it is held.
    static constexpr float PANT_BUILD = 6.0f;
    static constexpr float PANT_RECOVER = 12.0f;
    static constexpr float PANT_FROM = 0.15f;
    static constexpr float PANT_NOISE = 7.0f;
    static constexpr float PANT_GAP_SLOW = 1.3f;
    static constexpr float PANT_GAP_FAST = 0.62f;
    static constexpr float PANT_HOLD_CUT = 0.5f;
    // Loot on the floor of the Poolrooms' deep water (floor at SUNKEN_DEPTH or
    // lower): a doubloon in SUNKEN_COIN_RATE cells, a carton of almond water in
    // SUNKEN_ALMOND_RATE. A swimmer floating at the surface is too far above it
    // (SUNKEN_REACH m), so it takes a dive.
    static constexpr float SUNKEN_DEPTH = -2.4f;
    static constexpr uint32_t SUNKEN_COIN_RATE = 23;
    static constexpr uint32_t SUNKEN_ALMOND_RATE = 71;
    static constexpr float SUNKEN_REACH = 0.7f;
    // The Poolrooms' drains (World::poolDrain; Sim::updateDrains, drains.cpp).
    // Each runs DRAIN_ON s of every DRAIN_CYCLE, from a phase hashed from its
    // cell, on sim time counted from arrival. Running, it pulls a body in the
    // water within DRAIN_REACH m toward its centre, at DRAIN_DRAG m/s2 times
    // the pull (1 at the centre, 0 at DRAIN_REACH; the water's drag makes that
    // about 2 m/s of drift at the centre against 2.4 m/s of swimming), and
    // takes DRAIN_SINK m/s off a swimmer's rise, so a swimmer within about
    // 1.5 m cannot keep their head above water. It spins up and down over
    // DRAIN_SPIN s. Heard within DRAIN_HEAR m.
    static constexpr float DRAIN_ON = 8.0f;
    static constexpr float DRAIN_CYCLE = 18.0f;
    static constexpr float DRAIN_SPIN = 1.5f;
    static constexpr float DRAIN_REACH = 3.5f;
    static constexpr float DRAIN_DRAG = 8.0f;
    static constexpr float DRAIN_SINK = 1.6f;
    static constexpr float DRAIN_HEAR = 16.0f;
    static constexpr float DRAIN_SCAN_GAP = 0.25f;   // s between searches for the nearest drain
    static constexpr float DRAIN_GURGLE_GAP = 1.4f;  // s between plays of Sfx::DrainRun (1.6 s each)
    // The nearest drain within DRAIN_HEAR (found every DRAIN_SCAN_GAP), how
    // hard it runs now (0..1) and its pull on the player (0..1, toward dirx,
    // dirz). `grip` is the pull before it fades over the grate, for the HUD.
    // Reset on every level entry, with the clock.
    struct Drain {
        bool found = false;
        int ci = 0, ck = 0;
        float x = 0, z = 0, floorY = 0;   // the grate's centre
        float dist = 0, run = 0;
        float pull = 0, dirx = 0, dirz = 0, grip = 0;
    };
    Drain drainNear;
    float drainClock = 0;      // sim s since arrival, wrapped at DRAIN_CYCLE
    float drainScanT = 0, drainGurgleT = 0;
    int drainGurgleVar = 0;
    unsigned drainEntry = ~0u;
    float drainRun(int ci, int ck) const;   // how hard the drain in this cell runs now, 0..1
    void updateDrains(float dt);

    // The Poolrooms' lurker (lurker.cpp): something that lives in the deep
    // water. It wakes after LURK_WAKE s of swimming, LURK_SPAWN_NEAR..FAR m
    // off in a deep cell (a pool whose floor is at LURK_DEEP or lower), and
    // never leaves deep water. It swims at LURK_SPEED toward a player in the
    // water; within LURK_GRAB_R it holds them for LURK_HOLD s, takes
    // LURK_HIT and pulls them down at LURK_SINK m/s. Each jump press takes
    // LURK_KICK s off the hold. After a hold it backs off for LURK_BACK s
    // and is gone for LURK_AGAIN s, and the swimming count starts again.
    // A player out of the water, or where the deep water does not reach, for
    // LURK_PATIENCE s, or a shot, sends it
    // away for LURK_REST (or LURK_SHOT_REST) s, and the swimming count
    // starts again. A pulse sounds every 0.7-1.6 s within LURK_HEAR m.
    static constexpr float LURK_WAKE = 5.0f;
    static constexpr float LURK_SPAWN_NEAR = 9.0f;
    static constexpr float LURK_SPAWN_FAR = 15.0f;
    static constexpr float LURK_DEEP = -1.5f;
    static constexpr float LURK_SPEED = 2.1f;        // a swimmer does 2.4, 3.5 sprinting
    static constexpr float LURK_CIRCLE = 1.1f;       // m/s while it waits for a player out of the water
    static constexpr float LURK_GRAB_R = 0.85f;
    static constexpr float LURK_HOLD = 3.0f;
    static constexpr float LURK_KICK = 0.6f;
    static constexpr float LURK_HIT = 0.15f;
    static constexpr float LURK_SINK = 2.2f;
    static constexpr float LURK_BACK = 3.0f;
    static constexpr float LURK_AGAIN = 15.0f;
    static constexpr float LURK_PATIENCE = 10.0f;
    static constexpr float LURK_REST = 30.0f;
    static constexpr float LURK_SHOT_REST = 60.0f;
    static constexpr float LURK_HEAR = 18.0f;
    static constexpr float LURK_R = 0.3f;            // its body's radius against walls
    static constexpr int LURK_ROUTE = 16;            // cells either side its route search covers
    enum class LState : uint8_t { Gone, Hunt, Grab, Back, Wait };
    struct Lurker {
        LState st = LState::Gone;
        float x = 0, z = 0, y = 0;   // y: the body's centre
        float yaw = 0, t = 0, rest = 0, pulseT = 0, outT = 0, swim = 0;
        float hold = 0;              // s left of a hold
    };
    Lurker lurk;
    float lurkWet = 0;               // s the player has swum since it last went away
    float lurkPull = 0;              // 1 while it holds the player: updateSwimming and updateMovement read it
    Rng lurkRng{1};
    unsigned lurkEntry = ~0u;
    bool lurkDeep(int ci, int ck);   // a pool cell deep enough for it
    void updateLurker(const InputFrame &in, float dt, double now);
    void bulletHitsLurker();
    // One empty floor cell in this many holds the revolver: about one every
    // dozen chunks, so most runs find it on Level 0 or the theater.
    static constexpr uint32_t REVOLVER_ODDS = 2003;
    static constexpr float REVOLVER_FOUND = 3.2f;   // s the "revolver" banner shows
    // The casino's gold pack of cigarettes (casino.cpp): one empty floor cell
    // in CIGS_ODDS, in the casino only, about one every three chunks. It holds
    // CIGS_PER_PACK. A lit one burns SMOKE_TIME s, and each drag burns
    // DRAG_BURN s more. A drag takes DRAG_TIME s, inhaling for the first
    // DRAG_IN, and gives DRAG_SANITY. One drag in COUGH_ODDS ends in a cough
    // the hunter hears COUGH_NOISE m away. While it is lit, the ember means the
    // player is never in shadow (inShadow).
    static constexpr uint32_t CIGS_ODDS = 607;
    static constexpr int   CIGS_PER_PACK = 10;
    static constexpr float CIGS_FOUND = 3.2f;      // s the banner shows
    static constexpr float SMOKE_TIME = 45.0f;
    static constexpr float DRAG_BURN = 4.0f;
    static constexpr float DRAG_TIME = 2.4f, DRAG_IN = 1.1f;
    static constexpr float DRAG_SANITY = 0.03f;
    static constexpr uint32_t COUGH_ODDS = 4;
    static constexpr float COUGH_NOISE = 14.0f, COUGH_TIME = 0.7f;
    // The paper is CIG_PAPER_M long and burns down by CIG_BURNS of it over
    // SMOKE_TIME. What burns stays on the tip as ash (Smoke::ash). R (LOAD on
    // touch) flicks it off: a flick of FLICK_TIME, the ash dropping at its
    // middle. Left past ASH_MAX, it drops by itself.
    static constexpr float CIG_PAPER_M = 0.062f, CIG_BURNS = 0.97f;
    static constexpr float ASH_MAX = 0.022f, FLICK_TIME = 0.35f;
    // Walking faster than ASH_SHAKE_SPEED m/s shakes the ash off at ASH_MAX_SHAKEN.
    static constexpr float ASH_SHAKE_SPEED = 4.0f, ASH_MAX_SHAKEN = 0.008f;
    // Burnt down, the butt smoulders at the filter for BUTT_TIME s; the fire
    // button then lights the next from it, with no lighter.
    static constexpr float BUTT_TIME = 4.0f;
    // One strike of the lighter in LIGHTER_FAIL_ODDS only sparks, never more
    // than LIGHTER_FAILS_MAX in a row. The spark shows for SPARK_TIME s.
    static constexpr uint32_t LIGHTER_FAIL_ODDS = 3;
    static constexpr int LIGHTER_FAILS_MAX = 2;
    static constexpr float SPARK_TIME = 0.12f;
    static constexpr float MUZZLE_FLASH = 0.09f;   // s the muzzle flash lights the room
    // Clark's flintlock (Level 0; Sim::updateFlintlock, flintlock.cpp). In a
    // chase, after PISTOL_FIRST s, with the player PISTOL_NEAR..PISTOL_FAR m
    // away in his line of sight, not hidden and within 1.4 m of his height, he
    // stops and aims for PISTOL_AIM s (Sfx::Click low: the cock). Sight lost
    // while aiming lowers it, and he aims again PISTOL_REAIM s later. At the
    // end of the aim he fires (Sfx::Shot low): the ball hits inside
    // PISTOL_SURE m, and beyond it only a player slower than PISTOL_DODGE m/s,
    // for PISTOL_HIT of health. He stands PISTOL_RECOVER s more, then comes on
    // and reloads for PISTOL_RELOAD s. The flash
    // lights the room for PISTOL_FLASH s through the flare light; the smoke
    // shows for PISTOL_SMOKE s. No rng.
    static constexpr float PISTOL_FIRST = 5.0f, PISTOL_AIM = 1.0f, PISTOL_REAIM = 1.5f, PISTOL_RELOAD = 14.0f;
    static constexpr float PISTOL_NEAR = 6.0f, PISTOL_FAR = 18.0f, PISTOL_SURE = 9.0f, PISTOL_DODGE = 4.2f;
    static constexpr float PISTOL_HIT = 0.3f, PISTOL_FLASH = 0.1f, PISTOL_SMOKE = 1.6f, PISTOL_RECOVER = 0.6f;
    struct Flintlock {
        float readyT = PISTOL_FIRST;  // s of chase before he can aim
        bool aiming = false;
        float aimT = 0;               // s left of the aim
        float recoverT = 0;           // s left standing after the shot
        float holdX = 0, holdZ = 0;   // where he stands while he aims
        float flashT = 0, smokeT = 0;
        Vec3 muzzle{};                // where the last shot left the barrel
    };
    Flintlock pistol;
    unsigned pistolEntry = ~0u;       // the levelEntries the pistol was reset for
    void updateFlintlock(float dt, double now);
    Vec3 pistolMuzzle() const;        // his pistol's muzzle now, toward the player
    // Clark carries a lantern on Level 0 (flintlock.cpp): in his left hand at
    // the hip while he is out. It lights the room through the shader's spare
    // light (frameLight), and the player within LANTERN_REACH m of it in line
    // of sight is lit by up to LANTERN_LIGHT (lightAtPlayer), so not in shadow.
    static constexpr float LANTERN_REACH = 5.0f, LANTERN_LIGHT = 0.9f;
    bool lanternLit() const;          // he is out on Level 0, with his lantern
    Vec3 lanternPos() const;          // where it hangs now
    // Hiding stops the hunter seeing the player and blocks the catch, so it
    // requires standing still. Two thresholds, so hiding does not flicker on and
    // off while the player slows down.
    static constexpr float HIDE_ENTER = 0.4f;   // m/s to be under to start hiding
    static constexpr float HIDE_BREAK = 1.2f;   // m/s that ends hiding
    static constexpr float HIDE_GRACE = 0.35f;  // s above HIDE_BREAK before hiding ends
    static constexpr float TAPE_RUN = 26.0f;    // s: one side of a tape
    static constexpr float TAPE_NOISE = 32.0f;  // m a playing deck carries to the hunter
    // A run is one descent through the levels in EXIT_NEXT order. Walking
    // through an exit goes on to the next; on the last (finalLevel) it ends the
    // run as an escape. exitNear is an exit within EXIT_USE_REACH on the last
    // level, for the HUD.
    static constexpr float EXIT_USE_REACH = 1.4f;
    // The way on (wayon.cpp): on each arrival, a breadth-first search by
    // World::canStep from the arrival cell, WAYON_CELLS_TICK cells a tick,
    // out to WAYON_MAX cells of path. The first usable wall edge in a hashed
    // order among cells WAYON_MIN..WAYON_MAX cells of path away becomes an
    // exit (World::placeExit). On levels with districts an edge in another
    // district than the arrival one is preferred, and one of another kind
    // over that (wayOnRank): docs/level-generation.md, slice 4. The exit
    // tone hears it out to WAYON_HEAR_M.
    static constexpr int   WAYON_MIN = 40, WAYON_MAX = 60;   // cells of path (2 m each)
    static constexpr int   WAYON_CELLS_TICK = 160;
    static constexpr float WAYON_HEAR_M = 200.0f;
    static constexpr float WAYON_NOTE_AFTER = 2.0f;   // s on the level before the district note
    struct WayOn {
        unsigned entry = ~0u;          // levelEntries it was searched for
        bool searching = false, placed = false;
        int si = 0, sk = 0;            // the arrival cell, the search's origin
        std::vector<int16_t> dist;     // cells of path, -1 unreached; (2 WAYON_MAX + 1)^2
        std::vector<int> queue;
        size_t head = 0;
        uint32_t bestH = ~0u;          // the band's lowest hash so far, at bestRank
        int bestRank = -1;             // wayOnRank of the band's pick
        uint32_t arriveDistrict = 0;   // World::districtId of the arrival chunk, 0 for none
        District arriveKind = District::Offices;
        int bi = 0, bk = 0, bci = 0, bck = 0; bool bwest = false, haveBand = false;   // bci, bck: the cell walked to
        int farD = -1, fi = 0, fk = 0; bool fwest = false;   // fallback: the farthest usable edge
        float x = 0, z = 0;            // the placed exit's doorway point
        bool los = false;              // in sight at the last scan
        District kind = District::Offices;   // the placed exit's district kind
        bool across = false, told = false;   // in another district; the note shown
    } wayOn;
    void updateWayOn();
    // 2 for a cell in a district of another kind than the arrival's, 1 for
    // another district of the same kind, 0 for the arrival's own district
    // (and on every level without districts).
    int wayOnRank(int ci, int ck) const;
    // The left pack (pack.cpp; docs/run-structure.md, slice 4). A death puts
    // the doubloons, almond water, tapes and keys carried, and the revolver if
    // found, in best.pack, with the straight distance from the arrival cell in
    // cells, clamped to PACK_MIN_CELLS..PACK_MAX_CELLS. On the next run's first
    // arrival on that level, the way on's search also picks the open cell at
    // that many cells of path (lowest hash among them; failing that, the
    // farthest open cell nearer) and the pack lies there on storey 0. Within
    // PACK_REACH it is taken whole. A death before it is taken replaces it.
    static constexpr int   PACK_MIN_CELLS = 6, PACK_MAX_CELLS = WAYON_MIN - 2;
    static constexpr float PACK_REACH = 0.9f;   // m from its centre
    struct PackSpot {
        bool wanted = false, placed = false, taken = false;
        int target = 0;                            // cells of path
        uint32_t bestH = ~0u; int bi = 0, bk = 0; bool haveBest = false;
        int farD = -1, fi = 0, fk = 0;             // fallback: the farthest open cell short of target
        float x = 0, y = 0, z = 0, yaw = 0;
    } packSpot;
    bool packCell(int ci, int ck);                 // could the pack lie in this cell?
    void considerPackCell(int ci, int ck, int d);  // from updateWayOn's search
    void placePack();                              // when that search ends
    void updatePack();
    void leavePack();                              // dieRun, before beginDescent
    bool packWay(float &dist, int &eighth) const;
    static std::string packContents(const LeftPack &k);   // "3 doubloons, a key, the revolver"
    float packFoundT = 0;                          // s the HUD shows packLine
    std::string packLine;                          // what the taken pack held
    // The state a level is in when the player arrives (shared/sim/arrival.cpp).
    // Rolled once per level entry from the run's seed, the level and the
    // visit, so each run differs. The first level of a run is always Plain.
    enum class Arrival : uint8_t {
        Plain,
        PowerOut,   // a blackout from arrival for up to ARRIVE_DARK s; a breaker ends it
        Followed,   // the hunter's first spawn is ARRIVE_FOLLOW s after arrival
        Dusk,       // Level 94: dusk begins ARRIVE_DUSK s after arrival
        Stirring,   // the Poolrooms: the lurker wakes after ARRIVE_STIR s of swimming
    };
    static constexpr double ARRIVE_DARK   = 120.0;   // s
    static constexpr double ARRIVE_FOLLOW = 6.0;     // s
    static constexpr float  ARRIVE_DUSK   = 10.0f;   // s
    static constexpr float  ARRIVE_STIR   = 1.0f;    // s
    static constexpr float  ARRIVE_SHOW   = 14.0f;   // s the HUD line shows
    Arrival arrival = Arrival::Plain;
    unsigned arrivalEntry = ~0u;       // levelEntries it was rolled for
    float arrivalT = 0;                // s since it was rolled
    static Arrival rollArrival(int lv, uint32_t h);
    void updateArrival(float dt, double now);
    float lurkWake() const { return arrival == Arrival::Stirring ? ARRIVE_STIR : LURK_WAKE; }
    bool wayOnEdge(int ci, int ck, bool west);   // could this solid edge be made an exit?
    bool finalLevel() const { return LEVEL_DEPTH[level] == NLEVELS - 1; }
    float levelT = 0;                  // s on this level (updateWayOn)
    // The level clock (docs/run-structure.md, slice 2). For PRESSURE_GRACE s
    // after arriving, pressure is exactly 1. After that it rises linearly by
    // PRESSURE_RATE + PRESSURE_DEPTH x depth per minute, to at most
    // PRESSURE_MAX. Each gap the hunter waits before coming back
    // (hunterGap) is divided by it. Arrival timers are not scaled.
    static constexpr float PRESSURE_GRACE = 45.0f;    // s
    static constexpr float PRESSURE_RATE  = 0.25f;    // per minute, at depth 0
    static constexpr float PRESSURE_DEPTH = 0.10f;    // per minute, per level of depth
    static constexpr float PRESSURE_MAX   = 4.0f;
    float pressure() const {
        float over = fmaxf(0.0f, levelT - PRESSURE_GRACE) / 60.0f;
        return fminf(PRESSURE_MAX, 1.0f + (PRESSURE_RATE + PRESSURE_DEPTH * (float)LEVEL_DEPTH[level]) * over);
    }
    double hunterGap(double secs) const { return secs / (double)pressure(); }
    int pressureWarned = 0;            // pressure steps announced this level (updateEntity)
    // The catch: the hunter starts a lunge from LUNGE_REACH, the lunge lasts
    // LUNGE_TIME with a warning, and only a lunge in progress can catch the
    // player, inside CATCH_REACH.
    static constexpr float LUNGE_REACH = 2.5f;
    static constexpr float LUNGE_TIME = 0.6f;
    static constexpr float CATCH_REACH = 1.25f;
    // How fast each hunter is and how far he sees and hears are in
    // hunter_profile.h. Without contact he searches (SEARCH_*, below) for his
    // searchTime. With nowhere left to look he tries spots
    // SEARCH_STEP_MIN..MAX m round where he lost them.
    // In shadow (no working fitting lighting the spot, lightAtPlayer under
    // SHADOW_LIT) with the flashlight off, a chasing hunter sees the player
    // only within his darkSight.
    static constexpr float SHADOW_LIT = 0.3f;
    // A noise this small (m) is all the same to every hunter: creeping is as
    // quiet to good ears as to bad.
    static constexpr float QUIET_NOISE = 5.0f;
    // Crouched past CROUCH_UNSEEN of crouchCur and more than CROUCH_UNSEEN_M
    // from him, the player is not seen at any range.
    static constexpr float CROUCH_UNSEEN = 0.7f, CROUCH_UNSEEN_M = 7.0f;
    // The player's view of him (HunterSense::inView): within VIEW_M with
    // line of sight. Inside STARE_COS of their forward (30 degrees) counts
    // toward the stare.
    static constexpr float VIEW_M = 36.0f, STARE_COS = 0.86f;
    static constexpr float SEARCH_SPEED = 2.6f;
    // Stalking (Sim::hunterStalk), he walks toward the player at STALK_SPEED
    // m/s while they are not looking his way: his direction within
    // STALK_WATCH_COS of their forward (50 degrees, about the edge of the
    // view) with line of sight holds him still. A stare of 1.6 s or his
    // coming within 3 m starts the chase. Unseen for STALK_TIME s, he goes.
    static constexpr float STALK_SPEED = 1.5f;
    // Suspicion in a stalk (Sim::stalkSuspicion). Per second: SUS_STARE while
    // the player looks at him in the stare's cone (1.6 s to full, the old
    // stare), SUS_NEAR while they do so within SUS_NEAR_M, SUS_SEE while a
    // guard sees them, SUS_NOISE x loudness while he hears their own noise.
    // With none of these it falls by SUS_DECAY. The chase starts at 1, or at
    // once within SUS_CLOSE_M in view, within 3 m, or at an ambush's spring.
    // At SUS_ALERT he makes Sfx::HunterAlert (once per stalk, `alerted`).
    // A noise he hears that is not the player's own sends him to look
    // (`looking`) at LOOK_SPEED: he stands LOOK_STAND s within LOOK_REACH of
    // it, or gives up after LOOK_GIVEUP s, then stalks again. A shot adds
    // SUS_SHOT at once (it was 0.8 s of stare). F3's E spawns with gaze -100,
    // so the stare raises nothing for captures.
    static constexpr float SUS_STARE = 1.0f / 1.6f, SUS_NEAR = 2.5f, SUS_NEAR_M = 8.0f;
    static constexpr float SUS_CLOSE_M = 4.0f, SUS_SEE = 0.8f, SUS_NOISE = 0.5f;
    static constexpr float SUS_DECAY = 0.15f, SUS_ALERT = 0.35f, SUS_SHOT = 0.5f;
    static constexpr float LOOK_SPEED = 2.6f, LOOK_REACH = 1.2f, LOOK_STAND = 4.0f, LOOK_GIVEUP = 15.0f;
    static constexpr float STALK_WATCH_COS = 0.64f;
    static constexpr float STALK_TIME = 35.0f;
    // The ambush (Sim::planAmbush, ambush.cpp). A stalker AMBUSH_MIN_D to
    // AMBUSH_MAX_D m from a player who keeps moving (their velocity, smoothed
    // over about 1 s, over AMBUSH_MOVING m/s) and not ahead of them (his
    // bearing within AMBUSH_BEHIND_COS of their heading) looks every
    // AMBUSH_SCAN s for a way round. The route ahead is the shortest path
    // (over `canStep`, within AMBUSH_CELLS cells of the player) to the cell
    // nearest the point AMBUSH_LOOK m along their heading. His way there is a
    // breadth-first search over `canStep` from his cell, within AMBUSH_CELLS
    // cells of it, through cells the player cannot see and more than
    // AMBUSH_CLEAR m from them. The goal is a cell beside the route (or,
    // failing that, on it) that he reaches at AMBUSH_SPEED at least
    // AMBUSH_MARGIN s before the player at their speed. He runs it unseen
    // (a player watching still holds him) and waits there for AMBUSH_WAIT s.
    // A player who comes within AMBUSH_SPRING m of him there in line of sight
    // starts the chase. A player who goes AMBUSH_DRIFT m farther from the
    // goal than they were at the plan, or AMBUSH_MAX_D m from him, ends it.
    // Then AMBUSH_REST s before the next.
    static constexpr float AMBUSH_MIN_D = 6.0f, AMBUSH_MAX_D = 30.0f;
    static constexpr float AMBUSH_MOVING = 1.4f;
    static constexpr float AMBUSH_BEHIND_COS = 0.3f;
    static constexpr float AMBUSH_SCAN = 0.5f;
    static constexpr float AMBUSH_LOOK = 34.0f;
    static constexpr int AMBUSH_CELLS = 18;
    static constexpr float AMBUSH_CLEAR = 5.0f;
    static constexpr float AMBUSH_SPEED = 6.0f;
    static constexpr float AMBUSH_MARGIN = 1.5f;
    static constexpr float AMBUSH_WAIT = 14.0f;
    static constexpr float AMBUSH_SPRING = 5.0f;
    static constexpr float AMBUSH_DRIFT = 8.0f;
    static constexpr float AMBUSH_REST = 20.0f;
    static constexpr int AMBUSH_PATH_MAX = 48;
    static constexpr float SEARCH_STEP_MIN = 3.0f, SEARCH_STEP_MAX = 7.0f;
    // The search (search.cpp). He goes to where he lost the player, at
    // SEARCH_GO while it is over SEARCH_NEAR m off and SEARCH_SPEED after. He
    // stands there for his `pause` looking the way they went, runs that way at
    // SEARCH_RUSH for his `rushTime`, then walks. That way is the line from
    // a point trailing SEARCH_TRAIL m behind them; a noise more than
    // SEARCH_JUMP m from the last is not taken for them moving.
    //
    // From SEARCH_OPEN s after losing them he sees only within SEARCH_VIEW_COS
    // of the way he faces (45 degrees either side), or SEARCH_BEHIND_M m all
    // round, so they can pass behind him. Every SEARCH_LOOK_GAP s he ticks off
    // the cells he can see within SEARCH_LOOK_M m, or SEARCH_COVER_M for one
    // beside cover.
    //
    // He goes to a cell they can have walked to since at SEARCH_THEIR_SPEED,
    // scored in metres: less for the walk there, more by SEARCH_AHEAD for each
    // metre along the way they went, and by SEARCH_COVER_WORTH for cover within
    // SEARCH_COVER_R m of where he lost them. He stands at cover CHECK_TIME s.
    static constexpr float SEARCH_GO = 5.0f, SEARCH_NEAR = 10.0f;
    static constexpr float SEARCH_RUSH = 5.2f;
    static constexpr float SEARCH_TRAIL = 3.0f, SEARCH_JUMP = 4.0f, SEARCH_HEADING_MIN = 1.0f;
    static constexpr float SEARCH_OPEN = 0.3f, SEARCH_LOOK_GAP = 0.2f;
    static constexpr float SEARCH_LOOK_M = 10.0f, SEARCH_COVER_M = 2.4f;
    static constexpr float SEARCH_VIEW_COS = 0.7f, SEARCH_BEHIND_M = 2.5f;
    static constexpr float SEARCH_THEIR_SPEED = 3.6f, SEARCH_AHEAD = 3.0f, SEARCH_COVER_WORTH = 4.0f;
    // A hidden player within FIND_REACH m of him, in line of sight and not holding their breath, is found: hiding is lost for
    // FOUND_TIME s. It was 1.4 m before the breath could be held.
    static constexpr float SEARCH_COVER_R = 8.0f;
    static constexpr float CHECK_TIME = 1.0f;
    static constexpr float FIND_REACH = 2.6f;
    static constexpr float FOUND_TIME = 2.0f;
    // Doors. The use key shuts or opens a doorway within DOOR_REACH m of its
    // middle that the player faces. Shutting or opening one is heard DOOR_NOISE m
    // away for DOOR_NOISE_TIME s. The hunter opens a shut door in his way after
    // DOOR_OPEN_TIME s, knocking on it every DOOR_KNOCK s.
    static constexpr float DOOR_REACH = 1.6f;
    static constexpr float DOOR_NOISE = 14.0f, DOOR_NOISE_TIME = 0.5f;
    // Crouched past LOCK_CROUCH (crouchCur) with a key, the use key shuts and
    // locks the door in reach (World::lockEdge): it reads as WALL_LOCKED, so the
    // hunter can neither open nor route through it. The use key at it again
    // unlocks it and gives the key back; the door stays shut.
    static constexpr float LOCK_CROUCH = 0.5f;
    // A tossed doubloon (Sim::tossCoin): fire with empty hands throws one at
    // TOSS_SPEED m/s along the view, plus TOSS_LIFT m/s up, every TOSS_GAP s.
    // Each landing faster than 2 m/s is heard COIN_NOISE m from where it hits
    // for COIN_NOISE_TIME s, so a hunter searching for the player goes there.
    // It comes to rest as a spilled doubloon and can be picked up again.
    static constexpr float TOSS_SPEED = 9.0f;
    static constexpr float TOSS_LIFT = 1.6f;
    static constexpr float TOSS_GAP = 0.6f;
    static constexpr float COIN_NOISE = 16.0f;
    static constexpr float COIN_NOISE_TIME = 0.5f;
    // A revolver shot and a flare's strike carry this far (m) from the player.
    static constexpr float SHOT_NOISE = 45.0f;
    static constexpr float FLARE_STRIKE_NOISE = 30.0f;
    // Empty cans (Sim::updateCans, cans.cpp). Each drink leaves an empty can,
    // up to CAN_CARRY. With empty hands the reload input stands one on the
    // floor CAN_SET_AHEAD m ahead, at most CAN_SET_MAX on a level. A standing
    // can is knocked over by the hunter or the Usher passing within
    // CAN_BUMP_R m (heard up to CAN_HEAR_M m, the HUD says where for
    // CAN_ALARM_TIME s), or by the player moving faster than CAN_KICK_SPEED
    // m/s, which is a CAN_NOISE m noise for CAN_NOISE_TIME s. A can at rest is
    // picked up by walking over it crouched past CAN_PICK_CROUCH.
    static constexpr int CAN_CARRY = 3;
    static constexpr int CAN_SET_MAX = 6;
    static constexpr float CAN_SET_AHEAD = 0.55f;
    static constexpr float CAN_BUMP_R = 0.5f;
    static constexpr float CAN_KICK_SPEED = 2.4f;
    static constexpr float CAN_PICK_R = 0.45f;
    static constexpr float CAN_PICK_CROUCH = 0.5f;
    static constexpr float CAN_SLIDE = 3.2f;       // m/s the can leaves the foot at
    static constexpr float CAN_DRAG = 5.0f;        // m/s2 it slows at, rolling
    static constexpr float CAN_HEAR_M = 40.0f;
    static constexpr float CAN_NOISE = 14.0f, CAN_NOISE_TIME = 0.6f;
    static constexpr float CAN_ALARM_TIME = 6.0f;
    static constexpr float DOOR_OPEN_TIME = 1.6f, DOOR_KNOCK = 0.45f;
    static constexpr float DEATH_CARD = 12.0f;  // s the death card stays up: the tape playback, then the text
    static constexpr float DEATH_CARD_HOLD = 1.6f;   // s of it no key can dismiss
    // Health. One hit is survivable and a second before healing is not: two
    // hits are past zero, and REGEN_DELAY + 0.6 / REGEN_RATE (16 s) untouched
    // earns the spare hit back.
    static constexpr float ENTITY_HIT = 0.6f;
    static constexpr float HURT_GRACE = 1.5f;   // s of immunity after a hit
    // Level 0's ceiling tiles fall (Sim::updateTiles, tiles.cpp). The first
    // TILE_FIRST + 0..TILE_FIRST_SPAN s after arrival, then every TILE_GAP +
    // 0..TILE_GAP_SPAN s, one board creaks and sheds dust for TILE_CREAK s and
    // drops: over the player one time in TILE_OVERHEAD, else TILE_NEAR..
    // TILE_FAR m off in sight. Landing it is a TILE_NOISE m noise for
    // TILE_NOISE_TIME s; falling within TILE_HIT_R m of the player's head it
    // hurts for TILE_HIT. TILE_KEEP fallen boards are kept on the floor.
    static constexpr float TILE_FIRST = 30.0f, TILE_FIRST_SPAN = 30.0f, TILE_GAP = 35.0f, TILE_GAP_SPAN = 45.0f;
    static constexpr float TILE_CREAK = 1.4f, TILE_NEAR = 3.0f, TILE_FAR = 9.0f;
    static constexpr int TILE_OVERHEAD = 4, TILE_KEEP = 16;
    static constexpr float TILE_NOISE = 15.0f, TILE_NOISE_TIME = 0.6f;
    static constexpr float TILE_HIT = 0.15f, TILE_HIT_R = 0.5f;
    static constexpr float TILE_BOARD = 2.0f / 3.0f;   // Level 0's board pitch (CEIL_BOARD)
    // Below BLEED_BELOW health the player bleeds (Sim::updateBleeding): a drop
    // every BLEED_STEP m walked, or every BLEED_STILL s standing, kept
    // BLOOD_LIFE s, at most BLOOD_MAX on a level. A searching hunter that can
    // see a drop within BLOOD_SCENT m newer than the last he followed goes to
    // it (followBlood). Almond water stops the bleeding until the next hit.
    static constexpr float BLEED_BELOW = 0.85f, BLEED_STEP = 1.2f, BLEED_STILL = 4.0f;
    static constexpr float BLOOD_LIFE = 90.0f, BLOOD_SCENT = 7.0f;
    static constexpr int   BLOOD_MAX = 160;
    static constexpr float REGEN_DELAY = 6.0f;
    static constexpr float REGEN_RATE = 0.06f;  // meter-fraction per second
    // Holding a shut door (Sim::bracing): the use key held at a shut door in
    // reach. Each time the hunter would open it (DOOR_OPEN_TIME) he shoves
    // instead, and the shove takes BRACE_COST of the stamina, which does not
    // recover while bracing. He gives up after BRACE_QUIT_MIN..MAX shoves; a
    // shove the stamina cannot pay bursts the door open, knocks the player
    // back at BURST_PUSH m/s and takes BURST_HIT health.
    static constexpr float BRACE_COST = 0.25f;
    static constexpr int BRACE_QUIT_MIN = 3, BRACE_QUIT_MAX = 6;
    static constexpr float BURST_PUSH = 5.0f, BURST_HIT = 0.25f;
    static constexpr float BRACE_REACH = 1.2f;   // m from the leaf's line
    // Where the hunter spawns: the near band is inside fog range but out of
    // sight; the far band is beyond fog range.
    static constexpr float SPAWN_NEAR_MIN = 6.0f;
    // On the last level (wayOpen), the hunter guards the way out (wayOn's
    // exit, else nearExit): a spawn goes beside it, out of the player's sight, when the
    // player is GUARD_SPAWN_MIN m or more from it, and stays within
    // GUARD_LEASH m of that spot. It chases on sight inside GUARD_SIGHT m, or
    // when it hears the player (loudestNoise at the player reaches it). A
    // noise it hears that is not the player's (a tossed doubloon, the deck)
    // sends it to search there, which ends the guard. The way opening with the
    // hunter away (arriving on the last level) brings it back within
    // GUARD_CALL s.
    static constexpr float GUARD_SPAWN_MIN = 14.0f, GUARD_LEASH = 3.5f, GUARD_SIGHT = 22.0f;
    static constexpr double GUARD_CALL = 6.0;
    bool wayWasOpen = false;   // wayOpen at the last tick, to call the guard once when it opens
    static constexpr float SPAWN_NEAR_MAX = 17.0f;
    static constexpr float SPAWN_FAR_MIN = 20.0f;
    static constexpr float SPAWN_FAR_SPAN = 10.0f;
    static constexpr float W_TAP = 0.3f;        // s: double-tap window for W-to-run
    static constexpr float ENT_STRIDE = 1.05f;  // m per hunter footfall
    // Cells the room-size probe steps each way: 20 m, longer than any Level 0
    // room and shorter than the Level 1 halls, so a corridor measures near 0
    // and a hall near 1.
    static constexpr int   ROOM_PROBE = 10;
    static constexpr float SLIDE_FROM = 0.10f;  // the fraction of the sanity meter that is the terminal slide
    // Phantoms (Sim::updatePhantom): below PHANTOM_BELOW sanity, with the
    // hunter not out, the level's hunter is shown standing still at the edge
    // of the view, PHANTOM_NEAR..FAR m away and PHANTOM_SIDE_MIN..MAX degrees
    // off the player's forward, in line of sight. It is not an entity: it
    // cannot hear, move or hurt. It goes when the player looks within
    // PHANTOM_LOOK_COS of it for PHANTOM_LOOK_TIME s, comes within
    // PHANTOM_CLOSE m, or after PHANTOM_LIFE s. The next comes after
    // PHANTOM_GAP_MAX s at PHANTOM_BELOW, shortening to PHANTOM_GAP_MIN at
    // zero sanity, plus up to PHANTOM_GAP_JITTER.
    static constexpr float PHANTOM_BELOW = 0.6f;
    static constexpr float PHANTOM_NEAR = 9.0f, PHANTOM_FAR = 16.0f;
    static constexpr float PHANTOM_SIDE_MIN = 30.0f, PHANTOM_SIDE_MAX = 48.0f;
    static constexpr float PHANTOM_LOOK_COS = 0.94f, PHANTOM_LOOK_TIME = 0.25f;
    static constexpr float PHANTOM_CLOSE = 6.0f, PHANTOM_LIFE = 6.0f;
    static constexpr float PHANTOM_GAP_MAX = 40.0f, PHANTOM_GAP_MIN = 14.0f, PHANTOM_GAP_JITTER = 12.0f;
    static constexpr float PHANTOM_FADE_IN = 0.5f, PHANTOM_FADE_OUT = 0.3f;
    // Wall telephones (core's wallPhone; Sim::updatePhone), Levels 0 and 1.
    // PHONE_FIRST + 0..PHONE_FIRST_SPAN s of sim time after arriving, then
    // every PHONE_GAP + 0..PHONE_GAP_SPAN s, the nearest phone PHONE_PICK_MIN to
    // PHONE_PICK_MAX m from the player rings for PHONE_RING_TIME s: a burst
    // (Sfx::PhoneRing) every PHONE_BELL_GAP s, heard to PHONE_HEAR_M, and a
    // PHONE_NOISE m noise the hunter hears. With none in range it tries again
    // PHONE_RETRY s later. The use key within PHONE_REACH answers: the voice
    // talks for PHONE_VOICE s while the nearest exit to the phone is searched
    // for, PHONE_SEARCH_CHUNKS chunks a tick, out to PHONE_SEARCH_RINGS chunks.
    // Found, its distance and direction show for PHONE_HINT_TIME s and a chalk
    // arrow by the phone points to it.
    static constexpr float PHONE_FIRST = 25.0f, PHONE_FIRST_SPAN = 35.0f;
    static constexpr float PHONE_GAP = 50.0f, PHONE_GAP_SPAN = 60.0f, PHONE_RETRY = 5.0f;
    static constexpr float PHONE_PICK_MIN = 6.0f, PHONE_PICK_MAX = 26.0f;
    static constexpr float PHONE_RING_TIME = 21.0f, PHONE_BELL_GAP = 3.5f;
    static constexpr float PHONE_HEAR_M = 40.0f, PHONE_NOISE = 18.0f;
    static constexpr float PHONE_REACH = 1.55f, PHONE_VOICE = 3.4f, PHONE_HINT_TIME = 60.0f;
    static constexpr int   PHONE_SEARCH_RINGS = 4, PHONE_SEARCH_CHUNKS = 2;
    // One ring in PHONE_FALSE_ODDS after a visit's first is the hunter's
    // (PhoneCall::false_, a hash of the ring count, not phoneRng, so the
    // schedule is unchanged). It bursts every PHONE_FALSE_GAP s instead of
    // PHONE_BELL_GAP, in the stuttering variant of Sfx::PhoneRing. Answered,
    // it gives no way on: the voice plays at PHONE_FALSE_PITCH, fear goes to
    // PHONE_FALSE_FEAR and callHunter runs. The HUD says so for
    // PHONE_FALSE_SHOW s.
    static constexpr int   PHONE_FALSE_ODDS = 3;
    static constexpr float PHONE_FALSE_GAP = 2.4f, PHONE_FALSE_PITCH = 0.62f;
    static constexpr float PHONE_FALSE_FEAR = 0.85f, PHONE_FALSE_SHOW = 4.0f;
    // Fallen tube glass (core's floorGlass; Sim::updateGait, player.cpp).
    // Each footfall on a glass cell plays Sfx::GlassStep and is a GLASS_NOISE
    // m noise at the foot for GLASS_NOISE_TIME s, or GLASS_NOISE_QUIET m with
    // crouch past GLASS_CROUCH of crouchCur.
    static constexpr float GLASS_NOISE = 14.0f, GLASS_NOISE_QUIET = 3.0f, GLASS_NOISE_TIME = 0.4f;
    static constexpr float GLASS_CROUCH = 0.5f;
    // Breaker panels (core's wallBreaker; Sim::throwBreaker), on the levels
    // with blackouts. The use key within BREAKER_REACH of one, in front of it:
    // with the lights on, a blackout of BREAKER_CUT s (powerCut); in any
    // blackout, the lights back on at once. Either way a BREAKER_NOISE m noise
    // for BREAKER_NOISE_TIME s at the panel. For BREAKER_REST s after the
    // lights come back, a breaker will not cut them again. A cut pushes the
    // next scheduled blackout to at least BREAKER_AFTER s after it ends,
    // without a draw from grng.
    static constexpr float BREAKER_REACH = 1.4f, BREAKER_CUT = 30.0f, BREAKER_REST = 40.0f;
    static constexpr float BREAKER_NOISE = 18.0f, BREAKER_NOISE_TIME = 0.5f, BREAKER_AFTER = 45.0f;
    // Cash machines (core's wallAtm; atm.cpp), on every level. Each sells one
    // supply (atmStock, a hash of its edge with pickupSalt) for doubloons: the
    // use key within ATM_REACH of one, in front of it, buys one, which is an
    // ATM_NOISE m noise at the machine for ATM_NOISE_TIME s.
    static constexpr float ATM_REACH = 1.4f, ATM_NOISE = 10.0f, ATM_NOISE_TIME = 1.2f;
    enum class AtmStock : uint8_t { Almond, Battery, Flare, Tape, Key };
    static constexpr int ATM_PRICE[5] = { 2, 1, 2, 1, 3 };   // by AtmStock
    static constexpr float ATM_BATTERY = 0.6f;               // charge a pack of batteries adds
    // Notes pinned to walls (notes.cpp), on every level: one bare solid edge
    // (core's wallEdgeBare) in noteRate(level), hashed with pickupSalt, so a
    // new visit or storey has new notes. Each is a hint about the level's
    // rules, picked from that level's list. The use key within NOTE_REACH of
    // one, in front of it and within a metre of its floor, shows it for
    // NOTE_SHOW s, or until the key is pressed again or the player is
    // NOTE_LEAVE m from it. The first read of each note in a visit gives
    // NOTE_SANITY.
    static constexpr float NOTE_REACH = 1.3f, NOTE_SHOW = 12.0f, NOTE_LEAVE = 2.4f;
    static constexpr float NOTE_SANITY = 0.04f;
    static constexpr float NOTE_Y = 1.45f;              // the sheet's centre over its floor
    static constexpr float NOTE_W = 0.15f, NOTE_H = 0.21f;   // the sheet, metres (A5)
    // Light switches (lights.cpp) on Levels 0 and 1, LEVEL FUN, the theater
    // and the casino: on a bare solid edge (core's wallEdgeBare) whose
    // neighbour along the same wall line is a doorway, one in switchOdds(level)
    // (12, 5, -, 9, 1, 6 for Levels 0-5; the levels differ in doorways),
    // hashed with pickupSalt; SWITCH_FROM_JAMB m from the shared corner,
    // SWITCH_Y over the floor. It controls the fittings over its room
    // (switchRoom): the cells reached from its own through open edges (no
    // doorways), at most SWITCH_ROOM_CELLS, with centres within
    // max(SWITCH_ROOM_M, the grid pitch) of it; a fitting is in the room when
    // two of the four cells round its centre are. A switch that controls no
    // working fitting is not placed. The use key within SWITCH_REACH, in
    // front of it and aimed within SWITCH_AIM_COS of it, turns them off or on.
    // A flip is a SWITCH_NOISE m noise for SWITCH_NOISE_TIME s.
    static constexpr float SWITCH_FROM_JAMB = 0.16f, SWITCH_Y = 1.2f;
    static constexpr float SWITCH_W = 0.08f, SWITCH_H = 0.12f;   // the plate, metres
    static constexpr int   SWITCH_ROOM_CELLS = 64;
    static constexpr float SWITCH_ROOM_M = 8.0f;
    static constexpr float SWITCH_REACH = 1.4f, SWITCH_AIM_COS = 0.9f;
    static constexpr float SWITCH_NOISE = 6.0f, SWITCH_NOISE_TIME = 0.3f;
    // The Smiler and the switches: in a chase or a stalk, when its next
    // waypoint or the player is barred by light, it looks every
    // SMILER_SWITCH_SCAN s for the nearest switch that is on, within
    // SMILER_SWITCH_R m, that controls a working fitting lighting the barred
    // point. It walks to the standing point SWITCH_STAND m out from the wall,
    // into the light if it must (a switch is inside its room): on the way it
    // does not stop at the light's edge, and it is sent away after
    // SMILER_SWITCH_BURN s in light instead of SMILER_BURN. Within
    // SMILER_SWITCH_REACH m it turns the switch off, then waits
    // SMILER_SWITCH_GAP s before the next. It gives up on one after
    // SMILER_SWITCH_GIVEUP s.
    static constexpr float SMILER_SWITCH_R = 16.0f, SMILER_SWITCH_SCAN = 0.5f, SMILER_SWITCH_BURN = 2.0f;
    static constexpr float SWITCH_STAND = 0.55f, SMILER_SWITCH_REACH = 0.9f;
    static constexpr float SMILER_SWITCH_GAP = 6.0f, SMILER_SWITCH_GIVEUP = 15.0f;
    static constexpr float SWITCH_HEARD_TIME = 3.0f;   // the HUD's "a switch clicked" line
    // Shooting out a light (lights.cpp, bulletHitsFitting). A round that
    // reaches a fitting on this storey breaks it (World::breakLight): it gives
    // no light for the rest of the visit, whatever the switches do, and its
    // lens lies on the four cells round its centre as floor glass, which the
    // footfall test reads (GLASS_NOISE). The round hits the fitting's box:
    // PANEL_HALF square from FIT_BOX_BELOW m under the lens plane to the
    // ceiling, or Level 1's batten, BATTEN_HALF_LEN by BATTEN_HALF_W.
    // LIGHT_BURST_TIME s of falling glass are drawn (sceneDraws), at most
    // LIGHT_BURSTS at once.
    static constexpr float FIT_BOX_BELOW = 0.035f;
    static constexpr float BATTEN_HALF_LEN = 0.84f, BATTEN_HALF_W = 0.165f;
    static constexpr float LIGHT_BURST_TIME = 1.1f;
    static constexpr int   LIGHT_BURSTS = 8;
    // Walls shift within this many cells of the player, more often as the slide
    // deepens.
    static constexpr int   SHIFT_RING = 8;
    static constexpr double SHIFT_GAP_MIN = 9.0;
    static constexpr double SHIFT_GAP_SPAN = 22.0;
    static constexpr double BLACKOUT_NEVER = 1e18;   // a schedule that never fires
    static constexpr int   MAXCHALK = 128;      // marks per level
    static constexpr float DRINK_TIME = 1.75f;  // s the can is up
    static constexpr uint32_t BACKSTAGE_COIN_RATE = 12;
    static constexpr uint32_t CASINO_COIN_RATE = 60;
    // Level 94's day (motion.cpp), in sim seconds: DAY_TIME of day, DUSK_TIME
    // of dusk, NIGHT_TIME of night and DAWN_TIME of dawn. The player arrives
    // ARRIVE_AT seconds into a day, so the first dusk is 90 s away. Night
    // dims the sky to NIGHT_LIGHT of the day's light (blackoutCur). The
    // Animation is out only at night, starting NIGHT_SPAWN s after dark, and
    // a player inside a house is hidden from it.
    static constexpr float DAY_TIME = 120.0f, DUSK_TIME = 12.0f, NIGHT_TIME = 100.0f, DAWN_TIME = 12.0f;
    static constexpr float ARRIVE_AT = 50.0f;
    static constexpr float NIGHT_LIGHT = 0.03f;
    static constexpr float NIGHT_SPAWN = 6.0f;
    // At night the Animations are plentiful: one that loses the player is
    // back within NIGHT_RETURN s.
    static constexpr float NIGHT_RETURN = 10.0f;
    // The Animation is drawn STOP_MOTION_FPS poses a second, as a stop-motion
    // figure is shot, each pose nudged up to POSE_JITTER m as a hand-moved
    // model is; its position in the sim moves smoothly. Each new pose clicks
    // like a camera's shutter, heard SHUTTER_HEAR m away.
    static constexpr float STOP_MOTION_FPS = 6.0f;
    static constexpr float POSE_JITTER = 0.05f;
    static constexpr float SHUTTER_HEAR = 18.0f;
    // Waiting outside a house it knocks on the walls every KNOCK_GAP..+0.8 s.
    static constexpr float KNOCK_GAP = 1.1f;
    // A siege (Sim::updateSiege, motion.cpp): while it waits outside the house
    // the player is in, within SIEGE_NEAR m, it does not lose them
    // (hunterChase keeps lostT at 0) and a clock runs. From SIEGE_WARN s it
    // rattles the windows every SIEGE_RATTLE_GAP s; at SIEGE_TIME s it breaks
    // the glass, and that house shelters nobody until dawn. Out of the house,
    // or the Animation away, the clock runs back down at half speed.
    static constexpr float SIEGE_NEAR = 14.0f;
    static constexpr float SIEGE_WARN = 12.0f;
    static constexpr float SIEGE_TIME = 20.0f;
    static constexpr float SIEGE_RATTLE_GAP = 1.3f;
    // A bed (PROP_BED) within BED_REACH m of its cell's centre: E sleeps in it
    // at night, with nothing hunting nearby, fading out over SLEEP_FADE s and
    // waking at dawn, healed, with SLEEP_SANITY back.
    static constexpr float BED_REACH = 1.6f;
    static constexpr float SLEEP_FADE = 2.5f;
    static constexpr float SLEEP_SANITY = 0.3f;
    // An almond water truck's hatch is in reach within TRUCK_REACH m of either
    // of its cells' centres.
    static constexpr float TRUCK_REACH = 2.0f;
    // The casino's slot machines (casino.cpp). A spin costs SLOT_COST, the
    // reels run SLOT_SPIN s, and the hunter hears them SLOT_NOISE m from the
    // machine while they do. The prize is drawn at the pull from slotRng. A
    // jackpot rings bells heard SLOT_BELLS_NOISE m away for SLOT_BELLS s and
    // calls the hunter. On average a spin returns a little less than it costs.
    static constexpr int   SLOT_COST = 1;
    static constexpr float SLOT_SPIN = 1.6f;
    static constexpr float SLOT_NOISE = 16.0f;
    static constexpr float SLOT_REACH = 1.6f;      // m from the cell centre to pull the handle
    static constexpr int   SLOT_JACKPOT = 8, SLOT_SMALL = 2;    // doubloons
    static constexpr float SLOT_JACKPOT_ODDS = 1.0f / 16, SLOT_SMALL_ODDS = 0.2f, SLOT_CAN_ODDS = 1.0f / 12;
    static constexpr float SLOT_BELLS_NOISE = 40.0f, SLOT_BELLS = 3.0f;
    static constexpr float SLOT_JACKPOT_SANITY = 0.15f;
    static constexpr int   SNACK_COST = 2;      // doubloons
    static constexpr float SNACK_SANITY = 0.12f;
    // The Usher's torch: it sees the player inside USHER_BEAM_HALF radians of
    // the beam and USHER_BEAM_M metres (half that crouched), and whistles once
    // they have been held there USHER_SPOT seconds.
    static constexpr float USHER_BEAM_M = 14.0f;
    static constexpr float USHER_BEAM_HALF = 0.30f;
    static constexpr float USHER_SPOT = 0.6f;
    static constexpr float USHER_WALK = 1.15f;     // m/s
    static constexpr float USHER_HOLD = 5.0f;      // s it keeps the beam on the player after whistling
    static constexpr float USHER_REST = 25.0f;     // s before it can whistle again
    static constexpr float USHER_HEAR_M = 12.0f;   // a sprint or a lit torch this close turns its beam
    static constexpr float USHER_TORCH_Y = 1.25f;  // the torch above its feet
    // A tip (Sim::tipUsher): the use key within USHER_TIP_REACH m of the Usher,
    // patrolling or holding its beam on the player, costs USHER_TIP
    // doubloons. For USHER_PAID s its beam does not see the player and points
    // away from them, and a sprint or a light does not turn it. A tip while it
    // holds the beam ends the hold; the whistle already blown still stands.
    static constexpr float USHER_TIP_REACH = 1.8f, USHER_PAID = 60.0f;
    static constexpr int USHER_TIP = 1;
    // Clark's parrot on Level 0 (Sim::updateParrot, parrot.cpp). It flies the
    // corridors PARROT_Y m above the floor at PARROT_FLY m/s. Seen by it within
    // PARROT_SIGHT m (half crouched, PARROT_SIGHT_LIT with the flashlight on,
    // none hidden) with line of sight for PARROT_SPOT s, it squawks and calls
    // Clark (callHunter), then follows the player PARROT_KEEP m off, squawking
    // every PARROT_SQUAWK_GAP s for PARROT_CALL_TIME s; each squawk is a
    // PARROT_NOISE m noise for PARROT_NOISE_TIME s. Out of its sight for
    // PARROT_LOSE s it gives up early. Then it cannot spot for PARROT_REST s.
    // A tossed doubloon landing within PARROT_LURE_M m in its sight takes it
    // there for PARROT_PECK s; it flies off with the doubloon. One round brings
    // it down; it drops a doubloon and is back PARROT_GAP s later. It first
    // comes PARROT_FIRST + 0..PARROT_FIRST_SPAN s after arrival.
    static constexpr float PARROT_Y = 2.2f;
    static constexpr float PARROT_FLY = 3.2f, PARROT_FOLLOW = 3.8f;
    static constexpr float PARROT_SIGHT = 14.0f, PARROT_SIGHT_LIT = 20.0f;
    static constexpr float PARROT_SPOT = 1.2f;
    static constexpr float PARROT_KEEP = 4.5f;
    static constexpr float PARROT_SQUAWK_GAP = 2.5f, PARROT_CALL_TIME = 12.0f, PARROT_LOSE = 3.0f;
    static constexpr float PARROT_NOISE = 22.0f, PARROT_NOISE_TIME = 0.6f;
    static constexpr float PARROT_REST = 25.0f;
    static constexpr float PARROT_LURE_M = 16.0f, PARROT_PECK = 10.0f;
    static constexpr float PARROT_FIRST = 45.0f, PARROT_FIRST_SPAN = 40.0f, PARROT_GAP = 70.0f;

    // ---- configuration, set by the platform before the first step
    bool noBlackout = false;     // never schedule a blackout (headless captures)
    bool fixedSeed = false;      // a new descent uses seed 1337 (headless captures)
    bool keepRecords = true;     // automated runs must not change the player's records
    uint32_t clockSeed = 0;      // wall-clock seconds, mixed into a new descent's seed; set each tick
    SolidTracer *tracer = nullptr;

    // ---- what the platform reads after a step; it clears each flag it acts on
    std::vector<AudioEvent> audio;   // in order; the platform plays and clears it
    AmbienceMix ambience;            // what the synth chases, as last decided
    bool dropAimLatch = false;       // an aim was refused this tick: release a latched touch AIM
    bool shadowsStale = false;       // walls changed: rebuild the light-occlusion grid
    unsigned levelEntries = 0;       // counts applyLevel calls, so a new level's look is applied once
    bool recordsChanged = false;     // `best` improved: save it

    World world;
    Rng grng{1};

    // ---- player
    float px = 0, pz = 0;
    float yaw = 0.8f, pitch = 0.0f;
    float velx = 0, velz = 0;
    float py = 0, vy = 0;            // feet above the floor of the current storey
    bool storeyNoted = false;        // said "another floor" once this descent
    float fallFrom = 0;              // highest py since the player last stood on something
    bool grounded = true;
    bool swimming = false;
    float swimPhase = 0, swimClimb = 0;
    float floatT = 0, floatRoll = 0; // surface swell and camera roll; visual only
    float wTapT = 0; bool wSprint = false;
    float health = 1.0f, hurtT = 0, sinceHurt = 0;   // hurtT: immunity left after a hit
    float stamina = 1.0f;
    float breath = 1.0f, drownT = 0;   // breath 0..1; drownT counts to the next DROWN_TICK
    bool holdingBreath = false;      // the jump key held while hidden (HOLD_TIME)
    bool breathSpent = false;        // gasped: cannot hold again until breath is over HOLD_AGAIN
    float exertion = 0;              // 0..1, built by sprinting (PANT_BUILD)
    float pantT = 0;                 // s to the next breath of panting
    int pantCount = 0;               // breaths panted, which picks the clip's variant
    bool panting() const { return exertion > PANT_FROM && !sprinting && !swimming && !holdingBreath && !vent.crawling; }
    // Hidden, with a hunter close enough that a held breath matters.
    bool breathCue() const {
        return hidden && !sheltered && !vent.crawling && entDist < HOLD_CUE
            && (ent.st == EState::Stalk || ent.st == EState::Chase);
    }
    float holdBeatT = 0;             // s to the next heartbeat while holding
    float gaspNoiseT = 0;            // s left of the noise of a gasp
    bool headUnder = false;
    float fov = 70.0f;               // camera fovy, deg, eased toward the window's base plus the action pulls
    float bobPhase = 0;              // counts footfalls: an integer is a foot landing
    bool flashOn = false;
    float flashCur = 0;
    float battery = 1.0f;            // flashlight charge, 0..1
    // The hunter out within TORCH_FEEL_M (entDist) cuts the flashlight out in
    // TORCH_SLOT s slots, a share of them of TORCH_DARK_MAX x (1 - d / 18)
    // (updateFlashlight). A dark slot drops flashCur, so it counts for
    // inShadow and everything else that reads the torch. No rng: each slot is
    // a hash of its index, the level entry and the seed.
    static constexpr float TORCH_FEEL_M = 18.0f, TORCH_SLOT = 0.07f, TORCH_DARK_MAX = 0.6f;
    static constexpr float TORCH_CLICK_GAP = 0.25f;   // s between the clicks of cut-outs
    float torchClock = 0;            // s of sim time, for the slots
    float torchStutter = 0;          // the share of slots dark, 0..TORCH_DARK_MAX
    float torchClickT = 0;           // s to the next click allowed
    bool torchDark = false;          // this slot is cut out
    uint32_t torchNoteEntry = ~0u;   // levelEntries when the note line last said why
    Vec3 fwd{ 1, 0, 0 };
    float f2x = 1, f2z = 0, r2x = 0, r2z = 1;   // ground-plane forward and right
    bool sprinting = false, sprintExhausted = false;
    float bobAmt = 0, eyeY = EYE_H;
    float leanCur = 0, landDip = 0;  // camera lean into a strafe, dip after a landing
    float strafeInput = 0;
    float crouchCur = 0;
    bool squeezing = false;
    float squeezeBlend = 0;
    float softTimer = 0;             // s spent on a rotten patch
    float softSag = 0;               // how far the patch has sagged under the player, m
    double nextGroan = 0;
    float distWalked = 0;
    bool hidden = false;             // crouched beside cover and still
    bool nearCover = false;
    float hideBreakT = 0;            // s moving too fast to hold the spot
    float foundT = 0;                // s the hunter's find keeps the player from hiding again

    // ---- hands
    int weapon = WEAPON_HANDS;
    bool hasRevolver = false;        // found this run; until then key 5 and the wheel skip it
    bool hasCigs = false;            // the casino's pack, found this run
    int cigs = 0;                    // left in it
    // A new pack has one cigarette turned upside down, smoked last for luck.
    // Lighting it sets `charmed`: the next hit that would land (hurtPlayer)
    // misses instead. beginDescent clears both.
    bool luckyLeft = false;
    bool charmed = false;
    struct Smoke {
        float burnT = 0;             // s the lit one has left; 0: none lit
        float dragT = 0;             // s left of the drag being taken
        bool cough = false;          // this drag ends in a cough
        float coughT = 0;            // s left of the cough's noise
        float exhaleT = 0;           // s since the last breath out, for the cloud; large: none
        float ash = 0;               // m of ash on the tip
        float flickT = 0;            // s left of a flick of the ash
        float ashFallT = 99;         // s since ash last dropped, for the falling flakes
        float ashFallen = 0;         // m of ash that dropped then
        float buttT = 0;             // s left of the butt smouldering after it burnt down
        float sparkT = 0;            // s left of a lighter's spark that did not catch
        int fails = 0;               // strikes in a row that only sparked
        bool lucky = false;          // the lit one is the pack's lucky one
    } smoke;
    Rng smokeRng{1};                 // its own stream, like slotRng
    int ammo = MAXAMMO;
    bool aiming = false;
    float aimBlend = 0;
    float reloadT = 0, gunCd = 0, muzzleT = 0, recoil = 0, wheelCd = 0;
    float muzzleSmoke = 0;           // powder haze after a shot
    struct Bullet { Vec3 pos, tail, direction; float remaining, fade; };
    struct BulletImpact { Vec3 pos, normal; float life; bool body; };
    std::vector<Bullet> bullets;
    struct BloodDrop { Vec3 pos; float t; int storey; uint32_t seed; };   // t: bloodClock when it fell
    std::vector<BloodDrop> blood;    // this level's, oldest first
    float bloodClock = 0;            // s of sim time, for the drops' ages
    // Level 0's ceiling tiles (tiles.cpp). x, z: the board's centre; y: its
    // underside while it falls, its floor once down; ceil: the ceiling it came
    // from, for the hole. t counts the creak down, then the fall.
    enum class TileState : uint8_t { Creak, Falling, Down };
    struct CeilingTile { float x = 0, z = 0, y = 0, vy = 0, ceil = 0, t = 0; int storey = 0; TileState st = TileState::Creak; bool hit = false; };
    std::vector<CeilingTile> tiles;  // this visit's, the oldest first
    float tileWait = 0, tileNoiseT = 0, tileNoiseX = 0, tileNoiseZ = 0;
    Rng tileRng{1};
    unsigned tileEntry = ~0u;        // the levelEntries the tiles were reset for
    float bleedAcc = 0;              // m walked (or s still, scaled) toward the next drop
    bool stanched = false;           // almond water stopped the bleeding; the next hit undoes it
    bool bleeding() const { return health < BLEED_BELOW && !stanched && deathT <= 0; }
    std::vector<BulletImpact> bulletImpacts;
    int flares = MAXFLARES;          // carried
    double nextFlareRegen = 0;
    FlareProj litFlares[MAXFLARES];  // one slot per carried flare
    TapeDeck deck;
    float drinkT = 0;                // counts down from DRINK_TIME while the can is up
    bool drinkLanded = false;        // this drink's sanity has been added

    // ---- the run
    int level = 0;
    Entity ent;
    // The stalker's ambush (ambush.cpp): the cells of his way round and its
    // clocks.
    struct Ambush {
        bool active = false, waiting = false;
        int n = 0, next = 0;                 // path cells, and the one he is walking to
        int pi[AMBUSH_PATH_MAX] = {}, pk[AMBUSH_PATH_MAX] = {};
        float goalD = 0;                     // the player's distance to his goal at the plan
        float waitT = 0, scanT = 0, restT = 0;
    } ambush;
    float trackVx = 0, trackVz = 0;          // the player's velocity, smoothed over about 1 s
    Usher usher;
    float usherDist = 1e9f;          // to the Usher, this tick
    Rng usherRng{1};                 // its own stream, so it does not shift grng on other levels
    bool usherNear = false;          // the Usher is in reach of a tip, this tick
    // Clark's parrot (parrot.cpp). Times are sim seconds. `wait` counts down
    // to its next arrival while Gone; `t` is the time in the current state.
    enum class PState : uint8_t { Gone, Fly, Call, Peck, Down };
    struct Feather { Vec3 pos, vel; float life; };
    struct Parrot {
        PState st = PState::Gone;
        float x = 0, z = 0, y = 0;   // y: the body's centre, in the storey's frame
        float vx = 0, vz = 0, yaw = 0, flap = 0;
        float wpx = 0, wpz = 0, roamX = 0, roamZ = 0, roamT = 0, repathT = 0;
        float t = 0, wait = 0, spotT = 0, squawkT = 0, lostT = 0, restT = 0;
        float peckX = 0, peckZ = 0;
        int storey = 0;
        Feather feathers[12];
    };
    Parrot parrot;
    Rng parrotRng{1};
    unsigned parrotEntry = ~0u;      // the levelEntries the parrot was reset for
    float parrotNoiseT = 0;          // s left of a squawk's noise, at the parrot
    float entDist = 1e9f;            // to the hunter, this tick
    float entPrevX = 0, entPrevZ = 0;   // his position last tick, for his velocity
    float playerLight = 1;           // lightAtPlayer, smoothed; kept up only while a hunter is out
    bool inSmilerLight = false;      // a Smiler is out and the player stands where it will not come
    float entDarkCur = 0;            // how much the hunter dims nearby lights
    double nextBlackout = 0, blackoutEnd = -1;
    float blackoutCur = 1.0f, fear = 0.0f;
    float whisperT = 0;
    double nextWhisper = 0;
    // The phantom (PHANTOM_*): where it stands, how long it has stood, how
    // long it has been looked at, and its fade out once it goes (fadeT > 0).
    // Its own RNG, reseeded each level entry, so it does not shift grng.
    struct Phantom {
        bool active = false;
        float x = 0, z = 0, y = 0;
        float life = 0, seen = 0, fadeT = 0;
        bool looked = false;     // it went because the player looked at it
    };
    Phantom phantom;
    Rng phantomRng{1};
    double nextPhantom = 0;
    unsigned phantomEntry = ~0u;  // the levelEntries the phantom's state was reset for
    float phantomAlpha() const;   // 0..1: fading in, shown, or fading out
    // The ringing phone, the call once answered, and the exit it points to
    // (PHONE_*). Its own RNG, reseeded each level entry, so it does not shift
    // grng; its clock is sim time, so a capture or trace sees the same rings.
    struct PhoneCall {
        bool ringing = false;
        float x = 0, y = 0, z = 0, nx = 0, nz = 0;   // the phone's face and its normal
        int storey = 0;
        float ringT = 0, bellT = 0;   // s left ringing; s to the next burst
        float voiceT = 0;             // s left of the voice after an answer
        bool searching = false;       // looking for the exit nearest the phone
        int ring = 0, next = 0;       // the chunk ring being searched, and the next chunk in it
        int ocx = 0, ocz = 0;         // the phone's chunk
        bool found = false;
        float exitX = 0, exitZ = 0, exitD = 0;
        float hintT = 0;              // s left showing the way; 0 with found false is a dead line
        bool dead = false;            // answered, and no exit within the search
        int rings = 0;                // rings started this visit
        bool false_ = false;          // this ring is the hunter's (PHONE_FALSE_*)
        float falseT = 0;             // s left of the HUD's line after answering one
    };
    PhoneCall phone;
    Rng phoneRng{1};
    float phoneWait = 0;          // s of sim time to the next ring
    unsigned phoneEntry = ~0u;    // the levelEntries the phone's state was reset for
    bool phoneNear = false;       // the ringing phone is in reach of the use key
    // The answered call's exit from the player now: metres, and its direction
    // as eighths of a turn clockwise from ahead (0 ahead, 2 right, 4 behind).
    bool phoneWay(float &dist, int &eighth) const;
    // The breaker panels (BREAKER_*). Kept off the trace digest.
    bool powerCut = false;           // the blackout running was made by a breaker
    double breakerRestUntil = 0;     // no cut before this clock time
    float breakerNoiseT = 0, breakerNoiseX = 0, breakerNoiseZ = 0;
    bool onGlass = false;   // standing on fallen tube glass (floorGlass), for the HUD
    float glassNoiseT = 0, glassNoiseR = 0, glassNoiseX = 0, glassNoiseZ = 0;
    enum class BreakerUse : uint8_t { None, Cut, Restore, Resting };
    BreakerUse breakerNear = BreakerUse::None;   // what the use key would do at the panel in reach
    bool atmNear = false;   // an ATM is in reach of the use key
    AtmStock atmNearStock = AtmStock::Almond;   // what that ATM sells
    float atmNoiseT = 0, atmNoiseX = 0, atmNoiseZ = 0;
    // A note on a wall (Sim::wallNoteAt). `text` indexes the level's list.
    struct WallNote {
        Vec3 pos;      // the sheet's centre on the wall face
        Vec3 normal;   // out of the face
        float floor = 0;   // the floor of the cell it faces into
        int gi = 0, gk = 0;
        bool west = false;
        int text = 0;
    };
    struct NoteReading {
        float t = 0;          // s left on screen; 0 when none is shown
        int level = 0, text = 0;
        float x = 0, z = 0;   // the note's position, for NOTE_LEAVE
    } reading;
    bool noteNear = false;              // a note is in reach of the use key
    bool noteNearRead = false;          // ...and it has been read this visit
    std::unordered_set<uint64_t> notesSeen;   // edges read this visit (noteKey)
    unsigned noteEntry = ~0u;           // the levelEntries notesSeen was cleared for
    // A light switch (Sim::switchAt): its plate's centre on the wall face.
    struct LightSwitch {
        Vec3 pos;      // the plate's centre on the wall face
        Vec3 normal;   // out of the face
        float floor = 0;   // the floor of the cell it faces into
        int gi = 0, gk = 0;   // its edge
        bool west = false;
        int ci = 0, ck = 0;   // the cell it faces into
    };
    // A switch that is off, and the fittings it turned off (on its storey).
    struct SwitchOff {
        uint64_t key = 0;   // switchKey
        std::vector<World::FittingRef> fittings;
    };
    std::vector<SwitchOff> switchesOff;
    // A fitting just shot out, for the falling glass (sceneDraws): the lens
    // centre, the floor under it, its age in s and its storey.
    struct LightBurst { Vec3 pos; float floorY = 0, t = 0; int storey = 0; uint32_t seed = 0; };
    std::vector<LightBurst> lightBursts;
    unsigned shotNoteEntry = ~0u;       // the levelEntries the first shot-out light was noted in
    // District landmarks (landmarks.cpp; docs/level-generation.md, slice 3):
    // each district's machine, heard across the district and covering
    // footsteps close to it.
    static constexpr float LANDMARK_SCAN_GAP = 0.25f;   // s between scans of the chunks round the player
    static constexpr float LANDMARK_HEAR = 56.0f;       // m: heard out to here, (1 - d / 56)^2
    static constexpr float LANDMARK_THROUGH = 0.45f;    // the level with no line of sight at the last scan
    static constexpr float LANDMARK_DRAW = 30.0f;       // m: sceneDraws animates machines within this
    static constexpr float LANDMARK_MASK_R = 7.0f;      // m: inside this, its noise covers footsteps
    // The footstep radius inside LANDMARK_MASK_R, by District: the clock is
    // quiet and covers nothing; the generator covers most.
    static constexpr float LANDMARK_MASK[4] = { 0.75f, 1.0f, 0.6f, 0.5f };
    static constexpr float LANDMARK_NEAR = 4.0f;        // m: the HUD names the machine inside this
    struct Landmark {
        float x = 0, z = 0, floorY = 0;   // the cell's centre and floor
        float yaw = 0;                    // its turn, radians (PROP_TURN)
        District kind = District::Offices;
        int gi = 0, gk = 0;
    };
    std::vector<Landmark> landmarks;    // within two chunks, on this storey, nearest first
    float landmarkScanT = 0;            // s to the next scan
    float landmarkSoundT = 0;           // s to its next sound
    int landmarkPlays = 0;              // sounds played since arrival: picks each one's variant and gap
    float landmarkDist = 1e9f;          // m to the nearest, this tick
    bool landmarkSeen = false;          // line of sight to the nearest at the last scan
    unsigned landmarkEntry = ~0u;       // the levelEntries the scan was reset for
    uint32_t districtHere = 0;          // World::districtId under the player; 0 off the district levels
    int districtStorey = 0;
    unsigned switchEntry = ~0u;         // the levelEntries switchesOff was cleared for
    bool switchNear = false;            // a switch is in reach of the use key
    bool switchNearOff = false;         // ...and it is off
    float switchNoiseT = 0, switchNoiseX = 0, switchNoiseZ = 0;
    float switchHeardT = 0;             // s left of "a switch clicked" (the Smiler's)
    struct SmilerSwitch {
        bool active = false;   // walking to `sw`
        LightSwitch sw;
        float t = 0;           // s since it set out
        float cd = 0;          // s until it may look again
    } smilerSwitch;
    // Separate RNG for distant sounds, so they do not shift grng (blackouts,
    // spawns).
    double nextDistant = 0;
    // The theater's film (Sim::updateFilm): the level of the shot showing in
    // the auditorium the player stands in, or -1 outside one.
    float filmLevel = -1;
    int filmShotIndex = 0;           // the shot showing there (FilmShot::index)
    float audienceT = 0;             // s the player has stood in this dark shot
    int shushedShot = -1;            // the dark shot the audience last shushed in
    float shushT = 0;                // s left of the shush's noise and HUD line
    Rng distantRng{1};
    // LEVEL FUN's music stops for MUSIC_STOP_MIN..+SPAN s every
    // MUSIC_PLAY_MIN..+SPAN s. Moving faster than MUSIC_STILL m/s while it is
    // stopped, after MUSIC_GRACE s, calls the Partygoer. Its own stream, so it
    // does not shift grng.
    struct PartyMusic {
        bool playing = true;
        float next = 0;      // s until it stops or starts again
        float stopped = 0;   // s since it stopped
        bool heard = false;  // the Partygoer was called in this stop
        float heardT = 0;    // s the "it heard you" line shows
    } music;
    Rng musicRng{1};
    enum class SlotPrize : uint8_t { None, Small, Can, Jackpot };
    struct SlotSpin {
        float t = 0;          // s left of the reels turning
        float x = 0, z = 0;   // the machine's cell centre, where the noise comes from
        SlotPrize prize = SlotPrize::None;
        float bellsT = 0;     // s left of a jackpot's bells
    } slotSpin;
    // Level 94's clock, s into the day, and whether it is night (the middle
    // of dusk to the middle of dawn, when the Animation is out).
    struct Sky {
        float t = 0;
        bool night = false;
    } sky;
    // Where the Animation was drawn at its last stop-motion frame.
    struct StopPose {
        float x = 0, z = 0, y = 0, gait = 0;
        float t = 0;   // s since that frame
        uint32_t frame = 0;   // poses taken: the hash of the jitter
    } stopPose;
    float knockT = 0;                // s to the Animation's next knock on a house
    float knockedT = 0;              // s since it last knocked, for the HUD
    float siegeT = 0, rattleT = 0;   // the siege's clock, and s to its next rattle
    // Houses the Animation has broken into tonight (by houseKey), each with
    // where the glass fell and the storey it fell on, for the scene.
    struct BrokenHouse { uint64_t key; float x, z, y; int storey; };
    std::vector<BrokenHouse> brokenHouses;
    unsigned siegeEntry = ~0u;
    bool inBrokenHouse = false;      // the player is in a house the Animation has broken into, for the HUD
    uint64_t houseKey(float x, float z);         // the Level 94 house at (x, z), or 0 out of doors
    bool houseBroken(uint64_t key) const;
    bool shutOut(float x, float z);              // indoors, in a house still whole: the Animation waits outside
    void updateSiege(float dt);
    float sleepT = 0;                // s into falling asleep; 0 awake
    float wakeT = 0;                 // s of waking up left, for the HUD's fade back in
    bool bedNear = false;            // a bed is in reach of the use key, for the HUD
    // Level 94's almond water trucks, by their cab's cell: each gives one can
    // a visit. truckNear: one with a can left is in reach, for the HUD.
    std::unordered_set<uint64_t> trucksServed;
    bool truckNear = false;
    bool sheltered = false;          // Level 94: inside a house, where the Animation cannot find you
    Rng slotRng{1};                  // its own stream, so the casino does not shift grng
    bool slotNear = false;           // a slot machine is in reach of the use key, for the HUD
    // Blackjack at a card table (Sim::updateCards, casino.cpp). The use key
    // within CARDS_REACH m of a PROP_CARD_TABLE cell's centre deals a hand for
    // CARDS_BET doubloon: two cards each, one of the dealer's face down. The
    // use key again takes a card; the jump key stands, as does stepping
    // CARDS_LEAVE m from the table. Over 21 loses at once. Standing, the
    // dealer draws to 17 or more (aces count 11 where that does not bust).
    // A win returns 2, a push 1, a two-card 21 3 (unless the dealer has one
    // too: a push). Cards are drawn from an endless shoe (13 ranks, equal
    // odds) out of cardRng, reseeded each level entry, so grng is not moved.
    // Unlike the slots, a hand makes no noise.
    static constexpr float CARDS_REACH = 1.6f, CARDS_LEAVE = 2.4f, CARDS_SHOW = 3.0f;
    static constexpr int CARDS_BET = 1, CARDS_MAX = 11;
    enum class CardResult : uint8_t { None, Win, Push, Lose, Bust, Blackjack };
    struct CardHand {
        bool active = false;          // a hand is being played
        int a = 0, b = 0;             // its table's cell
        uint8_t you[CARDS_MAX] = {}, dealer[CARDS_MAX] = {};   // ranks 1..13
        int nYou = 0, nDealer = 0;
        bool revealed = false;        // the dealer's second card is face up
        CardResult result = CardResult::None;
        float showT = 0;              // s the result stays on the HUD and the table
    };
    CardHand cards;
    Rng cardRng{1};
    unsigned cardsEntry = ~0u;        // the levelEntries cardRng was seeded for
    bool cardsNear = false;           // a card table with no hand running is in reach, for the HUD
    bool cardTableInReach(int &a, int &b);
    void dealCards(int a, int b);
    void hitCards();
    void standCards();
    void updateCards(const InputFrame &in, float dt);
    static int handValue(const uint8_t *ranks, int n);
    // A card table runs one game (World::tableGame): blackjack (above), three
    // card poker or roulette, a third each.
    //
    // Three card poker (Sim::dealPoker, playPoker, foldPoker). The use key at
    // a poker table antes POKER_ANTE (it needs POKER_ANTE + POKER_PLAY in
    // hand) and deals three cards each from one 52-card deck; the dealer's
    // are face down. The use key again plays (POKER_PLAY more) and shows; the
    // jump key or stepping CARDS_LEAVE m away folds and loses the ante. The
    // dealer qualifies with a queen high or better. Not qualifying: the ante
    // pays 1 to 1 and the play bet comes back. Qualifying: the better hand
    // wins both bets at 1 to 1, a tie returns both. Whatever the dealer has,
    // a straight pays an ante bonus of 1, three of a kind 4, a straight flush
    // 5. Hands rank straight flush, three of a kind, straight, flush, pair,
    // high card (in three cards a straight is rarer than a flush). A card is
    // 0..51: rank c % 13 + 1 (1 the ace), suit c / 13.
    static constexpr int POKER_ANTE = 1, POKER_PLAY = 1;
    enum class PokerResult : uint8_t { None, Fold, NoQualify, Win, Push, Lose };
    struct PokerHand {
        bool active = false;
        int a = 0, b = 0;
        uint8_t you[3] = {}, dealer[3] = {};
        bool revealed = false;
        PokerResult result = PokerResult::None;
        int bonus = 0;                // ante bonus paid, doubloons
        float showT = 0;
    };
    PokerHand poker;
    bool pokerNear = false;           // a poker table with no hand running is in reach, for the HUD
    void dealPoker(int a, int b);
    void playPoker();
    void foldPoker();
    // A three-card hand's class (5 straight flush, 4 trips, 3 straight, 2
    // flush, 1 pair, 0 high card) and its ranks for breaking ties, best first,
    // aces high except in A-2-3.
    static int pokerRank(const uint8_t *cards, int tiebreak[3]);
    static int comparePoker(const uint8_t *a, const uint8_t *b);   // >0 if a wins
    //
    // Roulette (Sim::betRoulette, updateRoulette). The use key at a roulette
    // table bets ROULETTE_BET doubloon on red, with crouch held on black (as
    // crouch and the use key lock a door). The ball is drawn from cardRng at
    // once: 0..36, one zero, so red or black wins 18 in 37. The wheel turns
    // for ROULETTE_SPIN s, a ROULETTE_NOISE m noise at the table, then a win
    // returns 2. ROULETTE_ORDER is the European wheel's pocket order, which
    // port/draw.cpp lays the pockets out by.
    static constexpr int ROULETTE_BET = 1;
    static constexpr float ROULETTE_SPIN = 7.0f, ROULETTE_NOISE = 12.0f;
    static constexpr int ROULETTE_ORDER[37] = { 0, 32, 15, 19, 4, 21, 2, 25, 17, 34, 6, 27, 13, 36, 11, 30, 8, 23, 10,
                                                5, 24, 16, 33, 1, 20, 14, 31, 9, 22, 18, 29, 7, 28, 12, 35, 3, 26 };
    static bool rouletteRed(int n);
    struct RouletteSpin {
        bool spinning = false;
        int a = 0, b = 0;
        bool onBlack = false;
        int result = -1;              // the pocket the ball lands in
        float t = 0;                  // s into the spin
        float showT = 0;              // s the result stays on the HUD
        bool won = false;
    };
    RouletteSpin wheel;
    bool wheelNear = false;           // a roulette table with no spin running is in reach, for the HUD
    void betRoulette(int a, int b, bool black);
    float boostT = 0;                // s of almond-water speed left
    float sanity = 1.0f;
    int sanityStage = 0;             // deepest threshold crossed, so each warning fires once
    double nextHeartbeat = 0;
    float slide = 0;                 // how far into the terminal slide, 0..1
    double nextShift = 0;            // when a wall next shifts
    float migraine = 0;              // builds under Level 0's tubes, outlasts leaving it
    bool migraineWarned = false;
    int visits[NLEVELS] = { 0 };     // entries to each level this descent
    double runStart = 0;
    bool inMenu = false;             // title screen up: the run waits for `begin`
    bool paused = false;
    double pausedAt = 0;

    // Level 0's Manila Room. manilaNear while one is in the loaded chunks
    // around the player, inManila while the player is inside it.
    bool manilaNear = false, inManila = false, manilaSeen = false, notesRead = false;
    float manilaX = 0, manilaZ = 0;
    int notePage = 0;
    // Level 1's supply crates stand where a hash of the cell and an epoch puts
    // them; the epoch moves on when a blackout ends.
    uint32_t crateEpoch = 0;
    // Level 1's lifts (lift.cpp; core's liftDoor places them). The use key
    // within LIFT_REACH m of a lift's doors calls it; it arrives LIFT_WAIT s
    // later with a chime that is a LIFT_NOISE m noise for LIFT_NOISE_TIME s.
    // If the player is then within LIFT_STAY m of the doors they ride it: the
    // screen goes dark for LIFT_RIDE s and they step out of another lift
    // LIFT_MIN..LIFT_MAX cells away, facing out. The hunter loses them and
    // returns no sooner than LIFT_LOSE s later, whether it was out or not.
    static constexpr float LIFT_REACH = 1.6f;
    static constexpr float LIFT_WAIT = 5.0f;
    static constexpr float LIFT_STAY = 2.4f;
    static constexpr float LIFT_RIDE = 3.0f;
    static constexpr float LIFT_NOISE = 22.0f;
    static constexpr float LIFT_NOISE_TIME = 1.2f;
    static constexpr float LIFT_LOSE = 20.0f;
    static constexpr int LIFT_MIN = 20;
    static constexpr int LIFT_MAX = 50;
    enum class LiftState : uint8_t { Idle, Called, Riding };
    struct Lift {
        LiftState state = LiftState::Idle;
        float t = 0;          // s to arrival (Called) or to the doors opening at the far end (Riding)
        LiftDoor door{};      // the one called
        LiftDoor dest{};      // where a ride comes out
    } lift;
    unsigned liftEntry = ~0u;
    bool liftNear = false;            // a lift's call button is in reach of the use key, for the HUD
    float liftMissedT = 0;            // s the HUD says it came and went
    float liftNoiseT = 0, liftNoiseX = 0, liftNoiseZ = 0;
    bool liftInReach();
    void callLift();
    bool findLiftDest(LiftDoor &out);
    void updateLift(float dt, double now);

    // Duct grilles at the foot of walls on Levels 0 and 1 (vents.cpp; core's
    // wallVent places them). Crouched past VENT_CROUCH, the use key within
    // VENT_REACH m of a grille's front crawls to the nearest other grille
    // VENT_MIN..VENT_MAX m away on the same storey: the screen is dark for
    // VENT_ENTER s plus the distance at VENT_CRAWL m/s, and the player comes
    // out VENT_OUT m in front of the other grille, facing out of it. While
    // crawling the player is hidden, makes no footstep noise, and the
    // hunter's find does not apply. Lifting a grille and pushing one out is a
    // VENT_GRATE_NOISE m noise at it for VENT_GRATE_TIME s. The thumps in the
    // duct, every VENT_THUMP_GAP s, are sound only: as a noise at their point
    // along the duct (tried at 3.5, 6 and 9 m) a hunter that heard the first
    // one followed the duct, and with him starting 6 m off was within 2.3 m
    // of the far grille in 5 of 18 crawls. No grille in range: the duct is
    // blocked.
    static constexpr float VENT_REACH = 1.2f, VENT_OUT = 0.5f, VENT_CROUCH = 0.5f;
    static constexpr float VENT_MIN = 6.0f, VENT_MAX = 20.0f;
    static constexpr float VENT_CRAWL = 1.8f, VENT_ENTER = 0.8f;
    static constexpr float VENT_THUMP_GAP = 0.5f;
    static constexpr float VENT_GRATE_NOISE = 10.0f, VENT_GRATE_TIME = 0.5f;
    struct VentCrawl {
        bool crawling = false;
        WallPhone from{}, to{};   // the grille crawled into, and the one crawled out of
        float len = 0;            // m between them
        float t = 0;              // s left
        float total = 0;          // s the crawl takes
        float thumpT = 0;
        int thumps = 0;
    } vent;
    unsigned ventEntry = ~0u;
    bool ventNear = false;            // a grille in reach of the use key, for the HUD
    float ventNoiseT = 0, ventNoiseX = 0, ventNoiseZ = 0;   // a grille lifted or pushed out
    bool ventInReach(WallPhone &out);
    bool findVentDest(const WallPhone &from, WallPhone &out);
    void enterVent(const WallPhone &from);
    void updateVents(float dt);
    std::unordered_set<uint64_t> cratesOpened;   // this epoch's, by cell
    bool crateWasDark = false;

    // ---- carried and collected
    int almond = 0, coins = 0, tapes = 0, keys = 0;
    std::unordered_set<uint64_t> taken;   // world pickups already collected, this level
    std::vector<Vec3> coinsWorld;      // doubloons spilled on the floor
    // A doubloon tossed with empty hands (Sim::tossCoin), in flight until it
    // comes to rest, then one of coinsWorld.
    struct TossedCoin { float x = 0, y = 0, z = 0, vx = 0, vy = 0, vz = 0; };
    std::vector<TossedCoin> coinsFlying;
    float tossCd = 0;                  // s before the next toss
    float coinNoiseT = 0;              // s left of the noise of a doubloon landing
    float coinNoiseX = 0, coinNoiseZ = 0;
    // Empty cans: carried, and set down on this level (Sim::updateCans).
    // y is the floor in its storey's frame; tipped once knocked over, when it
    // slides at (vx, vz) and turns at spin rad/s until it stops.
    struct SetCan { float x = 0, y = 0, z = 0, vx = 0, vz = 0, yaw = 0, spin = 0; int storey = 0; bool tipped = false; };
    int emptyCans = 0;
    std::vector<SetCan> cans;
    float canNoiseT = 0, canNoiseX = 0, canNoiseZ = 0;   // the player knocked one over
    float canAlarmT = 0, canAlarmX = 0, canAlarmZ = 0;   // something else did
    bool canNear = false;            // a can at rest within reach of the feet, for the HUD
    bool canAlarmWay(float &dist, int &eighth) const;
    std::vector<ChalkMark> chalk[NLEVELS];   // per level, cleared by beginDescent
    bool chalkSeeded[NLEVELS]{};
    bool chalkSeedPending = false;        // place the level's two pre-placed marks next tick, once px/pz are set
    std::unordered_set<uint64_t> poppedBalloons, poppedTableBunches;
    struct Confetti { Vec3 pos, vel; float life; uint8_t colour; };   // colour: index into the party palette
    std::vector<Confetti> confetti;
    // LEVEL FUN's presents (presents.cpp): a wrapped box beside one party table
    // in PRESENT_ODDS (Sim::presentAt). The use key within PRESENT_REACH of the
    // table's centre opens it. What is inside is hashed from the cell with
    // pickupSalt, so it is fixed for the visit: doubloons, a flare, almond
    // water, batteries or a tape, or one in six a jack-in-the-box that is a
    // PRESENT_NOISE m noise for PRESENT_NOISE_TIME s and calls the Partygoer
    // (callHunter). Opened presents are kept per visit (`presentsOpened`,
    // reset when levelEntries changes).
    static constexpr uint32_t PRESENT_ODDS = 3;
    static constexpr float PRESENT_REACH = 1.5f;
    static constexpr float PRESENT_NOISE = 30.0f;
    static constexpr float PRESENT_NOISE_TIME = 1.5f;
    enum class Gift : uint8_t { Doubloons, Flare, Almond, Battery, Tape, Jack };
    struct Present {
        Vec3 pos;           // the centre of the box's base, on the floor beside the table
        float hw, hh;       // half its width and its height, m
        uint8_t colour;     // paper, an index into the party palette; the ribbon is the next one
        Gift gift;
        int amount;         // doubloons in it, for Gift::Doubloons: 2-4
    };
    bool presentAt(int a, int b, Present &out);
    std::unordered_set<uint64_t> presentsOpened;
    unsigned presentEntry = ~0u;
    bool presentNear = false;          // one is in reach of the use key, for the HUD
    float presentNoiseT = 0, presentNoiseX = 0, presentNoiseZ = 0;
    bool presentInReach(int &a, int &b);
    void openPresent(int a, int b);
    void updatePresents(float dt);
    // Level 0's mantraps (traps.cpp): one open floor cell in TRAP_ODDS holds a
    // steel jaw trap (Sim::trapAt), placed off the cell's centre. Feet within
    // TRAP_R of an armed one spring it: TRAP_HIT of health, held for
    // TRAP_HOLD s (each jump press takes TRAP_PRY off), and a TRAP_NOISE m
    // noise for TRAP_NOISE_TIME s. The hunter's feet within TRAP_HUNTER_R
    // spring one and hold him for TRAP_PIN s. Crouched past LOCK_CROUCH, the
    // use key within TRAP_REACH springs one safely (TRAP_SPRUNG_NOISE m). A
    // tossed doubloon within TRAP_COIN_R springs it at TRAP_NOISE. Sprung
    // traps are kept per visit and storey (`trapsSprung`).
    static constexpr uint32_t TRAP_ODDS = 150;
    static constexpr float TRAP_R = 0.26f, TRAP_HUNTER_R = 0.32f, TRAP_COIN_R = 0.35f, TRAP_REACH = 1.2f;
    static constexpr float TRAP_HIT = 0.2f, TRAP_HOLD = 3.0f, TRAP_PRY = 0.3f, TRAP_PIN = 4.0f;
    static constexpr float TRAP_NOISE = 24.0f, TRAP_SPRUNG_NOISE = 8.0f, TRAP_NOISE_TIME = 0.6f;
    std::unordered_set<uint64_t> trapsSprung;
    unsigned trapEntry = ~0u;
    bool trapClear = false;            // spring the traps round the arrival spot next tick
    bool trapReachable = false;        // an armed trap in reach of the use key, for the HUD
    float trapHeldT = 0, trapHoldX = 0, trapHoldZ = 0;   // the player's foot in a trap
    float hunterTrapT = 0, hunterTrapX = 0, hunterTrapZ = 0;   // the hunter's
    float trapNoise = 0, trapNoiseT = 0, trapNoiseX = 0, trapNoiseZ = 0;
    bool trapAt(int a, int b, Vec3 &pos);
    bool trapArmed(int a, int b, Vec3 &pos);
    bool trapNear(float x, float z, float r, int &a, int &b, Vec3 &pos);
    bool trapInReach(int &a, int &b, Vec3 &pos);
    void springTrap(int a, int b, const Vec3 &pos, float noise, float volume);
    bool disarmTrap();
    void updateTraps(const InputFrame &in, float dt, double now);
    void trapHunter(float dt);
    // Moth swarms on the Smiler's levels (moths.cpp). One working fitting in
    // mothOdds() has a swarm under it (Sim::mothSwarmAt). It rests while the
    // light is on. Within MOTH_DISTURB m, moving faster than MOTH_CALM m/s, or
    // with the flashlight on within MOTH_LAMP_R m and pointed within
    // MOTH_LAMP_COS of it, disturbs it (in a blackout, a lit flashlight within
    // MOTH_LAMP_R does, whatever it points at, and nothing else). A disturbed
    // swarm flies at the player's head at MOTH_SPEED m/s for up to
    // MOTH_CHASE s, bites for MOTH_HIT within MOTH_BITE_R, and is a
    // MOTH_NOISE m noise. It gives up after MOTH_LOSE s with no line of sight
    // (a shut door, a corner), when the chase runs out, or for a burning flare
    // within MOTH_FLARE_R, which it circles until it is out. Then it flies
    // home and rests MOTH_REST s before it can be disturbed again. No rng.
    static constexpr float MOTH_AREA = 600.0f;   // m2 of floor per swarm: mothOdds is this over ls^2
    static constexpr float MOTH_DISTURB = 2.4f, MOTH_CALM = 2.2f, MOTH_LAMP_R = 6.0f, MOTH_LAMP_COS = 0.94f;
    static constexpr float MOTH_SPEED = 4.6f, MOTH_CHASE = 7.0f, MOTH_LOSE = 1.5f, MOTH_FLARE_R = 12.0f;
    static constexpr float MOTH_BITE_R = 1.0f, MOTH_HIT = 0.06f, MOTH_NOISE = 12.0f, MOTH_REST = 15.0f;
    static constexpr float MOTH_HANG = 0.35f;        // m under the luminous plane a resting swarm hangs
    static constexpr float MOTH_HEAR = 7.0f;         // m: a resting swarm's flutter carries this far
    static constexpr float MOTH_BUZZ_GAP = 0.35f, MOTH_REST_BUZZ_GAP = 0.7f;
    enum class MothMode : uint8_t { Off, Chase, Flare, Home };
    struct MothFlight {
        MothMode mode = MothMode::Off;
        int gx = 0, gz = 0;            // the fitting it rests under
        Vec3 pos{}, home{};
        float t = 0, lostT = 0;        // chase time left; time without sight of the player
        int flare = -1;                // litFlares slot it circles
    };
    MothFlight moths;                  // the one swarm off its light
    std::vector<std::pair<uint64_t, float>> mothRestUntil;   // fittings whose swarm cannot be disturbed yet, and until when (mothClock)
    float mothClock = 0, mothBuzzT = 0;
    unsigned mothEntry = ~0u;
    bool mothsOnPlayer = false;        // a chasing swarm within 3 m, for the HUD
    bool mothsNear = false;            // a resting swarm the player is close to disturbing, for the HUD
    uint32_t mothOdds() const;
    bool mothSwarmAt(int gx, int gz, Vec3 &home);
    void stirMoths(int gx, int gz, const Vec3 &home);
    bool mothRestingAt(int gx, int gz) const;
    void updateMoths(float dt, double now);

    // Security cameras in the casino (Sim::cameraAt, cameras.cpp). A working
    // fitting (no gap, not dead) whose hash with pickupSalt is 0 mod CAM_ODDS
    // has a dome camera at the centre of the cell to its +x +z, CAM_DROP m
    // under that cell's ceiling, when the cell has floor, no pillar, and the
    // fitting's ceiling. It sweeps CAM_SWEEP rad either side of a hashed facing
    // (one of eight) over CAM_PERIOD s on camClock, with a hashed phase. It
    // sees the player within CAM_RANGE m (CAM_CROUCH_RANGE crouched past
    // CAM_CROUCH), within CAM_HALF_COS of its facing in the horizontal plane,
    // within CAM_FLOOR m of its floor, not hidden, in line of sight, and lit:
    // lightAt at CAM_LIT or more, or the flashlight or a cigarette lit. It
    // has no power in a blackout (blackoutCur < 0.5). While any camera sees
    // the player camWatch rises at 1/s; otherwise it falls at 0.5/s. At
    // CAM_SPOT the power is cut for CAM_CUT s (a breaker's blackout: powerCut,
    // so the use key at a panel ends it, and nextBlackout is pushed to
    // BREAKER_AFTER after it), callHunter runs, and every camera rests
    // CAM_REST s. A shot (target 5, a CAM_BOX m box) breaks one for the visit.
    // No rng: grng is not moved.
    static constexpr uint32_t CAM_ODDS = 3;
    static constexpr float CAM_DROP = 0.14f, CAM_BOX = 0.16f;
    static constexpr float CAM_SWEEP = 0.9f, CAM_PERIOD = 9.0f;
    static constexpr float CAM_RANGE = 11.0f, CAM_CROUCH_RANGE = 6.5f, CAM_CROUCH = 0.5f;
    static constexpr float CAM_HALF_COS = 0.85f, CAM_FLOOR = 1.5f, CAM_LIT = 0.25f;
    static constexpr float CAM_SPOT = 1.6f, CAM_CUT = 20.0f, CAM_REST = 45.0f;
    static constexpr float CAM_LIST_R = 26.0f, CAM_SCAN_GAP = 0.25f;   // m and s: the cameras kept in `cams`
    struct SecurityCam {
        int gx = 0, gz = 0;            // the fitting it hangs beside
        Vec3 pos{};                    // the dome's centre
        float floor = 0;               // the floor under it
        float yaw = 0;                 // where it points now, radians, +x toward +z
        bool broken = false;
        bool seeing = false;           // it sees the player this tick
    };
    std::vector<SecurityCam> cams;     // the cameras within CAM_LIST_R, refreshed every CAM_SCAN_GAP
    std::unordered_set<uint64_t> camsBroken;   // fittings whose camera was shot this visit (cellKey2)
    float camClock = 0, camScanT = 0;
    float camWatch = 0;                // s of being seen; CAM_SPOT cuts the power
    float camRestUntil = 0;            // camClock before which no camera watches
    unsigned camEntry = ~0u;           // the levelEntries the cameras were reset for
    bool cameraAt(int gx, int gz, SecurityCam &out);
    float cameraYaw(int gx, int gz) const;
    void updateCameras(float dt, double now);
    void bulletHitsCamera(int index);
    bool rayHitsFitting(const Ray3 &ray, float &nearest, Vec3 &normal, World::FittingRef &hit);
    void bulletHitsFitting(const World::FittingRef &f);

    // ---- tallies and what the HUD shows
    int deathCount = 0, escapeCount = 0, killCount = 0, winCount = 0;
    int deepest = 0;                 // deepest level this descent
    Records best;
    const char *deathBy = "";
    const char *deathTitle = "YOU DID NOT GET OUT";
    float deathTime = 0; int deathM = 0, deathLevel = 0, deathKills = 0;
    float winTime = 0; int winM = 0, winKills = 0;
    // Overlay timers, seconds left.
    float deathT = 0, escapeT = 0, killT = 0, fellT = 0, winT = 0;
    float closeCallT = 0, tapeFoundT = 0, revolverFoundT = 0, cigsFoundT = 0, sanityWarnT = 0;
    float noteT = 0, manilaCardT = 0, deckNoteT = 0;
    const char *tapeLine = "";       // the recovered tape's line
    const char *sanityLine = "";     // the last sanity (or migraine) warning
    const char *deckNote = "";       // one-line notes: the deck, keys, crates, a new floor
    // The note's length when set, and what was left and shown after the last
    // tick's countdown (updateTapeDeck), so the HUD fades each note in.
    float deckNoteLen = 0, deckNoteLeft = 0;
    const char *deckNoteShown = "";
    // The doorway the use key would shut or open, found each tick (findDoor),
    // for the HUD's hint.
    // locked: a shut door the player locked with a key (World::lockedDoors).
    struct DoorReach { bool ok = false; int i = 0, k = 0; bool west = false, shut = false, locked = false; };
    DoorReach doorReach;
    bool bracing = false;            // holding doorReach's shut door (BRACE_COST)
    double stepNow = 0;              // the clock step() was given, for rules called without it
    float shoveT = 0;                // s since the hunter's last shove on a held door; large: none
    float doorNoiseT = 0;            // s left of the noise of a door shut or opened

    // ---- the tick. step() runs the updates below in this order; each may
    // rely on the ones before it (a shot lands before the hunter reacts).
    void step(const InputFrame &in, float dt, double now);
    // Title screen: the camera drifts and the sim is paused. menuDrift runs
    // before the platform streams chunks, menuBegin after.
    void menuDrift(float dt, double now);
    void menuBegin(const InputFrame &in, double now);
    void setPaused(bool on, double now);

    void updateFlashlight(const InputFrame &in, float dt);
    void updateTorchStutter(float dt);
    void updateLook(const InputFrame &in);
    void updateMovement(const InputFrame &in, float dt, double now);
    // Footstep clip: LevelRules::footing for the level, or wood inside the
    // Manila Room.
    Sfx stepSfx() const;
    // Plays LevelRules::distant's one-shot when nextDistant is due.
    void updateDistant(double now);
    void updatePartyMusic(float dt);
    void updateSky(float dt);
    float daylight() const;          // Level 94: 1 by day, NIGHT_LIGHT by night; 1 on other levels
    bool hasBlackouts() const { return level != 2 && level != MOTION; }
    bool hunterAsleep() const { return level == 2 || (level == MOTION && !sky.night); }
    void updateStopPose(float dt);
    bool bedInReach();
    bool truckInReach(int &cabI, int &cabK);   // the truck in reach of the use key, by its cab's cell
    void takeFromTruck(int cabI, int cabK);
    void trySleep();
    void updateSleep(float dt);
    void updateDevKeys(const DevKeys &dev, double now);
    void updateWeapons(const InputFrame &in, float dt, double now);
    void tossCoin();
    void updateTossedCoins(float dt);
    void updateCans(const InputFrame &in, float dt);
    void setCan();
    void knockCan(SetCan &c, float fromX, float fromZ, float dirX, float dirZ, bool byPlayer);
    void updateBullets(float dt);
    void updateFlare(const InputFrame &in, float dt, double now);
    void updateTapeDeck(const InputFrame &in, float dt, double now);
    void updateInteraction(const InputFrame &in);
    void updateDrink(float dt);
    void updateAmbience(float dt, double now);
    void updateManila(float dt, double now);
    void updateCrates(double now);
    void updateTiles(float dt, double now);   // Level 0's falling ceiling tiles
    bool dropTile();
    void updateEntity(float dt, double now, bool forceSpawn = false);
    void updateUsher(float dt, double now);
    void updateSlots(float dt);
    void updateExits(double now);
    bool exitInReach();   // an exit's doorway within EXIT_USE_REACH
    void updateTimers(float dt);
    void updateHealth(float dt);
    void updateBleeding(float dt);
    bool followBlood();              // the hunter takes up the trail; true if he found a newer drop

    // ---- movement pieces
    void updateSprint(bool requested, bool moving, bool crouched, float dt);
    bool updateSwimming(float dt, bool rise);
    void updateBreath(bool jumpHeld, float dt, double now);
    void updatePanting(float dt);   // exertion from sprinting, and the breaths it costs
    void updateSqueeze(bool held, float dt);
    void updateSoftFloor(float dt, double now);
    void updateGait(float spd, float speed, bool inWater, float dt);
    void updateHiding(float speed, float dt);
    void landFrom(float drop, double now);
    // Climb or drop a whole storey: the floating origin moves by one pitch,
    // and everything with a position moves with it (see World::storeyH).
    void changeStorey(int dir, double now);

    // ---- hands
    void updateAim(bool held, float dt);
    bool canReload() const;
    void fireBullet();
    void bulletHitsHunter();
    bool anyFlareLit() const;
    const FlareProj *nearestLitFlare(float x, float z) const;   // for warding: plain distance
    // How much of a fire reaches a floor point: burn left against distance.
    // The point light and the hiss both follow the fire with most presence.
    static float flarePresence(const FlareProj &f, float x, float z);
    const FlareProj *dominantFlare(float x, float z) const;
    bool flyFlare(FlareProj &f, float dt);   // false if it fell in water and went out
    void flyDeck(float dt);

    // ---- pickups and use
    static uint64_t cellKey2(int a, int b) { return ((uint64_t)(uint32_t)a << 32) | (uint32_t)b; }
    // A cell on the current storey. Storey 0 keys as cellKey2.
    uint64_t cellKey(int a, int b) const {
        return cellKey2(a, b) ^ ((uint64_t)(uint32_t)world.storey * 0x9E3779B97F4A7C15ULL);
    }
    // Salt for the loose-item hashes: seed, level, visit and storey.
    uint32_t pickupSalt() const;
    // The one item a cell holds, by fixed priority. Drawing and collecting
    // both come through here.
    Pickup pickupAt(int a, int b);
    bool bottleAt(int a, int b);
    // The surface height a carton stands on in this cell, or -1 for a prop with
    // no shelf. Matches the prop AABB tops in gatherCellAABBs.
    float bottleShelfY(int a, int b);
    Vec2 pickupSpot(int a, int b);
    bool backstageAt(int a, int b);          // behind an auditorium's screen (the theater)
    bool stageTapeAt(int a, int b);          // the tape in the middle of the walkway backstage
    bool coinAt(int a, int b);
    Pickup sunkenAt(int a, int b);           // loot on the floor of deep water (Level 2)
    bool batteryAt(int a, int b);
    bool tapeAt(int a, int b);
    bool revolverAt(int a, int b);
    bool hideSpotAt(int a, int b);            // furniture big enough to hide beside
    bool balloonAt(int a, int b, Vec3 &out);
    // A party table's balloon bunch: fills pos[]/colours[] (up to 4) and the
    // knot, returns the count. Drawing and aiming both come through here.
    int tableBalloonBunch(int a, int b, Vec3 *pos, uint8_t *colours, Vec3 &tie);
    bool popBalloonAt(Vec3 point);
    void collectPickups();
    void useWhatIsNear();
    void markChalk();
    bool crateAt(int a, int b);
    void openCrate(int a, int b);
    void buySnack();
    void markWayOut();               // chalk the way from the Manila Room to the nearest exit

    // ---- the place
    static float sanityDrain(int lv);   // meter-fraction per second
    bool updateSanity(float dt, bool blackout, double now);   // true if it ended the run
    void updatePhantom(float dt, double now);
    void updatePhone(float dt);
    bool ringAPhone();            // starts the nearest phone in range ringing
    void answerPhone();
    void searchForExit();         // PHONE_SEARCH_CHUNKS more chunks of the answered call's search
    void updateBreakers(float dt, double now);
    bool breakerInReach(float &bx, float &bz);   // the nearest panel the use key reaches
    void throwBreaker(float bx, float bz);
    void updateAtm(float dt);
    // The nearest ATM the use key reaches: its face point and what it sells.
    bool atmInReach(float &ax, float &az, AtmStock &stock);
    AtmStock atmStock(int gi, int gk, bool west);
    void useAtm(float ax, float az, AtmStock stock);
    static uint32_t noteRate(int lv);
    bool wallNoteAt(int gi, int gk, bool west, WallNote &out);
    bool noteInReach(WallNote &out);
    void readNote(const WallNote &n);
    void updateNotes(float dt);
    uint64_t noteKey(const WallNote &n) const { return cellKey(n.gi, n.gk) ^ (n.west ? 0xA24BAED4963EE407ULL : 0); }
    bool levelHasSwitches() const;
    static uint32_t switchOdds(int lv);
    bool switchAt(int gi, int gk, bool west, LightSwitch &out);
    void switchRoom(const LightSwitch &s, std::vector<World::FittingRef> &out);
    uint64_t switchKey(const LightSwitch &s) const { return cellKey(s.gi, s.gk) ^ (s.west ? 0x5BD1E9955BD1E995ULL : 0x27D4EB2F165667C5ULL); }
    bool switchIsOff(const LightSwitch &s) const;
    void flipSwitch(const LightSwitch &s, bool bySmiler);
    bool switchInReach(LightSwitch &out);
    void updateSwitches(float dt);
    void updateLandmarks(float dt);
    void scanLandmarks();
    // What the HUD says near a landmark, or "".
    const char *landmarkLine() const;
    // The Smiler's way round the light: replaces its target with a switch's
    // standing point while it walks to one (hunters.cpp, lights.cpp).
    bool smilerToSwitch(float &tx, float &tz, float dt, bool blocked, float bx, float bz);
    bool placePhantom();
    void updateRoomSound(bool blackout);
    bool shiftAWall();               // close one doorway the player cannot see
    void updateAudience(float dt, double now);   // the theater's audience in a dark shot
    void updateFilm(double now);     // the theater's film: filmLevel and the soundtrack
    bool clarkLevel() const { return HUNTER_OF[level] == Hunter::Clark; }
    // The Smiler keeps to the dark (Level 1, the theater, the casino): it
    // does not dim the lights near it, it will not step into a spot lit to
    // SMILER_LIGHT or more, and it cannot lunge at a player standing in one.
    // Caught in light for SMILER_BURN s (the tubes came back on), it goes and
    // returns SMILER_RETURN s later.
    bool smilerLevel() const { return level != POOLROOMS && hunter().shunsLight; }
    static constexpr float SMILER_LIGHT = 0.35f, SMILER_BURN = 0.6f, SMILER_RETURN = 8.0f;
    bool smilerBarred(float x, float z);   // a Smiler will not step to (x, z)
    const HunterProfile &hunter() const { return HUNTERS[(int)HUNTER_OF[level]]; }
    const char *hunterName() const { return hunter().name; }
    // On the last level the exits lead out, and the hunter guards one.
    bool wayOpen() const { return finalLevel(); }
    bool exitNear = false;   // on the last level, an exit in reach: walking through it escapes
    void spawnHunter();
    float lightAtPlayer();   // 0 dark .. 1 under a working fitting
    // The same at any point; `hunterDims` applies the hunter's dark area.
    float lightAt(float x, float z, bool hunterDims);
    bool inShadow() const {
        return ent.st != EState::Hidden && playerLight < SHADOW_LIT && flashCur < 0.5f && smoke.burnT <= 0;
    }
    void hunterWaypoint(float tx, float tz, float dt, bool throughShut);
    bool hunterStalk(float dt, bool watched);   // true if he moved
    bool stalkSuspicion(float dt, bool entVisible, bool guardSees, bool &lured);   // true: chase now
    void hunterLook(float dt);                  // walk to the spot he is looking at
    bool planAmbush();                          // a way round to the player's route ahead
    bool ambushStep(float dt);                  // follow it; true while it holds him
    void hunterGuard(float dt);                 // keep within GUARD_LEASH of the guard spot
    // Every noise this tick: where it is, how far it carries (m), and
    // whether it comes from the player's own body (own: at px, pz). force
    // marks the shot and a flare's strike, which loudestNoise takes over
    // anything before them in the list.
    struct Noise { float x, z, r; bool own, force; };
    struct NoiseList {
        static constexpr int MAX = 40;
        Noise n[MAX];
        int count = 0;
        void add(float x, float z, float r, bool own, bool force = false) {
            if (count < MAX) n[count++] = { x, z, r, own, force };
        }
    };
    void gatherNoises(NoiseList &out) const;
    float loudestNoise(float &x, float &z) const;   // how far the loudest noise carries, and where
    // The noise a listener at (lx, lz) hears best: inside its radius, the
    // largest 1 - d / r. False when none reaches it.
    bool heardNoise(float lx, float lz, Noise &out) const;
    // What the hunter perceives of the player, taken by senseHunter
    // (hunters.cpp) for where he stands. Every reader (the stalk, the guard,
    // the ambush's spring, the chase and Clark's pistol) reads it instead of
    // testing sight and hearing itself. senseNow retakes it if he has moved
    // since, so a tick that moves him (a stalk turning into a chase) still
    // reads the place he is at.
    struct HunterSense {
        float x = 0, z = 0;        // where he stood when it was taken
        float dist = 1e9f;         // m, hunter to player
        float facing = 1;          // the player's forward . unit direction to him
        bool los = false;          // World::lineOfSight between them
        // He can see the player at some range: line of sight, not hidden,
        // and not crouched past CROUCH_UNSEEN more than CROUCH_UNSEEN_M off.
        bool visible = false;
        bool dark = false;         // inShadow(): his sight is cut to darkSight
        float darkSight = 0;       // his profile's
        bool hears = false;        // heardNoise at his position
        Noise heard{};
        // Seen within `lit` m, or darkSight in shadow.
        bool sees(float lit) const { return visible && dist < (dark ? darkSight : lit); }
        // In the player's view: within VIEW_M, line of sight, and within
        // `cosMin` of their forward.
        bool inView(float cosMin) const { return los && dist < VIEW_M && facing > cosMin; }
    };
    HunterSense sense;
    void senseHunter();
    const HunterSense &senseNow();
    bool hunterChase(float dt, double now, float &fearT);   // true if it ended the run
    bool findDoor(DoorReach &d);            // the doorway in reach and in front, if any
    bool bodyInDoorway(int ci, int ck, bool west) const;   // anyone standing where its leaf swings
    // Shut or open doorReach; crouched with a key, shut it and lock it; at a
    // door the player locked, unlock it and take the key back.
    void useDoor();
    bool canLockDoor() const;   // the use key would lock doorReach now
    HunterSearch search;
    bool searching() const { return ent.st == EState::Chase && ent.lostT > SEARCH_OPEN; }
    bool inFront(float x, float z) const;          // within SEARCH_VIEW_COS of the way he faces
    void updateSearch(float dt);                   // what he has looked at since losing the player
    bool nextSearchSpot(Vec2 &spot);               // where he looks next
    float searchPace() const;                      // m/s, without contact
    bool hunterOpensDoor(float dt);              // true while he stands at a shut door, knocking on it
    void updateBracing(bool held);
    bool hunterAtDoor(const DoorReach &d) const;
    void hunterNotice(float x, float z);   // the hunter now knows the player is at (x, z)
    void spawnUsher(double now);
    void updateParrot(float dt);
    bool spawnParrot();
    void parrotRoam();
    bool parrotSees();
    void parrotSquawk(float rate);
    void bulletHitsParrot();
    void usherRoamTarget(double now);
    bool inUsherBeam();        // the player is lit by its torch and it can see them
    bool usherInReach() const;  // close enough to tip it (USHER_TIP_REACH)
    void tipUsher(double now);
    void usherWhistle();
    void callHunter();               // spawned if hidden, chasing the player either way
    bool slotInReach(int &a, int &b);   // the slot machine cell the use key would pull
    void pullSlot(int a, int b);
    bool cigsAt(int a, int b);
    bool weaponAvailable(int w) const;   // the wheel and the number keys skip what is not
    void updateSmoking(const InputFrame &in, float dt);
    void putOutCigarette();
    void growAsh(float burnS);      // burnS seconds of burning, as ash on the tip
    void lightCigarette();
    void dropAsh();
    void bulletHitsUsher();

    // ---- the run's shape
    void applyLevel(int lv, double now);
    void seedStrangerChalk();
    // A fresh descent from Level 0: new maze, gear and tallies reset. Records,
    // deaths and wins belong to the player and survive it.
    void beginDescent(double now);
    void startRun(double now);
    void winRun(double now);
    // End the run and return to the title. `title` is the card's headline.
    void dieRun(double now, const char *by, const char *title = "YOU DID NOT GET OUT");
    // A hit from something at (fromX, fromZ). True if it ended the run, in
    // which case beginDescent has already replaced the world.
    bool hurtPlayer(double now, float dmg, const char *by, float fromX, float fromZ);
    // The next blackout, or never. The draw happens either way, so grng stays
    // aligned with a normal run's.
    double blackoutIn(double now, double lead, double span);
    void bankRecords();              // raise `best` to this run's tallies
    LoopCue loopCue();
    void exitCue(float &level, float &pan);   // the nearest exit within EXIT_HEAR_M, as LoopCue::exit
    void scanExits();                          // finds it; run every EXIT_SCAN_GAP s from updateExits
    struct { bool found = false, los = false; float x = 0, z = 0; } nearExit;
    double nextExitScan = 0;

    // ---- audio out
    AudioEvent &audioEvent(AudioEvent::Kind kind);
    AudioEvent &play(Sfx sfx, int variant = 0);
    void stopVoice();
};
