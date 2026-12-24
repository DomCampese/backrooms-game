// Held items: the revolver and its rounds, flares, and shooting the party balloons.
#include "../core/fp_strict.h"
#include "sim.h"
#include <algorithm>
#include <cmath>

void Sim::updateAim(bool held, float dt) {
    aiming = held && weapon == WEAPON_REVOLVER && reloadT <= 0 &&
        drinkT <= 0 && deathT <= 0 && winT <= 0 && !paused && !inMenu;
    float target = aiming ? 1.0f : 0.0f;
    // Fixed travel time, the same at any frame rate.
    aimBlend += clampf(target - aimBlend, -dt / 0.16f, dt / 0.20f);
    if (weapon != WEAPON_REVOLVER || reloadT > 0 || drinkT > 0) aimBlend = 0;
}

bool Sim::canReload() const {
    return !aiming && aimBlend <= 0 && weapon == WEAPON_REVOLVER &&
        ammo < MAXAMMO && reloadT <= 0 && drinkT <= 0 && deathT <= 0 && winT <= 0;
}

bool Sim::weaponAvailable(int w) const {
    if (w == WEAPON_REVOLVER) return hasRevolver;
    if (w == WEAPON_CIGS) return hasCigs && level == CASINO;
    return true;
}

void Sim::updateWeapons(const InputFrame &in, float dt, double now) {
    if (in.pickHands) weapon = WEAPON_HANDS;
    if (in.pickRevolver && hasRevolver) weapon = WEAPON_REVOLVER;
    if (in.pickFlare) weapon = WEAPON_FLARE;
    if (in.pickDeck) weapon = WEAPON_DECK;
    if (in.pickCigs && weaponAvailable(WEAPON_CIGS)) weapon = WEAPON_CIGS;
    wheelCd = fmaxf(0, wheelCd - dt);
    // The wheel runs the loop both ways: +1 forward, -1 as +(N-1) to stay positive.
    if (wheelCd <= 0 && fabsf(in.wheel) > 0.5f) {
        int step = in.wheel > 0 ? 1 : WEAPON_COUNT - 1;
        weapon = (weapon + step) % WEAPON_COUNT;
        while (!weaponAvailable(weapon)) weapon = (weapon + step) % WEAPON_COUNT;
        wheelCd = 0.25f;
    }
    updateAim(in.playing && in.aim, dt);
    // A touch AIM latches, so a refused aim must drop the latch or the button
    // stays lit with the gun lowered. A reload keeps it: the sights rise when
    // the reload ends, as when RMB is held through a reload.
    if (!aiming && !(weapon == WEAPON_REVOLVER && reloadT > 0)) dropAimLatch = true;
    gunCd = fmaxf(0, gunCd - dt);
    muzzleT = fmaxf(0, muzzleT - dt);
    muzzleSmoke = fmaxf(0, muzzleSmoke - dt * 0.7f);
    recoil += (0 - recoil) * fminf(1, 10 * dt);
    if (reloadT > 0) {
        reloadT -= dt;
        if (reloadT <= 0) { ammo = MAXAMMO; play(Sfx::Click).atPitch(1.15f); }
    }
    if (weapon == WEAPON_REVOLVER && in.playing && in.fire && deathT <= 0 && reloadT <= 0 && gunCd <= 0 &&
        drinkT <= 0) {
        if (ammo <= 0) { play(Sfx::Click).atPitch(0.7f); gunCd = 0.25f; }  // dry fire
        else {
            ammo--; gunCd = SHOT_INTERVAL; muzzleT = MUZZLE_FLASH; recoil = 1.0f; muzzleSmoke = 1.0f;
            play(Sfx::Shot);
            fireBullet();
            // A shot is loud: it brings the hunter's spawn forward, or alerts him.
            if (ent.st == EState::Hidden) ent.nextSpawn = fmin(ent.nextSpawn, now + 5 + grng.f01() * 6);
            else if (ent.st == EState::Stalk) ent.gaze += 0.8f;
        }
    }
    tossCd = fmaxf(0, tossCd - dt);
    if (weapon == WEAPON_HANDS && in.playing && in.fire && coins > 0 && tossCd <= 0 && deathT <= 0 &&
        drinkT <= 0 && !inMenu) tossCoin();
    updateTossedCoins(dt);
    if (in.reload && in.playing && canReload()) {
        reloadT = RELOAD_TIME;
        play(Sfx::Click).atPitch(0.95f);
    }
}

// A doubloon thrown from the eye along the view. It costs the doubloon until
// the player picks it up where it lands.
void Sim::tossCoin() {
    coins--;
    tossCd = TOSS_GAP;
    TossedCoin c;
    c.x = px + fwd.x * 0.3f; c.y = eyeY - 0.1f; c.z = pz + fwd.z * 0.3f;
    c.vx = fwd.x * TOSS_SPEED; c.vy = fwd.y * TOSS_SPEED + TOSS_LIFT; c.vz = fwd.z * TOSS_SPEED;
    coinsFlying.push_back(c);
    play(Sfx::Click).atPitch(1.9f).atVolume(0.35f);
}

// The flare's flight (gravity 18 m/s2, walls reflect at 0.35) with a lighter
// bounce. Each hard landing clinks and is a noise at that spot; a slow one
// leaves the doubloon on the floor.
void Sim::updateTossedCoins(float dt) {
    coinNoiseT = fmaxf(0, coinNoiseT - dt);
    for (size_t i = 0; i < coinsFlying.size();) {
        TossedCoin &c = coinsFlying[i];
        c.vy -= 18.0f * dt;
        c.x += c.vx * dt; c.y += c.vy * dt; c.z += c.vz * dt;
        float cx = c.x, cz = c.z;
        world.collideCircle(c.x, c.z, 0.04f, c.y);
        if (fabsf(cx - c.x) > 1e-5f) c.vx *= -0.35f;
        if (fabsf(cz - c.z) > 1e-5f) c.vz *= -0.35f;
        float fg = world.groundAt(c.x, c.z, c.y);
        if (c.y < fg + 0.02f && c.vy < 0) {
            c.y = fg + 0.02f;
            if (c.vy < -2.0f) {
                float ddx = c.x - px, ddz = c.z - pz, d = sqrtf(ddx * ddx + ddz * ddz);
                float inv = d > 0.01f ? 1.0f / d : 0.0f;
                play(Sfx::CoinDrop)
                    .atPan(clampf((ddx * inv) * r2x + (ddz * inv) * r2z, -1.0f, 1.0f))
                    .atPitch(0.95f + 0.1f * clampf(-c.vy / 8.0f, 0.0f, 1.0f))
                    .atVolume(clampf(1.6f / (1.0f + 0.06f * d * d), 0.12f, 0.8f) * clampf(-c.vy / 6.0f, 0.3f, 1.0f));
                coinNoiseT = COIN_NOISE_TIME; coinNoiseX = c.x; coinNoiseZ = c.z;
                c.vy *= -0.35f; c.vx *= 0.5f; c.vz *= 0.5f;
            } else {
                coinsWorld.push_back({ c.x, fg, c.z });
                coinsFlying.erase(coinsFlying.begin() + i);
                continue;
            }
        }
        ++i;
    }
}

// Along the sight ray, so the front blade is the aim point.
void Sim::fireBullet() {
    Vec3 origin{headX(), eyeY, headZ()};   // a shot from a peek leaves from the head
    bullets.push_back({origin, origin, normalize(fwd), 60.0f, 0.0f});
}

// Rounds travel at 220 m/s and test the whole segment each tick. Level
// geometry, actors and balloons compete for one nearest hit, so a round hits
// one thing.
void Sim::updateBullets(float dt) {
    for (auto &impact : bulletImpacts) impact.life -= dt;
    bulletImpacts.erase(std::remove_if(bulletImpacts.begin(), bulletImpacts.end(),
        [](const BulletImpact &i) { return i.life <= 0; }), bulletImpacts.end());
    for (auto &bullet : bullets) {
        if (bullet.remaining <= 0) { bullet.fade -= dt; continue; }
        float travel = fminf(220.0f * dt, bullet.remaining);
        Ray3 ray{bullet.pos, bullet.direction};
        float nearest = travel;
        bool hit = false;
        int target = -1;             // -1 level geometry, 0 the hunter, 1 the Mannequin, 2 the Usher, 3 the parrot, 4 the lurker, 5 a camera (camHit), 6 a light fitting (fitHit), -2 a balloon
        int camHit = -1;
        World::FittingRef fitHit{ 0, 0, 0 };
        Vec3 normal = negate(bullet.direction);
        if (tracer && tracer->nearestSolid(ray, nearest, normal)) hit = true;
        if (rayHitsFitting(ray, nearest, normal, fitHit)) { hit = true; target = 6; }
        auto body = [&](float x, float z, float y, float h, float radius, int id) {
            RayHit c = rayBox(ray, {{x - radius, y, z - radius}, {x + radius, y + h, z + radius}});
            if (c.hit && c.distance >= 0 && c.distance <= nearest) {
                nearest = c.distance; normal = c.normal; target = id; hit = true;
            }
        };
        if (ent.st == EState::Stalk || ent.st == EState::Chase || ent.st == EState::Flee)
            body(ent.x, ent.z, ent.dispY, 1.95f, 0.55f, 0);
        if (mannequin.active && mannequin.storey == world.storey)
            body(mannequin.pos.x, mannequin.pos.z, mannequin.pos.y, 2.2f, 0.35f, 1);
        if (usher.st == UState::Patrol || usher.st == UState::Spot)
            body(usher.x, usher.z, usher.dispY, 2.1f, 0.4f, 2);
        if (parrot.st == PState::Fly || parrot.st == PState::Call || parrot.st == PState::Peck)
            body(parrot.x, parrot.z, parrot.y - 0.14f, 0.3f, 0.2f, 3);   // the parrot: body and spread wings
        if (level == 2 && lurk.st != LState::Gone)
            body(lurk.x, lurk.z, lurk.y - 0.25f, 0.5f, 0.45f, 4);   // the lurker, under the surface
        for (size_t i = 0; i < cams.size(); i++) {   // the casino's cameras
            const SecurityCam &cm = cams[i];
            if (cm.broken) continue;
            const Vec3 lo{ cm.pos.x - CAM_BOX, cm.pos.y - CAM_BOX, cm.pos.z - CAM_BOX };
            const Vec3 hi{ cm.pos.x + CAM_BOX, cm.pos.y + CAM_BOX, cm.pos.z + CAM_BOX };
            RayHit c = rayBox(ray, { lo, hi });
            if (c.hit && c.distance >= 0 && c.distance <= nearest) {
                nearest = c.distance; normal = c.normal; target = 5; camHit = (int)i; hit = true;
            }
        }
        // Balloons up to the nearest solid hit, in steps shorter than their radius.
        if (level == LEVEL_FUN) for (float d = 0; d < nearest; d += 0.1f) {
            if (popBalloonAt(add(ray.position, scale(ray.direction, d)))) {
                nearest = d; hit = true; target = -2; break;
            }
        }
        bullet.tail = bullet.pos;
        bullet.pos = add(ray.position, scale(ray.direction, nearest));
        bullet.remaining -= nearest;
        bullet.fade = 0.055f;
        if (!hit) continue;
        bullet.remaining = 0;
        // A body (0-4) bleeds; a camera or a fitting sparks like a wall.
        bulletImpacts.push_back({add(bullet.pos, scale(normal, 0.012f)), normal, 0.24f, target >= 0 && target <= 4});
        if (target == 0) bulletHitsHunter();
        else if (target == 1) mannequin.stagger = 1.2f;
        else if (target == 2) bulletHitsUsher();
        else if (target == 3) bulletHitsParrot();
        else if (target == 4) bulletHitsLurker();
        else if (target == 5) bulletHitsCamera(camHit);
        else if (target == 6) bulletHitsFitting(fitHit);
    }
    bullets.erase(std::remove_if(bullets.begin(), bullets.end(),
        [](const Bullet &b) { return b.remaining <= 0 && b.fade <= 0; }), bullets.end());
}

void Sim::bulletHitsHunter() {
    ent.hp--;
    if (ent.hp <= 0) {
        play(Sfx::Kill);
        killT = 3.0f; killCount++;
        ent.st = EState::Die; ent.life = 0;
        for (int c2 = 0; c2 < 5; c2++) {   // he drops his doubloons
            float aa = c2 * 1.2566f + grng.f01();
            coinsWorld.push_back({ ent.x + portableCos(aa) * 0.5f, ent.dispY, ent.z + portableSin(aa) * 0.5f });
        }
        bankRecords();
    } else {
        // Pushed back and staggered, and he now knows where the player is.
        play(Sfx::Hit);
        float ex = ent.x - px, ez = ent.z - pz;
        float dd = sqrtf(ex * ex + ez * ez);
        if (dd > 0.01f) { ent.x += ex / dd * 0.5f; ent.z += ez / dd * 0.5f; }
        world.collideCircle(ent.x, ent.z, 0.38f, ent.dispY);
        ent.stagger = 0.45f;
        if (ent.st != EState::Chase) {
            ent.st = EState::Chase;
            ent.life = 0; ent.repathT = 0;
            hunterNotice(px, pz);
        }
    }
}

bool Sim::anyFlareLit() const {
    for (const FlareProj &f : litFlares) if (f.active) return true;
    return false;
}

// Horizontal distance only; callers only need it on one storey.
const FlareProj *Sim::nearestLitFlare(float x, float z) const {
    const FlareProj *pick = nullptr;
    float pickD2 = 1e30f;
    for (const FlareProj &f : litFlares) {
        if (!f.active) continue;
        if (!f.onStorey) continue;   // a flare on the storey below does not affect this one
        float dx = f.x - x, dz = f.z - z, d2 = dx * dx + dz * dz;
        if (d2 < pickD2) { pickD2 = d2; pick = &f; }
    }
    return pick;
}

float Sim::flarePresence(const FlareProj &f, float x, float z) {
    if (!f.active) return 0.0f;
    if (!f.onStorey) return 0.0f;
    float dx = f.x - x, dz = f.z - z;
    return clampf(f.burn / FLAREFADE, 0, 1) / (1.0f + FLAREFALL * (dx * dx + dz * dz));
}

// By presence, not distance. A nearly burnt-out flare close to the player
// would otherwise keep the light from a fresh one further away, and the light
// would jump when it went out.
const FlareProj *Sim::dominantFlare(float x, float z) const {
    const FlareProj *pick = nullptr;
    float pickP = 0.0f;
    for (const FlareProj &f : litFlares) {
        float p = flarePresence(f, x, z);
        if (p > pickP) { pickP = p; pick = &f; }
    }
    return pick;
}

void Sim::updateFlare(const InputFrame &in, float dt, double now) {
    if (in.playing && deathT <= 0 && flares > 0 && drinkT <= 0 &&
        (in.throwFlare || (weapon == WEAPON_FLARE && in.fire))) {
        flares--;
        // A free slot, or else the flare with least burn left. Overwriting a
        // burning flare made it disappear mid-burn, with its light and sound.
        FlareProj *slot = nullptr;
        for (FlareProj &f : litFlares) {
            if (!f.active) { slot = &f; break; }
            if (!slot || f.burn < slot->burn) slot = &f;
        }
        FlareProj &fl = *slot;
        fl.active = true; fl.flying = true; fl.burn = FLAREBURN;
        fl.x = px + fwd.x * 0.4f; fl.y = eyeY - 0.15f; fl.z = pz + fwd.z * 0.4f;
        fl.vx = fwd.x * 10.5f; fl.vz = fwd.z * 10.5f; fl.vy = fwd.y * 10.5f + 2.4f;
        play(Sfx::FlareStrike);
        if (ent.st == EState::Hidden) ent.nextSpawn = fmin(ent.nextSpawn, now + 12 + grng.f01() * 10);  // the strike sound brings his spawn forward
    }
    float hiss = 0;
    for (FlareProj &flare : litFlares) {
        if (!flare.active) continue;
        if (flare.flying && !flyFlare(flare, dt)) continue;
        flare.burn -= dt;
        if (flare.burn <= 0) { flare.active = false; continue; }
        // A flare on the storey below burns and is drawn, but does not light or
        // ward this storey.
        flare.onStorey = world.storeyH <= 0.0f || (flare.y > -0.6f && flare.y < world.storeyH - 0.2f);
        // One hiss channel: the flare with most presence plays it, the same one
        // the renderer uses for the point light.
        hiss = fmaxf(hiss, flarePresence(flare, px, pz));
    }
    ambience.hiss = hiss;
    if (flares >= MAXFLARES) nextFlareRegen = now + FLARE_REGEN;
    else if (now > nextFlareRegen) { flares++; nextFlareRegen = now + FLARE_REGEN; }
}

bool Sim::flyFlare(FlareProj &flare, float dt) {
    flare.vy -= 18.0f * dt;
    flare.x += flare.vx * dt; flare.y += flare.vy * dt; flare.z += flare.vz * dt;
    float ox = flare.x, oz = flare.z;
    world.collideCircle(flare.x, flare.z, 0.07f, flare.y);
    if (fabsf(ox - flare.x) > 1e-5f) flare.vx *= -0.35f;   // bounce off walls
    if (fabsf(oz - flare.z) > 1e-5f) flare.vz *= -0.35f;
    float fg = world.groundAt(flare.x, flare.z, flare.y);
    if (flare.y < fg + 0.04f && flare.vy < 0) {
        flare.y = fg + 0.04f;
        if (flare.vy < -2.0f) { flare.vy *= -0.30f; flare.vx *= 0.55f; flare.vz *= 0.55f; }
        else { flare.flying = false; flare.vx = flare.vy = flare.vz = 0; }
    }
    if (world.poolAt(cellOf(flare.x), cellOf(flare.z)) && flare.y < -0.10f) {
        play(Sfx::SplashOut, grng.ri(0, 2)).atPitch(1.3f).atVolume(0.7f);
        flare.active = false;
        return false;
    }
    return true;
}

// LEVEL FUN's ceiling balloon in this cell, if there is one and it is not popped.
bool Sim::balloonAt(int a, int b, Vec3 &out) {
    if (level != LEVEL_FUN) return false;
    if (poppedBalloons.count(cellKey2(a, b))) return false;
    uint32_t h = ih(a, b, pickupSalt() ^ 0xBA11u);
    if (h % 17 != 0 || world.pillarAt(a, b)) return false;
    out = { a * CELL + 1.0f + (((h >> 4) & 7) / 7.0f - 0.5f) * 0.9f,
            world.wallH - 0.21f,
            b * CELL + 1.0f + (((h >> 7) & 7) / 7.0f - 0.5f) * 0.9f };
    return true;
}

// Ignores the renderer's sway, which is small compared with the hit radius.
int Sim::tableBalloonBunch(int a, int b, Vec3 *pos, uint8_t *colours, Vec3 &tie) {
    if (level != LEVEL_FUN || world.propAt(a, b) != PROP_PARTY_TABLE) return 0;
    uint32_t h = ih(a, b, pickupSalt() ^ 0x8A11u);
    if (h % 3 != 0) return 0;                       // most tables, not all
    float tx = a * CELL + 1.0f, tz = b * CELL + 1.0f;
    float ty = world.floorY(a, b) + 0.74f;          // tied at the tabletop
    tie = { tx, ty, tz };
    int nb = 2 + (int)(h % 3);
    for (int k = 0; k < nb; k++) {
        uint32_t bh = h * 2246822519u + (uint32_t)k * 2654435761u;
        float ox = (((bh >> 3) & 7) / 7.0f - 0.5f) * 0.42f;
        float oz = (((bh >> 7) & 7) / 7.0f - 0.5f) * 0.42f;
        float by = ty + 1.15f + (((bh >> 11) & 3) * 0.06f);
        pos[k] = { tx + ox, by, tz + oz };
        if (colours) colours[k] = (uint8_t)((bh >> 13) % PARTY_COLOURS);
    }
    return nb;
}

bool Sim::popBalloonAt(Vec3 point) {
    if (level != LEVEL_FUN) return false;
    auto burst = [&](Vec3 at, uint8_t base, int n) {
        for (int c2 = 0; c2 < n; c2++) {
            float aa = grng.f01() * TAU, sp = 1.2f + grng.f01() * 2.2f;
            confetti.push_back({ at, { portableCos(aa) * sp, 0.6f + grng.f01() * 1.6f, portableSin(aa) * sp },
                                 1.3f + grng.f01() * 0.9f,
                                 grng.f01() < 0.5f ? base : (uint8_t)(c2 % PARTY_COLOURS) });
        }
    };
    float wx = point.x, wy = point.y, wz = point.z;
    int a = cellOf(wx), b = cellOf(wz);
    for (int dx = -1; dx <= 1; dx++) for (int dz = -1; dz <= 1; dz++) {
        int ca = a + dx, cb = b + dz;
        Vec3 bp;
        if (balloonAt(ca, cb, bp)) {   // a lone ceiling balloon
            float ex = bp.x - wx, ey = bp.y - wy, ez = bp.z - wz;
            if (ex * ex + ey * ey + ez * ez <= 0.24f * 0.24f) {
                poppedBalloons.insert(cellKey2(ca, cb));
                play(Sfx::Pop).atPitch(0.9f + grng.f01() * 0.3f).atPan(0);
                burst(bp, (uint8_t)((ih(ca, cb, pickupSalt() ^ 0xBA11u) >> 10) % PARTY_COLOURS), 16);
                return true;
            }
        }
        if (!poppedTableBunches.count(cellKey2(ca, cb))) {   // a table bunch: all of it pops
            Vec3 bpos[4], tie; uint8_t bcol[4];
            int nb = tableBalloonBunch(ca, cb, bpos, bcol, tie);
            for (int k = 0; k < nb; k++) {
                float ex = bpos[k].x - wx, ey = bpos[k].y - wy, ez = bpos[k].z - wz;
                if (ex * ex + ey * ey + ez * ez > 0.26f * 0.26f) continue;
                poppedTableBunches.insert(cellKey2(ca, cb));
                play(Sfx::Pop).atPitch(0.95f + grng.f01() * 0.3f).atPan(0);
                for (int j = 0; j < nb; j++) burst(bpos[j], bcol[j], 11);
                return true;
            }
        }
    }
    return false;
}
