// The state a level is in when the player arrives: the power out, the hunter
// already following, dusk close on Level 94, or the lurker awake in the
// Poolrooms. Rolled once per level entry, so the same level differs between
// runs (AGENTS.md, "Arrival states").
#include "../core/fp_strict.h"
#include "sim.h"
#include <cmath>

// h is a hash of the run's seed, the level and the visit. Four in ten
// arrivals are Plain; the rest split between the states the level supports.
Sim::Arrival Sim::rollArrival(int lv, uint32_t h) {
    const uint32_t r = (h >> 8) % 10;
    if (LEVEL_DEPTH[lv] == 0 || r < 4) return Arrival::Plain;   // a run's first level is always plain
    if (lv == 2) return Arrival::Stirring;
    if (lv == MOTION) return Arrival::Dusk;
    return r < 7 ? Arrival::PowerOut : Arrival::Followed;
}

void Sim::updateArrival(float dt, double now) {
    arrivalT += dt;
    if (arrivalEntry == levelEntries) return;
    arrivalEntry = levelEntries;
    arrivalT = 0;
    arrival = Arrival::Plain;
    if (inMenu) return;
    arrival = rollArrival(level, ih(level, (int)world.visit, (uint32_t)world.seed ^ 0x51A7E00Du));
    switch (arrival) {
    case Arrival::PowerOut:
        // Captures run without blackouts; say nothing rather than claim one.
        if (noBlackout) { arrival = Arrival::Plain; break; }
        blackoutEnd = now + ARRIVE_DARK;
        powerCut = false;
        nextBlackout = fmax(nextBlackout, blackoutEnd + 45.0);
        break;
    case Arrival::Followed:
        if (ent.st == EState::Hidden) ent.nextSpawn = fmin(ent.nextSpawn, now + ARRIVE_FOLLOW);
        break;
    case Arrival::Dusk:
        sky.t = DAY_TIME - ARRIVE_DUSK;
        break;
    default:
        break;
    }
}
