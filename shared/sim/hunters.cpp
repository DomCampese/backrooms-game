// The level's hunter: Pirate Clark, a Smiler or the Partygoer.
#include "../core/fp_strict.h"
#include "sim.h"
#include "../core/layout.h"
#include <cmath>

void Sim::updateEntity(float dt, double now, bool forceSpawn) {
    inSmilerLight = false;
    if (mannequin.active) {
        ent.st = EState::Hidden; ent.nextSpawn = now + 30;
        entDarkCur = 0; entDist = 1e9f;
        fear = fmaxf(fear, mannequin.pinned ? 0.35f : 0.75f);
        return;
    }
    // Nothing hunts on Level 2, or on Level 94 by day. A hunter out at dawn
    // is gone; the night's first comes NIGHT_SPAWN s after dark.
    if (hunterAsleep()) {
        ent.st = EState::Hidden; ent.nextSpawn = now + (level == MOTION ? NIGHT_SPAWN : 60); entDist = 1e9f;
        entDarkCur += (0 - entDarkCur) * fminf(1, 4 * dt);
        fear += (0 - fear) * fminf(1, 2 * dt);
        ambience.growl = 0;
        return;
    }
    if (forceSpawn && ent.st == EState::Hidden) {
        Vec2 spot = world.findOpenSpot(px + fwd.x * 8, pz + fwd.z * 8);
        ent.x = spot.x; ent.z = spot.y;
        ent.st = EState::Stalk; ent.gaze = -100; ent.life = 0; ent.hp = 3; ent.stagger = 0;
        ent.guarding = false;
        ambush = Ambush{};
    }
    float fearT = 0.06f;
    // The way out just opened: a hunter that is away comes back within
    // GUARD_CALL s, and spawnHunter puts it by the nearest exit.
    if (wayOpen() && !wayWasOpen && ent.st == EState::Hidden && !inMenu && deathT <= 0) {
        ent.nextSpawn = fmin(ent.nextSpawn, now + GUARD_CALL);
        deckNoteT = 3.0f; deckNote = "something has gone to wait by the way out.";
    }
    wayWasOpen = wayOpen();
    // The level clock's two steps are announced once each per level.
    {
        const float step = pressureWarned == 0 ? 1.5f : 2.5f;
        if (pressureWarned < 2 && pressure() >= step && !inMenu && deathT <= 0) {
            pressureWarned++;
            deckNoteT = 3.5f;
            deckNote = pressureWarned == 1 ? "it comes back sooner the longer you stay. find the way on."
                                           : "it is hardly ever gone now. find the way on.";
        }
    }
    ent.stagger = fmaxf(0.0f, ent.stagger - dt);
    trackVx += (velx - trackVx) * fminf(1, dt);
    trackVz += (velz - trackVz) * fminf(1, dt);
    ambush.restT -= dt;
    if (ent.st != EState::Stalk || ent.guarding) ambush.active = false;
    entDist = 1e9f;
    if (ent.st == EState::Hidden) {
        sense = HunterSense{};   // nothing to see or hear him by
        if (level == MOTION) ent.nextSpawn = fmin(ent.nextSpawn, now + NIGHT_RETURN);   // plentiful at night
        if (sprinting) ent.nextSpawn -= 1.5 * dt;   // sprinting brings the spawn forward
        if (now > ent.nextSpawn) spawnHunter();
    } else {
        float gaitFromX = ent.x, gaitFromZ = ent.z;
        playerLight += (lightAtPlayer() - playerLight) * fminf(1, 4 * dt);
        inSmilerLight = smilerBarred(px, pz);
        float ex = ent.x - px, ez = ent.z - pz;
        senseHunter();
        entDist = sense.dist;
        const bool entLos = sense.los;
        // In the stare's cone and visible to him: counts toward the 1.6 s stare.
        const bool entVisible = sense.visible && sense.inView(STARE_COS);
        if (ent.st == EState::Stalk || ent.st == EState::Chase) {
            // Any flare within 6 m makes him flee, whichever was thrown first.
            const FlareProj *fire = nearestLitFlare(ent.x, ent.z);
            if (fire) {
                float fx = ent.x - fire->x, fz = ent.z - fire->z;
                if (fx * fx + fz * fz < 6.0f * 6.0f) {
                    ent.st = EState::Flee; ent.life = 0; ent.gaze = 0;
                }
            }
        }
        if ((ent.st == EState::Stalk || ent.st == EState::Chase) && smilerLevel()) {   // caught in light, it goes
            ent.litT = smilerBarred(ent.x, ent.z) ? ent.litT + dt : 0.0f;
            // Reaching into a lit room for a switch, it stands the light longer.
            if (ent.litT > (smilerSwitch.active ? SMILER_SWITCH_BURN : SMILER_BURN)) {
                ent.st = EState::Hidden;
                ent.nextSpawn = now + SMILER_RETURN;
                ent.litT = 0;
            }
        }
        if (ent.st != EState::Stalk) { ent.sus = 0; ent.looking = false; ent.alerted = false; }
        if (ent.st != EState::Chase) ent.trailLeft = 0;
        if (ent.st == EState::Stalk) {
            ent.life += dt;
            fearT = entVisible ? 0.45f : 0.15f;
            if (entVisible) ent.gaze += dt;
            // In the player's view at all (not only the stare's narrow cone),
            // he holds still; out of it he comes closer.
            bool watched = sense.inView(STALK_WATCH_COS) && !hidden;
            if (ent.guarding && !wayOpen()) ent.guarding = false;   // the doubloons went: an ordinary stalk
            const bool guardSees = ent.guarding && sense.sees(GUARD_SIGHT);
            bool lured = false;
            const bool full = stalkSuspicion(dt, entVisible, guardSees, lured);
            if (lured) {   // a noise drew him off the door or off the player's trail
                ent.guarding = false;
                if (ambush.active) { ambush = Ambush{}; ambush.restT = AMBUSH_REST; }
            }
            if (ent.looking) hunterLook(dt);
            else if (ent.guarding) hunterGuard(dt);
            else hunterStalk(dt, watched);
            if (full || (entDist < 3.0f && !hidden) ||
                (ambush.active && ambush.waiting && entDist < AMBUSH_SPRING && entLos && !hidden)) {
                ent.guarding = false;
                ent.st = EState::Chase; ent.repathT = 0;
                hunterNotice(px, pz);
                if (level == MOTION) play(Sfx::Cackle).atVolume(clampf(1.4f / (1.0f + 0.02f * entDist * entDist), 0.25f, 0.9f));
            }
            else if (!ent.guarding && !ent.looking && !ambush.active && ent.life > STALK_TIME && !entVisible) ent.st = EState::Hidden, ent.nextSpawn = now + hunterGap(18 + grng.f01() * 35);
        }
        if (ent.st == EState::Chase && hunterChase(dt, now, fearT)) return;
        if (ent.st == EState::Flee) {   // runs from the nearest flare, or from the player once none are lit
            fearT = 0.18f;
            ent.life += dt;
            const FlareProj *from = nearestLitFlare(ent.x, ent.z);
            float rx = ent.x - (from ? from->x : px), rz = ent.z - (from ? from->z : pz);
            float rl = sqrtf(rx * rx + rz * rz);
            if (rl > 0.01f) { ent.x += rx / rl * 6.5f * dt; ent.z += rz / rl * 6.5f * dt; }
            world.collideCircle(ent.x, ent.z, 0.38f, ent.dispY);
            if (ent.life > 3.0f) { ent.st = EState::Hidden; ent.nextSpawn = now + hunterGap(25 + grng.f01() * 35); }
        }
        updateFlintlock(dt, now);   // before the gait, so he stands still while he aims
        trapHunter(dt);             // and while a mantrap holds him
        // His gait counts footfalls by distance covered, in every state. An
        // integer is a footfall, used for both the sound here and the
        // walk-cycle frame render.cpp draws.
        float moved = portableHypot(ent.x - gaitFromX, ent.z - gaitFromZ);
        float lastGait = ent.gait;
        ent.gait += moved / ENT_STRIDE;
        if (ent.gait > 4096.0f) ent.gait -= 4096.0f;   // an even integer keeps the cycle continuous
        if (floorf(ent.gait) > floorf(lastGait) && entDist < 22.0f && deathT <= 0) {
            float inv = entDist > 0.01f ? 1.0f / entDist : 0.0f;
            float sd = clampf((ex * inv) * r2x + (ez * inv) * r2z, -1.0f, 1.0f);   // + is to the player's right
            // Through a wall, use the muffled clips and a lower volume.
            int pick = grng.ri(0, 3);
            float occ = entLos ? 1.0f : 0.45f;
            // The Animation's clay feet are lighter and wetter: the same steps, higher.
            play(entLos ? Sfx::EntStep : Sfx::EntStepThrough, pick)
                .atPan(sd)
                .atPitch(hunter().stepPitch + grng.f01() * 0.08f)
                .atVolume(clampf(1.4f * occ / (1.0f + (entLos ? 0.07f : 0.13f) * entDist * entDist), 0.0f, 0.9f));
        }
        if (ent.st == EState::Die) {
            fearT = 0.10f;
            ent.life += dt;
            if (ent.life > 1.2f) { ent.st = EState::Hidden; ent.nextSpawn = now + hunterGap(90 + grng.f01() * 60); }
        }
    }
    // Measured from his position, because three states move him in different places.
    if (dt > 1e-5f) {
        ent.vx = (ent.x - entPrevX) / dt;
        ent.vz = (ent.z - entPrevZ) / dt;
    }
    entPrevX = ent.x; entPrevZ = ent.z;
    if (level == MOTION) updateStopPose(dt);
    if (ent.st != EState::Hidden) {
        // groundAt: on a flight, the tread under him; over a hole, the flight
        // coming up through it.
        float egt = world.groundAt(ent.x, ent.z, ent.dispY + MAX_STEP);
        ent.dispY += (egt - ent.dispY) * fminf(1, 10 * dt);
    }
    fear += (fearT - fear) * fminf(1, 2.2f * dt);
    if (whisperT > 0) fear = fmaxf(fear, 0.22f);
    fear = fmaxf(fear, (1.0f - sanity) * 0.60f);
    // Lights near him dim, more so the closer he is to catching the player.
    float darkT = (ent.st == EState::Chase) ? 1.0f
                : (ent.st == EState::Stalk)  ? 0.45f
                : (ent.st == EState::Flee)   ? 0.2f : 0.0f;
    if (level == 2) darkT *= 0.5f;
    if (!hunter().dims) darkT = 0;
    entDarkCur += (darkT - entDarkCur) * fminf(1, 1.6f * dt);
    // No growl: his state must not be audible through walls. Only his
    // footsteps and the lunge make sound.
    ambience.growl = 0.0f;
    audioEvent(AudioEvent::AMBIENCE).mix = ambience;
}

// Three spawn options: ahead where the player's route turns out of sight,
// round any corner, or out in the fog. The first two must be out of the
// player's line of sight and inside fog range.
void Sim::spawnHunter() {
    // The last level: wait beside the way out (the placed exit, else the
    // nearest the tone has found), out of sight. No draw from grng here, so
    // every other level spawns as before.
    const bool guardWay = wayOn.placed && world.storey == 0;
    const float exitX = guardWay ? wayOn.x : nearExit.x, exitZ = guardWay ? wayOn.z : nearExit.z;
    if (wayOpen() && (guardWay || nearExit.found) && portableHypot(exitX - px, exitZ - pz) >= GUARD_SPAWN_MIN) {
        const float off[5][2] = { { 0, 0 }, { 2.5f, 0 }, { -2.5f, 0 }, { 0, 2.5f }, { 0, -2.5f } };
        for (const auto &o : off) {
            Vec2 s = world.findOpenSpot(exitX + o[0], exitZ + o[1]);
            if (portableHypot(s.x - exitX, s.y - exitZ) > 4.0f) continue;
            if (world.lineOfSight(px, pz, s.x, s.y) || world.indoors(cellOf(s.x), cellOf(s.y))) continue;
            ent.x = s.x; ent.z = s.y;
            ent.st = EState::Stalk; ent.gaze = 0; ent.life = 0; ent.hp = 3; ent.stagger = 0; ent.gait = 0;
            ent.guarding = true; ent.guardX = s.x; ent.guardZ = s.y;
            ent.dispY = world.groundAt(ent.x, ent.z, py + 1.0f);
            return;
        }
    }
    auto unseenSpot = [&](float wx, float wz, float &ox, float &oz) {
        Vec2 s = world.findOpenSpot(wx, wz);
        float dx = s.x - px, dz = s.y - pz, d = sqrtf(dx * dx + dz * dz);
        if (d < SPAWN_NEAR_MIN || d > SPAWN_NEAR_MAX) return false;
        if (world.lineOfSight(px, pz, s.x, s.y)) return false;
        if (world.indoors(cellOf(s.x), cellOf(s.y))) return false;
        ox = s.x; oz = s.y; return true;
    };
    float sx = 0, sz = 0;
    bool placed = false;
    float roll = grng.f01();
    if (roll < 0.45f) {
        // Follow the router's path along the player's heading and take the first
        // cell out of sight, so it is reachable, not behind a wall.
        int ci = cellOf(px), ck = cellOf(pz);
        int ti = cellOf(px + f2x * 26.0f), tk = cellOf(pz + f2z * 26.0f);
        for (int step = 0; step < 20 && !placed; step++) {
            int oi, ok;
            if (!world.pathStep(ci, ck, ti, tk, oi, ok)) break;
            ci = oi; ck = ok;
            float cx = ci * CELL + 1.0f, cz = ck * CELL + 1.0f;
            float dx = cx - px, dz = cz - pz;
            if (dx * dx + dz * dz > SPAWN_NEAR_MAX * SPAWN_NEAR_MAX) break;
            placed = unseenSpot(cx, cz, sx, sz);
        }
    } else if (roll < 0.80f) {
        // Round a corner at any bearing; a few tries almost always find one.
        for (int tries = 0; tries < 16 && !placed; tries++) {
            float a = grng.f01() * TAU;
            float d = SPAWN_NEAR_MIN + grng.f01() * (SPAWN_NEAR_MAX - SPAWN_NEAR_MIN);
            placed = unseenSpot(px + portableCos(a) * d, pz + portableSin(a) * d, sx, sz);
        }
    }
    // Out in the fog. Level 94 tries again for a spot outside a house; no
    // other level has indoors, so it draws the same numbers as before.
    for (int tries = 0; !placed && tries < 8; tries++) {
        float a = grng.f01() * TAU;
        float d = SPAWN_FAR_MIN + grng.f01() * SPAWN_FAR_SPAN;
        Vec2 spot = world.findOpenSpot(px + portableCos(a) * d, pz + portableSin(a) * d);
        sx = spot.x; sz = spot.y;
        placed = !world.indoors(cellOf(sx), cellOf(sz));
    }
    ent.x = sx; ent.z = sz;
    ent.st = EState::Stalk; ent.gaze = 0; ent.life = 0; ent.hp = 3; ent.stagger = 0;
    ent.guarding = false;
    ambush = Ambush{};
    ent.gait = 0;   // standing still when first seen
    ent.dispY = world.groundAt(ent.x, ent.z, py + 1.0f);
}

// One perception step for the hunter. The line of sight is the player's
// to him (World::lineOfSight samples the same points either way). Seen, and
// heard, are decided here and nowhere else.
void Sim::senseHunter() {
    HunterSense &s = sense;
    s.x = ent.x; s.z = ent.z;
    const float ex = ent.x - px, ez = ent.z - pz;
    s.dist = sqrtf(ex * ex + ez * ez);
    s.facing = s.dist > 0.01f ? (fwd.x * ex + fwd.z * ez) / s.dist : 1;
    s.los = world.lineOfSight(px, pz, ent.x, ent.z);
    s.visible = s.los && !hidden && !(crouchCur > CROUCH_UNSEEN && s.dist > CROUCH_UNSEEN_M);
    // Searching, he sees only what is in front of him, or right beside him.
    if (searching() && s.dist > SEARCH_BEHIND_M && !inFront(px, pz)) s.visible = false;
    s.dark = inShadow();
    s.darkSight = hunter().darkSight;
    s.hears = heardNoise(ent.x, ent.z, s.heard);
}

const Sim::HunterSense &Sim::senseNow() {
    if (sense.x != ent.x || sense.z != ent.z) senseHunter();
    return sense;
}

// He catches the player only during a lunge, which starts inside LUNGE_REACH,
// has a warning, and lasts LUNGE_TIME. Sprinting away escapes it; walking
// does not.
bool Sim::hunterChase(float dt, double now, float &fearT) {
    fearT = entDist < 8 ? 1.0f : 0.8f;
    // He sees the player inside his sight and hears what senseHunter
    // heard. Either tells him where the player is.
    const HunterSense &sn = senseNow();
    // A house is not cover he can search: on Level 94 he never comes inside.
    // Breathing gives the cover away; a held breath does not.
    if (hidden && !sheltered && !vent.crawling && !holdingBreath && entDist < FIND_REACH && sn.los) {   // he has walked up to the player's cover
        hidden = false;
        foundT = FOUND_TIME;
        play(Sfx::Scare).atPitch(0.7f).atVolume(0.8f);
        senseHunter();   // found, the player is in view
    }
    bool sees = sense.sees(hunter().sight);
    ent.trailLeft = sees ? hunter().trail : hidden || sheltered ? 0.0f : fmaxf(0.0f, ent.trailLeft - dt);
    const bool follows = !sees && ent.trailLeft > 0;   // the Animation, still on the player's trail
    if (sees || follows) hunterNotice(px, pz);
    else if (sense.hears) hunterNotice(sense.heard.x, sense.heard.z);
    else if (!followBlood()) { ent.lostT += dt; updateSearch(dt); }
    ent.lunge = fmaxf(0, ent.lunge - dt);
    ent.lungeCd = fmaxf(0, ent.lungeCd - dt);
    // Ignore a catch across a large height difference on stairs.
    bool level2 = fabsf(ent.dispY - py) < 1.4f;
    const bool playerLit = smilerBarred(px, pz);   // a Smiler cannot reach into the light
    if (sees && entDist < LUNGE_REACH && level2 && ent.lunge <= 0 && ent.lungeCd <= 0 && !playerLit) {
        ent.lunge = LUNGE_TIME;
        ent.lungeCd = LUNGE_TIME + 1.2f;   // pause between lunges
        play(Sfx::Scare).atPitch(0.62f).atVolume(0.85f);
        fearT = 1.0f;
    }
    float chaseSpd = hunter().speed + hunter().rush * clampf(1 - entDist / 25.0f, 0, 1) + (ent.lunge > 0 ? 3.2f : 0.0f);
    if (!sees && !follows && ent.lunge <= 0) chaseSpd = searchPace();
    if (ent.checkT <= 0) search.rushT = fmaxf(0, search.rushT - dt);
    if (ent.stagger > 0) chaseSpd *= 0.35f;
    if (!sees) fearT = 0.5f;
    // Straight at the target when there is line of sight to it; otherwise
    // along the cell router. The target is the player while he sees them, and
    // otherwise the last place he saw or heard them, then spots around it.
    float tx = sees ? px : ent.lastX, tz = sees ? pz : ent.lastZ;
    float ldx = ent.lastX - ent.x, ldz = ent.lastZ - ent.z;
    const bool seenEmpty = search.open && search.target >= 0 && search.looked[search.target] && !ent.atCover && ent.checkT <= 0;
    if (!sees && (ldx * ldx + ldz * ldz < 1.0f || seenEmpty)) {
        if (ent.atCover) { ent.atCover = false; ent.checkT = CHECK_TIME; }   // arrived: stand and look
        if (search.open && !search.arrived) {   // where he lost them: he stops and looks the way they went
            search.arrived = true;
            ent.checkT = hunter().pause;
            const float hx = ent.searchX - ent.fromX, hz = ent.searchZ - ent.fromZ, hl = portableHypot(hx, hz);
            if (hl > SEARCH_HEADING_MIN) { ent.faceX = hx / hl; ent.faceZ = hz / hl; search.rushT = hunter().rushTime; }
        }
        if (ent.checkT > 0) {
            ent.checkT -= dt;
            chaseSpd = 0;
        } else {
            Vec2 spot;
            if (!nextSearchSpot(spot)) {
                float a = grng.f01() * TAU, d = SEARCH_STEP_MIN + grng.f01() * (SEARCH_STEP_MAX - SEARCH_STEP_MIN);
                spot = world.findOpenSpot(ent.searchX + portableCos(a) * d, ent.searchZ + portableSin(a) * d);
            }
            ent.lastX = spot.x; ent.lastZ = spot.y;
            tx = spot.x; tz = spot.y;
            ent.repathT = 0;
        }
    }
    {   // a Smiler held back by light goes to put it out (lights.cpp)
        const bool wpLit = smilerLevel() && smilerBarred(ent.wpx, ent.wpz);
        smilerToSwitch(tx, tz, dt, playerLit || wpLit, playerLit ? px : ent.wpx, playerLit ? pz : ent.wpz);
    }
    hunterWaypoint(tx, tz, dt, true);
    if (hunterOpensDoor(dt)) chaseSpd = 0;
    // It waits at the edge of the light, unless it is going in for a switch.
    if (smilerBarred(ent.wpx, ent.wpz) && !smilerSwitch.active) { chaseSpd = 0; ent.lunge = 0; }
    if (world.indoors(cellOf(ent.wpx), cellOf(ent.wpz))) {   // Level 94: it waits outside, knocking
        if (shutOut(ent.wpx, ent.wpz)) chaseSpd = 0;   // until it breaks in (updateSiege)
        // It knows the player is in this house, so it does not lose them while
        // it waits; without this it gave up after searchTime and a house was
        // always safe.
        if (entDist < SIEGE_NEAR && houseKey(px, pz) == houseKey(ent.wpx, ent.wpz)) ent.lostT = 0;
        knockT -= dt;
        if (knockT <= 0 && entDist < 30.0f && chaseSpd == 0) {
            knockT = KNOCK_GAP + grng.f01() * 0.8f;
            knockedT = 0;
            const float inv = entDist > 0.01f ? 1.0f / entDist : 0.0f;
            play(Sfx::DoorKnock, grng.ri(0, 2))
                .atPan(clampf(((ent.x - px) * inv) * r2x + ((ent.z - pz) * inv) * r2z, -1.0f, 1.0f))
                .atVolume(clampf(2.0f / (1.0f + 0.03f * entDist * entDist), 0.15f, 0.9f));
        }
    }
    float sx = ent.wpx - ent.x, sz = ent.wpz - ent.z, sl = sqrtf(sx * sx + sz * sz) + 1e-4f;
    ent.x += sx / sl * chaseSpd * dt;
    ent.z += sz / sl * chaseSpd * dt;
    if (chaseSpd > 0 && sl > 0.05f) { ent.faceX = sx / sl; ent.faceZ = sz / sl; }
    world.collideCircle(ent.x, ent.z, 0.38f, ent.dispY);
    if (ent.lostT > hunter().searchTime) {
        ent.st = EState::Hidden;
        ent.nextSpawn = now + hunterGap(25 + grng.f01() * 40);
    }
    if (hidden && entDist < 2.2f && closeCallT <= 0) {   // close by, but he has not seen the hidden player
        closeCallT = 3.0f;
        play(Sfx::Heartbeat);
    }
    if (entDist < CATCH_REACH && level2 && ent.lunge > 0 && !hidden && hurtT <= 0) {
        if (hurtPlayer(now, ENTITY_HIT, hunterName(), ent.x, ent.z)) return true;
        // A hit: the lunge ends and he staggers.
        ent.lunge = 0; ent.lungeCd = HURT_GRACE + 1.0f; ent.stagger = 0.8f;
    }
    return false;
}

// How far the loudest noise carries this tick, in metres, and where it is.
// Usually the player; a playing deck that was set down is a separate source.
// The next point he walks to on the way to (tx, tz): straight there with
// line of sight or within 2.5 m, otherwise the next cell on the router's
// path. Recomputed every 0.25 s or on reaching the waypoint.
void Sim::hunterWaypoint(float tx, float tz, float dt, bool throughShut) {
    ent.repathT -= dt;
    float wdx = ent.wpx - ent.x, wdz = ent.wpz - ent.z;
    if (ent.repathT <= 0 || wdx * wdx + wdz * wdz < 0.20f) {
        ent.repathT = 0.25;
        int eci = cellOf(ent.x), eck = cellOf(ent.z);
        int oi, ok;
        float gx = tx - ent.x, gz = tz - ent.z;
        if (gx * gx + gz * gz > 2.5f * 2.5f && !world.lineOfSight(ent.x, ent.z, tx, tz) &&
            world.pathStep(eci, eck, cellOf(tx), cellOf(tz), oi, ok, throughShut) && !(oi == eci && ok == eck)) {
            ent.wpx = oi * CELL + 1.0f; ent.wpz = ok * CELL + 1.0f;
        } else {
            ent.wpx = tx; ent.wpz = tz;
        }
    }
}

// Stalking, he follows the player at STALK_SPEED, but only while they are
// not looking his way: inside STALK_WATCH_COS of their view with line of
// sight, he stands still. He does not follow a hidden player, open a shut
// door or go indoors (Level 94). Returns true if he moved.
// Guarding: back to the guard spot when more than GUARD_LEASH from it, at
// the stalk's pace; otherwise stand.
void Sim::hunterGuard(float dt) {
    if (ent.stagger > 0 || portableHypot(ent.guardX - ent.x, ent.guardZ - ent.z) < GUARD_LEASH) return;
    hunterWaypoint(ent.guardX, ent.guardZ, dt, false);
    if (smilerBarred(ent.wpx, ent.wpz)) return;
    float sx = ent.wpx - ent.x, sz = ent.wpz - ent.z, sl = sqrtf(sx * sx + sz * sz) + 1e-4f;
    float step = fminf(STALK_SPEED * dt, sl);
    ent.x += sx / sl * step;
    ent.z += sz / sl * step;
    world.collideCircle(ent.x, ent.z, 0.38f, ent.dispY);
}

// Suspicion in a stalk (SUS_*, slice 3 of docs/hunter-ai.md). The stare,
// the guard's sight and the player's own noise raise it; time lowers it. A
// noise that is not the player's own sends him to look (`lured`). True when
// the chase should start.
bool Sim::stalkSuspicion(float dt, bool entVisible, bool guardSees, bool &lured) {
    float rise = 0;
    if (entVisible && ent.gaze >= 0) {
        if (sense.dist < SUS_CLOSE_M) return true;
        rise += sense.dist < SUS_NEAR_M ? SUS_NEAR : SUS_STARE;
    }
    if (guardSees) rise += SUS_SEE;
    if (sense.hears) {
        const Noise &n = sense.heard;
        const float d = portableHypot(n.x - ent.x, n.z - ent.z);
        if (n.own) rise += SUS_NOISE * (1.0f - d / n.r);
        else if (!guardSees && (!ent.looking || portableHypot(n.x - ent.lookX, n.z - ent.lookZ) > LOOK_REACH)) {
            ent.looking = true;
            ent.lookX = n.x; ent.lookZ = n.z;
            ent.lookT = ent.lookFor = 0;
            ent.sus = fmaxf(ent.sus, SUS_ALERT);
            lured = true;
        }
    }
    ent.sus = rise > 0 ? fminf(1.0f, ent.sus + rise * dt) : fmaxf(0.0f, ent.sus - SUS_DECAY * dt);
    if (!ent.alerted && ent.sus >= SUS_ALERT) {   // the player hears that he has noticed something
        ent.alerted = true;
        const float dx = ent.x - px, dz = ent.z - pz, d = sense.dist, inv = d > 0.01f ? 1.0f / d : 0.0f;
        const float nearness = clampf(1.0f - d / 40.0f, 0.0f, 1.0f);
        play(Sfx::HunterAlert, (int)(ent.gait) & 1)
            .atPan(clampf((dx * r2x + dz * r2z) * inv, -1.0f, 1.0f))
            .atVolume(fmaxf(0.15f, nearness * nearness) * (sense.los ? 1.0f : 0.5f));
    }
    return ent.sus >= 1.0f;
}

// Walks to the spot he is looking at, at LOOK_SPEED, and stands there. He
// does not step indoors on Level 94 or, on the Smiler's levels, into light.
void Sim::hunterLook(float dt) {
    ent.lookFor += dt;
    const float d = portableHypot(ent.lookX - ent.x, ent.lookZ - ent.z);
    if (d < LOOK_REACH) {
        ent.lookT += dt;
        if (ent.lookT > LOOK_STAND) ent.looking = false;
        return;
    }
    if (ent.lookFor > LOOK_GIVEUP) { ent.looking = false; return; }
    if (ent.stagger > 0) return;   // shot: he stands until it wears off
    hunterWaypoint(ent.lookX, ent.lookZ, dt, false);
    if (world.indoors(cellOf(ent.wpx), cellOf(ent.wpz)) || smilerBarred(ent.wpx, ent.wpz)) { ent.looking = false; return; }
    float sx = ent.wpx - ent.x, sz = ent.wpz - ent.z, sl = sqrtf(sx * sx + sz * sz) + 1e-4f;
    float step = fminf(LOOK_SPEED * dt, sl);
    ent.x += sx / sl * step;
    ent.z += sz / sl * step;
    world.collideCircle(ent.x, ent.z, 0.38f, ent.dispY);
}

bool Sim::hunterStalk(float dt, bool watched) {
    if (watched || hidden || ent.stagger > 0) return false;
    if (ambush.active && ambushStep(dt)) return true;
    ambush.scanT -= dt;
    if (!ambush.active && ambush.restT <= 0 && ambush.scanT <= 0 && entDist >= AMBUSH_MIN_D && entDist <= AMBUSH_MAX_D) {
        ambush.scanT = AMBUSH_SCAN;
        const float speed = portableHypot(trackVx, trackVz);
        // Not when he is already ahead of the player.
        const bool behind = speed > 0.01f && entDist > 0.01f &&
            ((ent.x - px) * trackVx + (ent.z - pz) * trackVz) / (speed * entDist) < AMBUSH_BEHIND_COS;
        if (behind && planAmbush() && ambushStep(dt)) return true;
    }
    float tx = px, tz = pz;
    if (smilerLevel()) {   // held back by light, it goes to put it out (lights.cpp)
        const bool playerLit = smilerBarred(px, pz), wpLit = smilerBarred(ent.wpx, ent.wpz);
        smilerToSwitch(tx, tz, dt, playerLit || wpLit, playerLit ? px : ent.wpx, playerLit ? pz : ent.wpz);
    }
    hunterWaypoint(tx, tz, dt, false);
    if (world.indoors(cellOf(ent.wpx), cellOf(ent.wpz))) return false;
    if (smilerBarred(ent.wpx, ent.wpz) && !smilerSwitch.active) return false;
    float sx = ent.wpx - ent.x, sz = ent.wpz - ent.z, sl = sqrtf(sx * sx + sz * sz) + 1e-4f;
    float step = fminf(STALK_SPEED * dt, sl);
    ent.x += sx / sl * step;
    ent.z += sz / sl * step;
    world.collideCircle(ent.x, ent.z, 0.38f, ent.dispY);
    return true;
}

// The order is loudestNoise's: a later noise replaces an earlier one only
// when it carries further, unless it is forced.
void Sim::gatherNoises(NoiseList &out) const {
    auto add = [&](float x, float z, float r, bool force = false) { out.add(x, z, r, x == px && z == pz, force); };
    float steps = 5.0f;
    if (sprinting) steps = 20.0f;
    else if (velx * velx + velz * velz > 1.0f) steps = 11.0f;
    if (crouchCur > 0.7f) steps *= 0.45f;
    if (holdingBreath && velx * velx + velz * velz <= 1.0f) steps = 0;   // standing still and silent
    if (vent.crawling) steps = 0;   // in a duct: no footsteps (vents.cpp)
    if (level == LEVEL_FUN && music.playing) steps *= MUSIC_MASK;   // the music covers footsteps
    if (filmLevel >= FILM_LOUD) steps *= FILM_MASK;                     // a loud scene covers them too
    else if (filmLevel >= 0 && filmLevel <= FILM_DARK) steps *= FILM_HUSH;   // and a quiet one carries them
    if (!landmarks.empty() && landmarkDist < LANDMARK_MASK_R)           // so does a district's machine
        steps *= LANDMARK_MASK[(int)landmarks[0].kind];
    add(px, pz, steps);
    if (panting()) add(px, pz, PANT_NOISE * exertion);                       // out of breath after a sprint
    if (deck.playing) add(deck.carried ? px : deck.x, deck.carried ? pz : deck.z, TAPE_NOISE);
    if (gaspNoiseT > 0) add(px, pz, GASP_NOISE);                              // a gasp for air
    if (doorNoiseT > 0) add(px, pz, DOOR_NOISE);                              // a door shut or opened
    if (liftNoiseT > 0) add(liftNoiseX, liftNoiseZ, LIFT_NOISE);              // a lift arriving
    if (tileNoiseT > 0) add(tileNoiseX, tileNoiseZ, TILE_NOISE);              // a ceiling tile landing
    if (slotSpin.t > 0) add(slotSpin.x, slotSpin.z, SLOT_NOISE);              // reels turning
    if (wheel.spinning) add(wheel.a * CELL + 1.0f, wheel.b * CELL + 1.0f, ROULETTE_NOISE);   // a ball on the wheel
    if (parrotNoiseT > 0) add(parrot.x, parrot.z, PARROT_NOISE);              // the parrot squawking
    if (smoke.coughT > 0) add(px, pz, COUGH_NOISE);                           // a smoker's cough
    if (switchNoiseT > 0) add(switchNoiseX, switchNoiseZ, SWITCH_NOISE);      // a light switch flipped
    if (canNoiseT > 0) add(canNoiseX, canNoiseZ, CAN_NOISE);                  // a can the player knocked over
    if (slotSpin.bellsT > 0) add(slotSpin.x, slotSpin.z, SLOT_BELLS_NOISE);   // a jackpot's bells
    if (shushT > 1.5f) add(px, pz, AUDIENCE_NOISE);                           // the audience shushing the player
    if (coinNoiseT > 0) add(coinNoiseX, coinNoiseZ, COIN_NOISE);              // a tossed doubloon landing
    if (presentNoiseT > 0) add(presentNoiseX, presentNoiseZ, PRESENT_NOISE);  // a jack-in-the-box
    if (phone.ringing) add(phone.x, phone.z, PHONE_NOISE);                    // a phone ringing
    if (glassNoiseT > 0) add(glassNoiseX, glassNoiseZ, glassNoiseR);          // a step on glass
    if (breakerNoiseT > 0) add(breakerNoiseX, breakerNoiseZ, BREAKER_NOISE);  // a breaker thrown
    if (atmNoiseT > 0) add(atmNoiseX, atmNoiseZ, ATM_NOISE);                  // an ATM counting out
    if (ventNoiseT > 0) add(ventNoiseX, ventNoiseZ, VENT_GRATE_NOISE);        // a duct grille
    if (muzzleT > 0 || gunCd > SHOT_INTERVAL - 0.07f) add(px, pz, SHOT_NOISE, true);   // a shot
    bool justStruck = false;   // a flare's strike, whichever flare
    for (const FlareProj &f : litFlares) if (f.active && f.burn > FLAREBURN - 0.6f) justStruck = true;
    if (justStruck) add(px, pz, FLARE_STRIKE_NOISE, true);
    if (moths.mode == MothMode::Chase || moths.mode == MothMode::Flare)       // a swarm off its light
        add(moths.pos.x, moths.pos.z, MOTH_NOISE);
    if (trapNoiseT > 0) add(trapNoiseX, trapNoiseZ, trapNoise);               // a mantrap snapping shut
}

float Sim::loudestNoise(float &x, float &z) const {
    NoiseList all;
    gatherNoises(all);
    float noise = all.n[0].r;
    x = all.n[0].x; z = all.n[0].z;
    for (int i = 1; i < all.count; i++) {
        const Noise &e = all.n[i];
        if (!e.force && e.r <= noise) continue;
        noise = e.r; x = e.x; z = e.z;
    }
    return noise;
}

// Loudness at the listener falls linearly to nothing at the radius, so a
// doubloon landing beside him outranks a phone at the edge of its 18 m.
bool Sim::heardNoise(float lx, float lz, Noise &out) const {
    NoiseList all;
    gatherNoises(all);
    float loudest = 0;
    for (int i = 0; i < all.count; i++) {
        Noise e = all.n[i];
        if (e.r <= 0) continue;
        if (e.r > QUIET_NOISE) e.r = fmaxf(QUIET_NOISE, e.r * hunter().hearing);
        const float dx = e.x - lx, dz = e.z - lz, d2 = dx * dx + dz * dz;
        if (d2 >= e.r * e.r) continue;
        const float loud = 1.0f - sqrtf(d2) / e.r;
        if (loud <= loudest) continue;
        loudest = loud; out = e;
    }
    return loudest > 0;
}

void Sim::hunterNotice(float x, float z) {
    // Which way they are going: (fromX, fromZ) trails SEARCH_TRAIL m behind
    // the places he notices. A jump is another noise, not the player moving.
    const float jx = x - ent.searchX, jz = z - ent.searchZ;
    if (jx * jx + jz * jz > SEARCH_JUMP * SEARCH_JUMP) { ent.fromX = x; ent.fromZ = z; }
    const float tx = x - ent.fromX, tz = z - ent.fromZ, tl = portableHypot(tx, tz);
    if (tl > SEARCH_TRAIL) {
        ent.fromX = x - tx / tl * SEARCH_TRAIL;
        ent.fromZ = z - tz / tl * SEARCH_TRAIL;
    }
    search.open = search.arrived = false;
    search.target = -1;
    search.rushT = 0;
    ent.lastX = x;
    ent.lastZ = z;
    ent.lostT = 0;
    ent.searchX = x;
    ent.searchZ = z;
    ent.checkT = 0;
    ent.atCover = false;
}

// A shut door on an edge of his cell, within reach, with his waypoint on the
// far side: he stops and knocks on it every DOOR_KNOCK s, and after DOOR_OPEN_TIME s
// it is open. Without this the router (which passes shut doors for him) walks
// him into the leaf and collision holds him there.
bool Sim::hunterOpensDoor(float dt) {
    const double now = stepNow;
    const int ci = cellOf(ent.x), ck = cellOf(ent.z);
    struct Edge { int i, k; bool west; float line; bool alongX; };
    const Edge edges[4] = { { ci, ck, false, ck * CELL, false }, { ci, ck + 1, false, (ck + 1) * CELL, false },
                            { ci, ck, true, ci * CELL, true }, { ci + 1, ck, true, (ci + 1) * CELL, true } };
    for (const Edge &e : edges) {
        if ((e.west ? world.wallWVal(e.i, e.k) : world.wallNVal(e.i, e.k)) != WALL_SHUT) continue;
        float me = e.alongX ? ent.x - e.line : ent.z - e.line;
        float wp = e.alongX ? ent.wpx - e.line : ent.wpz - e.line;
        if (fabsf(me) > 0.9f || (me < 0) == (wp < 0)) continue;   // too far, or not in his way
        if (ent.doorT <= 0 || ent.doorI != e.i || ent.doorK != e.k || ent.doorWest != e.west) {   // a new door
            ent.doorT = 0; ent.doorI = e.i; ent.doorK = e.k; ent.doorWest = e.west; ent.shoves = 0;
        }
        float before = ent.doorT;
        ent.doorT += dt;
        float dx = (e.west ? e.i * CELL : e.i * CELL + 1.0f) - px, dz = (e.west ? e.k * CELL + 1.0f : e.k * CELL) - pz;
        float d = sqrtf(dx * dx + dz * dz) + 1e-4f;
        float pan = clampf((dx / d) * r2x + (dz / d) * r2z, -1.0f, 1.0f);
        if (floorf(ent.doorT / DOOR_KNOCK) > floorf(before / DOOR_KNOCK) || before == 0.0f)
            play(Sfx::DoorKnock, grng.ri(0, 2)).atPan(pan).atVolume(clampf(2.0f / (1.0f + 0.04f * d * d), 0.1f, 1.0f));
        // The player holding this door shut: a shove instead of the opening.
        const bool held = bracing && doorReach.ok && doorReach.i == e.i && doorReach.k == e.k && doorReach.west == e.west;
        if (ent.doorT >= DOOR_OPEN_TIME && held && stamina >= BRACE_COST) {
            if (ent.shoves == 0) ent.shovesToQuit = grng.ri(BRACE_QUIT_MIN, BRACE_QUIT_MAX);
            ent.shoves++;
            stamina -= BRACE_COST;
            ent.doorT = 1e-4f;   // still at this door; the next shove after DOOR_OPEN_TIME
            shoveT = 0;
            fear = fmaxf(fear, 0.8f);
            play(Sfx::DoorShut, 2).atPan(pan).atPitch(0.62f).atVolume(1.0f);
            if (ent.shoves >= ent.shovesToQuit) {   // he gives up and goes
                ent.st = EState::Hidden;
                ent.nextSpawn = now + hunterGap(30 + grng.f01() * 30);
                ent.doorT = 0;
                deckNoteT = 2.4f; deckNote = "it stops pushing.";
            }
            return true;
        }
        if (ent.doorT >= DOOR_OPEN_TIME && held) {   // the stamina is spent: it bursts open
            world.shutEdge(e.i, e.k, e.west, false);
            shadowsStale = true;
            ent.doorT = 0;
            play(Sfx::DoorShut, 2).atPan(pan).atPitch(0.5f).atVolume(1.0f);
            // Knocked back from his side of the door. It never kills: the
            // lunge that follows can.
            if (hurtT <= 0) {
                hurtPlayer(now, fmaxf(0.0f, fminf(BURST_HIT, health - 0.05f)), hunterName(), ent.x, ent.z);
                velx *= BURST_PUSH / 6.0f; velz *= BURST_PUSH / 6.0f;   // hurtPlayer pushes at 6 m/s
            }
            fear = 1.0f;
            return false;
        }
        if (ent.doorT >= DOOR_OPEN_TIME) {
            world.shutEdge(e.i, e.k, e.west, false);
            shadowsStale = true;
            ent.doorT = 0;
            play(Sfx::DoorShut, 2).atPan(pan).atPitch(0.8f).atVolume(clampf(2.4f / (1.0f + 0.04f * d * d), 0.1f, 1.0f));
            return false;
        }
        return true;
    }
    ent.doorT = 0;
    return false;
}

// The working fittings of the 3 x 3 nearest the player that light the spot:
// each gives its output, falling to nothing at 0.55 of the grid pitch plus
// 1.5 m, if no wall is in between. The hunter's dark area and a blackout dim
// them as the shader does (shaders.cpp, uEntDark). Faulty tubes count as on.
float Sim::lightAtPlayer() {
    float lit = lightAt(px, pz, true);
    if (lanternLit()) {   // Clark's lantern lights the player near it
        const Vec3 l = lanternPos();
        const float d = portableHypot(l.x - px, l.z - pz);
        if (d < LANTERN_REACH && world.lineOfSight(px, pz, l.x, l.z))
            lit = fmaxf(lit, LANTERN_LIGHT * (1.0f - d / LANTERN_REACH));
    }
    return lit;
}

bool Sim::smilerBarred(float x, float z) { return smilerLevel() && lightAt(x, z, false) >= SMILER_LIGHT; }

float Sim::lightAt(float x, float z, bool hunterDims) {
    if (level == MOTION) return clampf(blackoutCur, 0.0f, 1.0f);   // the sky: daylight, or night
    float ls = LEVEL_RULES[level].ls, reach = 0.55f * ls + 1.5f;
    int gx0 = (int)floorf(x / ls), gz0 = (int)floorf(z / ls);
    float lit = 0;
    for (int dx = -1; dx <= 1; dx++)
        for (int dz = -1; dz <= 1; dz++) {
            LightFitting f = fittingAt(world, gx0 + dx, gz0 + dz);
            if (f.gap != FittingGap::None || f.dead) continue;
            float d = portableHypot(f.pos.x - x, f.pos.z - z);
            if (d >= reach || !world.lineOfSight(x, z, f.pos.x, f.pos.z)) continue;
            float k = f.output * (1.0f - d / reach);
            if (hunterDims && ent.st != EState::Hidden && entDarkCur > 0.01f) {
                float t = clampf((portableHypot(f.pos.x - ent.x, f.pos.z - ent.z) - 2.0f) / 7.0f, 0.0f, 1.0f);
                k *= 1.0f + (t * t * (3.0f - 2.0f * t) - 1.0f) * entDarkCur;
            }
            lit += k;
        }
    return clampf(lit * 1.6f * blackoutCur, 0.0f, 1.0f);
}

// The newest blood drop he can see within BLOOD_SCENT m, if it is newer than
// the last he followed: he goes to it, which leads him along the trail.
bool Sim::followBlood() {
    const BloodDrop *newest = nullptr;
    for (const BloodDrop &b : blood) {
        if (b.storey != world.storey || b.t <= ent.trailT) continue;
        if (newest && b.t <= newest->t) continue;
        float dx = b.pos.x - ent.x, dz = b.pos.z - ent.z;
        if (dx * dx + dz * dz > BLOOD_SCENT * BLOOD_SCENT) continue;
        if (!world.lineOfSight(ent.x, ent.z, b.pos.x, b.pos.z)) continue;
        newest = &b;
    }
    if (!newest) return false;
    ent.trailT = newest->t;
    hunterNotice(newest->pos.x, newest->pos.z);
    return true;
}
