#pragma once
// What a chunk holds besides its floorplan: furniture, fixtures on walls and
// ceilings, light fittings, and the openings in its walls. Core decides all of
// it from the seed; a renderer decides only how each thing looks. Positions are
// world metres in the storey's own frame (y = 0 is that storey's floor).
//
// Every list is in cell order, i outer and k inner, the order bakeChunk walks
// the cells. A renderer that emits each item where its old per-cell decision
// stood keeps its output order, which blending and depth ties depend on.
#include "world.h"
#include <cstdint>
#include <vector>

// How often the wall and ceiling fixtures turn up: one in N solid wall edges
// (each orientation hashed on its own) unless marked otherwise. Outlets are
// common on purpose: a thing of known size to judge a corridor by.
constexpr uint32_t OUTLET_RATE   = 5;
constexpr uint32_t OUTLET_BROKEN = 4;    // one outlet in this many has lost its cover
constexpr uint32_t SWITCH_RATE   = 23;
constexpr uint32_t GRILLE_RATE   = 27;
constexpr uint32_t EXITSIGN_RATE = 97;
constexpr uint32_t SPRINK_RATE   = 11;   // per ceiling cell
constexpr uint32_t DIFFUSER_RATE = 13;   // per ceiling cell
constexpr uint32_t CONDUIT_RUN   = 6;    // cells per conduit run, so runs are runs
// Wall scrawl: one in SCRAWL_RATE solid wall edges carries one of
// SCRAWL_PHRASES phrases. Must match makeScrawlTex's atlas (4 x 8), or walls
// show half of one phrase and half of another.
constexpr uint32_t SCRAWL_RATE = 40;
constexpr uint32_t SCRAWL_PHRASES = 32;

// A window's opening in its edge: WINDOW_LO to WINDOW_HI along it, from
// WINDOW_SILL to WINDOW_HEAD above the wall's base.
constexpr float WINDOW_LO = 0.45f, WINDOW_HI = 1.55f;
constexpr float WINDOW_SILL = 1.0f, WINDOW_HEAD = 2.1f;
// The luminous plane of a light fitting hangs this far below its ceiling. The
// shader's uLY and lightAtCPU use wallH - LIGHT_DROP.
constexpr float LIGHT_DROP = 0.12f;
// Half the side of a fitting's glowing square, in metres. The lighting treats
// the panel as this rectangle; the shader's PANEL_HALF is a GLSL copy, so
// change it with this or the light stops matching its fitting.
constexpr float PANEL_HALF = 0.62f;

struct PropPlacement {
    PropKind kind;
    uint8_t i, k;            // chunk-local cell
    int gi, gk;              // global cell
    float x, z;              // centre: the cell's, or a vending machine's from vendFootprint
    float floorY;            // the floor it stands on
    uint8_t turn;            // quarter turns (propRot & 3)
    float yaw;               // turn * PROP_TURN, radians
    bool againstWall;        // PROP_AGAINST_WALL: backed onto the solid wall behind it
    bool snack;              // a vending machine that sells snacks (World::snackAt)
    District landmark;       // PROP_LANDMARK: which district's machine (landmarkKind)
    uint32_t hash;           // per-piece variation: ih(gi, gk, sseed() ^ PROP_HASH_SALT)
    uint32_t hash2;          // a second stream: the party table's cloth and cups
};

enum class FixtureKind : uint8_t {
    Outlet, BrokenOutlet, Switch, Grille, ExitSign,   // on a wall face
    Diffuser, Sprinkler,                               // in a ceiling
    Conduit,        // a steel run along the top of a wall
    Scrawl,         // a phrase written on a wall
    LiftDoor,       // shut lift doors, indicator and call button (Level 1)
    Spall,          // concrete blown off a wall, rebar showing (Level 1)
    PillarSpall,    // the same on a column
    Pipe,           // a service pipe under the ceiling, one cell long (Level 1)
    Streamer,       // a crepe streamer sagging between two ceiling points (LEVEL FUN)
    ManilaRoom,     // the Manila Room's furnishings (Level 0)
    Auditorium,     // an auditorium's fittings: screen frame, curtains, aisle lights, booth port, exit signs (the theater)
    Poster,         // a backlit film poster on a corridor wall (the theater)
    House,          // a house storey's plank floor, outside trim and (on its top storey) pitched roof (Level 94)
    Phone,          // a wall telephone (Levels 0 and 1); the sim rings it (Sim::updatePhone)
    Breaker,        // a breaker panel (the levels with blackouts); the use key cuts or restores the power (Sim::throwBreaker)
    Atm,            // a cash machine set into a wall (every level); the use key banks or draws doubloons (Sim::useAtm)
    Vent,           // a duct grille at the foot of a wall (Levels 0 and 1); crouched, the use key crawls to another (Sim::enterVent)
};

// One fixture. What each field means depends on the kind:
//
// | kind                  | pos                                   | end            | w, h               | other |
// |-----------------------|---------------------------------------|----------------|--------------------|-------|
// | Outlet .. ExitSign    | centre, on the wall face              |                |                    | |
// | Diffuser, Sprinkler   | cell centre, on the ceiling           |                |                    | |
// | Conduit               | one end of its underside, on the face | the other end  |                    | |
// | Scrawl                | centre, on the face                   |                | half extents       | angle: tilt; variant: phrase; tone: tint 0-3 |
// | LiftDoor              | the face at the edge's start, floor   |                |                    | |
// | Spall, PillarSpall    | centre of the scar, on the face       |                | half extents       | seed: its shape |
// | Pipe                  | centre of one end                     | the other end  | w: radius          | tone: 1 rusted; variant: 1 collar |
// | Streamer              | one end, under the ceiling            | the other end  | h: its lowest y    | variant: party colour |
// | ManilaRoom            | room centre; y is its ceiling         |                |                    | seed |
// | Auditorium            | screen centre, on its face            |                |                    | variant: dir (World::auditorium has the rest) |
// | Poster                | centre, on the face                   |                | half extents       | seed: its colours and layout |
// | House                 | floor centre; y is its ceiling        |                | half extents, x z  | variant: 1 ridge along z; tone: 0 one storey, 1 the ground floor of two, 2 the upper floor (no door); normal: out of the door's wall; seed |
// | Phone                 | its back plate's centre, on the face  |                |                    | |
// | Breaker               | its back's centre, on the face        |                | h: conduit from its top to the ceiling | |
// | Atm                   | its back's centre, on the face        |                |                    | |
// | Vent                  | its back's centre, on the face        |                |                    | tone: 0 painted, 1 galvanised |
//
// `normal` points out of the face a fixture is on. A face is the wall's
// surface, WT off its centreline; decals stand off it by the renderer's own
// clearance.
struct Fixture {
    FixtureKind kind;
    int8_t i = -1, k = -1;   // chunk-local cell; -1 for one that belongs to the chunk
    Vec3 pos{}, end{}, normal{};   // zero where a kind leaves them unused
    float w = 0, h = 0, angle = 0;
    uint32_t seed = 0;
    uint8_t variant = 0, tone = 0;
};

// Why a fitting on the grid is not there.
enum class FittingGap : uint8_t {
    None,
    UnderOpening,   // its tray would overhang an opening to the storey above (occupancy bit 3)
    ManilaRoom,     // inside the Manila Room, which the chandelier lights (uRoomMask)
    Auditorium,     // over an auditorium, which its screen lights (uRoomMask)
    Unlit,          // a level with no fittings at all (Level 94): every tube is dead
    SwitchedOff,    // a wall switch has turned it off (World::lightsOff): drawn unlit
    Broken,         // shot out (World::lightsBroken): the frame without its lens, glass under it
};

// A light fitting on the level's grid (LevelRules::ls). The static state comes
// from the same tube hash as the shader's lightState() and lightAtCPU. Flicker,
// blackouts and the hunter's pool of dead light vary with time and stay in the
// renderer.
struct LightFitting {
    int gx, gz;              // grid index: centre at (g + 0.5) * ls
    Vec3 pos;                // centre of the luminous plane, ceilingY - LIGHT_DROP
    float ceilingY;          // the ceiling of the cell it is centred in
    FittingGap gap;
    bool turned;             // a Level 1 batten runs along x
    bool dead;               // hash below LevelRules::dead: never lit
    float output;            // 1 - vary * fract(hash * TUBE_OUTPUT_SPREAD): part output
    bool faulty;             // hash above 1 - LevelRules::faulty: stutters
    float stutterSeed;       // fract(hash * TUBE_STUTTER_SPREAD): when a faulty tube stutters (tubeStutter)
};

// ShutDoor: a doorway the player has shut, built as a locked door is.
enum class OpeningKind : uint8_t { Doorway, LockedDoor, Exit, Window, Rail, ShutDoor };

// An edge that is neither open floor nor plain wall. Along-edge values are
// world x for a north edge and world z for a west one.
struct Opening {
    OpeningKind kind;
    uint8_t i, k;            // the cell whose north (or west) edge this is
    bool west;
    float line;              // the wall's centreline: z of a north edge, x of a west edge
    float e0;                // where the edge starts; it runs to e0 + CELL
    float a0, a1;            // the opening: e0 + DOOR_LO .. DOOR_HI, or WINDOW_LO .. HI
    // The wall: from the lower floor either side to the higher ceiling. A rail's
    // base is the lower floor of the sides that have one.
    float base, top;
    float headY;             // underside of the header: base + DOOR_HEAD, or the window head
    float sillY;             // a window's sill: base + WINDOW_SILL
    float floorY;            // the floor of cell (i, k), under a threshold or a leaf
    // Doorway: the next edge along the line on the low (high) side is a doorway
    // too, so there is no jamb between them and the header runs on.
    bool joinLo = false, joinHi = false;
    // Exit: the wall past the high jamb is solid, so a leaf can stand open
    // against it; and its glyph, strokes between points 0-8 of a 3 x 3 lattice.
    bool leafRoom = false;
    uint8_t glyph[6] = {}, glyphLen = 0;
    // Rail: the cap's height over e0 and over e0 + CELL (RAIL_H above what you
    // stand on beside it, level round an opening, climbing beside a flight).
    float railTop0 = 0, railTop1 = 0;
    bool overVoid = false;   // holes both sides: the storey below draws it
    bool underside = false;  // one side is a hole, so its underside shows
    int8_t voidSide = 0;     // which face looks into the hole: +1 the +z (north edge) or -x (west edge) face
};

struct ChunkLayout {
    int cx = 0, cz = 0, storey = 0;
    std::vector<PropPlacement> props;
    std::vector<Fixture> fixtures;
    std::vector<LightFitting> fittings;
    std::vector<Opening> openings;

    struct Span {
        const Fixture *b, *e;
        const Fixture *begin() const { return b; }
        const Fixture *end() const { return e; }
    };
    // The fixtures of cell (i, k), in the order they were decided.
    Span fixturesIn(int i, int k) const;
    // The fixtures that belong to the chunk rather than to a cell.
    Span chunkFixtures() const;
    const PropPlacement *propIn(int i, int k) const;
    const Opening *opening(int i, int k, bool west) const;

    // Cell (i, k)'s fixtures are fixtures[first[i*CCELLS + k] .. first[i*CCELLS + k + 1]);
    // the chunk's own follow from first[CCELLS * CCELLS].
    uint16_t first[CCELLS * CCELLS + 1] = {};
    int16_t propAt[CCELLS][CCELLS];
    int16_t openN[CCELLS][CCELLS], openW[CCELLS][CCELLS];
};

// The layout of chunk (cx, cz) on storey w.qs, generating it and its
// neighbours as needed.
ChunkLayout chunkLayout(World &w, int cx, int cz);

// Whether a cell has a floor to fix trim and fittings above (not a hole, and not
// a flight, which buries the foot of its walls) and a ceiling (not open to the
// storey above). Always true on a level that is one floorplan.
bool cellHasFloor(World &w, int gi, int gk);
bool cellHasCeiling(World &w, int gi, int gk);

// Whether a solid wall edge carries nothing core puts on it: no wall fitting,
// scrawl, lift, spall, poster, phone, breaker panel or ATM. False for an edge
// that is not WALL_SOLID. For what the sim pins to a wall (Sim::wallNoteAt).
bool wallEdgeBare(World &w, int gi, int gk, bool west);

// A wall telephone: one solid wall edge in PHONE_RATE on a level whose decor
// has them, on the face bit 4 of the edge's hash picks, PHONE_Y above that
// side's floor at the edge's middle. Only where that side has floor and no
// prop, pillar or pool, and the edge has no other wall fitting, scrawl, lift
// or spall. The layout lists it as FixtureKind::Phone and the sim rings it,
// both through this function. Reads the chunk the edge is in and its
// neighbours, generating them as needed.
constexpr uint32_t PHONE_RATE = 100;
constexpr float PHONE_Y = 1.42f;
struct WallPhone {
    Vec3 pos;      // the back plate's centre on the wall face
    Vec3 normal;   // out of the face
    int ci, ck;    // the cell it faces into
};
bool wallPhone(World &w, int gi, int gk, bool west, WallPhone &out);
bool levelHasPhones(int level);

// A breaker panel: one solid wall edge in BREAKER_RATE on a level whose decor
// has them (Levels 0 and 1, LEVEL FUN, the theater and the casino: the levels
// with blackouts), or BREAKER_RATE_OPEN in the theater and the casino, which
// have fewer walls. BREAKER_Y above the floor of the side bit 4 of the edge's
// hash picks, 0.35 of the way along the edge. The same exclusions as a phone,
// plus a poster's edge, a phone's edge and an auditorium. The layout lists it
// as FixtureKind::Breaker and the sim finds it (Sim::breakerInReach), both
// through this function. `out` is a WallPhone because the fields are the same.
constexpr uint32_t BREAKER_RATE = 130, BREAKER_RATE_OPEN = 55;
constexpr float BREAKER_Y = 1.45f;
constexpr float BREAKER_HALF_W = 0.19f, BREAKER_HALF_H = 0.26f;   // the cabinet, metres
bool wallBreaker(World &w, int gi, int gk, bool west, WallPhone &out);
bool levelHasBreakers(int level);

// A cash machine (ATM): one solid wall edge in ATM_RATE[level], on every
// level, ATM_Y above the floor of the side bit 4 of the edge's hash picks,
// 0.65 of the way along the edge. The same exclusions as a breaker panel, plus
// a breaker's edge; on Level 94 only facing into a house, the only walls there
// that are not a house's outside. The layout lists it as FixtureKind::Atm and
// the sim finds it (Sim::atmInReach), both through this function. The rates
// are per level because the levels have very different numbers of walls: each
// gives about one ATM in two or three chunks (ATM_RATE in layout.cpp).
uint32_t atmRate(int level);
constexpr float ATM_Y = 1.15f;
constexpr float ATM_HALF_W = 0.34f, ATM_HALF_H = 0.56f;   // the surround, metres
bool wallAtm(World &w, int gi, int gk, bool west, WallPhone &out);

// A duct grille at the foot of a wall (Levels 0 and 1): one solid wall edge
// in VENT_RATE, at the middle of the edge, VENT_Y above the floor of the side
// bit 4 of the edge's hash picks. The same exclusions as an ATM, plus an
// ATM's edge. The layout lists it as FixtureKind::Vent and the sim pairs it
// with another for a crawl (Sim::ventInReach, findVentDest), both through
// this function.
constexpr uint32_t VENT_RATE = 36;
constexpr float VENT_Y = 0.34f;                            // the grille's centre over the floor, m
constexpr float VENT_HALF_W = 0.30f, VENT_HALF_H = 0.17f;  // the frame, m: its foot is 0.05 m over Level 0's skirting
bool wallVent(World &w, int gi, int gk, bool west, WallPhone &out);
bool levelHasVents(int level);

// The tube hash the shader's lhash() and lightAtCPU use, 0..1:
// fract(sin(gx * TUBE_HASH_X + gz * TUBE_HASH_Z) * TUBE_HASH_SCALE). A storey's
// offset so moves the fitting at (gx, gz) to (gx + so, gz + so * TUBE_STOREY_SKEW)
// before hashing; its part output is 1 - vary * fract(h * TUBE_OUTPUT_SPREAD), and
// its stutter seed fract(h * TUBE_STUTTER_SPREAD). worldFragmentShader() writes
// all five into the GLSL.
constexpr float TUBE_HASH_X = 127.1f;
constexpr float TUBE_HASH_Z = 311.7f;
constexpr float TUBE_HASH_SCALE = 43758.5453f;
constexpr float TUBE_STOREY_SKEW = 1.7f;
constexpr float TUBE_OUTPUT_SPREAD = 53.7f;
constexpr float TUBE_STUTTER_SPREAD = 97.31f;
// The fitting at grid index (gx, gz) on the storey World::qs reads, as
// chunkLayout lists it: the same gap, dead flag and output.
LightFitting fittingAt(World &w, int gx, int gz);

// Broken tube glass on the floor: under one dead fitting in GLASS_ODDS
// (GLASS_ODDS_DENSE on a grid under 8 m, Level 0's 4 m, which has four times
// the fittings), on
// the levels with wall and ceiling fittings, in the one of the four cells
// round its centre that the fitting's hash picks. Only on plain floor: no
// prop, pillar, pool, rotten patch, flight or hole. The floorplan carries it
// (FloorCell::glass) for the mesher, and the sim reads it here for the
// footfall (Sim::updateGait), so the two agree.
constexpr uint32_t GLASS_ODDS = 2, GLASS_ODDS_DENSE = 4;
bool floorGlass(World &w, int gi, int gk);
float tubeHash(float gx, float gz);
// Each storey's tubes fail in their own places: the tube hash is offset per
// storey, fract(s * STOREY_HASH_STEP) * STOREY_HASH_SPAN. Bounded, because the
// shader's sin() loses the hash at large arguments. Storey 0 is offset 0. The
// shader's storeyOffset() gets both numbers written in by worldFragmentShader().
constexpr float STOREY_HASH_STEP = 0.6180339f;
constexpr float STOREY_HASH_SPAN = 97.0f;
float storeyHashOffset(int s);
// A faulty fitting's output at time t, seconds, as the shader's lightState
// stutters it: 1, or TUBE_STUTTER_DIP while its gate is open and its buzz low.
// The gate is a hash of the window, TUBE_STUTTER_RATE windows a second, open
// above TUBE_STUTTER_OPEN; the buzz runs at TUBE_BUZZ_BASE + seed *
// TUBE_BUZZ_SPREAD and is low below TUBE_BUZZ_DUTY. worldFragmentShader()
// writes all of these into the GLSL.
constexpr float TUBE_STUTTER_RATE = 0.45f;
constexpr float TUBE_STUTTER_PHASE = 37.0f;
constexpr float TUBE_STUTTER_HASH = 12.9898f;
constexpr float TUBE_STUTTER_OPEN = 0.74f;
constexpr float TUBE_STUTTER_DIP = 0.62f;
constexpr float TUBE_BUZZ_BASE = 7.0f;
constexpr float TUBE_BUZZ_SPREAD = 10.0f;
constexpr float TUBE_BUZZ_PHASE = 211.0f;
constexpr float TUBE_BUZZ_DUTY = 0.5f;
float tubeStutter(float stutterSeed, float t);

// Level 1's lift doors: one solid north edge in 71 (liftHash) with solid
// edges either side along its line. The surround runs along the edge from
// `x0` to x0 + 2 (the cell's width); `pos` is the middle of the doors at the
// foot of the wall, on the face the doors are on, and `normal` points out of
// that face into the cell (ci, ck) they open onto. The layout lists it as
// FixtureKind::LiftDoor and the sim rides it (Sim::updateLift), so the two
// cannot disagree.
struct LiftDoor {
    Vec3 pos, normal;
    float x0;
    int ci, ck;
};
bool liftDoor(World &w, int gi, int gk, LiftDoor &out);
