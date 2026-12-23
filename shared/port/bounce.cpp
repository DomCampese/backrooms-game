#include "../core/fp_strict.h"
#include "bounce.h"
#include "../core/layout.h"
#include "../core/world.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace {

// The occupancy snapshot's own-storey byte, open (0) off the grid.
struct Occ {
    const unsigned char *b; int n, oi, ok;
    int at(int ci, int ck) const {
        int x = ci - oi, z = ck - ok;
        if (x < 0 || z < 0 || x >= n || z >= n) return 0;
        return b[(z * n + x) * 4];
    }
};

// Does light pass in a straight line from a to b (metres)? The shader's 2D
// march (lightVis), without its pillars: a pillar's shadow is the direct
// light's business, and bounce goes round it.
bool sees(const Occ &o, float ax, float az, float bx, float bz) {
    float dx = bx - ax, dz = bz - az;
    float len = sqrtf(dx * dx + dz * dz);
    if (len < 1e-4f) return true;
    dx /= len; dz /= len;
    // Start 1 cm along: fittings sit on cell corners, and a march started on
    // a corner crosses its edges at t = 0 (AGENTS.md, texture filtering).
    ax += dx * 0.01f; az += dz * 0.01f; len -= 0.01f;
    int ci = (int)floorf(ax / CELL), ck = (int)floorf(az / CELL);
    const int ei = (int)floorf(bx / CELL), ek = (int)floorf(bz / CELL);
    const int si = dx > 0 ? 1 : -1, sk = dz > 0 ? 1 : -1;
    const float tdx = fabsf(dx) > 1e-6f ? CELL / fabsf(dx) : 1e9f, tdz = fabsf(dz) > 1e-6f ? CELL / fabsf(dz) : 1e9f;
    float tx = fabsf(dx) > 1e-6f ? ((si > 0 ? (ci + 1) * CELL : ci * CELL) - ax) / dx : 1e9f;
    float tz = fabsf(dz) > 1e-6f ? ((sk > 0 ? (ck + 1) * CELL : ck * CELL) - az) / dz : 1e9f;
    for (int step = 0; step < 32 && (ci != ei || ck != ek); step++) {
        if (tx < tz) {
            if (tx > len) break;
            int ni = ci + si;
            if (o.at(si > 0 ? ni : ci, ck) & OCC_WALL_W) return false;
            ci = ni; tx += tdx;
        } else {
            if (tz > len) break;
            int nk = ck + sk;
            if (o.at(ci, sk > 0 ? nk : ck) & OCC_WALL_N) return false;
            ck = nk; tz += tdz;
        }
    }
    return true;
}

// One step of spreading: each cell takes the mean of itself (twice) and its
// four neighbours, a neighbour behind a wall counting as itself. A closed room
// keeps its light; an open edge shares it.
void spread(const Occ &o, int n, const std::vector<Vec3> &in, std::vector<Vec3> &out) {
    for (int z = 0; z < n; z++) for (int x = 0; x < n; x++) {
        const int ci = o.oi + x, ck = o.ok + z, i = z * n + x;
        const Vec3 self = in[i];
        Vec3 s = { self.x * 2, self.y * 2, self.z * 2 };
        const bool open[4] = {
            x > 0 && !(o.at(ci, ck) & OCC_WALL_W),          // west
            x + 1 < n && !(o.at(ci + 1, ck) & OCC_WALL_W),  // east
            z > 0 && !(o.at(ci, ck) & OCC_WALL_N),          // north
            z + 1 < n && !(o.at(ci, ck + 1) & OCC_WALL_N),  // south
        };
        const int nb[4] = { i - 1, i + 1, i - n, i + n };
        for (int k = 0; k < 4; k++) {
            const Vec3 v = open[k] ? in[nb[k]] : self;
            s.x += v.x; s.y += v.y; s.z += v.z;
        }
        out[i] = { s.x / 6, s.y / 6, s.z / 6 };
    }
}

}  // namespace

void buildBounce(World &w, const unsigned char *occ, int n, int originI, int originK, unsigned char *out) {
    const int lv = w.level;
    const Vec3 alb = BOUNCE_ALBEDO[lv];
    std::fill(out, out + (size_t)n * n * 4, (unsigned char)0);
    if (alb.x + alb.y + alb.z <= 0.0f) return;
    const LevelCfg &cfg = LEVELS[lv];
    const float ls = cfg.ls;
    const Occ o{ occ, n, originI, originK };

    // The fittings over the grid and a ring round it, looked up once each.
    const float x0 = originI * CELL, z0 = originK * CELL, side = n * CELL;
    const int g0 = (int)floorf(x0 / ls) - 2, h0 = (int)floorf(z0 / ls) - 2;
    const int gn = (int)ceilf(side / ls) + 5;
    std::vector<float> lit((size_t)gn * gn, 0.0f), ly((size_t)gn * gn, 0.0f);
    for (int b = 0; b < gn; b++) for (int a = 0; a < gn; a++) {
        const LightFitting f = fittingAt(w, g0 + a, h0 + b);
        if (f.dead || f.gap != FittingGap::None) continue;
        // a switch, a shot or an opening above takes it out (OCC_NO_FITTING
        // on the cell whose min corner it is centred on)
        if (o.at((int)floorf(f.pos.x / CELL + 0.5f), (int)floorf(f.pos.z / CELL + 0.5f)) & OCC_NO_FITTING) continue;
        lit[(size_t)b * gn + a] = f.output;
        ly[(size_t)b * gn + a] = f.pos.y;
    }

    // Direct light on each cell's floor: roomLight's panel term for an
    // up-facing surface, with the wall march for its shadow.
    std::vector<Vec3> e((size_t)n * n), t((size_t)n * n), acc((size_t)n * n, Vec3{ 0, 0, 0 });
    for (int z = 0; z < n; z++) for (int x = 0; x < n; x++) {
        const int ci = originI + x, ck = originK + z;
        const float px = (ci + 0.5f) * CELL, pz = (ck + 0.5f) * CELL, py = w.floorY(ci, ck);
        const int bx = (int)floorf((px - ls * 0.5f) / ls + 0.5f), bz = (int)floorf((pz - ls * 0.5f) / ls + 0.5f);
        float sum = 0.0f;
        for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) {
            const int a = bx + dx - g0, b = bz + dz - h0;
            if (a < 0 || b < 0 || a >= gn || b >= gn) continue;
            const float out1 = lit[(size_t)b * gn + a];
            if (out1 <= 0.0f) continue;
            const float lx = (bx + dx) * ls + ls * 0.5f, lz = (bz + dz) * ls + ls * 0.5f, fy = ly[(size_t)b * gn + a];
            const float wx = clampf((1.5f * ls - fabsf(lx - px)) / (0.20f * 1.5f * ls), 0.0f, 1.0f);
            const float wz = clampf((1.5f * ls - fabsf(lz - pz)) / (0.20f * 1.5f * ls), 0.0f, 1.0f);
            if (wx <= 0.0f || wz <= 0.0f) continue;
            if (!sees(o, lx, lz, px, pz)) continue;
            const float cx = clampf(px, lx - PANEL_HALF, lx + PANEL_HALF), cz = clampf(pz, lz - PANEL_HALF, lz + PANEL_HALF);
            const float vx = cx - px, vy = fy - py, vz = cz - pz;
            const float d2 = vx * vx + vy * vy + vz * vz;
            const float d = sqrtf(fmaxf(d2, 1e-6f));
            const float wp = clampf(PANEL_HALF / sqrtf(d2 + PANEL_HALF * PANEL_HALF), 0.10f, 0.80f);
            const float ndl = clampf((vy / d + wp) / (1.0f + wp), 0.0f, 1.0f);
            sum += out1 / (1.0f + 0.22f * d2) * 5.4f * cfg.lightMul * ndl
                 * (wx * wx * (3 - 2 * wx)) * (wz * wz * (3 - 2 * wz));
        }
        e[(size_t)z * n + x] = { sum * cfg.lightCol.x * alb.x, sum * cfg.lightCol.y * alb.y, sum * cfg.lightCol.z * alb.z };
    }

    // Spread it: light reflected off the floor lights the ceiling and walls of
    // its room, which light the floor again, and some goes out of the door.
    // Each two steps reach about a cell further; the weights fall off so a
    // room's own light dominates and the next room gets a share.
    static const float WEIGHT[4] = { 1.0f, 0.45f, 0.20f, 0.08f };
    const float wsum = WEIGHT[0] + WEIGHT[1] + WEIGHT[2] + WEIGHT[3];
    for (int pass = 0; pass < 4; pass++) {
        spread(o, n, e, t);
        spread(o, n, t, e);
        for (size_t i = 0; i < e.size(); i++) {
            acc[i].x += e[i].x * WEIGHT[pass]; acc[i].y += e[i].y * WEIGHT[pass]; acc[i].z += e[i].z * WEIGHT[pass];
        }
    }
    for (size_t i = 0; i < acc.size(); i++) {
        const float c[3] = { acc[i].x / wsum, acc[i].y / wsum, acc[i].z / wsum };
        for (int k = 0; k < 3; k++)
            out[i * 4 + k] = (unsigned char)lrintf(255.0f * sqrtf(clampf(c[k] / BOUNCE_RANGE, 0.0f, 1.0f)));
        out[i * 4 + 3] = 255;
    }
}
