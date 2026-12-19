#include "../core/fp_strict.h"
#include "scene.h"
#include <cmath>

namespace {

// The spins the raylib renderer gives cans and crates, so they are not all
// aligned.
// These are raylib angles: MatrixRotateY turns +x toward -z, the other way from
// a SceneItem's yaw, so the scene stores them negated.
float canYaw(int a, int b) { return (float)(ih(a, b, 0x0CA9u) & 1023) / 1023.0f * TAU; }
float crateYaw(int a, int b) {
    return (float)(ih(a, b, 0xC2A7u) & 3) * 1.5707963f + (((ih(a, b, 0xC2A8u) & 255) / 255.0f) - 0.5f) * 0.4f;
}

void pickups(Sim &sim, int ci, int ck, std::vector<SceneItem> &out) {
    const int reach = SCENE_PICKUP_CELLS;
    for (int dx = -reach; dx <= reach; dx++)
        for (int dz = -reach; dz <= reach; dz++) {
            int a = ci + dx, b = ck + dz;
            if (sim.taken.count(sim.cellKey(a, b))) continue;
            Pickup kind = sim.pickupAt(a, b);
            if (kind == Pickup::None) continue;
            Vec2 spot = sim.pickupSpot(a, b);
            SceneItem it;
            it.pos = { spot.x, sim.world.floorY(a, b), spot.y };
            it.gi = a, it.gk = b;
            switch (kind) {
            case Pickup::AlmondWater: {
                float shelf = sim.bottleShelfY(a, b);
                it.kind = SceneKind::AlmondWater;
                it.pos.y += shelf >= 0 ? shelf : 0.0f;
                it.yaw = -canYaw(a, b);
                break;
            }
            case Pickup::Doubloon: it.kind = SceneKind::Doubloon; break;
            case Pickup::Battery:  it.kind = SceneKind::Battery; break;
            case Pickup::Tape:     it.kind = SceneKind::Tape; break;
            case Pickup::Key:      it.kind = SceneKind::Key; break;
            case Pickup::Revolver:
                if (sim.hasRevolver) continue;
                it.kind = SceneKind::Revolver;
                break;
            case Pickup::Cigarettes:
                if (sim.hasCigs) continue;
                it.kind = SceneKind::Cigarettes;
                break;
            case Pickup::None:     continue;
            }
            out.push_back(it);
        }
}

void crates(Sim &sim, int ci, int ck, std::vector<SceneItem> &out) {
    if (sim.level != 1) return;
    const int reach = SCENE_CRATE_CELLS;
    for (int dx = -reach; dx <= reach; dx++)
        for (int dz = -reach; dz <= reach; dz++) {
            int a = ci + dx, b = ck + dz;
            if (!sim.crateAt(a, b)) continue;
            SceneItem it;
            it.kind = sim.cratesOpened.count(Sim::cellKey2(a, b)) ? SceneKind::CrateOpen : SceneKind::Crate;
            it.pos = { a * CELL + 1.0f, sim.world.floorY(a, b), b * CELL + 1.0f };
            it.yaw = -crateYaw(a, b);
            it.gi = a, it.gk = b;
            out.push_back(it);
        }
}

void presents(Sim &sim, int ci, int ck, std::vector<SceneItem> &out) {
    if (sim.level != LEVEL_FUN) return;
    const int reach = SCENE_CRATE_CELLS;
    for (int dx = -reach; dx <= reach; dx++)
        for (int dz = -reach; dz <= reach; dz++) {
            const int a = ci + dx, b = ck + dz;
            Sim::Present p;
            if (!sim.presentAt(a, b, p)) continue;
            SceneItem it;
            it.kind = SceneKind::Present;
            it.pos = p.pos;
            it.variant = p.colour;
            it.amount = p.hw;
            it.normal = { 0, p.hh, 0 };   // its half height, carried in the spare field
            it.index = !sim.presentsOpened.count(Sim::cellKey2(a, b)) ? 0 : p.gift == Sim::Gift::Jack ? 2 : 1;
            it.gi = a, it.gk = b;
            out.push_back(it);
        }
}

void balloons(Sim &sim, int ci, int ck, std::vector<SceneItem> &out) {
    if (sim.level != LEVEL_FUN) return;
    const int reach = SCENE_BALLOON_CELLS;
    for (int dx = -reach; dx <= reach; dx++)
        for (int dz = -reach; dz <= reach; dz++) {
            int a = ci + dx, b = ck + dz;
            SceneItem it;
            it.kind = SceneKind::Balloon;
            it.gi = a, it.gk = b;
            if (!sim.balloonAt(a, b, it.pos)) continue;
            it.variant = (uint8_t)((ih(a, b, sim.pickupSalt() ^ 0xBA11u) >> 10) % PARTY_COLOURS);
            out.push_back(it);
        }
}

void tableBunches(Sim &sim, int ci, int ck, std::vector<SceneItem> &out) {
    if (sim.level != LEVEL_FUN) return;
    const int reach = SCENE_BUNCH_CELLS;
    for (int dx = -reach; dx <= reach; dx++)
        for (int dz = -reach; dz <= reach; dz++) {
            int a = ci + dx, b = ck + dz;
            if (sim.poppedTableBunches.count(Sim::cellKey2(a, b))) continue;
            Vec3 pos[4], tie;
            uint8_t colours[4];
            int n = sim.tableBalloonBunch(a, b, pos, colours, tie);
            for (int k = 0; k < n; k++) {
                SceneItem it;
                it.kind = SceneKind::Balloon;
                it.pos = pos[k];
                it.variant = colours[k];
                it.gi = a, it.gk = b;
                it.index = (uint8_t)(k + 1);
                it.anchor = tie;
                out.push_back(it);
            }
        }
}

float yawOf(float dx, float dz) { return atan2f(dz, dx); }

}  // namespace

std::vector<SceneItem> simScene(Sim &sim) {
    std::vector<SceneItem> out;
    const int ci = cellOf(sim.px), ck = cellOf(sim.pz);
    crates(sim, ci, ck, out);
    presents(sim, ci, ck, out);
    pickups(sim, ci, ck, out);
    if (!sim.deck.carried) {
        SceneItem it;
        it.kind = SceneKind::Deck;
        it.pos = { sim.deck.x, sim.deck.y, sim.deck.z };
        it.yaw = -sim.deck.yaw;   // a raylib angle, as above
        it.variant = sim.deck.playing ? 1 : 0;
        out.push_back(it);
    }
    for (const Vec3 &c : sim.coinsWorld) {
        SceneItem it;
        it.kind = SceneKind::Coin;
        it.pos = c;
        out.push_back(it);
    }
    for (const Sim::TossedCoin &c : sim.coinsFlying) {   // in flight: drawn at its height (the draw adds 0.06)
        SceneItem it;
        it.kind = SceneKind::Coin;
        it.pos = { c.x, c.y - 0.06f, c.z };
        out.push_back(it);
    }
    for (const Sim::SetCan &c : sim.cans) {   // empty cans, on their own storey
        if (c.storey != sim.world.storey) continue;
        SceneItem it;
        it.kind = SceneKind::EmptyCan;
        it.pos = { c.x, c.y, c.z };
        it.yaw = c.yaw;
        it.variant = c.tipped ? 1 : 0;
        out.push_back(it);
    }
    {   // the left pack, on storey 0 (pack.cpp)
        const Sim::PackSpot &p = sim.packSpot;
        if (p.placed && !p.taken && sim.world.storey == 0 &&
            fabsf(p.x - sim.px) < SCENE_PICKUP_CELLS * CELL && fabsf(p.z - sim.pz) < SCENE_PICKUP_CELLS * CELL) {
            SceneItem it;
            it.kind = SceneKind::Pack;
            it.pos = { p.x, p.y, p.z };
            it.yaw = p.yaw;
            it.gi = cellOf(p.x), it.gk = cellOf(p.z);
            out.push_back(it);
        }
    }
    balloons(sim, ci, ck, out);
    tableBunches(sim, ci, ck, out);
    if (sim.level == LEVEL_FUN)
        for (const Sim::Confetti &c : sim.confetti) {
            SceneItem it;
            it.kind = SceneKind::Confetti;
            it.pos = c.pos;
            it.variant = c.colour;
            it.amount = c.life;
            out.push_back(it);
        }
    // Chalk is drawn only on its own storey and the ones either side.
    for (const ChalkMark &m : sim.chalk[sim.level]) {
        int ds = m.storey - sim.world.storey;
        if (ds < -1 || ds > 1) continue;
        SceneItem it;
        it.kind = SceneKind::Chalk;
        it.pos = { m.pos.x, m.pos.y + ds * sim.world.storeyH, m.pos.z };
        if (fabsf(it.pos.x - sim.px) > SCENE_CHALK_M || fabsf(it.pos.z - sim.pz) > SCENE_CHALK_M) continue;
        it.yaw = m.yaw;
        it.variant = m.mine ? 1 : 0;
        out.push_back(it);
    }
    // Blood, drawn on its own storey only.
    for (const Sim::BloodDrop &b : sim.blood) {
        if (b.storey != sim.world.storey) continue;
        if (fabsf(b.pos.x - sim.px) > SCENE_CHALK_M || fabsf(b.pos.z - sim.pz) > SCENE_CHALK_M) continue;
        SceneItem it;
        it.kind = SceneKind::Blood;
        it.pos = b.pos;
        it.amount = clampf((sim.bloodClock - b.t) / Sim::BLOOD_LIFE, 0.0f, 1.0f);
        it.yaw = (b.seed >> 16) / 65535.0f * TAU;
        it.variant = (uint8_t)((b.seed >> 4) & 3);
        out.push_back(it);
    }
    for (const FlareProj &f : sim.litFlares) {
        if (!f.active) continue;
        SceneItem it;
        it.kind = SceneKind::Flare;
        it.pos = { f.x, f.y, f.z };
        it.amount = clampf(f.burn / Sim::FLAREBURN, 0.0f, 1.0f);
        out.push_back(it);
    }
    for (const Sim::BulletImpact &b : sim.bulletImpacts) {
        SceneItem it;
        it.kind = SceneKind::Impact;
        it.pos = b.pos;
        it.normal = b.normal;
        it.amount = b.life;
        out.push_back(it);
    }
    if (sim.ent.st != EState::Hidden && sim.entDist < SCENE_HUNTER_M) {
        SceneItem it;
        it.kind = SceneKind::Hunter;
        it.pos = { sim.ent.x, sim.ent.dispY, sim.ent.z };
        // Facing its direction of travel, or else the player.
        bool moving = sim.ent.vx * sim.ent.vx + sim.ent.vz * sim.ent.vz > 0.01f;
        it.yaw = moving ? yawOf(sim.ent.vx, sim.ent.vz) : yawOf(sim.px - sim.ent.x, sim.pz - sim.ent.z);
        it.variant = (uint8_t)sim.ent.st;
        out.push_back(it);
    }
    return out;
}
