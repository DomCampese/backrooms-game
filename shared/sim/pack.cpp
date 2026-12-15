// The left pack (sim.h, PACK_*; docs/run-structure.md, slice 4). Between
// runs a death keeps one thing: what the player carried, in a pack on the
// level they died on, for the next run to take back. A new run has a new
// seed, so the maze of the death is gone; the pack is put at the same
// distance along the path from the arrival cell instead, found by the way
// on's search (wayon.cpp). It is kept in Records, so it is saved with them.
#include "../core/fp_strict.h"
#include "sim.h"
#include <cmath>
#include <string>

// Open floor: nothing standing in it, not water, a flight, a hole or a
// feature's margin, the Manila Room or an auditorium.
bool Sim::packCell(int ci, int ck) {
    if (world.pillarAt(ci, ck) || world.propAt(ci, ck) != PROP_NONE || world.poolAt(ci, ck)) return false;
    if (world.vflagAt(ci, ck) & (VF_STAIR | VF_HOLE | VF_KEEP | VF_NOWALK)) return false;
    if (world.manilaAt(ci, ck)) return false;
    int u, v;
    if (world.audAt(ci, ck, u, v)) return false;
    return true;
}

void Sim::considerPackCell(int ci, int ck, int d) {
    PackSpot &p = packSpot;
    if (!p.wanted || d > p.target) return;
    if (d < p.target && d <= p.farD) return;
    if (!packCell(ci, ck)) return;
    if (d == p.target) {
        const uint32_t h = ih((uint32_t)ci, (uint32_t)ck, pickupSalt() ^ 0x9AC4u);
        if (!p.haveBest || h < p.bestH) { p.haveBest = true; p.bestH = h; p.bi = ci; p.bk = ck; }
    } else {
        p.farD = d; p.fi = ci; p.fk = ck;
    }
}

void Sim::placePack() {
    PackSpot &p = packSpot;
    if (!p.wanted) return;
    int ci, ck;
    if (p.haveBest) { ci = p.bi; ck = p.bk; }
    else if (p.farD >= 0) { ci = p.fi; ck = p.fk; }
    else return;   // walled in at arrival: it stays in the records for the next run
    const uint32_t h = ih((uint32_t)ci, (uint32_t)ck, pickupSalt() ^ 0x9AC5u);
    // Up to 0.4 m off the cell's centre, so it does not sit on a grid line.
    p.x = ci * CELL + 1.0f + ((float)(h & 0xFF) / 255.0f - 0.5f) * 0.8f;
    p.z = ck * CELL + 1.0f + ((float)((h >> 8) & 0xFF) / 255.0f - 0.5f) * 0.8f;
    p.yaw = (float)((h >> 16) & 0xFF) / 256.0f * TAU;
    p.y = world.groundAt(p.x, p.z, 0.0f);
    p.placed = true;
}

void Sim::updatePack() {
    PackSpot &p = packSpot;
    if (!p.placed || p.taken || world.storey != 0 || inMenu || deathT > 0) return;
    const float dx = px - p.x, dz = pz - p.z;
    if (dx * dx + dz * dz > PACK_REACH * PACK_REACH) return;
    if (fabsf(py - p.y) > 1.5f) return;
    if (!world.lineOfSight(px, pz, p.x, p.z)) return;
    p.taken = true;
    const LeftPack &k = best.pack;
    coins += k.coins; almond += k.almond; tapes += k.tapes; keys += k.keys;
    if (k.revolver && !hasRevolver) { hasRevolver = true; ammo = MAXAMMO; reloadT = 0; }
    const std::string line = "your pack: " + packContents(k);
    packLine = line;
    packFoundT = 4.0f;
    play(Sfx::GiftOpen).atPitch(0.8f);
    play(Sfx::Click).atPitch(1.2f);
    best.pack = LeftPack{};
    if (keepRecords) recordsChanged = true;
}

void Sim::leavePack() {
    LeftPack k;
    k.level = level;
    k.coins = coins; k.almond = almond; k.tapes = tapes; k.keys = keys;
    k.revolver = hasRevolver;
    const float ax = (wayOn.si + 0.5f) * CELL, az = (wayOn.sk + 0.5f) * CELL;
    const int cells = (int)(portableHypot(px - ax, pz - az) / CELL + 0.5f);
    k.cells = cells < PACK_MIN_CELLS ? PACK_MIN_CELLS : cells > PACK_MAX_CELLS ? PACK_MAX_CELLS : cells;
    // Replaced even by an empty one: the pack not taken is lost with this run.
    best.pack = k.any() ? k : LeftPack{};
    if (keepRecords) recordsChanged = true;
}

std::string Sim::packContents(const LeftPack &k) {
    std::string out;
    auto add = [&](int n, const char *one, const char *many) {
        if (n <= 0) return;
        if (!out.empty()) out += ", ";
        out += n == 1 ? std::string(one) : std::to_string(n) + " " + many;
    };
    add(k.coins, "a doubloon", "doubloons");
    add(k.almond, "almond water", "almond water");
    add(k.tapes, "a tape", "tapes");
    add(k.keys, "a key", "keys");
    if (k.revolver) out += out.empty() ? "the revolver" : ", the revolver";
    return out;
}

bool Sim::packWay(float &dist, int &eighth) const {
    const PackSpot &p = packSpot;
    if (!p.placed || p.taken || world.storey != 0) return false;
    const float dx = p.x - px, dz = p.z - pz;
    dist = portableHypot(dx, dz);
    const float a = portableAtan2(dx * r2x + dz * r2z, dx * f2x + dz * f2z);   // clockwise from ahead
    eighth = ((int)floorf(a / (TAU / 8.0f) + 0.5f) + 8) % 8;
    return true;
}
