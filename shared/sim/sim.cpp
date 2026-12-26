// The tick, and the shape of a run: levels, descents, death and escape.
#include "../core/fp_strict.h"
#include "sim.h"
#include <cmath>

void Sim::step(const InputFrame &given, float dt, double now) {
    stepNow = now;
    // In a duct (vents.cpp) the player neither walks, jumps nor uses anything
    // in the hands until the far grille.
    InputFrame in = given;
    if (vent.crawling) {
        in.forward = in.back = in.left = in.right = in.forwardPressed = false;
        in.jumpPressed = in.jumpHeld = in.sprint = false;
        in.fire = in.aim = in.reload = in.throwFlare = in.use = in.useHeld = in.drink = in.chalk = false;
    }
    updateFlashlight(in, dt);
    // The pre-placed marks are laid the tick after arrival: applyLevel runs
    // before a transition moves the player, so px/pz are still the old level's.
    if (chalkSeedPending) { seedStrangerChalk(); chalkSeedPending = false; }
    // Asleep (Level 94's beds) the player neither looks round nor moves.
    InputFrame still = in;
    if (sleepT > 0) {
        still.forward = still.back = still.left = still.right = false;
        still.jumpPressed = still.jumpHeld = still.sprint = false;
        still.look = {};
    }
    // A foot in a mantrap (traps.cpp): no walking or jumping until it is out.
    if (trapHeldT > 0) still.forward = still.back = still.left = still.right = still.jumpPressed = still.sprint = false;
    updateLook(still);
    updateDrains(dt);   // before movement, which takes its pull
    updateLurker(still, dt, now);   // before movement, which takes its hold
    updateMovement(still, dt, now);
    updateTraps(in, dt, now);   // after movement: where the feet landed
    updateBreath(still.jumpHeld, dt, now);
    updatePanting(dt);   // after the breath: a held breath silences it
    updateDevKeys(in.dev, now);
    updateWeapons(in, dt, now);
    updateBullets(dt);
    updateFlare(in, dt, now);
    updateTapeDeck(in, dt, now);
    updateInteraction(in);
    updateDrink(dt);
    updateSmoking(in, dt);
    updateArrival(dt, now);   // before the blackout and the hunter it may change
    updateAmbience(dt, now);
    updateManila(dt, now);
    updateLift(dt, now);
    updateVents(dt);
    updateCrates(now);
    updateTiles(dt, now);
    updateMoths(dt, now);   // before the hunter, which hears a swarm that is out
    updateCameras(dt, now);   // before the hunter, which a camera calls
    updateLandmarks(dt);      // before the hunter, which hears through loudestNoise
    AudioEvent &loops = audioEvent(AudioEvent::LOOPS);
    loops.loops = loopCue();
    loops.dt = dt;
    InputFrame observation = in;
    observation.observing = in.playing;
    observation.observationCos = portableCos(in.screenFov * 0.00872664626f);
    updateMannequin(observation, dt, now);
    updatePartyMusic(dt);
    updatePresents(dt);
    updateSky(dt);
    updateSleep(dt);
    updateParrot(dt);   // before the hunter, so a call is acted on this tick
    updateEntity(dt, now, in.forceSpawn);
    updateUsher(dt, now);
    updateCans(in, dt);
    updateSlots(dt);
    updateCards(in, dt);
    updateAtm(dt);
    updateNotes(dt);
    updateSwitches(dt);
    updateWayOn();
    updatePack();
    levelT += dt;
    updateExits(now);
    updateTimers(dt);
}

void Sim::updateTimers(float dt) {
    deathT = fmaxf(0, deathT - dt);
    updateHealth(dt);
    updateBleeding(dt);
    escapeT = fmaxf(0, escapeT - dt);
    shoveT += dt;
    killT = fmaxf(0, killT - dt);
    fellT = fmaxf(0, fellT - dt);
    winT = fmaxf(0, winT - dt);
    closeCallT = fmaxf(0, closeCallT - dt);
    doorNoiseT = fmaxf(0, doorNoiseT - dt);
    gaspNoiseT = fmaxf(0, gaspNoiseT - dt);
    tapeFoundT = fmaxf(0, tapeFoundT - dt);
    revolverFoundT = fmaxf(0, revolverFoundT - dt);
    cigsFoundT = fmaxf(0, cigsFoundT - dt);
    packFoundT = fmaxf(0, packFoundT - dt);
}

void Sim::updateHealth(float dt) {
    hurtT = fmaxf(0, hurtT - dt);
    sinceHurt += dt;
    if (sinceHurt > REGEN_DELAY) health = fminf(1, health + REGEN_RATE * dt);
}

// A wounded player leaves blood: a drop each BLEED_STEP m walked, or each
// BLEED_STILL s standing. Not in water. Old drops dry up after BLOOD_LIFE.
void Sim::updateBleeding(float dt) {
    bloodClock += dt;
    while (!blood.empty() && bloodClock - blood.front().t > BLOOD_LIFE) blood.erase(blood.begin());
    if (!bleeding() || inMenu || swimming || world.poolAt(cellOf(px), cellOf(pz))) return;
    const float speed = sqrtf(velx * velx + velz * velz);
    bleedAcc += speed > 0.3f ? speed * dt : dt * BLEED_STEP / BLEED_STILL;
    if (bleedAcc < BLEED_STEP) return;
    bleedAcc = 0;
    const uint32_t seed = (uint32_t)hash64((uint64_t)world.seed ^ ((uint64_t)blood.size() << 20) ^ (uint64_t)(bloodClock * 1000.0f));
    const float ox = ((seed & 255) / 255.0f - 0.5f) * 0.4f, oz = (((seed >> 8) & 255) / 255.0f - 0.5f) * 0.4f;
    const float x = px + ox, z = pz + oz;
    blood.push_back({ { x, world.groundAt(x, z, py) + 0.004f, z }, bloodClock, world.storey, seed });
    if ((int)blood.size() > BLOOD_MAX) blood.erase(blood.begin());
}

void Sim::menuDrift(float dt, double now) {
    yaw += dt * 0.085f;                         // slow pan
    pitch = portableSin((float)now * 0.22f) * 0.045f;  // slow tilt
    fwd = { portableCos(pitch) * portableCos(yaw), portableSin(pitch), portableCos(pitch) * portableSin(yaw) };
    f2x = portableCos(yaw); f2z = portableSin(yaw);
    r2x = -portableSin(yaw); r2z = portableCos(yaw);
    eyeY = EYE_H; bobAmt = 0; leanCur = 0; peekCur = peekX = peekZ = 0; peekSide = 0; landDip = 0; softTimer = 0; softSag = 0;
    flashOn = false; flashCur = 0;
    ent.st = EState::Hidden; entDist = 1e9f; entDarkCur = 0;
    usher.st = UState::Gone; usherDist = 1e9f;
    fear = 0.0f; blackoutCur = 1.0f;
    deathT = fmaxf(0, deathT - dt);
}

void Sim::menuBegin(const InputFrame &in, double now) {
    // Ignore input for DEATH_CARD_HOLD, so a key still held from the death
    // does not dismiss the card.
    if (deathT > DEATH_CARD - DEATH_CARD_HOLD) return;
    if (in.begin) startRun(now);
}

void Sim::setPaused(bool on, double now) {
    paused = on;
    if (paused) pausedAt = now;
    else {
        // Every schedule is an absolute time, so shift each by the pause length.
        // Otherwise a long pause makes a blackout, a whisper and a spawn all
        // fire on resume.
        double held = now - pausedAt;
        nextFlareRegen += held;
        nextBlackout += held;
        if (blackoutEnd > 0) blackoutEnd += held;   // -1: no blackout running
        breakerRestUntil += held;
        nextWhisper += held;
        nextDistant += held;
        runStart += held;
        ent.nextSpawn += held;
        mannequin.nextSpawn += held;
        nextHeartbeat += held;
        usher.nextSpawn += held; usher.nextRoam += held;
    }
    play(Sfx::Click).atPitch(paused ? 0.7f : 1.1f);
}

double Sim::blackoutIn(double now, double lead, double span) {
    double t = now + lead + grng.f01() * span;
    return noBlackout ? BLACKOUT_NEVER : t;
}

void Sim::startRun(double now) {
    inMenu = false;
    beginDescent(now);
    // applyLevel's schedule counted from when the menu opened; reset it so
    // the run starts with no blackout.
    blackoutCur = 1.0f; blackoutEnd = -1;
    nextBlackout = blackoutIn(now, 40, 60);
    nextWhisper = now + 45 + grng.f01() * 60;
    nextFlareRegen = now + FLARE_REGEN;
}

void Sim::beginDescent(double now) {
    world.seed = fixedSeed ? 1337u : clockSeed ^ (unsigned)(now * 977.0);
    grng = Rng(hash64(world.seed ^ 0xABCDEF));
    applyLevel(0, now);
    Vec2 sp = world.findOpenSpot(15, 15);
    px = sp.x; pz = sp.y; velx = velz = 0; py = 0; vy = 0; grounded = true;
    yaw = 0.8f; pitch = 0.0f;
    emptyCans = 0;
    coins = 0; almond = 0; tapes = 0; keys = 0; flares = MAXFLARES; ammo = MAXAMMO; reloadT = 0; battery = 1.0f;
    weapon = WEAPON_HANDS; hasRevolver = false; revolverFoundT = 0; packFoundT = 0;
    hasCigs = false; cigs = 0; cigsFoundT = 0; smoke = Smoke{}; luckyLeft = charmed = false;
    deck = TapeDeck{}; stopVoice();
    escapeCount = 0; killCount = 0; distWalked = 0;
    deepest = level;
    for (int &v : visits) v = 0;
    slide = 0; nextShift = now + 30;
    // deathCount and winCount stay: they count this session's runs, and
    // dieRun increments deathCount just before calling here.
    fear = 0; boostT = 0;
    stamina = 1; breath = 1; drownT = 0; headUnder = false; holdingBreath = breathSpent = false; gaspNoiseT = 0; exertion = 0; pantT = 0; sprintExhausted = false; aiming = false; aimBlend = 0;
    health = 1; hurtT = 0; sinceHurt = 0;
    sanity = 1.0f; sanityStage = 0; sanityWarnT = 0; sanityLine = "";
    migraine = 0; migraineWarned = false; notesRead = false; manilaSeen = false; noteT = 0;
    drinkT = 0; drinkLanded = false; nextHeartbeat = now + 20;
    stanched = false;
    ent.st = EState::Hidden; ent.nextSpawn = now + 30;
    for (auto &c : chalk) c.clear();
    for (bool &b : chalkSeeded) b = false;
    chalkSeedPending = true;
    runStart = now;
}

// Two arrows per level, laid once a descent, 18-40 m out.
void Sim::seedStrangerChalk() {
    chalkSeeded[level] = true;
    Rng r(hash64((uint64_t)world.seed ^ ((uint64_t)level * 0x9E3779B97F4A7C15ULL) ^ 0xC4A15ULL));
    for (int i = 0; i < 2; i++) {
        float a = r.f01() * TAU, d = 18 + r.f01() * 22;
        Vec2 spot = world.findOpenSpot(px + portableCos(a) * d, pz + portableSin(a) * d);
        chalk[level].push_back({{ spot.x, world.groundAt(spot.x, spot.y, 0.0f) + 0.016f, spot.y },
                                r.f01() * TAU, false, world.storey });
    }
}

// The platform applies the level's look (surfaces, shader uniforms, window
// title) when it sees levelEntries change.
void Sim::applyLevel(int lv, double now) {
    level = lv;
    levelEntries++;
    if (LEVEL_DEPTH[lv] > LEVEL_DEPTH[deepest]) deepest = lv;
    // Read before the increment: the first arrival is visit 0, so a fresh
    // descent at a given seed generates the same maze as before.
    world.visit = (unsigned)visits[lv];
    visits[lv]++;
    // A drink in progress still gives its sanity rather than being lost.
    if (drinkT > 0 && !drinkLanded) sanity = clampf(sanity + 0.34f + 0.04f * level, 0.0f, 1.0f);
    drinkT = 0; drinkLanded = false;
    // Carried items come along. A deck or flare left on the previous level
    // would otherwise appear in the new maze at its old coordinates.
    deck.carried = true; deck.flying = false; deck.playing = false; deck.t = 0;
    for (FlareProj &f : litFlares) f.active = f.flying = false;
    stopVoice();
    const LevelRules &c = LEVEL_RULES[lv];
    world.unloadAll();
    world.level = lv;
    world.wallH = c.wallH;
    world.storeyH = c.storeyH;
    world.storey = world.qs = 0;       // every level begins on its storey 0
    storeyNoted = false;
    ambience.humLevel = lv == 0 ? 1.0f : lv == LEVEL_FUN ? 0.5f : lv == 2 ? 0.035f : lv == MOTION ? 0.0f : 0.15f;
    ambience.droneLevel = lv == 1 ? 1.0f : 0.0f;
    nextBlackout = !hasBlackouts() ? BLACKOUT_NEVER : blackoutIn(now, 30, 60);   // none in the Poolrooms or Level 94
    sky = Sky{};
    sky.t = ARRIVE_AT;
    stopPose = StopPose{};
    sleepT = wakeT = 0; knockT = 0; knockedT = 1e3f; bedNear = false;
    blackoutEnd = -1;
    onGlass = false; glassNoiseT = 0;
    powerCut = false; breakerRestUntil = 0; breakerNoiseT = 0; breakerNear = BreakerUse::None;
    atmNoiseT = 0; atmNear = false;
    mannequin = {};
    mannequin.nextSpawn = now + 150;
    shadowsStale = true;
    nearExit.found = false; nextExitScan = 0;   // the last level's exit is not in this maze
    usherRng = Rng(hash64((uint64_t)world.seed ^ ((uint64_t)world.visit << 32) ^ 0x05E4ULL));
    usher = Usher{};
    usher.nextSpawn = now + 20.0 + usherRng.f01() * 20.0;
    musicRng = Rng(hash64((uint64_t)world.seed ^ ((uint64_t)world.visit << 32) ^ 0x9A27ULL));
    music = PartyMusic{};
    music.next = MUSIC_FIRST + musicRng.f01() * MUSIC_PLAY_SPAN;
    slotRng = Rng(hash64((uint64_t)world.seed ^ ((uint64_t)world.visit << 32) ^ 0x5107ULL));
    slotSpin = SlotSpin{};
    smokeRng = Rng(hash64((uint64_t)world.seed ^ ((uint64_t)world.visit << 32) ^ 0xC16AULL));
    putOutCigarette();   // the cigarettes are the casino's alone
    if (!weaponAvailable(weapon)) weapon = WEAPON_HANDS;
    distantRng = Rng(hash64((uint64_t)world.seed ^ ((uint64_t)lv << 40) ^ ((uint64_t)world.visit << 48) ^ 0xD157A47ULL));
    nextDistant = now + DISTANT_LEAD + distantRng.f01() * DISTANT_SPAN;
    taken.clear(); coinsWorld.clear(); coinsFlying.clear(); coinNoiseT = 0; trucksServed.clear();
    cans.clear(); canNoiseT = canAlarmT = 0;   // the cans set down stay on their level; the carried ones come along
    blood.clear(); bleedAcc = 0; ent.trailT = -1;
    // Chalk is kept per level for the whole descent; beginDescent clears it.
    chalkSeedPending = !chalkSeeded[lv];
    // Left set, a Manila Room on the previous level would keep restoring sanity here.
    manilaNear = inManila = false; noteT = 0; manilaCardT = 0;
    cratesOpened.clear(); crateWasDark = false;
    swimming = false; swimPhase = swimClimb = 0; floatRoll = 0;
    squeezing = false; squeezeBlend = 0;
    bullets.clear(); bulletImpacts.clear();
    poppedBalloons.clear(); poppedTableBunches.clear(); confetti.clear();
}

void Sim::winRun(double now) {
    winTime = (float)(now - runStart);
    winM = (int)distWalked; winKills = killCount;
    winCount++; winT = 8.0f;
    play(Sfx::Win);
    bankRecords();
    beginDescent(now);
}

void Sim::dieRun(double now, const char *by, const char *title) {
    deathBy = by;
    deathTitle = title;
    deathLevel = level;
    deathTime = (float)(now - runStart);
    deathM = (int)distWalked;
    deathKills = killCount;
    deathCount++;
    deathT = DEATH_CARD;
    if ((int)deathTime > best.longestRun) best.longestRun = (int)deathTime;
    bankRecords();
    play(Sfx::Scare);
    stopVoice();
    leavePack();
    beginDescent(now);          // the next run's maze is ready behind the card
    inMenu = true;
}

bool Sim::hurtPlayer(double now, float dmg, const char *by, float fromX, float fromZ) {
    const bool missed = charmed && dmg > 0;   // the lucky cigarette: this one misses
    if (missed) {
        charmed = false;
        deckNoteT = 2.6f; deckNote = "it should have hit you. lucky.";
    } else {
        health -= dmg;
        if (dmg > 0) stanched = false;   // a fresh wound bleeds again
        if (health <= 0.001f) { health = 0; dieRun(now, by); return true; }
    }
    hurtT = HURT_GRACE; sinceHurt = missed ? sinceHurt : 0;
    // Pushed away, so the attacker is not overlapping the player when the grace ends.
    float dx = px - fromX, dz = pz - fromZ, d = portableHypot(dx, dz);
    if (d > 0.01f) { velx = dx / d * 6.0f; velz = dz / d * 6.0f; }
    if (missed) play(Sfx::Scare).atPitch(1.3f).atVolume(0.6f);
    else play(Sfx::Hurt);
    fear = fmaxf(fear, 0.9f);
    return false;
}

void Sim::bankRecords() {
    if (!keepRecords) return;
    bool up = false;
    if (escapeCount > best.escapes) { best.escapes = escapeCount; up = true; }
    if (killCount > best.kills) { best.kills = killCount; up = true; }
    if ((int)distWalked > best.metres) { best.metres = (int)distWalked; up = true; }
    if (winCount > best.wins) { best.wins = winCount; up = true; }
    if (tapes > best.tapes) { best.tapes = tapes; up = true; }
    if (LEVEL_DEPTH[deepest] > LEVEL_DEPTH[best.deepest]) { best.deepest = deepest; up = true; }
    if (up) recordsChanged = true;
}

LoopCue Sim::loopCue() {
    LoopCue cue{ level == 2 && !inMenu && eyeY < WATER_Y && world.poolAt(cellOf(px), cellOf(pz)),
             level == LEVEL_FUN && !inMenu,
             level == LEVEL_FUN && !inMenu && !music.playing };
    if (!inMenu && deathT <= 0) exitCue(cue.exit, cue.exitPan);
    return cue;
}

AudioEvent &Sim::audioEvent(AudioEvent::Kind kind) {
    audio.emplace_back();
    audio.back().kind = kind;
    return audio.back();
}

AudioEvent &Sim::play(Sfx sfx, int variant) {
    AudioEvent &e = audioEvent(AudioEvent::PLAY);
    e.sfx = sfx;
    e.variant = (uint8_t)variant;
    return e;
}

void Sim::stopVoice() { audioEvent(AudioEvent::VOICE_STOP); }

void Sim::updateDevKeys(const DevKeys &dev, double now) {
    if (dev.blackout && level == MOTION) {   // Level 94 has no blackouts: on to the next dusk or dawn
        sky.t = sky.night ? DAY_TIME + DUSK_TIME + NIGHT_TIME : DAY_TIME;
    } else if (dev.blackout) {
        blackoutEnd = now + 3.0 + grng.f01() * 3.0;
        nextBlackout = !hasBlackouts() ? BLACKOUT_NEVER : blackoutIn(blackoutEnd, 45, 75);
    }
    if (dev.spawnAhead && level == THEATER) {
        Vec2 spot = world.findOpenSpot(px + f2x * 9, pz + f2z * 9);
        spawnUsher(now);
        usher.x = spot.x; usher.z = spot.y;
        usher.dispY = world.groundAt(usher.x, usher.z, 1.0f);
        usher.wpx = usher.x; usher.wpz = usher.z;
        usher.roamX = usher.x; usher.roamZ = usher.z; usher.nextRoam = now + 6.0;
        usher.beamYaw = portableAtan2(pz - usher.z, px - usher.x) + 0.6f;   // just off the player
    } else if (dev.spawnAhead && level == 2) {   // the Poolrooms have no hunter: wake the lurker
        if (lurk.st == LState::Gone) { lurk.rest = 0; lurkWet = LURK_WAKE; }
    } else if (dev.spawnAhead) {
        Vec2 spot = world.findOpenSpot(px + f2x * 12, pz + f2z * 12);
        ent.x = spot.x; ent.z = spot.y;
        ent.st = EState::Stalk; ent.gaze = 0; ent.life = 0; ent.hp = 3; ent.stagger = 0;
        ent.guarding = false;
    }
    if (dev.chase) {
        if (ent.st == EState::Hidden) {
            Vec2 spot = world.findOpenSpot(px + f2x * 14, pz + f2z * 14);
            ent.x = spot.x; ent.z = spot.y;
            ent.hp = 3;
        }
        ent.st = EState::Chase; ent.gaze = 0; ent.life = 0; ent.repathT = 0;
        hunterNotice(px, pz);
    }
    if (dev.banish) {
        ent.st = EState::Hidden; ent.nextSpawn = now + 20 + grng.f01() * 20;
    }
    if (dev.refill) { flares = MAXFLARES; ammo = MAXAMMO; reloadT = 0; hasRevolver = true; }
    if (world.storeyH > 0.0f && (dev.storeyUp || dev.storeyDown)) {
        changeStorey(dev.storeyUp ? 1 : -1, now);
        Vec2 spot = world.findOpenSpot(px, pz);
        px = spot.x; pz = spot.y; py = 0; vy = 0; grounded = true; fallFrom = 0;
    }
    int target = dev.nextLevel ? (level + 1) % NLEVELS
               : dev.gotoLevel >= 0 && dev.gotoLevel < NLEVELS ? dev.gotoLevel : -1;
    if (target >= 0) {
        applyLevel(target, now);
        Vec2 spot = world.findOpenSpot(px, pz);
        px = spot.x; pz = spot.y; velx = velz = 0; py = 0; vy = 0; grounded = true;
        ent.st = EState::Hidden; ent.nextSpawn = now + 30;
    }
}
