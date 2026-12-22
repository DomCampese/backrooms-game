// Moth swarms on the Smiler's levels (Level 1, the theater, the casino). The
// Smiler will not come into light, so the lights are where the player is
// safe from it; a swarm under one working fitting in mothOdds() makes some of
// those lights a risk of their own. Where a swarm is, is a hash of the
// fitting (Sim::mothSwarmAt), so the sim and the drawing (port/draw.cpp)
// agree. Constants are in sim.h (MOTH_*). No rng: grng is not moved.
#include "../core/fp_strict.h"
#include "sim.h"
#include "../core/hash.h"
#include "../core/portable_math.h"
#include <cmath>

uint32_t Sim::mothOdds() const {
    const float ls = LEVEL_RULES[level].ls;
    const uint32_t odds = (uint32_t)(MOTH_AREA / (ls * ls) + 0.5f);
    return odds < 2 ? 2 : odds;
}

// The swarm under fitting (gx, gz), if it has one: a working fitting (no gap,
// not dead) whose hash with pickupSalt is 0 mod mothOdds(). `home` is where
// it hangs, MOTH_HANG m under the luminous plane.
bool Sim::mothSwarmAt(int gx, int gz, Vec3 &home) {
    if (!smilerLevel()) return false;
    if (ih(gx, gz, pickupSalt() ^ 0x307E5u) % mothOdds() != 0) return false;
    const LightFitting f = fittingAt(world, gx, gz);
    if (f.gap != FittingGap::None || f.dead) return false;
    home = { f.pos.x, f.pos.y - MOTH_HANG, f.pos.z };
    return true;
}

bool Sim::mothRestingAt(int gx, int gz) const {
    const uint64_t key = cellKey2(gx, gz);
    for (const auto &r : mothRestUntil)
        if (r.first == key && r.second > mothClock) return true;
    return false;
}

void Sim::updateMoths(float dt, double now) {
    mothClock += dt;
    mothBuzzT -= dt;
    if (mothEntry != levelEntries) {   // a new level or visit: every swarm back on its light
        mothEntry = levelEntries;
        moths = MothFlight{};
        mothRestUntil.clear();
    }
    mothsOnPlayer = mothsNear = false;
    if (!smilerLevel() || inMenu) { moths = MothFlight{}; return; }
    for (size_t i = 0; i < mothRestUntil.size();) {   // forget rests that have run out
        if (mothRestUntil[i].second <= mothClock) { mothRestUntil[i] = mothRestUntil.back(); mothRestUntil.pop_back(); }
        else ++i;
    }
    const float headY = eyeY - 0.15f;
    const bool lightsOn = blackoutCur > 0.5f;
    const bool lamp = flashCur > 0.5f;
    const float walked = portableHypot(velx, velz);

    // Out: chasing the player, circling a flare, or flying home.
    if (moths.mode != MothMode::Off) {
        // Home is flown straight; walls can stop it, so after 6 s it is home
        // whatever stands between.
        auto goHome = [&]() { moths.mode = MothMode::Home; moths.flare = -1; moths.t = 6.0f; };
        const float dx = px - moths.pos.x, dz = pz - moths.pos.z, d = portableHypot(dx, dz);
        if (moths.mode == MothMode::Chase) {
            moths.t -= dt;
            moths.lostT = world.lineOfSight(moths.pos.x, moths.pos.z, px, pz) ? 0.0f : moths.lostT + dt;
            if (deathT > 0 || moths.t <= 0 || moths.lostT >= MOTH_LOSE) goHome();
        }
        // A burning flare in sight draws a chasing or homing swarm to it.
        if (moths.mode != MothMode::Flare) {
            float nearest = MOTH_FLARE_R;
            for (int i = 0; i < MAXFLARES; i++) {
                const FlareProj &f = litFlares[i];
                if (!f.active || !f.onStorey || f.burn <= 0) continue;
                const float fd = portableHypot(f.x - moths.pos.x, f.z - moths.pos.z);
                if (fd >= nearest || !world.lineOfSight(moths.pos.x, moths.pos.z, f.x, f.z)) continue;
                nearest = fd; moths.flare = i;
            }
            if (nearest < MOTH_FLARE_R) moths.mode = MothMode::Flare;
        }
        if (moths.mode == MothMode::Flare) {
            const FlareProj &f = litFlares[moths.flare];
            if (!f.active || f.burn <= 0) goHome();
        }
        Vec3 target = moths.home;
        if (moths.mode == MothMode::Chase) target = { px, headY, pz };
        else if (moths.mode == MothMode::Flare) {
            const FlareProj &f = litFlares[moths.flare];
            target = { f.x, f.y + 0.5f, f.z };
        }
        const float tx = target.x - moths.pos.x, ty = target.y - moths.pos.y, tz = target.z - moths.pos.z;
        const float td = sqrtf(tx * tx + ty * ty + tz * tz);
        const float step = fminf(MOTH_SPEED * dt, td);
        if (td > 0.01f) {
            float nx = moths.pos.x + tx / td * step, nz = moths.pos.z + tz / td * step;
            // Walls and shut doors stop it; it flies over furniture.
            world.collideCircle(nx, nz, 0.2f, moths.pos.y - 0.4f);
            moths.pos.x = nx; moths.pos.z = nz;
            moths.pos.y += ty / td * step;
        }
        if (moths.mode == MothMode::Home) moths.t -= dt;
        if (moths.mode == MothMode::Home && (td < 0.05f || moths.t <= 0)) {
            mothRestUntil.push_back({ cellKey2(moths.gx, moths.gz), mothClock + MOTH_REST });
            moths.mode = MothMode::Off;
        }
        if (moths.mode == MothMode::Chase) {
            if (d < 3.0f) mothsOnPlayer = true;
            if (d < MOTH_BITE_R && fabsf(headY - moths.pos.y) < 1.0f && hurtT <= 0 && deathT <= 0)
                hurtPlayer(now, MOTH_HIT, "THE MOTHS", px, pz);   // from the player's own spot: no push
            fear = fmaxf(fear, 0.6f);
        }
        if (moths.mode != MothMode::Off && moths.mode != MothMode::Home && mothBuzzT <= 0) {
            mothBuzzT = MOTH_BUZZ_GAP;
            const float inv = d > 0.01f ? 1.0f / d : 0.0f;
            const float k = clampf(1.0f - d / 20.0f, 0.0f, 1.0f);
            play(Sfx::MothFlutter)
                .atPan(clampf((-dx * inv) * r2x + (-dz * inv) * r2z, -1.0f, 1.0f))
                .atPitch(0.9f + 0.2f * (float)(ih((int)(mothClock * 10.0f), 0, 0x307E6u) & 255) / 255.0f)
                .atVolume(0.15f + 0.7f * k * k);
        }
        if (moths.mode != MothMode::Off) return;   // one swarm out at a time
    }
    if (deathT > 0) return;

    // Resting swarms in the 3 x 3 fittings round the player: disturb one, or
    // let its flutter be heard.
    const float ls = LEVEL_RULES[level].ls;
    const int gx0 = (int)floorf(px / ls), gz0 = (int)floorf(pz / ls);
    float hearD = MOTH_HEAR, hearDx = 0, hearDz = 0;
    for (int ox = -1; ox <= 1; ox++) for (int oz = -1; oz <= 1; oz++) {
        Vec3 home;
        const int gx = gx0 + ox, gz = gz0 + oz;
        if (!mothSwarmAt(gx, gz, home) || mothRestingAt(gx, gz)) continue;
        const float dx = home.x - px, dz = home.z - pz, d = portableHypot(dx, dz);
        if (d > MOTH_LAMP_R + 0.5f || !world.lineOfSight(px, pz, home.x, home.z)) continue;
        bool stir = false;
        if (lightsOn) {
            const float dy = home.y - eyeY, d3 = sqrtf(d * d + dy * dy);
            const bool lit = lamp && d < MOTH_LAMP_R && d3 > 0.01f
                          && (dx * fwd.x + dy * fwd.y + dz * fwd.z) / d3 > MOTH_LAMP_COS;
            stir = (d < MOTH_DISTURB && walked > MOTH_CALM) || lit;
            if (d < MOTH_DISTURB + 1.5f && !stir) mothsNear = true;
            if (d < hearD) { hearD = d; hearDx = dx; hearDz = dz; }
        } else {
            stir = lamp && d < MOTH_LAMP_R;   // settled in the dark: only a torch wakes it
        }
        if (stir) {
            stirMoths(gx, gz, home);
            return;
        }
    }
    if (hearD < MOTH_HEAR && mothBuzzT <= 0) {
        mothBuzzT = MOTH_REST_BUZZ_GAP;
        const float inv = hearD > 0.01f ? 1.0f / hearD : 0.0f, k = 1.0f - hearD / MOTH_HEAR;
        play(Sfx::MothFlutter)
            .atPan(clampf((hearDx * inv) * r2x + (hearDz * inv) * r2z, -1.0f, 1.0f))
            .atPitch(1.15f)
            .atVolume(0.2f * k * k);
    }
}

// A resting swarm comes off its light at the player.
void Sim::stirMoths(int gx, int gz, const Vec3 &home) {
    moths.mode = MothMode::Chase;
    moths.gx = gx; moths.gz = gz;
    moths.home = home; moths.pos = home;
    moths.t = MOTH_CHASE; moths.lostT = 0; moths.flare = -1;
    mothsNear = false;
    fear = fmaxf(fear, 0.7f);
    deckNoteT = 2.6f; deckNote = "the moths come off the light.";
    mothBuzzT = 0;
}
