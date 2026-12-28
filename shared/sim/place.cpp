// Blackouts, whispers, sanity and its slide, shifting walls, exits, Level 0's
// Manila Room, and the distant one-shots.
#include "../core/fp_strict.h"
#include "sim.h"
#include "../core/layout.h"
#include <cmath>

// Full to empty in about 9 / 7.5 / 6.5 / 4 / 5.3 / 6 / 7 minutes, standing in
// the light with nothing hunting.
float Sim::sanityDrain(int lv) {
    static const float R[NLEVELS] = { 1.0f / 540, 1.0f / 450, 1.0f / 390, 1.0f / 240, 1.0f / 320, 1.0f / 360, 1.0f / 420 };
    return R[(lv < 0 || lv >= NLEVELS) ? 0 : lv];
}

void Sim::updateAmbience(float dt, double now) {
    if (level != 2 && whisperT <= 0 && now > nextWhisper && ent.st == EState::Hidden) {
        whisperT = 4.5f;
        nextWhisper = now + (70 + grng.f01() * 90) * (0.35 + 0.65 * sanity);
    }
    whisperT = level == 2 ? 0 : fmaxf(0, whisperT - dt);
    ambience.whisper = whisperT > 0 ? 0.55f : 0.0f;

    updateFilm(now);
    updateAudience(dt, now);
    bool blackout = now < blackoutEnd;
    if (!blackout && now > nextBlackout) {
        blackoutEnd = now + 2.5 + grng.f01() * 4.0;
        nextBlackout = blackoutIn(blackoutEnd, 45, 75);
        if (grng.f01() < 0.45f && ent.st == EState::Hidden)
            ent.nextSpawn = blackoutEnd + 1.5;   // the hunter spawns as the lights return
        blackout = true;
    }
    // Level 94's sky dims at night as the tubes do in a blackout.
    blackoutCur += ((blackout ? 0.02f : daylight()) - blackoutCur) * fminf(1, 18 * dt);
    ambience.hum = blackout ? 0.12f : inManila ? 0.22f : 1.0f;   // the Manila Room has a lower hum

    updateRoomSound(blackout);
    updateDistant(now);
    if (updateSanity(dt, blackout, now)) return;
    updatePhantom(dt, now);
    updatePhone(dt);
    updateBreakers(dt, now);

    // During the slide, walls start to shift.
    if (level != 2 && slide > 0.0f && now > nextShift && !inMenu) {
        nextShift = now + SHIFT_GAP_MIN + grng.f01() * SHIFT_GAP_SPAN * (1.0f - slide);
        if (shiftAWall()) shadowsStale = true;
    }

    for (size_t i = 0; i < confetti.size();) {   // popped balloons: drift down, settle, fade
        Confetti &c = confetti[i];
        c.vel.y -= 3.4f * dt;
        c.vel.x *= 0.96f; c.vel.z *= 0.96f;
        c.pos.x += c.vel.x * dt; c.pos.y += c.vel.y * dt; c.pos.z += c.vel.z * dt;
        c.life -= dt;
        float fy = world.floorY(cellOf(c.pos.x), cellOf(c.pos.z));
        if (c.pos.y < fy + 0.02f) { c.pos.y = fy + 0.02f; c.vel = { 0, 0, 0 }; c.life -= dt * 3.0f; }
        if (c.life <= 0) confetti[i] = confetti.back(), confetti.pop_back();
        else ++i;
    }
}

// The theater: the shot showing in the auditorium the player stands in (core's
// filmShot, the same the screen shows), for the footstep cover in
// loudestNoise and the soundtrack in the ambience bed. A blackout stops the
// projector, as it darkens the screen.
void Sim::updateFilm(double now) {
    filmLevel = -1;
    ambience.film = 0;
    if (level != THEATER || inMenu || now < blackoutEnd) return;
    const int pcx = fdiv(cellOf(px), CCELLS), pcz = fdiv(cellOf(pz), CCELLS);
    for (const Auditorium &a : world.auditoriums(pcx, pcz)) {
        if (px < a.rect[0] || px > a.rect[2] || pz < a.rect[1] || pz > a.rect[3]) continue;
        const FilmShot shot = filmShot(a.seed, (float)now);
        filmLevel = shot.level;
        filmShotIndex = shot.index;
        ambience.film = filmLevel;
        return;
    }
}

// The audience: in a dark shot the seated figures turn to the room, and a
// player standing in the auditorium for AUDIENCE_GRACE s is shushed, once a
// shot. The shush is a noise at the player, and it brings a hidden hunter's
// spawn forward. Crouching, or hiding by the seats, keeps them quiet.
void Sim::updateAudience(float dt, double now) {
    shushT = fmaxf(0.0f, shushT - dt);
    const bool dark = filmLevel >= 0 && filmLevel <= FILM_DARK;
    if (!dark || crouchCur >= AUDIENCE_CROUCH || hidden || deathT > 0 || shushedShot == filmShotIndex) {
        audienceT = 0;
        return;
    }
    audienceT += dt;
    if (audienceT < AUDIENCE_GRACE) return;
    shushedShot = filmShotIndex;
    shushT = AUDIENCE_NOISE_TIME + 1.5f;
    play(Sfx::Shush).atVolume(0.85f);
    fear = fmaxf(fear, 0.45f);
    if (ent.st == EState::Hidden) ent.nextSpawn = fmin(ent.nextSpawn, now + AUDIENCE_CALL);
}

// The hum gets louder under a working fitting, and the reverb follows the
// size of the space the player is in.
void Sim::updateRoomSound(bool blackout) {
    // Fittings sit at the centres of the level's uLS grid (the shader's), so
    // the nearest is the player's position rounded to it.
    float ls = LEVEL_RULES[level].ls;
    float nx = (floorf(px / ls) + 0.5f) * ls, nz = (floorf(pz / ls) + 0.5f) * ls;
    float pd = sqrtf((px - nx) * (px - nx) + (pz - nz) * (pz - nz));
    ambience.panel = (blackout || inManila) ? 0.0f : clampf(1.0f - pd / 4.0f, 0.0f, 1.0f);   // gone by 4 m

    // The mean open run in the four cardinal directions, the same measure the
    // map harness reports.
    int ci = cellOf(px), ck = cellOf(pz);
    const int DIRS[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
    int total = 0;
    for (auto &d : DIRS) {
        int a = ci, b = ck;
        for (int step = 0; step < ROOM_PROBE; step++) {
            int na = a + d[0], nb = b + d[1];
            if (!world.canStep(a, b, na, nb)) break;
            a = na; b = nb; total++;
        }
    }
    float openRun = (total / 4.0f) * CELL;
    ambience.space = clampf(openRun / (ROOM_PROBE * CELL), 0.0f, 1.0f);
}

// Sanity only drains on its own. Below SLIDE_FROM is the slide: the view
// narrows, the whispers get louder, the heartbeat plays, and zero ends the run.
bool Sim::updateSanity(float dt, bool blackout, double now) {
    float drain = sanityDrain(level);
    if (blackout) drain *= 2.2f;
    else if (!flashOn && !anyFlareLit()) drain *= 1.35f;
    if (ent.st == EState::Chase) drain *= 2.6f;
    else if (ent.st != EState::Hidden) drain *= 1.5f;
    if (hidden) drain *= 0.45f;
    else if (crouchCur > 0.7f) drain *= 0.8f;
    drain *= 1.0f + 0.6f * migraine;
    // The Poolrooms and the Manila Room restore some.
    sanity = clampf(sanity + ((level == 2 || inManila) ? 0.018f : -drain) * dt, 0.0f, 1.0f);

    static const char *SANITY_LINES[] = {
        "your hands won't hold still.",
        "the corridor is not the same width twice.",
        "something is breathing in time with you.",
        "you are not going to remember this part.",
    };
    int stage = sanity < 0.12f ? 4 : sanity < 0.30f ? 3 : sanity < 0.50f ? 2
              : sanity < 0.72f ? 1 : 0;
    if (stage > sanityStage) {           // crossed a threshold: show the warning once
        sanityStage = stage;
        sanityWarnT = 4.0f;
        sanityLine = SANITY_LINES[stage - 1];
    } else if (stage < sanityStage) {
        sanityStage = stage;             // a drink raises it again and re-arms the warning
    }
    sanityWarnT = fmaxf(0, sanityWarnT - dt);

    if (sanity < 0.34f && now > nextHeartbeat) {   // heartbeat, faster and louder during the slide
        play(Sfx::Heartbeat).atVolume(clampf(0.55f + 0.45f * slide, 0.0f, 1.0f));
        nextHeartbeat = now + (1.1 + sanity * 3.4) * (1.0f - 0.45f * slide);
    }
    slide = clampf((SLIDE_FROM - sanity) / SLIDE_FROM, 0.0f, 1.0f);
    if (slide > 0.0f) {
        ambience.whisper = fmaxf(ambience.whisper, 0.30f + 0.70f * slide);
        fear = fmaxf(fear, 0.35f + 0.55f * slide);
    }
    if (sanity <= 0.0f && deathT <= 0 && !inMenu) {
        dieRun(now, "THE PLACE ITSELF", "YOU STOPPED KEEPING TRACK");
        return true;
    }
    return false;
}

// Closes one doorway near the player. Neither cell it joins may be in the
// player's line of sight, and both keep two other ways out, so no area is
// sealed off.
bool Sim::shiftAWall() {
    int ci = cellOf(px), ck = cellOf(pz);
    auto ways = [&](int a, int b) {
        int n = 0;
        if (!blocksEdge(world.wallNVal(a, b))) n++;
        if (!blocksEdge(world.wallNVal(a, b + 1))) n++;
        if (!blocksEdge(world.wallWVal(a, b))) n++;
        if (!blocksEdge(world.wallWVal(a + 1, b))) n++;
        return n;
    };
    for (int tries = 0; tries < 24; tries++) {
        int a = ci + grng.ri(-SHIFT_RING, SHIFT_RING);
        int b = ck + grng.ri(-SHIFT_RING, SHIFT_RING);
        int d2 = (a - ci) * (a - ci) + (b - ck) * (b - ck);
        if (d2 < 9) continue;                       // not right next to the player
        bool west = grng.ri(0, 1) != 0;
        if (blocksEdge(west ? world.wallWVal(a, b) : world.wallNVal(a, b))) continue;   // already not a doorway
        int oa = west ? a - 1 : a, ob = west ? b : b - 1;   // the cell on the far side
        if (world.pillarAt(a, b) || world.pillarAt(oa, ob)) continue;
        if (ways(a, b) < 3 || ways(oa, ob) < 3) continue;
        float cx = a * CELL + 1.0f, cz = b * CELL + 1.0f;
        float ox = oa * CELL + 1.0f, oz = ob * CELL + 1.0f;
        if (world.lineOfSight(px, pz, cx, cz)) continue;
        if (world.lineOfSight(px, pz, ox, oz)) continue;
        world.shiftEdge(a, b, west);
        return true;
    }
    return false;
}

// Both exit orientations are checked at every cell, and the scan stops at
// the first exit taken: after applyLevel the old coordinates are invalid.
void Sim::updateExits(double now) {
    if (now >= nextExitScan) { scanExits(); nextExitScan = now + EXIT_SCAN_GAP; }
    exitNear = !inMenu && deathT <= 0 && winT <= 0 && wayOpen() && exitInReach();
    if (escapeT > 0) return;
    int ci = cellOf(px), ck = cellOf(pz);
    for (int dx = -1; dx <= 1; dx++) for (int dz = -1; dz <= 1; dz++)
    for (int west = 0; west < 2; ++west) {
        int i = ci + dx, k = ck + dz;
        if ((west ? world.wallWVal(i, k) : world.wallNVal(i, k)) != WALL_EXIT) continue;
        float doorX = i * CELL + (west ? 0.0f : CELL * 0.5f);
        float doorZ = k * CELL + (west ? CELL * 0.5f : 0.0f);
        float ddx = px - doorX, ddz = pz - doorZ;
        if (ddx * ddx + ddz * ddz < 0.72f * 0.72f) {
            // Walking through goes on to the next level; on the last one it is
            // the way out (docs/run-structure.md).
            if (finalLevel()) { escapeCount++; winRun(now); return; }
            play(Sfx::Win);
            escapeT = 6.0f; escapeCount++;
            bankRecords();
            applyLevel(EXIT_NEXT[level], now);
            Vec2 spot = world.findOpenSpot(px, pz);
            px = spot.x; pz = spot.y; velx = velz = 0; py = 0; vy = 0; grounded = true;
            ent.st = EState::Hidden; ent.nextSpawn = now + 30;
            return;
        }
    }
}

bool Sim::exitInReach() {
    const int ci = cellOf(px), ck = cellOf(pz);
    for (int dx = -1; dx <= 1; dx++) for (int dz = -1; dz <= 1; dz++)
        for (int west = 0; west < 2; ++west) {
            const int i = ci + dx, k = ck + dz;
            if ((west ? world.wallWVal(i, k) : world.wallNVal(i, k)) != WALL_EXIT) continue;
            const float doorX = i * CELL + (west ? 0.0f : CELL * 0.5f);
            const float doorZ = k * CELL + (west ? CELL * 0.5f : 0.0f);
            const float ddx = px - doorX, ddz = pz - doorZ;
            if (ddx * ddx + ddz * ddz < EXIT_USE_REACH * EXIT_USE_REACH) return true;
        }
    return false;
}

const char *const MANILA_NOTES[MANILA_NOTE_COUNT][4] = {
    { "if you are reading this you noclipped in, same as all of us.",
      "this room is safe. the hum is quieter here. sit down a minute.",
      "you will not meet anyone out there. you only meet people in here.",
      "(E for the next page)" },
    { "the only way out of level 0 is the way you came in: noclip.",
      "find a wall that is not quite there. the paper TEARS on it,",
      "just for a second, like a bad tape. walk straight into it.",
      "i chalked an arrow outside the door that faces the nearest one." },
    { "do not drink what is in the carpet. it is not water.",
      "there is almond water in the cupboard under this table. take it.",
      "the lights give you a migraine that follows you out. rest in here.",
      "- left by the ones before you" },
};

// The second note says the way out is chalked, so draw that arrow: outside
// whichever of the room's four doors best faces the nearest exit,
// searching up to three chunks away.
void Sim::markWayOut() {
    int ci = cellOf(manilaX), ck = cellOf(manilaZ);
    float bestD2 = 1e30f, tx = 0, tz = 0;
    for (int dk = -48; dk <= 48; dk++) for (int di = -48; di <= 48; di++) {
        int i = ci + di, k = ck + dk;
        bool n = world.wallNVal(i, k) == WALL_EXIT, w = world.wallWVal(i, k) == WALL_EXIT;
        if (!n && !w) continue;
        float ex = i * CELL + (n ? 1.0f : 0.0f), ez = k * CELL + (n ? 0.0f : 1.0f);
        float d2 = (ex - manilaX) * (ex - manilaX) + (ez - manilaZ) * (ez - manilaZ);
        if (d2 < bestD2) { bestD2 = d2; tx = ex; tz = ez; }
    }
    if (bestD2 >= 1e30f) return;   // none in reach
    // The doors as (outward direction, centre of the opening).
    const float DOORS[4][4] = {
        {  0, -1, manilaX - 1.0f, manilaZ - 4.0f },   // north, in room cell 7
        {  0,  1, manilaX + 1.0f, manilaZ + 4.0f },   // south, cell 8
        { -1,  0, manilaX - 4.0f, manilaZ + 1.0f },   // west, cell 8
        {  1,  0, manilaX + 4.0f, manilaZ - 1.0f },   // east, cell 7
    };
    float dx = tx - manilaX, dz = tz - manilaZ, dl = sqrtf(dx * dx + dz * dz);
    int pick = 0; float pd = -2;
    for (int q = 0; q < 4; q++) {
        float dot = (DOORS[q][0] * dx + DOORS[q][1] * dz) / dl;
        if (dot > pd) { pd = dot; pick = q; }
    }
    float mx = DOORS[pick][2] + DOORS[pick][0] * 1.3f, mz = DOORS[pick][3] + DOORS[pick][1] * 1.3f;
    float yawTo = portableAtan2(tz - mz, tx - mx);
    chalk[level].insert(chalk[level].begin(), ChalkMark{ { mx, world.groundAt(mx, mz, 0.0f) + 0.016f, mz }, yawTo, false,
                                                         world.storey });
}

void Sim::updateManila(float dt, double now) {
    manilaNear = level == 0 && world.manilaNear(px, pz, manilaX, manilaZ);
    bool wasIn = inManila;
    inManila = manilaNear && fabsf(px - manilaX) < 3.9f && fabsf(pz - manilaZ) < 3.9f;
    if (inManila && !wasIn && !manilaSeen) { manilaSeen = true; manilaCardT = 5.0f; }
    manilaCardT = fmaxf(0, manilaCardT - dt);
    noteT = fmaxf(0, noteT - dt);
    if (noteT > 0 && !inManila) noteT = fminf(noteT, 1.0f);   // the player left the room: fade the note out

    // The migraine builds under Level 0's tubes (about four minutes to full),
    // eases anywhere else, fastest in the Manila Room, and is kept through a
    // noclip.
    bool blackout = now < blackoutEnd;
    if (level == 0 && !inManila && !blackout) {
        migraine = fminf(1.0f, migraine + dt / 240.0f * (0.45f + 0.55f * ambience.panel));
    } else {
        migraine = fmaxf(0.0f, migraine - dt / (inManila ? 25.0f : 150.0f));
    }
    if (migraine > 0.35f && !migraineWarned) {
        migraineWarned = true;
        sanityWarnT = 4.0f;
        sanityLine = "the hum has worked its way in behind your eyes.";
    }
}

// Plays the level's distant one-shot when due, at a random bearing, rate and
// volume. Nothing in the world is placed at that bearing.
void Sim::updateDistant(double now) {
    const Distant kind = LEVEL_RULES[level].distant;
    if (kind == Distant::None || now < nextDistant) return;
    Rng &r = distantRng;
    nextDistant = now + (DISTANT_GAP + r.f01() * DISTANT_SPAN) * (0.45 + 0.55 * sanity);
    const int variant = r.ri(0, 2);
    const float bearing = r.f01() * TAU, rate = 0.92f + r.f01() * 0.16f, volume = 0.32f + r.f01() * 0.22f;
    // Skipped on the title and death cards and in the Manila Room. The draws
    // above happen either way, so the sequence does not depend on them.
    if (inMenu || deathT > 0 || inManila) return;
    const Sfx sfx = kind == Distant::Door ? Sfx::FarDoor : kind == Distant::Clang ? Sfx::FarClang
                  : kind == Distant::Pop ? Sfx::FarPop : kind == Distant::Boom ? Sfx::FarBoom : Sfx::FarJingle;
    play(sfx, variant)
        .atPan(clampf(portableCos(bearing) * r2x + portableSin(bearing) * r2z, -1.0f, 1.0f))
        .atPitch(rate)
        .atVolume(volume);
}

// LEVEL FUN only. The stop and its length are decided on arrival and at each
// switch from musicRng, so they do not depend on what the player does.
void Sim::updatePartyMusic(float dt) {
    music.heardT = fmaxf(0, music.heardT - dt);
    if (level != LEVEL_FUN || inMenu || deathT > 0) return;
    music.next -= dt;
    if (music.next <= 0) {
        music.playing = !music.playing;
        music.stopped = 0; music.heard = false;
        music.next = music.playing ? MUSIC_PLAY_MIN + musicRng.f01() * MUSIC_PLAY_SPAN
                                   : MUSIC_STOP_MIN + musicRng.f01() * MUSIC_STOP_SPAN;
    }
    if (music.playing) return;
    music.stopped += dt;
    if (music.heard || music.stopped < MUSIC_GRACE) return;
    if (portableHypot(velx, velz) <= MUSIC_STILL) return;
    music.heard = true; music.heardT = 2.5f;
    play(Sfx::Scare).atPitch(0.8f).atVolume(0.7f);
    callHunter();
}

// The nearest exit edge within EXIT_HEAR_M, and whether a wall is in the way.
// About 3,700 edge reads, so it runs every EXIT_SCAN_GAP s, not every tick.
void Sim::scanExits() {
    const int r = (int)(EXIT_HEAR_M / CELL) + 1;
    int ci = cellOf(px), ck = cellOf(pz);
    float nearest = EXIT_HEAR_M;
    nearExit.found = false;
    for (int i = ci - r; i <= ci + r; i++)
        for (int k = ck - r; k <= ck + r; k++)
            for (int west = 0; west < 2; ++west) {
                if ((west ? world.wallWVal(i, k) : world.wallNVal(i, k)) != WALL_EXIT) continue;
                float x = i * CELL + (west ? 0.0f : CELL * 0.5f), z = k * CELL + (west ? CELL * 0.5f : 0.0f);
                float d = portableHypot(x - px, z - pz);
                if (d < nearest) { nearest = d; nearExit.found = true; nearExit.x = x; nearExit.z = z; }
            }
    if (nearExit.found) nearExit.los = world.lineOfSight(px, pz, nearExit.x, nearExit.z);
    if (wayOn.placed && world.storey == 0)
        wayOn.los = portableHypot(wayOn.x - px, wayOn.z - pz) < EXIT_HEAR_M && world.lineOfSight(px, pz, wayOn.x, wayOn.z);
}

// Level from the distance now, bearing against the player's right vector now,
// so turning pans it at once between scans.
// The way on is heard out to WAYON_HEAR_M with the same curve, so a level
// always has a direction; the louder of the two is the cue.
void Sim::exitCue(float &lvl, float &pan) {
    lvl = 0; pan = 0;
    auto cue = [&](float x, float z, float reach, bool los) {
        float d = portableHypot(x - px, z - pz);
        if (d >= reach) return;
        float near = 1.0f - d / reach, l = near * near * (los ? 1.0f : EXIT_THROUGH);
        if (l <= lvl) return;
        lvl = l;
        pan = d > 0.01f ? clampf(((x - px) * r2x + (z - pz) * r2z) / d, -1.0f, 1.0f) : 0.0f;
    };
    if (nearExit.found) cue(nearExit.x, nearExit.z, EXIT_HEAR_M, nearExit.los);
    if (wayOn.placed && world.storey == 0) cue(wayOn.x, wayOn.z, WAYON_HEAR_M, wayOn.los);
}

// A phantom of the level's hunter, at low sanity (PHANTOM_*). Placed only
// where the player can see it but is not looking: the edge of the view.
void Sim::updatePhantom(float dt, double now) {
    if (phantomEntry != levelEntries) {   // a new level or visit: start over
        phantomEntry = levelEntries;
        phantom = Phantom{};
        phantomRng = Rng(hash64((uint64_t)world.seed ^ ((uint64_t)level << 40) ^ ((uint64_t)world.visit << 48) ^ 0x9A47013ULL));
        nextPhantom = now + PHANTOM_GAP_MAX * phantomRng.f01();
    }
    Phantom &p = phantom;
    if (p.fadeT > 0) {   // going
        p.fadeT -= dt;
        if (p.fadeT <= 0) p = Phantom{};
        return;
    }
    const bool allowed = !inMenu && deathT <= 0 && !hunterAsleep() && ent.st == EState::Hidden &&
                         !mannequin.active && sanity < PHANTOM_BELOW;
    if (p.active) {
        p.life += dt;
        float dx = p.x - px, dz = p.z - pz, d = sqrtf(dx * dx + dz * dz) + 1e-4f;
        bool onIt = (dx * fwd.x + dz * fwd.z) / d > PHANTOM_LOOK_COS && world.lineOfSight(px, pz, p.x, p.z);
        p.seen = onIt ? p.seen + dt : 0.0f;
        if (!allowed || p.seen >= PHANTOM_LOOK_TIME || d < PHANTOM_CLOSE || p.life >= PHANTOM_LIFE) {
            p.looked = p.seen >= PHANTOM_LOOK_TIME || d < PHANTOM_CLOSE;
            p.fadeT = PHANTOM_FADE_OUT;
            if (p.looked) whisperT = fmaxf(whisperT, 1.5f);   // a whisper as it goes
        }
        return;
    }
    if (!allowed || now < nextPhantom) return;
    float depth = clampf((PHANTOM_BELOW - sanity) / PHANTOM_BELOW, 0.0f, 1.0f);
    nextPhantom = now + PHANTOM_GAP_MAX + (PHANTOM_GAP_MIN - PHANTOM_GAP_MAX) * depth + PHANTOM_GAP_JITTER * phantomRng.f01();
    if (!placePhantom()) nextPhantom = now + 3.0;   // nowhere in view: try again soon
}

// Six tries at a spot PHANTOM_NEAR..FAR m out, PHANTOM_SIDE_MIN..MAX degrees
// to a random side of the view, open and in line of sight. Always draws
// three numbers a try, so a failed try does not change the next.
bool Sim::placePhantom() {
    const float yaw0 = portableAtan2(fwd.z, fwd.x);
    for (int t = 0; t < 6; t++) {
        float side = phantomRng.f01() < 0.5f ? -1.0f : 1.0f;
        float off = (PHANTOM_SIDE_MIN + (PHANTOM_SIDE_MAX - PHANTOM_SIDE_MIN) * phantomRng.f01()) * (TAU / 360.0f);
        float dist = PHANTOM_NEAR + (PHANTOM_FAR - PHANTOM_NEAR) * phantomRng.f01();
        float a = yaw0 + side * off;
        Vec2 spot = world.findOpenSpot(px + portableCos(a) * dist, pz + portableSin(a) * dist);
        float dx = spot.x - px, dz = spot.y - pz, d = sqrtf(dx * dx + dz * dz);
        if (d < PHANTOM_NEAR - 2.0f || d > PHANTOM_FAR + 2.0f) continue;
        float c = (dx * fwd.x + dz * fwd.z) / d;
        if (c > PHANTOM_LOOK_COS || c < 0.5f) continue;   // in the view, not on its centre
        if (!world.lineOfSight(px, pz, spot.x, spot.y) || world.indoors(cellOf(spot.x), cellOf(spot.y))) continue;
        phantom = Phantom{};
        phantom.active = true;
        phantom.x = spot.x; phantom.z = spot.y;
        phantom.y = world.groundAt(spot.x, spot.y, py + 1.0f);
        return true;
    }
    return false;
}

float Sim::phantomAlpha() const {
    const Phantom &p = phantom;
    if (p.fadeT > 0) return clampf(p.fadeT / PHANTOM_FADE_OUT, 0.0f, 1.0f);
    if (!p.active) return 0.0f;
    return clampf(p.life / PHANTOM_FADE_IN, 0.0f, 1.0f);
}

// A wall telephone rings now and then (PHONE_*). Ringing is a noise the
// hunter hears (loudestNoise); answering it gives the way to the nearest exit.
void Sim::updatePhone(float dt) {
    PhoneCall &c = phone;
    if (phoneEntry != levelEntries) {   // a new level or visit: start over
        phoneEntry = levelEntries;
        c = PhoneCall{};
        phoneRng = Rng(hash64((uint64_t)world.seed ^ ((uint64_t)level << 40) ^ ((uint64_t)world.visit << 48) ^ 0x7E1E40ULL));
        phoneWait = PHONE_FIRST + PHONE_FIRST_SPAN * phoneRng.f01();
    }
    phoneNear = false;
    if (inMenu || deathT > 0) return;
    if (c.ringing && c.storey != world.storey) c.ringing = false;   // left on another floor
    if (c.searching) {
        if (c.storey != world.storey) { c.searching = false; c.dead = true; c.hintT = PHONE_HINT_TIME; }
        else searchForExit();
    }
    c.voiceT = fmaxf(0.0f, c.voiceT - dt);
    c.falseT = fmaxf(0.0f, c.falseT - dt);
    if (!c.searching && c.voiceT <= 0) c.hintT = fmaxf(0.0f, c.hintT - dt);
    if (c.ringing) {
        c.ringT -= dt;
        c.bellT -= dt;
        float dx = c.x - px, dz = c.z - pz, d = sqrtf(dx * dx + dz * dz);
        phoneNear = d < PHONE_REACH;
        if (c.bellT <= 0 && c.ringT > 0) {
            c.bellT += c.false_ ? PHONE_FALSE_GAP : PHONE_BELL_GAP;
            if (d < PHONE_HEAR_M) {
                float near = 1.0f - d / PHONE_HEAR_M;
                bool seen = world.lineOfSight(px, pz, c.x + c.nx * 0.3f, c.z + c.nz * 0.3f);
                float inv = d > 0.01f ? 1.0f / d : 0.0f;
                play(Sfx::PhoneRing, c.false_ ? 1 : 0)
                    .atPan(clampf((dx * r2x + dz * r2z) * inv, -1.0f, 1.0f))
                    .atVolume(near * near * (seen ? 1.0f : 0.5f));
            }
        }
        if (c.ringT <= 0) c.ringing = false;
        return;
    }
    if (!levelHasPhones(level)) return;
    phoneWait -= dt;
    if (phoneWait > 0) return;
    phoneWait = ringAPhone() ? PHONE_RING_TIME + PHONE_GAP + PHONE_GAP_SPAN * phoneRng.f01() : PHONE_RETRY;
}

// The phone nearest the player between PHONE_PICK_MIN and PHONE_PICK_MAX m.
bool Sim::ringAPhone() {
    const int r = (int)(PHONE_PICK_MAX / CELL) + 1, ci = cellOf(px), ck = cellOf(pz);
    float nearest = PHONE_PICK_MAX;
    WallPhone pick{};
    bool any = false;
    for (int i = ci - r; i <= ci + r; i++) for (int k = ck - r; k <= ck + r; k++)
        for (int west = 0; west < 2; west++) {
            WallPhone ph;
            if (!wallPhone(world, i, k, west != 0, ph)) continue;
            float d = portableHypot(ph.pos.x - px, ph.pos.z - pz);
            if (d < PHONE_PICK_MIN || d >= nearest) continue;
            nearest = d; pick = ph; any = true;
        }
    if (!any) return false;
    PhoneCall &c = phone;
    c.ringing = true;
    c.x = pick.pos.x; c.y = pick.pos.y; c.z = pick.pos.z;
    c.nx = pick.normal.x; c.nz = pick.normal.z;
    c.storey = world.storey;
    c.ringT = PHONE_RING_TIME;
    c.bellT = 0;
    // Never the first ring of a visit, so the true ring is heard first.
    c.false_ = c.rings > 0 && ih(c.rings, (int)levelEntries, (uint32_t)world.seed ^ 0xFA15E0u) % PHONE_FALSE_ODDS == 0;
    c.rings++;
    return true;
}

// The voice talks; meanwhile the exit nearest the phone is searched for. A
// chalk arrow by the phone will point to it.
void Sim::answerPhone() {
    PhoneCall &c = phone;
    c.ringing = false;
    if (c.false_) {   // the hunter's ring: no way on, and he knows where the player is
        c.false_ = false;
        c.falseT = PHONE_FALSE_SHOW;
        c.found = c.searching = false;
        c.hintT = 0;
        play(Sfx::PhoneVoice).atPitch(PHONE_FALSE_PITCH);
        play(Sfx::Scare).atPitch(0.7f).atVolume(0.7f);
        fear = fmaxf(fear, PHONE_FALSE_FEAR);
        callHunter();
        return;
    }
    c.voiceT = PHONE_VOICE;
    c.searching = true;
    c.found = c.dead = false;
    c.ring = c.next = 0;
    c.ocx = fdiv(cellOf(c.x - c.nx * 0.5f), CCELLS);
    c.ocz = fdiv(cellOf(c.z - c.nz * 0.5f), CCELLS);
    c.exitD = 1e30f;
    play(Sfx::PhoneVoice);
}

// One chunk ring at a time, out from the phone's chunk, stopping after the
// first ring that holds an exit. Ring r has 8r chunks (1 at r = 0).
void Sim::searchForExit() {
    PhoneCall &c = phone;
    for (int n = 0; n < PHONE_SEARCH_CHUNKS && c.searching; n++) {
        const int r = c.ring, side = 2 * r + 1, count = r == 0 ? 1 : 8 * r;
        // The next chunk of the ring's border, walked row by row.
        int idx = 0, dx = 0, dz = 0;
        for (int a = 0; a < side && idx <= c.next; a++) for (int b = 0; b < side && idx <= c.next; b++) {
            if (r > 0 && a != 0 && a != side - 1 && b != 0 && b != side - 1) continue;
            if (idx == c.next) { dx = a - r; dz = b - r; }
            idx++;
        }
        const int cx = c.ocx + dx, cz = c.ocz + dz;
        for (int i = 0; i < CCELLS; i++) for (int k = 0; k < CCELLS; k++)
            for (int west = 0; west < 2; west++) {
                int gi = cx * CCELLS + i, gk = cz * CCELLS + k;
                if ((west ? world.wallWVal(gi, gk) : world.wallNVal(gi, gk)) != WALL_EXIT) continue;
                float ex = gi * CELL + (west ? 0.0f : CELL * 0.5f), ez = gk * CELL + (west ? CELL * 0.5f : 0.0f);
                float d = portableHypot(ex - c.x, ez - c.z);
                if (d < c.exitD) { c.exitD = d; c.exitX = ex; c.exitZ = ez; c.found = true; }
            }
        if (++c.next < count) continue;
        c.next = 0;
        if (c.found || ++c.ring > PHONE_SEARCH_RINGS) {
            c.searching = false;
            c.dead = !c.found;
            c.hintT = PHONE_HINT_TIME;
            if (c.found) {
                float mx = c.x + c.nx * 0.7f, mz = c.z + c.nz * 0.7f;
                chalk[level].insert(chalk[level].begin(),
                                    ChalkMark{ { mx, world.groundAt(mx, mz, 0.0f) + 0.016f, mz },
                                               portableAtan2(c.exitZ - mz, c.exitX - mx), false, world.storey });
            }
        }
    }
}

bool Sim::phoneWay(float &dist, int &eighth) const {
    const PhoneCall &c = phone;
    if (!c.found || c.hintT <= 0 || c.voiceT > 0 || c.storey != world.storey) return false;
    float dx = c.exitX - px, dz = c.exitZ - pz;
    dist = portableHypot(dx, dz);
    float a = portableAtan2(dx * r2x + dz * r2z, dx * f2x + dz * f2z);   // clockwise from ahead
    eighth = ((int)floorf(a / (TAU / 8.0f) + 0.5f) + 8) % 8;
    return true;
}

// Breaker panels. A cut is a blackout like any other (the tubes, the hum, the
// sanity drain, crates moving on Level 1 when it ends); it only lasts longer,
// and the player chose where and when.
void Sim::updateBreakers(float dt, double now) {
    breakerNoiseT = fmaxf(0.0f, breakerNoiseT - dt);
    if (powerCut && now >= blackoutEnd) {   // the breaker reset itself
        powerCut = false;
        breakerRestUntil = now + BREAKER_REST;
    }
    breakerNear = BreakerUse::None;
    float bx, bz;
    if (inMenu || deathT > 0 || !breakerInReach(bx, bz)) return;
    if (now < blackoutEnd) breakerNear = BreakerUse::Restore;
    else breakerNear = now < breakerRestUntil ? BreakerUse::Resting : BreakerUse::Cut;
}

bool Sim::breakerInReach(float &bx, float &bz) {
    if (!levelHasBreakers(level)) return false;
    const int pci = cellOf(px), pck = cellOf(pz);
    float nearest = BREAKER_REACH;
    bool found = false;
    for (int a = pci - 1; a <= pci + 2; a++) for (int b = pck - 1; b <= pck + 2; b++)
        for (int west = 0; west < 2; west++) {
            WallPhone w;
            if (!wallBreaker(world, a, b, west != 0, w)) continue;
            float dx = px - w.pos.x, dz = pz - w.pos.z;
            if (dx * w.normal.x + dz * w.normal.z <= 0.0f) continue;   // behind the wall
            float d = sqrtf(dx * dx + dz * dz);
            if (d >= nearest) continue;
            nearest = d; bx = w.pos.x; bz = w.pos.z; found = true;
        }
    return found;
}

void Sim::throwBreaker(float bx, float bz) {
    const double now = stepNow;
    if (now < blackoutEnd) {   // any blackout, the breaker's or the building's: the lights come back
        blackoutEnd = now;
        powerCut = false;
        breakerRestUntil = now + BREAKER_REST;
        play(Sfx::Breaker).atPitch(1.12f);
        deckNoteT = 2.4f; deckNote = "the power comes back on.";
    } else if (now < breakerRestUntil) {   // the handle springs back
        play(Sfx::Click).atPitch(0.6f);
        deckNoteT = 2.4f; deckNote = "the breaker will not hold yet.";
        return;
    } else {
        blackoutEnd = now + BREAKER_CUT;
        powerCut = true;
        nextBlackout = fmax(nextBlackout, blackoutEnd + BREAKER_AFTER);
        play(Sfx::Breaker);
        deckNoteT = 2.4f; deckNote = "the lights die. the breaker will reset itself.";
    }
    breakerNoiseT = BREAKER_NOISE_TIME;
    breakerNoiseX = bx; breakerNoiseZ = bz;
}
