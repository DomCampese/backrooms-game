// Duct grilles on Levels 0 and 1: crawling from one to another. Where a
// grille is, is core's wallVent, which the layout also builds from.
#include "../core/fp_strict.h"
#include "sim.h"
#include <algorithm>
#include <cmath>
#include <vector>

// The point on the floor VENT_OUT m in front of a grille's middle.
static Vec2 ventFront(const WallPhone &v, float out) {
    return { v.pos.x + v.normal.x * out, v.pos.z + v.normal.z * out };
}

bool Sim::ventInReach(WallPhone &out) {
    if (!levelHasVents(level)) return false;
    const int pci = cellOf(px), pck = cellOf(pz);
    float nearest = VENT_REACH;
    bool found = false;
    for (int a = pci - 1; a <= pci + 2; a++) for (int b = pck - 1; b <= pck + 2; b++)
        for (int west = 0; west < 2; west++) {
            WallPhone v;
            if (!wallVent(world, a, b, west != 0, v)) continue;
            if (fabsf(py - (v.pos.y - VENT_Y)) > 1.0f) continue;   // its own floor, not the storey above or below
            const float dx = px - v.pos.x, dz = pz - v.pos.z;
            if (dx * v.normal.x + dz * v.normal.z <= 0.0f) continue;   // behind the wall
            const float d = portableHypot(dx, dz);
            if (d >= nearest) continue;
            nearest = d; out = v; found = true;
        }
    return found;
}

// The nearest other grille VENT_MIN..VENT_MAX m from `from` in a straight
// line, with nothing in front of it to come out into. Every edge in the
// square is tested; wallVent's hash rejects most of them before reading a
// wall, and the chunks within VENT_MAX of the player are already generated.
bool Sim::findVentDest(const WallPhone &from, WallPhone &out) {
    const int r = (int)ceilf(VENT_MAX / CELL) + 1;
    std::vector<std::pair<float, WallPhone>> hits;
    for (int a = from.ci - r; a <= from.ci + r; a++) for (int b = from.ck - r; b <= from.ck + r; b++)
        for (int west = 0; west < 2; west++) {
            WallPhone v;
            if (!wallVent(world, a, b, west != 0, v)) continue;
            const float d = portableHypot(v.pos.x - from.pos.x, v.pos.z - from.pos.z);
            if (d < VENT_MIN || d > VENT_MAX) continue;
            hits.push_back({ d, v });
        }
    std::sort(hits.begin(), hits.end(), [](const std::pair<float, WallPhone> &p, const std::pair<float, WallPhone> &q) {
        if (p.first != q.first) return p.first < q.first;
        return p.second.pos.x != q.second.pos.x ? p.second.pos.x < q.second.pos.x : p.second.pos.z < q.second.pos.z;
    });
    for (const auto &h : hits) {
        // Level 1's crates move; one standing in front of the grille blocks it.
        if (level == 1 && crateAt(h.second.ci, h.second.ck)) continue;
        out = h.second;
        return true;
    }
    return false;
}

void Sim::enterVent(const WallPhone &from) {
    WallPhone to;
    if (!findVentDest(from, to)) {
        play(Sfx::VentGrate).atPitch(0.8f).atVolume(0.6f);
        deckNoteT = 2.4f;
        deckNote = "the duct behind this grille is blocked.";
        return;
    }
    vent = VentCrawl{};
    vent.crawling = true;
    vent.from = from;
    vent.to = to;
    vent.len = portableHypot(to.pos.x - from.pos.x, to.pos.z - from.pos.z);
    vent.total = vent.t = VENT_ENTER + vent.len / VENT_CRAWL;
    vent.thumpT = VENT_ENTER;
    play(Sfx::VentGrate);
    ventNoiseT = VENT_GRATE_TIME;
    ventNoiseX = from.pos.x; ventNoiseZ = from.pos.z;
    velx = velz = 0;
    hidden = true;   // this tick too: updateHiding ran before the use key, and the hunter runs after
}

void Sim::updateVents(float dt) {
    if (ventEntry != levelEntries) {   // a new level or visit
        ventEntry = levelEntries;
        vent = VentCrawl{};
        ventNoiseT = 0;
    }
    ventNoiseT = fmaxf(0.0f, ventNoiseT - dt);
    if (inMenu || deathT > 0) vent.crawling = false;
    WallPhone v;
    ventNear = !vent.crawling && !inMenu && deathT <= 0 && ventInReach(v);
    if (!vent.crawling) return;
    // Held at the grille crawled into, in the dark, until the crawl is done.
    const Vec2 f = ventFront(vent.from, VENT_OUT);
    px = f.x; pz = f.y; velx = velz = 0;
    vent.t -= dt;
    vent.thumpT -= dt;
    if (vent.thumpT <= 0 && vent.t > 0.2f) {   // a knee or hand on the duct: sound, not a noise the hunter hears
        play(Sfx::VentCrawl, vent.thumps & 1).atVolume(0.55f);
        vent.thumps++;
        vent.thumpT = VENT_THUMP_GAP;
    }
    if (vent.t > 0) return;
    const Vec2 out = ventFront(vent.to, VENT_OUT);
    px = out.x; pz = out.y;
    py = world.groundAt(px, pz, vent.to.pos.y - VENT_Y + 0.5f);
    vy = 0;
    yaw = portableAtan2(vent.to.normal.z, vent.to.normal.x);   // facing out of the grille
    vent.crawling = false;
    play(Sfx::VentGrate).atPitch(1.1f);
    ventNoiseT = VENT_GRATE_TIME;
    ventNoiseX = vent.to.pos.x; ventNoiseZ = vent.to.pos.z;
    deckNoteT = 2.6f;
    deckNote = "you push the grille out of the far end of the duct.";
}
