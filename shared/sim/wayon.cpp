// The way on (sim.h, WAYON_*): every level has an exit at a set walking
// distance from where the player arrived. Without it the generator's exits
// were the only ones: one in a 258 m square on most levels, so leaving a level
// was a search of unknown size. The edge is chosen here from the walls and the
// seed and made an exit by core's World::placeExit overlay, which every
// system reads through wallNVal/wallWVal. docs/run-structure.md has the plan.
#include "../core/fp_strict.h"
#include "sim.h"
#include <cmath>

// The generator's tests for its own exits, plus the edge being bare: a solid
// edge with solid edges either side along the wall line, not a feature's, and
// on both sides plain floor at one height with nothing standing on it.
bool Sim::wayOnEdge(int ci, int ck, bool west) {
    auto wall = [&](int i, int k) { return west ? world.wallWVal(i, k) : world.wallNVal(i, k); };
    if (wall(ci, ck) != WALL_SOLID) return false;
    if (west ? (wall(ci, ck - 1) != WALL_SOLID || wall(ci, ck + 1) != WALL_SOLID)
             : (wall(ci - 1, ck) != WALL_SOLID || wall(ci + 1, ck) != WALL_SOLID))
        return false;
    if (world.edgeProtected(ci, ck, west)) return false;
    if (!wallEdgeBare(world, ci, ck, west)) return false;
    const int oi = west ? ci - 1 : ci, ok = west ? ck : ck - 1;   // the cell on the other side
    const int cells[2][2] = { { ci, ck }, { oi, ok } };
    for (const auto &c : cells) {
        const int i = c[0], k = c[1];
        if (world.pillarAt(i, k) || world.propAt(i, k) != PROP_NONE || world.poolAt(i, k)) return false;
        if (world.vflagAt(i, k) & (VF_STAIR | VF_HOLE | VF_KEEP | VF_NOWALK)) return false;
        if (world.manilaAt(i, k)) return false;
        int u, v;
        if (world.audAt(i, k, u, v)) return false;
    }
    return fabsf(world.floorY(ci, ck) - world.floorY(oi, ok)) < 0.05f;
}

int Sim::wayOnRank(int ci, int ck) const {
    if (wayOn.arriveDistrict == 0) return 0;
    const int cx = fdiv(ci, CCELLS), cz = fdiv(ck, CCELLS);
    if (world.districtId(cx, cz) == wayOn.arriveDistrict) return 0;
    return world.district(cx, cz) != wayOn.arriveKind ? 2 : 1;
}

// Said once the arrival card is gone, when the way on is in another district,
// so the district landmark (landmarks.cpp) is something to walk toward.
static const char *WAYON_NOTE[(int)District::Count] = {
    "the way on is in the offices. listen for the teleprinter.",
    "the way on is in the warren. listen for the clock.",
    "the way on is along the long corridors. listen for the fan.",
    "the way on is in the hall. listen for the generator.",
};

void Sim::updateWayOn() {
    WayOn &w = wayOn;
    if (w.entry != levelEntries) {   // a new level or visit: search again from here
        w = WayOn{};
        w.entry = levelEntries;
        levelT = 0; pressureWarned = 0;
        packSpot = PackSpot{};
        if (inMenu) return;
        // The pack goes on the run's first arrival on its level (visit 0).
        if (best.pack.level == level && world.visit == 0 && best.pack.any()) {
            packSpot.wanted = true;
            packSpot.target = best.pack.cells;
        }
        w.searching = true;
        w.si = cellOf(px); w.sk = cellOf(pz);
        {
            StoreyScope scope(world, 0);
            const int cx = fdiv(w.si, CCELLS), cz = fdiv(w.sk, CCELLS);
            w.arriveDistrict = world.districtId(cx, cz);
            w.arriveKind = world.district(cx, cz);
        }
        const int n = 2 * WAYON_MAX + 1;
        w.dist.assign((size_t)n * n, -1);
        w.dist[(size_t)WAYON_MAX * n + WAYON_MAX] = 0;
        w.queue.push_back(WAYON_MAX * n + WAYON_MAX);
    }
    if (w.placed && w.across && !w.told && escapeT <= 0 && deathT <= 0 && levelT > WAYON_NOTE_AFTER) {
        w.told = true;
        deckNote = WAYON_NOTE[(int)w.kind];
        deckNoteT = 5.0f;
    }
    if (!w.searching) return;
    // Searched on storey 0, where every level is arrived at, whatever storey
    // the player has climbed to since.
    StoreyScope scope(world, 0);
    const int n = 2 * WAYON_MAX + 1;
    const uint32_t salt = pickupSalt() ^ 0x3A70u;
    for (int budget = WAYON_CELLS_TICK; budget > 0 && w.head < w.queue.size(); budget--) {
        const int idx = w.queue[w.head++];
        const int lx = idx % n, lz = idx / n, d = w.dist[(size_t)idx];
        const int ci = w.si + lx - WAYON_MAX, ck = w.sk + lz - WAYON_MAX;
        considerPackCell(ci, ck, d);
        if (d >= 8) {   // a candidate: its four edges, as (cell, west) pairs
            const int edges[4][3] = { { ci, ck, 0 }, { ci, ck + 1, 0 }, { ci, ck, 1 }, { ci + 1, ck, 1 } };
            for (const auto &e : edges) {
                const bool west = e[2] != 0;
                const bool band = d >= WAYON_MIN;
                if (!band && d <= w.farD) continue;
                if (!wayOnEdge(e[0], e[1], west)) continue;
                if (band) {
                    // Ranked by district first, so the way on is across a
                    // district boundary whenever the band reaches one; the
                    // cell ranked is the one walked to, (ci, ck).
                    const int rank = wayOnRank(ci, ck);
                    const uint32_t h = ih((uint32_t)e[0], (uint32_t)e[1], salt ^ (west ? 1u : 0u));
                    if (!w.haveBand || rank > w.bestRank || (rank == w.bestRank && h < w.bestH)) {
                        w.haveBand = true; w.bestRank = rank; w.bestH = h;
                        w.bi = e[0]; w.bk = e[1]; w.bwest = west; w.bci = ci; w.bck = ck;
                    }
                } else {
                    w.farD = d; w.fi = e[0]; w.fk = e[1]; w.fwest = west;
                }
            }
        }
        if (d >= WAYON_MAX) continue;
        const int step[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
        for (const auto &s : step) {
            const int nx = lx + s[0], nz = lz + s[1];
            if (nx < 0 || nx >= n || nz < 0 || nz >= n) continue;
            const size_t ni = (size_t)nz * n + nx;
            if (w.dist[ni] >= 0) continue;
            if (!world.canStep(ci, ck, ci + s[0], ck + s[1])) continue;
            w.dist[ni] = (int16_t)(d + 1);
            w.queue.push_back((int)ni);
        }
    }
    if (w.head < w.queue.size()) return;   // more next tick
    w.searching = false;
    placePack();
    w.dist.clear(); w.dist.shrink_to_fit();
    w.queue.clear(); w.queue.shrink_to_fit();
    int ei, ek; bool west;
    if (w.haveBand) { ei = w.bi; ek = w.bk; west = w.bwest; }
    else if (w.farD >= 0) { ei = w.fi; ek = w.fk; west = w.fwest; }
    else return;   // walled in: the generator's exits are all there is
    const int wi = w.haveBand ? w.bci : ei, wk = w.haveBand ? w.bck : ek;
    w.across = wayOnRank(wi, wk) > 0;
    w.kind = world.district(fdiv(wi, CCELLS), fdiv(wk, CCELLS));
    world.placeExit(ei, ek, west);
    shadowsStale = true;
    w.placed = true;
    w.x = ei * CELL + (west ? 0.0f : CELL * 0.5f);
    w.z = ek * CELL + (west ? CELL * 0.5f : 0.0f);
}
