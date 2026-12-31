// The hunter's search once he has lost the player. He works from what he saw
// or heard: the last place, the way they were going, and how long ago. The
// rules are with the SEARCH_* constants in sim.h.
#include "../core/fp_strict.h"
#include "sim.h"
#include <cmath>
#include <vector>

namespace {
constexpr int WIN = HunterSearch::WIN;
constexpr int DI[4] = { 1, -1, 0, 0 }, DK[4] = { 0, 0, 1, -1 };

// Cells of walking from (ci, ck) to every cell of the window, -1 for those
// out of reach. Shut doors count as open: both of them can open one.
void walkFrom(World &w, int i0, int k0, int ci, int ck, int16_t *dist) {
    for (int c = 0; c < WIN * WIN; c++) dist[c] = -1;
    if (ci < i0 || ck < k0 || ci >= i0 + WIN || ck >= k0 + WIN) return;
    std::vector<int> queue;
    queue.reserve(WIN * WIN);
    queue.push_back((ck - k0) * WIN + (ci - i0));
    dist[queue[0]] = 0;
    for (size_t q = 0; q < queue.size(); q++) {
        const int cur = queue[q], li = cur % WIN, lk = cur / WIN;
        for (int s = 0; s < 4; s++) {
            const int ni = li + DI[s], nk = lk + DK[s];
            if (ni < 0 || nk < 0 || ni >= WIN || nk >= WIN || dist[nk * WIN + ni] >= 0) continue;
            if (!w.canStep(i0 + li, k0 + lk, i0 + ni, k0 + nk, true)) continue;
            dist[nk * WIN + ni] = (int16_t)(dist[cur] + 1);
            queue.push_back(nk * WIN + ni);
        }
    }
}
}  // namespace

bool Sim::inFront(float x, float z) const {
    const float dx = x - ent.x, dz = z - ent.z;
    return dx * ent.faceX + dz * ent.faceZ > SEARCH_VIEW_COS * portableHypot(dx, dz);
}

// Once a tick while he has no contact: opens the search, then ticks off the
// cells he can see. Cover hides whoever is beside it, so a cell next to some
// is ticked off only from close by.
void Sim::updateSearch(float dt) {
    HunterSearch &s = search;
    if (ent.lostT < SEARCH_OPEN) return;
    if (!s.open) {
        s.open = true;
        s.lookT = 0;
        s.i0 = cellOf(ent.searchX) - HunterSearch::R;
        s.k0 = cellOf(ent.searchZ) - HunterSearch::R;
        walkFrom(world, s.i0, s.k0, cellOf(ent.searchX), cellOf(ent.searchZ), s.dist);
        for (int c = 0; c < WIN * WIN; c++) {
            const int i = s.i0 + c % WIN, k = s.k0 + c / WIN;
            s.looked[c] = s.dist[c] < 0 || world.indoors(i, k);
            const float dx = i * CELL + 1.0f - ent.searchX, dz = k * CELL + 1.0f - ent.searchZ;
            s.cover[c] = false;
            if (!s.looked[c] && dx * dx + dz * dz < SEARCH_COVER_R * SEARCH_COVER_R)
                for (int n = 0; n < 4; n++) s.cover[c] |= hideSpotAt(i + DI[n], k + DK[n]);
        }
    }
    s.lookT -= dt;
    if (s.lookT > 0) return;
    s.lookT = SEARCH_LOOK_GAP;
    const int ci = cellOf(ent.x), ck = cellOf(ent.z), r = (int)(SEARCH_LOOK_M / CELL) + 1;
    for (int k = ck - r; k <= ck + r; k++) for (int i = ci - r; i <= ci + r; i++) {
        const int c = s.index(i, k);
        if (c < 0 || s.looked[c]) continue;
        const float x = i * CELL + 1.0f, z = k * CELL + 1.0f;
        const float d = portableHypot(x - ent.x, z - ent.z);
        if (d > SEARCH_BEHIND_M && !inFront(x, z)) continue;
        if (d < (s.cover[c] ? SEARCH_COVER_M : SEARCH_LOOK_M) && cellSight(world, ent.x, ent.z, x, z)) s.looked[c] = true;
    }
}

// How fast he goes without contact. He hurries to where he lost them if it is
// a way off and slows as he nears it. From there he runs the way they were
// going, then walks and looks.
float Sim::searchPace() const {
    if (search.rushT > 0) return SEARCH_RUSH;
    const bool farOff = portableHypot(ent.lastX - ent.x, ent.lastZ - ent.z) > SEARCH_NEAR;
    return !search.arrived && farOff ? SEARCH_GO : SEARCH_SPEED;
}

// Where he looks next: a cell the player can have walked to by now that he
// has not looked at. Near him is better, along the way they were going is
// better still, and cover near where he lost them is worth a detour. False
// when there is nowhere left.
bool Sim::nextSearchSpot(Vec2 &spot) {
    HunterSearch &s = search;
    if (!s.open) return false;
    int16_t walk[WIN * WIN];
    walkFrom(world, s.i0, s.k0, cellOf(ent.x), cellOf(ent.z), walk);
    const float hx = ent.searchX - ent.fromX, hz = ent.searchZ - ent.fromZ;
    const float hl = portableHypot(hx, hz);
    const bool heading = hl > SEARCH_HEADING_MIN;
    const int reach = (int)(SEARCH_THEIR_SPEED * ent.lostT / CELL) + 1;
    // A Smiler does not go into the light, so a lit pick is dropped and the
    // next best taken; lightAt is too slow to ask about every cell.
    for (int tries = 0; tries < 6; tries++) {
        int pick = -1;
        float bestScore = 0;
        for (int c = 0; c < WIN * WIN; c++) {
            if (s.looked[c] || walk[c] < 0 || s.dist[c] > reach) continue;
            const float dx = (s.i0 + c % WIN) * CELL + 1.0f - ent.searchX, dz = (s.k0 + c / WIN) * CELL + 1.0f - ent.searchZ;
            float score = -walk[c] * CELL;
            if (heading) score += SEARCH_AHEAD * (dx * hx + dz * hz) / hl;
            if (s.cover[c]) score += SEARCH_COVER_WORTH;
            if (pick < 0 || score > bestScore) { pick = c; bestScore = score; }
        }
        if (pick < 0) return false;
        spot = { (s.i0 + pick % WIN) * CELL + 1.0f, (s.k0 + pick / WIN) * CELL + 1.0f };
        if (smilerBarred(spot.x, spot.y)) { s.looked[pick] = true; continue; }
        s.target = pick;
        ent.atCover = s.cover[pick];
        return true;
    }
    return false;
}
