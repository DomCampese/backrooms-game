#include "../core/fp_strict.h"
#include "levels.h"
#include <algorithm>
#include <cmath>

// One row per level, after the rules it extends. Columns in declaration order:
//     rules           lightMul fogDen gloss  lightCol            amb                     fogCol
// then wet, wetFrom where they differ from the defaults.
//
// Every ambient is calibrated against the filmic tone curve's toe (roomLight
// in shaders.cpp).
// lightMul rises where the grid is sparse (Level 1) or the panels are far from
// the floor (the Poolrooms, 7.4 m).
const LevelCfg LEVELS[NLEVELS] = {
    { LEVEL_RULES[0], 0.36f, 0.050f, 0.06f, {1.00f,0.95f,0.76f}, {0.045f,0.042f,0.030f}, {0.140f,0.125f,0.070f},
      0.0f, 0.60f },
    { LEVEL_RULES[1], 1.05f, 0.070f, 0.07f, {0.93f,0.97f,0.86f}, {0.054f,0.057f,0.052f}, {0.070f,0.075f,0.068f},
      0.0f, 0.78f },
    { LEVEL_RULES[2], 1.25f, 0.026f, 0.55f, {1.00f,0.98f,0.89f}, {0.16f,0.18f,0.18f},    {0.16f,0.23f,0.22f} },
    { LEVEL_RULES[3], 1.05f, 0.055f, 0.06f, {1.00f,0.82f,0.76f}, {0.050f,0.040f,0.036f}, {0.150f,0.100f,0.085f} },
    // The theater: warm lobby light, dark auditoriums lit by their screens, and
    // enough haze for a projector's beam.
    { LEVEL_RULES[4], 0.95f, 0.034f, 0.06f, {1.00f,0.86f,0.68f}, {0.058f,0.048f,0.048f}, {0.060f,0.040f,0.040f} },
    // The casino: warm gold light from a low ceiling over dark carpet, and the
    // slot machines' own glow.
    { LEVEL_RULES[5], 0.85f, 0.040f, 0.06f, {1.00f,0.80f,0.55f}, {0.052f,0.040f,0.034f}, {0.075f,0.050f,0.040f} },
    // Level 94: no fittings. Daylight is the ambient alone, and the fog is
    // the sky's colour, so the hills fade into it. Night is blackoutCur.
    { LEVEL_RULES[6], 1.00f, 0.013f, 0.04f, {1.00f,0.96f,0.86f}, {0.300f,0.292f,0.270f}, {0.760f,1.080f,1.750f} },
};
// The Poolrooms are kept nearly uniform on purpose: new tile in a still hall.
const float SURF_MACRO[NLEVELS] = { 0.05f, 0.08f, 0.015f, 0.06f, 0.05f, 0.05f, 0.10f };
// Per level: the mean colour a room's surfaces give back, times how much of the
// light on the floor reaches the other surfaces again (a closed room's light
// bounces several times, which this folds in). Measured against the old flat
// ambient by eye: a lit Level 0 room's ceiling came up from 126 to about the
// brightness of the walls, as in photographs of it.
const Vec3 BOUNCE_ALBEDO[NLEVELS] = {
    { 0.44f, 0.38f, 0.21f },    // Level 0: mustard paper, beige carpet, white boards
    { 0.30f, 0.31f, 0.28f },    // Level 1: bare concrete
    { 0.00f, 0.00f, 0.00f },    // the Poolrooms: white tile in still air, kept even on purpose
    { 0.40f, 0.34f, 0.30f },    // LEVEL FUN: cream walls, a coloured rug, a black ceiling
    { 0.32f, 0.17f, 0.15f },    // the theater: red walls and dark carpet
    { 0.32f, 0.19f, 0.14f },    // the casino: oxblood and navy, gold light
    { 0.00f, 0.00f, 0.00f },    // Level 94: daylight, no fittings
};

const float CEIL_BOARD[NLEVELS] = { 2.0f / 3.0f, 0.0f, 0.0f, 0.5f, 0.5f, 0.5f, 0.0f };

Vec3 clearColour(int level, float blackout) {
    if (level == 2) return { 48 / 255.0f, 70 / 255.0f, 66 / 255.0f };
    if (level != MOTION) return { 0, 0, 0 };
    const Vec3 sky = { 0.56f, 0.72f, 0.90f };   // the fog's colour where it meets the hills
    const float k = 0.10f + 0.90f * blackout;
    return { sky.x * k, sky.y * k, sky.z * k };
}

const char *const SURF_NAMES[SURF_COUNT] = {
    "carpet", "ceiling", "wallpaper", "concfloor", "concceil", "concwall",
    "poolfloor", "poolwall", "partycarpet", "partyceil", "partywall",
    "cinemacarpet", "cinemaceil", "cinemawall",
    "casinocarpet", "casinowall", "claygrass", "claywall",
};

const LevelSurfaces LEVEL_SURFACES[NLEVELS] = {
    { SURF_CARPET, SURF_BOARDS, SURF_PAPER },
    { SURF_SLAB, SURF_SOFFIT, SURF_CONCWALL },
    { SURF_POOLFLOOR, SURF_POOLFLOOR, SURF_POOLWALL },   // floor tile on the ceiling: both map 2 m
    { SURF_BANQUET, SURF_PARTYCEIL, SURF_PARTYWALL },
    { SURF_CINEMACARPET, SURF_CINEMACEIL, SURF_CINEMAWALL },
    { SURF_CASINOCARPET, SURF_CINEMACEIL, SURF_CASINOWALL },   // the theater's black ceiling
    { SURF_CLAYGRASS, SURF_CLAYWALL, SURF_CLAYWALL },          // the houses' ceilings are their walls' plaster
};


// -------------------------------------------------- CPU-side light estimate
// mirrors the shader's hash so billboard tinting matches the room lighting.
// Keep this in step with roomLight()/tonemap() in shaders.cpp. They are one
// lighting model in two places; if they drift, sprites are lit differently
// from the room around them.
// uRoomMask and uLamp, mirrored: Game sets both every frame alongside the
// shader uniforms, so a sprite in the Manila Room is lit by its chandelier
// and not by its masked-off tubes.
static float gMaskCPU[4] = { 0, 0, 0, 0 }, gLampCPU[4] = { 0, 0, 0, 0 };
void setLightExtrasCPU(const float mask[4], const float lamp[4]) {
    for (int i = 0; i < 4; i++) { gMaskCPU[i] = mask[i]; gLampCPU[i] = lamp[i]; }
}
static StoreyLightCPU gStoreyCPU;
void setStoreyLightCPU(const StoreyLightCPU &s) { gStoreyCPU = s; }
// One byte of the occupancy snapshot: `ch` 0 = your storey, 1 = below, 2 = above.
static int occCPU(int ci, int ck, int ch) {
    const StoreyLightCPU &s = gStoreyCPU;
    if (!s.occ || ch < 0 || ch > 2) return 0;
    int x = ci - s.originI, z = ck - s.originK;
    if (x < 0 || z < 0 || x >= s.occN || z >= s.occN) return 0;
    return s.occ[(z * s.occN + x) * 4 + ch];
}
// Bounced light at a point on the current storey, from the same texture the
// shader samples, filtered the same way (bilinear between cell centres).
// `on` is how far inside the grid the point is, as the shader fades it.
static Vec3 bounceCPU(float x, float z, float &on) {
    const StoreyLightCPU &s = gStoreyCPU;
    on = 0.0f;
    if (!s.bounce || !s.bounceOn || s.occN < 2) return { 0, 0, 0 };
    const float cx = x * 0.5f - s.originI - 0.5f, cz = z * 0.5f - s.originK - 0.5f;
    const float edge = fminf(fminf(cx + 0.5f, cz + 0.5f), fminf(s.occN - 0.5f - cx, s.occN - 0.5f - cz));
    on = clampf((edge - 1.0f) / 3.0f, 0.0f, 1.0f); on = on * on * (3 - 2 * on);
    if (on <= 0.0f) return { 0, 0, 0 };
    const int i0 = (int)floorf(cx), k0 = (int)floorf(cz);
    const float fx = cx - i0, fz = cz - k0;
    float c[3] = { 0, 0, 0 };
    for (int dk = 0; dk <= 1; dk++) for (int di = 0; di <= 1; di++) {
        const int i = std::min(std::max(i0 + di, 0), s.occN - 1), k = std::min(std::max(k0 + dk, 0), s.occN - 1);
        const float wgt = (di ? fx : 1 - fx) * (dk ? fz : 1 - fz);
        for (int ch = 0; ch < 3; ch++) c[ch] += wgt * (s.bounce[(k * s.occN + i) * 4 + ch] / 255.0f);
    }
    return { c[0] * c[0] * BOUNCE_RANGE, c[1] * c[1] * BOUNCE_RANGE, c[2] * c[2] * BOUNCE_RANGE };
}
static int chanOf(int rel) { return rel == 0 ? 0 : rel == -1 ? 1 : rel == 1 ? 2 : -1; }
float lightAtCPU(float x, float y, float z, float blackout,
                        float ls, float ly, float dead, float mul, float ambLum,
                        float entX, float entZ, float entDark, float vary) {
    float bx = floorf((x - ls * 0.5f) / ls + 0.5f), bz = floorf((z - ls * 0.5f) / ls + 0.5f);
    float sum = 0;
    // Storeys, as roomLight() handles them: which floor this point is on, that
    // floor's tubes (less any over an opening), and, where there is no ceiling,
    // the tubes of the floor above that hang over the hole.
    const float SH = gStoreyCPU.storeyH;
    // Nearest storey floor, so a sprite in a sunken area is still on the
    // current storey.
    int rel = SH > 0.0f ? (int)floorf((y + SH * 0.5f) / SH) : 0;
    int ci0 = (int)floorf(x / 2.0f), ck0 = (int)floorf(z / 2.0f);
    int layers = (SH > 0.0f && rel < 1 && (occCPU(ci0, ck0, chanOf(rel)) & OCC_OPEN_ABOVE)) ? 2 : 1;
    for (int layer = 0; layer < layers; layer++) {
    int lrel = rel + layer;
    float lly = ly + lrel * SH, so = storeyHashOffset(gStoreyCPU.storey + lrel);
    for (int dx = -1; dx <= 1; dx++) for (int dz = -1; dz <= 1; dz++) {
        float gx = bx + dx, gz = bz + dz;
        float lx = gx * ls + ls * 0.5f, lz = gz * ls + ls * 0.5f;
        {   // every level: a wall switch can turn a fitting off (World::lightsOff)
            int po = occCPU((int)floorf(lx * 0.5f + 0.5f), (int)floorf(lz * 0.5f + 0.5f), chanOf(lrel));
            if (po & OCC_NO_FITTING) continue;                        // no fitting: over an opening, or switched off
            if (layer == 1 && !(po & OCC_HOLE_CORNER)) continue;      // above you, but over floor, not the hole
        }
        float h = tubeHash(gx + so, gz + so * TUBE_STOREY_SKEW);
        if (h < dead) continue;
        float out = 1.0f - vary * (h * TUBE_OUTPUT_SPREAD - floorf(h * TUBE_OUTPUT_SPREAD));   // same spread as lightState()
        if (lx >= gMaskCPU[0] && lx <= gMaskCPU[2] && lz >= gMaskCPU[1] && lz <= gMaskCPU[3]) continue;
        // the panel is a rectangle, and the shader uses the point on it closest
        // to the surface; do the same, or a sprite under a fitting comes out
        // dimmer than the floor below it
        float cx = clampf(x, lx - PANEL_HALF, lx + PANEL_HALF);
        float cz = clampf(z, lz - PANEL_HALF, lz + PANEL_HALF);
        float d2 = (cx - x) * (cx - x) + (lly - y) * (lly - y) + (cz - z) * (cz - z);
        float st = 1.0f;
        if (entDark > 0.01f) {   // as the shader: tubes near the hunter dim
            float ed = sqrtf((lx - entX) * (lx - entX) + (lz - entZ) * (lz - entZ));
            float t = clampf((ed - 2.0f) / 7.0f, 0.0f, 1.0f); t = t * t * (3 - 2 * t);
            st = (1.0f - entDark) + entDark * t;
        }
        // the shader's fade window, so billboard tinting does not step at
        // light-cell boundaries
        float wx = clampf((1.5f * ls - fabsf(lx - x)) / (0.20f * 1.5f * ls), 0.0f, 1.0f);
        float wz = clampf((1.5f * ls - fabsf(lz - z)) / (0.20f * 1.5f * ls), 0.0f, 1.0f);
        wx = wx * wx * (3 - 2 * wx); wz = wz * wz * (3 - 2 * wz);
        // A billboard has no useful normal, so use the shader's wrap at its
        // softest (the value for a surface edge-on to the light) instead of a
        // Lambert term against an invented normal.
        float w = clampf(PANEL_HALF / sqrtf(d2 + PANEL_HALF * PANEL_HALF), 0.10f, 0.80f);
        float ndl = (0.55f + w) / (1.0f + w);
        sum += out * st / (1.0f + 0.22f * d2) * 5.4f * mul * ndl * wx * wz;
    }
    }
    float ambT = ambLum * 1.4f;
    ambT *= 1.0f + 5.5f / (1.0f + 40.0f * ambT);   // same toe compensation as the shader
    // Bounced light where the level has it, as roomLight takes it: most of the
    // flat ambient goes, and a billboard (no normal) gets the walls' share.
    if (rel == 0) {
        float on;
        const Vec3 b = bounceCPU(x, z, on);
        const float bl = on * blackout * BOUNCE_SIDE * (0.299f * b.x + 0.587f * b.y + 0.114f * b.z);
        const float rep = ambT > 1e-4f ? std::min(bl / ambT, 1.0f) : 1.0f;   // as the shader: only what the bounce replaces
        ambT *= 1.0f - (1.0f - BOUNCE_AMB_KEEP) * rep;
        ambT += bl;
    }
    if (gLampCPU[3] > 0.01f) {   // the chandelier (no occlusion here: sprites near it are in the room)
        float dx = gLampCPU[0] - x, dy = gLampCPU[1] - y, dz = gLampCPU[2] - z;
        float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < 90.0f) sum += gLampCPU[3] * 3.2f / (1.0f + 0.26f * d2) * 0.6f;
    }
    float lit = sum * blackout + ambT;
    if (entDark > 0.01f) {   // and the dimming around the hunter
        float fd = sqrtf((x - entX) * (x - entX) + (z - entZ) * (z - entZ));
        float t = clampf((fd - 0.8f) / 5.7f, 0.0f, 1.0f); t = t * t * (3 - 2 * t);
        lit *= (1.0f - entDark) + entDark * t;
    }
    // The world pass tone-maps its output. Props and billboards use raylib's
    // unlit shader, so the estimate must go through the same curve, or sprites
    // have a different exposure from the room.
    lit *= 0.70f;
    lit = (lit * (2.51f * lit + 0.03f)) / (lit * (2.43f * lit + 0.59f) + 0.14f);
    return clampf(lit, 0.0f, 1.0f);
}

// The shader's damp-patch field (uWet in the world fragment shader), on the CPU: the same
// vnoise over the same hash at the same two scales and the same threshold, so
// anything asking the CPU "is it wet here" gets the patch the eye sees. GPU and CPU sin() differ
// in the last bits at large arguments; for a footstep that is nothing.
static float vnoiseCPU(float x, float z) {
    float ix = floorf(x), iz = floorf(z), fx = x - ix, fz = z - iz;
    fx = fx * fx * (3 - 2 * fx); fz = fz * fz * (3 - 2 * fz);
    float a = tubeHash(ix, iz), b = tubeHash(ix + 1, iz), c = tubeHash(ix, iz + 1), d = tubeHash(ix + 1, iz + 1);
    return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fz;
}
float carpetWetCPU(float x, float z, float from) {
    float wn = vnoiseCPU(x * 0.42f, z * 0.42f) * 0.62f + vnoiseCPU(x * 1.35f + 17.0f, z * 1.35f + 17.0f) * 0.38f;
    float t = clampf((wn - from) / 0.12f, 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}
