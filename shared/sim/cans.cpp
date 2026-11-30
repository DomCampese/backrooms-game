// Empty cans as alarms. Each drink of almond water leaves its can, and with
// empty hands the reload input stands one on the floor. Whatever walks into a
// standing can knocks it over, and the player hears where: the hunter and the
// Usher do not see them. A player who walks into one at more than a crouched
// walk knocks it over too, and that is a noise the hunter hears. Constants
// are in sim.h (CAN_*).
#include "../core/fp_strict.h"
#include "sim.h"
#include "../core/portable_math.h"
#include <cmath>

// The can the player sets down: CAN_SET_AHEAD m along the view on the ground
// plane, on open floor the player can see from where they stand. Refused
// (a click and no can spent) on a pool, a flight or over a hole, past a wall,
// or with CAN_SET_MAX already standing on this level.
void Sim::setCan() {
    float x = px + f2x * CAN_SET_AHEAD, z = pz + f2z * CAN_SET_AHEAD;
    const int a = cellOf(x), b = cellOf(z);
    bool ok = (int)cans.size() < CAN_SET_MAX && !world.poolAt(a, b) && !world.pillarAt(a, b) &&
              world.lineOfSight(px, pz, x, z);
    if (ok && world.storeyH > 0.0f && (world.vflagAt(a, b) & (VF_STAIR | VF_HOLE))) ok = false;
    float y = 0;
    if (ok) {
        y = world.groundAt(x, z, py);
        float cx = x, cz = z;
        world.collideCircle(x, z, 0.05f, y);   // off a prop or a jamb
        if (fabsf(cx - x) > 0.3f || fabsf(cz - z) > 0.3f || fabsf(y - py) > 0.4f) ok = false;
    }
    if (!ok) { play(Sfx::Click).atPitch(0.6f).atVolume(0.4f); return; }
    SetCan c;
    c.x = x; c.z = z; c.y = world.groundAt(x, z, py);
    c.yaw = yaw;   // the label toward the player
    c.storey = world.storey;
    cans.push_back(c);
    emptyCans--;
    play(Sfx::CanSet).atVolume(0.7f);
}

// Over, sliding along (dirX, dirZ) at CAN_SLIDE. Heard from where it falls:
// level (1 - d / CAN_HEAR_M)^2, halved with no line of sight, panned by
// bearing. Knocked by the player it is a noise; by anything else it is an
// alarm the HUD points to.
void Sim::knockCan(SetCan &c, float fromX, float fromZ, float dirX, float dirZ, bool byPlayer) {
    float dl = portableHypot(dirX, dirZ);
    if (dl < 0.05f) { dirX = c.x - fromX; dirZ = c.z - fromZ; dl = portableHypot(dirX, dirZ); }
    if (dl < 0.01f) { dirX = 1; dirZ = 0; dl = 1; }
    c.vx = dirX / dl * CAN_SLIDE; c.vz = dirZ / dl * CAN_SLIDE;
    c.yaw = portableAtan2(dirZ, dirX) + 1.4f;   // across the way it rolls
    c.spin = c.tipped ? 6.0f : 9.0f;
    c.tipped = true;
    float ddx = c.x - px, ddz = c.z - pz, d = portableHypot(ddx, ddz);
    float inv = d > 0.01f ? 1.0f / d : 0.0f;
    float lv = clampf(1.0f - d / CAN_HEAR_M, 0.0f, 1.0f);
    lv *= lv;
    if (!byPlayer && !world.lineOfSight(px, pz, c.x, c.z)) lv *= 0.5f;
    if (lv > 0.01f)
        play(Sfx::CanKick, (int)(fabsf(c.x * 7.3f + c.z * 3.1f)) & 1)
            .atPan(clampf((ddx * inv) * r2x + (ddz * inv) * r2z, -1.0f, 1.0f))
            .atVolume(0.2f + 0.8f * lv);
    if (byPlayer) { canNoiseT = CAN_NOISE_TIME; canNoiseX = c.x; canNoiseZ = c.z; }
    else { canAlarmT = CAN_ALARM_TIME; canAlarmX = c.x; canAlarmZ = c.z; }
}

void Sim::updateCans(const InputFrame &in, float dt) {
    canNoiseT = fmaxf(0.0f, canNoiseT - dt);
    canAlarmT = fmaxf(0.0f, canAlarmT - dt);
    canNear = false;
    if (inMenu) return;
    if (weapon == WEAPON_HANDS && in.playing && in.reload && emptyCans > 0 && deathT <= 0 && winT <= 0 &&
        drinkT <= 0 && grounded && !swimming)
        setCan();
    const float speed = portableHypot(velx, velz);
    const bool hunterOut = ent.st != EState::Hidden;
    const bool usherOut = usher.st == UState::Patrol || usher.st == UState::Spot;
    for (size_t i = 0; i < cans.size(); ++i) {
        SetCan &c = cans[i];
        if (c.storey != world.storey) continue;
        if (c.vx != 0 || c.vz != 0) {   // rolling: slowing at CAN_DRAG, off the walls at 0.4
            float v = portableHypot(c.vx, c.vz), nv = fmaxf(0.0f, v - CAN_DRAG * dt);
            float k = v > 0 ? nv / v : 0.0f;
            c.vx *= k; c.vz *= k;
            c.yaw += c.spin * dt * (nv / CAN_SLIDE);
            float ox = c.x + c.vx * dt, oz = c.z + c.vz * dt, nx = ox, nz = oz;
            world.collideCircle(nx, nz, 0.04f, c.y);
            if (fabsf(nx - ox) > 1e-5f) c.vx *= -0.4f;
            if (fabsf(nz - oz) > 1e-5f) c.vz *= -0.4f;
            const int a = cellOf(nx), b = cellOf(nz);
            float gy = world.groundAt(nx, nz, c.y);
            if (gy > c.y + 0.25f) { c.vx = c.vz = 0; }   // a step up stops it
            else { c.x = nx; c.z = nz; c.y = gy; }
            if (world.poolAt(a, b)) c.vx = c.vz = 0;      // it sinks where it went in
            if (nv <= 0.04f) c.vx = c.vz = 0;
            continue;
        }
        const float dx = c.x - px, dz = c.z - pz, d2 = dx * dx + dz * dz;
        const bool sameFloor = fabsf(c.y - py) < 0.6f;
        if (sameFloor && d2 < CAN_PICK_R * CAN_PICK_R && crouchCur > CAN_PICK_CROUCH && emptyCans < CAN_CARRY && !swimming) {
            emptyCans++;
            play(Sfx::Click).atPitch(1.6f).atVolume(0.35f);
            cans.erase(cans.begin() + i);
            --i;
            continue;
        }
        if (sameFloor && d2 < 1.2f * 1.2f) canNear = true;
        if (sameFloor && d2 < CAN_BUMP_R * CAN_BUMP_R && speed > CAN_KICK_SPEED && crouchCur <= CAN_PICK_CROUCH) {
            knockCan(c, px, pz, velx, velz, true);
            continue;
        }
        if (c.tipped) continue;   // only a standing can is knocked over by passing
        if (hunterOut) {
            float hx = c.x - ent.x, hz = c.z - ent.z;
            if (hx * hx + hz * hz < CAN_BUMP_R * CAN_BUMP_R && fabsf(c.y - ent.dispY) < 0.8f) {
                knockCan(c, ent.x, ent.z, ent.vx, ent.vz, false);
                continue;
            }
        }
        if (usherOut) {
            float ux = c.x - usher.x, uz = c.z - usher.z;
            if (ux * ux + uz * uz < CAN_BUMP_R * CAN_BUMP_R && fabsf(c.y - usher.dispY) < 0.8f)
                knockCan(c, usher.x, usher.z, usher.vx, usher.vz, false);
        }
    }
}

// Where the last can something else knocked over is, as phoneWay: the
// distance and eighths of a turn clockwise from ahead.
bool Sim::canAlarmWay(float &dist, int &eighth) const {
    if (canAlarmT <= 0) return false;
    float dx = canAlarmX - px, dz = canAlarmZ - pz;
    dist = portableHypot(dx, dz);
    float a = portableAtan2(dx * r2x + dz * r2z, dx * f2x + dz * f2z);
    eighth = ((int)floorf(a / (TAU / 8.0f) + 0.5f) + 8) % 8;
    return true;
}
