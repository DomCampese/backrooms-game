// The stalker's ambush: instead of only following a player who keeps moving,
// he goes round out of their sight to a cell beside their route ahead and
// waits there. The rules are with the AMBUSH_* constants in sim.h.
#include "../core/fp_strict.h"
#include "sim.h"
#include <cmath>
#include <vector>

namespace {
// Both searches work in a window (2 * AMBUSH_CELLS + 1) cells square.
constexpr int WIN = 2 * Sim::AMBUSH_CELLS + 1;
constexpr int DI[4] = { 1, -1, 0, 0 }, DK[4] = { 0, 0, 1, -1 };

}  // namespace

// Whether a sight line from (ax, az) to (bx, bz) crosses no wall that stops
// light, walking the cells it passes through. World::lineOfSight samples
// every 0.22 m and gathers nine cells of boxes at each sample; over the
// ambush's thousand cells that took 8 ms a plan. This ignores pillars, so it
// can call a cell seen that is not; the goal is checked with lineOfSight.
bool cellSight(World &w, float ax, float az, float bx, float bz) {
    int i = cellOf(ax), k = cellOf(az);
    const int ti = cellOf(bx), tk = cellOf(bz);
    const float dx = bx - ax, dz = bz - az;
    const int si = dx > 0 ? 1 : -1, sk = dz > 0 ? 1 : -1;
    const float inf = 1e30f;
    const float tdx = dx != 0 ? CELL / fabsf(dx) : inf, tdz = dz != 0 ? CELL / fabsf(dz) : inf;
    float tx = dx != 0 ? ((si > 0 ? (i + 1) * CELL : i * CELL) - ax) / dx : inf;
    float tz = dz != 0 ? ((sk > 0 ? (k + 1) * CELL : k * CELL) - az) / dz : inf;
    for (int n = 0; n < 4 * Sim::AMBUSH_CELLS && (i != ti || k != tk); n++) {
        if (tx < tz) {
            if (blocksLight(w.wallWVal(si > 0 ? i + 1 : i, k))) return false;
            i += si; tx += tdx;
        } else {
            if (blocksLight(w.wallNVal(i, sk > 0 ? k + 1 : k))) return false;
            k += sk; tz += tdz;
        }
    }
    return true;
}

bool Sim::planAmbush() {
    const float speed = portableHypot(trackVx, trackVz);
    if (speed < AMBUSH_MOVING) return false;
    const float hx = trackVx / speed, hz = trackVz / speed;

    // The route ahead: a breadth-first search from the player's cell, and
    // the path to the reached cell nearest the point AMBUSH_LOOK m along
    // their heading. along[] is metres along it.
    const int pi0 = cellOf(px) - AMBUSH_CELLS, pk0 = cellOf(pz) - AMBUSH_CELLS;
    const int pStart = AMBUSH_CELLS * WIN + AMBUSH_CELLS;
    std::vector<int> from(WIN * WIN, -2);   // -2 unreached, -1 the start
    std::vector<int> queue;
    queue.reserve(WIN * WIN);
    from[pStart] = -1;
    queue.push_back(pStart);
    const float aimX = px + hx * AMBUSH_LOOK, aimZ = pz + hz * AMBUSH_LOOK;
    int aim = pStart;
    float aimD = 1e30f;
    for (size_t q = 0; q < queue.size(); q++) {
        const int cur = queue[q];
        const int ci = pi0 + cur % WIN, ck = pk0 + cur / WIN;
        const float d = portableHypot(ci * CELL + 1.0f - aimX, ck * CELL + 1.0f - aimZ);
        if (d < aimD) { aimD = d; aim = cur; }
        for (int s = 0; s < 4; s++) {
            const int li = ci + DI[s] - pi0, lk = ck + DK[s] - pk0;
            if (li < 0 || lk < 0 || li >= WIN || lk >= WIN || from[lk * WIN + li] != -2) continue;
            if (!world.canStep(ci, ck, ci + DI[s], ck + DK[s])) continue;
            from[lk * WIN + li] = cur;
            queue.push_back(lk * WIN + li);
        }
    }
    if (aim == pStart) return false;
    std::vector<int> route;   // from the player outward
    for (int c = aim; c != pStart; c = from[c]) route.push_back(c);
    const int nRoute = (int)route.size();
    std::vector<int> ri(nRoute), rk(nRoute);
    std::vector<float> along(nRoute);
    for (int r = 0; r < nRoute; r++) {
        const int c = route[nRoute - 1 - r];
        ri[r] = pi0 + c % WIN; rk[r] = pk0 + c / WIN; along[r] = (r + 1) * CELL;
    }
    auto routeAt = [&](int i, int k) {
        for (int r = 0; r < nRoute; r++)
            if (ri[r] == i && rk[r] == k) return r;
        return -1;
    };

    // His way there: breadth-first from his cell through cells the player
    // cannot see.
    const int oi0 = cellOf(ent.x) - AMBUSH_CELLS, ok0 = cellOf(ent.z) - AMBUSH_CELLS;
    const int start = AMBUSH_CELLS * WIN + AMBUSH_CELLS;
    std::vector<int> parent(WIN * WIN, -2);   // -2 unseen, -3 seen by the player, -1 the start
    std::vector<int> depth(WIN * WIN, 0);
    queue.clear();
    parent[start] = -1;
    queue.push_back(start);
    auto hiddenCell = [&](int i, int k) {
        const float cx = i * CELL + 1.0f, cz = k * CELL + 1.0f;
        const float d = portableHypot(cx - px, cz - pz);
        if (d <= AMBUSH_CLEAR) return false;
        if (world.indoors(i, k)) return false;
        return d > AMBUSH_CELLS * CELL || !cellSight(world, px, pz, cx, cz);
    };
    // In time: he arrives AMBUSH_MARGIN s before the player would.
    auto inTime = [&](int d, float routeM) {
        return d * CELL / AMBUSH_SPEED + AMBUSH_MARGIN < routeM / speed;
    };
    int goal = -1, onRoute = -1;
    for (size_t q = 0; q < queue.size() && goal < 0; q++) {
        const int cur = queue[q];
        const int ci = oi0 + cur % WIN, ck = ok0 + cur / WIN;
        if (cur != start) {
            const int r = routeAt(ci, ck);
            if (r >= 0) {
                if (onRoute < 0 && inTime(depth[cur], along[r])) onRoute = cur;
            } else {
                bool beside = false;
                for (int s = 0; s < 4 && !beside; s++) {
                    const int r2 = routeAt(ci + DI[s], ck + DK[s]);
                    beside = r2 >= 0 && inTime(depth[cur], along[r2]) && world.canStep(ci, ck, ci + DI[s], ck + DK[s]);
                }
                if (beside && !world.lineOfSight(px, pz, ci * CELL + 1.0f, ck * CELL + 1.0f)) goal = cur;
            }
        }
        for (int s = 0; s < 4; s++) {
            const int ni = ci + DI[s], nk = ck + DK[s];
            const int li = ni - oi0, lk = nk - ok0;
            if (li < 0 || lk < 0 || li >= WIN || lk >= WIN) continue;
            const int nx = lk * WIN + li;
            if (parent[nx] != -2) continue;
            if (!world.canStep(ci, ck, ni, nk)) continue;   // this edge; another may reach the cell
            if (!hiddenCell(ni, nk)) { parent[nx] = -3; continue; }
            parent[nx] = cur;
            depth[nx] = depth[cur] + 1;
            queue.push_back(nx);
        }
    }
    if (goal < 0) goal = onRoute;
    if (goal < 0 || depth[goal] > AMBUSH_PATH_MAX) return false;
    // The Smiler keeps to the dark: no lit cell on the way. Tested on the
    // path only, because lightAt in the search cost 1.7 ms a plan on Level 1.
    if (smilerLevel())
        for (int c = goal; c != start; c = parent[c])
            if (smilerBarred((oi0 + c % WIN) * CELL + 1.0f, (ok0 + c / WIN) * CELL + 1.0f)) return false;

    // The path, start excluded, in walking order.
    ambush.n = depth[goal];
    for (int c = goal, j = ambush.n - 1; c != start; c = parent[c], j--) {
        ambush.pi[j] = oi0 + c % WIN;
        ambush.pk[j] = ok0 + c / WIN;
    }
    ambush.next = 0;
    ambush.active = true;
    ambush.waiting = false;
    ambush.waitT = 0;
    ambush.goalD = portableHypot(ambush.pi[ambush.n - 1] * CELL + 1.0f - px, ambush.pk[ambush.n - 1] * CELL + 1.0f - pz);
    return true;
}

// Called from hunterStalk while an ambush is planned, when he is free to
// move. Runs the path at AMBUSH_SPEED, then stands. Returns false when the
// ambush ends, so the ordinary stalk takes over.
bool Sim::ambushStep(float dt) {
    auto end = [&]() {
        ambush.active = false;
        ambush.restT = AMBUSH_REST;
        return false;
    };
    const int last = ambush.n - 1;
    const float goalD = portableHypot(ambush.pi[last] * CELL + 1.0f - px, ambush.pk[last] * CELL + 1.0f - pz);
    if (goalD > ambush.goalD + AMBUSH_DRIFT || entDist > AMBUSH_MAX_D) return end();
    if (ambush.waiting) {
        ambush.waitT += dt;
        return ambush.waitT < AMBUSH_WAIT ? true : end();
    }
    const int ti = ambush.pi[ambush.next], tk = ambush.pk[ambush.next];
    const int ci = cellOf(ent.x), ck = cellOf(ent.z);
    // A door shut across the path since it was planned.
    if ((ci != ti || ck != tk) && !world.canStep(ci, ck, ti, tk)) return end();
    const float tx = ti * CELL + 1.0f, tz = tk * CELL + 1.0f;
    const float sx = tx - ent.x, sz = tz - ent.z, sl = portableHypot(sx, sz);
    const float stepM = AMBUSH_SPEED * dt;
    if (sl <= stepM) {
        ent.x = tx; ent.z = tz;
        if (++ambush.next >= ambush.n) ambush.waiting = true;
    } else {
        ent.x += sx / sl * stepM;
        ent.z += sz / sl * stepM;
    }
    ent.wpx = tx; ent.wpz = tz;
    world.collideCircle(ent.x, ent.z, 0.38f, ent.dispY);
    return true;
}
