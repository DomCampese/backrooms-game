// Level 0's mantraps: rusted steel jaw traps left open on the carpet. Where
// one is, is a hash of the cell (Sim::trapAt), so the sim and the drawing
// (port/draw.cpp) agree. Stepping into an armed trap hurts the player, holds
// them for TRAP_HOLD s and is a TRAP_NOISE m noise. Clark steps into them too
// and is held for TRAP_PIN s. Crouched, the use key springs one safely, and a
// tossed doubloon that lands on one springs it at full noise. Constants are
// in sim.h (TRAP_*). No rng: grng is not moved.
#include "../core/fp_strict.h"
#include "sim.h"
#include "../core/hash.h"
#include "../core/portable_math.h"
#include <cmath>

bool Sim::trapAt(int a, int b, Vec3 &pos) {
    if (level != 0) return false;
    const uint32_t h = ih(a, b, pickupSalt() ^ 0x7A9C1u);
    if (h % TRAP_ODDS != 0) return false;
    // Open floor only: no furniture, pillar, rotten patch or Manila Room, no
    // stair, hole or feature margin, and no item, which it would hide.
    if (world.propAt(a, b) != PROP_NONE || world.pillarAt(a, b) || world.poolAt(a, b)) return false;
    if (world.softAt(a, b) || world.manilaAt(a, b)) return false;
    if (world.storeyH > 0.0f && (world.vflagAt(a, b) & (VF_STAIR | VF_HOLE | VF_OPENUP | VF_KEEP | VF_NOWALK))) return false;
    if (pickupAt(a, b) != Pickup::None) return false;
    // Off the cell's centre by up to 0.45 m each way, so they are not in a
    // line down a corridor.
    const float ox = ((float)((h >> 8) & 255) / 255.0f - 0.5f) * 0.9f;
    const float oz = ((float)((h >> 16) & 255) / 255.0f - 0.5f) * 0.9f;
    pos = { a * CELL + 1.0f + ox, world.floorY(a, b), b * CELL + 1.0f + oz };
    return true;
}

bool Sim::trapArmed(int a, int b, Vec3 &pos) {
    return trapAt(a, b, pos) && !trapsSprung.count(cellKey(a, b));
}

// The armed trap nearest (x, z) within r m, in the 3 x 3 cells round it.
bool Sim::trapNear(float x, float z, float r, int &a, int &b, Vec3 &pos) {
    if (level != 0) return false;
    const int ci = cellOf(x), ck = cellOf(z);
    float nearest = r * r;
    bool found = false;
    for (int dx = -1; dx <= 1; dx++) for (int dz = -1; dz <= 1; dz++) {
        Vec3 p;
        if (!trapArmed(ci + dx, ck + dz, p)) continue;
        const float ex = p.x - x, ez = p.z - z, d2 = ex * ex + ez * ez;
        if (d2 >= nearest) continue;
        nearest = d2; a = ci + dx; b = ck + dz; pos = p; found = true;
    }
    return found;
}

// Closes the trap in cell (a, b): the snap, panned and scaled by distance,
// and a noise of `noise` m at it.
void Sim::springTrap(int a, int b, const Vec3 &pos, float noise, float volume) {
    trapsSprung.insert(cellKey(a, b));
    const float dx = pos.x - px, dz = pos.z - pz, dist = portableHypot(dx, dz);
    const float inv = dist > 0.01f ? 1.0f / dist : 0.0f;
    play(Sfx::TrapSnap)
        .atPan(clampf((dx * inv) * r2x + (dz * inv) * r2z, -1.0f, 1.0f))
        .atPitch(0.94f + 0.12f * (float)(ih(a, b, 0x7A9C2u) & 255) / 255.0f)
        .atVolume(clampf(volume / (1.0f + 0.02f * dist * dist), 0.1f, 1.0f));
    if (noise > trapNoise || trapNoiseT <= 0) {
        trapNoise = noise; trapNoiseT = TRAP_NOISE_TIME; trapNoiseX = pos.x; trapNoiseZ = pos.z;
    }
}

bool Sim::trapInReach(int &a, int &b, Vec3 &pos) {
    return !inMenu && deathT <= 0 && trapHeldT <= 0 && trapNear(px, pz, TRAP_REACH, a, b, pos);
}

// The use key, crouched, at an armed trap: it is sprung with a stick, so
// the snap is quieter and the noise TRAP_SPRUNG_NOISE.
bool Sim::disarmTrap() {
    int a, b; Vec3 p;
    if (crouchCur < LOCK_CROUCH || !trapInReach(a, b, p)) return false;
    springTrap(a, b, p, TRAP_SPRUNG_NOISE, 0.5f);
    deckNoteT = 2.4f; deckNote = "you spring the trap. it snaps shut on nothing.";
    return true;
}

void Sim::updateTraps(const InputFrame &in, float dt, double now) {
    trapNoiseT = fmaxf(0.0f, trapNoiseT - dt);
    if (trapEntry != levelEntries) {   // a new level or visit: every trap open again
        trapEntry = levelEntries;
        trapsSprung.clear();
        trapHeldT = 0; trapNoiseT = 0;
        trapClear = true;
    }
    trapReachable = false;
    if (level != 0 || inMenu) return;
    if (trapClear) {
        // None within 3 m of where the player arrives: arriving in one would be
        // a hit nobody could avoid. Done the tick after arrival, as the chalk
        // is, because applyLevel runs before the player is placed.
        trapClear = false;
        const int ci = cellOf(px), ck = cellOf(pz);
        for (int dx = -2; dx <= 2; dx++) for (int dz = -2; dz <= 2; dz++) {
            Vec3 p;
            if (trapAt(ci + dx, ck + dz, p) && portableHypot(p.x - px, p.z - pz) < 3.0f)
                trapsSprung.insert(cellKey(ci + dx, ck + dz));
        }
    }
    if (deathT > 0) { trapHeldT = 0; return; }
    if (trapHeldT > 0) {
        // Held: the movement step had no input, and the feet stay at the
        // jaws. Each press of the jump key prises at them (TRAP_PRY s).
        px = trapHoldX; pz = trapHoldZ; velx = velz = 0;
        trapHeldT -= dt;
        if (in.jumpPressed) {
            trapHeldT -= TRAP_PRY;
            play(Sfx::Click).atPitch(0.55f).atVolume(0.35f);
        }
        if (trapHeldT <= 0) {
            trapHeldT = 0;
            deckNoteT = 2.0f; deckNote = "you get your foot out.";
        }
        return;
    }
    int a, b; Vec3 p;
    if (grounded && trapNear(px, pz, TRAP_R, a, b, p)) {   // Sim::grounded: not mid-jump
        springTrap(a, b, p, TRAP_NOISE, 1.0f);
        trapHeldT = TRAP_HOLD;
        trapHoldX = px; trapHoldZ = pz;
        velx = velz = 0;
        fear = fmaxf(fear, 0.85f);
        if (!hurtPlayer(now, TRAP_HIT, "A MANTRAP", px, pz)) {   // from the feet: no push
            deckNoteT = 3.0f; deckNote = "a trap has your foot. SPACE to prise it open.";
        }
        return;
    }
    // A doubloon that comes down on an open trap springs it, at full noise
    // where it is: a lure.
    for (const TossedCoin &c : coinsFlying) {
        if (trapNear(c.x, c.z, TRAP_COIN_R, a, b, p) && c.y < p.y + 0.15f) springTrap(a, b, p, TRAP_NOISE, 1.0f);
    }
    for (const Vec3 &c : coinsWorld) {
        if (fabsf(c.x - px) > 30.0f || fabsf(c.z - pz) > 30.0f) continue;
        if (trapNear(c.x, c.z, TRAP_COIN_R, a, b, p) && fabsf(c.y - p.y) < 0.3f) springTrap(a, b, p, TRAP_NOISE, 1.0f);
    }
    trapReachable = trapInReach(a, b, p);
}

// Clark and the traps, after he has moved this tick (updateEntity). An armed
// trap within TRAP_HUNTER_R of his feet closes on him, and he stays where he
// was caught for TRAP_PIN s: no walk, no lunge. He can still aim the pistol.
void Sim::trapHunter(float dt) {
    if (level != 0 || ent.st == EState::Hidden || ent.st == EState::Die) { hunterTrapT = 0; return; }
    if (hunterTrapT > 0) {
        hunterTrapT -= dt;
        ent.x = hunterTrapX; ent.z = hunterTrapZ;
        ent.lunge = 0;
        return;
    }
    if (ent.st != EState::Stalk && ent.st != EState::Chase && ent.st != EState::Flee) return;
    int a, b; Vec3 p;
    if (!trapNear(ent.x, ent.z, TRAP_HUNTER_R, a, b, p)) return;
    springTrap(a, b, p, TRAP_NOISE, 1.0f);
    hunterTrapT = TRAP_PIN;
    hunterTrapX = ent.x; hunterTrapZ = ent.z;
    ent.lunge = 0;
    if (portableHypot(ent.x - px, ent.z - pz) < 30.0f) {
        deckNoteT = 2.6f; deckNote = "he stepped in a trap. it will not hold him long.";
    }
}
