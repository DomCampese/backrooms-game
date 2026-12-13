// Cash machines (ATMs), on every level. Where one is, is core's wallAtm, which
// the layout also builds from. Each sells one supply for doubloons (atmStock),
// so doubloons buy something on every level, not only where there is a
// vending machine, the Usher or a casino table. Buying is a noise.
//
// Until December 2026 they banked doubloons, and the balance outlived a death.
// A run is now one descent, and coins are for spending on the way down;
// what a death keeps is slice 4 of docs/run-structure.md.
#include "../core/fp_strict.h"
#include "sim.h"
#include <cmath>

// What the machine on edge (gi, gk, west) sells. A hash of the edge with
// pickupSalt (level, visit, storey), so a new visit restocks differently:
// almond water 3 in 10, batteries, a flare and a tape 2 in 10 each, a key 1.
Sim::AtmStock Sim::atmStock(int gi, int gk, bool west) {
    const uint32_t h = ih(gi, gk, pickupSalt() ^ (west ? 0xA7C1u : 0xA7C2u));
    const uint32_t r = (h >> 8) % 10;
    if (r < 3) return AtmStock::Almond;
    if (r < 5) return AtmStock::Battery;
    if (r < 7) return AtmStock::Flare;
    if (r < 9) return AtmStock::Tape;
    return AtmStock::Key;
}

bool Sim::atmInReach(float &ax, float &az, AtmStock &stock) {
    const int pci = cellOf(px), pck = cellOf(pz);
    float nearest = ATM_REACH;
    bool found = false;
    for (int a = pci - 1; a <= pci + 2; a++) for (int b = pck - 1; b <= pck + 2; b++)
        for (int west = 0; west < 2; west++) {
            WallPhone w;
            if (!wallAtm(world, a, b, west != 0, w)) continue;
            // Within a metre of its floor, so not from the storey above or below.
            if (fabsf(py - (w.pos.y - ATM_Y)) > 1.0f) continue;
            float dx = px - w.pos.x, dz = pz - w.pos.z;
            if (dx * w.normal.x + dz * w.normal.z <= 0.0f) continue;   // behind the wall
            float d = sqrtf(dx * dx + dz * dz);
            if (d >= nearest) continue;
            nearest = d; ax = w.pos.x; az = w.pos.z; found = true;
            stock = atmStock(a, b, west != 0);
        }
    return found;
}

void Sim::updateAtm(float dt) {
    atmNoiseT = fmaxf(0.0f, atmNoiseT - dt);
    float ax, az;
    atmNear = !inMenu && deathT <= 0 && atmInReach(ax, az, atmNearStock);
}

void Sim::useAtm(float ax, float az, AtmStock stock) {
    const int price = ATM_PRICE[(int)stock];
    // Refused before the price is checked: a full hand is the answer whatever
    // is carried.
    const char *full = stock == AtmStock::Flare && flares >= MAXFLARES ? "your flares are full."
                     : stock == AtmStock::Battery && battery >= 0.95f ? "the torch is charged."
                     : nullptr;
    if (full || coins < price) {
        play(Sfx::AtmBeep).atPitch(0.7f);
        deckNoteT = 2.4f;
        deckNote = full ? full : "not enough doubloons.";
        return;
    }
    coins -= price;
    switch (stock) {
    case AtmStock::Almond:  almond++;                                           deckNote = "a carton of almond water drops into the tray."; break;
    case AtmStock::Battery: battery = clampf(battery + ATM_BATTERY, 0.0f, 1.0f); deckNote = "batteries drop into the tray. the torch will keep."; break;
    case AtmStock::Flare:   flares++;                                           deckNote = "a road flare drops into the tray."; break;
    case AtmStock::Tape:    tapes++;                                            deckNote = "a cassette drops into the tray."; break;
    case AtmStock::Key:     keys++;                                             deckNote = "a key drops into the tray."; break;
    }
    deckNoteT = 2.6f;
    play(Sfx::AtmCash);
    // The dispenser is a noise the hunter hears.
    atmNoiseT = ATM_NOISE_TIME; atmNoiseX = ax; atmNoiseZ = az;
}
