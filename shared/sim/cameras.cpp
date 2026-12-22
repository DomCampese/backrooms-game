// Security cameras in the casino (sim.h, CAM_*). The Smiler will not come into
// light, so the casino's lit floor is where the player is safe from it; a
// camera that sees the player there for CAM_SPOT s cuts the power and calls
// the Smiler. Where a camera hangs and where it points are hashes of its
// fitting and camClock, so the sim and the drawing (port/draw.cpp) agree.
// No rng: grng is not moved.
#include "../core/fp_strict.h"
#include "sim.h"
#include "../core/hash.h"
#include "../core/portable_math.h"
#include <cmath>

bool Sim::cameraAt(int gx, int gz, SecurityCam &out) {
    if (level != CASINO) return false;
    if (ih(gx, gz, pickupSalt() ^ 0xCA3E0u) % CAM_ODDS != 0) return false;
    const LightFitting f = fittingAt(world, gx, gz);
    // A light switched off or shot out keeps its camera: it is fixed to the
    // ceiling beside the fitting, not to the fitting.
    if ((f.gap != FittingGap::None && f.gap != FittingGap::SwitchedOff && f.gap != FittingGap::Broken) || f.dead)
        return false;
    // The cell to the fitting's +x +z: the fitting's centre is its -x -z corner.
    const int ci = cellOf(f.pos.x + 0.5f * CELL), ck = cellOf(f.pos.z + 0.5f * CELL);
    if (!cellHasFloor(world, ci, ck) || world.pillarAt(ci, ck)) return false;
    const float ceil = world.ceilY(ci, ck);
    if (fabsf(ceil - f.ceilingY) > 0.01f) return false;
    out.gx = gx;
    out.gz = gz;
    out.pos = { (ci + 0.5f) * CELL, ceil - CAM_DROP, (ck + 0.5f) * CELL };
    out.floor = world.floorY(ci, ck);
    out.yaw = cameraYaw(gx, gz);
    out.broken = camsBroken.count(cellKey2(gx, gz)) != 0;
    out.seeing = false;
    return true;
}

// One of eight facings, CAM_SWEEP either side of it over CAM_PERIOD s.
float Sim::cameraYaw(int gx, int gz) const {
    const uint32_t h = ih(gx, gz, pickupSalt() ^ 0xCA3E1u);
    const float base = (float)((h >> 8) & 7) * (TAU / 8.0f);
    const float phase = (float)((h >> 16) & 255) / 255.0f * TAU;
    return base + CAM_SWEEP * portableSin(TAU * camClock / CAM_PERIOD + phase);
}

void Sim::bulletHitsCamera(int index) {
    SecurityCam &c = cams[(size_t)index];
    camsBroken.insert(cellKey2(c.gx, c.gz));
    c.broken = true;
    c.seeing = false;
    play(Sfx::Hit).atPitch(1.7f);
    deckNoteT = 2.4f; deckNote = "the camera sparks and goes dark.";
}

void Sim::updateCameras(float dt, double now) {
    if (camEntry != levelEntries) {   // a new level or visit: every camera whole and awake
        camEntry = levelEntries;
        cams.clear();
        camsBroken.clear();
        camClock = 0; camScanT = 0; camWatch = 0; camRestUntil = 0;
    }
    if (level != CASINO || inMenu) { cams.clear(); camWatch = 0; return; }
    camClock += dt;
    camScanT -= dt;
    if (camScanT <= 0) {
        camScanT = CAM_SCAN_GAP;
        cams.clear();
        const float ls = LEVEL_RULES[level].ls;
        const int x0 = (int)floorf((px - CAM_LIST_R) / ls), x1 = (int)floorf((px + CAM_LIST_R) / ls);
        const int z0 = (int)floorf((pz - CAM_LIST_R) / ls), z1 = (int)floorf((pz + CAM_LIST_R) / ls);
        for (int gx = x0; gx <= x1; gx++) for (int gz = z0; gz <= z1; gz++) {
            SecurityCam c;
            if (cameraAt(gx, gz, c)) cams.push_back(c);
        }
    }
    const bool powered = blackoutCur > 0.5f;
    const bool awake = powered && camClock >= camRestUntil && deathT <= 0;
    const float range = crouchCur > CAM_CROUCH ? CAM_CROUCH_RANGE : CAM_RANGE;
    bool seen = false;
    int nearest = -1;
    float nearestD = 1e9f;
    for (size_t i = 0; i < cams.size(); i++) {
        SecurityCam &c = cams[i];
        c.yaw = cameraYaw(c.gx, c.gz);
        c.seeing = false;
        if (!awake || c.broken || hidden || fabsf(py - c.floor) > CAM_FLOOR) continue;
        const float dx = px - c.pos.x, dz = pz - c.pos.z, d = portableHypot(dx, dz);
        if (d > range) continue;
        // Directly under the dome it sees whatever way it points.
        if (d > 0.5f && dx * portableCos(c.yaw) + dz * portableSin(c.yaw) < CAM_HALF_COS * d) continue;
        if (!world.lineOfSight(c.pos.x, c.pos.z, px, pz)) continue;
        c.seeing = true;
        seen = true;
        if (d < nearestD) { nearestD = d; nearest = (int)i; }
    }
    // Only a lit player shows on its picture.
    if (seen && !(flashCur > 0.5f || smoke.burnT > 0 || lightAt(px, pz, false) >= CAM_LIT)) {
        seen = false;
        for (SecurityCam &c : cams) c.seeing = false;
    }
    if (!seen) { camWatch = fmaxf(0.0f, camWatch - 0.5f * dt); return; }
    if (camWatch <= 0) {   // the servo locks on: a click from the dome
        const SecurityCam &c = cams[(size_t)nearest];
        const float dx = c.pos.x - px, dz = c.pos.z - pz, inv = nearestD > 0.01f ? 1.0f / nearestD : 0.0f;
        play(Sfx::Click).atPitch(1.9f).atVolume(0.5f).atPan(clampf((dx * inv) * r2x + (dz * inv) * r2z, -1.0f, 1.0f));
    }
    camWatch += dt;
    fear = fmaxf(fear, 0.3f + 0.3f * clampf(camWatch / CAM_SPOT, 0.0f, 1.0f));
    if (camWatch < CAM_SPOT) return;
    // The cut: a breaker's blackout, so a panel ends it as it ends any.
    camWatch = 0;
    camRestUntil = camClock + CAM_REST;
    blackoutEnd = now + CAM_CUT;
    powerCut = true;
    nextBlackout = fmax(nextBlackout, blackoutEnd + BREAKER_AFTER);
    play(Sfx::Breaker).atPitch(0.8f);
    deckNoteT = 3.0f; deckNote = "a camera saw you. the lights go out.";
    for (SecurityCam &c : cams) c.seeing = false;
    callHunter();
}
