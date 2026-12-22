// Light switches beside doorways (sim.h, SWITCH_*). Where a switch is and
// what it controls is decided here from the seed and the walls; which fittings
// are off is core's World::lightsOff, which the mesher, the shadow grid, the
// sim's lightAt all read. The Smiler walks to a switch to
// put out a light that bars its way (smilerToSwitch).
#include "../core/fp_strict.h"
#include "sim.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

bool Sim::levelHasSwitches() const { return switchOdds(level) != 0; }

// About 2-3 switches a chunk: Level 0 has many doorways, the theater few.
uint32_t Sim::switchOdds(int lv) {
    static const uint32_t ODDS[NLEVELS] = { 12, 5, 0, 9, 1, 6, 0 };
    return lv >= 0 && lv < NLEVELS ? ODDS[lv] : 0;
}

// A doorway, open, shut or locked: the edge a switch stands beside.
static bool doorEdge(uint8_t v) { return v == WALL_DOOR || v == WALL_SHUT || v == WALL_LOCKED; }

bool Sim::switchAt(int gi, int gk, bool west, LightSwitch &out) {
    const uint32_t odds = switchOdds(level);
    if (odds == 0) return false;
    const uint32_t h = ih((uint32_t)gi, (uint32_t)gk, pickupSalt() ^ (west ? 0x5A17u : 0x5A18u));
    if (h % odds != 0) return false;
    // The edges either side along the same wall line.
    const uint8_t before = west ? world.wallWVal(gi, gk - 1) : world.wallNVal(gi - 1, gk);
    const uint8_t after  = west ? world.wallWVal(gi, gk + 1) : world.wallNVal(gi + 1, gk);
    const bool atStart = doorEdge(before), atEnd = doorEdge(after);
    if (!atStart && !atEnd) return false;
    if (!wallEdgeBare(world, gi, gk, west)) return false;
    const bool end = atStart && atEnd ? (h & 64) != 0 : atEnd;
    const bool plus = (h & 32) != 0;
    int ci = gi, ck = gk;
    if (!plus) (west ? ci : ck) -= 1;
    if (!cellHasFloor(world, ci, ck) || world.propAt(ci, ck) != PROP_NONE || world.pillarAt(ci, ck)
        || world.poolAt(ci, ck))
        return false;
    int u, v;
    if (world.audAt(ci, ck, u, v)) return false;   // not on an auditorium's walls
    const float floor = world.floorY(ci, ck);
    const float along = end ? CELL - SWITCH_FROM_JAMB : SWITCH_FROM_JAMB;
    const float sgn = plus ? 1.0f : -1.0f;
    const float ex = gi * CELL, ez = gk * CELL;
    out.pos = west ? Vec3{ ex + sgn * WT, floor + SWITCH_Y, ez + along } : Vec3{ ex + along, floor + SWITCH_Y, ez + sgn * WT };
    out.normal = west ? Vec3{ sgn, 0, 0 } : Vec3{ 0, 0, sgn };
    out.floor = floor;
    out.gi = gi;
    out.gk = gk;
    out.west = west;
    out.ci = ci;
    out.ck = ck;
    // Only where it controls a fitting that works.
    std::vector<World::FittingRef> room;
    switchRoom(out, room);
    for (const World::FittingRef &f : room)
        if (!fittingAt(world, f.gx, f.gz).dead) return true;
    return false;
}

// The fittings over the switch's room: a flood from the cell it faces into
// through open edges only (a doorway ends the room), at most SWITCH_ROOM_CELLS
// cells, each centre within max(SWITCH_ROOM_M, the grid pitch) of the switch.
// A fitting is centred on a cell corner; it is in the room when two of the
// four cells round that corner are. Fittings missing for another reason (an
// opening, the Manila Room, an auditorium) are left out.
void Sim::switchRoom(const LightSwitch &s, std::vector<World::FittingRef> &out) {
    out.clear();
    const float ls = LEVEL_RULES[level].ls;
    const int L = (int)lroundf(ls / CELL), half = L / 2;   // the grid pitch and half of it, in cells
    if (L <= 0) return;
    const float reach = fmaxf(SWITCH_ROOM_M, ls);
    std::vector<std::pair<int, int>> cells;
    std::unordered_set<uint64_t> seen;
    cells.push_back({ s.ci, s.ck });
    seen.insert(cellKey2(s.ci, s.ck));
    auto within = [&](int i, int k) {
        const float cx = (i + 0.5f) * CELL - s.pos.x, cz = (k + 0.5f) * CELL - s.pos.z;
        return cx * cx + cz * cz <= reach * reach;
    };
    for (size_t q = 0; q < cells.size() && (int)cells.size() < SWITCH_ROOM_CELLS; q++) {
        const int i = cells[q].first, k = cells[q].second;
        const int ni[4] = { i + 1, i - 1, i, i }, nk[4] = { k, k, k + 1, k - 1 };
        const uint8_t edge[4] = { world.wallWVal(i + 1, k), world.wallWVal(i, k), world.wallNVal(i, k + 1), world.wallNVal(i, k) };
        for (int d = 0; d < 4 && (int)cells.size() < SWITCH_ROOM_CELLS; d++) {
            if (edge[d] != WALL_NONE || !within(ni[d], nk[d]) || !cellHasFloor(world, ni[d], nk[d])) continue;
            if (!seen.insert(cellKey2(ni[d], nk[d])).second) continue;
            cells.push_back({ ni[d], nk[d] });
        }
    }
    // Count the room's cells round each fitting centre.
    std::unordered_map<uint64_t, int> corners;
    for (const auto &c : cells)
        for (int a = 0; a <= 1; a++)
            for (int b = 0; b <= 1; b++) {
                const int x = c.first + a, z = c.second + b;   // a corner, in cells
                if (((x - half) % L + L) % L != 0 || ((z - half) % L + L) % L != 0) continue;
                corners[cellKey2(x, z)]++;
            }
    for (const auto &c : cells)   // in the flood's order, so the list does not depend on the map's
        for (int a = 0; a <= 1; a++)
            for (int b = 0; b <= 1; b++) {
                const int x = c.first + a, z = c.second + b;
                auto it = corners.find(cellKey2(x, z));
                if (it == corners.end()) continue;
                const int n = it->second;
                corners.erase(it);
                if (n < 2) continue;
                const int gx = (int)floorf((float)(x - half) / (float)L), gz = (int)floorf((float)(z - half) / (float)L);
                const FittingGap gap = fittingAt(world, gx, gz).gap;
                // A broken one stays in the room, so shooting it does not take the switch off the wall.
                if (gap == FittingGap::None || gap == FittingGap::SwitchedOff || gap == FittingGap::Broken)
                    out.push_back({ gx, gz, world.storey });
            }
}

bool Sim::switchIsOff(const LightSwitch &s) const {
    const uint64_t k = switchKey(s);
    for (const SwitchOff &o : switchesOff)
        if (o.key == k) return true;
    return false;
}

// Turn its room's lights off, or back on. A fitting stays off while any switch
// over it is off.
void Sim::flipSwitch(const LightSwitch &s, bool bySmiler) {
    const uint64_t k = switchKey(s);
    bool wasOff = false;
    for (size_t i = 0; i < switchesOff.size(); i++)
        if (switchesOff[i].key == k) { switchesOff.erase(switchesOff.begin() + (long)i); wasOff = true; break; }
    if (!wasOff) {
        SwitchOff o;
        o.key = k;
        switchRoom(s, o.fittings);
        switchesOff.push_back(o);
    }
    std::vector<World::FittingRef> all;
    for (const SwitchOff &o : switchesOff) all.insert(all.end(), o.fittings.begin(), o.fittings.end());
    world.setLightsOff(all);
    shadowsStale = true;
    if (!bySmiler) {
        play(Sfx::LightSwitch).atPitch(wasOff ? 1.08f : 1.0f).atVolume(0.8f);
        switchNoiseT = SWITCH_NOISE_TIME;
        switchNoiseX = s.pos.x;
        switchNoiseZ = s.pos.z;
        return;
    }
    const float dx = s.pos.x - px, dz = s.pos.z - pz, d = portableHypot(dx, dz);
    const float inv = d > 0.01f ? 1.0f / d : 0.0f;
    float lv = clampf(1.0f - d / 30.0f, 0.0f, 1.0f);
    lv *= lv;
    if (!world.lineOfSight(px, pz, s.pos.x, s.pos.z)) lv *= 0.5f;
    if (lv > 0.01f) {
        play(Sfx::LightSwitch).atPan(clampf((dx * inv) * r2x + (dz * inv) * r2z, -1.0f, 1.0f)).atVolume(0.15f + 0.65f * lv);
        switchHeardT = SWITCH_HEARD_TIME;
    }
}

bool Sim::switchInReach(LightSwitch &out) {
    const int pci = cellOf(px), pck = cellOf(pz);
    float nearest = SWITCH_REACH;
    bool found = false;
    const float fx = portableCos(yaw), fz = portableSin(yaw);
    for (int a = pci - 1; a <= pci + 2; a++) for (int b = pck - 1; b <= pck + 2; b++)
        for (int west = 0; west < 2; west++) {
            LightSwitch s;
            if (!switchAt(a, b, west != 0, s)) continue;
            if (fabsf(py - s.floor) > 1.0f) continue;   // not from the storey above or below
            const float dx = px - s.pos.x, dz = pz - s.pos.z;
            if (dx * s.normal.x + dz * s.normal.z <= 0.0f) continue;   // behind the wall
            const float d = sqrtf(dx * dx + dz * dz);
            if (d >= nearest) continue;
            // Aimed at it: the doorway beside it keeps the use key unless the
            // player looks at the switch.
            if (-(fx * dx + fz * dz) < SWITCH_AIM_COS * d) continue;
            nearest = d;
            out = s;
            found = true;
        }
    return found;
}

void Sim::updateSwitches(float dt) {
    if (switchEntry != levelEntries) {   // World::unloadAll cleared the fittings
        switchEntry = levelEntries;
        switchesOff.clear();
        smilerSwitch = SmilerSwitch{};
        lightBursts.clear();
    }
    for (LightBurst &b : lightBursts) b.t += dt;
    lightBursts.erase(std::remove_if(lightBursts.begin(), lightBursts.end(),
        [](const LightBurst &b) { return b.t > LIGHT_BURST_TIME; }), lightBursts.end());
    switchNoiseT = fmaxf(0.0f, switchNoiseT - dt);
    switchHeardT = fmaxf(0.0f, switchHeardT - dt);
    if (ent.st == EState::Hidden) smilerSwitch.active = false;
    LightSwitch s;
    switchNear = !inMenu && deathT <= 0 && switchInReach(s);
    switchNearOff = switchNear && switchIsOff(s);
}

// Called from the chase and the stalk with the target the Smiler would walk
// to. `blocked`: its waypoint or the player is barred by light, at (bx, bz).
// While it walks to a switch, (tx, tz) becomes the switch's standing point.
bool Sim::smilerToSwitch(float &tx, float &tz, float dt, bool blocked, float bx, float bz) {
    if (!smilerLevel() || !levelHasSwitches()) return false;
    SmilerSwitch &g = smilerSwitch;
    g.cd -= dt;
    if (g.active) {
        g.t += dt;
        if (switchIsOff(g.sw) || g.t > SMILER_SWITCH_GIVEUP) { g.active = false; g.cd = SMILER_SWITCH_GAP; return false; }
        const float sx = g.sw.pos.x + g.sw.normal.x * SWITCH_STAND, sz = g.sw.pos.z + g.sw.normal.z * SWITCH_STAND;
        if (portableHypot(ent.x - sx, ent.z - sz) < SMILER_SWITCH_REACH) {
            flipSwitch(g.sw, true);
            g.active = false;
            g.cd = SMILER_SWITCH_GAP;
            return false;
        }
        tx = sx; tz = sz;
        return true;
    }
    if (!blocked || g.cd > 0) return false;
    g.cd = SMILER_SWITCH_SCAN;
    const float ls = LEVEL_RULES[level].ls, lightReach = 0.55f * ls + 1.5f;   // lightAt's reach
    const int eci = cellOf(ent.x), eck = cellOf(ent.z), R = (int)ceilf(SMILER_SWITCH_R / CELL);
    float nearest = SMILER_SWITCH_R;
    bool found = false;
    std::vector<World::FittingRef> room;
    for (int a = eci - R; a <= eci + R; a++) for (int b = eck - R; b <= eck + R; b++)
        for (int west = 0; west < 2; west++) {
            LightSwitch s;
            if (!switchAt(a, b, west != 0, s) || switchIsOff(s)) continue;
            if (fabsf(ent.dispY - s.floor) > 1.0f) continue;
            const float sx = s.pos.x + s.normal.x * SWITCH_STAND, sz = s.pos.z + s.normal.z * SWITCH_STAND;
            const float d = portableHypot(ent.x - sx, ent.z - sz);
            if (d >= nearest) continue;
            switchRoom(s, room);
            bool lights = false;
            for (const World::FittingRef &f : room) {
                const LightFitting lf = fittingAt(world, f.gx, f.gz);
                if (lf.gap != FittingGap::None || lf.dead) continue;
                if (portableHypot(lf.pos.x - bx, lf.pos.z - bz) < lightReach) { lights = true; break; }
            }
            if (!lights) continue;
            nearest = d;
            g.sw = s;
            found = true;
        }
    if (!found) return false;
    g.active = true;
    g.t = 0;
    tx = g.sw.pos.x + g.sw.normal.x * SWITCH_STAND;
    tz = g.sw.pos.z + g.sw.normal.z * SWITCH_STAND;
    return true;
}

// The nearest fitting on this storey that the round's segment reaches before
// `nearest`, as a box round its lens (FIT_BOX_BELOW under the lens plane up to
// the ceiling). Only fittings that are there: not over an opening, in the
// Manila Room or an auditorium, on Level 94 or already broken. Dead ones break
// too; they just had no light to lose.
bool Sim::rayHitsFitting(const Ray3 &ray, float &nearest, Vec3 &normal, World::FittingRef &hit) {
    const float ls = LEVEL_RULES[level].ls;
    if (ls <= 0) return false;
    const Vec3 a = ray.position, b = add(ray.position, scale(ray.direction, nearest));
    const int x0 = (int)floorf(fminf(a.x, b.x) / ls) - 1, x1 = (int)floorf(fmaxf(a.x, b.x) / ls) + 1;
    const int z0 = (int)floorf(fminf(a.z, b.z) / ls) - 1, z1 = (int)floorf(fmaxf(a.z, b.z) / ls) + 1;
    bool found = false;
    for (int gx = x0; gx <= x1; gx++) for (int gz = z0; gz <= z1; gz++) {
        const LightFitting f = fittingAt(world, gx, gz);
        if (f.gap != FittingGap::None && f.gap != FittingGap::SwitchedOff) continue;
        float hx = PANEL_HALF, hz = PANEL_HALF;
        // Level 0's troffer is flush: its lens is 1 cm under the ceiling, not on the light plane.
        float y0 = level == 0 ? f.ceilingY - 0.01f - FIT_BOX_BELOW : f.pos.y - FIT_BOX_BELOW;
        if (level == 1) {   // the batten hangs on rods: tubes and reflector only
            hx = f.turned ? BATTEN_HALF_LEN : BATTEN_HALF_W;
            hz = f.turned ? BATTEN_HALF_W : BATTEN_HALF_LEN;
        }
        const float y1 = level == 1 ? f.pos.y + 0.075f : f.ceilingY - 0.002f;
        const RayHit c = rayBox(ray, { { f.pos.x - hx, y0, f.pos.z - hz }, { f.pos.x + hx, y1, f.pos.z + hz } });
        if (!c.hit || c.distance < 0 || c.distance > nearest) continue;
        nearest = c.distance;
        normal = c.normal;
        hit = { gx, gz, world.storey };
        found = true;
    }
    return found;
}

void Sim::bulletHitsFitting(const World::FittingRef &f) {
    const LightFitting lf = fittingAt(world, f.gx, f.gz);
    // A swarm resting under it comes off at the player; once home it is gone
    // with the light (mothSwarmAt needs a working fitting).
    Vec3 home;
    const bool swarm = moths.mode == MothMode::Off && mothSwarmAt(f.gx, f.gz, home) && !mothRestingAt(f.gx, f.gz);
    world.breakLight(f);
    if (swarm) stirMoths(f.gx, f.gz, home);
    shadowsStale = true;
    play(Sfx::GlassBreak).atPitch(1.25f).atVolume(0.75f);
    if ((int)lightBursts.size() >= LIGHT_BURSTS) lightBursts.erase(lightBursts.begin());
    LightBurst b;
    b.pos = { lf.pos.x, level == 0 ? lf.ceilingY - 0.01f : lf.pos.y, lf.pos.z };
    b.floorY = world.floorY(cellOf(lf.pos.x), cellOf(lf.pos.z));
    b.storey = world.storey;
    b.seed = ih((uint32_t)f.gx, (uint32_t)f.gz, pickupSalt() ^ 0xB0257u);
    lightBursts.push_back(b);
    if (shotNoteEntry != levelEntries && !lf.dead && !swarm) {   // once a visit
        shotNoteEntry = levelEntries;
        deckNoteT = 3.5f;
        deckNote = smilerLevel() ? "the light is out. it can come in there now."
                                 : "the light is out. that corner is in shadow.";
    }
}
