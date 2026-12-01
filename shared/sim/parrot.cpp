// Clark's parrot: a scout on Level 0. It flies the corridors at head height,
// and when it has watched the player for PARROT_SPOT s it squawks and calls
// Clark, then follows the player squawking, which tells him where they are.
// A shot brings it down; a tossed doubloon distracts it. Constants are in
// sim.h (PARROT_*). It draws only from parrotRng, and calls callHunter, which
// draws from grng only when it spawns the hunter.
#include "../core/fp_strict.h"
#include "sim.h"
#include "../core/portable_math.h"
#include <cmath>

static float wrapAngle(float a) {
    a = fmodf(a + TAU * 0.5f, TAU);
    if (a < 0) a += TAU;
    return a - TAU * 0.5f;
}

// 18-30 m off, out of the player's sight; false when no spot fits.
bool Sim::spawnParrot() {
    for (int tries = 0; tries < 12; tries++) {
        const float a = parrotRng.f01() * TAU, d = 18.0f + parrotRng.f01() * 12.0f;
        const Vec2 s = world.findOpenSpot(px + portableCos(a) * d, pz + portableSin(a) * d);
        if (world.lineOfSight(px, pz, s.x, s.y) || portableHypot(s.x - px, s.y - pz) < 12.0f) continue;
        Parrot &p = parrot;
        p.st = PState::Fly;
        p.x = s.x; p.z = s.y;
        p.y = world.groundAt(s.x, s.y, py + 1.0f) + PARROT_Y;
        p.vx = p.vz = 0; p.t = 0; p.spotT = 0; p.lostT = 0; p.restT = 0; p.squawkT = 0;
        p.wpx = p.x; p.wpz = p.z; p.repathT = 0;
        p.storey = world.storey;
        parrotRoam();
        return true;
    }
    return false;
}

// Somewhere 6-16 m from where it is, or now and then toward the player.
void Sim::parrotRoam() {
    Parrot &p = parrot;
    float cx = p.x, cz = p.z;
    if (parrotRng.f01() < 0.35f) { cx = px; cz = pz; }
    const float a = parrotRng.f01() * TAU, r = 6.0f + parrotRng.f01() * 10.0f;
    const Vec2 t = world.findOpenSpot(cx + portableCos(a) * r, cz + portableSin(a) * r);
    p.roamX = t.x; p.roamZ = t.y;
    p.roamT = 10.0f + parrotRng.f01() * 8.0f;
}

// It sees all round: the player within its sight, not hidden, in line of sight.
bool Sim::parrotSees() {
    const Parrot &p = parrot;
    if (hidden || deathT > 0) return false;
    float sight = PARROT_SIGHT;
    if (flashOn && flashCur > 0.5f) sight = PARROT_SIGHT_LIT;
    else if (crouchCur > 0.7f) sight *= 0.5f;
    if (portableHypot(px - p.x, pz - p.z) > sight || fabsf(p.y - PARROT_Y - py) > 1.5f) return false;
    return world.lineOfSight(p.x, p.z, px, pz);
}

void Sim::parrotSquawk(float rate) {
    const Parrot &p = parrot;
    const float dx = p.x - px, dz = p.z - pz, d = portableHypot(dx, dz);
    const float inv = d > 0.01f ? 1.0f / d : 0.0f;
    const bool los = world.lineOfSight(px, pz, p.x, p.z);
    play(Sfx::Squawk, parrotRng.ri(0, 2))
        .atPan(clampf((dx * inv) * r2x + (dz * inv) * r2z, -1.0f, 1.0f))
        .atPitch(rate * (0.94f + parrotRng.f01() * 0.12f))
        .atVolume(clampf((los ? 1.4f : 0.7f) / (1.0f + 0.02f * d * d), 0.12f, 0.9f));
    parrotNoiseT = PARROT_NOISE_TIME;
}

// One round: feathers, a doubloon on the floor, and it is gone for PARROT_GAP s.
void Sim::bulletHitsParrot() {
    Parrot &p = parrot;
    parrotSquawk(0.7f);
    play(Sfx::Hit).atPitch(1.4f);
    p.st = PState::Down; p.t = 0;
    const float fy = world.groundAt(p.x, p.z, p.y);
    coinsWorld.push_back({ p.x, fy, p.z });
    Rng r(hash64((uint64_t)world.seed ^ (uint64_t)(int64_t)(p.x * 100.0f) ^ ((uint64_t)(int64_t)(p.z * 100.0f) << 24) ^ 0xFEA7ULL));
    for (Feather &f : p.feathers) {
        const float a = r.f01() * TAU, s = 0.4f + r.f01() * 1.2f;
        f.pos = { p.x, p.y, p.z };
        f.vel = { portableCos(a) * s, 0.4f + r.f01() * 1.2f, portableSin(a) * s };
        f.life = 2.5f + r.f01() * 1.5f;
    }
    deckNoteT = 2.6f; deckNote = "the parrot drops. it had a doubloon.";
}

void Sim::updateParrot(float dt) {
    Parrot &p = parrot;
    parrotNoiseT = fmaxf(0.0f, parrotNoiseT - dt);
    if (parrotEntry != levelEntries) {   // a new level or visit: it comes later
        parrotEntry = levelEntries;
        parrotRng = Rng(hash64((uint64_t)world.seed ^ ((uint64_t)level << 40) ^ ((uint64_t)world.visit << 48) ^ 0x9A220ULL));
        p.st = PState::Gone;
        p.wait = PARROT_FIRST + parrotRng.f01() * PARROT_FIRST_SPAN;
        for (Feather &f : p.feathers) f.life = 0;
    }
    for (Feather &f : p.feathers) {   // falling, drifting, settling on the floor
        if (f.life <= 0) continue;
        f.life -= dt;
        f.vel.x *= 1.0f - fminf(1.0f, 2.5f * dt); f.vel.z *= 1.0f - fminf(1.0f, 2.5f * dt);
        f.vel.y = fmaxf(f.vel.y - 6.0f * dt, -0.45f);
        f.pos = add(f.pos, scale(f.vel, dt));
        const float g = world.groundAt(f.pos.x, f.pos.z, f.pos.y) + 0.005f;
        if (f.pos.y < g) { f.pos.y = g; f.vel = { 0, 0, 0 }; }
    }
    if (level != 0 || inMenu) { p.st = PState::Gone; return; }
    if (p.st != PState::Gone && p.storey != world.storey) {   // it does not follow a storey change
        p.st = PState::Gone; p.wait = PARROT_GAP * 0.5f;
    }
    if (p.st == PState::Gone) {
        p.wait -= dt;
        if (p.wait <= 0 && deathT <= 0 && winT <= 0) {
            if (!spawnParrot()) p.wait = 5.0f;
        }
        return;
    }
    p.t += dt;
    if (p.st == PState::Down) {
        p.y = fmaxf(world.groundAt(p.x, p.z, p.y) + 0.08f, p.y - 4.0f * dt);
        if (p.t > 1.2f) { p.st = PState::Gone; p.wait = PARROT_GAP + parrotRng.f01() * 30.0f; }
        return;
    }
    p.restT = fmaxf(0.0f, p.restT - dt);
    const bool sees = parrotSees();

    // A doubloon landing where it can see it: it goes for the doubloon.
    if (p.st != PState::Peck && coinNoiseT > COIN_NOISE_TIME - dt * 1.5f &&
        portableHypot(coinNoiseX - p.x, coinNoiseZ - p.z) < PARROT_LURE_M &&
        world.lineOfSight(p.x, p.z, coinNoiseX, coinNoiseZ)) {
        p.st = PState::Peck; p.t = 0; p.peckX = coinNoiseX; p.peckZ = coinNoiseZ; p.spotT = 0;
        p.roamX = p.peckX; p.roamZ = p.peckZ; p.repathT = 0;
    }

    float tx = p.roamX, tz = p.roamZ, speed = PARROT_FLY, alt = PARROT_Y;
    if (p.st == PState::Fly) {
        p.spotT = sees && p.restT <= 0 ? p.spotT + dt : fmaxf(0.0f, p.spotT - 0.5f * dt);
        if (p.spotT >= PARROT_SPOT) {   // it calls him
            p.st = PState::Call; p.t = 0; p.lostT = 0; p.squawkT = PARROT_SQUAWK_GAP;
            parrotSquawk(1.0f);
            fear = fmaxf(fear, 0.6f);
            deckNoteT = 2.6f; deckNote = "the parrot screeches. something heard it.";
            callHunter();
        }
        p.roamT -= dt;
        if (p.roamT <= 0 || portableHypot(p.roamX - p.x, p.roamZ - p.z) < 1.0f) parrotRoam();
        if (sees && p.restT <= 0) { tx = p.x; tz = p.z; speed = 0; }   // it stops to look
    }
    if (p.st == PState::Call) {
        p.lostT = sees ? 0.0f : p.lostT + dt;
        p.squawkT -= dt;
        if (p.squawkT <= 0) {
            p.squawkT = PARROT_SQUAWK_GAP;
            parrotSquawk(1.0f);
            if (sees) callHunter();   // he hears where the player is
        }
        // It keeps PARROT_KEEP m off the player, on its own side.
        const float dx = p.x - px, dz = p.z - pz, d = portableHypot(dx, dz);
        if (d > 0.01f) { tx = px + dx / d * PARROT_KEEP; tz = pz + dz / d * PARROT_KEEP; }
        if (!world.lineOfSight(px, pz, tx, tz)) { tx = px; tz = pz; }
        speed = PARROT_FOLLOW;
        if (d < PARROT_KEEP + 0.5f && world.lineOfSight(p.x, p.z, px, pz)) speed = 0;
        if (p.t > PARROT_CALL_TIME || p.lostT > PARROT_LOSE) {
            p.st = PState::Fly; p.t = 0; p.spotT = 0; p.restT = PARROT_REST;
            parrotRoam();
        }
    }
    if (p.st == PState::Peck) {
        tx = p.peckX; tz = p.peckZ;
        const float d = portableHypot(tx - p.x, tz - p.z);
        if (d < 0.5f) { speed = 0; alt = 0.3f; }   // down on the floor, pecking
        if (p.t > PARROT_PECK) {   // off with the doubloon
            // The doubloon nearest where it landed: a bounce can carry it on.
            size_t pick = coinsWorld.size();
            float nearest = 2.0f;
            for (size_t i = 0; i < coinsWorld.size(); ++i) {
                const float d2 = portableHypot(coinsWorld[i].x - p.peckX, coinsWorld[i].z - p.peckZ);
                if (d2 < nearest) { nearest = d2; pick = i; }
            }
            if (pick < coinsWorld.size()) coinsWorld.erase(coinsWorld.begin() + pick);
            p.st = PState::Fly; p.t = 0; p.spotT = 0; p.restT = PARROT_REST;
            parrotRoam();
        }
    }

    // Through doorways by the pathfinder, straight where it can see the target.
    p.repathT -= dt;
    const float wdx = p.wpx - p.x, wdz = p.wpz - p.z;
    if (p.repathT <= 0 || wdx * wdx + wdz * wdz < 0.2f) {
        p.repathT = 0.35f;
        int oi, ok;
        if (!world.lineOfSight(p.x, p.z, tx, tz) &&
            world.pathStep(cellOf(p.x), cellOf(p.z), cellOf(tx), cellOf(tz), oi, ok))
            { p.wpx = oi * CELL + 1.0f; p.wpz = ok * CELL + 1.0f; }
        else { p.wpx = tx; p.wpz = tz; }
    }
    const float fromX = p.x, fromZ = p.z;
    const float sx = p.wpx - p.x, sz = p.wpz - p.z, sl = portableHypot(sx, sz);
    if (sl > 0.05f && speed > 0) {
        const float step = fminf(sl, speed * dt);
        p.x += sx / sl * step; p.z += sz / sl * step;
    }
    const float floorY = world.groundAt(p.x, p.z, p.y);
    world.collideCircle(p.x, p.z, 0.2f, floorY);
    p.y += (floorY + alt - p.y) * fminf(1.0f, 4.0f * dt);
    if (dt > 1e-5f) { p.vx = (p.x - fromX) / dt; p.vz = (p.z - fromZ) / dt; }
    float face = p.yaw;
    if (p.vx * p.vx + p.vz * p.vz > 0.04f) face = portableAtan2(p.vz, p.vx);
    if ((p.st == PState::Call || (p.st == PState::Fly && sees)) && speed == 0) face = portableAtan2(pz - p.z, px - p.x);
    const float turn = 5.0f * dt;
    p.yaw = wrapAngle(p.yaw + clampf(wrapAngle(face - p.yaw), -turn, turn));
    // Wing beats: fast flying, slower hovering, slow on the floor.
    p.flap += dt * (alt < 1.0f && speed == 0 ? 2.0f : speed > 0 ? 11.0f : 7.0f);
    if (p.flap > 4096.0f) p.flap -= 4096.0f;
}
