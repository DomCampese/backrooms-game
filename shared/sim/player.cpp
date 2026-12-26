// The player: looking, walking, swimming, falling, hiding, storeys.
#include "../core/fp_strict.h"
#include "sim.h"
#include <cmath>

void Sim::updateFlashlight(const InputFrame &in, float dt) {
    if (in.flashlight) {
        if (flashOn || battery > 0.001f) {
            flashOn = !flashOn;
            play(Sfx::Click).atPitch(flashOn ? 1.0f : 0.85f);
        } else play(Sfx::Click).atPitch(0.55f);   // dead battery: switch click only
    }
    updateTorchStutter(dt);
    flashCur += ((flashOn && !torchDark ? 1.0f : 0.0f) - flashCur) * fminf(1, 25 * dt);
    if (flashOn) {
        battery = fmaxf(0.0f, battery - dt / 100.0f);
        if (battery <= 0.0f) flashOn = false;
    }
}

// entDist is last tick's: updateEntity runs after this.
void Sim::updateTorchStutter(float dt) {
    torchClock += dt;
    torchClickT = fmaxf(0.0f, torchClickT - dt);
    torchStutter = entDist < TORCH_FEEL_M ? TORCH_DARK_MAX * (1.0f - entDist / TORCH_FEEL_M) : 0.0f;
    const bool wasDark = torchDark;
    const int slot = (int)(torchClock / TORCH_SLOT);
    const uint32_t h = ih(slot, (int)levelEntries, world.seed ^ 0x70C4u);
    torchDark = flashOn && (float)(h >> 8) * (1.0f / 16777216.0f) < torchStutter;
    if (torchDark && !wasDark && torchClickT <= 0) {
        play(Sfx::Click).atPitch(1.7f).atVolume(0.15f + 0.25f * torchStutter / TORCH_DARK_MAX);
        torchClickT = TORCH_CLICK_GAP;
        if (torchNoteEntry != levelEntries && !inMenu && deathT <= 0) {
            torchNoteEntry = levelEntries;
            deckNoteT = 3.0f;
            deckNote = "the torch cuts out. something is close.";
        }
    }
}

void Sim::updateLook(const InputFrame &in) {
    if (in.playing) {
        float sensitivity = 0.0030f * (1 - 0.25f * aimBlend);   // rad per px
        yaw += in.look.x * sensitivity;
        pitch = clampf(pitch - in.look.y * sensitivity, -1.45f, 1.45f);
    }
    fwd = { portableCos(pitch) * portableCos(yaw), portableSin(pitch), portableCos(pitch) * portableSin(yaw) };
    f2x = portableCos(yaw); f2z = portableSin(yaw);
    r2x = -portableSin(yaw); r2z = portableCos(yaw);
}

void Sim::updateSprint(bool requested, bool moving, bool crouched, float dt) {
    // Hysteresis, so holding sprint on an empty meter does not flicker.
    if (stamina <= 0.02f) sprintExhausted = true;
    if (stamina >= 0.25f) sprintExhausted = false;
    sprinting = moving && requested && !sprintExhausted && !crouched && !aiming;
    // Zero turns sprint limiting off; the meter, its recovery and the
    // regression check stay live. A limit is 1/seconds (it was 1/16).
    const float SPRINT_DRAIN = 0.0f;
    // Holding a door shut, the shoves are paid from it and it does not recover.
    stamina = clampf(stamina + (sprinting ? -SPRINT_DRAIN * dt : bracing ? 0.0f : dt / 6.0f), 0, 1);
}

// Holding rise swims up to the surface and stays there; releasing it sinks,
// which is how the player dives. Exponential drag behaves the same at any
// frame rate.
bool Sim::updateSwimming(float dt, bool rise) {
    float bottom = world.groundAt(px, pz, py);
    swimming = world.poolAt(cellOf(px), cellOf(pz)) && bottom < WATER_Y - 1.4f && py < WATER_Y - 0.35f;
    if (!swimming) return false;
    grounded = false;
    float desired = (rise ? clampf((FLOAT_PY - py) * 3.0f, -1.5f, 2.2f) : -1.2f) - DRAIN_SINK * drainNear.pull - LURK_SINK * lurkPull;
    vy += (desired - vy) * (1 - portableExp(-5.0f * dt));
    py += vy * dt;
    if (py < bottom) { py = bottom; vy = fmaxf(vy, 0); }
    // Held at the surface, rather than jumping out of the water repeatedly.
    if (py > FLOAT_PY && rise) { py = FLOAT_PY; vy = fminf(vy, 0); }
    swimPhase += dt * (1.1f + 0.45f * portableHypot(velx, velz));
    return true;
}

void Sim::updateSqueeze(bool held, float dt) {
    if (held) squeezing = true;
    else if (squeezing) {
        // Stay narrow until the full radius fits: expanding inside a gap lets
        // collision push the player through the far side of a thin wall.
        AABB boxes[MAX_NEARBY_AABBS];
        int n = 0, a = cellOf(px), b = cellOf(pz);
        for (int x = -1; x <= 1; ++x) for (int z = -1; z <= 1; ++z)
            n = world.gatherCellAABBs(a + x, b + z, boxes, MAX_NEARBY_AABBS, n);
        bool fits = true;
        for (int i = 0; i < n; ++i) {
            const AABB &box = boxes[i];
            if (py >= box.top - 0.02f) continue;
            float dx = px - clampf(px, box.minx, box.maxx), dz = pz - clampf(pz, box.minz, box.maxz);
            if (dx * dx + dz * dz < PR * PR) { fits = false; break; }
        }
        if (fits) squeezing = false;
    }
    squeezeBlend += ((squeezing ? 1.0f : 0.0f) - squeezeBlend) * fminf(1, 10 * dt);
}

void Sim::updateMovement(const InputFrame &in, float dt, double now) {
    float ix = 0, iz = 0;
    if (in.forward) { ix += f2x; iz += f2z; }
    if (in.back) { ix -= f2x; iz -= f2z; }
    if (in.right) { ix += r2x; iz += r2z; }
    if (in.left) { ix -= r2x; iz -= r2z; }
    float il = sqrtf(ix * ix + iz * iz);
    bool moving = il > 0.01f;
    if (moving) { ix /= il; iz /= il; }
    if (moving) { ix *= in.moveScale; iz *= in.moveScale; }   // speed is proportional to stick deflection
    updateSqueeze(in.playing && in.squeeze, dt);
    bool inWater = world.poolAt(cellOf(px), cellOf(pz)) && py < WATER_Y - 0.08f;
    bool crouched = in.crouch && !inWater;
    crouchCur += ((crouched ? 1.0f : 0.0f) - crouchCur) * fminf(1, 10 * dt);
    // Double-tap W: a second press within W_TAP sprints until W is released.
    wTapT = fmaxf(0, wTapT - dt);
    if (!in.touch && in.forwardPressed) { if (wTapT > 0) wSprint = true; wTapT = W_TAP; }
    if (!in.forward) wSprint = false;
    updateSprint(in.sprint || wSprint, moving, crouched || squeezing, dt);
    boostT = fmaxf(0, boostT - dt);
    swimClimb *= portableExp(-10 * dt);
    float speed = (squeezing ? 1.1f : sprinting ? 6.8f : crouched ? 1.9f : 3.6f) * (inWater ? 0.55f : 1.0f)
                * (boostT > 0 ? 1.12f : 1.0f);
    if (swimming) speed = sprinting ? 3.5f : 2.4f;
    float tvx = ix * speed, tvz = iz * speed;
    float accel = inWater ? (moving ? 3.8f : 2.8f) : (moving ? 12.0f : 9.0f);
    float drag = inWater ? 1 - portableExp(-accel * dt) : fminf(1, accel * dt);
    velx += (tvx - velx) * drag;
    velz += (tvz - velz) * drag;
    if (drainNear.pull > 0) {   // a running drain (updateDrains): the water's drag above holds it to a drift
        velx += drainNear.dirx * DRAIN_DRAG * drainNear.pull * dt;
        velz += drainNear.dirz * DRAIN_DRAG * drainNear.pull * dt;
    }
    if (lurkPull > 0) {   // the lurker has hold (updateLurker): no swimming away until it lets go
        velx *= portableExp(-6.0f * dt);
        velz *= portableExp(-6.0f * dt);
    }
    if (squeezing) { float v = portableHypot(velx, velz); if (v > speed) { velx *= speed / v; velz *= speed / v; } }
    if (fabsf(peekCur) > PEEK_SHOWS) {   // leaning out is a slow shuffle, not a walk
        float v = portableHypot(velx, velz);
        if (v > PEEK_SPEED) { velx *= PEEK_SPEED / v; velz *= PEEK_SPEED / v; }
    }
    float oldX = px, oldZ = pz;
    px += velx * dt; pz += velz * dt;
    world.collideCircle(px, pz, squeezing ? SQUEEZE_R : PR, py);
    if (inWater) {
        float ledge = world.groundAt(px, pz, py);
        if (ledge > py + MAX_STEP) {
            if (py + EYE_H < WATER_Y + 0.03f) {
                // Under water the player cannot cross a basin riser; at the
                // surface the same edge lifts the player out.
                px = oldX; pz = oldZ; velx = velz = 0;
            } else {
                swimClimb += ledge - py; py = ledge; vy = 0; grounded = true; swimming = false;
                int v = grng.ri(0, 2);
                play(Sfx::SplashOut, v).atPitch(0.92f + grng.f01() * 0.16f).atVolume(0.6f);
            }
        }
    }
    // Distance actually covered drives footsteps, bob and records, so running
    // into a wall does not count as moving.
    float spd = portableHypot(px - oldX, pz - oldZ) / fmaxf(dt, 0.0001f);
    distWalked += spd * dt;

    strafeInput = clampf((velx * r2x + velz * r2z) / 6.0f, -1.0f, 1.0f);
    leanCur += (strafeInput - leanCur) * fminf(1, 6 * dt);
    landDip = fmaxf(0.0f, landDip - dt * 2.4f);

    updateSoftFloor(dt, now);

    // Recomputed after collision; furniture tops count.
    float groundY = world.groundAt(px, pz, py);
    bool wasSwimming = swimming;
    bool afloat = updateSwimming(dt, in.jumpHeld);
    if (afloat && !wasSwimming) {
        int v = grng.ri(0, 2);
        play(Sfx::SplashIn, v).atPitch(0.95f + grng.f01() * 0.1f).atVolume(0.55f);
    }
    // Hidden, the jump key holds the breath instead (updateBreath).
    if (!afloat && in.jumpPressed && grounded && !hidden) { vy = inWater ? 4.3f : 5.6f; grounded = false; }
    if (grounded) {
        if (py > groundY + 0.05f && world.poolAt(cellOf(px), cellOf(pz))) { grounded = false; vy = 0; }  // pool edge: drop in
        // Off anything taller than a step the player falls. The glide below
        // would otherwise lower the player off a cabinet as if it were a ramp.
        else if (groundY < py - MAX_STEP) { grounded = false; vy = 0; }
        else {   // stairs, steps, furniture edges: glide to the new floor height
            py += (groundY - py) * fminf(1, 14 * dt);
            if (fabsf(py - groundY) < 0.004f) py = groundY;
        }
    }
    if (!grounded && !afloat) {
        vy -= 20.0f * dt;
        py += vy * dt;
        fallFrom = fmaxf(fallFrom, py);
        if (py <= groundY) {
            py = groundY; grounded = true;
            landFrom(fallFrom - groundY, now);
            if (groundY < -0.1f && world.poolAt(cellOf(px), cellOf(pz))) {
                int v = grng.ri(0, 2);
                play(Sfx::SplashIn, v).atPitch(0.9f + grng.f01() * 0.15f).atVolume(clampf(-vy * 0.12f, 0.4f, 0.8f));
            } else {
                int v = grng.ri(0, 3);    // landing thud
                play(stepSfx(), v).atPitch(0.62f + grng.f01() * 0.1f).atVolume(clampf(-vy * 0.14f, 0.3f, 0.85f));
            }
            landDip = clampf(-vy * 0.028f, 0.0f, 0.22f);
            vy = 0;
        }
    }
    if (grounded || afloat) fallFrom = py;
    // Past the middle of a flight, or halfway down a fall into the floor below,
    // the storey changes. The 10 cm either side is hysteresis, so standing at
    // the midpoint cannot flicker between floors.
    // Level 94 changes storey only on a stairwell's flights: a jump off a
    // cabinet also passes the midpoint.
    const bool canChange = level != MOTION || (world.vflagAt(cellOf(px), cellOf(pz)) & (VF_STAIR | VF_WALKHOLE));
    if (world.storeyH > 0.0f && deathT <= 0 && canChange) {
        float half = world.storeyH * 0.5f;
        if (py > half + 0.1f) changeStorey(+1, now);
        else if (py < -half - 0.1f) changeStorey(-1, now);
    }

    updateGait(spd, speed, inWater, dt);
    // No peeking in the water, mid-air, at a sprint or squeezed through a gap.
    updatePeek(swimming || !grounded || sprinting || squeezing ? 0 : in.peek, dt);

    // The window's base FOV plus the sprint, aim and slide offsets. The offsets
    // are the same vertical degrees at every window shape; at 1440x850 this is
    // 70 / 79 / 62 / 55.
    float fovT = in.screenFov + (sprinting ? 9.0f : -8.0f * aimBlend) - slide * 15.0f;
    fovT = clampf(fovT, 50.0f, 115.0f);
    fov += (fovT - fov) * fminf(1, 6 * dt);

    updateHiding(spd, dt);
}

// Standing on a Level 0 rotten patch for 0.9 s drops the player to Level 1.
// Before that the floor sags and the groan sound repeats faster.
void Sim::updateSoftFloor(float dt, double now) {
    // The patch is dished, so standing in it puts py below zero; test against
    // the dip, or the trapdoor never fires.
    if (level == 0 && grounded && py > -SOFT_DEPTH - 0.05f && world.softAt(cellOf(px), cellOf(pz))) {
        if (softTimer <= 0.0f) nextGroan = now;
        softTimer += dt;
        if (now >= nextGroan && fellT <= 0) {
            play(Sfx::Groan).atPitch(0.88f + softTimer * 0.30f).atVolume(0.55f + softTimer * 0.45f);
            nextGroan = now + 0.55 - softTimer * 0.30;
        }
        if (softTimer > 0.9f && fellT <= 0 && escapeT <= 0 && deathT <= 0) {
            fellT = 4.0f;
            play(Sfx::SplashIn, 0).atVolume(0.5f).atPitch(0.5f);
            applyLevel(1, now);
            Vec2 spot = world.findOpenSpot(px, pz);
            px = spot.x; pz = spot.y; velx = velz = 0; py = 0.6f; vy = 0; grounded = false;
            ent.st = EState::Hidden; ent.nextSpawn = now + 20;
        }
    } else softTimer = fmaxf(0.0f, softTimer - dt * 2.0f);
    // Eased, and quadratic in time spent on the patch, so the sag speeds up.
    softSag += (softTimer / 0.9f * softTimer / 0.9f * 0.065f - softSag) * fminf(1, 9 * dt);
}

// bobPhase counts footfalls: +1 a stride, an integer is a foot landing. The
// step sound fires on the integer crossing, where the -cos bob is lowest.
// Stride grows with speed so the cadence stays 2-3 steps a second. render.cpp
// sways the viewmodel on sinf(bobPhase * PI), one cycle per two footfalls.
void Sim::updateGait(float spd, float speed, bool inWater, float dt) {
    bobAmt = clampf(spd / 5.3f, 0, 1) * (grounded ? 1.0f : 0.0f);
    float strideLen = 0.49f + speed * 0.24f;
    float lastPhase = bobPhase;
    bobPhase += (spd * dt / strideLen) * (grounded ? 1.0f : 0.0f);
    eyeY = EYE_H - 0.55f * crouchCur - landDip - softSag + py - portableCos(bobPhase * 6.28318f) * 0.032f * bobAmt;
    if (swimming) {
        // Two sine swells at unrelated rates plus a dip each stroke, fading out
        // as the player sinks below the surface.
        floatT += dt;
        float surf = clampf(1.0f - (FLOAT_PY - py) / 0.8f, 0, 1);
        float swell = 0.075f * portableSin(floatT * 1.55f) + 0.03f * portableSin(floatT * 2.6f + 1.3f);
        eyeY = py + EYE_H + swell * surf + portableSin(swimPhase) * 0.022f;
        floatRoll = (0.045f * portableSin(floatT * 1.05f + 0.6f) + 0.015f * portableSin(floatT * 2.3f)) * surf;
        if ((int)(swimPhase / 3.14159f) != (int)((swimPhase - dt * (1.1f + 0.45f * spd)) / 3.14159f) && spd > 0.2f) {
            int v = grng.ri(0, 3);
            play(Sfx::SwimStroke, v).atPitch(0.9f + grng.f01() * 0.2f).atVolume(0.55f);
        }
    } else floatRoll *= portableExp(-6 * dt);
    eyeY -= swimClimb;
    // Fallen tube glass: read every tick for the HUD, and a crunch and a noise
    // on each footfall. No draw from grng: the variant is the footfall's count.
    glassNoiseT = fmaxf(0.0f, glassNoiseT - dt);
    onGlass = grounded && !inWater && !swimming && floorGlass(world, cellOf(px), cellOf(pz));
    if (floorf(bobPhase) > floorf(lastPhase)) {
        int v = grng.ri(0, 3);   // wading uses the swim stroke clip, pitched up
        play(inWater ? Sfx::SwimStroke : stepSfx(), v)
            .atPitch((inWater ? 1.15f : 0.9f) + grng.f01() * 0.22f)
            .atVolume((0.35f + 0.3f * bobAmt) * (inWater ? 1.2f : 1.0f));
        if (onGlass) {
            const bool quiet = crouchCur > GLASS_CROUCH;
            play(Sfx::GlassStep, (int)floorf(bobPhase) % 3).atVolume(quiet ? 0.3f : 0.85f);
            glassNoiseT = GLASS_NOISE_TIME;
            glassNoiseR = quiet ? GLASS_NOISE_QUIET : GLASS_NOISE;
            glassNoiseX = px; glassNoiseZ = pz;
        }
    }
    // Wrap at an even whole number of strides, so the footfall crossing and
    // the two-footfall sway are both continuous across it.
    if (bobPhase > 4096.0f) bobPhase -= 4096.0f;
}

// Hiding needs cover and stillness: under HIDE_ENTER to start, and above
// HIDE_BREAK for HIDE_GRACE to end.
void Sim::updateHiding(float speed, float dt) {
    nearCover = false;
    if (crouchCur > 0.75f) {
        int hci = cellOf(px), hck = cellOf(pz);
        for (int dx = -1; dx <= 1 && !nearCover; dx++) for (int dz = -1; dz <= 1 && !nearCover; dz++) {
            int a = hci + dx, b = hck + dz;
            if (!hideSpotAt(a, b)) continue;
            float hx = a * CELL + 1.0f, hz = b * CELL + 1.0f;
            float ddx = px - hx, ddz = pz - hz;
            if (ddx * ddx + ddz * ddz < 1.35f * 1.35f) nearCover = true;
        }
    }
    foundT = fmaxf(0.0f, foundT - dt);
    if (sheltered) { hidden = true; hideBreakT = 0; return; }   // Level 94: inside a house
    if (vent.crawling) { hidden = true; hideBreakT = 0; return; }   // in a duct (vents.cpp)
    if (!nearCover || foundT > 0) { hidden = false; hideBreakT = 0; }
    else if (!hidden) { if (speed < HIDE_ENTER) hidden = true; hideBreakT = 0; }
    else if (speed > HIDE_BREAK) {
        hideBreakT += dt;
        if (hideBreakT > HIDE_GRACE) { hidden = false; hideBreakT = 0; }
    } else hideBreakT = 0;
}

// Everything with a position moves by the pitch, so nothing jumps: a flare on
// the landing below stays on that landing. The hunter follows the player onto
// the flight if he was close behind, and otherwise loses track.
void Sim::changeStorey(int dir, double now) {
    const float sh = dir * world.storeyH;
    // The player's flight, looked up before the accessors switch storey.
    VertFeat used; int ucx = 0, ucz = 0; bool onFlight = false;
    {
        int ci = cellOf(px), ck = cellOf(pz);
        ucx = fdiv(ci, CCELLS); ucz = fdiv(ck, CCELLS);
        ChunkData &d = world.data(ucx, ucz);
        int li = ci - ucx * CCELLS, lk = ck - ucz * CCELLS;
        if (d.vfeat[li][lk] >= 0) {
            used = d.feats[d.vfeat[li][lk]];
            onFlight = used.kind == VK_STAIRWELL || used.kind == VK_STAIR || used.stairU >= 0;
        }
    }
    world.setStorey(world.storey + dir);
    py -= sh; fallFrom -= sh; eyeY -= sh;
    for (FlareProj &f : litFlares) {
        if (!f.active) continue;
        f.y -= sh;
        f.onStorey = f.y > -0.6f && f.y < world.storeyH - 0.2f;
        // A flare in the air keeps its position; its arc was relative to the old floor.
        if (f.flying) { f.flying = false; f.vx = f.vy = f.vz = 0; }
    }
    if (!deck.carried) { deck.y -= sh; if (deck.flying) { deck.flying = false; deck.vx = deck.vy = deck.vz = 0; } }
    for (auto &b : bullets) { b.pos.y -= sh; b.tail.y -= sh; }
    for (auto &im : bulletImpacts) im.pos.y -= sh;
    for (auto &cw : coinsWorld) cw.y -= sh;
    for (auto &cf : coinsFlying) cf.y -= sh;
    for (auto &c : confetti) c.pos.y -= sh;
    ent.dispY -= sh;
    if (ent.st != EState::Hidden && ent.st != EState::Die) {
        // Level 94's Animation never comes into a house, so it never follows
        // the player up its stairs.
        if (ent.st == EState::Chase && entDist < 16.0f && onFlight && level != MOTION) {
            // On the flight the player used: below if they climbed, above if they came down.
            float u, v;
            if (used.kind == VK_STAIRWELL) { u = dir > 0 ? 1.0f : 3.0f; v = dir > 0 ? 3.0f : 3.2f; }
            else {
                int s0 = used.kind == VK_STAIR ? 0 : used.stairU;
                int s1 = used.kind == VK_STAIR ? used.wu - 1 : used.stairU;
                u = (s0 + s1 + 1) * CELL * 0.5f; v = dir > 0 ? 3.0f : 9.0f;
            }
            Vec3 at = world.featureWorld(used, ucx, ucz, u, 0, v);
            ent.x = at.x; ent.z = at.z;
            ent.dispY = world.groundAt(ent.x, ent.z, py + 1.0f);
            ent.wpx = ent.x; ent.wpz = ent.z; ent.repathT = 0;
        } else {
            ent.st = EState::Hidden;
            ent.nextSpawn = now + hunterGap(25 + grng.f01() * 25);
        }
    }
    shadowsStale = true;
    manilaNear = inManila = false;
    if (!storeyNoted) {
        storeyNoted = true;
        deckNoteT = 3.4f;
        deckNote = level == MOTION ? (dir > 0 ? "upstairs. there are beds up here." : "downstairs.")
                 : dir > 0 ? "another floor. it looks exactly like the last one."
                           : "a floor below. it looks exactly like the one above.";
    }
}

// Nothing under 2.2 m. A storey costs about 0.4 of the health meter, two most
// of it, three all of it.
void Sim::landFrom(float drop, double now) {
    if (drop < 2.2f || deathT > 0 || inMenu) return;
    float dmg = clampf((drop - 2.2f) * 0.19f, 0.0f, 1.6f);
    fear = fmaxf(fear, 0.7f);
    hurtPlayer(now, dmg, "THE FALL", px, pz);
}

Sfx Sim::stepSfx() const {
    Footing f = inManila || sheltered ? Footing::Wood : LEVEL_RULES[level].footing;
    switch (f) {
    case Footing::Concrete: return Sfx::StepConcrete;
    case Footing::Tile:     return Sfx::StepTile;
    case Footing::Wood:     return Sfx::StepWood;
    case Footing::Grass:    return Sfx::StepGrass;
    case Footing::Carpet:   break;
    }
    return Sfx::Step;
}

// Head under water drains breath; out of breath, the player takes DROWN_HIT
// every DROWN_TICK s. Surfacing short of breath plays a gasp.
// Out of the water, the jump key held while hidden holds the breath
// (HOLD_TIME), which the hunter's search cannot see through (hunterChase).
void Sim::updateBreath(bool jumpHeld, float dt, double now) {
    bool under = level == 2 && !inMenu && deathT <= 0 && eyeY < WATER_Y
              && world.poolAt(cellOf(px), cellOf(pz));
    if (headUnder && !under && breath < GASP_BELOW && deathT <= 0)
        play(Sfx::Gasp).atVolume(0.5f + 0.5f * (GASP_BELOW - breath) / GASP_BELOW);
    headUnder = under;
    if (!under) {
        drownT = 0;
        if (breathSpent && breath > HOLD_AGAIN) breathSpent = false;
        bool hold = jumpHeld && hidden && !swimming && !breathSpent && deathT <= 0 && !inMenu;
        if (hold && !holdingBreath) {
            play(Sfx::HoldBreath).atVolume(0.45f);
            holdBeatT = 0.5f;
        }
        if (holdingBreath && !hold) {   // let go, or the cover was lost
            if (breath < HOLD_QUIET) {
                play(Sfx::Gasp).atVolume(0.6f + 0.4f * (HOLD_QUIET - breath) / HOLD_QUIET);
                gaspNoiseT = GASP_NOISE_TIME;
                breathSpent = true;
            } else play(Sfx::Exhale).atPitch(1.25f).atVolume(0.35f);
        }
        holdingBreath = hold;
        if (!hold) { breath = fminf(1, breath + dt / BREATH_REFILL); return; }
        breath = fmaxf(0, breath - dt / (HOLD_TIME * (1.0f - PANT_HOLD_CUT * exertion)));   // out of breath, it runs out sooner
        // The heartbeat quickens as the breath runs out: 0.95 s apart full, 0.45 s empty.
        holdBeatT -= dt;
        if (holdBeatT <= 0) {
            play(Sfx::Heartbeat).atVolume(0.35f + 0.4f * (1 - breath));
            holdBeatT += 0.45f + 0.5f * breath;
        }
        if (breath <= 0) {   // out of air: the gasp comes whatever the player holds
            play(Sfx::Gasp).atVolume(1.0f);
            gaspNoiseT = GASP_NOISE_TIME;
            breathSpent = true;
            holdingBreath = false;
        }
        return;
    }
    holdingBreath = false;
    breath = fmaxf(0, breath - dt / BREATH_TIME);
    if (breath > 0) return;
    drownT += dt;
    if (drownT < DROWN_TICK) return;
    drownT -= DROWN_TICK;
    health -= DROWN_HIT;
    hurtT = HURT_GRACE; sinceHurt = 0;
    fear = fmaxf(fear, 0.9f);
    play(Sfx::Choke, grng.ri(0, 2));
    if (health <= 0.001f) { health = 0; dieRun(now, "THE WATER", "YOU DROWNED"); }
}

void Sim::updatePanting(float dt) {
    if (inMenu || deathT > 0) { exertion = 0; return; }
    exertion = clampf(exertion + (sprinting ? dt / PANT_BUILD : -dt / PANT_RECOVER), 0.0f, 1.0f);
    if (!panting()) { pantT = fminf(pantT, 0.2f); return; }
    pantT -= dt;
    if (pantT > 0) return;
    const float k = (exertion - PANT_FROM) / (1.0f - PANT_FROM);
    pantT = PANT_GAP_SLOW + (PANT_GAP_FAST - PANT_GAP_SLOW) * k;
    // The variant follows the breath count, not grng, so panting moves no draw.
    play(Sfx::Pant, pantCount++ % 3).atVolume(0.18f + 0.32f * k).atPitch(1.0f + 0.06f * k);
}

// Where the head can go: PEEK_OFFSET along the right vector times peekCur,
// pushed off walls and props by a PEEK_HEAD_R circle and pulled back while a
// wall stands between it and the body.
static float peekReach(const Sim &s, World &world, float side, float &hx, float &hz) {
    hx = s.px + s.r2x * Sim::PEEK_OFFSET * side;
    hz = s.pz + s.r2z * Sim::PEEK_OFFSET * side;
    world.collideCircle(hx, hz, Sim::PEEK_HEAD_R, s.py);
    for (int i = 0; i < 4 && !world.lineOfSight(s.px, s.pz, hx, hz); ++i) {
        hx = s.px + (hx - s.px) * 0.5f;
        hz = s.pz + (hz - s.pz) * 0.5f;
    }
    if (!world.lineOfSight(s.px, s.pz, hx, hz)) { hx = s.px; hz = s.pz; }
    return portableHypot(hx - s.px, hz - s.pz);
}

// The held side, or for PEEK_EITHER the side whose head sees further along
// the view (scored once per press, so the side does not flip mid-peek).
void Sim::updatePeek(int want, float dt) {
    if (want == PEEK_EITHER) {
        if (peekSide == 0) {
            float longest = -1;
            for (int side = 1; side >= -1; side -= 2) {
                float hx, hz;
                peekReach(*this, world, (float)side, hx, hz);
                float seen = 0;
                for (float d = 0.5f; d <= PEEK_PROBE; d += 0.5f) {
                    if (!world.lineOfSight(hx, hz, hx + fwd.x * d, hz + fwd.z * d)) break;
                    seen = d;
                }
                if (seen > longest) { longest = seen; peekSide = side; }   // a tie keeps the right
            }
        }
        want = peekSide;
    } else {
        peekSide = 0;
    }
    peekCur += ((float)want - peekCur) * fminf(1, PEEK_RATE * dt);
    if (want == 0 && fabsf(peekCur) < 0.002f) peekCur = 0;
    float hx, hz;
    peekReach(*this, world, peekCur, hx, hz);
    peekX = hx - px; peekZ = hz - pz;
}

bool Sim::exposedTo(float ox, float oz, float range) {
    float d = portableHypot(px - ox, pz - oz);
    if (d < range && world.lineOfSight(ox, oz, px, pz)) return true;
    if (fabsf(peekCur) <= PEEK_SHOWS) return false;
    return portableHypot(headX() - ox, headZ() - oz) < range * PEEK_EXPOSE &&
           world.lineOfSight(ox, oz, headX(), headZ());
}
