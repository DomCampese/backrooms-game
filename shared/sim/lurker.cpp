// The Poolrooms' lurker: something in the deep water that goes after a
// swimmer. It moves only through deep pool cells, so the dry walkways and the
// shallow water are where the player is safe. port/draw.cpp draws it under
// the surface and port/hud.cpp says what it is doing.
#include "../core/fp_strict.h"
#include "sim.h"
#include "../core/hash.h"
#include <cmath>
#include <algorithm>

namespace {
// A breadth-first flood through deep, open pool cells, LURK_ROUTE cells
// either side of (si, sk). from[] holds each reached cell's parent (-1 for
// none), and order[0..count) the cells in the order they were reached.
struct LurkFlood {
    static constexpr int R = Sim::LURK_ROUTE, W = 2 * R + 1;
    int si = 0, sk = 0, count = 0;
    int16_t from[W * W];
    int16_t order[W * W];
    int index(int ci, int ck) const {
        const int u = ci - si + R, v = ck - sk + R;
        return (u < 0 || v < 0 || u >= W || v >= W) ? -1 : v * W + u;
    }
    int ci(int c) const { return si + c % W - R; }
    int ck(int c) const { return sk + c / W - R; }
};
LurkFlood gLurkFlood;

void floodDeep(Sim &sim, int si, int sk) {
    LurkFlood &f = gLurkFlood;
    f.si = si; f.sk = sk; f.count = 0;
    for (int i = 0; i < LurkFlood::W * LurkFlood::W; i++) f.from[i] = -1;
    if (!sim.lurkDeep(si, sk)) return;
    const int start = f.index(si, sk);
    f.from[start] = (int16_t)start;
    f.order[f.count++] = (int16_t)start;
    static const int DI[4] = { 1, -1, 0, 0 }, DK[4] = { 0, 0, 1, -1 };
    for (int head = 0; head < f.count; head++) {
        const int c = f.order[head], ci = f.ci(c), ck = f.ck(c);
        for (int d = 0; d < 4; d++) {
            const int ai = ci + DI[d], ak = ck + DK[d], n = f.index(ai, ak);
            if (n < 0 || f.from[n] >= 0) continue;
            if (!sim.lurkDeep(ai, ak) || !sim.world.canStep(ci, ck, ai, ak)) continue;
            f.from[n] = (int16_t)c;
            f.order[f.count++] = (int16_t)n;
        }
    }
}
}

bool Sim::lurkDeep(int ci, int ck) {
    return world.poolAt(ci, ck) && world.floorY(ci, ck) <= LURK_DEEP;
}

void Sim::bulletHitsLurker() {
    play(Sfx::Hit).atPitch(0.7f);
    play(Sfx::SplashIn, 0).atVolume(0.7f);
    lurk.st = LState::Gone;
    lurk.rest = LURK_SHOT_REST;
    lurkWet = 0;
    lurkPull = 0;
    deckNoteT = 2.6f; deckNote = "it sinks away into the deep water.";
}

void Sim::updateLurker(const InputFrame &in, float dt, double now) {
    Lurker &L = lurk;
    if (lurkEntry != levelEntries) {   // a new level or visit: the water is quiet
        lurkEntry = levelEntries;
        lurkRng = Rng(hash64((uint64_t)world.seed ^ ((uint64_t)level << 40) ^ ((uint64_t)world.visit << 48) ^ 0x1E4CULL));
        L = Lurker{};
        lurkWet = 0;
    }
    lurkPull = 0;
    if (level != 2 || inMenu || deathT > 0) { if (L.st == LState::Grab) L.st = LState::Back; return; }

    const bool inWater = world.poolAt(cellOf(px), cellOf(pz)) && py < WATER_Y - 0.08f;
    if (L.st == LState::Gone) {
        L.rest = fmaxf(0.0f, L.rest - dt);
        if (swimming && L.rest <= 0) lurkWet += dt;
        if (lurkWet < lurkWake()) return;
        // Wake in a deep cell joined to the player's through deep water,
        // LURK_SPAWN_NEAR..FAR m off: one draw picks among those cells in the
        // order the flood reached them. None: it waits a second and looks again.
        bool placed = false;
        floodDeep(*this, cellOf(px), cellOf(pz));
        const LurkFlood &f = gLurkFlood;
        int fits[LurkFlood::W * LurkFlood::W], nFits = 0;
        for (int n = 0; n < f.count; n++) {
            const float cx = (f.ci(f.order[n]) + 0.5f) * CELL - px, cz = (f.ck(f.order[n]) + 0.5f) * CELL - pz;
            const float d2 = cx * cx + cz * cz;
            if (d2 >= LURK_SPAWN_NEAR * LURK_SPAWN_NEAR && d2 <= LURK_SPAWN_FAR * LURK_SPAWN_FAR) fits[nFits++] = f.order[n];
        }
        const float pick = lurkRng.f01();
        if (nFits > 0) {
            const int c = fits[std::min(nFits - 1, (int)(pick * nFits))], ci = f.ci(c), ck = f.ck(c);
            L = Lurker{};
            L.st = LState::Hunt;
            L.x = (ci + 0.5f) * CELL; L.z = (ck + 0.5f) * CELL;
            L.y = world.floorY(ci, ck) + 0.45f;
            L.yaw = portableAtan2(pz - L.z, px - L.x);
            placed = true;
        }
        if (!placed) { lurkWet = lurkWake() - 1.0f; return; }   // try again in a second
        deckNoteT = 2.6f; deckNote = "something moved in the deep water.";
        L.pulseT = 0;
    }

    // One step toward (tx, tz) at `speed`, through deep cells only: the whole
    // step, else along x, else along z. Walls stop it as they stop a body.
    auto swimTo = [&](float tx, float tz, float speed) {
        const float dx = tx - L.x, dz = tz - L.z, d = portableHypot(dx, dz);
        if (d < 1e-3f) return;
        const float s = fminf(speed * dt, d);
        const float nx = L.x + dx / d * s, nz = L.z + dz / d * s;
        float bx = L.x, bz = L.z;
        if (lurkDeep(cellOf(nx), cellOf(nz))) { bx = nx; bz = nz; }
        else if (lurkDeep(cellOf(nx), cellOf(L.z))) bx = nx;
        else if (lurkDeep(cellOf(L.x), cellOf(nz))) bz = nz;
        const float fy = world.floorY(cellOf(bx), cellOf(bz));
        world.collideCircle(bx, bz, LURK_R, fy);
        if (!lurkDeep(cellOf(bx), cellOf(bz))) return;
        L.x = bx; L.z = bz;
        L.yaw = portableAtan2(dz, dx);
    };

    // The next cell on the shortest way through deep water to the player's
    // cell: the flood runs from the player, so it is the lurker's cell's
    // parent. False when the player's cell is not deep or the lurker's is not
    // reached within LURK_ROUTE cells.
    auto route = [&](int &ni, int &nk) {
        floodDeep(*this, cellOf(px), cellOf(pz));
        const LurkFlood &f = gLurkFlood;
        const int c = f.index(cellOf(L.x), cellOf(L.z));
        if (c < 0 || f.from[c] < 0) return false;
        ni = f.ci(f.from[c]); nk = f.ck(f.from[c]);
        return true;
    };

    const float dx = px - L.x, dz = pz - L.z, dist = portableHypot(dx, dz);
    L.t += dt;
    L.swim += dt * (L.st == LState::Grab ? 9.0f : 4.0f);
    switch (L.st) {
    case LState::Hunt: case LState::Wait: {
        L.st = inWater ? LState::Hunt : LState::Wait;
        bool reached = false;
        if (L.st == LState::Hunt) {
            int ni, nk;
            reached = route(ni, nk);
            if (!reached) swimTo(px, pz, LURK_SPEED);   // toward them, as far as the water goes
            else if (ni == cellOf(px) && nk == cellOf(pz)) swimTo(px, pz, LURK_SPEED);
            else swimTo((ni + 0.5f) * CELL, (nk + 0.5f) * CELL, LURK_SPEED);
        } else {   // the player is out: it turns slow circles where it is
            const float a = L.yaw + 0.9f * dt;
            swimTo(L.x + portableCos(a), L.z + portableSin(a), LURK_CIRCLE);
            L.yaw = a;
        }
        // Out of the water, or in water it cannot reach: it gives up in time.
        if (!reached) L.outT += dt;
        else L.outT = 0;
        if (L.outT > LURK_PATIENCE) {
            L.st = LState::Gone; L.rest = LURK_REST; lurkWet = 0;
            return;
        }
        if (inWater && portableHypot(px - L.x, pz - L.z) < LURK_GRAB_R && fabsf(py - L.y) < 2.2f && hurtT <= 0) {
            L.st = LState::Grab; L.hold = LURK_HOLD; L.t = 0;
            play(Sfx::SplashIn, 1).atVolume(0.9f).atPitch(0.8f);
            fear = 1.0f;
            if (hurtPlayer(now, LURK_HIT, "THE DEEP WATER", px, pz)) return;
        }
        break;
    }
    case LState::Grab: {
        // It holds on under the player; each kick shortens the hold.
        if (in.jumpPressed) L.hold -= LURK_KICK;
        L.hold -= dt;
        L.x += (px - L.x) * fminf(1.0f, 8.0f * dt);
        L.z += (pz - L.z) * fminf(1.0f, 8.0f * dt);
        lurkPull = 1;
        if (L.hold <= 0 || !inWater) {
            L.st = LState::Back; L.t = 0; lurkPull = 0;
            play(Sfx::SplashOut, 0).atVolume(0.6f).atPitch(0.85f);
        }
        break;
    }
    case LState::Back: {
        // Away from the player (along its own heading when it is under
        // them), then gone for LURK_AGAIN s and another LURK_WAKE of swimming.
        if (dist > 0.05f) swimTo(L.x - dx, L.z - dz, LURK_SPEED * 0.8f);
        else swimTo(L.x + portableCos(L.yaw), L.z + portableSin(L.yaw), LURK_SPEED * 0.8f);
        if (L.t > LURK_BACK) { L.st = LState::Gone; L.rest = LURK_AGAIN; lurkWet = 0; return; }
        break;
    }
    case LState::Gone: break;
    }

    // It keeps under the surface, half a metre off the floor; holding the
    // player it is at their feet.
    const float floorHere = world.floorY(cellOf(L.x), cellOf(L.z));
    const float wantY = L.st == LState::Grab ? py + 0.1f : fminf(floorHere + 0.45f, WATER_Y - 0.5f);
    L.y += (wantY - L.y) * fminf(1.0f, 3.0f * dt);

    // The pulse: closer, faster and louder, panned by bearing.
    if (dist < LURK_HEAR) {
        L.pulseT -= dt;
        if (L.pulseT <= 0) {
            const float near = (1 - dist / LURK_HEAR) * (1 - dist / LURK_HEAR);
            const float inv = dist > 1e-4f ? 1 / dist : 0;
            const float pan = clampf((-dx * r2x - dz * r2z) * inv, -1.0f, 1.0f);
            play(Sfx::LurkPulse).atPan(pan).atVolume(0.25f + 0.75f * near);
            L.pulseT = 0.7f + 0.9f * dist / LURK_HEAR;
        }
    }
}
