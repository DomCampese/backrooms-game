#include "fp_strict.h"
#include "world.h"
#include "hash.h"
#include "level_rules.h"
#include "portable_math.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

ChunkData &World::data(int cx, int cz) {
    uint64_t k = key(cx, cz);
    auto &m = layer(qs);
    auto it = m.find(k);
    if (it != m.end()) return it->second;
    ChunkData &d = m[k];
    generate(d, cx, cz);
    return d;
}

void World::setStorey(int s) {
    if (s == storey) return;
    layers[storey] = std::move(chunks);
    auto it = layers.find(s);
    if (it != layers.end()) { chunks = std::move(it->second); layers.erase(it); }
    else chunks.clear();
    storey = qs = s;
}

// ---- vertical features.
//
// pairFeature decides, for each chunk and each pair of storeys (p, p + 1),
// whether a flight or an opening joins them and where. Both storeys call it and
// stamp their half, so the halves agree without either reading the other's
// floorplan.
//
// Pair p uses the west half of the chunk when p is even and the east half when
// it is odd, so on storey s the feature rising (pair s) and the one arriving
// (pair s - 1) never overlap. Footprints start on even cells: Level 0's 4 m
// light grid puts a fitting on every odd cell corner, and an opening edge along
// one removes the fitting and leaves a dark stripe.
bool World::manilaChunk(int cx, int cz, int s) {
    if (level != 0) return false;
    if (manilaTest) return s == 0 && cx == 1 && cz == 0;
    if (abs(cx) <= 1 && abs(cz) <= 1) return false;          // never near the spawn point
    StoreyScope sc(*this, s);
    return (hash64(key(cx, cz) ^ 0x3A1111AULL ^ (uint64_t)sseed()
                   ^ ((uint64_t)visit * 0xA24BAED4963EE407ULL)) % MANILA_RATE) == 0;
}

const char *districtName(District d) {
    switch (d) {
    case District::Offices:   return "offices";
    case District::Warren:    return "warren";
    case District::Corridors: return "corridors";
    case District::Hall:      return "hall";
    default:                  return "?";
    }
}

// The district centre nearest chunk (cx, cz), as its grid square and hash.
// Each square's centre sits at a hashed point inside it, in sixteenths of a
// chunk, so districts are irregular cells about DISTRICT_PITCH chunks across.
static uint32_t nearestDistrict(int cx, int cz, uint32_t salt) {
    int gx = fdiv(cx, DISTRICT_PITCH), gz = fdiv(cz, DISTRICT_PITCH);
    const int SUB = 16;
    int px = cx * SUB + SUB / 2, pz = cz * SUB + SUB / 2;
    uint32_t pick = 0;
    long long nearest = -1;
    for (int dz = -1; dz <= 1; dz++)
        for (int dx = -1; dx <= 1; dx++) {
            uint32_t h = ih(gx + dx, gz + dz, salt);
            int ox = (int)(h % (DISTRICT_PITCH * SUB));
            int oz = (int)((h >> 12) % (DISTRICT_PITCH * SUB));
            long long ex = (long long)(gx + dx) * DISTRICT_PITCH * SUB + ox - px;
            long long ez = (long long)(gz + dz) * DISTRICT_PITCH * SUB + oz - pz;
            long long d2 = ex * ex + ez * ez;
            if (nearest < 0 || d2 < nearest) { nearest = d2; pick = h; }
        }
    return pick;
}

District World::district(int cx, int cz) const {
    if (level != 0 && level != 1 && level != LEVEL_FUN) return District::Offices;
    uint32_t salt = sseed() ^ 0xD157u ^ ((uint32_t)level * 0x9E3779B1u) ^ (visit * 0x85EBCA6Bu);
    int w = (int)((nearestDistrict(cx, cz, salt) >> 24) % DISTRICT_WEIGHT_SUM);
    for (int k = 0; k < (int)District::Count; k++) {
        if (w < DISTRICT_WEIGHT[k]) return (District)k;
        w -= DISTRICT_WEIGHT[k];
    }
    return District::Offices;
}

// Which axis a Corridors district cuts along: one answer for the whole
// district, so its strips line up from chunk to chunk.
static bool districtAlongX(const World &w, int cx, int cz) {
    uint32_t salt = w.sseed() ^ 0xD157u ^ ((uint32_t)w.level * 0x9E3779B1u) ^ (w.visit * 0x85EBCA6Bu);
    return (nearestDistrict(cx, cz, salt) >> 20) & 1;
}

bool World::pairFeature(int cx, int cz, int p, VertFeat &f) {
    if (storeyH <= 0.0f) return false;
    // Level 94: the stairwell of the chunk's two-storey house, rising from the
    // ground. Placed by the house, so it has no other feature to avoid.
    if (level == MOTION) {
        if (p != 0) return false;
        for (int q = 0; q < 4; q++) {
            MotionHouse hs;
            if (!motionHouse(cx, cz, q, hs) || hs.storeys != 2) continue;
            f = VertFeat{};
            f.lo = 0; f.kind = VK_STAIRWELL; f.wu = 2; f.lv = 4; f.dir = 0;
            f.x0 = (int8_t)hs.stairX; f.z0 = (int8_t)(hs.k0 + 1);
            return true;
        }
        return false;
    }
    // Tall courts: one aligned opening through 3, 5 or 7 storeys. The whole
    // eight-storey band is reserved, caps included, so no pair feature overlaps the
    // court on an end storey.
    int band=fdiv(p,8), base=band*8;
    unsigned tower=ih(cx,cz,seed ^ (unsigned)visit*0x9E3779B9u ^ 0xA771u);
    if (level==0 && (cx!=0 || cz!=0) && tower%8==0) {
        int floors=3+2*((tower>>8)%3);
        for(int st=base;st<base+8;++st) if(manilaChunk(cx,cz,st)) return false;
        if(p>=base+floors-1) return false;
        f=VertFeat{};f.lo=p;f.kind=VK_ATRIUM;f.wu=4;f.lv=4;
        f.x0=4;f.z0=4;f.dir=0;
        return true;
    }
    // Nothing is stamped over the spawn room.
    if (cx == 0 && cz == 0 && (p == 0 || p == -1)) return false;
    // A Manila Room fills the middle of its chunk on its own storey.
    if (manilaChunk(cx, cz, p) || manilaChunk(cx, cz, p + 1)) return false;
    uint64_t h = hash64(key(cx, cz) ^ ((uint64_t)seed * 0x9E3779B97F4A7C15ULL)
                        ^ ((uint64_t)(uint32_t)p * 0xC2B2AE3D27D4EB4FULL)
                        ^ ((uint64_t)level * 0x165667B19E3779F9ULL)
                        ^ ((uint64_t)visit * 0x27D4EB2F165667C5ULL) ^ 0x57A1Au);
    // A little over a third of chunks join each pair; every storey is in two
    // pairs, so about two chunks in three have a way up or down.
    if (h % 100 >= 36) return false;
    uint32_t r = (uint32_t)(h >> 8);
    f = VertFeat{};
    f.lo = p;
    f.dir = (uint8_t)(r & 3);
    int kindRoll = (int)((r >> 2) % 100);
    if (kindRoll < 40)      { f.kind = VK_STAIRWELL; f.wu = 2; f.lv = 4; }
    else if (kindRoll < 72) { f.kind = VK_STAIR; f.wu = (r >> 9) & 1 ? 2 : 1; f.lv = 6; f.stairU = 0;
                              f.wallSide = (int8_t)((int)((r >> 10) % 3) - 1); }
    else if (kindRoll < 86) { f.kind = VK_ATRIUM; f.wu = 4; f.lv = 4; }
    else                    { f.kind = VK_ATRIUM; f.wu = 4; f.lv = 6; f.stairU = (r >> 11) & 1 ? 3 : 0; }
    // Footprints keep one cleared margin cell all round inside the room patch
    // (cells 1..13), so they live in 2..6 (west) or 9..13 (east). The halves must
    // not touch: two footprints sharing an edge stamp a wall over the other's rail
    // on the storey that carries both, and the storeys either side disagree about
    // that edge (a body is pushed 3 cm differently across the storey switch).
    int xlo = (p & 1) ? 9 : 2, xhi = (p & 1) ? 13 : 6;
    int zlo = 2, zhi = 13;
    // A flight in a room (lv 6) has one approach cell before its opening, so
    // the opening's corner takes the even cell. Prefer aligned spots, else any; a
    // footprint too long for its half turns to lie along it.
    int lead = (f.lv == 6) ? 1 : 0;
    int cands[96][2], nc = 0;
    for (int turn = 0; turn < 2 && nc == 0; turn++) {
        if (turn) f.dir = (uint8_t)(f.dir ^ 2);
        int wx = (f.dir < 2) ? f.wu : f.lv, wz = (f.dir < 2) ? f.lv : f.wu;
        for (int pass = 0; pass < 2 && nc == 0; pass++)
            for (int x = xlo; x + wx - 1 <= xhi; x++)
                for (int z = zlo; z + wz - 1 <= zhi && nc < 96; z++) {
                    int ax = x + (f.dir >= 2 ? lead : 0), az = z + (f.dir < 2 ? lead : 0);
                    if (pass == 0 && ((ax & 1) || (az & 1))) continue;
                    cands[nc][0] = x; cands[nc][1] = z; nc++;
                }
    }
    if (nc == 0) return false;
    int pick = (int)((r >> 13) % (uint32_t)nc);
    f.x0 = (int8_t)cands[pick][0]; f.z0 = (int8_t)cands[pick][1];
    return true;
}

int World::featuresFor(int cx, int cz, int s, VertFeat *out, int cap) {
    int n = 0;
    VertFeat f;
    if (n < cap && pairFeature(cx, cz, s, f)) out[n++] = f;          // rising from this storey
    if (n < cap && pairFeature(cx, cz, s - 1, f)) out[n++] = f;      // arriving at it
    return n;
}

// The local frame: u across the rise, v along it, from the footprint corner.
// Only rotations, never a mirror, so a normal computed locally stays valid in
// the world frame.
void World::featureLocal(const VertFeat &f, int cx, int cz, float x, float z, float &u, float &v) const {
    float fx = (cx * CCELLS + f.x0) * CELL, fz = (cz * CCELLS + f.z0) * CELL;
    float U = f.wu * CELL, V = f.lv * CELL;
    float lx = x - fx, lz = z - fz;
    switch (f.dir) {
    case 0:  u = lx;     v = lz;     break;
    case 1:  u = U - lx; v = V - lz; break;
    case 2:  v = lx;     u = U - lz; break;
    default: v = V - lx; u = lz;     break;
    }
}
std::vector<LandingLight> World::landingLights(int pcx, int pcz) {
    std::vector<LandingLight> out;
    if (storeyH <= 0.0f) return out;
    for (int dx = -1; dx <= 1; dx++) for (int dz = -1; dz <= 1; dz++) {
        int cx = pcx + dx, cz = pcz + dz;
        auto it = chunks.find(key(cx, cz));
        if (it == chunks.end()) continue;
        const ChunkData &cd = it->second;
        for (int q = 0; q < cd.nfeat; q++) {
            const VertFeat &f = cd.feats[q];
            if (f.kind != VK_STAIRWELL) continue;
            LandingLight l;
            l.lamp = landingLamp(f, cx, cz);
            l.lamp.y += (f.lo - storey) * storeyH;
            float yo = (f.lo - storey) * storeyH;
            l.tube = featureWorld(f, cx, cz, CELL, storeyH * 0.5f + 2.25f - 0.065f + yo, 4 * CELL - WT - 0.145f);
            Vec3 e = featureWorld(f, cx, cz, CELL + 1.0f, 0, 0), o = featureWorld(f, cx, cz, CELL, 0, 0);
            l.alongX = fabsf(e.x - o.x) > 0.5f;
            out.push_back(l);
        }
    }
    return out;
}

Vec3 World::featureWorld(const VertFeat &f, int cx, int cz, float u, float y, float v) const {
    float fx = (cx * CCELLS + f.x0) * CELL, fz = (cz * CCELLS + f.z0) * CELL;
    float U = f.wu * CELL, V = f.lv * CELL;
    switch (f.dir) {
    case 0:  return { fx + u,     y, fz + v };
    case 1:  return { fx + U - u, y, fz + V - v };
    case 2:  return { fx + v,     y, fz + U - u };
    default: return { fx + V - v, y, fz + u };
    }
}

uint8_t World::vflagAt(int ci, int ck) {
    int cx = fdiv(ci, CCELLS), cz = fdiv(ck, CCELLS);
    return data(cx, cz).vflag[ci - cx * CCELLS][ck - cz * CCELLS];
}

// Stamp storey qs's half of one feature. The lower storey (qs == f.lo) gets
// the flights and an open ceiling; the upper one gets the hole, its rails and
// the arrival. Walls that run through both storeys (a stairwell shaft, the wall
// beside a flight) are written on both on the same edges, so collision agrees
// either side of the storey switch.
void World::stampFeature(ChunkData &d, const VertFeat &f, int cx, int cz) {
    const bool lower = qs == f.lo;
    const int W = f.wu, L = f.lv;
    auto cellOfLocal = [&](int uc, int vc, int &i, int &k) {
        switch (f.dir) {
        case 0:  i = f.x0 + uc;           k = f.z0 + vc;           break;
        case 1:  i = f.x0 + (W - 1 - uc); k = f.z0 + (L - 1 - vc); break;
        case 2:  i = f.x0 + vc;           k = f.z0 + (W - 1 - uc); break;
        default: i = f.x0 + (L - 1 - vc); k = f.z0 + uc;           break;
        }
    };
    // Set the edge between two neighbouring local cells (either may lie just
    // outside the footprint) and protect it.
    auto edge = [&](int ua, int va, int ub, int vb, uint8_t val) {
        int i1, k1, i2, k2;
        cellOfLocal(ua, va, i1, k1); cellOfLocal(ub, vb, i2, k2);
        if (i1 == i2) { int k = std::max(k1, k2); d.wallN[i1][k] = val; d.prot[i1][k] |= 1; }
        else          { int i = std::max(i1, i2); d.wallW[i][k1] = val; d.prot[i][k1] |= 2; }
    };
    auto flag = [&](int uc, int vc, uint8_t fl) {
        int i, k; cellOfLocal(uc, vc, i, k);
        d.vflag[i][k] |= fl;
        d.vfeat[i][k] = (int8_t)d.nfeat;
    };
    // The margin: the footprint and one cell round it lose furniture, pillars,
    // sunken floors, pools and partition walls. Edges another feature protected are
    // kept.
    int ia, ka, ib, kb;
    cellOfLocal(0, 0, ia, ka); cellOfLocal(W - 1, L - 1, ib, kb);
    int mx0 = std::min(ia, ib) - 1, mx1 = std::max(ia, ib) + 1;
    int mz0 = std::min(ka, kb) - 1, mz1 = std::max(ka, kb) + 1;
    for (int i = mx0; i <= mx1; i++) for (int k = mz0; k <= mz1; k++) {
        if (i < 0 || k < 0 || i >= CCELLS || k >= CCELLS) continue;
        d.pillar[i][k] = 0; d.prop[i][k] = PROP_NONE; d.elev[i][k] = 0; d.pool[i][k] = 0;
        if (k > mz0 && !(d.prot[i][k] & 1)) d.wallN[i][k] = WALL_NONE;
        if (i > mx0 && !(d.prot[i][k] & 2)) d.wallW[i][k] = WALL_NONE;
        if (!d.vflag[i][k]) d.vflag[i][k] = VF_KEEP;
    }
    for (int uc = 0; uc < W; uc++) for (int vc = 0; vc < L; vc++) flag(uc, vc, VF_KEEP);
    // Local edges: along a lane (v to v+1) and across lanes (u to u+1).
    auto sideU = [&](int uc, int vc, int side, uint8_t val) { edge(uc, vc, uc + side, vc, val); };
    auto endV  = [&](int uc, int vc, int side, uint8_t val) { edge(uc, vc, uc, vc + side, val); };
    switch (f.kind) {
    case VK_STAIRWELL: {
        // A dogleg in a shaft: lane A (u 0) climbs to the half landing across the far
        // end, lane B (u 1) climbs back to the top landing, which is the upper storey's
        // floor. Solid round the outside and up the middle on both storeys, so the only
        // way in below is lane A's door and the only way out above is lane B's.
        for (int uc = 0; uc < 2; uc++) {
            endV(uc, 0, -1, WALL_SOLID);                 // the near end
            endV(uc, 3, +1, WALL_SOLID);                 // the far end, behind the half landing
        }
        for (int vc = 0; vc < 4; vc++) {
            sideU(0, vc, -1, WALL_SOLID);                // the two long sides
            sideU(1, vc, +1, WALL_SOLID);
            if (vc < 3) sideU(0, vc, +1, WALL_SOLID);    // the core wall between the flights
            else        sideU(0, vc, +1, WALL_NONE);     // ...open across the half landing
            if (vc < 3) { endV(0, vc, +1, WALL_NONE); endV(1, vc, +1, WALL_NONE); }
        }
        if (lower) {
            endV(0, 0, -1, WALL_DOOR);                   // in at the foot of lane A
            for (int uc = 0; uc < 2; uc++) for (int vc = 0; vc < 4; vc++) {
                uint8_t fl = VF_STAIR | VF_NOWALK;
                if (!(uc == 1 && vc == 0)) fl |= VF_OPENUP;   // lane B's top landing is the floor above
                // The foot of the stair is plain floor in this storey's floor graph:
                // findOpenSpot refuses stair cells, and an actor needs somewhere to stand.
                if (uc == 0 && vc == 0) fl = VF_OPENUP;
                flag(uc, vc, fl);
            }
        } else {
            endV(1, 0, -1, WALL_DOOR);                   // out at the head of lane B
            for (int uc = 0; uc < 2; uc++) for (int vc = 0; vc < 4; vc++)
                if (!(uc == 1 && vc == 0)) flag(uc, vc, VF_HOLE | VF_WALKHOLE | VF_NOWALK);
        }
        break;
    }
    case VK_STAIR:
    case VK_ATRIUM: {
        // A straight flight is lanes [s0, s1] of rows 1..4, rising from approach
        // row 0 to arrive on row 5 of the storey above. An atrium opens every lane of
        // its rows; with a flight, rows 1..4 only, the flight up one side.
        bool hasStair = f.kind == VK_STAIR || f.stairU >= 0;
        int s0 = f.kind == VK_STAIR ? 0 : f.stairU, s1 = f.kind == VK_STAIR ? W - 1 : f.stairU;
        int r0 = L == 6 ? 1 : 0, r1 = L == 6 ? 4 : L - 1;   // the rows the opening spans
        auto inStair = [&](int uc) { return hasStair && uc >= s0 && uc <= s1; };
        // Which long side of the flight is a wall. VK_STAIR says; an atrium's
        // flight is against its outer edge.
        bool wallLo = f.kind == VK_STAIR ? f.wallSide == -1 : (hasStair && s0 == 0);
        bool wallHi = f.kind == VK_STAIR ? f.wallSide == +1 : (hasStair && s1 == W - 1);
        for (int vc = r0; vc <= r1; vc++) {
            for (int uc = 0; uc < W; uc++) {
                bool st = inStair(uc);
                // across to the next lane, or out of the footprint
                if (uc == 0) sideU(uc, vc, -1, st && wallLo ? WALL_SOLID : (st || !lower) ? WALL_RAIL : WALL_NONE);
                if (uc == W - 1) sideU(uc, vc, +1, st && wallHi ? WALL_SOLID : (st || !lower) ? WALL_RAIL : WALL_NONE);
                if (uc < W - 1) {
                    bool st2 = inStair(uc + 1);
                    // flight beside open floor: a balustrade below, and above a rail between
                    // the flight's hole and the void's
                    sideU(uc, vc, +1, st != st2 ? WALL_RAIL : WALL_NONE);
                }
            }
        }
        for (int uc = 0; uc < W; uc++) {
            bool st = inStair(uc);
            // the near end of the opening
            endV(uc, r0, -1, lower ? WALL_NONE : WALL_RAIL);
            // the far end: below, the flight runs into the wall under its arrival; above,
            // it arrives through it; the void is railed off
            if (st) endV(uc, r1, +1, lower ? WALL_SOLID : WALL_NONE);
            else    endV(uc, r1, +1, lower ? WALL_NONE : WALL_RAIL);
            for (int vc = r0; vc < r1; vc++) endV(uc, vc, +1, WALL_NONE);
            for (int vc = r0; vc <= r1; vc++) {
                if (lower) flag(uc, vc, st ? (VF_STAIR | VF_OPENUP | VF_NOWALK) : VF_OPENUP);
                else       flag(uc, vc, st ? (VF_HOLE | VF_WALKHOLE | VF_NOWALK) : (VF_HOLE | VF_NOWALK));
            }
        }
        break;
    }
    default: break;
    }
    if (d.nfeat < 2) d.feats[d.nfeat++] = f;
}

bool World::linksStorey(int cx, int cz, int rel) {
    if (storeyH <= 0.0f || rel == 0) return false;
    VertFeat f;
    // rel +1: a feature rising from qs; rel -1: one arriving at qs from below.
    return pairFeature(cx, cz, rel > 0 ? qs : qs - 1, f);
}

bool liftHash(int gi, int gk, unsigned s) { return ih(gi, gk, s ^ 0xE1E7u) % 71 == 0; }

static constexpr float VEND_BACK_OFFSET = CELL * 0.5f - WT - 0.08f - VEND_DEPTH_BACK;
void vendFootprint(uint8_t rotByte, float cx, float cz, float &px, float &pz,
                   float &x0, float &z0, float &x1, float &z1) {
    // cosf and sinf of turn * PROP_TURN as glibc rounds them. PROP_TURN is not
    // pi/2, so these are not 0 and 1, and another libm may round the last bit
    // differently and move a collision box by an ulp.
    static const float COS_TURN[4] = { 0x1p+0f, -0x1.e5ddeap-19f, -0x1p+0f, 0x1.70667p-17f };
    static const float SIN_TURN[4] = { 0x0p+0f, 0x1p+0f, -0x1.e5ddeap-18f, -0x1p+0f };
    float ca = COS_TURN[rotByte & 3], sa = SIN_TURN[rotByte & 3];
    float o = (rotByte & PROP_AGAINST_WALL) ? VEND_BACK_OFFSET : 0.0f;
    px = cx - o * sa; pz = cz + o * ca;                   // local +z is the back
    x0 = z0 = 1e9f; x1 = z1 = -1e9f;
    for (int c = 0; c < 4; c++) {
        float lx = (c & 1) ? VEND_HW : -VEND_HW, lz = (c & 2) ? VEND_DEPTH_BACK : -VEND_DEPTH_FRONT;
        float wx = px + lx * ca - lz * sa, wz = pz + lx * sa + lz * ca;
        x0 = std::min(x0, wx); x1 = std::max(x1, wx); z0 = std::min(z0, wz); z1 = std::max(z1, wz);
    }
}

void turnedBox(uint8_t rotByte, float x0, float z0, float front, float back,
               float &bx0, float &bz0, float &bx1, float &bz1) {
    const float a = front, b = back, s0 = 0.04f, s1 = CELL - 0.04f;
    switch (rotByte & 3) {
    case 0:  bx0 = x0 + s0;       bx1 = x0 + s1;       bz0 = z0 + a;        bz1 = z0 + b;        break;   // faces -z
    case 2:  bx0 = x0 + s0;       bx1 = x0 + s1;       bz0 = z0 + CELL - b; bz1 = z0 + CELL - a; break;   // faces +z
    case 3:  bx0 = x0 + a;        bx1 = x0 + b;        bz0 = z0 + s0;       bz1 = z0 + s1;       break;   // faces -x
    default: bx0 = x0 + CELL - b; bx1 = x0 + CELL - a; bz0 = z0 + s0;       bz1 = z0 + s1;       break;   // faces +x
    }
}

// Protects the edge between auditorium cells (sd[0], sd[1]) and (sd[2], sd[3]).
static void protectEdge(ChunkData &d, const int sd[4]) {
    int ax, az, bx, bz;
    audCell(d.audDir, sd[0], sd[1], ax, az);
    audCell(d.audDir, sd[2], sd[3], bx, bz);
    if (bz == az - 1) d.prot[ax][az] |= 1;
    else if (bz == az + 1) d.prot[ax][bz] |= 1;
    else if (bx == ax - 1) d.prot[ax][az] |= 2;
    else d.prot[bx][az] |= 2;
}

// Backstage: cartons and shelving along the wall behind it (v = 0), leaving
// the row against the screen wall clear to walk from one side to the other.
static void stockBackstage(ChunkData &d, int dir, Rng &rng) {
    for (int u = 2; u < AUD_N - 2; u++) {
        float r = rng.f01();
        if (r > 0.55f) continue;
        int x, z;
        audCell(dir, u, 0, x, z);
        d.prop[x][z] = r < 0.40f ? PROP_BOXES : PROP_SHELVING;
        d.propRot[x][z] = 0;
    }
}

// A lobby: two halls split by a wall with two doorways. The front hall has
// the concession counter with a roped queue lane in front of it, columns,
// benches and plants; vending machines stand against the dividing wall on
// both sides, and against the back wall. The patch's own wall has the doors
// in.
static void furnishLobby(ChunkData &d, Rng &rng) {
    const int x0 = AUD_LO, x1 = AUD_LO + AUD_N - 1;
    int cz0 = 3 + rng.ri(0, 1), cxa = 4 + rng.ri(0, 3);
    for (int x = cxa; x < cxa + 4; x++) {
        d.prop[x][cz0] = PROP_CONCESSION; d.propRot[x][cz0] = 0;
        d.prop[x][cz0 + 2] = PROP_ROPE; d.propRot[x][cz0 + 2] = 0;
    }
    const int cols[4][2] = { { 4, 8 }, { 10, 8 }, { 4, 12 }, { 10, 12 } };
    for (const auto &c : cols) if (rng.f01() < 0.7f) d.pillar[c[0]][c[1]] = 1;
    for (int x = x0; x <= x1; x++) d.wallN[x][LOBBY_SPLIT] = WALL_SOLID;
    const int doors[2] = { x0 + 1 + rng.ri(0, 3), x1 - 1 - rng.ri(0, 3) };
    for (int x : doors) {
        d.wallN[x][LOBBY_SPLIT] = WALL_DOOR;
        d.pillar[x][LOBBY_SPLIT - 1] = d.pillar[x][LOBBY_SPLIT] = 0;
    }
    auto isDoor = [&](int x) { return x == doors[0] || x == doors[1]; };
    auto vending = [&](int z, int count) {
        for (int tries = 0; tries < 8 && count > 0; tries++) {
            int x = x0 + 1 + rng.ri(0, AUD_N - 3);
            if (isDoor(x) || d.pillar[x][z] || d.prop[x][z]) continue;
            d.prop[x][z] = PROP_VENDING; d.propRot[x][z] = 0;
            count--;
        }
    };
    vending(LOBBY_SPLIT - 1, 2);
    vending(LOBBY_SPLIT, 1);
    vending(AUD_LO + AUD_N - 1, 2);
    for (int b = 0; b < 4; b++) {
        int x = 2 + rng.ri(0, 10), z = 7 + rng.ri(0, 5);
        if (d.pillar[x][z] || d.prop[x][z] || (isDoor(x) && (z == LOBBY_SPLIT - 1 || z == LOBBY_SPLIT))) continue;
        d.prop[x][z] = rng.f01() < 0.6f ? PROP_COUCH : PROP_PLANT;
        d.propRot[x][z] = (uint8_t)rng.ri(0, 3);
    }
}

// Clears the room patch to one room inside its outer wall, keeping the doors
// the room pass cut in that wall.
static void clearPatch(ChunkData &d) {
    for (int x = AUD_LO; x < AUD_LO + AUD_N; x++) for (int z = AUD_LO; z < AUD_LO + AUD_N; z++) {
        d.pillar[x][z] = 0; d.prop[x][z] = PROP_NONE; d.propRot[x][z] = 0;
        if (z > AUD_LO) d.wallN[x][z] = WALL_NONE;
        if (x > AUD_LO) d.wallW[x][z] = WALL_NONE;
    }
}

// A gaming floor. Each bank is two rows of slot machines back to back (the
// first row faces -z, the second +z), split by the middle aisle. One bank in
// most chunks is card tables instead, staggered across its two rows. A
// column may stand where the middle aisle crosses the space between banks,
// and a drink machine stands against the patch's north wall.
static void furnishCasino(ChunkData &d, uint32_t h, Rng &rng) {
    clearPatch(d);
    const int x0 = AUD_LO, x1 = AUD_LO + AUD_N - 1;
    const int tableBank = h % CASINO_TABLE_RATE == 0 ? -1 : (int)((h >> 4) % 3);
    for (int b = 0; b < 3; b++) {
        const int z = CASINO_BANKS[b];
        for (int x = x0 + 1; x < x1; x++) {
            if (x == CASINO_AISLE) continue;
            if (b == tableBank) {
                if ((x - x0) % 2 == 0) continue;
                int tz = z + ((x - x0) / 2) % 2;
                d.prop[x][tz] = PROP_CARD_TABLE;
                d.propRot[x][tz] = (uint8_t)(rng.ri(0, 1) * 2);
                continue;
            }
            d.prop[x][z] = PROP_SLOTS;     d.propRot[x][z] = 0;
            d.prop[x][z + 1] = PROP_SLOTS; d.propRot[x][z + 1] = 2;
        }
    }
    for (int z : { CASINO_BANKS[0] + 2, CASINO_BANKS[2] - 1 })
        if (rng.f01() < 0.6f) d.pillar[CASINO_AISLE][z] = 1;
    int vx = x0 + 1 + rng.ri(0, AUD_N - 3);
    if (vx != CASINO_AISLE) { d.prop[vx][AUD_LO] = PROP_VENDING; d.propRot[vx][AUD_LO] = 2; }
}

bool World::auditorium(int cx, int cz, Auditorium &a) {
    if (level != THEATER) return false;
    const ChunkData &d = data(cx, cz);
    if (d.audDir < 0) return false;
    const int dir = d.audDir;
    const float half = AUD_N * CELL * 0.5f;
    const float mx = cx * CHUNK + AUD_LO * CELL + half, mz = cz * CHUNK + AUD_LO * CELL + half;
    const Vec3 N[4] = { { 0, 0, 1 }, { 0, 0, -1 }, { 1, 0, 0 }, { -1, 0, 0 } };
    const Vec3 U[4] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 0, -1 }, { 0, 0, 1 } };
    a.cx = cx; a.cz = cz; a.dir = dir;
    a.normal = N[dir];
    a.across = U[dir];
    a.halfW = AUD_SCREEN_W * 0.5f;
    a.y0 = audElev(0) * ELEV_UNIT + AUD_SCREEN_LIFT;
    a.y1 = LEVEL_RULES[THEATER].wallH - AUD_SCREEN_TOP;
    const float toScreen = half - AUD_BACKSTAGE * CELL - WT - AUD_SCREEN_OFF;
    a.screen = { mx - a.normal.x * toScreen, (a.y0 + a.y1) * 0.5f, mz - a.normal.z * toScreen };
    // Close enough that its light reaches the curtains and the stage, which
    // the shader lights only within about 9.5 m of it.
    a.lamp = { a.screen.x + a.normal.x * 3.5f, 1.4f, a.screen.z + a.normal.z * 3.5f };
    const float toBack = half - WT - 0.01f;
    a.booth = { mx + a.normal.x * toBack, LEVEL_RULES[THEATER].wallH - 1.1f, mz + a.normal.z * toBack };
    a.rect[0] = mx - half; a.rect[1] = mz - half; a.rect[2] = mx + half; a.rect[3] = mz + half;
    a.seed = ih(cx, cz, sseed() ^ 0xF11Bu);
    return true;
}

std::vector<Auditorium> World::auditoriums(int pcx, int pcz) {
    std::vector<Auditorium> out;
    if (level != THEATER) return out;
    for (int dx = -1; dx <= 1; dx++) for (int dz = -1; dz <= 1; dz++) {
        int cx = pcx + dx, cz = pcz + dz;
        if (chunks.find(key(cx, cz)) == chunks.end()) continue;
        Auditorium a;
        if (auditorium(cx, cz, a)) out.push_back(a);
    }
    return out;
}

void World::generate(ChunkData &d, int cx, int cz) {
    memset(d.wallN, 0, sizeof(d.wallN));
    memset(d.wallW, 0, sizeof(d.wallW));
    memset(d.pillar, 0, sizeof(d.pillar));
    memset(d.pool, 0, sizeof(d.pool));
    memset(d.elev, 0, sizeof(d.elev));
    d.audDir = -1;
    uint64_t k = key(cx, cz);
    Rng rng(hash64(k ^ ((uint64_t)sseed() + (uint64_t)level * 0x51ED270Bu
                        + (uint64_t)visit * 0x2545F4914F6CDD1DULL) * 0x9E3779B97F4A7C15ULL));
    // Open plazas: one chunk in sixteen. More dominate the enclosure average.
    // Hashed with the visit so a revisit moves them.
    // The theater and the casino have none: their chunks fill the room patch.
    bool openChunk = level != THEATER && level != CASINO && (hash64(k ^ 0xA11CEULL ^ (uint64_t)sseed()
                             ^ ((uint64_t)visit * 0xD1B54A32D192ED03ULL)) & 15) == 0;
    int nseg = level == 0 ? 12 + rng.ri(0, 5) : level == 1 ? 7 + rng.ri(0, 4)
             : level == LEVEL_FUN ? 9 + rng.ri(0, 4) : 5 + rng.ri(0, 3);
    if (openChunk) nseg = 2 + rng.ri(0, 2);
    // The district picks the room template. Offices is the template every
    // chunk used before districts and draws the same numbers, so its chunks
    // are unchanged. A plaza inside another district takes that district's
    // template instead.
    const District dist = district(cx, cz);
    if (dist != District::Offices) openChunk = false;
    if (dist == District::Corridors) nseg /= 2;   // cross walls only; the strips are the walls
    if (dist == District::Hall) nseg = 1 + rng.ri(0, 2);
    int lenBase = level == 0 ? 5 : 6;
    for (int s = 0; s < nseg; s++) {
        bool horiz = rng.next() & 1;
        int len = lenBase + rng.ri(0, 8);
        int a = rng.ri(0, CCELLS - 1), b = rng.ri(0, CCELLS - 1);
        int end = std::min(CCELLS - 1, a + len);
        int doorAt = (rng.f01() < (level == 0 ? 0.72f : 0.8f)) ? a + 1 + rng.ri(0, std::max(0, end - a - 2)) : -1;
        for (int i = a; i <= end; i++) {
            if (i == doorAt) {   // a wall run's gap is a doorway
                if (horiz) d.wallN[i][b] = WALL_DOOR; else d.wallW[b][i] = WALL_DOOR;
                continue;
            }
            // Level 0 draws a number it does not use, so its rng stream stays
            // aligned with the generator that put windows in the Red Halls.
            if (level == 0) rng.f01();
            if (horiz) d.wallN[i][b] = WALL_SOLID; else d.wallW[b][i] = WALL_SOLID;
        }
    }
    // ---- rooms.
    //
    // The segments above leave only wall stubs (about 14% of edges solid), which
    // starves the light occlusion, the hunter's corner routing and hiding. A BSP
    // partitions the room patch into rooms that share walls, cutting a doorway into
    // each wall as it goes; scattering independent rooms instead left a sealed
    // pocket per room.
    //
    // The patch stays off the chunk edge: chunks are generated blind of each other,
    // and rooms walling the edge on both sides of a seam seal the chunks apart. The
    // ring left over is the corridor the rooms open onto.
    auto roomEdge = [&](uint8_t &e, uint8_t v) {
        // Never overwrite a way through: a room wall over a doorway seals a corridor.
        if (e == WALL_NONE || e == WALL_SOLID) e = v;
    };
    if (!openChunk && dist != District::Hall) {
        // Smallest room side, in cells. Level 2's pools only form on cells with no
        // wall on any side, so it partitions coarser. A warren and a corridor
        // district cut to 2 cells (4 m).
        const int MINR = level == 2 ? 5 : dist == District::Offices ? 3 : 2;
        const int SPLIT = 2 * MINR;              // a side this wide still has room for two
        // Chance a splittable rect is left whole. A warren and a corridor
        // district never leave one: a whole rect there is an office.
        const float HALL = dist == District::Offices ? 0.06f : 0.0f;
        // A corridor district cuts along one axis only, so the patch becomes
        // parallel strips the length of the patch (13 cells, 26 m).
        const bool stripsX = dist == District::Corridors && districtAlongX(*this, cx, cz);
        const bool stripsZ = dist == District::Corridors && !stripsX;
        const int px0 = HALL_LO, pz0 = HALL_LO,
                  px1 = CCELLS - 1 - HALL_HI, pz1 = CCELLS - 1 - HALL_HI;
        struct Rect { int x0, z0, x1, z1; };
        Rect stack[64];
        int sp = 0;
        stack[sp++] = { px0, pz0, px1, pz1 };
        // The patch's outer wall gets several doors per side: with one, a prop in
        // that doorway strands the whole block.
        for (int x = px0; x <= px1; x++) {
            roomEdge(d.wallN[x][pz0], WALL_SOLID);
            roomEdge(d.wallN[x][pz1 + 1], WALL_SOLID);
        }
        for (int z = pz0; z <= pz1; z++) {
            roomEdge(d.wallW[px0][z], WALL_SOLID);
            roomEdge(d.wallW[px1 + 1][z], WALL_SOLID);
        }
        for (int i = 0; i < 3; i++) {
            d.wallN[px0 + rng.ri(0, px1 - px0)][pz0]     = WALL_DOOR;
            d.wallN[px0 + rng.ri(0, px1 - px0)][pz1 + 1] = WALL_DOOR;
            d.wallW[px0][pz0 + rng.ri(0, pz1 - pz0)]     = WALL_DOOR;
            d.wallW[px1 + 1][pz0 + rng.ri(0, pz1 - pz0)] = WALL_DOOR;
        }
        // Clear the ring corridor: the blockers along each lane, the dividers between
        // this chunk's lanes, and the seam edge between this ring and the neighbour's.
        // Left in, the seam edge narrows the 6 m hall to 2 m with a few doors in it. The
        // runs are left unbroken; walling one cell per chunk cut the longest sightline
        // from 184 m to 50 m for no enclosure gain, and fog closes long runs anyway.
        for (int i = 0; i < CCELLS; i++) {
            for (int w = 0; w < HALL_LO; w++) {                  // low-side lanes
                d.wallW[i][w] = WALL_NONE;
                d.wallN[w][i] = WALL_NONE;
            }
            for (int w = 0; w < HALL_HI; w++) {                  // high-side lanes
                d.wallW[i][CCELLS - 1 - w] = WALL_NONE;
                d.wallN[CCELLS - 1 - w][i] = WALL_NONE;
            }
            for (int w = 1; w < HALL_HI; w++) {                  // between them
                d.wallN[i][CCELLS - w] = WALL_NONE;
                d.wallW[CCELLS - w][i] = WALL_NONE;
            }
            d.wallN[i][0] = WALL_NONE;                           // the seam edges
            d.wallW[0][i] = WALL_NONE;
        }
        while (sp > 0) {
            Rect r = stack[--sp];
            int rw = r.x1 - r.x0 + 1, rh = r.z1 - r.z0 + 1;
            bool canX = rw >= SPLIT && !stripsZ, canZ = rh >= SPLIT && !stripsX;
            if (!canX && !canZ) continue;        // small enough: it is a room
            bool splitX = canX && (!canZ || rw > rh || (rw == rh && (rng.next() & 1)));
            if (sp > 60) continue;
            // Sometimes leave a rect whole, so there are halls: a partition taken all the
            // way down is uniformly small rooms.
            if (rng.f01() < HALL) continue;
            if (splitX) {
                int cut = r.x0 + MINR + rng.ri(0, rw - 2 * MINR);
                for (int z = r.z0; z <= r.z1; z++) roomEdge(d.wallW[cut][z], WALL_SOLID);
                d.wallW[cut][r.z0 + rh / 4] = WALL_DOOR;
                d.wallW[cut][r.z1 - rh / 4] = WALL_DOOR;
                stack[sp++] = { r.x0, r.z0, cut - 1, r.z1 };
                stack[sp++] = { cut, r.z0, r.x1, r.z1 };
            } else {
                int cut = r.z0 + MINR + rng.ri(0, rh - 2 * MINR);
                for (int x = r.x0; x <= r.x1; x++) roomEdge(d.wallN[x][cut], WALL_SOLID);
                d.wallN[r.x0 + rw / 4][cut] = WALL_DOOR;
                d.wallN[r.x1 - rw / 4][cut] = WALL_DOOR;
                stack[sp++] = { r.x0, r.z0, r.x1, cut - 1 };
                stack[sp++] = { r.x0, cut, r.x1, r.z1 };
            }
        }
    }
    // Break the seam corridors with baffles on an axis both neighbours agree on,
    // and pair entrances either side so the rooms become through-routes.
    if (!openChunk && level != 2 && dist != District::Hall) {
        int cutX = 6 + ih(cx, 0, sseed() ^ 0xBAFFu) % 4;
        int cutZ = 6 + ih(0, cz, sseed() ^ 0xBAFFu) % 4;
        for (int t=0; t<CCELLS; ++t) {
            if (t < HALL_LO || t >= CCELLS-HALL_HI) {
                d.wallW[cutX][t] = WALL_SOLID;
                d.wallN[t][cutZ] = WALL_SOLID;
            }
        }
        for (int offset : {-2, 2}) {
            d.wallN[cutX+offset][HALL_LO] = WALL_DOOR;
            d.wallN[cutX+offset][CCELLS-HALL_HI] = WALL_DOOR;
            d.wallW[HALL_LO][cutZ+offset] = WALL_DOOR;
            d.wallW[CCELLS-HALL_HI][cutZ+offset] = WALL_DOOR;
        }
    }
    int np = level == 0 ? 4 + rng.ri(0, 5) : level == 1 ? 10 + rng.ri(0, 8) : 2 + rng.ri(0, 3);
    for (int i = 0; i < np; i++) d.pillar[rng.ri(0, CCELLS - 1)][rng.ri(0, CCELLS - 1)] = 1;
    // A hall's columns are on a grid in world cells, so they line up across
    // chunk seams.
    // On Level 0's 4 m light grid every cell's footprint reaches 0.2 m under
    // a panel's corner, as any pillar's does; there is no column cell clear of
    // one.
    if (dist == District::Hall)
        for (int i = 0; i < CCELLS; i++)
            for (int kk = 0; kk < CCELLS; kk++) {
                int gi = cx * CCELLS + i, gk = cz * CCELLS + kk;
                if (fdiv(gi, HALL_COLUMN) * HALL_COLUMN == gi && fdiv(gk, HALL_COLUMN) * HALL_COLUMN == gk)
                    d.pillar[i][kk] = 1;
            }
    memset(d.prop, 0, sizeof(d.prop));
    memset(d.propRot, 0, sizeof(d.propRot));
    int npr = level == 0 ? 10 + rng.ri(0, 8) : level == 1 ? 9 + rng.ri(0, 8)
            : level == LEVEL_FUN ? 9 + rng.ri(0, 7) : 0;
    // A hall has no rooms to hide in, so it has more cover.
    if (dist == District::Hall) npr += npr / 2;
    for (int i = 0; i < npr; i++) {
        int a = rng.ri(0, CCELLS - 1), b = rng.ri(0, CCELLS - 1);
        if (d.pillar[a][b] || d.prop[a][b]) continue;
        float f = rng.f01();
        if (level == 1)                                                    // warehouse stock
            d.prop[a][b] = f < 0.45f ? PROP_BOXES : f < 0.65f ? PROP_CABINET : f < 0.80f ? PROP_TABLE
                         : f < 0.96f ? PROP_SHELVING : PROP_VENDING;
        else if (level == LEVEL_FUN)                                       // the party
            d.prop[a][b] = f < 0.52f ? PROP_PARTY_TABLE : f < 0.70f ? PROP_BOXES : f < 0.82f ? PROP_COUCH
                         : f < 0.93f ? PROP_TABLE : PROP_VENDING;
        else   // Level 0
            // Level 0 rooms are empty: cartons and fallen ceiling tiles only. The cartons
            // are Level 0's only cover, so keep them common (mapdump's hide-spot density).
            d.prop[a][b] = f < 0.30f ? PROP_BOXES : f < 0.46f ? PROP_FALLEN_TILE : PROP_NONE;
        d.propRot[a][b] = (uint8_t)rng.ri(0, 3);
        // cartons come in neighbouring stacks
        if (d.prop[a][b] == PROP_BOXES && a + 1 < CCELLS && rng.f01() < 0.4f &&
            !d.pillar[a + 1][b] && !d.prop[a + 1][b]) {
            d.prop[a + 1][b] = PROP_BOXES; d.propRot[a + 1][b] = (uint8_t)rng.ri(0, 3);
        }
    }
    if (level == 2) {
        // Level 2, the Poolrooms. A chunk is one grand hall, or the arched cross with
        // each quarter drawn from the room types below. Cells 0 and 15 stay a dry
        // walkway so chunks generated blind of each other always meet; the connectivity
        // pass still punches through anything sealed.
        memset(d.wallN, 0, sizeof(d.wallN));
        memset(d.wallW, 0, sizeof(d.wallW));
        memset(d.pillar, 0, sizeof(d.pillar));
        memset(d.pool, 0, sizeof(d.pool));
        memset(d.elev, 0, sizeof(d.elev));
        auto setPool = [&](int x, int z, int e) { d.pool[x][z] = e < 0; d.elev[x][z] = (int8_t)e; };
        // Stepped basin: a wading shelf, a waist-deep tread, then swimming depth.
        // Pools are exempt from the riser rule, so the treads are what read as a pool
        // edge rather than a pit.
        auto basin = [&](int x0, int z0, int x1, int z1, bool grove, uint32_t h) {
            for (int x = x0; x <= x1; ++x) for (int z = z0; z <= z1; ++z) {
                int edge = std::min({x - x0, z - z0, x1 - x, z1 - z});
                setPool(x, z, edge == 0 ? -6 : edge == 1 ? -12 : -28);
                if (grove && edge >= 2 && ((x - x0) % 3 == 1) && ((z - z0) % 3 == 1)) d.pillar[x][z] = 1;
            }
            if (h % 4 == 0) {   // a tiled island in the deep end, reached by swimming
                int mx = (x0 + x1) / 2, mz = (z0 + z1) / 2;
                setPool(mx, mz, 0); d.pillar[mx][mz] = 0;
            }
        };
        uint32_t ch = ih(cx, cz, sseed() ^ 0x37C0u);
        bool grandHall = ch % 4 == 0 && !(cx == 0 && cz == 0);
        if (grandHall) {
            // A grand hall: one basin under a colonnade.
            basin(1, 1, CCELLS - 2, CCELLS - 2, true, ch >> 3);
        } else {
            // The arched cross. The mesher's arches span cells 3-5 and 11-13; the ends
            // at 0 and 15 stay open so the perimeter walkway is continuous.
            for (int t = 1; t < CCELLS - 1; ++t) {
                bool opening = (t >= 3 && t <= 5) || (t >= 11 && t <= 13);
                if (!opening) d.wallN[t][8] = d.wallW[8][t] = WALL_SOLID;
            }
            for (int qa = 0; qa < 2; ++qa) for (int qb = 0; qb < 2; ++qb) {
                int x0 = qa ? 8 : 1, x1 = qa ? CCELLS - 2 : 7;
                int z0 = qb ? 8 : 1, z1 = qb ? CCELLS - 2 : 7;
                uint32_t qh = ih(cx * 2 + qa, cz * 2 + qb, sseed() ^ 0x37D1u);
                Rng qr(hash64(((uint64_t)qh << 1) ^ 0x5EA5ULL));
                int kind = (int)(qh % 10);   // 0-2 bath, 3-4 tunnels, 5-6 stairs, 7 gallery, 8 islands, 9 tubs
                if (kind <= 2) {
                    basin(x0, z0, x1, z1, qh % 3 == 0, qh >> 5);
                } else if (kind <= 4) {
                    // Flooded tunnels: a braided maze of one-cell corridors, wading depth or
                    // swimming depth.
                    int depth = (qh >> 7) & 1 ? -20 : -6;
                    int w = x1 - x0 + 1, hgt = z1 - z0 + 1;
                    for (int x = x0; x <= x1; ++x) for (int z = z0; z <= z1; ++z) {
                        setPool(x, z, depth);
                        if (x > x0) d.wallW[x][z] = WALL_SOLID;
                        if (z > z0) d.wallN[x][z] = WALL_SOLID;
                    }
                    bool seen[CCELLS][CCELLS] = {};
                    int sx[CCELLS * CCELLS], sz[CCELLS * CCELLS], sp = 0;
                    sx[sp] = x0 + qr.ri(0, w - 1); sz[sp] = z0 + qr.ri(0, hgt - 1);
                    seen[sx[sp]][sz[sp]] = true; ++sp;
                    while (sp) {
                        int x = sx[sp - 1], z = sz[sp - 1];
                        int opts[4], n = 0;
                        if (x > x0 && !seen[x - 1][z]) opts[n++] = 0;
                        if (x < x1 && !seen[x + 1][z]) opts[n++] = 1;
                        if (z > z0 && !seen[x][z - 1]) opts[n++] = 2;
                        if (z < z1 && !seen[x][z + 1]) opts[n++] = 3;
                        if (!n) { --sp; continue; }
                        int o = opts[qr.ri(0, n - 1)];
                        int nx = x + (o == 1) - (o == 0), nz = z + (o == 3) - (o == 2);
                        if (o == 0) d.wallW[x][z] = WALL_NONE;
                        if (o == 1) d.wallW[x + 1][z] = WALL_NONE;
                        if (o == 2) d.wallN[x][z] = WALL_NONE;
                        if (o == 3) d.wallN[x][z + 1] = WALL_NONE;
                        seen[nx][nz] = true; sx[sp] = nx; sz[sp] = nz; ++sp;
                    }
                    // Braid: knock out some dead ends so the tunnels loop.
                    for (int x = x0; x <= x1; ++x) for (int z = z0; z <= z1; ++z) {
                        if (qr.f01() > 0.22f) continue;
                        if (x > x0 && qr.f01() < 0.5f) d.wallW[x][z] = WALL_NONE;
                        else if (z > z0) d.wallN[x][z] = WALL_NONE;
                    }
                } else if (kind <= 6) {
                    // A broad staircase descending into deep water, 0.4 m treads.
                    int dir = (int)((qh >> 9) & 3);
                    for (int x = x0; x <= x1; ++x) for (int z = z0; z <= z1; ++z) {
                        int step = dir == 0 ? x - x0 : dir == 1 ? x1 - x : dir == 2 ? z - z0 : z1 - z;
                        setPool(x, z, -4 * std::min(step + 1, 7));
                    }
                    // flanking walls
                    for (int t = 0; t <= 6; ++t) {
                        if (t == 0 || t == 6) continue;
                        if (dir <= 1) { d.wallN[x0 + t][z0 + 1] = WALL_SOLID; d.wallN[x0 + t][z1] = WALL_SOLID; }
                        else          { d.wallW[x0 + 1][z0 + t] = WALL_SOLID; d.wallW[x1][z0 + t] = WALL_SOLID; }
                    }
                } else if (kind == 7) {
                    // A dry gallery: two rows of wall, pillars, and a small deep pool in
                    // the middle. The rows were windows, drawn as glowing panes that
                    // read as white squares on the tile; the Poolrooms have none now.
                    for (int x = x0 + 2; x <= x1 - 2; ++x) for (int z = z0 + 2; z <= z1 - 2; ++z)
                        setPool(x, z, (x == x0 + 2 || x == x1 - 2 || z == z0 + 2 || z == z1 - 2) ? -6 : -18);
                    bool alongX = (qh >> 11) & 1;
                    for (int t = 0; t < 7; ++t) {
                        if (t == 3) continue;   // a gap mid-run to walk through
                        if (alongX) { d.wallN[x0 + t][z0 + 1] = WALL_SOLID; d.wallN[x0 + t][z1] = WALL_SOLID; }
                        else        { d.wallW[x0 + 1][z0 + t] = WALL_SOLID; d.wallW[x1][z0 + t] = WALL_SOLID; }
                    }
                    d.pillar[x0 + 1][z0 + 1] = d.pillar[x1 - 1][z0 + 1] = 1;
                    d.pillar[x0 + 1][z1 - 1] = d.pillar[x1 - 1][z1 - 1] = 1;
                } else if (kind == 8) {
                    // Stepping stones: dry platforms in deep water.
                    for (int x = x0; x <= x1; ++x) for (int z = z0; z <= z1; ++z) {
                        bool stone = ((x - x0) % 2 == 0 && (z - z0) % 2 == 0 && qr.f01() < 0.55f);
                        setPool(x, z, stone ? 0 : -24);
                    }
                } else {
                    // Private baths: small tiled rooms, each with a deep tub.
                    int mx = x0 + 3, mz = z0 + 3;
                    for (int t = x0; t <= x1; ++t) if (t != x0 + 1 && t != x1 - 1) d.wallN[t][mz] = WALL_SOLID;
                    for (int t = z0; t <= z1; ++t) if (t != z0 + 1 && t != z1 - 1) d.wallW[mx][t] = WALL_SOLID;
                    int tubs[4][2] = { { x0 + 1, z0 + 1 }, { x1 - 1, z0 + 1 }, { x0 + 1, z1 - 1 }, { x1 - 1, z1 - 1 } };
                    for (auto &tb : tubs) {
                        int tx = tb[0], tz = tb[1];
                        setPool(tx, tz, -16);
                        int ox = tx < mx ? tx + 1 : tx - 1;
                        setPool(ox, tz, -16);
                    }
                }
            }
        }
    }
    if (level == CASINO) furnishCasino(d, ih(cx, cz, sseed() ^ 0xCA51u), rng);
    if (level == MOTION) furnishMotion(d, cx, cz, rng);
    if (level == THEATER) {
        clearPatch(d);
        // The edge between two neighbouring cells.
        auto edge = [&](int ax, int az, int bx, int bz) -> uint8_t & {
            if (bz == az - 1) return d.wallN[ax][az];
            if (bz == az + 1) return d.wallN[ax][bz];
            if (bx == ax - 1) return d.wallW[ax][az];
            return d.wallW[bx][az];
        };
        uint32_t ah = ih(cx, cz, sseed() ^ 0xC1E7u);
        bool lobby = (cx == 0 && cz == 0) || ah % AUD_LOBBY_RATE == 0;
        if (!lobby) {
            // An auditorium. Its outer wall is solid with four doors onto the
            // corridor, two in the back wall and one at each end of the back
            // cross aisle. The storeys pass below protects it.
            const int dir = (int)((ah >> 4) & 3), m = AUD_N - 1;
            d.audDir = (int8_t)dir;
            for (int t = 0; t < AUD_N; t++) {
                int ax, az, bx, bz;
                const int sides[4][4] = { { t, 0, t, -1 }, { t, m, t, m + 1 }, { 0, t, -1, t }, { m, t, m + 1, t } };
                for (const auto &sd : sides) {
                    audCell(dir, sd[0], sd[1], ax, az);
                    audCell(dir, sd[2], sd[3], bx, bz);
                    edge(ax, az, bx, bz) = WALL_SOLID;
                }
            }
            const int doors[4][4] = { { 2, m, 2, m + 1 }, { m - 2, m, m - 2, m + 1 }, { 0, m, -1, m }, { m, m, m + 1, m } };
            for (const auto &dr : doors) {
                int ax, az, bx, bz;
                audCell(dir, dr[0], dr[1], ax, az);
                audCell(dir, dr[2], dr[3], bx, bz);
                edge(ax, az, bx, bz) = WALL_DOOR;
            }
            for (int u = 1; u < m; u++) {
                int ax, az, bx, bz;
                audCell(dir, u, AUD_BACKSTAGE - 1, ax, az);
                audCell(dir, u, AUD_BACKSTAGE, bx, bz);
                edge(ax, az, bx, bz) = WALL_SOLID;
            }
            for (int u = 0; u < AUD_N; u++) for (int v = 0; v < AUD_N; v++) {
                int x, z;
                audCell(dir, u, v, x, z);
                d.elev[x][z] = (int8_t)audElev(v);
                bool aisle = u == 0 || u == AUD_N / 2 || u == m;
                if (!aisle && v >= AUD_ROW0 && v <= AUD_ROW1) {
                    d.prop[x][z] = PROP_SEATS;
                    d.propRot[x][z] = audFacing(dir);
                }
            }
            stockBackstage(d, dir, rng);
        } else {
            furnishLobby(d, rng);
        }
    }
    if (level == 0 || level == 1) {   // sunken lounges (L0) / loading docks (L1), never under walls
        for (int i = 1; i < CCELLS - 1; i++) for (int kk = 1; kk < CCELLS - 1; kk++) {
            if (d.pillar[i][kk]) continue;
            if (d.wallN[i][kk] || d.wallW[i][kk] || d.wallN[i][kk + 1] || d.wallW[i + 1][kk]) continue;
            float gxc = (float)(cx * CCELLS + i), gzc = (float)(cz * CCELLS + kk);
            if (fbm2(gxc * 0.09f, gzc * 0.09f, sseed() ^ (level == 0 ? 0x51ABu : 0xD0CCu), 3) > 0.60f)
                d.elev[i][kk] = level == 0 ? -5 : 6;
            if (level == 1 && d.elev[i][kk] == 6 &&   // some docks carry a second tier
                fbm2(gxc * 0.09f, gzc * 0.09f, sseed() ^ 0xD0CCu, 3) > 0.655f) d.elev[i][kk] = 12;
        }
        // Level 0's rare atria: the floor falls in terraces of 0.5 m per ring, down
        // to 2.5 m below the office.
        if (level == 0) {
            for (int i = 1; i < CCELLS - 1; i++) for (int kk = 1; kk < CCELLS - 1; kk++) {
                if (d.pillar[i][kk]) continue;
                if (d.wallN[i][kk] || d.wallW[i][kk] || d.wallN[i][kk + 1] || d.wallW[i + 1][kk]) continue;
                float gxc = (float)(cx * CCELLS + i), gzc = (float)(cz * CCELLS + kk);
                float n = fbm2(gxc * 0.042f, gzc * 0.042f, sseed() ^ 0xA7B1u, 3);
                if (n <= 0.615f) continue;
                int ring = 1 + (int)((n - 0.615f) / 0.028f);   // deeper toward the middle
                d.elev[i][kk] = (int8_t)(-5 * std::min(ring, 5));
            }
        }
    }
    // ---- storeys. Stamped after rooms, furniture and sunken floors and before
    // the connectivity flood, so the flood routes round them. Their edges are
    // marked in d.prot, and every later pass (door thinning, the locked door, the
    // noclip exits) leaves protected edges alone, or the storeys disagree about a
    // stairwell wall.
    d.nfeat = 0;
    memset(d.vflag, 0, sizeof(d.vflag));
    memset(d.vfeat, -1, sizeof(d.vfeat));
    memset(d.prot, 0, sizeof(d.prot));
    {
        VertFeat fs[2];
        int nf = featuresFor(cx, cz, qs, fs, 2);
        for (int q = 0; q < nf; q++) stampFeature(d, fs[q], cx, cz);
    }
    // An auditorium's outer wall is protected too, so the passes below put no
    // doorway, lock or exit in it: a door at the front of the room would open
    // 3 m above its floor. Marked here, after prot is cleared above.
    // The screen wall is protected for the same reason: a doorway in it would
    // open through the screen.
    if (d.audDir >= 0) {
        const int m = AUD_N - 1;
        for (int t = 0; t < AUD_N; t++) {
            const int sides[4][4] = { { t, 0, t, -1 }, { t, m, t, m + 1 }, { 0, t, -1, t }, { m, t, m + 1, t } };
            const int screenWall[4] = { t, AUD_BACKSTAGE - 1, t, AUD_BACKSTAGE };
            for (const auto &sd : sides) protectEdge(d, sd);
            if (t > 0 && t < m) protectEdge(d, screenWall);
        }
    }
    // Level 94: every cell outside a house is open to the sky. Marked here,
    // after vflag is cleared above.
    // On storey 1 the rest is a hole down to the ground.
    if (level == MOTION) {
        bool house[CCELLS][CCELLS] = {};
        for (int q = 0; q < 4; q++) {
            MotionHouse hs;
            if (!motionHouse(cx, cz, q, hs) || (qs != 0 && hs.storeys != 2)) continue;
            for (int i = hs.i0; i <= hs.i1; i++) for (int kk = hs.k0; kk <= hs.k1; kk++) house[i][kk] = true;
        }
        const uint8_t sky = qs == 0 ? VF_OPENUP : (VF_OPENUP | VF_HOLE | VF_NOWALK);
        for (int i = 0; i < CCELLS; i++) for (int kk = 0; kk < CCELLS; kk++) if (!house[i][kk]) d.vflag[i][kk] |= sky;
    }
    // ---- the Manila Room. Stamped before the connectivity flood so the flood
    // sees it, and again at the end so door thinning, the locked door and the exit
    // cannot move its four doors.
    d.manila = manilaChunk(cx, cz, qs);
    auto stampManila = [&]() {
        // Solid all round, one doorway in each side.
        for (int t = MANILA_LO; t <= MANILA_HI; t++) {
            d.wallN[t][MANILA_LO] = d.wallN[t][MANILA_HI + 1] = WALL_SOLID;
            d.wallW[MANILA_LO][t] = d.wallW[MANILA_HI + 1][t] = WALL_SOLID;
        }
        d.wallN[7][MANILA_LO] = d.wallN[8][MANILA_HI + 1] = WALL_DOOR;
        d.wallW[MANILA_LO][8] = d.wallW[MANILA_HI + 1][7] = WALL_DOOR;
    };
    if (d.manila) {
        // A cleared margin round it, so every door opens onto floor.
        for (int i = MANILA_LO - 2; i <= MANILA_HI + 2; i++)
            for (int kk = MANILA_LO - 2; kk <= MANILA_HI + 2; kk++) {
                d.pillar[i][kk] = 0; d.prop[i][kk] = PROP_NONE; d.elev[i][kk] = 0;
                if (kk > MANILA_LO - 2) d.wallN[i][kk] = WALL_NONE;
                if (i > MANILA_LO - 2) d.wallW[i][kk] = WALL_NONE;
            }
        stampManila();
        d.prop[7][7] = PROP_MANILA_TABLE; d.propRot[7][7] = 0;
    }
    // ---- connectivity. The passes above cannot see each other: a segment can
    // cut a room in two, and a prop in a doorway strands what is behind it. Flood
    // the finished chunk once and punch a doorway across any edge that still has
    // two regions either side. Without it, independent passes left about a thousand
    // sealed pockets in a 129-cell sample.
    {
        const int N = CCELLS * CCELLS;
        int parent[N];
        for (int i = 0; i < N; i++) parent[i] = i;
        auto find = [&](int a) { while (parent[a] != a) { parent[a] = parent[parent[a]]; a = parent[a]; } return a; };
        auto join = [&](int a, int b) { a = find(a); b = find(b); if (a == b) return false; parent[a] = b; return true; };
        // Pillar, prop and off-graph cells are not part of the floor graph (canStep).
        auto solidCell = [&](int x, int z) { return d.pillar[x][z] != 0 || d.prop[x][z] != PROP_NONE ||
                                                (d.vflag[x][z] & VF_NOWALK) != 0; };
        auto cellId = [](int x, int z) { return x * CCELLS + z; };
        for (int x = 0; x < CCELLS; x++) for (int z = 0; z < CCELLS; z++) {
            if (solidCell(x, z)) continue;
            if (z > 0 && !solidCell(x, z - 1) && !blocksEdge(d.wallN[x][z])) join(cellId(x, z), cellId(x, z - 1));
            if (x > 0 && !solidCell(x - 1, z) && !blocksEdge(d.wallW[x][z])) join(cellId(x, z), cellId(x - 1, z));
        }
        for (int x = 0; x < CCELLS; x++) for (int z = 0; z < CCELLS; z++) {
            if (solidCell(x, z)) continue;
            // Never through a protected edge: a stairwell wall is the storey above's
            // wall too.
            if (z > 0 && !solidCell(x, z - 1) && !(d.prot[x][z] & 1) &&
                join(cellId(x, z), cellId(x, z - 1))) d.wallN[x][z] = WALL_DOOR;
            if (x > 0 && !solidCell(x - 1, z) && !(d.prot[x][z] & 2) &&
                join(cellId(x, z), cellId(x - 1, z))) d.wallW[x][z] = WALL_DOOR;
        }
        // The chunk owns the wall lines along its west and north seams and the
        // neighbours own the other two, so opening doors in these two opens all four.
        for (int side = 0; side < 2; side++) {
            int opened = 0;
            for (int t = 0; t < CCELLS && opened < 3; t++) {
                int i = (t * 7 + (int)rng.ri(0, CCELLS - 1)) % CCELLS;
                uint8_t &e = side ? d.wallW[0][i] : d.wallN[i][0];
                if (side ? solidCell(0, i) : solidCell(i, 0)) continue;
                if (!blocksEdge(e)) { opened++; continue; }
                e = WALL_DOOR;
                opened++;
            }
        }
    }
    // ---- door thinning. Three passes punch doorways blind of each other and
    // leave openings side by side, with 0.7 m piers between them. Close one of each
    // adjacent pair where the floor stays connected, or move it along the same wall
    // line; never remove a room's only way in.
    {
        auto solidCell = [&](int x, int z) { return d.pillar[x][z] != 0 || d.prop[x][z] != PROP_NONE ||
                                                (d.vflag[x][z] & VF_NOWALK) != 0; };
        // Is there still a route between the two cells of an edge? Closing one edge
        // splits the floor into at most two pieces, and does so exactly when its own two
        // cells end up apart. Counting cells reached from one flood is not equivalent:
        // with the floor already in two pieces, closures in the other piece look free
        // (that version stranded 24 cells).
        auto joined = [&](int ax, int az, int bx, int bz) {
            bool seen[CCELLS][CCELLS] = {};
            int qx[CCELLS * CCELLS], qz[CCELLS * CCELLS], head = 0, tail = 0;
            qx[tail] = ax; qz[tail] = az; tail++; seen[ax][az] = true;
            while (head < tail) {
                int x = qx[head], z = qz[head]; head++;
                if (x == bx && z == bz) return true;
                const int dxs[4] = { 0, 0, -1, 1 }, dzs[4] = { -1, 1, 0, 0 };
                for (int e = 0; e < 4; e++) {
                    int nx = x + dxs[e], nz = z + dzs[e];
                    if (nx < 0 || nz < 0 || nx >= CCELLS || nz >= CCELLS) continue;
                    if (seen[nx][nz] || solidCell(nx, nz)) continue;
                    uint8_t edge = e == 0 ? d.wallN[x][z] : e == 1 ? d.wallN[x][z + 1]
                                 : e == 2 ? d.wallW[x][z] : d.wallW[x + 1][z];
                    if (blocksEdge(edge)) continue;
                    // The riser rule canStep enforces, pools exempt on both sides.
                    if (!d.pool[x][z] && !d.pool[nx][nz] &&
                        abs((int)d.elev[nx][nz] - (int)d.elev[x][z]) > MAX_STEP_UNITS) continue;
                    seen[nx][nz] = true; qx[tail] = nx; qz[tail] = nz; tail++;
                }
            }
            return false;
        };
        // Never a seam edge (k == 0 north, i == 0 west): it is shared with a chunk
        // generated blind of this one. A door that cannot close because its room needs
        // it moves to the nearest blank wall on the same line, if the room stays
        // reachable.
        auto tidyLine = [&](auto edgeAt, auto protAt, auto sideA, auto sideB, int n) {
            for (int t = 1; t < n; t++) {
                if (edgeAt(t) != WALL_DOOR || edgeAt(t - 1) != WALL_DOOR) continue;
                if (protAt(t)) continue;                     // a feature's door stays where it was stamped
                int ax, az, bx, bz;
                sideA(t, ax, az); sideB(t, bx, bz);
                if (solidCell(ax, az) || solidCell(bx, bz)) continue;
                edgeAt(t) = WALL_SOLID;
                if (joined(ax, az, bx, bz)) continue;        // spare: the wall is better without it
                bool moved = false;
                for (int off = 2; off < n && !moved; off++)
                    for (int sgn = -1; sgn <= 1 && !moved; sgn += 2) {
                        int u = t + sgn * off;
                        if (u < 0 || u >= n) continue;
                        if (edgeAt(u) != WALL_SOLID || protAt(u)) continue;   // only into blank wall
                        // and not next to another door
                        if ((u > 0 && edgeAt(u - 1) == WALL_DOOR) ||
                            (u + 1 < n && edgeAt(u + 1) == WALL_DOOR)) continue;
                        int cx2, cz2, dx2, dz2;
                        sideA(u, cx2, cz2); sideB(u, dx2, dz2);
                        if (solidCell(cx2, cz2) || solidCell(dx2, dz2)) continue;
                        edgeAt(u) = WALL_DOOR;
                        if (joined(ax, az, bx, bz)) moved = true;
                        else edgeAt(u) = WALL_SOLID;
                    }
                if (!moved) edgeAt(t) = WALL_DOOR;           // nowhere better; leave it alone
            }
        };
        for (int kk = 1; kk < CCELLS; kk++)
            tidyLine([&](int t) -> uint8_t & { return d.wallN[t][kk]; },
                     [&](int t) { return (d.prot[t][kk] & 1) != 0; },
                     [&](int t, int &x, int &z) { x = t; z = kk; },
                     [&](int t, int &x, int &z) { x = t; z = kk - 1; }, CCELLS);
        for (int i = 1; i < CCELLS; i++)
            tidyLine([&](int t) -> uint8_t & { return d.wallW[i][t]; },
                     [&](int t) { return (d.prot[i][t] & 2) != 0; },
                     [&](int t, int &x, int &z) { x = i;     z = t; },
                     [&](int t, int &x, int &z) { x = i - 1; z = t; }, CCELLS);
    }
    // ---- the locked door. About a third of chunks lock one interior doorway and
    // leave its key within 6 cells. The key goes on the side already reachable, which
    // only the flood can tell, so both are stored in the chunk. A lock may strand at
    // most CLOSET_MAX cells (a closet) or nothing (a shortcut).
    // Level 94 has none: a house locked at nightfall is a trap.
    if (level != 2 && level != MOTION && (hash64(k ^ 0x10CCEDULL ^ (uint64_t)sseed()
                ^ ((uint64_t)visit * 0x9E3779B97F4A7C15ULL)) % 3) == 0) {
        auto solidCell = [&](int x, int z) { return d.pillar[x][z] != 0 || d.prop[x][z] != PROP_NONE ||
                                                (d.vflag[x][z] & VF_NOWALK) != 0; };
        // Cells reachable from (sx,sz) with the walls as they stand.
        auto flood = [&](int sx, int sz, bool (&seen)[CCELLS][CCELLS]) {
            memset(seen, 0, sizeof(seen));
            int qx[CCELLS * CCELLS], qz[CCELLS * CCELLS], head = 0, tail = 0, n = 0;
            qx[tail] = sx; qz[tail] = sz; tail++; seen[sx][sz] = true;
            while (head < tail) {
                int x = qx[head], z = qz[head]; head++; n++;
                const int dxs[4] = { 0, 0, -1, 1 }, dzs[4] = { -1, 1, 0, 0 };
                for (int e = 0; e < 4; e++) {
                    int nx = x + dxs[e], nz = z + dzs[e];
                    if (nx < 0 || nz < 0 || nx >= CCELLS || nz >= CCELLS) continue;
                    if (seen[nx][nz] || solidCell(nx, nz)) continue;
                    uint8_t edge = e == 0 ? d.wallN[x][z] : e == 1 ? d.wallN[x][z + 1]
                                 : e == 2 ? d.wallW[x][z] : d.wallW[x + 1][z];
                    if (blocksEdge(edge)) continue;
                    if (!d.pool[x][z] && !d.pool[nx][nz] &&
                        abs((int)d.elev[nx][nz] - (int)d.elev[x][z]) > MAX_STEP_UNITS) continue;
                    seen[nx][nz] = true; qx[tail] = nx; qz[tail] = nz; tail++;
                }
            }
            return n;
        };
        const int CLOSET_MAX = 12;               // cells a locked door may shut off
        // Interior doorways only: a door locked on a seam is a wall the neighbour
        // does not know about.
        int bi[128], bk[128], bw[128], nb = 0;
        for (int x = 1; x < CCELLS && nb < 128; x++)
            for (int z = 1; z < CCELLS && nb < 128; z++) {
                // Never a stairwell's door: locked from above, it traps a wanderer coming
                // up with the key on the other side.
                if (d.wallN[x][z] == WALL_DOOR && !(d.prot[x][z] & 1) && !solidCell(x, z) && !solidCell(x, z - 1)) {
                    bi[nb] = x; bk[nb] = z; bw[nb] = 0; nb++;
                }
                if (nb < 128 && d.wallW[x][z] == WALL_DOOR && !(d.prot[x][z] & 2) && !solidCell(x, z) && !solidCell(x - 1, z)) {
                    bi[nb] = x; bk[nb] = z; bw[nb] = 1; nb++;
                }
            }
        for (int attempt = 0; attempt < 12 && nb > 0 && d.lockI < 0; attempt++) {
            int c = rng.ri(0, nb - 1);
            int x = bi[c], z = bk[c], west = bw[c];
            // The Manila Room's doors are never locked.
            if (d.manila && x >= MANILA_LO && x <= MANILA_HI + 1 && z >= MANILA_LO && z <= MANILA_HI + 1) continue;
            int ax = x, az = z, bx2 = west ? x - 1 : x, bz2 = west ? z : z - 1;
            uint8_t &e = west ? d.wallW[x][z] : d.wallN[x][z];
            e = WALL_LOCKED;
            bool seenA[CCELLS][CCELLS], seenB[CCELLS][CCELLS];
            int na = flood(ax, az, seenA);
            if (seenA[bx2][bz2]) {
                // Not a bridge: a shortcut, and the key can go on either side.
                d.lockI = (int8_t)x; d.lockK = (int8_t)z; d.lockWest = (uint8_t)west;
            } else {
                int nbb = flood(bx2, bz2, seenB);
                // Lock only if one side is a closet; the key goes on the other.
                bool aCloset = na <= CLOSET_MAX, bCloset = nbb <= CLOSET_MAX;
                if (!aCloset && !bCloset) { e = WALL_DOOR; continue; }
                d.lockI = (int8_t)x; d.lockK = (int8_t)z; d.lockWest = (uint8_t)west;
                // the open side is the one that is not the closet
                if (aCloset) memcpy(seenA, seenB, sizeof(seenA));
            }
            // The key: the nearest empty dry cell on the open side, within 6 cells.
            int best = 1 << 30;
            for (int qx2 = 0; qx2 < CCELLS; qx2++)
                for (int qz2 = 0; qz2 < CCELLS; qz2++) {
                    if (!seenA[qx2][qz2] || solidCell(qx2, qz2) || d.pool[qx2][qz2]) continue;
                    int dd = (qx2 - x) * (qx2 - x) + (qz2 - z) * (qz2 - z);
                    if (dd == 0 || dd >= best || dd > 36) continue;   // within 6 cells
                    best = dd; d.keyI = (int8_t)qx2; d.keyK = (int8_t)qz2;
                }
            if (d.keyI < 0) { e = WALL_DOOR; d.lockI = d.lockK = -1; }   // no room for the key
        }
    }
    // Rarely, an exit carved into a wall run. Never in a protected wall: those
    // run through two storeys, and a noclip wall on one would be solid on the
    // next.
    // The theater's auditorium walls are protected, so only its lobbies can
    // take an exit: it tries four times as often.
    // Level 94's walls are few, so it tries twice as often, and puts the exit
    // in a house's back wall where it can: the window opposite the door.
    // Level 94's upper floors have none.
    if ((level != MOTION || qs == 0) &&
        hash64(k ^ 0xE717ULL ^ (uint64_t)sseed()) % (exitTest ? 1 : level == THEATER ? 4 : level == MOTION ? 8 : 16) == 0) {
        bool placed = false;
        for (int q = 0; q < 4 && !placed; q++) {
            MotionHouse hs;
            if (!motionHouse(cx, cz, q, hs)) continue;
            const int mi = (hs.i0 + hs.i1 + 1) / 2, mk = (hs.k0 + hs.k1 + 1) / 2;
            const int back = (hs.door + 2) & 3;
            const int ei = back == 1 ? hs.i1 + 1 : back == 3 ? hs.i0 : mi;
            const int ek = back == 0 ? hs.k0 : back == 2 ? hs.k1 + 1 : mk;
            const bool west = back == 1 || back == 3;
            (west ? d.wallW : d.wallN)[ei][ek] = WALL_EXIT;
            const int oi = west ? ei - 1 : ei, ok = west ? ek : ek - 1;   // the cells either side
            d.prop[ei][ek] = d.prop[oi][ok] = PROP_NONE;
            placed = true;
        }
        for (int i = 1; i < CCELLS - 1 && !placed; i++)
            for (int kk = 1; kk < CCELLS && !placed; kk++)
                if (d.wallN[i][kk] == WALL_SOLID && d.wallN[i - 1][kk] == WALL_SOLID &&
                    d.wallN[i + 1][kk] == WALL_SOLID && !(d.prot[i][kk] & 1)) {
                    d.wallN[i][kk] = WALL_EXIT; placed = true;
                    d.pillar[i][kk]=d.pillar[i][kk-1]=0;
                    d.prop[i][kk]=d.prop[i][kk-1]=PROP_NONE;
                }
        for (int i = 1; i < CCELLS && !placed; i++)
            for (int kk = 1; kk < CCELLS - 1 && !placed; kk++)
                if (d.wallW[i][kk] == WALL_SOLID && d.wallW[i][kk - 1] == WALL_SOLID &&
                    d.wallW[i][kk + 1] == WALL_SOLID && !(d.prot[i][kk] & 2)) {
                    d.wallW[i][kk] = WALL_EXIT; placed = true;
                    d.pillar[i][kk]=d.pillar[i-1][kk]=0;
                    d.prop[i][kk]=d.prop[i-1][kk]=PROP_NONE;
                }
    }
    if (d.manila) stampManila();   // again, so later passes cannot move its doors
    // Vending machines stand with their backs to a solid wall and open floor in
    // front. Try the four turns starting from the dealt one, so the choice is a pure
    // function of the chunk; edges the neighbouring chunk owns are unknown and count
    // as open in front, never as a wall behind. This runs after every pass that
    // changes an edge. A machine with no wall keeps its turn, mid-cell.
    for (int i = 0; i < CCELLS; i++) for (int kk = 0; kk < CCELLS; kk++) {
        if (d.prop[i][kk] != PROP_VENDING) continue;
        int gi = cx * CCELLS + i, gk = cz * CCELLS + kk;
        // north, east, south, west edges of the cell; -1 where not this chunk's
        int edge[4] = { d.wallN[i][kk], i + 1 < CCELLS ? d.wallW[i + 1][kk] : -1,
                        kk + 1 < CCELLS ? d.wallN[i][kk + 1] : -1, d.wallW[i][kk] };
        bool lift[4] = { level == 1 && liftHash(gi, gk, sseed()), false,
                         level == 1 && liftHash(gi, gk + 1, sseed()), false };
        // turn r faces -z, +x, +z, -x (the mesher's local -z is the front)
        const int FRONT[4] = { 0, 1, 2, 3 }, BACK[4] = { 2, 3, 0, 1 };
        int r0 = d.propRot[i][kk] & 3;
        for (int t = 0; t < 4; t++) {
            int r = (r0 + t) & 3;
            if (edge[BACK[r]] != WALL_SOLID || lift[BACK[r]] || edge[FRONT[r]] == WALL_SOLID) continue;
            d.propRot[i][kk] = (uint8_t)(r | PROP_AGAINST_WALL);
            break;
        }
    }
    if (level == 2) {
        // Level 2 has no door frames: its doorways are plain gaps.
        for (int i = 0; i < CCELLS; i++) for (int kk = 0; kk < CCELLS; kk++) {
            if (d.wallN[i][kk] == WALL_DOOR) d.wallN[i][kk] = WALL_NONE;
            if (d.wallW[i][kk] == WALL_DOOR) d.wallW[i][kk] = WALL_NONE;
        }
    }
    // Level 94's hills and houses are a function of position alone; clearing
    // a patch would leave a pit in a valley and half a house.
    if (cx == 0 && cz == 0 && level != 2 && level != MOTION && qs == 0) {   // clear spawn room (you wake on storey 0)
        for (int i = 5; i <= 10; i++) for (int kk = 5; kk <= 10; kk++) {
            d.wallN[i][kk] = d.wallW[i][kk] = d.pillar[i][kk] = d.prop[i][kk] = d.pool[i][kk] = 0;
            d.elev[i][kk] = 0;
        }
        if (exitTest) { d.wallN[6][11] = WALL_SOLID; d.wallN[7][11] = WALL_EXIT; d.wallN[8][11] = WALL_SOLID; }
    }

    if (level==2 && cx==0 && cz==0) {
        // The Level 2 arrival is a dry landing facing the baths.
        for (int i=7;i<=9;++i) for (int z=7;z<=9;++z) {
            d.pool[i][z]=0;d.elev[i][z]=0;
            d.wallN[i][z]=d.wallW[i][z]=WALL_NONE;
        }
    }

    // No walkable edge may be taller than MAX_STEP, or a sunken lounge becomes a
    // pit with no way out. Each pass pulls any cell that overhangs its most
    // moderate neighbour back toward it, leaving plateau interiors at depth and
    // turning the boundary ring into a step.
    //
    // Runs last, after the spawn-room clear, which leaves faces of its own. Moves
    // only toward zero, so it terminates; the chunk's border ring is elev 0, so seams
    // are flat and no pass reads the neighbouring chunk.
    // The theater's floors are stepped by construction, and its auditorium
    // floors sit 3 m below the corridor on the far side of a wall, which this
    // pass would read as a pit.
    for (int pass = 0; level != 2 && level != THEATER && pass < 10; pass++) {
        bool changed = false;
        for (int i = 1; i < CCELLS - 1; i++) for (int kk = 1; kk < CCELLS - 1; kk++) {
            int e = d.elev[i][kk];
            if (e == 0) continue;
            int nb[4] = { d.elev[i - 1][kk], d.elev[i + 1][kk],
                          d.elev[i][kk - 1], d.elev[i][kk + 1] };
            if (e > 0) {   // a rise: no higher than one step above its lowest neighbour
                int lo = nb[0];
                for (int q = 1; q < 4; q++) lo = std::min(lo, nb[q]);
                if (e > lo + MAX_STEP_UNITS) { d.elev[i][kk] = (int8_t)(lo + MAX_STEP_UNITS); changed = true; }
            } else {       // a drop: no lower than one step below its highest neighbour
                int hi = nb[0];
                for (int q = 1; q < 4; q++) hi = std::max(hi, nb[q]);
                if (e < hi - MAX_STEP_UNITS) { d.elev[i][kk] = (int8_t)(hi - MAX_STEP_UNITS); changed = true; }
            }
        }
        if (!changed) break;
    }
}

// Walls read through the overlays first: `shifted` edges are solid, and
// unlocked doors are doorways. Collision, pathfinding, line of sight, the
// occupancy grid and the mesher all come through these two, so they agree with
// each other.
uint8_t World::wallNVal(int ci, int ck) {
    if (!shifted.empty() && shifted.count(edgeKey(ci, ck, false))) return WALL_SOLID;
    if (!placedExits.empty() && placedExits.count(edgeKey(ci, ck, false))) return WALL_EXIT;
    int cx = fdiv(ci, CCELLS), cz = fdiv(ck, CCELLS);
    uint8_t v = data(cx, cz).wallN[ci - cx * CCELLS][ck - cz * CCELLS];
    if (v == WALL_LOCKED && !unlockedDoors.empty() &&
        unlockedDoors.count(edgeKey(ci, ck, false))) v = WALL_DOOR;
    if (v == WALL_DOOR && !shutDoors.empty() && shutDoors.count(edgeKey(ci, ck, false)))
        return playerLocked(ci, ck, false) ? WALL_LOCKED : WALL_SHUT;
    return v;
}
uint8_t World::wallWVal(int ci, int ck) {
    if (!shifted.empty() && shifted.count(edgeKey(ci, ck, true))) return WALL_SOLID;
    if (!placedExits.empty() && placedExits.count(edgeKey(ci, ck, true))) return WALL_EXIT;
    int cx = fdiv(ci, CCELLS), cz = fdiv(ck, CCELLS);
    uint8_t v = data(cx, cz).wallW[ci - cx * CCELLS][ck - cz * CCELLS];
    if (v == WALL_LOCKED && !unlockedDoors.empty() &&
        unlockedDoors.count(edgeKey(ci, ck, true))) v = WALL_DOOR;
    if (v == WALL_DOOR && !shutDoors.empty() && shutDoors.count(edgeKey(ci, ck, true)))
        return playerLocked(ci, ck, true) ? WALL_LOCKED : WALL_SHUT;
    return v;
}

// A key lies in at most one cell per chunk, on the reachable side of that
// chunk's locked door, and is gone once that door is open.
bool World::audAt(int ci, int ck, int &u, int &v) {
    if (level != THEATER) return false;
    int cx = fdiv(ci, CCELLS), cz = fdiv(ck, CCELLS);
    const ChunkData &d = data(cx, cz);
    if (d.audDir < 0) return false;
    audUV(d.audDir, ci - cx * CCELLS, ck - cz * CCELLS, u, v);
    return u >= 0 && u < AUD_N && v >= 0 && v < AUD_N;
}

TableGame World::tableGame(int ci, int ck) {
    if (level != CASINO || propAt(ci, ck) != PROP_CARD_TABLE) return TableGame::None;
    switch (ih(ci, ck, sseed() ^ 0x7AB1Eu) % 3) {
    case 0: return TableGame::Blackjack;
    case 1: return TableGame::Poker;
    default: return TableGame::Roulette;
    }
}

bool World::snackAt(int ci, int ck) {
    return level == THEATER && propAt(ci, ck) == PROP_VENDING && ih(ci, ck, sseed() ^ 0x5AC1u) % 3 != 0;
}

bool World::poolDrain(int ci, int ck) {
    if (level != 2 || !poolAt(ci, ck) || pillarAt(ci, ck) || floorY(ci, ck) > DRAIN_DEPTH + 0.01f) return false;
    auto picked = [&](int a, int b) { return ih(a, b, sseed() ^ 0xD4A1u) % DRAIN_RATE == 0; };
    // Not beside another: two pulls would add up to more than one can swim out of.
    return picked(ci, ck) && !picked(ci - 1, ck) && !picked(ci, ck - 1) && !picked(ci - 1, ck - 1)
        && !picked(ci + 1, ck - 1);
}

// Two wave trains: a checker of hills and valleys, and a ridge on the
// diagonal. Their slope is at most 0.3 * MOTION_WAVE_A + 0.2 * MOTION_WAVE_B
// of the field per cell, so with the plateau and MOTION_VALLEY it is under
// 2.8 units per cell (0.14 m a metre), and rounding keeps a step within
// MAX_STEP_UNITS. The waves are 70 and 100 cells long: rolling hills 4 m deep.
// Both read the bare seed, not sseed(): the hills and houses are the same on
// every storey, so a house's upper floor sits on its ground floor.
float World::motionHeight(float u, float v) const {
    const uint32_t h = ih((int)visit, MOTION, seed ^ 0x9411u);
    const float p1 = (h & 1023) * (TAU / 1024), p2 = ((h >> 10) & 1023) * (TAU / 1024), p3 = ((h >> 20) & 1023) * (TAU / 1024);
    const float a = 0.5f + 0.5f * portableSin(u * MOTION_WAVE_A + p1) * portableSin(v * MOTION_WAVE_A + p2);
    const float b = 0.5f + 0.5f * portableSin((u + v) * MOTION_WAVE_B + p3);
    const float t = (0.6f * a + 0.4f * b - MOTION_PLATEAU) / (1.0f - MOTION_PLATEAU);
    return t <= 0 ? 0.0f : -t * MOTION_VALLEY * ELEV_UNIT;
}

int World::motionElev(int ci, int ck) const {
    return -(int)floorf(-motionHeight(ci + 0.5f, ck + 0.5f) / ELEV_UNIT + 0.5f);
}

bool World::onHill(int ci, int ck) {
    return level == MOTION && qs == 0 && openSky(ci, ck);
}

// One storey feature joins a chunk's storeys (featuresFor's cap), so only the
// first quarter that may be tall can be.
bool World::motionHouse(int cx, int cz, int q, MotionHouse &out) const {
    if (level != MOTION) return false;
    bool tallTaken = false;
    for (int r = 0; r < q; r++) {
        MotionHouse earlier;
        if (motionSite(cx, cz, r, !tallTaken, earlier) && earlier.storeys == 2) tallTaken = true;
    }
    return motionSite(cx, cz, q, !tallTaken, out);
}

bool World::motionSite(int cx, int cz, int q, bool tallOk, MotionHouse &out) const {
    const uint32_t h = ih(cx * 2 + (q & 1), cz * 2 + (q >> 1), seed ^ 0x40A5Eu ^ (visit * 0x9E3779B1u));
    if (h % 10 >= MOTION_HOUSE_TENTHS) return false;
    const int qx = (q & 1) * (CCELLS / 2), qz = (q >> 1) * (CCELLS / 2);
    // Inside the quarter with a cell of margin on every side, so two houses
    // never touch and every door opens onto grass.
    auto flat = [&](int i0, int k0, int w, int dep) {
        for (int i = i0 - 1; i <= i0 + w; i++)
            for (int k = k0 - 1; k <= k0 + dep; k++)
                if (motionElev(cx * CCELLS + i, cz * CCELLS + k) != 0) return false;
        return true;
    };
    const int door = (int)((h >> 12) & 3);
    if (tallOk && (h >> 13) % 10 < MOTION_TALL_TENTHS && flat(qx + 1, qz + 1, MOTION_TALL, MOTION_TALL)) {
        const int i0 = qx + 1, k0 = qz + 1, n = MOTION_TALL;
        // The stairwell keeps a cleared cell between it and the walls, against
        // the west or the east side.
        const int stairX = (h >> 16) & 1 ? i0 + 1 : i0 + n - 3;
        out = { i0, k0, i0 + n - 1, k0 + n - 1, door, 2, stairX, h };
        return true;
    }
    const int w = 4 + (int)((h >> 4) & 1), dep = 4 + (int)((h >> 5) & 1);
    const int i0 = qx + 1 + (int)((h >> 6) % (uint32_t)(7 - w)), k0 = qz + 1 + (int)((h >> 9) % (uint32_t)(7 - dep));
    if (!flat(i0, k0, w, dep)) return false;
    out = { i0, k0, i0 + w - 1, k0 + dep - 1, door, 1, -1, h };
    out.rooms = (int)((h >> 24) % ROOMS_KINDS);
    return true;
}

bool World::motionTruck(int cx, int cz, MotionTruck &t) const {
    if (level != MOTION) return false;
    const uint32_t h = ih(cx, cz, seed ^ 0x7A0Cu ^ (visit * 0x85EBCA6Bu));
    if (h % MOTION_TRUCK_RATE != 0) return false;
    // The chunk's middle, between the quarters' houses, which keep a cell of
    // margin inside their quarter.
    const int dir = (int)((h >> 4) & 3);
    t = { CCELLS / 2 - 1 + (int)((h >> 6) & 1), CCELLS / 2 - 1 + (int)((h >> 7) & 1), dir, 0, 0 };
    t.bi = t.i + TRUCK_BACK_STEP[dir][0]; t.bk = t.k + TRUCK_BACK_STEP[dir][1];
    for (int q = 0; q < 4; q++) {
        MotionHouse hs;
        if (!motionHouse(cx, cz, q, hs)) continue;
        for (int c = 0; c < 2; c++) {
            const int ti = c ? t.bi : t.i, tk = c ? t.bk : t.k;
            if (ti >= hs.i0 - 1 && ti <= hs.i1 + 1 && tk >= hs.k0 - 1 && tk <= hs.k1 + 1) return false;
        }
    }
    for (int i = std::min(t.i, t.bi) - 1; i <= std::max(t.i, t.bi) + 1; i++)
        for (int k = std::min(t.k, t.bk) - 1; k <= std::max(t.k, t.bk) + 1; k++)
            if (motionElev(cx * CCELLS + i, cz * CCELLS + k) != 0) return false;
    return true;
}

// The stairwell's own cells are open above too, but they are inside a house
// (VF_KEEP marks the feature and its cleared margin).
bool World::openSky(int ci, int ck) {
    if (level != MOTION) return false;
    const uint8_t f = vflagAt(ci, ck);
    return (f & VF_OPENUP) && !(f & VF_KEEP);
}

bool World::indoors(int ci, int ck) {
    return level == MOTION && !openSky(ci, ck);
}

// Level 94's chunk: the hill field, a house on each quarter that has a level
// site for one, and on the slopes a few walls of a house with nothing round
// them, a piece of furniture beside each, or a roofless room.
void World::furnishMotion(ChunkData &d, int cx, int cz, Rng &rng) {
    memset(d.wallN, 0, sizeof(d.wallN));
    memset(d.wallW, 0, sizeof(d.wallW));
    memset(d.pillar, 0, sizeof(d.pillar));
    memset(d.prop, 0, sizeof(d.prop));
    memset(d.propRot, 0, sizeof(d.propRot));
    if (qs != 0) {
        furnishMotionUpstairs(d, cx, cz);
        return;
    }
    for (int i = 0; i < CCELLS; i++)
        for (int k = 0; k < CCELLS; k++) d.elev[i][k] = (int8_t)motionElev(cx * CCELLS + i, cz * CCELLS + k);
    bool taken[CCELLS][CCELLS] = {};   // houses with their margin, and placed rooms
    auto claim = [&](int i0, int k0, int i1, int k1) {
        for (int i = std::max(0, i0); i <= std::min(CCELLS - 1, i1); i++)
            for (int k = std::max(0, k0); k <= std::min(CCELLS - 1, k1); k++) taken[i][k] = true;
    };
    auto furnish = [&](int i, int k, uint8_t rot) {
        static const PropKind KINDS[7] = { PROP_COUCH, PROP_CABINET, PROP_TABLE, PROP_SHELVING, PROP_PLANT, PROP_BOXES, PROP_BED };
        d.prop[i][k] = KINDS[rng.ri(0, 6)];
        // A bed's box runs along z, so it turns only end for end.
        d.propRot[i][k] = d.prop[i][k] == PROP_BED ? (uint8_t)(rot & 2) : rot;
    };
    // The four walls of cells i0..i1, k0..k1, solid with a window halfway
    // along each side and a door in side `door` (-1 for none).
    auto walls = [&](int i0, int k0, int i1, int k1, int door, bool windows) {
        for (int i = i0; i <= i1; i++) { d.wallN[i][k0] = WALL_SOLID; d.wallN[i][k1 + 1] = WALL_SOLID; }
        for (int k = k0; k <= k1; k++) { d.wallW[i0][k] = WALL_SOLID; d.wallW[i1 + 1][k] = WALL_SOLID; }
        const int mi = (i0 + i1 + 1) / 2, mk = (k0 + k1 + 1) / 2;
        uint8_t *mid[4] = { &d.wallN[mi][k0], &d.wallW[i1 + 1][mk], &d.wallN[mi][k1 + 1], &d.wallW[i0][mk] };
        for (int s = 0; s < 4; s++) *mid[s] = s == door ? WALL_DOOR : windows ? WALL_WINDOW : WALL_SOLID;
    };
    for (int q = 0; q < 4; q++) {
        MotionHouse hs;
        if (!motionHouse(cx, cz, q, hs)) continue;
        claim(hs.i0 - 1, hs.k0 - 1, hs.i1 + 1, hs.k1 + 1);
        walls(hs.i0, hs.k0, hs.i1, hs.k1, hs.door, true);
        // The inner walls, laid out as seen from the door: a runs across the
        // house (0 .. A - 1), b back from the door (0 .. D - 1). The bed's
        // corner below is always (A - 1, D - 1).
        const bool depthZ = hs.door == 0 || hs.door == 2;
        const int A = depthZ ? hs.i1 - hs.i0 + 1 : hs.k1 - hs.k0 + 1;
        const int D = depthZ ? hs.k1 - hs.k0 + 1 : hs.i1 - hs.i0 + 1;
        auto cellAt = [&](int a, int b, int &i, int &k) {
            switch (hs.door) {
            case 0: i = hs.i0 + a; k = hs.k0 + b; break;
            case 2: i = hs.i0 + a; k = hs.k1 - b; break;
            case 3: i = hs.i0 + b; k = hs.k0 + a; break;
            default: i = hs.i1 - b; k = hs.k0 + a; break;
            }
        };
        // The edge between rows b - 1 and b, at a; and between columns
        // a - 1 and a, at b.
        auto rowEdge = [&](int a, int b) -> uint8_t & {
            switch (hs.door) {
            case 0: return d.wallN[hs.i0 + a][hs.k0 + b];
            case 2: return d.wallN[hs.i0 + a][hs.k1 - b + 1];
            case 3: return d.wallW[hs.i0 + b][hs.k0 + a];
            default: return d.wallW[hs.i1 - b + 1][hs.k0 + a];
            }
        };
        auto colEdge = [&](int a, int b) -> uint8_t & {
            switch (hs.door) {
            case 0: return d.wallW[hs.i0 + a][hs.k0 + b];
            case 2: return d.wallW[hs.i0 + a][hs.k1 - b];
            case 3: return d.wallN[hs.i0 + b][hs.k0 + a];
            default: return d.wallN[hs.i1 - b][hs.k0 + a];
            }
        };
        bool keepClear[CCELLS][CCELLS] = {};   // either side of an inner doorway
        auto doorway = [&](uint8_t &e, int a0, int b0, int a1, int b1) {
            e = WALL_DOOR;
            int i, k;
            cellAt(a0, b0, i, k); keepClear[i][k] = true;
            cellAt(a1, b1, i, k); keepClear[i][k] = true;
        };
        if (hs.storeys == 1 && hs.rooms != ROOMS_OPEN) {
            if (hs.rooms == ROOMS_CORNER) {
                // A 2 x 2 room at the back, on the side away from the bed,
                // opening into the main room through its side wall.
                for (int a = 0; a < 2; a++) rowEdge(a, D - 2) = WALL_SOLID;
                for (int b = D - 2; b < D; b++) colEdge(2, b) = WALL_SOLID;
                doorway(colEdge(2, D - 2), 1, D - 2, 2, D - 2);
            } else {
                // The front room is two rows deep; the rest is behind a wall.
                for (int a = 0; a < A; a++) rowEdge(a, 2) = WALL_SOLID;
                if (hs.rooms == ROOMS_BEDROOM) {
                    const int da = (hs.seed >> 28) & 1;
                    doorway(rowEdge(da, 2), da, 1, da, 2);
                } else {
                    const int m = A / 2;
                    for (int b = 2; b < D; b++) colEdge(m, b) = WALL_SOLID;
                    doorway(rowEdge(0, 2), 0, 1, 0, 2);
                    doorway(rowEdge(A - 1, 2), A - 1, 1, A - 1, 2);
                }
            }
        }
        // Furniture against the side walls, clear of the door's cell.
        for (int i = hs.i0; i <= hs.i1; i++)
            for (int k = hs.k0; k <= hs.k1; k++) {
                const bool wallN = k == hs.k0, wallS = k == hs.k1, wallW = i == hs.i0, wallE = i == hs.i1;
                if (!(wallN || wallS || wallW || wallE) || keepClear[i][k] || rng.f01() > 0.30f) continue;
                const int mi = (hs.i0 + hs.i1 + 1) / 2, mk = (hs.k0 + hs.k1 + 1) / 2;
                const bool byDoor = (hs.door == 0 && wallN && abs(i - mi) <= 1) || (hs.door == 2 && wallS && abs(i - mi) <= 1)
                                 || (hs.door == 3 && wallW && abs(k - mk) <= 1) || (hs.door == 1 && wallE && abs(k - mk) <= 1);
                if (byDoor) continue;
                furnish(i, k, wallN ? 2 : wallS ? 0 : wallW ? 1 : 3);   // facing into the room
            }
        // A bed in a corner on the far side from the door. A tall house's
        // ground floor may lose it to the stairwell's margin; its beds are upstairs.
        const int bi = hs.door == 1 ? hs.i0 : hs.i1, bk = hs.door == 2 ? hs.k0 : hs.k1;
        d.prop[bi][bk] = PROP_BED;
        d.propRot[bi][bk] = bk == hs.k0 ? 2 : 0;   // the pillow against the end wall
    }
    MotionTruck tr;
    if (motionTruck(cx, cz, tr)) {
        claim(std::min(tr.i, tr.bi) - 1, std::min(tr.k, tr.bk) - 1, std::max(tr.i, tr.bi) + 1, std::max(tr.k, tr.bk) + 1);
        d.prop[tr.i][tr.k] = PROP_TRUCK;   d.propRot[tr.i][tr.k] = (uint8_t)tr.dir;
        d.prop[tr.bi][tr.bk] = PROP_TRUCK; d.propRot[tr.bi][tr.bk] = (uint8_t)(tr.dir | PROP_TRUCK_BACK);
    }
    const int pieces = 1 + rng.ri(0, 2);
    for (int n = 0; n < pieces; n++) {
        const bool room = rng.f01() < 0.4f;
        const int span = room ? 3 : 2 + rng.ri(0, 1);
        const int i0 = rng.ri(2, CCELLS - 3 - span), k0 = rng.ri(2, CCELLS - 3 - span);
        bool clear = true;
        for (int i = i0 - 1; i <= i0 + span && clear; i++)
            for (int k = k0 - 1; k <= k0 + span && clear; k++) clear = !taken[i][k];
        if (!clear) continue;
        claim(i0 - 1, k0 - 1, i0 + span, k0 + span);
        if (room) {
            // Drawn one per statement: argument order differs between compilers.
            const int door = rng.ri(0, 3);
            const bool windows = rng.f01() < 0.5f;
            walls(i0, k0, i0 + 2, k0 + 2, door, windows);
            furnish(i0 + 1, k0 + 1, (uint8_t)rng.ri(0, 3));
        } else if (rng.next() & 1) {   // a wall along x with something standing in front of it
            for (int i = i0; i < i0 + span; i++) d.wallN[i][k0] = WALL_SOLID;
            if (span == 3 && (rng.next() & 1)) d.wallN[i0 + 1][k0] = WALL_WINDOW;
            furnish(i0 + rng.ri(0, span - 1), k0, 2);
        } else {                        // the same along z
            for (int k = k0; k < k0 + span; k++) d.wallW[i0][k] = WALL_SOLID;
            if (span == 3 && (rng.next() & 1)) d.wallW[i0][k0 + 1] = WALL_WINDOW;
            furnish(i0, k0 + rng.ri(0, span - 1), 1);
        }
    }
}

// Storey 1 of a Level 94 chunk: the upper floor of its two-storey house, if
// it has one, walled with a window halfway along each side and two beds in the
// column of rooms beside the stairwell's margin. Every other cell is a hole to
// the ground (marked after the storeys pass).
void World::furnishMotionUpstairs(ChunkData &d, int cx, int cz) {
    memset(d.elev, 0, sizeof(d.elev));
    for (int q = 0; q < 4; q++) {
        MotionHouse hs;
        if (!motionHouse(cx, cz, q, hs) || hs.storeys != 2) continue;
        for (int i = hs.i0; i <= hs.i1; i++) { d.wallN[i][hs.k0] = WALL_SOLID; d.wallN[i][hs.k1 + 1] = WALL_SOLID; }
        for (int k = hs.k0; k <= hs.k1; k++) { d.wallW[hs.i0][k] = WALL_SOLID; d.wallW[hs.i1 + 1][k] = WALL_SOLID; }
        const int mi = (hs.i0 + hs.i1 + 1) / 2, mk = (hs.k0 + hs.k1 + 1) / 2;
        d.wallN[mi][hs.k0] = d.wallN[mi][hs.k1 + 1] = WALL_WINDOW;
        d.wallW[hs.i0][mk] = d.wallW[hs.i1 + 1][mk] = WALL_WINDOW;
        // The outer column away from the stairwell: beds at the end walls and,
        // between them, a bedroom's cabinet and shelf, a sitting room's plant
        // and couch, or an attic's boxes and table, by the house's hash.
        const int col = hs.stairX == hs.i0 + 1 ? hs.i1 : hs.i0;
        static const PropKind ROOMS[3][MOTION_TALL] = {
            { PROP_BED, PROP_CABINET, PROP_NONE, PROP_NONE, PROP_SHELVING, PROP_BED },
            { PROP_BED, PROP_PLANT, PROP_NONE, PROP_NONE, PROP_COUCH, PROP_BED },
            { PROP_BED, PROP_BOXES, PROP_NONE, PROP_NONE, PROP_TABLE, PROP_BED },
        };
        const PropKind *room = ROOMS[(hs.seed >> 26) % 3];
        for (int r = 0; r < MOTION_TALL; r++) {
            d.prop[col][hs.k0 + r] = room[r];
            d.propRot[col][hs.k0 + r] = r < MOTION_TALL / 2 ? 2 : 0;
        }
    }
}

bool World::keyAt(int ci, int ck) {
    int cx = fdiv(ci, CCELLS), cz = fdiv(ck, CCELLS);
    ChunkData &d = data(cx, cz);
    if (d.keyI < 0) return false;
    if (unlockedDoors.count(edgeKey(cx * CCELLS + d.lockI, cz * CCELLS + d.lockK, d.lockWest != 0)))
        return false;
    return ci - cx * CCELLS == d.keyI && ck - cz * CCELLS == d.keyK;
}

// Open a locked door for good. Both chunks that draw the edge are rebaked,
// as in shiftEdge.
void World::unlockEdge(int ci, int ck, bool west) {
    if (!unlockedDoors.insert(edgeKey(ci, ck, west)).second) return;
    int cx = fdiv(ci, CCELLS), cz = fdiv(ck, CCELLS);
    rebuildChunk(cx, cz);
    int nx = fdiv(west ? ci - 1 : ci, CCELLS), nz = fdiv(west ? ck : ck - 1, CCELLS);
    if (nx != cx || nz != cz) rebuildChunk(nx, nz);
}

void World::shutEdge(int ci, int ck, bool west, bool shut) {
    uint64_t k = edgeKey(ci, ck, west);
    if (shut ? !shutDoors.insert(k).second : shutDoors.erase(k) == 0) return;
    int cx = fdiv(ci, CCELLS), cz = fdiv(ck, CCELLS);
    rebuildChunk(cx, cz);
    int nx = fdiv(west ? ci - 1 : ci, CCELLS), nz = fdiv(west ? ck : ck - 1, CCELLS);
    if (nx != cx || nz != cz) rebuildChunk(nx, nz);
}

void World::placeExit(int ci, int ck, bool west) {
    if (!placedExits.insert(edgeKey(ci, ck, west)).second) return;
    int cx = fdiv(ci, CCELLS), cz = fdiv(ck, CCELLS);
    rebuildChunk(cx, cz);
    int nx = fdiv(west ? ci - 1 : ci, CCELLS), nz = fdiv(west ? ck : ck - 1, CCELLS);
    if (nx != cx || nz != cz) rebuildChunk(nx, nz);
}

bool World::edgeProtected(int ci, int ck, bool west) {
    int cx = fdiv(ci, CCELLS), cz = fdiv(ck, CCELLS);
    return (data(cx, cz).prot[ci - cx * CCELLS][ck - cz * CCELLS] & (west ? 2 : 1)) != 0;
}

void World::lockEdge(int ci, int ck, bool west, bool lock) {
    uint64_t k = edgeKey(ci, ck, west);
    if (lock ? !lockedDoors.insert(k).second : lockedDoors.erase(k) == 0) return;
    int cx = fdiv(ci, CCELLS), cz = fdiv(ck, CCELLS);
    rebuildChunk(cx, cz);
    int nx = fdiv(west ? ci - 1 : ci, CCELLS), nz = fdiv(west ? ck : ck - 1, CCELLS);
    if (nx != cx || nz != cz) rebuildChunk(nx, nz);
}

bool World::doorJoined(int ci, int ck, bool west) {
    auto door = [](uint8_t v) { return v == WALL_DOOR || v == WALL_SHUT; };
    if (west) return door(wallWVal(ci, ck - 1)) || door(wallWVal(ci, ck + 1));
    return door(wallNVal(ci - 1, ck)) || door(wallNVal(ci + 1, ck));
}

// Report a chunk's geometry stale so the renderer rebakes it from the current
// wall values. Its cells and props are untouched.
void World::rebuildChunk(int cx, int cz) {
    auto &m = layer(qs);
    if (m.find(key(cx, cz)) == m.end()) return;
    staleChunks.push_back({ qs, cx, cz });
}

void World::setLightsOff(const std::vector<FittingRef> &off) {
    std::unordered_set<uint64_t> keys;
    for (const FittingRef &f : off) keys.insert(fittingKey(f.gx, f.gz, f.storey));
    // A fitting is drawn by the chunk its centre falls in (layout.cpp, fittings).
    const float ls = LEVEL_RULES[level].ls;
    auto rebake = [&](const FittingRef &f) {
        if (f.storey != qs) return;
        rebuildChunk((int)floorf((f.gx * ls + ls * 0.5f) / CHUNK), (int)floorf((f.gz * ls + ls * 0.5f) / CHUNK));
    };
    for (const FittingRef &f : off)
        if (!lightsOffKeys.count(fittingKey(f.gx, f.gz, f.storey))) rebake(f);
    for (const FittingRef &f : lightsOff)
        if (!keys.count(fittingKey(f.gx, f.gz, f.storey))) rebake(f);
    lightsOff = off;
    lightsOffKeys.swap(keys);
}

void World::shiftEdge(int ci, int ck, bool west) {
    if (!shifted.insert(edgeKey(ci, ck, west)).second) return;   // already shifted
    // Rebake both chunks that draw the edge, or the wall exists from one side
    // only.
    int cx = fdiv(ci, CCELLS), cz = fdiv(ck, CCELLS);
    rebuildChunk(cx, cz);
    int nx = fdiv(west ? ci - 1 : ci, CCELLS), nz = fdiv(west ? ck : ck - 1, CCELLS);
    if (nx != cx || nz != cz) rebuildChunk(nx, nz);
}
bool World::pillarAt(int ci, int ck) {
    int cx = fdiv(ci, CCELLS), cz = fdiv(ck, CCELLS);
    return data(cx, cz).pillar[ci - cx * CCELLS][ck - cz * CCELLS] != 0;
}
uint8_t World::propAt(int ci, int ck) {
    int cx = fdiv(ci, CCELLS), cz = fdiv(ck, CCELLS);
    return data(cx, cz).prop[ci - cx * CCELLS][ck - cz * CCELLS];
}
uint8_t World::propRotAt(int ci, int ck) {
    int cx = fdiv(ci, CCELLS), cz = fdiv(ck, CCELLS);
    return data(cx, cz).propRot[ci - cx * CCELLS][ck - cz * CCELLS];
}
bool World::poolAt(int ci, int ck) {
    if (level != 2) return false;
    int cx = fdiv(ci, CCELLS), cz = fdiv(ck, CCELLS);
    return data(cx, cz).pool[ci - cx * CCELLS][ck - cz * CCELLS] != 0;
}
float World::floorY(int ci, int ck) {
    if (onHill(ci, ck)) return motionHeight(ci + 0.5f, ck + 0.5f);
    int cx = fdiv(ci, CCELLS), cz = fdiv(ck, CCELLS);
    return data(cx, cz).elev[ci - cx * CCELLS][ck - cz * CCELLS] * ELEV_UNIT;
}

float World::ceilY(int ci, int ck) {
    // The ceiling follows the floor up, never down. A raised deck carries its
    // ceiling or its floor comes through the slab. A pool or sunken lounge keeps its
    // room's ceiling, or a soffit hangs round every pool 0.6 m under the tiles.
    //
    // A cell open to the storey above has no ceiling of its own: its walls run to
    // this storey's pitch, and the mesher closes the slot to a neighbour's ceiling
    // with a bulkhead.
    int cx = fdiv(ci, CCELLS), cz = fdiv(ck, CCELLS);
    ChunkData &d = data(cx, cz);
    int li = ci - cx * CCELLS, lk = ck - cz * CCELLS;
    // Level 94's sky: no ceiling, and its walls stand wallH over the floor they
    // are on, down in a valley too. Its stairwells are open above, as Level 0's.
    if (level == MOTION && (d.vflag[li][lk] & VF_OPENUP) && !(d.vflag[li][lk] & VF_KEEP))
        return d.elev[li][lk] * ELEV_UNIT + wallH;
    if (storeyH > 0.0f && (d.vflag[li][lk] & VF_OPENUP)) return storeyH;
    return std::max(d.elev[li][lk] * ELEV_UNIT, 0.0f) + wallH;
}

// The walking surface of a flight: stepped, with the same 180 mm risers the
// mesher draws; the mover's glide smooths each step. `ramp` gives the nosing
// line, which the balustrade follows.
float World::stairY(float x, float z, bool ramp) {
    int ci = cellOf(x), ck = cellOf(z);
    int cx = fdiv(ci, CCELLS), cz = fdiv(ck, CCELLS);
    ChunkData &d = data(cx, cz);
    int li = ci - cx * CCELLS, lk = ck - cz * CCELLS;
    if (!(d.vflag[li][lk] & VF_STAIR) || d.vfeat[li][lk] < 0) return NAN;
    const VertFeat &f = d.feats[d.vfeat[li][lk]];
    float u, v;
    featureLocal(f, cx, cz, x, z, u, v);
    const float H = storeyH;
    const float R = H / 24.0f;                          // one riser: 24 to a storey
    // n risers over a run starting at v0, `going` apart; the i-th tread is at
    // (i + 1) risers. The ramp passes through the nosings.
    auto flight = [&](float vv, float v0, float going, int n, float base) {
        if (vv < v0) return base;
        float t = (vv - v0) / going;
        if (ramp) return base + std::min((float)n, t + 0.5f) * R;
        return base + (float)std::min(n, (int)floorf(t) + 1) * R;
    };
    if (f.kind == VK_STAIRWELL) {
        // Lane A climbs 12 risers over 4 m to the half landing; lane B climbs the
        // other 12 back to the top landing.
        const float G = 4.0f / 12.0f;
        if (v >= 6.0f) return 12 * R;                   // the half landing, both lanes
        if (u < CELL) return flight(v, 2.0f, G, 12, 0.0f);
        if (v < 2.0f) return H;                         // the top landing: the floor above
        return flight(6.0f - v, 0.0f, G, 12, 12 * R);  // lane B, climbing toward -v
    }
    // A straight flight: 24 risers over 8 m, approach row to arrival row.
    return flight(v, 2.0f, 8.0f / 24.0f, 24, 0.0f);
}

bool World::manilaAt(int ci, int ck) {
    if (level != 0) return false;
    int cx = fdiv(ci, CCELLS), cz = fdiv(ck, CCELLS);
    int li = ci - cx * CCELLS, lk = ck - cz * CCELLS;
    if (li < MANILA_LO || li > MANILA_HI || lk < MANILA_LO || lk > MANILA_HI) return false;
    return data(cx, cz).manila;
}

bool World::manilaNear(float x, float z, float &rx, float &rz) {
    if (level != 0) return false;
    int pcx = fdiv(cellOf(x), CCELLS), pcz = fdiv(cellOf(z), CCELLS);
    for (int dx = -1; dx <= 1; dx++) for (int dz = -1; dz <= 1; dz++) {
        auto &m = layer(qs);
        auto it = m.find(key(pcx + dx, pcz + dz));   // loaded chunks only: never generate from here
        if (it == m.end() || !it->second.manila) continue;
        rx = ((pcx + dx) * CCELLS + MANILA_MID) * CELL;
        rz = ((pcz + dz) * CCELLS + MANILA_MID) * CELL;
        return true;
    }
    return false;
}

bool World::softAt(int ci, int ck) {
    if (level != 0) return false;
    if (manilaAt(ci, ck)) return false;                  // the room has a wooden floor
    if (abs(ci) <= 10 && abs(ck) <= 10) return false;   // never near the spawn point up
    if (ih(ci, ck, (uint32_t)sseed() ^ 0x50F7u) % 523 != 0) return false;
    // not on a stair or at the lip of an opening either
    return !pillarAt(ci, ck) && propAt(ci, ck) == PROP_NONE && floorY(ci, ck) == 0.0f && !vflagAt(ci, ck);
}

float World::softDip(float x, float z) {
    int ci = cellOf(x), ck = cellOf(z);
    if (!softAt(ci, ck)) return 0.0f;
    // Squared falloff: zero with zero slope at the cell edge, so the bowl meets
    // its neighbours without a crease.
    float ax = (x - ci * CELL) / (CELL * 0.5f) - 1.0f;
    float az = (z - ck * CELL) / (CELL * 0.5f) - 1.0f;
    float r2 = ax * ax + az * az;
    return r2 >= 1.0f ? 0.0f : SOFT_DEPTH * (1.0f - r2) * (1.0f - r2);
}

// Solid boxes in one cell, appended to out[]. Collision, standing height and
// line of sight all read the world through this.
int World::gatherCellAABBs(int ci, int ck, AABB *out, int cap, int cnt, bool includeProps) {
    float x0 = ci * CELL, z0 = ck * CELL;
    uint8_t nv = wallNVal(ci, ck), wv = wallWVal(ci, ck);
    // Walls, jambs, pillars and flight guards report FULL_H: a body on a flight
    // is higher than a 3 m wall top. Balcony rails report their real height so a
    // jump can clear them. A rail's box stops at the ends of its edge (a wall's
    // overhangs by WT); overhanging, it reaches into a stairwell wall beside it and
    // the storeys disagree at that corner.
    auto railTop = [&](bool west) {
        int ai=west ? ci-1 : ci, ak=west ? ck : ck-1;
        uint8_t own=vflagAt(ci,ck), other=vflagAt(ai,ak);
        if ((own|other)&(VF_STAIR|VF_WALKHOLE)) return FULL_H;
        float top=-1e9f;
        if (!(own&VF_HOLE)) top=floorY(ci,ck);
        if (!(other&VF_HOLE)) top=std::max(top,floorY(ai,ak));
        return top+RAIL_H;
    };
    if (cnt < cap && nv == WALL_RAIL) out[cnt++] = { x0, z0 - RAIL_T, x0 + CELL, z0 + RAIL_T, railTop(false), true };
    else if (cnt < cap && blocksEdge(nv)) out[cnt++] = { x0 - WT, z0 - WT, x0 + CELL + WT, z0 + WT, FULL_H };
    if (cnt < cap && wv == WALL_RAIL) out[cnt++] = { x0 - RAIL_T, z0, x0 + RAIL_T, z0 + CELL, railTop(true), true };
    else if (cnt < cap && blocksEdge(wv)) out[cnt++] = { x0 - WT, z0 - WT, x0 + WT, z0 + CELL + WT, FULL_H };
    // A doorway is passable but its jambs are solid. The opening is 1.3 m, wider
    // than the player (0.34 m radius) and the hunter (0.38 m). Adjacent doorways
    // lose the jamb between them, as in the mesher, or a body stops at a pier that
    // is not drawn.
    if (nv == WALL_DOOR) {
        if (cnt < cap && wallNVal(ci - 1, ck) != WALL_DOOR)
            out[cnt++] = { x0 - WT, z0 - WT, x0 + DOOR_LO, z0 + WT, FULL_H };
        if (cnt < cap && wallNVal(ci + 1, ck) != WALL_DOOR)
            out[cnt++] = { x0 + DOOR_HI, z0 - WT, x0 + CELL + WT, z0 + WT, FULL_H };
    }
    if (wv == WALL_DOOR) {
        if (cnt < cap && wallWVal(ci, ck - 1) != WALL_DOOR)
            out[cnt++] = { x0 - WT, z0 - WT, x0 + WT, z0 + DOOR_LO, FULL_H };
        if (cnt < cap && wallWVal(ci, ck + 1) != WALL_DOOR)
            out[cnt++] = { x0 - WT, z0 + DOOR_HI, x0 + WT, z0 + CELL + WT, FULL_H };
    }
    if (cnt < cap && pillarAt(ci, ck)) out[cnt++] = { x0 + PILLAR_LO, z0 + PILLAR_LO, x0 + PILLAR_HI, z0 + PILLAR_HI, FULL_H };
    // A riser taller than MAX_STEP blocks: the box covers the high cell and tops
    // out at its floor, so a body on top walks over it (collideCircle skips boxes at
    // or below the feet) and a body below is stopped. Pools are exempt on both sides
    // (the mover's pool branches handle them). The generator relaxes every terrace
    // below MAX_STEP, so only tools/regression.cpp exercises this.
    if (cnt < cap && !poolAt(ci, ck)) {
        float h = floorY(ci, ck);
        const int NB[4][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } };
        for (int q = 0; q < 4; q++) {
            int na = ci + NB[q][0], nb = ck + NB[q][1];
            if (poolAt(na, nb)) continue;
            if (h - floorY(na, nb) > MAX_STEP) {
                out[cnt++] = { x0, z0, x0 + CELL, z0 + CELL, h };
                break;
            }
        }
    }
    if (includeProps && cnt < cap) {
        uint8_t pv = propAt(ci, ck);
        if (pv) {
            float ey = floorY(ci, ck);
            uint32_t h = ih(ci, ck, sseed() ^ PROP_HASH_SALT);
            float r1 = (h & 0xFF) / 255.0f, r2 = ((h >> 8) & 0xFF) / 255.0f;
            switch (pv) {
            case PROP_BOXES: {   // top of the tallest stacked one
                float t = 0.55f + r1 * 0.2f;
                if (r2 > 0.35f) t += 0.5f;
                out[cnt++] = { x0 + 0.35f, z0 + 0.35f, x0 + 1.65f, z0 + 1.65f, ey + t }; break;
            }
            case PROP_SEATS: {
                float bx0, bz0, bx1, bz1;
                seatBox(propRotAt(ci, ck), x0, z0, bx0, bz0, bx1, bz1);
                out[cnt++] = { bx0, bz0, bx1, bz1, ey + SEAT_TOP };
                break;
            }
            case PROP_SLOTS: {
                float bx0, bz0, bx1, bz1;
                slotBox(propRotAt(ci, ck), x0, z0, bx0, bz0, bx1, bz1);
                out[cnt++] = { bx0, bz0, bx1, bz1, ey + SLOT_TOP };
                break;
            }
            case PROP_VENDING: {   // wherever vendFootprint stood it
                float vx, vz, bx0, bz0, bx1, bz1;
                vendFootprint(propRotAt(ci, ck), x0 + 1.0f, z0 + 1.0f, vx, vz, bx0, bz0, bx1, bz1);
                out[cnt++] = { bx0, bz0, bx1, bz1, ey + VEND_Y1 };
                break;
            }
            default: {
                if (pv < PROP_KINDS && PROP_SHAPES[pv].solid) {
                    const PropShape &ps = PROP_SHAPES[pv];
                    out[cnt++] = { x0 + ps.x0, z0 + ps.z0, x0 + ps.x1, z0 + ps.z1, ey + ps.top };
                }
                break;
            }
            }
        }
    }
    return cnt;
}

// feetY: obstacles whose top is at or below your feet are walkable, not solid
void World::collideCircle(float &px, float &pz, float r, float feetY) {
    AABB boxes[MAX_NEARBY_AABBS];
    int cnt = 0;
    int ci = cellOf(px), ck = cellOf(pz);
    for (int dx = -1; dx <= 1; dx++)
        for (int dz = -1; dz <= 1; dz++)
            cnt = gatherCellAABBs(ci + dx, ck + dz, boxes, MAX_NEARBY_AABBS, cnt);
    for (int pass = 0; pass < 3; pass++)
        for (int i = 0; i < cnt; i++) {
            const AABB &b = boxes[i];
            if (feetY >= b.top - 0.02f) continue;
            float cx = clampf(px, b.minx, b.maxx), cz = clampf(pz, b.minz, b.maxz);
            float dx = px - cx, dz = pz - cz, d2 = dx * dx + dz * dz;
            if (d2 >= r * r) continue;
            if (d2 < 1e-8f) {   // centre inside box: push out along smallest penetration
                float dl = px - b.minx, dr = b.maxx - px, dn = pz - b.minz, ds = b.maxz - pz;
                float m = std::min(std::min(dl, dr), std::min(dn, ds));
                if (m == dl) px = b.minx - r; else if (m == dr) px = b.maxx + r;
                else if (m == dn) pz = b.minz - r; else pz = b.maxz + r;
            } else {
                float d = sqrtf(d2), push = (r - d) / d;
                px += dx * push; pz += dz * push;
            }
        }
}

// floor height here, counting prop tops at or below your feet (so you can stand on furniture)
float World::groundAt(float x, float z, float feetY) {
    int ci = cellOf(x), ck = cellOf(z);
    uint8_t vf = storeyH > 0.0f ? vflagAt(ci, ck) : 0;
    if (vf & VF_HOLE) {
        // No floor here: stand on whatever is under the hole, one storey down, asked
        // in that storey's frame. Bounded by STOREY_REACH.
        if (qs <= storey - STOREY_REACH) return -STOREY_REACH * storeyH;
        StoreyScope sc(*this, qs - 1);
        return groundAt(x, z, feetY + storeyH) - storeyH;
    }
    // A rotten patch is dished: walk down into it. Furniture tops below the feet
    // still win.
    float g = (vf & VF_STAIR) ? stairY(x, z) : onHill(ci, ck) ? motionHeight(x / CELL, z / CELL)
            : floorY(ci, ck) - softDip(x, z);
    AABB boxes[MAX_NEARBY_AABBS];
    int cnt = 0;
    for (int dx = -1; dx <= 1; dx++)
        for (int dz = -1; dz <= 1; dz++)
            cnt = gatherCellAABBs(ci + dx, ck + dz, boxes, MAX_NEARBY_AABBS, cnt);
    for (int i = 0; i < cnt; i++)
        if (x > boxes[i].minx && x < boxes[i].maxx && z > boxes[i].minz && z < boxes[i].maxz &&
            boxes[i].top <= feetY + 0.05f && boxes[i].top > g) g = boxes[i].top;
    return g;
}

bool World::lineOfSight(float ax, float az, float bx, float bz) {
    float dx = bx - ax, dz = bz - az;
    float dist = sqrtf(dx * dx + dz * dz);
    int steps = (int)(dist / 0.22f) + 1;
    for (int s = 1; s < steps; s++) {
        float t = (float)s / steps, x = ax + dx * t, z = az + dz * t;
        AABB boxes[MAX_NEARBY_AABBS];
        int cnt = 0, ci = cellOf(x), ck = cellOf(z);
        for (int ddx = -1; ddx <= 1; ddx++)
            for (int ddz = -1; ddz <= 1; ddz++)
                cnt = gatherCellAABBs(ci + ddx, ck + ddz, boxes, MAX_NEARBY_AABBS, cnt, false);  // props don't block sight
        // Only full-height, opaque boxes stop a sight line. Props are excluded above;
        // a terrace riser does not hide anything; a rail is waist high to an eye. Sight
        // is always on one storey; callers that care about a flight's height difference
        // test it themselves.
        for (int i = 0; i < cnt; i++)
            if (boxes[i].top >= wallH - 0.01f && !boxes[i].seeThrough &&
                x > boxes[i].minx && x < boxes[i].maxx && z > boxes[i].minz && z < boxes[i].maxz) return false;
    }
    return true;
}

// Snapshot the cells around the player into the grid the shader marches for
// light occlusion (bits in world.h). Only full-height opaque blockers count:
// doorways, windows, rails and furniture let light through.
void World::buildOccupancy(int originI, int originK, int n, unsigned char *out) {
    // This storey reads through the accessors, so the overlays shadow like the
    // walls they are.
    for (int z = 0; z < n; z++)
        for (int x = 0; x < n; x++) {
            int ci = originI + x, ck = originK + z;
            unsigned char v = 0;
            if (blocksLight(wallNVal(ci, ck))) v |= OCC_WALL_N;
            if (blocksLight(wallWVal(ci, ck))) v |= OCC_WALL_W;
            if (pillarAt(ci, ck)) v |= OCC_PILLAR;
            if (storeyH > 0.0f) {
                // A fitting is centred on this cell's min corner and overhangs all four cells
                // round it; if any is open to the storey above, the mesher leaves the fitting
                // out and the shader must not light from it.
                uint8_t own = vflagAt(ci, ck);
                uint8_t corner = own | vflagAt(ci - 1, ck) | vflagAt(ci, ck - 1) | vflagAt(ci - 1, ck - 1);
                if (own & VF_OPENUP) v |= OCC_OPEN_ABOVE;
                if (corner & VF_OPENUP) v |= OCC_NO_FITTING;
                // a hole touches this corner, so the fitting also lights the storey below
                if (corner & VF_HOLE) v |= OCC_HOLE_CORNER;
            }
            unsigned char *o = out + (z * n + x) * 4;
            o[0] = v; o[1] = o[2] = o[3] = 0;
        }
    memset(out + (size_t)n * n * 4, 0, (size_t)n * n * 4);   // the fitting masks, below
    // A fitting a wall switch has turned off is missing like one over an
    // opening, on any level: the shader then leaves it out of the sum.
    bool switchedOff = false;
    {
        const float lsw = LEVEL_RULES[level].ls;
        for (const FittingRef &f : lightsOff) {
            if (f.storey != storey) continue;
            int x = (int)floorf((f.gx * lsw + lsw * 0.5f) / CELL + 0.5f) - originI;
            int z = (int)floorf((f.gz * lsw + lsw * 0.5f) / CELL + 0.5f) - originK;
            if (x < 0 || z < 0 || x >= n || z >= n) continue;
            out[(z * n + x) * 4] |= OCC_NO_FITTING;
            switchedOff = true;
        }
    }
    // Without storeys or switched-off fittings the masks stay zero and bit 6
    // clear: the shader sums all nine everywhere.
    if (storeyH <= 0.0f && !switchedOff) return;
    // The storeys below (byte 1) and above (byte 2): read what is loaded and
    // generate nothing. Their overlays are left out; only your storey changes.
    for (int rel = -1; rel <= 1; rel += 2) {
        if (storeyH <= 0.0f) break;
        auto &m = layer(storey + rel);
        const int ch = rel < 0 ? 1 : 2;
        auto peek = [&](int ci, int ck) -> const ChunkData * {
            auto it = m.find(key(fdiv(ci, CCELLS), fdiv(ck, CCELLS)));
            return it == m.end() ? nullptr : &it->second;
        };
        auto flagOf = [&](int ci, int ck) -> uint8_t {
            const ChunkData *d = peek(ci, ck);
            return d ? d->vflag[ci - fdiv(ci, CCELLS) * CCELLS][ck - fdiv(ck, CCELLS) * CCELLS] : 0;
        };
        for (int z = 0; z < n; z++)
            for (int x = 0; x < n; x++) {
                int ci = originI + x, ck = originK + z;
                const ChunkData *d = peek(ci, ck);
                if (!d) continue;
                int li = ci - fdiv(ci, CCELLS) * CCELLS, lk = ck - fdiv(ck, CCELLS) * CCELLS;
                unsigned char v = 0;
                if (blocksLight(d->wallN[li][lk])) v |= OCC_WALL_N;
                if (blocksLight(d->wallW[li][lk])) v |= OCC_WALL_W;
                if (d->pillar[li][lk]) v |= OCC_PILLAR;
                uint8_t corner = d->vflag[li][lk] | flagOf(ci - 1, ck) | flagOf(ci, ck - 1) | flagOf(ci - 1, ck - 1);
                if (d->vflag[li][lk] & VF_OPENUP) v |= OCC_OPEN_ABOVE;
                if (corner & VF_OPENUP) v |= OCC_NO_FITTING;
                if (corner & VF_HOLE) v |= OCC_HOLE_CORNER;
                out[(z * n + x) * 4 + ch] = v;
            }
    }
    // OCC_NEAR_OPENING: one of the nine fittings the shader sums for a point in this cell
    // could be missing, or this cell could be under an opening. The shader reads the
    // fitting masks only where it is set. The nine lie within 1.5 grid pitches; one
    // more cell for rounding and one for the shadow lookup's 16 cm bias. Clear
    // where a fitting could be missing and the shader lights from a tube that is
    // not there.
    const int R = (int)ceilf(0.75f * LEVEL_RULES[level].ls) + 2;
    std::vector<unsigned char> row((size_t)n * n);
    for (int ch = 0; ch < 3; ch++) {
        for (int z = 0; z < n; z++)          // along x
            for (int x = 0; x < n; x++) {
                unsigned char hit = 0;
                for (int d = -R; d <= R && !hit; d++) {
                    int xx = x + d;
                    if (xx >= 0 && xx < n && (out[(z * n + xx) * 4 + ch] & (OCC_NO_FITTING | OCC_OPEN_ABOVE | OCC_HOLE_CORNER))) hit = 1;
                }
                row[z * n + x] = hit;
            }
        for (int z = 0; z < n; z++)          // then along z
            for (int x = 0; x < n; x++)
                for (int d = -R; d <= R; d++) {
                    int zz = z + d;
                    if (zz >= 0 && zz < n && row[zz * n + x]) { out[(z * n + x) * 4 + ch] |= OCC_NEAR_OPENING; break; }
                }
    }
    // The second n rows: for each light block, which of the nine summed fittings
    // exist, a byte per storey (bit (dx+1)*3 + (dz+1), the shader's loop order),
    // with the three ninth bits in the spare byte. A fitting exists where
    // OCC_NO_FITTING is clear at the corner under its centre. One fetch per fragment instead of nine
    // per storey. Stored at every cell for its block; the shader reads the block's
    // first cell. Assumes the grid pitch is a whole number of cells.
    const float ls = LEVEL_RULES[level].ls;
    auto occByte = [&](int ci, int ck, int ch) -> int {
        int x = ci - originI, z = ck - originK;
        return (x < 0 || z < 0 || x >= n || z >= n) ? 0 : out[(z * n + x) * 4 + ch];
    };
    for (int z = 0; z < n; z++)
        for (int x = 0; x < n; x++) {
            int bx = (int)floorf((originI + x) * CELL / ls), bz = (int)floorf((originK + z) * CELL / ls);
            unsigned char *o = out + (size_t)n * n * 4 + (z * n + x) * 4;
            for (int ch = 0; ch < 3; ch++) {
                int mask = 0;
                for (int dx = -1; dx <= 1; dx++)
                    for (int dz = -1; dz <= 1; dz++) {
                        // the corner the shader looks up: floor(centre / CELL + 0.5)
                        int kx = (int)floorf(((bx + dx) * ls + ls * 0.5f) / CELL + 0.5f);
                        int kz = (int)floorf(((bz + dz) * ls + ls * 0.5f) / CELL + 0.5f);
                        if (!(occByte(kx, kz, ch) & OCC_NO_FITTING)) mask |= 1 << ((dx + 1) * 3 + (dz + 1));
                    }
                o[ch] = (unsigned char)(mask & 255);
                o[3] |= (unsigned char)(((mask >> 8) & 1) << ch);
            }
        }
}

bool World::canStep(int ci, int ck, int ni, int nk, bool throughShut) {
    if (pillarAt(ni, nk) || propAt(ni, nk) != PROP_NONE) return false;   // furniture and pillars are solid
    // A hole with no flight through it is a drop, not a route. Flights and their
    // holes are continuous in height along every open edge, so the riser rule below
    // (which reads the nominal floor, 0 on a stair) does not apply to them.
    uint8_t fa = storeyH > 0.0f ? vflagAt(ci, ck) : 0, fb = storeyH > 0.0f ? vflagAt(ni, nk) : 0;
    if ((fb & VF_HOLE) && !(fb & VF_WALKHOLE)) return false;
    bool vertical = ((fa | fb) & (VF_STAIR | VF_HOLE)) != 0;
    // A body cannot route across a riser taller than MAX_STEP. Pools are exempt:
    // wading in and out is the mover's job.
    if (!vertical && !poolAt(ci, ck) && !poolAt(ni, nk) &&
        fabsf(floorY(ni, nk) - floorY(ci, ck)) > MAX_STEP) return false;
    // the shared edge: a wall or window blocks it, a doorway does not
    auto blocks = [&](uint8_t v) { return blocksEdge(v) && !(throughShut && v == WALL_SHUT); };
    if (nk == ck - 1)      { if (blocks(wallNVal(ci, ck)))     return false; }
    else if (nk == ck + 1) { if (blocks(wallNVal(ci, ck + 1))) return false; }
    else if (ni == ci - 1) { if (blocks(wallWVal(ci, ck)))     return false; }
    else if (ni == ci + 1) { if (blocks(wallWVal(ci + 1, ck))) return false; }
    return true;
}

bool World::pathStep(int si, int sk, int ti, int tk, int &outI, int &outK, bool throughShut) {
    const int R = 16, W = 2 * R + 1;
    auto idx = [&](int ci, int ck) -> int {
        int lx = ci - si + R, lz = ck - sk + R;
        return (lx < 0 || lx >= W || lz < 0 || lz >= W) ? -1 : lz * W + lx;
    };
    std::vector<int> prev(W * W, -2);   // -2 unvisited, -1 = start, else predecessor local index
    std::vector<int> q; q.reserve(256);
    int s = idx(si, sk);
    prev[s] = -1; q.push_back(s);
    int found = -1;
    const int dirs[4][2] = { {0,-1}, {0,1}, {-1,0}, {1,0} };
    for (size_t head = 0; head < q.size(); head++) {
        int cur = q[head], clx = cur % W, clz = cur / W;
        int ci = si + clx - R, ck = sk + clz - R;
        if (ci == ti && ck == tk) { found = cur; break; }
        for (auto &d : dirs) {
            int ni = ci + d[0], nk = ck + d[1], nl = idx(ni, nk);
            if (nl < 0 || prev[nl] != -2 || !canStep(ci, ck, ni, nk, throughShut)) continue;
            prev[nl] = cur; q.push_back(nl);
        }
    }
    if (found < 0) return false;
    int cur = found;                          // walk back to the first cell after the start
    while (prev[cur] != s && prev[cur] != -1) cur = prev[cur];
    outI = si + (cur % W) - R; outK = sk + (cur / W) - R;
    return true;
}

Vec2 World::findOpenSpot(float x, float z) {
    int ci0 = cellOf(x), ck0 = cellOf(z);
    for (int r = 0; r < 14; r++)
        for (int dx = -r; dx <= r; dx++)
            for (int dz = -r; dz <= r; dz++) {
                if (std::max(abs(dx), abs(dz)) != r) continue;
                // never on a flight or over a hole
                if (!pillarAt(ci0 + dx, ck0 + dz) && propAt(ci0 + dx, ck0 + dz) == PROP_NONE &&
                    !poolAt(ci0 + dx, ck0 + dz) &&
                    !(storeyH > 0.0f && (vflagAt(ci0 + dx, ck0 + dz) & (VF_STAIR | VF_HOLE))))
                    return { (ci0 + dx) * CELL + 1.0f, (ck0 + dz) * CELL + 1.0f };
            }
    return { x, z };
}

// The chunk coordinates a map key was made from (World::key).
static int keyX(uint64_t k) { return (int)(int32_t)(k >> 32); }
static int keyZ(uint64_t k) { return (int)(int32_t)(k & 0xFFFFFFFF); }

void World::unloadFar(int pcx, int pcz, int radius) {
    auto sweep = [&](std::unordered_map<uint64_t, ChunkData> &m, int s) {
        for (auto it = m.begin(); it != m.end();) {
            int cx = keyX(it->first), cz = keyZ(it->first);
            if (abs(cx - pcx) > radius || abs(cz - pcz) > radius) {
                staleChunks.push_back({ s, cx, cz });
                it = m.erase(it);
            } else ++it;
        }
    };
    sweep(chunks, storey);
    // Other storeys within STOREY_REACH are trimmed to the same radius; farther
    // ones are dropped and regenerate identically if revisited.
    for (auto it = layers.begin(); it != layers.end();) {
        if (abs(it->first - storey) > STOREY_REACH) {
            for (auto &kv : it->second) staleChunks.push_back({ it->first, keyX(kv.first), keyZ(kv.first) });
            it = layers.erase(it);
        } else { sweep(it->second, it->first); ++it; }
    }
}

void World::unloadAll() {
    shifted.clear();   // a new level starts with no shifted walls and every door open
    shutDoors.clear();
    lockedDoors.clear();
    placedExits.clear();
    lightsOff.clear();
    lightsOffKeys.clear();
    for (auto &kv : chunks) staleChunks.push_back({ storey, keyX(kv.first), keyZ(kv.first) });
    chunks.clear();
    for (auto &lv : layers)
        for (auto &kv : lv.second) staleChunks.push_back({ lv.first, keyX(kv.first), keyZ(kv.first) });
    layers.clear();
}

FilmShot filmShot(uint32_t seed, float t) {
    float phase = (seed & 1023) / 1023.0f * FILM_SHOT;
    int shot = (int)floorf((t + phase) / FILM_SHOT);
    uint32_t h = ih(shot, (int)(seed >> 10), seed ^ 0xF117u);
    FilmShot f;
    f.colour = (int)(h % 6);
    f.level = (h >> 3) % 9 == 0 ? FILM_DARK : 0.45f + ((h >> 6) & 255) / 255.0f * 0.55f;
    f.index = shot;
    f.into = (t + phase) - shot * FILM_SHOT;
    return f;
}
