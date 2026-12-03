// Level 0's ceiling tiles fall (the wiki's "falling ceiling tiles"). Now and
// then one board of the suspended ceiling creaks and sheds dust for
// TILE_CREAK s, then drops. It hurts a player under it, and the crash is a
// noise the hunter hears, wherever it lands. Constants are in sim.h (TILE_*).
// It draws only from tileRng, so grng is not moved.
#include "../core/fp_strict.h"
#include "sim.h"
#include "../core/portable_math.h"
#include <cmath>

// The board centre nearest (x, z) on the TILE_BOARD grid, kept off the light
// trays (a troffer fills the 2 x 2 bay round each fitting centre, 2 + 4k m on
// both axes), off cells with no ceiling, a stair, a hole or a pool, and out of
// the Manila Room. False when the board at (x, z) is not one that can fall.
static bool boardAt(World &w, float x, float z, float &bx, float &bz) {
    bx = (floorf(x / Sim::TILE_BOARD) + 0.5f) * Sim::TILE_BOARD;
    bz = (floorf(z / Sim::TILE_BOARD) + 0.5f) * Sim::TILE_BOARD;
    const float lx = bx - (floorf((bx - 2.0f) / 4.0f + 0.5f) * 4.0f + 2.0f);
    const float lz = bz - (floorf((bz - 2.0f) / 4.0f + 0.5f) * 4.0f + 2.0f);
    if (fabsf(lx) < 0.75f && fabsf(lz) < 0.75f) return false;   // a light tray
    const int a = cellOf(bx), b = cellOf(bz);
    if (w.poolAt(a, b) || w.pillarAt(a, b)) return false;
    if (w.storeyH > 0.0f && (w.vflagAt(a, b) & (VF_STAIR | VF_HOLE | VF_OPENUP))) return false;
    return true;
}

// One board starts to creak: over the player one time in TILE_OVERHEAD, else
// TILE_NEAR..TILE_FAR m off where the player can see it. Six tries.
bool Sim::dropTile() {
    const bool overhead = tileRng.ri(1, TILE_OVERHEAD) == 1;
    for (int tries = 0; tries < 6; tries++) {
        float x = px, z = pz;
        const float a = tileRng.f01() * TAU, d = TILE_NEAR + tileRng.f01() * (TILE_FAR - TILE_NEAR);
        if (!overhead || tries > 0) { x = px + portableCos(a) * d; z = pz + portableSin(a) * d; }
        float bx, bz;
        if (!boardAt(world, x, z, bx, bz)) continue;
        if (inManila && portableHypot(bx - manilaX, bz - manilaZ) < 8.0f) continue;
        if (!world.lineOfSight(px, pz, bx, bz)) continue;
        bool down = false;   // not `taken`: Sim::taken is the collected pickups
        for (const CeilingTile &t : tiles) down |= t.storey == world.storey && fabsf(t.x - bx) < 0.1f && fabsf(t.z - bz) < 0.1f;
        if (down) continue;
        CeilingTile t;
        t.x = bx; t.z = bz; t.storey = world.storey;
        t.ceil = world.ceilY(cellOf(bx), cellOf(bz));
        t.y = t.ceil - 0.02f;
        t.t = TILE_CREAK;
        tiles.push_back(t);
        if ((int)tiles.size() > TILE_KEEP) tiles.erase(tiles.begin());
        const float dx = bx - px, dz = bz - pz, dist = portableHypot(dx, dz);
        const float inv = dist > 0.01f ? 1.0f / dist : 0.0f;
        play(Sfx::TileCreak)
            .atPan(clampf((dx * inv) * r2x + (dz * inv) * r2z, -1.0f, 1.0f))
            .atVolume(clampf(1.2f / (1.0f + 0.04f * dist * dist), 0.2f, 0.8f));
        return true;
    }
    return false;
}

void Sim::updateTiles(float dt, double now) {
    tileNoiseT = fmaxf(0.0f, tileNoiseT - dt);
    if (tileEntry != levelEntries) {   // a new level or visit: none down yet
        tileEntry = levelEntries;
        tileRng = Rng(hash64((uint64_t)world.seed ^ ((uint64_t)level << 40) ^ ((uint64_t)world.visit << 48) ^ 0x711E5ULL));
        tiles.clear();
        tileWait = TILE_FIRST + tileRng.f01() * TILE_FIRST_SPAN;
    }
    if (level != 0 || inMenu) return;
    for (CeilingTile &t : tiles) {
        if (t.storey != world.storey || t.st == TileState::Down) continue;
        if (t.st == TileState::Creak) {
            t.t -= dt;
            if (t.t <= 0) { t.st = TileState::Falling; t.vy = 0; t.t = 0; }
            continue;
        }
        t.vy -= 9.8f * dt;
        t.y += t.vy * dt;
        t.t += dt;
        // It hits a head it passes: within TILE_HIT_R m across, between the
        // feet and the top of the head.
        if (!t.hit && deathT <= 0 && portableHypot(px - t.x, pz - t.z) < TILE_HIT_R &&
            t.y < eyeY + 0.15f && t.y > py + 0.2f) {
            t.hit = true;
            if (hurtT <= 0 && !hurtPlayer(now, TILE_HIT, "A CEILING TILE", t.x, t.z)) {
                deckNoteT = 2.6f; deckNote = "a ceiling tile came down on you.";
            }
        }
        const float floor = world.groundAt(t.x, t.z, t.ceil);
        if (t.y <= floor + 0.01f) {
            t.y = floor;
            t.st = TileState::Down;
            const float dx = t.x - px, dz = t.z - pz, dist = portableHypot(dx, dz);
            const float inv = dist > 0.01f ? 1.0f / dist : 0.0f;
            play(Sfx::TileCrash, (int)(fabsf(t.x * 3.0f + t.z)) & 1)
                .atPan(clampf((dx * inv) * r2x + (dz * inv) * r2z, -1.0f, 1.0f))
                .atVolume(clampf(1.6f / (1.0f + 0.03f * dist * dist), 0.15f, 0.9f));
            tileNoiseT = TILE_NOISE_TIME; tileNoiseX = t.x; tileNoiseZ = t.z;
        }
    }
    tileWait -= dt;
    if (tileWait <= 0) {
        tileWait = TILE_GAP + tileRng.f01() * TILE_GAP_SPAN;
        if (deathT <= 0 && winT <= 0) dropTile();
    }
}
