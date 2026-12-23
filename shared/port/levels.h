#pragma once
// How each level looks: light colour and output, fog, gloss, damp. The world
// shader and lightAtCPU are given the same numbers. The numbers
// the generator and the rules read (wall height, light pitch, storey pitch,
// name, exits, which tubes work) are core's LEVEL_RULES; LevelCfg extends that
// table, so LEVELS[lv].wallH and LEVEL_RULES[lv].wallH are one definition.
#include "../core/level_rules.h"
#include "../core/layout.h"
#include "../core/vec.h"

struct LevelCfg : LevelRules {
    float lightMul;   // brightness of the ones that work
    float fogDen;     // exponential fog density
    float gloss;      // floor specular; the shader skips specular below 0.10
    Vec3 lightCol;    // colour of the fluorescents
    Vec3 amb;         // ambient floor, so unlit corners are not pure black
    Vec3 fogCol;      // what the fog fades to at range
    // World-space damp patches in the shader (uWet), and where on the 0..1
    // patch field they start (uWetFrom, carpetWetCPU): 0.60 wets about a
    // quarter of the floor, 0.78 about 1-3%.
    float wet = 0.0f;
    float wetFrom = 0.60f;
};
extern const LevelCfg LEVELS[NLEVELS];
// World-space variation the shader lays over the tiled surfaces (uMacro, uBoard
// in shaders.cpp). SURF_MACRO is the tone variation, +/- as a fraction, which
// hides that each texture repeats every 2-3 m. CEIL_BOARD is the pitch of a suspended ceiling's boards, metres,
// for per-board tone and water stains (0 = not a board ceiling). It must be the
// pitch surfaces.cpp draws the grid at, or the stains straddle the T-bars.
extern const float SURF_MACRO[NLEVELS];
extern const float CEIL_BOARD[NLEVELS];
// Bounced light (port/bounce.h).
// Colour of the light a level's rooms reflect back, per unit of light on the
// floor: the surfaces' mean albedo (floor, walls and ceiling together) and how
// much of it comes back. Zero turns bounce off for a level, which keeps its
// flat ambient (Level 94 is daylight; it has no fittings).
extern const Vec3 BOUNCE_ALBEDO[NLEVELS];
// The share of the old flat ambient a surface keeps where bounce is on: what
// is left is the floor the darkest corner never goes under.
constexpr float BOUNCE_AMB_KEEP = 0.30f;
// The bounce texture stores sqrt(light / BOUNCE_RANGE) per channel, so the
// dark end, where the eye is most sensitive, gets most of the 8 bits.
constexpr float BOUNCE_RANGE = 3.0f;
// How much of a cell's bounced light a surface gets by the way it faces: a
// ceiling faces the lit floor, a floor the dimmer ceiling. The shader blends
// down to up with N.y; a billboard takes the wall's.
constexpr float BOUNCE_DOWN = 1.15f, BOUNCE_SIDE = 0.85f, BOUNCE_UP = 0.55f;

// The colour a frame is cleared to, 0..1, where nothing is drawn: the
// Poolrooms' haze, Level 94's sky (dimmed at night as the shader dims its fog,
// by mix(0.10, 1, blackout)), and black elsewhere.
Vec3 clearColour(int level, float blackout);

// CPU-side estimate of the shader's room lighting, for tinting billboards.
// entX/entZ/entDark reproduce the dimming around the hunter (0 = none).
float lightAtCPU(float x, float y, float z, float blackout,
                 float ls, float ly, float dead, float mul, float ambLum,
                 float entX = 0, float entZ = 0, float entDark = 0, float vary = 0);

// How wet Level 0's carpet is at this point, 0..1: the CPU copy of the
// shader's uWet patches.
float carpetWetCPU(float x, float z, float from = 0.60f);

// The Manila Room's panel mask (x0,z0,x1,z1) and chandelier (x,y,z,output),
// for lightAtCPU: the same values Game gives the shader as uRoomMask/uLamp.
void setLightExtrasCPU(const float mask[4], const float lamp[4]);

// Storeys, for lightAtCPU: the pitch, the current storey, and the same
// occupancy snapshot the shader marches (four bytes a cell: this storey, the
// one below, the one above). A sprite on a flight is lit by the tubes of the
// floor it is nearest, a panel over an opening is not there to light it, and a
// sprite in a double-height hall also gets the floor above's tubes, as in the
// shader, or sprites and rooms are lit differently (AGENTS.md).
struct StoreyLightCPU {
    float storeyH = 0.0f;
    int storey = 0;
    const unsigned char *occ = nullptr;
    const unsigned char *bounce = nullptr;   // bounced light over the same cells (port/bounce.h)
    bool bounceOn = false;                    // the level has bounce (BOUNCE_ALBEDO)
    int occN = 0, originI = 0, originK = 0;
};
void setStoreyLightCPU(const StoreyLightCPU &s);

// Every world surface the Web build paints (web/src/surfaces.cpp), by slot.
// Levels can share a slot (the pool ceiling is its floor tile), so a slot is
// generated once.
enum SurfSlot { SURF_CARPET, SURF_BOARDS, SURF_PAPER, SURF_SLAB, SURF_SOFFIT, SURF_CONCWALL,
                SURF_POOLFLOOR, SURF_POOLWALL, SURF_BANQUET, SURF_PARTYCEIL,
                SURF_PARTYWALL, SURF_CINEMACARPET, SURF_CINEMACEIL, SURF_CINEMAWALL, SURF_CASINOCARPET, SURF_CASINOWALL,
                SURF_CLAYGRASS, SURF_CLAYWALL, SURF_COUNT };
// texdump's file names.
extern const char *const SURF_NAMES[SURF_COUNT];
// What each level puts on its floors, ceilings and walls.
struct LevelSurfaces { SurfSlot floor, ceiling, walls; };
extern const LevelSurfaces LEVEL_SURFACES[NLEVELS];
