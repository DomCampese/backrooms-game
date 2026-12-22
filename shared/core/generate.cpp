#include "fp_strict.h"
#include "world.h"
#include "hash.h"
#include "level_rules.h"
#include "portable_math.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

// The chunk generator. World::generate runs the passes in GEN_PASSES in
// order (docs/level-generation.md, slice 2). Each pass says what it reads
// and writes. Order is part of the output: the passes share one Rng, and
// later passes read what earlier ones wrote, so moving a pass changes every
// chunk after it.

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

namespace {

// One chunk being generated. The fields the passes read from World are
// copied in, so a pass body reads `level` or `sseed()` as it did when the
// generator was one function.
struct ChunkGen {
    World &world;
    ChunkData &d;
    const int cx, cz;
    const uint64_t k;
    Rng rng;
    const int level, qs;
    const unsigned visit;
    const bool exitTest;
    // Set by wallRuns: the room template, and whether this chunk is a plaza.
    District dist = District::Offices;
    bool openChunk = false;

    ChunkGen(World &owner, ChunkData &data, int x, int z)
        : world(owner), d(data), cx(x), cz(z), k(World::key(x, z)),
          rng(hash64(k ^ ((uint64_t)owner.sseed() + (uint64_t)owner.level * 0x51ED270Bu
                          + (uint64_t)owner.visit * 0x2545F4914F6CDD1DULL) * 0x9E3779B97F4A7C15ULL)),
          level(owner.level), qs(owner.qs), visit(owner.visit), exitTest(owner.exitTest) {}

    unsigned sseed() const { return world.sseed(); }
    District district(int x, int z) const { return world.district(x, z); }

    void clear();
    void wallRuns();
    void rooms();
    void baffles();
    void pillars();
    void props();
    void poolrooms();
    void casino();
    void motion();
    void theater();
    void drops();
    void storeys();
    void sky();
    void manila();
    void landmark();
    void connectivity();
    void thinning();
    void lock();
    void exits();
    void vending();
    void poolDoors();
    void spawn();
    void landing();
    void relax();
};

// Clears the arrays the passes fill in place. The chunk's other fields
// (lock, key, Manila Room, features) start at their defaults.
// Writes: every per-cell array, audDir, nfeat.
void ChunkGen::clear() {
    memset(d.wallN, 0, sizeof(d.wallN));
    memset(d.wallW, 0, sizeof(d.wallW));
    memset(d.pillar, 0, sizeof(d.pillar));
    memset(d.pool, 0, sizeof(d.pool));
    memset(d.elev, 0, sizeof(d.elev));
    memset(d.prop, 0, sizeof(d.prop));
    memset(d.propRot, 0, sizeof(d.propRot));
    memset(d.vflag, 0, sizeof(d.vflag));
    memset(d.vfeat, -1, sizeof(d.vfeat));
    memset(d.prot, 0, sizeof(d.prot));
    d.nfeat = 0;
    d.audDir = -1;
}

// Wall runs: straight runs of wall 6-17 cells long, most with one doorway.
// Every level draws them, the Poolrooms, theater, casino and Level 94
// included, and later passes clear them there: the draws keep the shared Rng
// where the later passes expect it.
// Reads: the district. Writes: wallN, wallW, dist, openChunk.
void ChunkGen::wallRuns() {
    // Open plazas: one chunk in sixteen. More dominate the enclosure average.
    // Hashed with the visit so a revisit moves them.
    // The theater and the casino have none: their chunks fill the room patch.
    openChunk = level != THEATER && level != CASINO && (hash64(k ^ 0xA11CEULL ^ (uint64_t)sseed()
                             ^ ((uint64_t)visit * 0xD1B54A32D192ED03ULL)) & 15) == 0;
    int nseg = level == 0 ? 12 + rng.ri(0, 5) : level == 1 ? 7 + rng.ri(0, 4)
             : level == LEVEL_FUN ? 9 + rng.ri(0, 4) : 5 + rng.ri(0, 3);
    if (openChunk) nseg = 2 + rng.ri(0, 2);
    // The district picks the room template. Offices is the template every
    // chunk used before districts and draws the same numbers, so its chunks
    // are unchanged. A plaza inside another district takes that district's
    // template instead.
    dist = district(cx, cz);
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
}

// Rooms: a BSP over the room patch, its outer wall with doorways, and the
// ring corridor round it cleared. Not in a plaza or a Hall district.
// Reads: dist, openChunk, wallN, wallW. Writes: wallN, wallW.
void ChunkGen::rooms() {
    // The wall runs leave only wall stubs (about 14% of edges solid), which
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
        const bool stripsX = dist == District::Corridors && world.districtAlongX(cx, cz);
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
}

// Seam baffles: the ring corridor broken with walls on an axis both
// neighbours agree on, with paired entrances either side, so the rooms become
// through-routes. Not in a plaza or a Hall district.
// Reads: dist, openChunk. Writes: wallN, wallW.
void ChunkGen::baffles() {
    if (!openChunk && dist != District::Hall) {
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
}

// Pillars: a few at random cells, and a Hall district's column grid.
// Reads: dist. Writes: pillar.
void ChunkGen::pillars() {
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
}

// Loose furniture on Levels 0, 1 and LEVEL FUN; other levels draw a count
// of zero here and furnish in their own passes.
// Reads: pillar, dist. Writes: prop, propRot.
void ChunkGen::props() {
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
}

// The Poolrooms (Level 2): the wall runs, rooms and pillars are cleared and
// the chunk becomes a grand hall or the arched cross of pool rooms.
// Reads: nothing earlier. Writes: wallN, wallW, pillar, pool, elev.
void ChunkGen::poolrooms() {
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

// The casino: the room patch becomes one gaming floor (furnishCasino).
// Reads: nothing earlier but the outer wall's doorways. Writes: wallN, wallW,
// pillar, prop, propRot.
void ChunkGen::casino() {
    furnishCasino(d, ih(cx, cz, sseed() ^ 0xCA51u), rng);
}

// Level 94: hills, houses and their rooms (World::furnishMotion). It replaces
// what the earlier passes put down.
// Writes: wallN, wallW, pillar, prop, propRot, elev.
void ChunkGen::motion() {
    world.furnishMotion(d, cx, cz, rng);
}

// The theater: the room patch becomes an auditorium, whose walls are
// protected here, or a lobby.
// Reads: the outer wall's doorways. Writes: wallN, wallW, pillar, prop,
// propRot, elev, audDir, prot.
void ChunkGen::theater() {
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
        // cross aisle; it is protected below, once the room is built.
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
        // The outer wall and the screen wall are protected, so the passes
        // below put no doorway, lock or exit in them: a door at the front of
        // the room would open 3 m above its floor, and one in the screen wall
        // would open through the screen.
        for (int t = 0; t < AUD_N; t++) {
            const int sides[4][4] = { { t, 0, t, -1 }, { t, m, t, m + 1 }, { 0, t, -1, t }, { m, t, m + 1, t } };
            const int screenWall[4] = { t, AUD_BACKSTAGE - 1, t, AUD_BACKSTAGE };
            for (const auto &sd : sides) protectEdge(d, sd);
            if (t > 0 && t < m) protectEdge(d, screenWall);
        }
    } else {
        furnishLobby(d, rng);
    }
}

// Sunken lounges on Level 0, loading docks on Level 1 and Level 0's atria,
// on cells with no wall on any side. The relax pass at the end keeps every
// step walkable.
// Reads: wallN, wallW, pillar. Writes: elev.
void ChunkGen::drops() {
    // sunken lounges (L0) / loading docks (L1), never under walls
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

// Storeys: the stairwells, flights and atria joining this storey to the ones
// above and below. Stamped after rooms, furniture and floor drops and before
// the connectivity flood, so the flood routes round them. Their edges are
// marked in prot, and every later pass (connectivity, door thinning, the
// locked door, the exits) leaves protected edges alone, or the storeys
// disagree about a stairwell wall.
// Reads: qs. Writes: wallN, wallW, pillar, prop, elev, vflag, vfeat, prot,
// feats, nfeat.
void ChunkGen::storeys() {
    VertFeat fs[2];
    int nf = world.featuresFor(cx, cz, qs, fs, 2);
    for (int q = 0; q < nf; q++) world.stampFeature(d, fs[q], cx, cz);
}

// Level 94: every cell outside a house is open to the sky. On storey 1 the
// rest is a hole down to the ground.
// Reads: the houses (World::motionHouse), qs. Writes: vflag.
void ChunkGen::sky() {
    bool house[CCELLS][CCELLS] = {};
    for (int q = 0; q < 4; q++) {
        MotionHouse hs;
        if (!world.motionHouse(cx, cz, q, hs) || (qs != 0 && hs.storeys != 2)) continue;
        for (int i = hs.i0; i <= hs.i1; i++) for (int kk = hs.k0; kk <= hs.k1; kk++) house[i][kk] = true;
    }
    const uint8_t open = qs == 0 ? VF_OPENUP : (VF_OPENUP | VF_HOLE | VF_NOWALK);
    for (int i = 0; i < CCELLS; i++) for (int kk = 0; kk < CCELLS; kk++) if (!house[i][kk]) d.vflag[i][kk] |= open;
}

// The Manila Room: solid all round, one doorway in each side.
static void stampManila(ChunkData &d) {
    for (int t = MANILA_LO; t <= MANILA_HI; t++) {
        d.wallN[t][MANILA_LO] = d.wallN[t][MANILA_HI + 1] = WALL_SOLID;
        d.wallW[MANILA_LO][t] = d.wallW[MANILA_HI + 1][t] = WALL_SOLID;
    }
    d.wallN[7][MANILA_LO] = d.wallN[8][MANILA_HI + 1] = WALL_DOOR;
    d.wallW[MANILA_LO][8] = d.wallW[MANILA_HI + 1][7] = WALL_DOOR;
}

// The Manila Room (Level 0), with a cleared margin round it so every door
// opens onto floor. Stamped before the connectivity flood so the flood sees
// it. Its solid walls are protected, so connectivity, door thinning and the
// exit put no doorway in them. Its four doorways are not: the locked-door
// pass skips them itself, and protecting them would take them out of its
// list of doorways and change which door it draws in every Manila chunk.
// The room used to be stamped a second time after the exit instead; over
// 248,172 Manila chunks (seeds 1-400, visits 0-2, storeys -2 to 2) the second
// stamp changed none.
// Reads: World::manilaChunk. Writes: wallN, wallW, pillar, prop, propRot,
// elev, prot, manila.
void ChunkGen::manila() {
    d.manila = world.manilaChunk(cx, cz, qs);
    if (!d.manila) return;
    for (int i = MANILA_LO - 2; i <= MANILA_HI + 2; i++)
        for (int kk = MANILA_LO - 2; kk <= MANILA_HI + 2; kk++) {
            d.pillar[i][kk] = 0; d.prop[i][kk] = PROP_NONE; d.elev[i][kk] = 0;
            if (kk > MANILA_LO - 2) d.wallN[i][kk] = WALL_NONE;
            if (i > MANILA_LO - 2) d.wallW[i][kk] = WALL_NONE;
        }
    stampManila(d);
    for (int t = MANILA_LO; t <= MANILA_HI; t++)
        for (int kk : { MANILA_LO, MANILA_HI + 1 }) {
            if (d.wallN[t][kk] == WALL_SOLID) d.prot[t][kk] |= 1;
            if (d.wallW[kk][t] == WALL_SOLID) d.prot[kk][t] |= 2;
        }
    d.prop[7][7] = PROP_MANILA_TABLE; d.propRot[7][7] = 0;
}

// The district's landmark, in the chunk that holds its centre: a 3 x 3 block
// of plain floor at one height, as near the centre as can be found within
// LANDMARK_SEARCH cells, cleared of walls, pillars and props, with the machine
// in its middle. Not in the spawn chunk, which the spawn pass clears later.
// It runs before connectivity: clearing only opens the block, and the eight
// cells round the machine stay joined to each other, so nothing that reached
// the middle cell before is cut off.
// Reads: vflag, pool, elev, manila, the district. Writes: wallN, wallW,
// pillar, prop, propRot.
void ChunkGen::landmark() {
    const int LANDMARK_SEARCH = 4;
    int ci, ck;
    if ((cx == 0 && cz == 0) || !world.landmarkCell(cx, cz, ci, ck)) return;
    auto blockFits = [&](int bi, int bk) {
        if (bi < 2 || bk < 2 || bi > CCELLS - 3 || bk > CCELLS - 3) return false;
        for (int x = bi - 1; x <= bi + 1; x++)
            for (int z = bk - 1; z <= bk + 1; z++) {
                if (d.vflag[x][z] || d.pool[x][z] || d.elev[x][z] != d.elev[bi][bk]) return false;
                if (d.manila && x >= MANILA_LO - 2 && x <= MANILA_HI + 2 && z >= MANILA_LO - 2 && z <= MANILA_HI + 2)
                    return false;
            }
        return true;
    };
    // Rings out from the centre cell, nearest first along each ring.
    int bi = -1, bk = -1;
    for (int r = 0; r <= LANDMARK_SEARCH && bi < 0; r++)
        for (int dz = -r; dz <= r && bi < 0; dz++)
            for (int dx = -r; dx <= r && bi < 0; dx++) {
                if (std::max(abs(dx), abs(dz)) != r) continue;
                if (blockFits(ci + dx, ck + dz)) { bi = ci + dx; bk = ck + dz; }
            }
    if (bi < 0) return;
    for (int x = bi - 1; x <= bi + 1; x++)
        for (int z = bk - 1; z <= bk + 1; z++) {
            d.pillar[x][z] = 0; d.prop[x][z] = PROP_NONE; d.propRot[x][z] = 0;
            if (z > bk - 1) d.wallN[x][z] = WALL_NONE;   // the block's inner edges
            if (x > bi - 1) d.wallW[x][z] = WALL_NONE;
        }
    const uint32_t h = ih(cx * CCELLS + bi, cz * CCELLS + bk, sseed() ^ 0x1A4D3A4Bu);
    d.prop[bi][bk] = PROP_LANDMARK;
    d.propRot[bi][bk] = (uint8_t)((h & 3) | ((int)dist << PROP_LANDMARK_SHIFT));
}

// Connectivity: a doorway across any edge with separate regions either side,
// and up to three doorways on each of the chunk's two seams.
// Reads: wallN, wallW, pillar, prop, vflag, prot. Writes: wallN, wallW.
void ChunkGen::connectivity() {
    // The passes above cannot see each other: a wall run can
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
}

// Door thinning: one of each pair of adjacent doorways closed, or moved
// along its wall line where closing it would cut the floor in two.
// Reads: wallN, wallW, pillar, prop, pool, elev, vflag, prot. Writes: wallN,
// wallW.
void ChunkGen::thinning() {
    // Three passes punch doorways blind of each other and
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
}

// The locked door and its key.
// Reads: wallN, wallW, pillar, prop, pool, elev, vflag, prot, manila.
// Writes: wallN, wallW, lockI, lockK, lockWest, keyI, keyK.
void ChunkGen::lock() {
    // About a third of chunks lock one interior doorway and
    // leave its key within 6 cells. The key goes on the side already reachable, which
    // only the flood can tell, so both are stored in the chunk. A lock may strand at
    // most CLOSET_MAX cells (a closet) or nothing (a shortcut).
    // Level 94 has none: a house locked at nightfall is a trap.
    if ((hash64(k ^ 0x10CCEDULL ^ (uint64_t)sseed()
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
}

// The exit: one chunk in 16 (4 in the theater, 8 on Level 94, every chunk
// with BACKROOMS_EXITS) turns a wall edge into an exit.
// Reads: wallN, wallW, prot, the houses. Writes: wallN, wallW, pillar, prop.
void ChunkGen::exits() {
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
            if (!world.motionHouse(cx, cz, q, hs)) continue;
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
}

// Vending machines turned to stand against a wall.
// Reads: prop, wallN, wallW, the lifts. Writes: propRot.
void ChunkGen::vending() {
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
}

// The Poolrooms have no door frames: their doorways are plain gaps.
// Reads and writes: wallN, wallW.
void ChunkGen::poolDoors() {
    for (int i = 0; i < CCELLS; i++) for (int kk = 0; kk < CCELLS; kk++) {
        if (d.wallN[i][kk] == WALL_DOOR) d.wallN[i][kk] = WALL_NONE;
        if (d.wallW[i][kk] == WALL_DOOR) d.wallW[i][kk] = WALL_NONE;
    }
}

// The spawn room: chunk (0, 0) on storey 0, where every run wakes, cleared
// to open floor. Not the Poolrooms (the landing pass) or Level 94, whose
// hills and houses are a function of position alone: clearing a patch would
// leave a pit in a valley and half a house.
// Writes: wallN, wallW, pillar, prop, pool, elev.
void ChunkGen::spawn() {
    if (cx == 0 && cz == 0 && qs == 0) {
        for (int i = 5; i <= 10; i++) for (int kk = 5; kk <= 10; kk++) {
            d.wallN[i][kk] = d.wallW[i][kk] = d.pillar[i][kk] = d.prop[i][kk] = d.pool[i][kk] = 0;
            d.elev[i][kk] = 0;
        }
        if (exitTest) { d.wallN[6][11] = WALL_SOLID; d.wallN[7][11] = WALL_EXIT; d.wallN[8][11] = WALL_SOLID; }
    }
}

// The Poolrooms' arrival: a dry landing facing the baths in chunk (0, 0).
// Writes: wallN, wallW, pool, elev.
void ChunkGen::landing() {
    if (cx==0 && cz==0) {
        for (int i=7;i<=9;++i) for (int z=7;z<=9;++z) {
            d.pool[i][z]=0;d.elev[i][z]=0;
            d.wallN[i][z]=d.wallW[i][z]=WALL_NONE;
        }
    }
}

// Steps relaxed to MAX_STEP. Not the Poolrooms (pools are exempt from the
// step rule) or the theater (below).
// Reads and writes: elev.
void ChunkGen::relax() {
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
    for (int pass = 0; pass < 10; pass++) {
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

// The levels a pass runs on, as a mask of 1 << level.
constexpr unsigned ON(int lv) { return 1u << lv; }
constexpr unsigned ALL = (1u << NLEVELS) - 1;

struct GenPass {
    const char *name;
    unsigned levels;
    void (ChunkGen::*run)();
};

// The passes, in the order they run. A pass that draws from the shared Rng
// runs on every level whose later passes draw from it, even where a later
// pass clears what it made: the wall runs, rooms, pillars and props on the
// Poolrooms, the theater, the casino and Level 94 are cleared, and their
// draws keep the seam doorways and the lock where they were.
const GenPass GEN_PASSES[] = {
    { "clear",          ALL,                                   &ChunkGen::clear },
    { "wall runs",      ALL,                                   &ChunkGen::wallRuns },
    { "rooms",          ALL,                                   &ChunkGen::rooms },
    { "seam baffles",   ALL & ~ON(POOLROOMS),                  &ChunkGen::baffles },
    { "pillars",        ALL,                                   &ChunkGen::pillars },
    { "props",          ALL,                                   &ChunkGen::props },
    { "poolrooms",      ON(POOLROOMS),                         &ChunkGen::poolrooms },
    { "casino",         ON(CASINO),                            &ChunkGen::casino },
    { "hills and houses", ON(MOTION),                          &ChunkGen::motion },
    { "theater",        ON(THEATER),                           &ChunkGen::theater },
    { "floor drops",    ON(0) | ON(1),                         &ChunkGen::drops },
    { "storeys",        ALL,                                   &ChunkGen::storeys },
    { "open sky",       ON(MOTION),                            &ChunkGen::sky },
    { "manila room",    ON(0),                                 &ChunkGen::manila },
    { "landmark",       ON(0) | ON(1) | ON(LEVEL_FUN),         &ChunkGen::landmark },
    { "connectivity",   ALL,                                   &ChunkGen::connectivity },
    { "door thinning",  ALL,                                   &ChunkGen::thinning },
    { "locked door",    ALL & ~ON(POOLROOMS) & ~ON(MOTION),    &ChunkGen::lock },
    { "exit",           ALL,                                   &ChunkGen::exits },
    { "vending turn",   ALL,                                   &ChunkGen::vending },
    { "pool doorways",  ON(POOLROOMS),                         &ChunkGen::poolDoors },
    { "spawn room",     ALL & ~ON(POOLROOMS) & ~ON(MOTION),    &ChunkGen::spawn },
    { "pool landing",   ON(POOLROOMS),                         &ChunkGen::landing },
    { "step relax",     ALL & ~ON(POOLROOMS) & ~ON(THEATER),   &ChunkGen::relax },
};

} // namespace

void World::generate(ChunkData &d, int cx, int cz) {
    ChunkGen g(*this, d, cx, cz);
    for (const GenPass &p : GEN_PASSES)
        if (p.levels & ON(level)) (g.*p.run)();
}
