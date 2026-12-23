#include "../core/fp_strict.h"
#include "chunk_mesh.h"
#include "mesh_builder.h"
#include "atlas.h"     // FIXTURES and the vending machine's door: where each sits in the atlas
#include "palette.h"
#include "../core/hash.h"
#include "../core/floorplan.h"
#include "../core/layout.h"
#include "../core/level_rules.h"
#include "levels.h"     // CEIL_BOARD: the suspended ceiling's grid
#include <algorithm>
#include <cmath>

// Door trim: an architrave 24 mm proud of the wall face, and the threshold
// strip. Both sample the plain metal at (0.375, 0.75), as addSolidBox does.
static const float TRIM_T = 0.024f;
static const Rgba TRIM_COL = { 176, 170, 152, 254 };   // painted trim, no relief bump
static const Rgba SILL_COL = { 138, 136, 130, 254 };   // dulled metal threshold
// A locked door's leaf and lock plate. Alpha 254: opaque, but below the
// shader's relief threshold, or the flat slab takes the world-space bump.
static const Rgba LEAF_COL = { 150, 128, 96, 254 };
static const Rgba LOCK_COL = { 206, 194, 140, 254 };

// Baked contact-shadow tint. The AO strip texture carries the falloff in its
// alpha, so every crease and furniture shadow shares this colour.
static const Rgba AO_TINT = { 10, 9, 9, 255 };

// A rounded contact shadow for props and pillars: a solid footprint and a skirt
// that samples the AO gradient down to zero at its outer edge.
static void addContactShadow(MB &ao, float pcx, float pcz, float ey, float rot,
                             float hx2, float hz2) {
    float ca = cosf(rot), sa = sinf(rot);
    const float S = 0.24f;                    // how far the falloff reaches
    const float d = S * 0.7071f;              // the corner, cut across
    const Vec3 up = { 0, 1, 0 };
    auto P = [&](float lx, float lz) {
        return Vec3{ pcx + lx * ca - lz * sa, ey + 0.006f, pcz + lx * sa + lz * ca };
    };
    // the footprint: the darkest end of the gradient
    ao.quad(P(-hx2,-hz2), P(hx2,-hz2), P(hx2,hz2), P(-hx2,hz2), up,
            {0,0},{1,0},{1,0},{0,0}, AO_TINT);
    // four skirts fading outward, each wound the same way round as the core
    const float sd[4][6] = {
        {  hx2,-hz2, -hx2,-hz2,  0,  -S },
        {  hx2, hz2,  hx2,-hz2,  S,   0 },
        { -hx2, hz2,  hx2, hz2,  0,   S },
        { -hx2,-hz2, -hx2, hz2, -S,   0 },
    };
    for (auto &e : sd)
        ao.quad(P(e[0], e[1]), P(e[2], e[3]),
                P(e[2] + e[4], e[3] + e[5]), P(e[0] + e[4], e[1] + e[5]), up,
                {0,0},{1,0},{1,1},{0,1}, AO_TINT);
    // and the corners, so the skirt closes without notches
    const float cn[4][4] = {
        {  hx2,  hz2,  1,  1 }, { -hx2,  hz2, -1,  1 },
        { -hx2, -hz2, -1, -1 }, {  hx2, -hz2,  1, -1 },
    };
    for (auto &c2 : cn) {
        Vec3 inner = P(c2[0], c2[1]);
        Vec3 pxv = P(c2[0] + c2[2] * S, c2[1]);
        Vec3 pmv = P(c2[0] + c2[2] * d, c2[1] + c2[3] * d);
        Vec3 pzv = P(c2[0], c2[1] + c2[3] * S);
        bool xFirst = (c2[2] * c2[3]) > 0;    // keeps the winding consistent
        Vec3 a1 = xFirst ? pxv : pzv, b1 = xFirst ? pzv : pxv;
        ao.tri(inner, a1, pmv, up, {0,0},{0,1},{1,1}, AO_TINT);
        ao.tri(inner, pmv, b1, up, {0,0},{1,1},{0,1}, AO_TINT);
    }
}

// A mesh builder that also knows how wall paper maps onto height. tileV:
// metres of wall one texture tile spans; 3 for a repeating pattern, Level 1's
// wall height because its concrete carries a damp band and pour joints at real
// heights (a 3 m repeat draws a second tide line under its 4.2 m slab).
// tallPaper (storeyed levels): a wall past one tile continues from the tile's
// clean middle a whole number of repeats down, so no second baseboard runs round
// a stair shaft at 3 m. Elsewhere a tall wall repeats its tile.
struct WallBuilder : MB {
    float tileV = 3.0f;
    bool tallPaper = false;
};
// The wallpaper's V at a height, for tallPaper.
static float wallV(float y, float tileV) { return y <= tileV + 1e-4f ? 1 - y / tileV : 1 - (y - tileV * 0.5f) / tileV; }
// A face over a void (an upper storey's wall seen from the shaft below) stands
// on no floor, so it shows no baseboard: it takes the tile's clean band, 0.75 m
// to 2.25 m, repeating by whole chevrons, split wherever that band wraps.
static void voidFace(WallBuilder &mb, Vec3 a0, Vec3 a1, Vec3 n, float ua, float ub, float y0, float y1, Rgba w) {
    auto T = [](float y) { return 0.75f + fmodf(y + 0.57f + 150.0f, 1.5f); };
    float y = y0;
    while (y < y1 - 1e-4f) {
        float next = y + (2.25f - T(y));             // where the band wraps
        float yb = std::min(y1, next);
        float va = 1 - T(y) / mb.tileV, vb = 1 - (T(y) + (yb - y)) / mb.tileV;
        mb.quad({a0.x,y,a0.z},{a1.x,y,a1.z},{a1.x,yb,a1.z},{a0.x,yb,a0.z}, n, {ua,va},{ub,va},{ub,vb},{ua,vb}, w);
        y = yb;
    }
}
// skip bits: 1 = -z face, 2 = +z face, 4 = -x face, 8 = +x face. Wall runs
// overlap their neighbours by WT so corners close, which buries the end caps in
// the next box; skip a buried cap or it z-fights into a vertical seam.
// voidFaces: which faces look into a hole (same bits).
static void addBoxSides(WallBuilder &mb, float x0, float y0, float z0, float x1, float y1, float z1,
                        bool bottomFace = false, int skip = 0, Rgba w = RGBA_WHITE, int voidFaces = 0) {
    if (mb.tallPaper && voidFaces) {
        if (!(skip & 1) && (voidFaces & 1)) voidFace(mb, {x0,0,z0}, {x1,0,z0}, {0,0,-1}, x0/3, x1/3, y0, y1, w);
        if (!(skip & 2) && (voidFaces & 2)) voidFace(mb, {x1,0,z1}, {x0,0,z1}, {0,0,1}, x1/3, x0/3, y0, y1, w);
        if (!(skip & 4) && (voidFaces & 4)) voidFace(mb, {x0,0,z1}, {x0,0,z0}, {-1,0,0}, z1/3, z0/3, y0, y1, w);
        if (!(skip & 8) && (voidFaces & 8)) voidFace(mb, {x1,0,z0}, {x1,0,z1}, {1,0,0}, z0/3, z1/3, y0, y1, w);
        addBoxSides(mb, x0, y0, z0, x1, y1, z1, bottomFace, skip | voidFaces, w, 0);
        return;
    }
    if (!mb.tallPaper) {
        float va = 1 - y0 / mb.tileV, vb = 1 - y1 / mb.tileV;
        if (!(skip & 1))
            mb.quad({x0,y0,z0},{x1,y0,z0},{x1,y1,z0},{x0,y1,z0},{0,0,-1},{x0/3,va},{x1/3,va},{x1/3,vb},{x0/3,vb},w);
        if (!(skip & 2))
            mb.quad({x1,y0,z1},{x0,y0,z1},{x0,y1,z1},{x1,y1,z1},{0,0,1},{x1/3,va},{x0/3,va},{x0/3,vb},{x1/3,vb},w);
        if (!(skip & 4))
            mb.quad({x0,y0,z1},{x0,y0,z0},{x0,y1,z0},{x0,y1,z1},{-1,0,0},{z1/3,va},{z0/3,va},{z0/3,vb},{z1/3,vb},w);
        if (!(skip & 8))
            mb.quad({x1,y0,z0},{x1,y0,z1},{x1,y1,z1},{x1,y1,z0},{1,0,0},{z0/3,va},{z1/3,va},{z1/3,vb},{z0/3,vb},w);
        if (bottomFace)
            mb.quad({x0,y0,z0},{x1,y0,z0},{x1,y0,z1},{x0,y0,z1},{0,-1,0},{x0/3,z0/3},{x1/3,z0/3},{x1/3,z1/3},{x0/3,z1/3},w);
        return;
    }
    if (y0 < mb.tileV - 0.01f && y1 > mb.tileV + 0.01f) {   // straddles the tile: split it there
        addBoxSides(mb, x0, y0, z0, x1, mb.tileV, z1, bottomFace, skip, w, 0);
        addBoxSides(mb, x0, mb.tileV, z0, x1, y1, z1, false, skip, w, 0);
        return;
    }
    float va = wallV(y0, mb.tileV), vb = wallV(y1, mb.tileV);
    if (y0 >= mb.tileV - 0.01f) { va = 1 - (y0 - mb.tileV * 0.5f) / mb.tileV; vb = 1 - (y1 - mb.tileV * 0.5f) / mb.tileV; }
    if (!(skip & 1))
        mb.quad({x0,y0,z0},{x1,y0,z0},{x1,y1,z0},{x0,y1,z0},{0,0,-1},{x0/3,va},{x1/3,va},{x1/3,vb},{x0/3,vb},w);
    if (!(skip & 2))
        mb.quad({x1,y0,z1},{x0,y0,z1},{x0,y1,z1},{x1,y1,z1},{0,0,1},{x1/3,va},{x0/3,va},{x0/3,vb},{x1/3,vb},w);
    if (!(skip & 4))
        mb.quad({x0,y0,z1},{x0,y0,z0},{x0,y1,z0},{x0,y1,z1},{-1,0,0},{z1/3,va},{z0/3,va},{z0/3,vb},{z1/3,vb},w);
    if (!(skip & 8))
        mb.quad({x1,y0,z0},{x1,y0,z1},{x1,y1,z1},{x1,y1,z0},{1,0,0},{z0/3,va},{z1/3,va},{z1/3,vb},{z0/3,vb},w);
    if (bottomFace)
        mb.quad({x0,y0,z0},{x1,y0,z0},{x1,y0,z1},{x0,y0,z1},{0,-1,0},{x0/3,z0/3},{x1/3,z0/3},{x1/3,z1/3},{x0/3,z1/3},w);
}

// ---- rails: a papered knee wall under a timber cap. The top runs from top0 to
// top1 along the edge, so the same builder does the level rail round a hole and
// the balustrade that climbs a flight's nosing line. `bottom` closes the
// underside, seen only from below the opening.
static const Rgba RAIL_CAP = { 104, 80, 46, 254 };
static void addRailRun(WallBuilder &wa, MB &pr, float ax, float az, float bx, float bz,
                       float base, float top0, float top1, bool bottom, int voidSide = 0) {
    float dx = bx - ax, dz = bz - az, len = sqrtf(dx * dx + dz * dz);
    if (len < 1e-4f) return;
    float ux = dx / len, uz = dz / len, nx = -uz, nz = ux;
    const float cap = 0.055f, capW = RAIL_T + 0.02f;
    bool alongX = fabsf(ux) > 0.5f;
    auto P = [&](float a, float side, float y) { return Vec3{ ax + ux * a + nx * side, y, az + uz * a + nz * side }; };
    auto U = [&](float a) { return (alongX ? ax + ux * a : az + uz * a) / 3.0f; };
    auto V = [&](float y) { return 1.0f - y / wa.tileV; };
    float w0 = top0 - cap, w1 = top1 - cap;   // the paper stops under the cap
    for (int sg = -1; sg <= 1; sg += 2) {
        float sd = sg * RAIL_T;
        // The face over a hole tops the bulkhead below it: no baseboard, and the
        // paper continues from the bulkhead's (the soffit in bakeChunk).
        auto Vs = [&](float y) { return sg == voidSide ? 1.0f - (y + 2.0f) / wa.tileV : V(y); };
        wa.quad(P(0, sd, base), P(len, sd, base), P(len, sd, w1), P(0, sd, w0), { nx * sg, 0, nz * sg },
                { U(0), Vs(base) }, { U(len), Vs(base) }, { U(len), Vs(w1) }, { U(0), Vs(w0) }, RGBA_WHITE);
    }
    for (int e = 0; e < 2; e++) {   // the two ends, square across
        float a = e ? len : 0, w = e ? w1 : w0, sg = e ? 1.0f : -1.0f;
        wa.quad(P(a, -RAIL_T, base), P(a, RAIL_T, base), P(a, RAIL_T, w), P(a, -RAIL_T, w), { ux * sg, 0, uz * sg },
                { 0, V(base) }, { 0.05f, V(base) }, { 0.05f, V(w) }, { 0, V(w) }, RGBA_WHITE);
    }
    if (bottom)
        wa.quad(P(0, -RAIL_T, base), P(len, -RAIL_T, base), P(len, RAIL_T, base), P(0, RAIL_T, base), { 0, -1, 0 },
                { U(0), 0 }, { U(len), 0 }, { U(len), 0.05f }, { U(0), 0.05f }, RGBA_WHITE);
    // The cap: a timber slab a little proud of both faces, sloping with the top.
    const Vec2 m = PLAIN_UV;
    float slope = (top1 - top0) / len, sn = 1.0f / sqrtf(1 + slope * slope);
    Vec3 up = { -ux * slope * sn, sn, -uz * slope * sn };
    pr.quad(P(0, -capW, top0), P(len, -capW, top1), P(len, capW, top1), P(0, capW, top0), up, m, m, m, m, RAIL_CAP);
    for (int sg = -1; sg <= 1; sg += 2) {
        float sd = sg * capW;
        pr.quad(P(0, sd, w0), P(len, sd, w1), P(len, sd, top1), P(0, sd, top0), { nx * sg, 0, nz * sg }, m, m, m, m, RAIL_CAP);
    }
    pr.quad(P(0, -capW, w0), P(len, -capW, w1), P(len, capW, w1), P(0, capW, w0), { -up.x, -up.y, -up.z }, m, m, m, m, RAIL_CAP);
    for (int e = 0; e < 2; e++) {
        float a = e ? len : 0, w = e ? w1 : w0, t = e ? top1 : top0, sg = e ? 1.0f : -1.0f;
        pr.quad(P(a, -capW, w), P(a, capW, w), P(a, capW, t), P(a, -capW, t), { ux * sg, 0, uz * sg }, m, m, m, m, RAIL_CAP);
    }
}

// ---- stairs. One step: a solid block from the floor to its tread, carpeted on
// tread and riser, with an aluminium nosing. Built in the feature's local frame
// (u across, v along, y up) through `to`, a rotation, so normals stay
// unmirrored.
static const Rgba NOSING_COL = { 168, 160, 138, 254 };
template <class ToWorld>
static void addStep(MB &fl, MB &pr, ToWorld to, float u0, float u1, float va, float vb, float y0, float y1,
                    bool risesPlusV, bool sides) {
    // va..vb along the rise; the riser is on the downhill face
    float vr = risesPlusV ? va : vb;            // where the riser stands
    float vs = risesPlusV ? -1.0f : 1.0f;       // which way it faces, in v
    auto W = [&](float u, float y, float v) { return to(u, y, v); };
    auto uvOf = [](Vec3 p) { return Vec2{ p.x / 2, p.z / 2 }; };
    Vec3 t0 = W(u0, y1, va), t1 = W(u1, y1, va), t2 = W(u1, y1, vb), t3 = W(u0, y1, vb);
    fl.quad(t0, t1, t2, t3, { 0, 1, 0 }, uvOf(t0), uvOf(t1), uvOf(t2), uvOf(t3), RGBA_WHITE);
    Vec3 n0 = W(0, 0, 0), nv = W(0, 0, vs);
    Vec3 rn = { nv.x - n0.x, 0, nv.z - n0.z };
    Vec3 r0 = W(u0, y0, vr), r1 = W(u1, y0, vr), r2 = W(u1, y1, vr), r3 = W(u0, y1, vr);
    fl.quad(r0, r1, r2, r3, rn, { u0 / 2, y0 / 2 }, { u1 / 2, y0 / 2 }, { u1 / 2, y1 / 2 }, { u0 / 2, y1 / 2 }, RGBA_WHITE);
    if (sides) {
        for (int e = 0; e < 2; e++) {
            float u = e ? u1 : u0;
            Vec3 nu = W(e ? 1.0f : -1.0f, 0, 0);
            Vec3 sn = { nu.x - n0.x, 0, nu.z - n0.z };
            Vec3 s0 = W(u, y0, va), s1 = W(u, y0, vb), s2 = W(u, y1, vb), s3 = W(u, y1, va);
            fl.quad(s0, s1, s2, s3, sn, { va / 2, y0 / 2 }, { vb / 2, y0 / 2 }, { vb / 2, y1 / 2 }, { va / 2, y1 / 2 }, RGBA_WHITE);
        }
    }
    // the nosing: 40 mm of aluminium over the front edge of the tread
    if (y1 > 0.01f) {
        float a = vr, b = vr - vs * 0.04f;
        Vec3 q0 = W(u0 + 0.02f, y1 - 0.02f, std::min(a, b)), q1 = W(u1 - 0.02f, y1 + 0.004f, std::max(a, b));
        addSolidBox(pr, std::min(q0.x, q1.x), y1 - 0.02f, std::min(q0.z, q1.z),
                    std::max(q0.x, q1.x), y1 + 0.004f, std::max(q0.z, q1.z), NOSING_COL);
    }
}

// A Level 94 house's step (Flight::wooden): the same block as addStep, in the
// props mesh's wood, with a darker nosing board instead of aluminium. `shade`
// varies the boards from step to step.
template <class ToWorld>
static void addWoodStep(MB &pr, ToWorld to, float u0, float u1, float va, float vb, float y0, float y1,
                        bool risesPlusV, float shade) {
    const float WU0 = 0.51f, WV0 = 0.02f;   // props atlas: wood
    const float vr = risesPlusV ? va : vb, vs = risesPlusV ? -1.0f : 1.0f;
    const Rgba tread = { cl8(150 * shade), cl8(104 * shade), cl8(70 * shade), 255 };
    const Rgba riser = { cl8(118 * shade), cl8(82 * shade), cl8(56 * shade), 255 };
    auto uvU = [&](float u) { return WU0 + 0.02f + u * 0.11f; };
    Vec3 t0 = to(u0, y1, va), t1 = to(u1, y1, va), t2 = to(u1, y1, vb), t3 = to(u0, y1, vb);
    const float tv0 = WV0 + 0.02f, tv1 = tv0 + (vb - va) * 0.2f;
    pr.quad(t0, t1, t2, t3, { 0, 1, 0 }, { uvU(u0), tv0 }, { uvU(u1), tv0 }, { uvU(u1), tv1 }, { uvU(u0), tv1 }, tread);
    Vec3 n0 = to(0, 0, 0), nv = to(0, 0, vs);
    Vec3 rn = { nv.x - n0.x, 0, nv.z - n0.z };
    Vec3 r0 = to(u0, y0, vr), r1 = to(u1, y0, vr), r2 = to(u1, y1, vr), r3 = to(u0, y1, vr);
    const float rv0 = WV0 + 0.25f, rv1 = rv0 + (y1 - y0) * 0.2f;
    pr.quad(r0, r1, r2, r3, rn, { uvU(u0), rv0 }, { uvU(u1), rv0 }, { uvU(u1), rv1 }, { uvU(u0), rv1 }, riser);
    if (y1 > 0.01f) {
        const float a = vr, b = vr - vs * 0.03f;
        Vec3 q0 = to(u0 + 0.02f, y1 - 0.025f, std::min(a, b)), q1 = to(u1 - 0.02f, y1 + 0.006f, std::max(a, b));
        addSolidBox(pr, std::min(q0.x, q1.x), y1 - 0.025f, std::min(q0.z, q1.z),
                    std::max(q0.x, q1.x), y1 + 0.006f, std::max(q0.z, q1.z), Rgba{ 92, 62, 42, 254 });
    }
}

// Build one piece of furniture: boxes in the props mesh, a contact shadow in
// the AO mesh, and for the fallen tile a hole in the ceiling mesh. What
// collision stops at and a carton stands on is PROP_SHAPES' top (core/world.h).
static void addProp(const PropPlacement &site, int level, MB &pr, MB &ce, MB &ao, MB &fx) {
    const float pcx = site.x, pcz = site.z, rot = site.yaw, ey = site.floorY;
    const uint32_t h = site.hash;
    float r1 = (h & 0xFF) / 255.0f, r2 = ((h >> 8) & 0xFF) / 255.0f, r3 = ((h >> 16) & 0xFF) / 255.0f;
    // UV regions of the props atlas (makePropsTex). Cardboard has two: a carton's
    // side, and its top with the flap seam, tape and label.
    const float CU0=0.01f, CV0=0.004f, CU1=0.24f, CV1=0.58f;
    const float KU0=0.01f, KV0=0.61f, KU1=0.24f, KV1=0.99f;
    const float FU0=0.26f, FV0=0.02f, FU1=0.49f, FV1=0.48f;       // cabinet front
    const float MU0=0.26f, MV0=0.52f, MU1=0.49f, MV1=0.98f;       // plain metal
    enum class Surface { Metal, Wood, Fabric, Cardboard };
    float ca = cosf(rot), sa = sinf(rot);
    // a sub-box placed relative to the prop centre, turned with it
    auto part = [&](float ox, float oz, float hx2, float hz2, float y0, float y1,
                    Surface surface, Rgba tint) {
        float u0=MU0,v0=MV0,u1=MU1,v1=MV1;
        if (surface==Surface::Wood) {u0=0.51f;v0=0.02f;u1=0.99f;v1=0.48f;}
        if (surface==Surface::Fabric) {u0=0.51f;v0=0.52f;u1=0.99f;v1=0.98f;}
        float tu0=u0,tv0=v0,tu1=u1,tv1=v1;
        if (surface==Surface::Cardboard) {u0=CU0;v0=CV0;u1=CU1;v1=CV1;tu0=KU0;tv0=KV0;tu1=KU1;tv1=KV1;}
        addPropBox(pr, pcx+ox*ca-oz*sa, pcz+ox*sa+oz*ca, rot, hx2,hz2,y0,y1,
                   u0,v0,u1,v1,tu0,tv0,tu1,tv1,tint,
                   surface==Surface::Fabric ? 0.016f : surface==Surface::Wood ? 0.006f : 0.0f);
    };
    auto roundPart = [&](float ox,float oz,float r0,float r1,float y0,float y1,Rgba tint) {
        const Vec2 uv = PLAIN_UV;
        float cx=pcx+ox*ca-oz*sa,cz=pcz+ox*sa+oz*ca;
        for (int i=0;i<16;++i) {
            float a=TAU*i/16,b=TAU*(i+1)/16;
            Vec3 p0{cx+r0*cosf(a),y0,cz+r0*sinf(a)},p1{cx+r0*cosf(b),y0,cz+r0*sinf(b)};
            Vec3 p2{cx+r1*cosf(b),y1,cz+r1*sinf(b)},p3{cx+r1*cosf(a),y1,cz+r1*sinf(a)};
            float ny=(r0-r1)/std::max(0.001f,y1-y0),inv=1/sqrtf(1+ny*ny);
            pr.quad(p0,p1,p2,p3,{cosf((a+b)/2)*inv,ny*inv,sinf((a+b)/2)*inv},uv,uv,uv,uv,tint);
            pr.tri({cx,y1,cz},p3,p2,{0,1,0},uv,uv,uv,tint);
        }
    };
    const float top = PROP_SHAPES[site.kind].top;
    auto blob = [&](float hx, float hz) {
        addContactShadow(ao, pcx, pcz, ey, rot, hx, hz);
    };
    switch (site.kind) {
    case PROP_BOXES: {   // cartons; on LEVEL FUN wrapped like presents
        blob(0.40f, 0.40f);
        float bh = 0.55f + r1 * 0.2f, bhx = 0.34f + r2 * 0.08f;
        auto wrap = [&](int rot2) {
            if (level != LEVEL_FUN) return RGBA_WHITE;
            Rgba c = PARTY_RGBA[(h >> rot2) % 5];
            return Rgba{ cl8(c.r * 0.9f + 46), cl8(c.g * 0.9f + 46), cl8(c.b * 0.9f + 46), 255 };
        };
        addPropBox(pr, pcx + (r3 - 0.5f) * 0.5f, pcz + (r1 - 0.5f) * 0.5f, rot + r2,
                   bhx, bhx, ey, ey + bh, CU0, CV0, CU1, CV1, KU0, KV0, KU1, KV1, wrap(5));
        if (r2 > 0.35f)   // second box on top, skewed
            addPropBox(pr, pcx + (r3 - 0.5f) * 0.5f + 0.06f, pcz + (r1 - 0.5f) * 0.5f - 0.05f,
                       rot + r2 + 0.5f, bhx * 0.8f, bhx * 0.8f, ey + bh, ey + bh + 0.5f,
                       CU0, CV0, CU1, CV1, KU0, KV0, KU1, KV1, wrap(9));
        if (r1 > 0.6f)    // third box beside
            addPropBox(pr, pcx + 0.62f, pcz + 0.3f, rot + r3 * 2, 0.27f, 0.27f, ey, ey + 0.5f,
                       CU0, CV0, CU1, CV1, KU0, KV0, KU1, KV1, wrap(13));
        break;
    }
    case PROP_CABINET:     // filing cabinet
        blob(0.34f, 0.42f);
        addPropBox(pr, pcx, pcz, rot, 0.26f, 0.34f, ey, ey + top,
                   FU0, FV0, FU1, FV1, MU0, MV0, MU1, MV1);
        for (int i=0;i<3;++i)
            part(0,0.343f,0.075f,0.008f,ey+0.23f+i*0.40f,ey+0.25f+i*0.40f,Surface::Metal,{187,191,186,254});
        break;
    case PROP_TABLE: {   // folding table
        blob(0.58f, 0.40f);
        float ty = top;
        addPropBox(pr, pcx, pcz, rot, 0.62f, 0.40f, ey + ty - 0.04f, ey + ty,
                   MU0, MV0, MU1, MV1, MU0, MV0, MU1, MV1);
        for (int lx = -1; lx <= 1; lx += 2) for (int lz = -1; lz <= 1; lz += 2) {
            float ox = lx * 0.54f, oz = lz * 0.32f;
            addPropBox(pr, pcx + ox * ca - oz * sa, pcz + ox * sa + oz * ca, rot,
                       0.03f, 0.03f, ey, ey + ty - 0.04f, MU0, MV0, MU1, MV1, MU0, MV0, MU1, MV1);
        }
        break;
    }
    case PROP_FALLEN_TILE: {   // collapsed ceiling: dark hole above, tile leaning below, debris
        // 2.994: just under Level 0's 3 m ceiling, the only level with this prop.
        Rgba hole = { 12, 11, 9, 51 };
        ce.quad({pcx-0.85f,2.994f,pcz-0.85f},{pcx-0.85f,2.994f,pcz+0.85f},
                {pcx+0.85f,2.994f,pcz+0.85f},{pcx+0.85f,2.994f,pcz-0.85f},{0,-1,0},
                {0,0},{0,1},{1,1},{1,0}, hole);
        float bx0 = pcx - 0.58f * ca, bz0 = pcz - 0.58f * sa;   // base edge on floor
        float tx = pcx + 0.35f * ca, tz = pcz + 0.35f * sa;     // top edge, lifted
        Vec3 a = { bx0 - 0.58f * sa, ey + 0.02f, bz0 + 0.58f * ca };
        Vec3 b = { bx0 + 0.58f * sa, ey + 0.02f, bz0 - 0.58f * ca };
        Vec3 c2 = { tx + 0.58f * sa, ey + 0.42f, tz - 0.58f * ca };
        Vec3 dq = { tx - 0.58f * sa, ey + 0.42f, tz + 0.58f * ca };
        ce.quad(a, b, c2, dq, { -ca * 0.5f, 0.87f, -sa * 0.5f },
                {0.05f,0.45f},{0.45f,0.45f},{0.45f,0.05f},{0.05f,0.05f}, RGBA_WHITE);
        Rgba deb = { 110, 105, 95, 255 };
        ce.quad({pcx+0.4f,ey+0.012f,pcz+0.5f},{pcx+0.75f,ey+0.012f,pcz+0.55f},
                {pcx+0.7f,ey+0.012f,pcz+0.85f},{pcx+0.38f,ey+0.012f,pcz+0.8f},{0,1,0},
                {0.1f,0.1f},{0.3f,0.1f},{0.3f,0.3f},{0.1f,0.3f}, deb);
        ce.quad({pcx-0.7f,ey+0.012f,pcz-0.35f},{pcx-0.45f,ey+0.012f,pcz-0.42f},
                {pcx-0.4f,ey+0.012f,pcz-0.2f},{pcx-0.68f,ey+0.012f,pcz-0.15f},{0,1,0},
                {0.3f,0.3f},{0.45f,0.3f},{0.45f,0.45f},{0.3f,0.45f}, deb);
        break;
    }
    case PROP_COUCH: {   // couch
        blob(0.74f, 0.48f);
        Rgba uph = { 172, 152, 96, 255 };
        part(0, 0.10f, 0.78f, 0.42f, ey + 0.16f, ey + top, Surface::Fabric, uph);     // seat
        part(0, -0.36f, 0.78f, 0.14f, ey + 0.16f, ey + 0.92f, Surface::Fabric, uph);  // backrest
        part(-0.64f, 0.06f, 0.14f, 0.46f, ey, ey + 0.62f, Surface::Fabric, uph);      // arms
        part( 0.64f, 0.06f, 0.14f, 0.46f, ey, ey + 0.62f, Surface::Fabric, uph);
        part(0, 0.10f, 0.74f, 0.38f, ey, ey + 0.16f, Surface::Fabric, Rgba{ 120, 106, 70, 255 });
        // seat cushions and piping, inside the same collision box
        for (int i=-1;i<=1;++i) {
            part(i*0.41f,0.12f,0.196f,0.34f,ey+0.44f,ey+0.49f,Surface::Fabric,uph);
            part(i*0.41f,0.454f,0.192f,0.006f,ey+0.452f,ey+0.461f,Surface::Fabric,{213,191,131,255});
        }
        break;
    }
    case PROP_PARTY_TABLE: {  // party table: cloth, cake, cups
        blob(0.52f, 0.52f);
        float ty = top;
        const uint32_t th = site.hash2;
        Rgba cloth = PARTY_RGBA[th % 5];
        part(0, 0, 0.55f, 0.55f, ey + ty - 0.05f, ey + ty, Surface::Fabric, cloth);
        for (int lx = -1; lx <= 1; lx += 2) for (int lz = -1; lz <= 1; lz += 2)
            part(lx * 0.44f, lz * 0.44f, 0.035f, 0.035f, ey, ey + ty - 0.05f,
                 Surface::Metal, Rgba{ 120, 118, 112, 255 });
        part(0, 0, 0.17f, 0.17f, ey + ty, ey + ty + 0.16f, Surface::Metal, Rgba{ 238, 232, 220, 255 });   // cake
        part(0, 0, 0.11f, 0.11f, ey + ty + 0.16f, ey + ty + 0.26f, Surface::Metal, Rgba{ 232, 152, 172, 255 });
        part(0, 0, 0.013f, 0.013f, ey + ty + 0.26f, ey + ty + 0.37f, Surface::Metal, Rgba{ 240, 226, 172, 255 }); // candle
        {   // paper cups set out around the cake, in party colours
            int ncup = 3 + (th % 4);
            for (int c = 0; c < ncup; c++) {
                uint32_t ch = th * 2654435761u + (uint32_t)c * 40503u;
                float ang = (ch & 0xFFFF) / 65535.0f * TAU;
                float rad = 0.30f + ((ch >> 16) & 0xFF) / 255.0f * 0.15f;
                part(cosf(ang) * rad, sinf(ang) * rad, 0.04f, 0.04f,
                     ey + ty, ey + ty + 0.09f, Surface::Metal, PARTY_RGBA[(ch >> 5) % 5]);
            }
        }
        {   // the candle flame: two crossed emissive fins that survive blackouts
            auto fpt = [&](float lx, float ly2, float lz) {
                return Vec3{ pcx + lx * ca - lz * sa, ly2, pcz + lx * sa + lz * ca };
            };
            Rgba flame = { 255, 196, 110, 70 };   // alpha <0.4: raw emissive in the shader
            float fy0 = ey + ty + 0.37f, fy1 = fy0 + 0.055f;
            pr.quad(fpt(-0.022f, fy0, 0), fpt(0.022f, fy0, 0), fpt(0.013f, fy1, 0), fpt(-0.013f, fy1, 0),
                    { sa, 0, -ca }, {0,1},{1,1},{1,0},{0,0}, flame);
            pr.quad(fpt(0, fy0, -0.022f), fpt(0, fy0, 0.022f), fpt(0, fy1, 0.013f), fpt(0, fy1, -0.013f),
                    { ca, 0, sa }, {0,1},{1,1},{1,0},{0,0}, flame);
        }
        break;
    }
    case PROP_VENDING: {  // vending machine
        // A glass-front drink or snack machine at real size (0.88 x 1.83 x 0.72 m): a cabinet,
        // a door cut round its two openings, and the painted front in the fixtures
        // atlas (drawVendingFront, laid out by VEND_* in textures.h). The cans are
        // painted on the back of the cabinet 6 cm behind the glass, behind real
        // shelves. Lit machines use vertex alpha 240 (backlit) for the header, display,
        // price strips and cabinet interior; one in six is dead (254).
        blob(0.50f, 0.42f);
        bool lit = (h >> 24) % 6 != 0;
        const unsigned char GLOW = lit ? 240 : 254;
        // Door x runs to the viewer's right facing the front, which is local -x:
        // seen from the front, local +x is on the left.
        auto P = [&](float x, float y, float lz) {
            return Vec3{ pcx - x * ca - lz * sa, ey + y, pcz - x * sa + lz * ca };
        };
        const Vec3 fn = { sa, 0, -ca };                     // the front's normal
        // No two visible faces share a plane and nothing is layered a few mm over
        // anything else, or a mobile GPU's depth buffer flickers the box fronts
        // through the paint and cans. Boxes leave out every face something else covers;
        // the paint is the door's front, and the display is cut into the door.
        enum { FRONT = 1, BACK = 2, SIDES = 4, TOP = 8, BOTTOM = 16, ALL = 31 };
        auto sbox = [&](float x0, float x1, float y0, float y1, float z0, float z1, Rgba c, int faces = ALL) {
            Vec3 a = P(x0, y0, z0), b = P(x1, y1, z1);
            float wx0 = std::min(a.x, b.x), wx1 = std::max(a.x, b.x), wz0 = std::min(a.z, b.z), wz1 = std::max(a.z, b.z);
            float wy0 = y0 + ey, wy1 = y1 + ey;
            const Vec2 u = PLAIN_UV;               // the plain metal addSolidBox samples
            auto emit = [&](Vec3 q0, Vec3 q1, Vec3 q2, Vec3 q3, Vec3 n) {
                float d = n.x * fn.x + n.z * fn.z;
                int kind = n.y > 0.5f ? TOP : n.y < -0.5f ? BOTTOM : d > 0.5f ? FRONT : d < -0.5f ? BACK : SIDES;
                if (faces & kind) fx.quad(q0, q1, q2, q3, n, u, u, u, u, c);
            };
            emit({wx0,wy0,wz0},{wx1,wy0,wz0},{wx1,wy1,wz0},{wx0,wy1,wz0},{0,0,-1});
            emit({wx1,wy0,wz1},{wx0,wy0,wz1},{wx0,wy1,wz1},{wx1,wy1,wz1},{0,0,1});
            emit({wx0,wy0,wz1},{wx0,wy0,wz0},{wx0,wy1,wz0},{wx0,wy1,wz1},{-1,0,0});
            emit({wx1,wy0,wz0},{wx1,wy0,wz1},{wx1,wy1,wz1},{wx1,wy1,wz0},{1,0,0});
            emit({wx0,wy1,wz0},{wx1,wy1,wz0},{wx1,wy1,wz1},{wx0,wy1,wz1},{0,1,0});
            emit({wx0,wy0,wz1},{wx1,wy0,wz1},{wx1,wy0,wz0},{wx0,wy0,wz0},{0,-1,0});
        };
        // a painted face on the plane lz, sampling the door where it covers it
        auto face = [&](float x0, float y0, float x1, float y1, float lz, unsigned char alpha) {
            fx.quad(P(x0, y0, lz), P(x1, y0, lz), P(x1, y1, lz), P(x0, y1, lz), fn,
                    vendUV(x0, y0, site.snack), vendUV(x1, y0, site.snack), vendUV(x1, y1, site.snack), vendUV(x0, y1, site.snack),
                    Rgba{ 255, 255, 255, alpha });
        };
        const float ZF = -0.362f, ZBODY = -0.30f, ZBACK = VEND_DEPTH_BACK;
        // the cabinet: painted steel sides in one of four colours
        static const Rgba SIDE_COLS[4] = { { 52, 54, 60, 254 }, { 118, 30, 28, 254 },
                                            { 34, 48, 84, 254 }, { 178, 172, 158, 254 } };
        Rgba side = SIDE_COLS[(h >> 20) & 3];
        const Rgba door = { 48, 50, 55, 254 }, black = { 18, 18, 20, 254 };
        sbox(-0.42f, 0.42f, 0.0f, VEND_Y0, -0.33f, ZBACK - 0.02f, black, ALL & ~TOP);   // plinth, set back
        // its front is covered by the door, the cans and the flap
        sbox(-VEND_HW, VEND_HW, VEND_Y0, VEND_Y1, ZBODY, ZBACK, side, ALL & ~FRONT & ~BOTTOM);
        // the door, round its two openings (VEND_WIN, VEND_BIN): the paint is its
        // front, and its back is against the cabinet
        const VendRect &w = VEND_WIN, &bn = VEND_BIN, &hd = VEND_HEADER;
        const int DOOR = ALL & ~FRONT & ~BACK;
        sbox(-VEND_HW, w.x0, VEND_Y0, hd.y0, ZF, ZBODY, door, DOOR);               // left stile
        sbox(w.x1, VEND_HW, VEND_Y0, hd.y0, ZF, ZBODY, door, DOOR);                // control column
        sbox(-VEND_HW, VEND_HW, hd.y0, VEND_Y1, ZF, ZBODY, door, DOOR);            // header
        sbox(w.x0, w.x1, bn.y1, w.y0, ZF, ZBODY, door, DOOR);                      // rail between
        sbox(w.x0, w.x1, VEND_Y0, bn.y0, ZF, ZBODY, door, DOOR);                   // kick rail
        const VendRect &dp = VEND_DISP;
        face(-VEND_HW, VEND_Y0, w.x0, hd.y0, ZF, 254);
        // the control column, in four pieces round the display
        face(w.x1, VEND_Y0, VEND_HW, dp.y0, ZF, 254);
        face(w.x1, dp.y1, VEND_HW, hd.y0, ZF, 254);
        face(w.x1, dp.y0, dp.x0, dp.y1, ZF, 254);
        face(dp.x1, dp.y0, VEND_HW, dp.y1, ZF, 254);
        face(dp.x0, dp.y0, dp.x1, dp.y1, ZF, GLOW);
        face(-VEND_HW, hd.y0, VEND_HW, VEND_Y1, ZF, GLOW);
        face(w.x0, bn.y1, w.x1, w.y0, ZF, 254);
        face(w.x0, VEND_Y0, w.x1, bn.y0, ZF, 254);
        // proud of the paint: the coin return lever, the lock, and the lip of the coin
        // cup (backs against the door, left out)
        const Rgba chrome = { 186, 188, 194, 254 };
        sbox(0.232f, 0.288f, 1.090f, 1.125f, ZF - 0.012f, ZF, chrome, ALL & ~BACK);
        sbox(0.385f, 0.405f, 0.545f, 0.565f, ZF - 0.016f, ZF, chrome, ALL & ~BACK);
        sbox(0.235f, 0.385f, 0.330f, 0.345f, ZF - 0.022f, ZF, chrome, ALL & ~BACK);
        // the push flap, 2 cm inside the opening
        face(bn.x0, bn.y0, bn.x1, bn.y1, -0.342f, 254);
        // behind the glass: the lit cabinet back with the cans painted on it (where
        // the cabinet front would be), and six shelves. A shelf is its top, underside
        // and price strip; its ends would lie in the stiles and its back in the cans.
        const float ZLIP = -0.345f;
        face(w.x0, w.y0, w.x1, w.y1, ZBODY, GLOW);
        for (int r = 0; r < VEND_ROWS; r++) {
            float yr = VEND_ROW0 + r * VEND_ROWP;
            sbox(w.x0, w.x1, yr - 0.022f, yr + 0.004f, ZLIP, ZBODY, Rgba{ 58, 60, 64, 254 }, TOP | BOTTOM);
            float v0 = (VEND_STRIP_PX[1] + r * 12 + VEND_STRIP_PX[3]) / (float)FIX_ATLAS_H;
            float v1 = (VEND_STRIP_PX[1] + r * 12) / (float)FIX_ATLAS_H;
            float u0 = VEND_STRIP_PX[0] / (float)FIX_ATLAS_W, u1 = (VEND_STRIP_PX[0] + VEND_STRIP_PX[2]) / (float)FIX_ATLAS_W;
            fx.quad(P(w.x0, yr - 0.022f, ZLIP), P(w.x1, yr - 0.022f, ZLIP),
                    P(w.x1, yr + 0.004f, ZLIP), P(w.x0, yr + 0.004f, ZLIP), fn,
                    { u0, v0 }, { u1, v0 }, { u1, v1 }, { u0, v1 }, Rgba{ 255, 255, 255, GLOW });
        }
        // the glass last, so it blends over everything behind it (alpha 100: the
        // shader's window-glass path)
        const Vec2 m = PLAIN_UV;
        fx.quad(P(w.x0, w.y0, -0.352f), P(w.x1, w.y0, -0.352f), P(w.x1, w.y1, -0.352f), P(w.x0, w.y1, -0.352f),
                fn, m, m, m, m, Rgba{ 7, 8, 9, 100 });
        break;
    }
    case PROP_DESK: {  // office desk and chair
        blob(0.72f, 0.52f);
        Rgba wd = { 104, 80, 56, 255 };
        part(0, -0.12f, 0.62f, 0.34f, ey + 0.70f, ey + top, Surface::Wood, wd);       // desktop
        part(-0.46f, -0.12f, 0.14f, 0.30f, ey, ey + 0.70f, Surface::Wood, wd);         // pedestals
        part( 0.46f, -0.12f, 0.14f, 0.30f, ey, ey + 0.70f, Surface::Wood, wd);
        part(0.08f, -0.22f, 0.19f, 0.035f, ey + 0.76f, ey + 1.08f, Surface::Metal, Rgba{ 30, 30, 34, 255 }); // monitor
        part(0.08f, -0.14f, 0.06f, 0.06f, ey + top, ey + 0.77f, Surface::Metal, Rgba{ 38, 38, 42, 255 });  // its foot
        part(-0.30f, -0.14f, 0.11f, 0.08f, ey + top, ey + 0.765f, Surface::Metal, Rgba{ 200, 196, 186, 255 }); // papers
        part(0.02f + r1 * 0.1f, 0.44f, 0.20f, 0.20f, ey + 0.40f, ey + 0.46f, Surface::Fabric, Rgba{ 52, 50, 54, 255 }); // chair seat
        part(0.02f + r1 * 0.1f, 0.62f, 0.20f, 0.04f, ey + 0.46f, ey + 0.96f, Surface::Fabric, Rgba{ 52, 50, 54, 255 }); // backrest
        part(0.02f + r1 * 0.1f, 0.44f, 0.035f, 0.035f, ey, ey + 0.40f, Surface::Metal, Rgba{ 72, 72, 76, 255 });        // post
        break;
    }
    case PROP_SHELVING: {  // steel shelving
        blob(0.68f, 0.32f);
        Rgba mt = { 132, 136, 142, 255 };
        for (int s2 = 0; s2 <= 3; s2++)
            part(0, 0, 0.60f, 0.24f, ey + 0.08f + s2 * 0.55f, ey + 0.12f + s2 * 0.55f, Surface::Metal, mt);
        // corner posts, not panels, so the rack is see-through from the side
        for (int ux = -1; ux <= 1; ux += 2) for (int uz = -1; uz <= 1; uz += 2)
            part(ux * 0.575f, uz * 0.215f, 0.03f, 0.03f, ey, ey + top, Surface::Metal, mt);
        part(-0.25f, 0.0f, 0.16f, 0.16f, ey + 0.12f, ey + 0.44f, Surface::Cardboard, Rgba{ 168, 138, 100, 255 });  // stock
        part( 0.30f, 0.02f, 0.14f, 0.14f, ey + 0.67f, ey + 0.94f, Surface::Cardboard, Rgba{ 150, 122, 88, 255 });
        if (r2 > 0.4f)
            part(-0.06f, -0.02f, 0.12f, 0.12f, ey + 1.22f, ey + 1.44f, Surface::Cardboard, Rgba{ 174, 146, 106, 255 });
        break;
    }
    case PROP_COOLER: {  // water cooler
        blob(0.30f, 0.30f);
        part(0, 0, 0.19f, 0.19f, ey, ey + top, Surface::Metal, Rgba{ 204, 206, 210, 255 });    // body
        roundPart(0,0,0.10f,0.125f,ey+0.94f,ey+1.24f,{150,186,214,254});
        roundPart(0,0,0.125f,0.10f,ey+1.24f,ey+1.28f,{150,186,214,254});
        for (int i=0;i<3;++i) roundPart(0,0,0.128f,0.128f,ey+1.01f+i*0.07f,ey+1.025f+i*0.07f,{179,206,223,254});
        part(0, 0.205f, 0.05f, 0.02f, ey + 0.58f, ey + 0.66f, Surface::Metal, Rgba{ 88, 90, 94, 255 });  // tap
        break;
    }
    case PROP_PLANT: {  // potted plant
        blob(0.26f, 0.26f);
        part(0, 0, 0.17f, 0.17f, ey, ey + 0.09f, Surface::Metal, Rgba{ 120, 70, 48, 255 });    // saucer
        roundPart(0,0,0.105f,0.145f,ey+0.02f,ey+0.30f,{146,88,58,254});
        roundPart(0,0,0.153f,0.153f,ey+0.285f,ey+top,{172,104,70,254});
        part(0, 0, 0.032f, 0.032f, ey + 0.32f, ey + 0.88f, Surface::Metal, Rgba{ 76, 66, 44, 255 });   // stem
        for (int i=0;i<10;++i) {
            float angle=rot+i*2.39996f,yy=ey+0.58f+(i%4)*0.13f;
            float dx=cosf(angle)*0.28f,dz=sinf(angle)*0.28f;
            Vec3 base{pcx,yy,pcz},tip{pcx+dx,yy+0.17f,pcz+dz};
            Vec3 left{pcx+dx*0.55f-dz*0.20f,yy+0.14f,pcz+dz*0.55f+dx*0.20f};
            Vec3 right{pcx+dx*0.55f+dz*0.20f,yy+0.14f,pcz+dz*0.55f-dx*0.20f};
            Vec2 uv = PLAIN_UV;
            pr.tri(base,left,tip,{0,1,0},uv,uv,uv,{64,111,53,254});
            pr.tri(base,tip,right,{0,1,0},uv,uv,uv,{48,88,39,254});
        }
        break;
    }
    case PROP_SEATS: {   // four seats facing local -z, filling the back of the cell (seatBox)
        // Plain boxes, no bevels: an auditorium holds a hundred rows, and the props
        // builder's indices are 16 bits.
        const Rgba plush = { 158, 34, 40, 255 }, frame = { 46, 44, 42, 254 };
        auto box = [&](float ox, float oz, float hx2, float hz2, float y0, float y1, bool fabric, Rgba tint) {
            float u0 = fabric ? 0.51f : MU0, v0 = fabric ? 0.52f : MV0, u1 = fabric ? 0.99f : MU1, v1 = fabric ? 0.98f : MV1;
            addPropBox(pr, pcx + ox * ca - oz * sa, pcz + ox * sa + oz * ca, rot, hx2, hz2, y0, y1,
                       u0, v0, u1, v1, u0, v0, u1, v1, tint);
        };
        for (int seat = 0; seat < 4; seat++) {
            float sx = -0.75f + seat * 0.5f;
            if ((h >> (seat * 3)) % 7 == 0)   // tipped up, as an empty seat springs back
                box(sx, 0.50f, 0.20f, 0.05f, ey + 0.42f, ey + 0.90f, true, plush);
            else
                box(sx, 0.22f, 0.20f, 0.23f, ey + 0.38f, ey + 0.50f, true, plush);
            box(sx, 0.72f, 0.20f, 0.08f, ey + 0.45f, ey + SEAT_TOP - 0.05f, true, plush);
            box(sx, 0.72f, 0.18f, 0.07f, ey + SEAT_TOP - 0.05f, ey + SEAT_TOP, true, Rgba{ 120, 24, 30, 255 });
        }
        for (int arm = 0; arm < 5; arm++)
            box(-0.96f + arm * 0.48f, 0.36f, 0.03f, 0.32f, ey, ey + 0.66f, false, frame);
        break;
    }
    case PROP_CONCESSION: {   // a counter section; neighbours along x join into one counter
        const Rgba wood = { 92, 52, 34, 255 }, top2 = { 40, 36, 34, 254 };
        part(0, 0, 1.0f, 0.44f, ey, ey + 0.95f, Surface::Wood, wood);
        part(0, 0, 1.0f, 0.47f, ey + 0.95f, ey + top, Surface::Metal, top2);
        // A lit strip along the customer side, and on some sections a popcorn
        // machine. Vertex alpha 240 is the shader's backlit print.
        part(0, -0.445f, 0.98f, 0.005f, ey + 0.58f, ey + 0.80f, Surface::Metal, Rgba{ 230, 70, 60, 240 });
        if (h % 3 == 0) {
            part(0.35f, 0.05f, 0.26f, 0.20f, ey + top, ey + top + 0.12f, Surface::Metal, Rgba{ 150, 30, 30, 254 });
            part(0.35f, 0.05f, 0.25f, 0.19f, ey + top + 0.12f, ey + top + 0.66f, Surface::Metal, Rgba{ 255, 214, 110, 240 });
            part(0.35f, 0.05f, 0.27f, 0.21f, ey + top + 0.66f, ey + top + 0.74f, Surface::Metal, Rgba{ 150, 30, 30, 254 });
        }
        break;
    }
    case PROP_ROPE: {   // two brass posts and a velvet rope sagging between them, along local x
        const Rgba brass = { 196, 152, 70, 254 }, velvet = { 128, 18, 28, 255 };
        const float post = 0.75f, hook = top - 0.06f, sag = 0.16f;
        for (float sx : { -post, post }) {
            roundPart(sx, 0, 0.15f, 0.13f, ey, ey + 0.03f, brass);
            roundPart(sx, 0, 0.022f, 0.022f, ey + 0.03f, ey + top - 0.03f, brass);
            roundPart(sx, 0, 0.040f, 0.010f, ey + top - 0.03f, ey + top + 0.03f, brass);
        }
        // Short boxes stepping down a parabola: fine enough at 3.5 cm thick.
        const int N = 12;
        for (int i = 0; i < N; i++) {
            float t = (i + 0.5f) / N, x = -post + t * 2 * post;
            float y = ey + hook - sag * 4 * t * (1 - t);
            part(x, 0, post / N + 0.004f, 0.018f, y - 0.018f, y + 0.018f, Surface::Metal, velvet);
        }
        break;
    }
    case PROP_SLOTS: {   // two machines facing local -z, backs to the cell's back edge (slotBox)
        // Plain boxes, no bevels: a chunk holds up to 120 machines, and the props
        // builder's indices are 16 bits.
        // Vertex alpha 240 is the shader's backlit print: the reels, the screen
        // surround and the sign on top glow in the dark.
        static const Rgba BODY[4] = { { 120, 18, 26, 255 }, { 26, 40, 112, 255 }, { 30, 26, 32, 255 }, { 78, 24, 96, 255 } };
        static const Rgba SIGN[4] = { { 255, 92, 70, 240 }, { 90, 170, 255, 240 }, { 255, 206, 90, 240 }, { 220, 110, 255, 240 } };
        static const Rgba SYMBOL[3] = { { 220, 30, 40, 240 }, { 230, 170, 30, 240 }, { 40, 80, 220, 240 } };
        const Rgba gilt = { 196, 152, 70, 254 }, reel = { 255, 244, 214, 240 }, dark = { 22, 20, 24, 254 };
        const float front = SLOT_FRONT - CELL * 0.5f, back = SLOT_BACK - CELL * 0.5f;   // local z
        for (int m = 0; m < 2; m++) {
            const uint32_t hm = h >> (m * 6);
            const float sx = m ? 0.5f : -0.5f, hw = 0.42f;
            const Rgba body = BODY[hm % 4];
            auto box = [&](float ox, float z0, float z1, float hx2, float y0, float y1, Rgba tint) {
                part(sx + ox, (z0 + z1) * 0.5f, hx2, (z1 - z0) * 0.5f, ey + y0, ey + y1, Surface::Metal, tint);
            };
            box(0, front + 0.10f, back, hw, 0.0f, 0.78f, body);                  // base cabinet
            box(0, front, front + 0.22f, hw, 0.78f, 0.86f, gilt);                // the ledge with the buttons
            box(0, front + 0.06f, front + 0.12f, 0.22f, 0.36f, 0.46f, dark);      // coin tray
            box(0, front + 0.22f, back, hw, 0.86f, 1.62f, body);                 // upper cabinet
            box(0, front + 0.215f, front + 0.22f, 0.36f, 1.00f, 1.48f, SIGN[(hm >> 2) % 4]);   // lit surround
            for (int r = 0; r < 3; r++) {
                const float rx = (r - 1) * 0.21f;
                box(rx, front + 0.21f, front + 0.215f, 0.09f, 1.06f, 1.40f, reel);
                box(rx, front + 0.205f, front + 0.21f, 0.05f, 1.19f, 1.27f, SYMBOL[(hm >> (r + 2)) % 3]);
            }
            box(0, front + 0.20f, back, hw + 0.01f, 1.62f, 1.66f, gilt);
            box(0, front + 0.26f, back - 0.04f, hw - 0.02f, 1.66f, SLOT_TOP, SIGN[(hm >> 2) % 4]);   // the sign on top
            for (int b2 = 0; b2 < 3; b2++)                                        // buttons on the ledge
                box((b2 - 1) * 0.12f, front + 0.04f, front + 0.10f, 0.04f, 0.86f, 0.885f, SYMBOL[b2]);
            // The handle, as boxes: a round one is 112 vertices, and a bank of 120
            // machines with round handles passed the 16-bit index limit.
            box(hw + 0.03f, front + 0.53f, front + 0.57f, 0.02f, 0.95f, 1.34f, gilt);
            box(hw + 0.03f, front + 0.51f, front + 0.59f, 0.045f, 1.34f, 1.42f, { 200, 24, 30, 254 });
        }
        break;
    }
    case PROP_TRUCK: {   // Level 94's almond water truck, from its cab's cell: the cab at local -z, the shop over the back cell
        // A 1930s delivery van in a pastel, with a white shop body, a serving
        // hatch under a striped awning on its right (+x), and a giant can of
        // almond water on the roof. Plain boxes and three 16-sided drums.
        static const Rgba PAINT[3] = { { 150, 206, 186, 255 }, { 236, 170, 176, 255 }, { 150, 186, 226, 255 } };
        const Rgba paint = PAINT[h % 3], shop = { 238, 232, 218, 255 }, dark = { 26, 24, 28, 255 };
        const Rgba chrome = { 200, 204, 210, 254 }, glass = { 44, 60, 76, 254 }, tyre = { 22, 20, 22, 255 };
        blob(0.95f, 2.0f);
        for (int s = -1; s <= 1; s += 2)
            for (float wz : { -0.30f, 2.30f }) {
                part(s * 0.78f, wz, 0.13f, 0.34f, ey, ey + 0.66f, Surface::Metal, tyre);          // wheels
                part(s * 0.92f, wz, 0.02f, 0.14f, ey + 0.19f, ey + 0.47f, Surface::Metal, chrome); // hub caps
            }
        part(0, 1.0f, 0.78f, 1.86f, ey + 0.32f, ey + 0.64f, Surface::Metal, dark);                 // chassis
        part(0, -0.82f, 0.74f, 0.22f, ey + 0.58f, ey + 1.12f, Surface::Metal, paint);              // bonnet
        part(0, -0.34f, 0.84f, 0.30f, ey + 0.64f, ey + 1.80f, Surface::Metal, paint);              // cab
        part(0, -0.66f, 0.70f, 0.03f, ey + 1.18f, ey + 1.66f, Surface::Metal, glass);              // windscreen, 3 cm proud
        for (int s = -1; s <= 1; s += 2) {
            part(s * 0.86f, -0.34f, 0.02f, 0.22f, ey + 1.20f, ey + 1.62f, Surface::Metal, glass);   // side windows
            part(s * 0.50f, -1.05f, 0.12f, 0.02f, ey + 0.80f, ey + 0.96f, Surface::Metal, { 255, 236, 170, 240 });   // headlamps
            part(s * 0.86f, 0.70f, 0.10f, 0.40f, ey + 0.55f, ey + 0.72f, Surface::Metal, paint);    // running boards
        }
        part(0, -1.06f, 0.82f, 0.04f, ey + 0.46f, ey + 0.58f, Surface::Metal, chrome);              // bumpers
        part(0, 2.90f, 0.82f, 0.04f, ey + 0.46f, ey + 0.58f, Surface::Metal, chrome);
        part(0, 1.52f, 0.86f, 1.34f, ey + 0.64f, ey + 2.12f, Surface::Metal, shop);                // the shop body
        part(0, 1.52f, 0.88f, 1.36f, ey + 1.02f, ey + 1.12f, Surface::Metal, paint);               // a band round it
        part(0.87f, 1.40f, 0.02f, 0.62f, ey + 1.20f, ey + 1.80f, Surface::Metal, dark);            // the open hatch
        part(1.00f, 1.40f, 0.14f, 0.66f, ey + 1.12f, ey + 1.18f, Surface::Wood, { 140, 96, 60, 255 });   // counter
        for (int sl = 0; sl < 7; sl++)                                                              // striped awning
            part(1.10f, 0.86f + sl * 0.18f, 0.24f, 0.09f, ey + 1.90f, ey + 1.96f, Surface::Fabric,
                 sl & 1 ? Rgba{ 244, 240, 230, 255 } : Rgba{ 120, 176, 214, 255 });
        roundPart(0, 1.52f, 0.46f, 0.46f, ey + 2.12f, ey + 2.42f, { 240, 238, 228, 254 });         // the can on the roof
        roundPart(0, 1.52f, 0.46f, 0.46f, ey + 2.42f, ey + 2.64f, { 110, 168, 210, 254 });
        roundPart(0, 1.52f, 0.46f, 0.42f, ey + 2.64f, ey + 2.94f, { 240, 238, 228, 254 });
        roundPart(0, 1.52f, 0.42f, 0.30f, ey + 2.94f, ey + 2.99f, chrome);
        // The truck's last can, on the counter.
        roundPart(1.00f, 1.40f, 0.035f, 0.035f, ey + 1.18f, ey + 1.30f, { 230, 226, 214, 254 });
        break;
    }
    case PROP_LANDMARK: {   // a district's machine, its front at local -z (LANDMARK_SHAPES)
        // The bodies only; what moves (the print head, the pendulum and
        // hands, the fan, the beacon) is drawn by sceneDraws. Every part on a
        // face stands at least 8 mm off it. Lamps are vertex alpha 60, the
        // shader's plain emissive path, so a machine shows in a blackout.
        const LandmarkShape &ls = LANDMARK_SHAPES[(int)site.landmark];
        const Rgba dark = { 34, 34, 36, 254 }, steel = { 150, 152, 156, 254 };
        blob(ls.hw + 0.08f, ls.hd + 0.08f);
        switch (site.landmark) {
        case District::Offices: {   // a teleprinter on a steel stand, paper spilling off the back
            const Rgba beige = { 198, 188, 160, 255 }, paper = { 236, 232, 218, 254 };
            for (int sx = -1; sx <= 1; sx += 2)
                for (int sz = -1; sz <= 1; sz += 2)
                    part(sx * 0.36f, sz * 0.24f, 0.02f, 0.02f, ey, ey + 0.66f, Surface::Metal, dark);   // legs
            part(0, 0, 0.40f, 0.28f, ey + 0.62f, ey + 0.68f, Surface::Metal, dark);                    // the stand's top
            part(0, 0.04f, 0.40f, 0.24f, ey + 0.68f, ey + 0.96f, Surface::Metal, beige);               // the cabinet
            part(0, -0.22f, 0.38f, 0.06f, ey + 0.68f, ey + 0.80f, Surface::Metal, beige);              // the keyboard shelf
            for (int row = 0; row < 3; row++)                                                         // keys
                for (int col = 0; col < 10; col++)
                    part(-0.30f + col * 0.0667f, -0.26f + row * 0.035f, 0.012f, 0.012f,
                         ey + 0.80f, ey + 0.815f + row * 0.01f, Surface::Metal, { 52, 50, 46, 254 });
            part(0, 0.10f, 0.34f, 0.12f, ey + 0.96f, ey + 1.06f, Surface::Metal, { 172, 162, 136, 255 });   // the platen cover
            part(0, -0.11f, 0.30f, 0.008f, ey + 0.96f, ey + 1.00f, Surface::Metal, dark);              // the slot the head runs in
            part(0, 0.16f, 0.27f, 0.004f, ey + 1.06f, ey + 1.30f, Surface::Metal, paper);              // paper out of the top
            part(0, 0.30f, 0.27f, 0.004f, ey + 0.05f, ey + 0.96f, Surface::Metal, paper);              // hanging down the back
            part(0, 0.50f, 0.27f, 0.18f, ey, ey + 0.04f, Surface::Metal, paper);                       // in a heap on the floor
            part(0.32f, -0.13f, 0.02f, 0.012f, ey + 0.90f, ey + 0.93f, Surface::Metal, { 120, 255, 150, 60 });   // power lamp
            break;
        }
        case District::Warren: {   // a long-case clock in dark wood
            const Rgba wood = { 112, 68, 40, 255 }, darkWood = { 74, 44, 26, 255 };
            part(0, 0, 0.30f, 0.21f, ey, ey + 0.30f, Surface::Wood, darkWood);                         // plinth
            part(0, 0, 0.24f, 0.17f, ey + 0.30f, ey + 1.46f, Surface::Wood, wood);                     // trunk
            part(0, -0.178f, 0.14f, 0.008f, ey + 0.42f, ey + 1.34f, Surface::Metal, { 26, 20, 16, 254 });   // the trunk's window, dark
            part(0, -0.19f, 0.16f, 0.006f, ey + 1.34f, ey + 1.37f, Surface::Wood, darkWood);           // its frame, top and bottom
            part(0, -0.19f, 0.16f, 0.006f, ey + 0.39f, ey + 0.42f, Surface::Wood, darkWood);
            part(0, 0, 0.28f, 0.20f, ey + 1.46f, ey + 2.00f, Surface::Wood, wood);                     // hood
            part(0, -0.208f, 0.19f, 0.006f, ey + 1.53f, ey + 1.91f, Surface::Metal, { 232, 220, 190, 254 });   // dial
            for (int hr = 0; hr < 12; hr++) {                                                          // hour marks
                const float a = hr * TAU / 12.0f;
                part(0.15f * sinf(a), -0.217f, 0.008f, 0.003f, ey + 1.72f + 0.15f * cosf(a) - 0.008f,
                     ey + 1.72f + 0.15f * cosf(a) + 0.008f, Surface::Metal, { 40, 34, 28, 254 });
            }
            part(0, 0, 0.30f, 0.22f, ey + 2.00f, ey + 2.06f, Surface::Wood, darkWood);                 // cornice
            part(0, 0, 0.18f, 0.12f, ey + 2.06f, ey + 2.16f, Surface::Wood, wood);                     // the crown
            break;
        }
        case District::Corridors: {   // an air handler: a steel cabinet with a fan behind a grille
            const Rgba body = { 116, 128, 122, 255 };
            part(0, 0, 0.74f, 0.48f, ey, ey + 0.10f, Surface::Metal, dark);                            // base rails
            part(0, 0, 0.72f, 0.46f, ey + 0.10f, ey + 1.70f, Surface::Metal, body);                    // cabinet
            part(0, 0.06f, 0.44f, 0.30f, ey + 1.70f, ey + 1.78f, Surface::Metal, steel);               // the duct collar
            part(-0.10f, -0.468f, 0.46f, 0.008f, ey + 0.34f, ey + 1.26f, Surface::Metal, dark);        // the fan's opening
            for (int b2 = 0; b2 < 9; b2++)                                                             // the grille's bars
                part(-0.10f, -0.50f, 0.46f, 0.006f, ey + 0.38f + b2 * 0.105f, ey + 0.392f + b2 * 0.105f,
                     Surface::Metal, steel);
            part(-0.10f, -0.50f, 0.008f, 0.006f, ey + 0.34f, ey + 1.26f, Surface::Metal, steel);       // and its upright
            part(0.56f, -0.47f, 0.10f, 0.008f, ey + 1.20f, ey + 1.40f, Surface::Metal, { 214, 180, 40, 254 });   // warning label
            part(0.56f, -0.47f, 0.10f, 0.008f, ey + 0.50f, ey + 0.90f, Surface::Metal, { 70, 76, 74, 254 });     // the control box
            part(0.56f, -0.482f, 0.02f, 0.006f, ey + 0.82f, ey + 0.85f, Surface::Metal, { 140, 200, 255, 60 });  // running lamp
            break;
        }
        case District::Hall:
        default: {   // a diesel generator on its skid, exhaust stack and beacon
            const Rgba yellow = { 204, 158, 42, 255 }, grey = { 96, 98, 100, 254 };
            part(0, 0, 0.88f, 0.52f, ey, ey + 0.12f, Surface::Metal, dark);                            // skid
            part(0.12f, 0, 0.70f, 0.44f, ey + 0.12f, ey + 1.10f, Surface::Metal, yellow);              // engine housing
            part(0.12f, 0, 0.72f, 0.46f, ey + 1.10f, ey + 1.16f, Surface::Metal, { 176, 134, 34, 255 });   // its roof
            part(-0.70f, 0, 0.16f, 0.36f, ey + 0.12f, ey + 0.96f, Surface::Metal, grey);               // alternator
            for (int v = 0; v < 7; v++)                                                                // louvres
                part(0.12f, -0.452f, 0.56f, 0.008f, ey + 0.30f + v * 0.09f, ey + 0.33f + v * 0.09f,
                     Surface::Metal, { 120, 92, 24, 254 });
            part(0.54f, -0.46f, 0.16f, 0.01f, ey + 0.84f, ey + 1.04f, Surface::Metal, dark);          // control panel
            part(0.48f, -0.474f, 0.02f, 0.004f, ey + 0.95f, ey + 0.98f, Surface::Metal, { 120, 255, 120, 60 });   // its lamps
            part(0.60f, -0.474f, 0.02f, 0.004f, ey + 0.95f, ey + 0.98f, Surface::Metal, { 255, 80, 50, 60 });
            roundPart(-0.36f, 0.26f, 0.05f, 0.05f, ey + 1.16f, ey + 1.62f, dark);                      // exhaust stack
            roundPart(0.56f, 0, 0.07f, 0.07f, ey + 1.16f, ey + 1.22f, dark);                           // the beacon's base
            break;
        }
        }
        break;
    }
    case PROP_BED: {   // a single bed along z, the headboard and pillow at local +z (turn 0 or 2)
        blob(0.62f, 0.92f);
        const Rgba frame = { 122, 82, 54, 255 }, sheet = { 236, 230, 214, 255 };
        static const Rgba QUILT[4] = { { 206, 96, 104, 255 }, { 96, 140, 196, 255 }, { 120, 170, 120, 255 }, { 220, 180, 90, 255 } };
        for (int lx = -1; lx <= 1; lx += 2) for (int lz = -1; lz <= 1; lz += 2)
            part(lx * 0.55f, lz * 0.84f, 0.04f, 0.04f, ey, ey + 0.14f, Surface::Wood, frame);   // legs
        part(0, 0, 0.60f, 0.90f, ey + 0.14f, ey + 0.30f, Surface::Wood, frame);
        part(0, 0.87f, 0.62f, 0.04f, ey, ey + 1.02f, Surface::Wood, frame);                   // headboard
        part(0, -0.88f, 0.62f, 0.03f, ey, ey + 0.66f, Surface::Wood, frame);                  // footboard
        part(0, 0.0f, 0.56f, 0.84f, ey + 0.30f, ey + 0.48f, Surface::Fabric, sheet);         // mattress
        part(0, -0.22f, 0.585f, 0.62f, ey + 0.46f, ey + top, Surface::Fabric, QUILT[h % 4]);  // the quilt, turned down
        part(0, 0.64f, 0.40f, 0.15f, ey + 0.48f, ey + 0.62f, Surface::Fabric, { 248, 246, 240, 255 });   // pillow
        break;
    }
    case PROP_CARD_TABLE: {   // felt over a wooden rim, the dealer's tray on local +z
        blob(0.80f, 0.62f);
        const PropShape &ps = PROP_SHAPES[PROP_CARD_TABLE];
        const float hx = (ps.x1 - ps.x0) * 0.5f, hz = (ps.z1 - ps.z0) * 0.5f;
        const Rgba wood = { 70, 36, 22, 255 }, felt = { 24, 92, 52, 255 };
        static const Rgba CHIP[4] = { { 200, 30, 36, 254 }, { 30, 60, 170, 254 }, { 30, 30, 34, 254 }, { 228, 222, 206, 254 } };
        part(0, 0, 0.18f, 0.14f, ey, ey + top - 0.12f, Surface::Wood, wood);           // pedestal
        part(0, 0, hx, hz, ey + top - 0.12f, ey + top - 0.01f, Surface::Wood, wood);   // the padded rim
        part(0, 0, hx - 0.07f, hz - 0.07f, ey + top - 0.01f, ey + top, Surface::Fabric, felt);
        part(0, hz - 0.17f, 0.26f, 0.06f, ey + top, ey + top + 0.04f, Surface::Metal, { 40, 36, 34, 254 });   // chip tray
        for (int s2 = 0; s2 < 4; s2++) {   // chips left at the players' places
            const float px2 = -0.55f + s2 * 0.36f, pz2 = -hz + 0.22f + ((h >> (s2 * 3)) & 3) * 0.04f;
            const float stack = 0.012f * (2 + ((h >> (s2 * 2 + 9)) & 7));
            roundPart(px2, pz2, 0.02f, 0.02f, ey + top, ey + top + stack, CHIP[(h >> (s2 + 20)) % 4]);
            part(px2 + 0.08f, pz2 + 0.10f, 0.03f, 0.045f, ey + top, ey + top + 0.002f, Surface::Metal, { 236, 234, 226, 254 });   // a card
        }
        break;
    }
    case PROP_NONE:
    case PROP_MANILA_TABLE:   // addManilaRoom builds the room's furniture
        break;
    }
}

// Spalled concrete with the rebar showing (a Spall or PillarSpall fixture): a
// ragged cavity just off the face (two fans, the deeper one darker), two
// vertical bars and one or two ties as real boxes. The face is axis-aligned, so
// `u` is x or z and the bars stay boxes.
static void addSpall(MB &fx, MB &pr, const Fixture &sp) {
    const Vec3 c = sp.pos, n = sp.normal;
    const Vec3 u = fabsf(n.z) > 0.5f ? Vec3{ 1, 0, 0 } : Vec3{ 0, 0, 1 };
    const float rw = sp.w, rh = sp.h;
    Rng r(((uint64_t)sp.seed << 1) ^ 0x5BA11ULL);
    const Vec2 uv = PLAIN_UV;                // the fixtures atlas's plain metal, darkened
    auto ring = [&](float scale, float off, Rgba col) {
        const int N = 11;
        Vec3 pts[N];
        for (int i = 0; i < N; i++) {
            float a = TAU * i / N, k = scale * (0.62f + 0.38f * r.f01());
            float du = cosf(a) * rw * k, dv = sinf(a) * rh * k;
            pts[i] = { c.x + u.x * du + n.x * off, c.y + dv, c.z + u.z * du + n.z * off };
        }
        Vec3 m = { c.x + n.x * off, c.y, c.z + n.z * off };
        for (int i = 0; i < N; i++) {
            // wound to face along n whichever way the face points
            float cr = (u.x * n.z - u.z * n.x);
            if (cr > 0) fx.tri(m, pts[i], pts[(i + 1) % N], n, uv, uv, uv, col);
            else        fx.tri(m, pts[(i + 1) % N], pts[i], n, uv, uv, uv, col);
        }
    };
    ring(1.0f, 0.0025f, Rgba{ 104, 98, 90, 254 });
    ring(0.62f, 0.0035f, Rgba{ 62, 58, 52, 254 });
    Rgba rust = { 104, 58, 34, 254 };
    const float R = 0.0085f, out = 0.014f;
    for (int b = -1; b <= 1; b += 2) {                   // two verticals
        float du = b * rw * (0.25f + 0.12f * r.f01());
        float x0 = c.x + u.x * du + n.x * out, z0 = c.z + u.z * du + n.z * out;
        addSolidBox(pr, x0 - R, c.y - rh * 0.75f, z0 - R, x0 + R, c.y + rh * 0.8f, z0 + R, rust);
    }
    int ties = 1 + (int)(r.f01() * 2);
    for (int t = 0; t < ties; t++) {                      // and the ties across them
        float y = c.y + (t - 0.5f * (ties - 1)) * rh * 0.55f;
        float ax = c.x - u.x * rw * 0.55f + n.x * (out + 0.012f), az = c.z - u.z * rw * 0.55f + n.z * (out + 0.012f);
        float bx = c.x + u.x * rw * 0.55f + n.x * (out + 0.012f), bz = c.z + u.z * rw * 0.55f + n.z * (out + 0.012f);
        addSolidBox(pr, std::min(ax, bx) - R, y - R, std::min(az, bz) - R,
                    std::max(ax, bx) + R, y + R, std::max(az, bz) + R, rust);
    }
}

// ---- a Level 1 exit: a steel frame, a leaf pinned open against the wall, and
// over it the exit's glyph and a caged bulkhead lamp.
static void addSymbolDoor(MB &pr, MB &fx, const Opening &op) {
    const int ax = op.west ? 1 : 0;              // 0: a wall along x at z = w0; 1: along z at x = w0
    const float w0 = op.line, base = op.base;
    auto P = [&](float a, float y, float n) {             // wall-local -> world
        return ax == 0 ? Vec3{ a, y, w0 + n } : Vec3{ w0 + n, y, a };
    };
    auto box = [&](MB &mb, float aL, float y0, float nL, float aH, float y1, float nH, Rgba c) {
        Vec3 lo = P(aL, y0, nL), hi = P(aH, y1, nH);
        addSolidBox(mb, std::min(lo.x, hi.x), y0, std::min(lo.z, hi.z), std::max(lo.x, hi.x), y1, std::max(lo.z, hi.z), c);
    };
    Rgba steel = { 84, 88, 86, 254 }, dark = { 50, 52, 52, 254 };
    const float o0 = op.a0, o1 = op.a1, T = 0.05f;
    for (int sd = -1; sd <= 1; sd += 2) {                 // the frame, proud of both faces
        float nf = sd * (WT + T * 0.5f);
        box(pr, o0 - 0.09f, base, nf - T * 0.5f, o0, base + 2.39f, nf + T * 0.5f, steel);
        box(pr, o1, base, nf - T * 0.5f, o1 + 0.09f, base + 2.39f, nf + T * 0.5f, steel);
        box(pr, o0 - 0.09f, base + DOOR_HEAD, nf - T * 0.5f, o1 + 0.09f, base + 2.39f, nf + T * 0.5f, steel);
    }
    if (op.leafRoom) {   // the leaf, swung back flat against the -side face beside the frame
        float nf = -(WT + 0.035f);
        box(pr, o1 + 0.10f, base + 0.02f, nf - 0.022f, o1 + 1.38f, base + 2.27f, nf + 0.022f, Rgba{ 96, 104, 100, 254 });
        box(pr, o1 + 0.22f, base + 1.00f, nf - 0.05f, o1 + 1.26f, base + 1.06f, nf - 0.02f, dark);   // push bar
        box(pr, o1 + 0.40f, base + 1.55f, nf - 0.03f, o1 + 1.08f, base + 1.95f, nf - 0.022f, Rgba{ 60, 70, 76, 254 });   // wired glass
    }
    // the glyph: strokes of paint between lattice points, both faces
    const uint8_t *pts = op.glyph;
    const int np = op.glyphLen;
    const Rgba paint = { 250, 238, 190, 254 };
    const Vec2 uv = PLAIN_UV;
    float sc = 0.30f, cA = (o0 + o1) * 0.5f, cY = base + 2.78f;
    for (int sd = -1; sd <= 1; sd += 2) {
        float nf = sd * (WT + 0.0025f);
        for (int i = 0; i + 1 < np; i++) {
            float pa = cA + ((pts[i] % 3) - 1) * sc, py = cY + ((pts[i] / 3) - 1) * sc;
            float qa = cA + ((pts[i + 1] % 3) - 1) * sc, qy = cY + ((pts[i + 1] / 3) - 1) * sc;
            if (pts[i] == pts[i + 1]) { qa += sc * 0.6f; }
            float da = qa - pa, dy = qy - py, L = sqrtf(da * da + dy * dy) + 1e-4f;
            float ta = -dy / L * 0.065f, ty = da / L * 0.065f;          // half a brush width, across
            Vec3 A = P(pa - ta, py - ty, nf), B = P(qa - ta, qy - ty, nf), C = P(qa + ta, qy + ty, nf), D = P(pa + ta, py + ty, nf);
            Vec3 nn = ax == 0 ? Vec3{ 0, 0, (float)sd } : Vec3{ (float)sd, 0, 0 };
            bool flip = (ax == 0) ? sd > 0 : sd < 0;
            if (flip) fx.quad(B, A, D, C, nn, uv, uv, uv, uv, paint);
            else      fx.quad(A, B, C, D, nn, uv, uv, uv, uv, paint);
        }
        // a dot where the stroke starts
        float pa = cA + ((pts[0] % 3) - 1) * sc, py = cY + ((pts[0] / 3) - 1) * sc;
        box(fx, pa - 0.04f, py - 0.04f, nf - 0.001f, pa + 0.04f, py + 0.04f, nf + 0.001f, paint);
        // the caged bulkhead: a warm lens (raw emissive) in a wire cage
        float lf = sd * (WT + 0.07f);
        box(pr, cA - 0.13f, base + 3.18f, sd * WT, cA + 0.13f, base + 3.36f, lf, dark);
        box(pr, cA - 0.09f, base + 3.20f, lf - sd * 0.03f, cA + 0.09f, base + 3.34f, lf + sd * 0.012f,
            Rgba{ 255, 206, 140, 60 });
        for (int b = -1; b <= 1; b++)
            box(pr, cA + b * 0.07f - 0.006f, base + 3.18f, lf + sd * 0.012f, cA + b * 0.07f + 0.006f, base + 3.36f,
                lf + sd * 0.024f, dark);
    }
}

// Calls emit(xa, za, xb, zb) for the parts of a rectangle over cells of F that
// have a floor, or once for the whole of it without F. A board over a stair or
// the hole it climbs through is cut back to the floor round it.
template <class Emit>
static void overFloor(const ChunkFloorplan *F, float xa, float za, float xb, float zb, Emit emit) {
    if (!F) { emit(xa, za, xb, zb); return; }
    const float ox = F->cx * CHUNK, oz = F->cz * CHUNK;
    const int i0 = std::max(0, (int)floorf((xa - ox) / CELL)), i1 = std::min(CCELLS - 1, (int)floorf((xb - ox) / CELL));
    const int k0 = std::max(0, (int)floorf((za - oz) / CELL)), k1 = std::min(CCELLS - 1, (int)floorf((zb - oz) / CELL));
    auto floored = [&](int i, int k) { FloorKind f = F->cells[i][k].floor; return f != FloorKind::Hole && f != FloorKind::Stair; };
    bool all = true;
    for (int i = i0; i <= i1; i++) for (int k = k0; k <= k1; k++) all = all && floored(i, k);
    if (all) { emit(xa, za, xb, zb); return; }
    for (int i = i0; i <= i1; i++) for (int k = k0; k <= k1; k++) {
        if (!floored(i, k)) continue;
        const float ca = std::max(xa, ox + i * CELL), cb = std::min(xb, ox + (i + 1) * CELL);
        const float da = std::max(za, oz + k * CELL), db = std::min(zb, oz + (k + 1) * CELL);
        if (cb > ca && db > da) emit(ca, da, cb, db);
    }
}

// Floorboards over x0..x1, z0..z1 on a floor at y: 145 mm strips east-west, random
// lengths, staggered, each its own shade, edge to edge in one layer. Gaps over
// a dark underlay shimmered as the camera moved (a 6 mm gap is under a pixel
// a few metres off), and on a phone the underlay z-fought the boards. Alpha
// 255 so the wood takes its relief and gloss. `tone` scales the wood's colour.
// With F, only over the cells that have a floor (overFloor).
static void addPlanks(MB &pr, Rng &r, float x0, float z0, float x1, float z1, float y, float tone,
                      const ChunkFloorplan *F = nullptr) {
    const float WU0 = 0.51f, WV0 = 0.02f, WU1 = 0.99f, WV1 = 0.48f;   // props atlas: wood
    const Vec3 up = { 0, 1, 0 };
    const float PW = 0.145f, Y = y + 0.002f;
    for (float z = z0; z < z1 - 0.01f; z += PW) {
        float zb = std::min(z + PW, z1);
        float x = x0 - r.f01() * 1.2f;
        while (x < x1) {
            float len = 0.9f + r.f01() * 1.6f;
            float xa = std::max(x, x0), xb = std::min(x + len, x1);
            if (xb - xa > 0.0f) {
                float ou = WU0 + r.f01() * (WU1 - WU0 - 0.26f), ov = WV0 + r.f01() * (WV1 - WV0 - 0.05f);
                float k = (0.80f + 0.34f * r.f01()) * tone;
                Rgba t = { cl8(150 * k), cl8(104 * k), cl8(70 * k), 255 };
                const float va = ov, vb = ov + 0.03f;
                overFloor(F, xa, z, xb, zb, [&](float pa, float qa, float pb, float qb) {
                    const float ua = ou + (pa - xa) * 0.11f, ub = ou + (pb - xa) * 0.11f;
                    pr.quad({pa,Y,qa},{pa,Y,qb},{pb,Y,qb},{pb,Y,qa}, up, {ua,va},{ua,vb},{ub,vb},{ub,va}, t);
                });
            }
            x += len;
        }
    }
}

// ---- the Manila Room: floorboards, manila paper, an octagonal table with a
// cupboard, two chairs, notes, a chandelier, and an open wooden door in each
// wall. rx/rz is the room's centre (a cell corner), cy its ceiling; the floor is
// 0 (generate keeps it flat).
static void addManilaRoom(MB &pr, MB &fx, MB &ao, float rx, float rz, float cy, uint32_t h) {
    const float R = 4.0f, IN = R - WT;       // half-size of the room, and of its inside
    const float WU0 = 0.51f, WV0 = 0.02f, WU1 = 0.99f, WV1 = 0.48f;   // props atlas: wood
    auto wood = [&](MB &mb, float cxp, float czp, float yaw, float hx, float hz, float y0, float y1, Rgba t) {
        addPropBox(mb, cxp, czp, yaw, hx, hz, y0, y1, WU0, WV0, WU1, WV1, WU0, WV0, WU1, WV1, t, 0.004f);
    };
    Rng r(((uint64_t)h << 1) ^ 0x3A11AULL);

    addPlanks(pr, r, rx - R, rz - R, rx + R, rz + R, 0.0f, 1.0f);

    // Manila paper on the four inside faces: 500 mm tiles 1.5 mm off the plaster,
    // from the skirting to the ceiling and round each doorway, anchored to the world
    // grid so the lattice runs unbroken across the cuts.
    const FixtureRect &M = FIXTURES[FIX_MANILA];
    auto tileRect = [&](int axis, float fixed, float nsgn, float a0, float a1, float y0, float y1) {
        const float T = 0.5f;
        for (float a = floorf(a0 / T) * T; a < a1 - 1e-4f; a += T)
            for (float y = floorf(y0 / T) * T; y < y1 - 1e-4f; y += T) {
                float qa0 = std::max(a, a0), qa1 = std::min(a + T, a1);
                float qy0 = std::max(y, y0), qy1 = std::min(y + T, y1);
                if (qa1 - qa0 < 1e-3f || qy1 - qy0 < 1e-3f) continue;
                float ua = M.u0 + (M.u1 - M.u0) * (qa0 - a) / T, ub = M.u0 + (M.u1 - M.u0) * (qa1 - a) / T;
                float va = M.v1 - (M.v1 - M.v0) * (qy0 - y) / T, vb = M.v1 - (M.v1 - M.v0) * (qy1 - y) / T;
                Rgba c = { 255, 255, 255, 254 };
                if (axis == 0) {   // face at z = fixed, running along x
                    Vec3 n = { 0, 0, nsgn };
                    if (nsgn > 0) fx.quad({qa1,qy0,fixed},{qa0,qy0,fixed},{qa0,qy1,fixed},{qa1,qy1,fixed}, n,
                                          {ub,va},{ua,va},{ua,vb},{ub,vb}, c);
                    else          fx.quad({qa0,qy0,fixed},{qa1,qy0,fixed},{qa1,qy1,fixed},{qa0,qy1,fixed}, n,
                                          {ua,va},{ub,va},{ub,vb},{ua,vb}, c);
                } else {           // face at x = fixed, running along z
                    Vec3 n = { nsgn, 0, 0 };
                    if (nsgn > 0) fx.quad({fixed,qy0,qa0},{fixed,qy0,qa1},{fixed,qy1,qa1},{fixed,qy1,qa0}, n,
                                          {ua,va},{ub,va},{ub,vb},{ua,vb}, c);
                    else          fx.quad({fixed,qy0,qa1},{fixed,qy0,qa0},{fixed,qy1,qa0},{fixed,qy1,qa1}, n,
                                          {ub,va},{ua,va},{ua,vb},{ub,vb}, c);
                }
            }
    };
    // Door openings in room-local cells: north in cell 7, south 8, west 8, east 7
    // (stampManila in generate). Cell c's opening runs from its edge + 0.35 to
    // + 1.65.
    auto face = [&](int axis, float fixed, float nsgn, int doorCell) {
        float a0 = (axis == 0 ? rx : rz) - IN, a1 = (axis == 0 ? rx : rz) + IN;
        float o0 = (axis == 0 ? rx : rz) - R + (doorCell - MANILA_LO) * CELL + DOOR_LO, o1 = o0 + 1.30f;
        const float y0 = 0.135f, yo = DOOR_HEAD;
        tileRect(axis, fixed, nsgn, a0, o0 - 0.06f, y0, cy);    // left of the frame
        tileRect(axis, fixed, nsgn, o1 + 0.06f, a1, y0, cy);    // right of it
        tileRect(axis, fixed, nsgn, o0 - 0.06f, o1 + 0.06f, yo + 0.06f, cy);   // over the head
        // The door, open flat against the wall beside its frame: a leaf, two panels
        // and a brass knob.
        float lc = o1 + 0.08f + 0.64f;                       // leaf centre along the wall
        float off = fixed + nsgn * 0.03f;                    // standing just off the face
        Rgba leaf = { 118, 78, 50, 255 }, panel = { 98, 64, 40, 255 };
        if (axis == 0) {
            wood(pr, lc, off, 0, 0.64f, 0.022f, 0.01f, 2.27f, leaf);
            wood(pr, lc, off + nsgn * 0.02f, 0, 0.48f, 0.006f, 0.25f, 1.05f, panel);
            wood(pr, lc, off + nsgn * 0.02f, 0, 0.48f, 0.006f, 1.25f, 2.05f, panel);
            addSolidBox(pr, lc + 0.50f, 0.98f, off + nsgn * 0.02f - 0.025f, lc + 0.56f, 1.04f,
                        off + nsgn * 0.02f + 0.025f, Rgba{ 200, 160, 70, 254 });
        } else {
            wood(pr, off, lc, 0, 0.022f, 0.64f, 0.01f, 2.27f, leaf);
            wood(pr, off + nsgn * 0.02f, lc, 0, 0.006f, 0.48f, 0.25f, 1.05f, panel);
            wood(pr, off + nsgn * 0.02f, lc, 0, 0.006f, 0.48f, 1.25f, 2.05f, panel);
            addSolidBox(pr, off + nsgn * 0.02f - 0.025f, 0.98f, lc + 0.50f, off + nsgn * 0.02f + 0.025f,
                        1.04f, lc + 0.56f, Rgba{ 200, 160, 70, 254 });
        }
    };
    const float D = 0.0015f;
    face(0, rz - IN + D, +1, 7);    // north wall, facing into the room (+z)
    face(0, rz + IN - D, -1, 8);    // south
    face(1, rx - IN + D, +1, 8);    // west
    face(1, rx + IN - D, -1, 7);    // east

    // The octagonal table on a plinth, with its cupboard under the top.
    auto octo = [&](float r0, float y0, float y1, Rgba t, bool top) {
        const float rr = r0 / cosf(TAU / 16);            // r0 is flat-to-centre
        for (int i = 0; i < 8; i++) {
            float a = TAU * i / 8 + TAU / 16, b = TAU * (i + 1) / 8 + TAU / 16, m = (a + b) * 0.5f;
            Vec3 p0 = { rx + rr * cosf(a), y0, rz + rr * sinf(a) }, p1 = { rx + rr * cosf(b), y0, rz + rr * sinf(b) };
            Vec3 p2 = { p1.x, y1, p1.z }, p3 = { p0.x, y1, p0.z };
            float ua = WU0 + 0.05f * i, ub = ua + 0.05f;
            pr.quad(p0, p1, p2, p3, { cosf(m), 0, sinf(m) }, {ua,WV1}, {ub,WV1}, {ub,WV1-0.05f}, {ua,WV1-0.05f}, t);
            if (top) {
                Vec2 c = { (WU0 + WU1) * 0.5f, (WV0 + WV1) * 0.5f };
                auto tuv = [&](Vec3 p) { return Vec2{ c.x + (p.x - rx) * 0.35f, c.y + (p.z - rz) * 0.35f }; };
                pr.tri({ rx, y1, rz }, p3, p2, { 0, 1, 0 }, c, tuv(p3), tuv(p2), t);
            }
        }
    };
    Rgba top = { 132, 86, 54, 255 }, body = { 104, 68, 44, 255 };
    octo(0.48f, 0.00f, 0.07f, Rgba{ 70, 46, 30, 255 }, true);    // plinth
    octo(0.42f, 0.07f, 0.73f, body, true);                          // the cupboard
    octo(0.64f, 0.73f, 0.785f, top, true);                          // the top
    for (int i = 0; i < 8; i += 2) {                                // cupboard doors: a knob on alternate faces
        float m = TAU * i / 8 + TAU / 8;
        float kx = rx + 0.425f * cosf(m), kz = rz + 0.425f * sinf(m);
        addSolidBox(pr, kx - 0.015f, 0.44f, kz - 0.015f, kx + 0.015f, 0.47f, kz + 0.015f, Rgba{ 200, 160, 70, 254 });
    }
    addContactShadow(ao, rx, rz, 0.0f, 0.0f, 0.52f, 0.52f);

    // Two chairs, one either side.
    for (int sgn = -1; sgn <= 1; sgn += 2) {
        float chx = rx + sgn * 1.02f, chz = rz;
        Rgba cw = { 112, 74, 46, 255 };
        wood(pr, chx, chz, 0, 0.21f, 0.21f, 0.43f, 0.47f, cw);                        // seat
        for (int lx = -1; lx <= 1; lx += 2) for (int lz = -1; lz <= 1; lz += 2)
            wood(pr, chx + lx * 0.18f, chz + lz * 0.18f, 0, 0.018f, 0.018f, 0.0f, 0.43f, cw);
        float bx = chx + sgn * 0.19f;                                                 // the back, away from the table
        for (int lz = -1; lz <= 1; lz += 2) wood(pr, bx, chz + lz * 0.18f, 0, 0.018f, 0.018f, 0.47f, 0.93f, cw);
        wood(pr, bx, chz, 0, 0.014f, 0.19f, 0.74f, 0.90f, cw);
        wood(pr, bx, chz, 0, 0.012f, 0.19f, 0.56f, 0.61f, cw);
        addContactShadow(ao, chx, chz, 0.0f, 0.0f, 0.22f, 0.22f);
    }

    // The notes on the table; Game reads them on E.
    const FixtureRect &N = FIXTURES[FIX_NOTE];
    for (int i = 0; i < 4; i++) {
        float a = r.f01() * TAU, d = 0.12f + r.f01() * 0.30f, rot = r.f01() * TAU;
        float nx = rx + cosf(a) * d, nz = rz + sinf(a) * d, y = MANILA_TABLE_REST + 0.0012f * i;
        float c = cosf(rot), s2 = sinf(rot), hw = N.halfW, hh = N.halfH;
        auto P = [&](float u, float v) { return Vec3{ nx + u * c - v * s2, y, nz + u * s2 + v * c }; };
        fx.quad(P(-hw,-hh), P(-hw,hh), P(hw,hh), P(hw,-hh), { 0, 1, 0 },
                { N.u0, N.v0 }, { N.u0, N.v1 }, { N.u1, N.v1 }, { N.u1, N.v0 }, Rgba{ 255, 255, 255, 254 });
    }

    // The chandelier: chain, brass hub, six arms, six bulbs. The bulbs are raw
    // emissive (alpha 60); the light they throw is the shader's uLamp, which Game
    // points here while the room is near.
    {
        Rgba brass = { 186, 146, 72, 254 };
        float hy = cy - 0.78f;
        addSolidBox(pr, rx - 0.008f, hy + 0.10f, rz - 0.008f, rx + 0.008f, cy, rz + 0.008f, Rgba{ 90, 80, 60, 254 });
        addSolidBox(pr, rx - 0.06f, hy - 0.05f, rz - 0.06f, rx + 0.06f, hy + 0.10f, rz + 0.06f, brass);
        addSolidBox(pr, rx - 0.10f, cy - 0.03f, rz - 0.10f, rx + 0.10f, cy, rz + 0.10f, brass);   // ceiling rose
        for (int i = 0; i < 6; i++) {
            float a = TAU * i / 6;
            float ex = rx + cosf(a) * 0.34f, ez = rz + sinf(a) * 0.34f;
            for (int sgm = 0; sgm < 4; sgm++) {                 // the arm, as a few short boxes out and up
                float t0 = sgm / 4.0f, t1 = (sgm + 1) / 4.0f;
                float ax = rx + cosf(a) * 0.34f * t1, az = rz + sinf(a) * 0.34f * t1;
                float ay = hy + 0.02f * sinf(t0 * 3.1416f) - 0.03f * t1;
                addSolidBox(pr, ax - 0.012f, ay - 0.012f, az - 0.012f, ax + 0.012f, ay + 0.012f, az + 0.012f, brass);
            }
            addSolidBox(pr, ex - 0.03f, hy - 0.05f, ez - 0.03f, ex + 0.03f, hy - 0.01f, ez + 0.03f, brass);   // cup
            addSolidBox(pr, ex - 0.018f, hy - 0.01f, ez - 0.018f, ex + 0.018f, hy + 0.07f, ez + 0.018f,
                        Rgba{ 255, 196, 120, 60 });                                                        // bulb
        }
    }
}

// ---- fixtures (core's ChunkLayout decides where; these decide how they look).
// Decals stand this far off their face: flush, they z-fight and lose at range.
static const float DECAL_OFF = 0.006f;
static const Rgba FIXC = { 255, 255, 255, 254 };   // atlas-textured fixture, no relief

// A lift (Level 1): shut doors, a floor indicator and a lit call button.
static void addLiftDoor(MB &pr, const Fixture &lf) {
    const float gx = lf.pos.x, nb = lf.pos.y, zf = lf.pos.z, sgn = lf.normal.z;
    auto zb = [&](float x0, float y0, float x1, float y1, float d0, float d1, Rgba c) {
        addSolidBox(pr, x0, y0, std::min(zf + sgn * d0, zf + sgn * d1), x1, y1, std::max(zf + sgn * d0, zf + sgn * d1), c);
    };
    Rgba frame = { 92, 94, 92, 254 }, leaf = { 142, 146, 144, 254 }, seam = { 40, 42, 42, 254 };
    zb(gx + 0.30f, nb, gx + 1.70f, nb + 2.46f, 0.0f, 0.03f, frame);                       // surround
    zb(gx + 0.38f, nb, gx + 0.995f, nb + 2.38f, 0.03f, 0.045f, leaf);                     // two leaves
    zb(gx + 1.005f, nb, gx + 1.62f, nb + 2.38f, 0.03f, 0.045f, leaf);
    zb(gx + 0.995f, nb, gx + 1.005f, nb + 2.38f, 0.03f, 0.042f, seam);
    zb(gx + 0.62f, nb + 2.52f, gx + 1.38f, nb + 2.70f, 0.0f, 0.03f, seam);                 // floor indicator
    zb(gx + 0.93f, nb + 2.55f, gx + 1.07f, nb + 2.67f, 0.03f, 0.036f, Rgba{ 255, 120, 40, 60 });
    zb(gx + 1.86f, nb + 1.00f, gx + 1.96f, nb + 1.30f, 0.0f, 0.02f, frame);               // call plate
    zb(gx + 1.89f, nb + 1.12f, gx + 1.93f, nb + 1.18f, 0.02f, 0.03f, Rgba{ 255, 236, 180, 60 });
}

// An outlet, switch, grille or exit sign: a FIXTURES cell on the wall face. The
// UVs mirror with the face so signage reads the right way round.
static void addWallFitting(MB &fx, const Fixture &wf) {
    int id = FIX_OUTLET;
    switch (wf.kind) {
    case FixtureKind::BrokenOutlet: id = FIX_OUTLET_BROKEN; break;
    case FixtureKind::Switch:       id = FIX_SWITCH; break;
    case FixtureKind::Grille:       id = FIX_GRILLE; break;
    case FixtureKind::ExitSign:     id = FIX_SIGN; break;
    default: break;
    }
    const FixtureRect &f = FIXTURES[id];
    const float y0 = wf.pos.y - f.halfH, y1 = wf.pos.y + f.halfH;
    if (wf.normal.z != 0.0f) {   // on a north (x-running) wall
        bool plus = wf.normal.z > 0;
        float zf = plus ? wf.pos.z + DECAL_OFF : wf.pos.z - DECAL_OFF;
        float x0 = wf.pos.x - f.halfW, x1 = wf.pos.x + f.halfW;
        if (plus) fx.quad({x0,y0,zf},{x1,y0,zf},{x1,y1,zf},{x0,y1,zf},{0,0,1},
                          {f.u0,f.v1},{f.u1,f.v1},{f.u1,f.v0},{f.u0,f.v0}, FIXC);
        else      fx.quad({x1,y0,zf},{x0,y0,zf},{x0,y1,zf},{x1,y1,zf},{0,0,-1},
                          {f.u0,f.v1},{f.u1,f.v1},{f.u1,f.v0},{f.u0,f.v0}, FIXC);
    } else {                     // on a west (z-running) wall
        bool plus = wf.normal.x > 0;
        float xf = plus ? wf.pos.x + DECAL_OFF : wf.pos.x - DECAL_OFF;
        float z0 = wf.pos.z - f.halfW, z1 = wf.pos.z + f.halfW;
        if (plus) fx.quad({xf,y0,z1},{xf,y0,z0},{xf,y1,z0},{xf,y1,z1},{1,0,0},
                          {f.u0,f.v1},{f.u1,f.v1},{f.u1,f.v0},{f.u0,f.v0}, FIXC);
        else      fx.quad({xf,y0,z0},{xf,y0,z1},{xf,y1,z1},{xf,y1,z0},{-1,0,0},
                          {f.u0,f.v1},{f.u1,f.v1},{f.u1,f.v0},{f.u0,f.v0}, FIXC);
    }
}

// A diffuser lies flat in the tile grid; a sprinkler hangs below it on a dropper.
static void addCeilingFitting(MB &fx, const Fixture &cf) {
    const float ccx = cf.pos.x, cyc = cf.pos.y, ccz = cf.pos.z;
    if (cf.kind == FixtureKind::Diffuser) {
        const FixtureRect &f = FIXTURES[FIX_DIFFUSER];
        float yq = cyc - 0.008f;
        fx.quad({ccx-f.halfW,yq,ccz-f.halfH},{ccx-f.halfW,yq,ccz+f.halfH},
                {ccx+f.halfW,yq,ccz+f.halfH},{ccx+f.halfW,yq,ccz-f.halfH},{0,-1,0},
                {f.u0,f.v0},{f.u0,f.v1},{f.u1,f.v1},{f.u1,f.v0}, FIXC);
        return;
    }
    const Rgba BRASS = { 158, 126, 66, 254 };
    addSolidBox(fx, ccx-0.016f, cyc-0.085f, ccz-0.016f, ccx+0.016f, cyc, ccz+0.016f, BRASS);
    addSolidBox(fx, ccx-0.033f, cyc-0.085f, ccz-0.033f, ccx+0.033f, cyc-0.070f, ccz+0.033f, BRASS);
    addSolidBox(fx, ccx-0.045f, cyc-0.100f, ccz-0.045f, ccx+0.045f, cyc-0.090f, ccz+0.045f, BRASS);
}

// Conduit: a steel channel standing CDY off the wall face.
static void addConduit(MB &fx, const Fixture &c) {
    const Rgba STEEL = { 138, 136, 130, 254 };
    const float CDY = 0.052f, y = c.pos.y;
    if (c.normal.z != 0.0f) {
        float z0 = c.normal.z > 0 ? c.pos.z : c.pos.z - CDY;
        addSolidBox(fx, c.pos.x, y, z0, c.end.x, y + 0.046f, z0 + CDY, STEEL);
    } else {
        float x0 = c.normal.x > 0 ? c.pos.x : c.pos.x - CDY;
        addSolidBox(fx, x0, y, c.pos.z, x0 + CDY, y + 0.046f, c.end.z, STEEL);
    }
}

// A phrase from the 4 x 8 scrawl atlas, tilted and tinted per instance so the
// same cell twice does not look like one decal.
static void addScrawl(MB &scr, const Fixture &s) {
    static const Rgba TINT[4] = { { 255, 255, 255, 255 }, { 236, 228, 214, 255 },
                                   { 216, 210, 212, 255 }, { 248, 234, 208, 255 } };
    const int ph = s.variant;
    const float u0 = (ph & 3) * 0.25f, v0 = (ph >> 2) * 0.125f, u1 = u0 + 0.25f, v1 = v0 + 0.125f;
    const Rgba tc = TINT[s.tone];   // alpha stays 255: see the shader's alpha coding
    const float my = s.pos.y, hw = s.w, hh = s.h, cq = cosf(s.angle), sq = sinf(s.angle);
    if (s.normal.z != 0.0f) {
        bool plus = s.normal.z > 0;
        float zf = plus ? s.pos.z + DECAL_OFF : s.pos.z - DECAL_OFF, mx = s.pos.x;
        auto co = [&](float sx, float sy) {
            return Vec3{ mx + sx * hw * cq - sy * hh * sq, my + sx * hw * sq + sy * hh * cq, zf };
        };
        if (plus) scr.quad(co(-1,-1), co(1,-1), co(1,1), co(-1,1), {0,0,1},
                           {u0,v1},{u1,v1},{u1,v0},{u0,v0}, tc);
        else      scr.quad(co(1,-1), co(-1,-1), co(-1,1), co(1,1), {0,0,-1},
                           {u0,v1},{u1,v1},{u1,v0},{u0,v0}, tc);
    } else {
        bool plus = s.normal.x > 0;
        float xf = plus ? s.pos.x + DECAL_OFF : s.pos.x - DECAL_OFF, mz = s.pos.z;
        auto co = [&](float sz, float sy) {
            return Vec3{ xf, my + sz * hw * sq + sy * hh * cq, mz + sz * hw * cq - sy * hh * sq };
        };
        if (plus) scr.quad(co(1,-1), co(-1,-1), co(-1,1), co(1,1), {1,0,0},
                           {u0,v1},{u1,v1},{u1,v0},{u0,v0}, tc);
        else      scr.quad(co(-1,-1), co(1,-1), co(1,1), co(-1,1), {-1,0,0},
                           {u0,v1},{u1,v1},{u1,v0},{u0,v0}, tc);
    }
}

// A service pipe, one cell long, with a collar where the layout says.
static void addPipe(MB &pr, const Fixture &p) {
    const float r = p.w, py = p.pos.y;
    const Rgba pc = p.tone ? Rgba{ 78, 54, 40, 255 }    // rusted iron
                            : Rgba{ 62, 60, 66, 255 };   // dull steel
    const Rgba collar = { 96, 74, 56, 255 };
    if (p.end.x != p.pos.x) {   // along x
        addSolidBox(pr, p.pos.x, py - r, p.pos.z - r, p.end.x, py + r, p.pos.z + r, pc);
        if (p.variant)
            addSolidBox(pr, p.pos.x + 0.85f, py - r - 0.03f, p.pos.z - r - 0.03f,
                        p.pos.x + 1.15f, py + r + 0.03f, p.pos.z + r + 0.03f, collar);
    } else {
        addSolidBox(pr, p.pos.x - r, py - r, p.pos.z, p.pos.x + r, py + r, p.end.z, pc);
        if (p.variant)
            addSolidBox(pr, p.pos.x - r - 0.03f, py - r - 0.03f, p.pos.z + 0.85f,
                        p.pos.x + r + 0.03f, py + r + 0.03f, p.pos.z + 1.15f, collar);
    }
}

// A crepe streamer: two quads sagging to the low point between its ends.
static void addStreamer(MB &pr, const Fixture &s) {
    const float ax = s.pos.x, az = s.pos.z, bx2 = s.end.x, bz2 = s.end.z, ytop = s.pos.y, ymid = s.h;
    const float mx2 = (ax + bx2) * 0.5f, mz2 = (az + bz2) * 0.5f;
    const Rgba sc = PARTY_RGBA[s.variant];
    const float dx2 = bx2 - ax, dz2 = bz2 - az, dl = sqrtf(dx2 * dx2 + dz2 * dz2) + 1e-4f;
    const Vec3 nrm = { dz2 / dl, 0, -dx2 / dl };
    const Vec2 uvp = PLAIN_UV;   // plain-metal corner of the prop atlas: flat colour
    pr.quad({ ax, ytop, az }, { mx2, ymid + 0.06f, mz2 }, { mx2, ymid, mz2 }, { ax, ytop - 0.06f, az },
            nrm, uvp, uvp, uvp, uvp, sc);
    pr.quad({ mx2, ymid + 0.06f, mz2 }, { bx2, ytop, bz2 }, { bx2, ytop - 0.06f, bz2 }, { mx2, ymid, mz2 },
            nrm, uvp, uvp, uvp, uvp, sc);
}

// The builders a fixture can land in.
// An auditorium's fittings round its screen, which sceneDraws draws so it can
// show a film. The room's frame: s across from the u = 0 wall, t back from
// the screen wall's centreline, both in metres; the cells are 2 m in each.
// Backstage is behind the screen wall, at negative t.
static void addAuditorium(MB &pr, MB &fx, const Fixture &f) {
    const int dir = f.variant;
    const Vec3 n = f.normal;
    const Vec3 A[4] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 0, -1 }, { 0, 0, 1 } };
    const Vec3 a = A[dir & 3];
    const float half = AUD_N * CELL * 0.5f, depth = AUD_N * CELL, behind = AUD_BACKSTAGE * CELL;
    const Vec3 w0 = { f.pos.x - n.x * (WT + AUD_SCREEN_OFF) - a.x * half, 0,
                      f.pos.z - n.z * (WT + AUD_SCREEN_OFF) - a.z * half };
    auto at = [&](float s, float t) { return Vec3{ w0.x + a.x * s + n.x * t, 0, w0.z + a.z * s + n.z * t }; };
    // A box from (s0, t0) to (s1, t1), y0 to y1; the axes are the world's.
    auto box = [&](MB &mb, float s0, float t0, float s1, float t1, float y0, float y1, Rgba c) {
        Vec3 p = at(s0, t0), q = at(s1, t1);
        addSolidBox(mb, std::min(p.x, q.x), y0, std::min(p.z, q.z), std::max(p.x, q.x), y1, std::max(p.z, q.z), c);
    };
    const float face = WT, wallH = LEVEL_RULES[THEATER].wallH;
    const float y0 = audElev(0) * ELEV_UNIT + AUD_SCREEN_LIFT, y1 = wallH - AUD_SCREEN_TOP;
    const float s0 = half - AUD_SCREEN_W * 0.5f, s1 = half + AUD_SCREEN_W * 0.5f;
    const float floorLo = audElev(AUD_BACKSTAGE) * ELEV_UNIT;
    // Black masking round the screen; it stands proud of the screen's plane, so
    // the two never share a depth.
    const Rgba mask = { 12, 12, 14, 254 };
    const float m0 = face, m1 = face + AUD_SCREEN_OFF + 0.05f;
    box(pr, s0 - 0.40f, m0, s0, m1, y0 - 0.20f, y1 + 0.20f, mask);
    box(pr, s1, m0, s1 + 0.40f, m1, y0 - 0.20f, y1 + 0.20f, mask);
    box(pr, s0, m0, s1, m1, y1, y1 + 0.20f, mask);
    box(pr, s0, m0, s1, m1, y0 - 0.20f, y0, mask);
    box(pr, s0 - 0.40f, m0, s1 + 0.40f, m1, floorLo, y0 - 0.20f, Rgba{ 20, 18, 18, 254 });
    // Velvet curtains drawn back either side, in folds, and a valance along the top.
    const Rgba velvet = { 104, 14, 22, 255 }, velvetDark = { 70, 8, 14, 255 };
    for (int side = 0; side < 2; side++) {
        float e = side ? s1 + 0.40f : s0 - 0.40f, dirS = side ? 1.0f : -1.0f;
        for (int fold = 0; fold < 7; fold++) {
            float fa = e + dirS * fold * 0.22f, fb = fa + dirS * 0.22f;
            float out = 0.16f + 0.12f * (fold & 1) + 0.03f * fold;
            box(pr, std::min(fa, fb), face, std::max(fa, fb), face + out, floorLo, wallH - 0.6f,
                (fold & 1) ? velvet : velvetDark);
        }
    }
    box(pr, 0.0f + face, face, depth - face, face + 0.55f, wallH - 0.6f, wallH, velvet);
    // Amber lights in each aisle step, both edges of the aisle. The floor draws
    // each riser with a half-height step 0.35 m in front of it (stepEdge), so
    // they go on that step's face, or the step hides them.
    const Rgba amber = { 255, 140, 44, 40 };
    for (int u : { 0, AUD_N / 2, AUD_N - 1 })
        for (int v = 1; v < AUD_N; v++) {
            int lo = audElev(v - 1), hi = audElev(v);
            if (hi <= lo) continue;
            float t = v * CELL - behind - 0.35f, yl = lo * ELEV_UNIT + 0.04f;
            for (float sl : { u * CELL + 0.16f, u * CELL + CELL - 0.30f })
                box(pr, sl, t - 0.012f, sl + 0.14f, t, yl, yl + 0.06f, amber);
        }
    // The projection port high in the back wall: a dim lit pane in a black frame.
    const float tb = depth - behind - face, yp = wallH - 1.1f;
    box(pr, half - 0.45f, tb - 0.03f, half + 0.45f, tb, yp - 0.32f, yp + 0.32f, mask);
    box(pr, half - 0.34f, tb - 0.035f, half + 0.34f, tb - 0.03f, yp - 0.22f, yp + 0.22f, Rgba{ 60, 62, 70, 40 });
    // Exit signs over the four doors (World::generate puts them at u = 2 and
    // u = AUD_N - 3 in the back wall, and at both ends of the back aisle).
    auto sign = [&](float s, float t, Vec3 nn) {
        Fixture e;
        e.kind = FixtureKind::ExitSign;
        e.pos = at(s, t);
        e.pos.y = DOOR_HEAD + 0.36f;
        e.normal = nn;
        addWallFitting(fx, e);
    };
    const Vec3 back = { -n.x, 0, -n.z }, right = { -a.x, 0, -a.z };
    sign(2 * CELL + CELL * 0.5f, tb, back);
    sign((AUD_N - 3) * CELL + CELL * 0.5f, tb, back);
    const float backAisle = (AUD_N - 1) * CELL + CELL * 0.5f - behind;
    sign(face, backAisle, a);
    sign(depth - face, backAisle, right);
}

// A film poster in a light box: a black frame round a backlit face (vertex alpha
// 240). The face is split into bands that do not overlap, so no two faces fight
// for depth.
static void addPoster(MB &pr, const Fixture &p) {
    const Vec3 n = p.normal;
    const Vec3 a = n.z != 0.0f ? Vec3{ n.z, 0, 0 } : Vec3{ 0, 0, -n.x };   // along the face
    auto box = [&](float u0, float v0, float u1, float v1, float d0, float d1, Rgba c) {
        Vec3 p0 = { p.pos.x + a.x * u0 + n.x * d0, 0, p.pos.z + a.z * u0 + n.z * d0 };
        Vec3 p1 = { p.pos.x + a.x * u1 + n.x * d1, 0, p.pos.z + a.z * u1 + n.z * d1 };
        addSolidBox(pr, std::min(p0.x, p1.x), p.pos.y + v0, std::min(p0.z, p1.z),
                    std::max(p0.x, p1.x), p.pos.y + v1, std::max(p0.z, p1.z), c);
    };
    const float w = p.w, h = p.h, b = 0.05f;
    const Rgba frame = { 24, 22, 22, 254 };
    box(-w - b, -h - b, w + b, -h, 0.0f, 0.045f, frame);
    box(-w - b, h, w + b, h + b, 0.0f, 0.045f, frame);
    box(-w - b, -h, -w, h, 0.0f, 0.045f, frame);
    box(w, -h, w + b, h, 0.0f, 0.045f, frame);
    static const Rgba GROUND[6] = { { 30, 50, 120, 240 }, { 140, 20, 24, 240 }, { 40, 110, 60, 240 },
                                    { 200, 110, 30, 240 }, { 80, 30, 110, 240 }, { 26, 26, 30, 240 } };
    const uint32_t s = p.seed;
    Rgba g = GROUND[(s >> 4) % 6], fig = { (uint8_t)(g.r / 4), (uint8_t)(g.g / 4), (uint8_t)(g.b / 4), 240 };
    Rgba title = { 236, 228, 210, 240 };
    if ((s >> 7) & 1) fig = { (uint8_t)std::min(255, g.r + 90), (uint8_t)std::min(255, g.g + 90), (uint8_t)std::min(255, g.b + 90), 240 };
    // Title band, picture (a figure with ground either side), credits.
    const float d = 0.03f, fw = 0.10f + ((s >> 9) & 7) * 0.025f, fx0 = -fw + ((s >> 12) & 3) * 0.05f - 0.075f;
    box(-w, h - 0.26f, w, h, 0.0f, d, title);
    box(-w, -h + 0.22f, fx0, h - 0.26f, 0.0f, d, g);
    box(fx0, -h + 0.22f, fx0 + 2 * fw, h - 0.26f, 0.0f, d, fig);
    box(fx0 + 2 * fw, -h + 0.22f, w, h - 0.26f, 0.0f, d, g);
    box(-w, -h, w, -h + 0.22f, 0.0f, d, Rgba{ (uint8_t)(g.r / 2), (uint8_t)(g.g / 2), (uint8_t)(g.b / 2), 240 });
}

// One flat face in a solid colour, wound so its front faces `out`.
static void outwardFace(MB &mb, const Vec3 *p, int n, Vec3 out, Rgba col) {
    const Vec3 e1 = { p[1].x - p[0].x, p[1].y - p[0].y, p[1].z - p[0].z };
    const Vec3 e2 = { p[2].x - p[0].x, p[2].y - p[0].y, p[2].z - p[0].z };
    Vec3 nn = { e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x };
    const float len = sqrtf(nn.x * nn.x + nn.y * nn.y + nn.z * nn.z);
    nn = { nn.x / len, nn.y / len, nn.z / len };
    const bool flip = nn.x * out.x + nn.y * out.y + nn.z * out.z < 0;
    if (flip) nn = { -nn.x, -nn.y, -nn.z };
    const Vec2 u = PLAIN_UV;
    if (n == 3) {
        if (flip) mb.tri(p[0], p[2], p[1], nn, u, u, u, col);
        else      mb.tri(p[0], p[1], p[2], nn, u, u, u, col);
    } else {
        if (flip) mb.quad(p[0], p[3], p[2], p[1], nn, u, u, u, u, col);
        else      mb.quad(p[0], p[1], p[2], p[3], nn, u, u, u, u, col);
    }
}

// Level 94's pastel paints, as the houses look in the lore: cardboard in
// pink, mint, sky blue, butter yellow, lavender and peach. The trim is white
// and the shutters a darker shade of the paint.
static const Rgba HOUSE_PAINT[6] = { { 236, 178, 190, 254 }, { 168, 222, 192, 254 }, { 166, 200, 236, 254 },
                                     { 240, 222, 150, 254 }, { 200, 182, 230, 254 }, { 244, 196, 160, 254 } };

// One storey of a Level 94 house (FixtureKind::House): planks inside, and on
// the outside clapboards in the house's pastel, white corner boards, framed
// windows with shutters, flower boxes under the ground floor's windows, a
// canopy and step at the door, a band where an upper floor sits on the one
// below, and on the top storey a pitched roof whose slopes pass through the
// top of the walls (pos.y) and rise MOTION_ROOF_RISE to a ridge along the long
// side, with a ridge cap, gables over the end walls and a chimney. Flat colours
// at alpha 254, so no relief. The openings are the layout's, so the trim
// follows the walls the generator and the overlays left.
static void addHouse(MB &pr, const Fixture &f, const ChunkLayout &L, const ChunkFloorplan &F) {
    Rng r(((uint64_t)f.seed << 1) ^ 0x94ULL);
    const float x0 = f.pos.x - f.w, z0 = f.pos.z - f.h, x1 = f.pos.x + f.w, z1 = f.pos.z + f.h;
    const float top = f.pos.y;
    addPlanks(pr, r, x0, z0, x1, z1, 0.0f, 0.85f + 0.3f * r.f01(), &F);
    const Rgba paint = HOUSE_PAINT[(f.seed >> 3) % 6];
    const Rgba shade = { cl8(paint.r * 0.62f), cl8(paint.g * 0.62f), cl8(paint.b * 0.62f), 254 };
    const Rgba trim = { 246, 242, 232, 254 }, wood = { 120, 84, 56, 254 };
    static const Rgba FLOWER[3] = { { 220, 54, 70, 254 }, { 246, 210, 60, 254 }, { 236, 120, 190, 254 } };
    // Side s: 0 north, 1 east, 2 south, 3 west. A box on its outer face from
    // along-edge a0..a1, height y0..y1, d0..d1 metres out from the wall's face.
    const int ci0 = (int)lroundf((x0 - L.cx * CHUNK) / CELL), ck0 = (int)lroundf((z0 - L.cz * CHUNK) / CELL);
    const int nx = (int)lroundf((x1 - x0) / CELL), nz = (int)lroundf((z1 - z0) / CELL);
    auto face = [&](int s, float a0, float a1, float y0, float y1, float d0, float d1, Rgba col) {
        const float o0 = WT + d0, o1 = WT + d1;
        switch (s) {
        case 0:  addSolidBox(pr, a0, y0, z0 - o1, a1, y1, z0 - o0, col); break;
        case 2:  addSolidBox(pr, a0, y0, z1 + o0, a1, y1, z1 + o1, col); break;
        case 3:  addSolidBox(pr, x0 - o1, y0, a0, x0 - o0, y1, a1, col); break;
        default: addSolidBox(pr, x1 + o0, y0, a0, x1 + o1, y1, a1, col); break;
        }
    };
    const float RH = 0.30f;   // a clapboard's height
    for (int s = 0; s < 4; s++) {
        const bool alongX = s == 0 || s == 2;
        const int n = alongX ? nx : nz;
        const float e0 = alongX ? x0 : z0;
        for (int c = 0; c < n; c++) {
            // The edge this cell of the side is, as the layout lists its opening.
            const int i = s == 0 || s == 2 ? ci0 + c : s == 3 ? ci0 : ci0 + nx;
            const int k = s == 1 || s == 3 ? ck0 + c : s == 0 ? ck0 : ck0 + nz;
            const Opening *op = L.opening(i, k, !alongX);
            const bool window = op && op->kind == OpeningKind::Window;
            const bool door = op && !window && op->kind != OpeningKind::Rail;
            const float lo = c == 0 ? e0 + c * CELL - WT - 0.04f : e0 + c * CELL;
            const float hi = c == n - 1 ? e0 + (c + 1) * CELL + WT + 0.04f : e0 + (c + 1) * CELL;
            for (int row = 0; row * RH < top - 0.01f; row++) {
                const float ya = row * RH, yb = std::min(top, ya + RH);
                const float d = row & 1 ? 0.036f : 0.022f;
                const float k2 = 0.96f + 0.08f * ((row * 7 + c * 3) % 5) / 4.0f;
                const Rgba board = { cl8(paint.r * k2), cl8(paint.g * k2), cl8(paint.b * k2), 254 };
                const float cutLo = window ? op->sillY - 0.08f : 0.0f, cutHi = op ? op->headY + 0.08f : 0.0f;
                if (op && (window || door) && yb > cutLo && ya < cutHi) {
                    face(s, lo, op->a0 - 0.10f, ya, yb, 0, d, board);
                    face(s, op->a1 + 0.10f, hi, ya, yb, 0, d, board);
                } else {
                    face(s, lo, hi, ya, yb, 0, d, board);
                }
            }
            if (!op || !(window || door)) continue;
            // White frame round the opening, standing proud of the boards.
            const float hd = op->headY, sl = window ? op->sillY : 0.0f;
            face(s, op->a0 - 0.12f, op->a0 - 0.02f, sl - 0.04f, hd + 0.04f, 0, 0.06f, trim);
            face(s, op->a1 + 0.02f, op->a1 + 0.12f, sl - 0.04f, hd + 0.04f, 0, 0.06f, trim);
            face(s, op->a0 - 0.16f, op->a1 + 0.16f, hd + 0.04f, hd + 0.16f, 0, 0.08f, trim);
            if (window) {
                face(s, op->a0 - 0.16f, op->a1 + 0.16f, sl - 0.10f, sl - 0.02f, 0, 0.12f, trim);   // the sill
                // Shutters, open against the boards either side.
                face(s, op->a0 - 0.58f, op->a0 - 0.14f, sl, hd, 0.04f, 0.07f, shade);
                face(s, op->a1 + 0.14f, op->a1 + 0.58f, sl, hd, 0.04f, 0.07f, shade);
                if (f.tone != 2) {   // a flower box under a ground-floor window
                    face(s, op->a0 - 0.05f, op->a1 + 0.05f, sl - 0.34f, sl - 0.12f, 0.02f, 0.24f, wood);
                    for (int fl = 0; fl < 5; fl++) {
                        const float fa = op->a0 + 0.06f + fl * (op->a1 - op->a0 - 0.12f) / 4.0f;
                        face(s, fa - 0.06f, fa + 0.06f, sl - 0.12f, sl - 0.02f + 0.05f * (fl & 1), 0.07f, 0.19f,
                             FLOWER[(f.seed >> (fl * 2)) % 3]);
                    }
                }
            } else {   // a canopy over the door on two brackets, and a step
                face(s, op->a0 - 0.30f, op->a1 + 0.30f, hd + 0.16f, hd + 0.26f, 0, 0.70f, shade);
                face(s, op->a0 - 0.22f, op->a0 - 0.14f, hd - 0.30f, hd + 0.16f, 0, 0.50f, trim);
                face(s, op->a1 + 0.14f, op->a1 + 0.22f, hd - 0.30f, hd + 0.16f, 0, 0.50f, trim);
                face(s, op->a0 - 0.20f, op->a1 + 0.20f, 0.0f, 0.07f, 0, 0.55f, { 170, 166, 156, 254 });
            }
        }
    }
    // White boards up the corners, and a band where this storey sits on the one below.
    // Each corner board wraps the walls' outer corner and sinks 10 cm into them.
    for (int c = 0; c < 4; c++) {
        const float ox = c & 1 ? x1 + WT : x0 - WT, oz = c & 2 ? z1 + WT : z0 - WT;
        const float sx = c & 1 ? 1.0f : -1.0f, sz = c & 2 ? 1.0f : -1.0f;
        addSolidBox(pr, std::min(ox - sx * 0.10f, ox + sx * 0.07f), 0.0f, std::min(oz - sz * 0.10f, oz + sz * 0.07f),
                    std::max(ox - sx * 0.10f, ox + sx * 0.07f), top, std::max(oz - sz * 0.10f, oz + sz * 0.07f), trim);
    }
    if (f.tone == 2)
        for (int s = 0; s < 4; s++) face(s, (s == 0 || s == 2 ? x0 : z0) - WT - 0.07f, (s == 0 || s == 2 ? x1 : z1) + WT + 0.07f,
                                         -0.06f, 0.12f, 0, 0.06f, trim);
    if (f.tone == 1) return;   // the upper floor carries the roof
    static const Rgba ROOF[4] = { { 168, 64, 46, 254 }, { 72, 96, 150, 254 }, { 70, 120, 72, 254 }, { 120, 78, 132, 254 } };
    const Rgba roof = ROOF[f.seed % 4];
    const Rgba under = { (uint8_t)(roof.r / 2), (uint8_t)(roof.g / 2), (uint8_t)(roof.b / 2), 254 };
    const Rgba brick = { 150, 84, 62, 254 };
    // a runs along the ridge, b across it; `at` puts (a, y, b) in the world.
    const bool alongZ = f.variant == 1;
    const float ha = alongZ ? f.h : f.w, hb = alongZ ? f.w : f.h;
    auto at = [&](float a, float y, float b) {
        return alongZ ? Vec3{ f.pos.x + b, y, f.pos.z + a } : Vec3{ f.pos.x + a, y, f.pos.z + b };
    };
    auto dir = [&](float a, float y, float b) { return alongZ ? Vec3{ b, y, a } : Vec3{ a, y, b }; };
    const float eave = top, ridge = eave + MOTION_ROOF_RISE, slope = MOTION_ROOF_RISE / hb;
    const float O = 0.45f, T = 0.12f;   // overhang, and the roof's thickness
    const float edge = eave - O * slope;
    for (int side = -1; side <= 1; side += 2) {
        const float s = (float)side;
        const Vec3 roofTop[4] = { at(-ha - O, edge + T, s * (hb + O)), at(ha + O, edge + T, s * (hb + O)),
                                  at(ha + O, ridge + T, 0), at(-ha - O, ridge + T, 0) };
        outwardFace(pr, roofTop, 4, dir(0, 1, s * slope), roof);
        const Vec3 bot[4] = { at(-ha - O, edge, s * (hb + O)), at(ha + O, edge, s * (hb + O)),
                              at(ha + O, ridge, 0), at(-ha - O, ridge, 0) };
        outwardFace(pr, bot, 4, dir(0, -1, -s * slope), under);
        const Vec3 rim[4] = { at(-ha - O, edge, s * (hb + O)), at(ha + O, edge, s * (hb + O)),
                              at(ha + O, edge + T, s * (hb + O)), at(-ha - O, edge + T, s * (hb + O)) };
        outwardFace(pr, rim, 4, dir(0, 0, s), trim);
        // The roof's end, seen past the gable: its thickness along the slope.
        const Vec3 cut[4] = { at(s * (ha + O), edge, -hb - O), at(s * (ha + O), edge + T, -hb - O),
                              at(s * (ha + O), ridge + T, 0), at(s * (ha + O), ridge, 0) };
        outwardFace(pr, cut, 4, dir(s, 0, 0), trim);
        const Vec3 cut2[4] = { at(s * (ha + O), edge, hb + O), at(s * (ha + O), edge + T, hb + O),
                               at(s * (ha + O), ridge + T, 0), at(s * (ha + O), ridge, 0) };
        outwardFace(pr, cut2, 4, dir(s, 0, 0), trim);
        // The gable over the end wall at a = s * ha, in the house's paint.
        const float ga = s * (ha + WT + 0.03f);
        const Vec3 tri[3] = { at(ga, eave, -hb - WT), at(ga, eave, hb + WT), at(ga, ridge, 0) };
        outwardFace(pr, tri, 3, dir(s, 0, 0), paint);
        // A round attic vent in the gable, as a dark square.
        const Vec3 v0 = at(s * (ha + WT + 0.05f), eave + MOTION_ROOF_RISE * 0.35f, -0.22f);
        const Vec3 v1 = at(s * (ha + WT + 0.05f), eave + MOTION_ROOF_RISE * 0.35f + 0.44f, 0.22f);
        const Vec3 vv[4] = { v0, at(s * (ha + WT + 0.05f), v0.y, 0.22f), v1, at(s * (ha + WT + 0.05f), v1.y, -0.22f) };
        outwardFace(pr, vv, 4, dir(s, 0, 0), { 40, 34, 40, 254 });
    }
    const Vec3 rc0 = at(-ha - O, ridge + T - 0.04f, -0.12f), rc1 = at(ha + O, ridge + T + 0.08f, 0.12f);   // the ridge cap
    addSolidBox(pr, std::min(rc0.x, rc1.x), rc0.y, std::min(rc0.z, rc1.z), std::max(rc0.x, rc1.x), rc1.y, std::max(rc0.z, rc1.z), under);
    // A chimney through one slope, a third of the way along.
    const float ca = ha * (r.f01() < 0.5f ? -0.45f : 0.45f), cb = hb * 0.45f;
    // Its foot stays above the ceiling: at the ceiling's height it fights it for depth.
    const Vec3 c0 = at(ca - 0.28f, eave + 0.05f, cb - 0.28f), c1 = at(ca + 0.28f, ridge + 0.75f, cb + 0.28f);
    addSolidBox(pr, std::min(c0.x, c1.x), c0.y, std::min(c0.z, c1.z), std::max(c0.x, c1.x), c1.y, std::max(c0.z, c1.z), brick);
}

// A wall telephone: back plate, body, keypad, the handset hung on its left and
// a coiled cord. Each part stands at least 8 mm off the one behind it, so no two
// faces are near enough to fight on a phone's depth buffer.
static void addPhone(MB &pr, const Fixture &pf) {
    // u to the right as seen from in front, y about the centre, d out of the face.
    const Vec3 n = pf.normal, right = { n.z, 0.0f, -n.x };
    auto box = [&](float u0, float u1, float y0, float y1, float d0, float d1, Rgba c) {
        float xa = pf.pos.x + right.x * u0 + n.x * d0, xb = pf.pos.x + right.x * u1 + n.x * d1;
        float za = pf.pos.z + right.z * u0 + n.z * d0, zb = pf.pos.z + right.z * u1 + n.z * d1;
        addSolidBox(pr, std::min(xa, xb), pf.pos.y + y0, std::min(za, zb),
                    std::max(xa, xb), pf.pos.y + y1, std::max(za, zb), c);
    };
    const Rgba plate = { 196, 186, 160, 254 }, body = { 216, 206, 180, 254 }, panel = { 104, 98, 86, 254 },
               key = { 232, 228, 216, 254 }, handset = { 112, 100, 82, 254 };
    box(-0.12f, 0.12f, -0.20f, 0.19f, 0.0f, 0.012f, plate);
    box(-0.10f, 0.10f, -0.17f, 0.16f, 0.012f, 0.070f, body);
    box(0.0f, 0.085f, -0.12f, 0.02f, 0.070f, 0.078f, panel);
    for (int r = 0; r < 4; r++) for (int c = 0; c < 3; c++) {
        float u = 0.0145f + c * 0.028f, y = -0.103f + r * 0.032f;
        box(u - 0.009f, u + 0.009f, y - 0.009f, y + 0.009f, 0.078f, 0.086f, key);
    }
    box(0.005f, 0.08f, 0.05f, 0.11f, 0.070f, 0.078f, panel);         // the number card
    box(-0.085f, -0.045f, -0.13f, 0.12f, 0.070f, 0.100f, handset);
    box(-0.097f, -0.033f, 0.08f, 0.155f, 0.100f, 0.125f, handset);   // earpiece
    box(-0.097f, -0.033f, -0.165f, -0.09f, 0.100f, 0.125f, handset); // mouthpiece
    // The coiled cord hangs in a loop from the mouthpiece to the body's foot.
    const int LINKS = 28;
    for (int link = 0; link < LINKS; link++) {
        float t = (link + 0.5f) / LINKS;
        float u = -0.065f + 0.115f * t + 0.03f * sinf(t * 3.14159f);
        float y = -0.17f - 0.22f * sinf(t * 3.14159f);
        box(u - 0.009f, u + 0.009f, y - 0.009f, y + 0.009f, 0.035f, 0.055f, handset);
    }
}

// A breaker panel: a grey steel cabinet with a door, the main switch's handle
// on its right side (up, as the power is on when the chunk is baked), a
// yellow warning label, and a conduit from its top to the ceiling. Each part
// stands at least 8 mm off the face behind it (see the vending machine).
static void addBreaker(MB &pr, const Fixture &pf) {
    const Vec3 n = pf.normal, right = { n.z, 0.0f, -n.x };
    auto box = [&](float u0, float u1, float y0, float y1, float d0, float d1, Rgba c) {
        float xa = pf.pos.x + right.x * u0 + n.x * d0, xb = pf.pos.x + right.x * u1 + n.x * d1;
        float za = pf.pos.z + right.z * u0 + n.z * d0, zb = pf.pos.z + right.z * u1 + n.z * d1;
        addSolidBox(pr, std::min(xa, xb), pf.pos.y + y0, std::min(za, zb),
                    std::max(xa, xb), pf.pos.y + y1, std::max(za, zb), c);
    };
    const float W = BREAKER_HALF_W, H = BREAKER_HALF_H;
    const Rgba body = { 132, 136, 132, 254 }, door = { 150, 154, 148, 254 }, dark = { 46, 46, 44, 254 },
               label = { 214, 178, 40, 254 }, ink = { 30, 28, 24, 254 }, handle = { 168, 30, 26, 254 };
    box(-W, W, -H, H, 0.0f, 0.105f, body);                          // the cabinet
    box(-W + 0.02f, W - 0.02f, -H + 0.02f, H - 0.02f, 0.105f, 0.115f, door);
    box(-W + 0.008f, -W + 0.02f, -H + 0.06f, -H + 0.12f, 0.105f, 0.125f, dark);   // hinges
    box(-W + 0.008f, -W + 0.02f, H - 0.12f, H - 0.06f, 0.105f, 0.125f, dark);
    box(W - 0.06f, W - 0.035f, -0.03f, 0.03f, 0.115f, 0.135f, dark);   // the door's latch
    box(-0.09f, 0.07f, 0.10f, 0.19f, 0.115f, 0.123f, label);          // the warning label
    box(-0.075f, 0.055f, 0.155f, 0.172f, 0.123f, 0.131f, ink);        // and its lettering, two bars
    box(-0.075f, 0.02f, 0.12f, 0.134f, 0.123f, 0.131f, ink);
    // The switch handle on the right side: a pivot block and the lever, up.
    box(W, W + 0.035f, -0.05f, 0.03f, 0.03f, 0.08f, dark);
    box(W + 0.035f, W + 0.055f, -0.03f, 0.16f, 0.045f, 0.065f, handle);
    box(W + 0.03f, W + 0.06f, 0.14f, 0.19f, 0.04f, 0.07f, handle);   // its grip
    if (pf.h > 0.02f)   // the feed conduit up the wall
        box(-0.035f, 0.035f, H, H + pf.h, 0.02f, 0.07f, { 120, 122, 118, 254 });
}

// A cash machine set into a wall: a dark blue surround with a lit sign on
// top, a steel fascia, a hood over a lit screen with four buttons either side,
// a keypad, a card slot with a green light, and the cash slot. The screen,
// the sign and the light use vertex alpha 60, the shader's plain emissive
// path, so the machine shows in the dark. Each part stands at least 8 mm off
// the one behind it (see the vending machine).
static void addAtm(MB &pr, const Fixture &pf) {
    const Vec3 n = pf.normal, right = { n.z, 0.0f, -n.x };
    auto box = [&](float u0, float u1, float y0, float y1, float d0, float d1, Rgba c) {
        float xa = pf.pos.x + right.x * u0 + n.x * d0, xb = pf.pos.x + right.x * u1 + n.x * d1;
        float za = pf.pos.z + right.z * u0 + n.z * d0, zb = pf.pos.z + right.z * u1 + n.z * d1;
        addSolidBox(pr, std::min(xa, xb), pf.pos.y + y0, std::min(za, zb),
                    std::max(xa, xb), pf.pos.y + y1, std::max(za, zb), c);
    };
    const float W = ATM_HALF_W, H = ATM_HALF_H;
    const Rgba surround = { 34, 48, 86, 254 }, steel = { 158, 162, 166, 254 }, dark = { 30, 32, 36, 254 },
               key = { 196, 198, 200, 254 }, screen = { 96, 196, 214, 60 }, sign = { 236, 196, 70, 60 },
               green = { 80, 240, 110, 60 }, red = { 176, 40, 36, 254 };
    box(-W, W, -H, H, 0.0f, 0.03f, surround);                          // the surround on the wall
    box(-W + 0.03f, W - 0.03f, H - 0.15f, H - 0.03f, 0.03f, 0.04f, sign);   // the lit sign across its top
    {   // "ATM" on it in block letters 0.08 m tall, 8 mm proud of the sign
        const float y0 = H - 0.13f, y1 = H - 0.05f, t = 0.016f, d0 = 0.04f, d1 = 0.048f;
        auto bar = [&](float u0, float u1, float ya, float yb) { box(u0, u1, ya, yb, d0, d1, surround); };
        bar(-0.16f, -0.16f + t, y0, y1); bar(-0.10f - t, -0.10f, y0, y1);   // A
        bar(-0.16f, -0.10f, y1 - t, y1); bar(-0.16f, -0.10f, y0 + 0.032f, y0 + 0.032f + t);
        bar(-0.07f, 0.0f, y1 - t, y1); bar(-0.035f - t / 2, -0.035f + t / 2, y0, y1 - t);   // T
        bar(0.03f, 0.03f + t, y0, y1); bar(0.11f - t, 0.11f, y0, y1);    // M
        bar(0.03f + t, 0.11f - t, y1 - t, y1); bar(0.07f - t / 2, 0.07f + t / 2, y0 + 0.03f, y1 - t);
    }
    box(-W + 0.04f, W - 0.04f, -H + 0.04f, H - 0.19f, 0.03f, 0.11f, steel);   // the fascia
    box(-W + 0.05f, W - 0.05f, 0.30f, 0.34f, 0.11f, 0.22f, surround);        // the hood over the screen
    box(-0.17f, 0.17f, 0.06f, 0.28f, 0.11f, 0.12f, dark);                 // the screen's bezel
    box(-0.15f, 0.15f, 0.08f, 0.26f, 0.12f, 0.13f, screen);               // and the screen
    for (int side = 0; side < 2; side++)                                  // four buttons either side
        for (int b = 0; b < 4; b++) {
            const float u = side ? 0.215f : -0.215f, y = 0.10f + b * 0.045f;
            box(u - 0.022f, u + 0.022f, y - 0.012f, y + 0.012f, 0.11f, 0.125f, key);
        }
    box(-0.15f, 0.03f, -0.24f, -0.03f, 0.11f, 0.12f, dark);               // the keypad
    for (int r = 0; r < 4; r++) for (int c = 0; c < 3; c++) {
        const float u = -0.12f + c * 0.05f, y = -0.205f + r * 0.05f;
        box(u - 0.017f, u + 0.017f, y - 0.015f, y + 0.015f, 0.12f, 0.13f, key);
    }
    box(0.07f, 0.13f, -0.205f, -0.175f, 0.12f, 0.13f, red);               // the cancel key
    box(0.07f, 0.23f, -0.08f, -0.03f, 0.11f, 0.135f, dark);               // the card slot
    box(0.12f, 0.18f, -0.02f, -0.008f, 0.11f, 0.12f, green);              // and its light
    box(-0.18f, 0.18f, -0.40f, -0.33f, 0.11f, 0.14f, dark);               // the cash slot
}

// A duct grille at the foot of a wall: a black plate for the duct behind it,
// a frame 25 mm deep, seven horizontal louvres and four screws. Painted
// off-white on Level 0, galvanised grey on Level 1 (tone). The plate, the
// louvres, the frame and the screws stand 6, 8-22, 25 and 33 mm off the
// face, so no two faces share a plane (see the vending machine).
static void addVent(MB &pr, const Fixture &pf) {
    const Vec3 n = pf.normal, right = { n.z, 0.0f, -n.x };
    auto box = [&](float u0, float u1, float y0, float y1, float d0, float d1, Rgba c) {
        float xa = pf.pos.x + right.x * u0 + n.x * d0, xb = pf.pos.x + right.x * u1 + n.x * d1;
        float za = pf.pos.z + right.z * u0 + n.z * d0, zb = pf.pos.z + right.z * u1 + n.z * d1;
        addSolidBox(pr, std::min(xa, xb), pf.pos.y + y0, std::min(za, zb),
                    std::max(xa, xb), pf.pos.y + y1, std::max(za, zb), c);
    };
    const float W = VENT_HALF_W, H = VENT_HALF_H, F = 0.03f;   // F: the frame's width
    const Rgba metal = pf.tone ? Rgba{ 150, 154, 156, 254 } : Rgba{ 204, 198, 176, 254 };
    const Rgba slat = pf.tone ? Rgba{ 128, 132, 134, 254 } : Rgba{ 184, 178, 156, 254 };
    const Rgba duct = { 12, 12, 12, 254 }, screw = { 92, 92, 88, 254 };
    box(-W + F, W - F, -H + F, H - F, 0.0f, 0.006f, duct);    // the duct behind the louvres
    box(-W, W, H - F, H, 0.0f, 0.025f, metal);                 // the frame: top, bottom, sides
    box(-W, W, -H, -H + F, 0.0f, 0.025f, metal);
    box(-W, -W + F, -H + F, H - F, 0.0f, 0.025f, metal);
    box(W - F, W, -H + F, H - F, 0.0f, 0.025f, metal);
    const int SLATS = 7;
    const float span = 2.0f * (H - F);
    for (int s = 0; s < SLATS; s++) {   // each louvre's top edge stands further out than its foot
        const float y = -H + F + span * (s + 0.5f) / SLATS;
        box(-W + F + 0.002f, W - F - 0.002f, y - 0.006f, y + 0.002f, 0.008f, 0.016f, slat);
        box(-W + F + 0.002f, W - F - 0.002f, y + 0.002f, y + 0.009f, 0.012f, 0.022f, slat);
    }
    for (int c = 0; c < 4; c++) {   // a screw in each corner of the frame
        const float u = (c & 1) ? W - F * 0.5f : -W + F * 0.5f, y = (c & 2) ? H - F * 0.5f : -H + F * 0.5f;
        box(u - 0.006f, u + 0.006f, y - 0.006f, y + 0.006f, 0.025f, 0.033f, screw);
    }
}

struct FixtureMeshes { MB &pr, &fx, &scr, &ao; };

// Build one fixture. bakeChunk calls this at the point in its cell walk where
// the fixture used to be decided, so each builder's output order is unchanged.
static void addFixture(const FixtureMeshes &m, const Fixture &f) {
    switch (f.kind) {
    case FixtureKind::Outlet: case FixtureKind::BrokenOutlet: case FixtureKind::Switch:
    case FixtureKind::Grille: case FixtureKind::ExitSign:
        addWallFitting(m.fx, f); break;
    case FixtureKind::Diffuser: case FixtureKind::Sprinkler:
        addCeilingFitting(m.fx, f); break;
    case FixtureKind::Conduit:     addConduit(m.fx, f); break;
    case FixtureKind::Scrawl:      addScrawl(m.scr, f); break;
    case FixtureKind::LiftDoor:    addLiftDoor(m.pr, f); break;
    case FixtureKind::Spall:
    case FixtureKind::PillarSpall: addSpall(m.fx, m.pr, f); break;
    case FixtureKind::Pipe:        addPipe(m.pr, f); break;
    case FixtureKind::Streamer:    addStreamer(m.pr, f); break;
    case FixtureKind::ManilaRoom:  addManilaRoom(m.pr, m.fx, m.ao, f.pos.x, f.pos.z, f.pos.y, f.seed); break;
    case FixtureKind::Auditorium:  addAuditorium(m.pr, m.fx, f); break;
    case FixtureKind::Poster:      addPoster(m.pr, f); break;
    case FixtureKind::House:       break;   // bakeChunkGeometry builds it with the layout's openings
    case FixtureKind::Phone:       addPhone(m.pr, f); break;
    case FixtureKind::Breaker:     addBreaker(m.pr, f); break;
    case FixtureKind::Atm:         addAtm(m.pr, f); break;
    case FixtureKind::Vent:        addVent(m.pr, f); break;
    }
}

// Where in bakeChunk's cell walk each kind is built: with the walls, on the
// pillar, or in the service pass after the flights.
enum class FixtureStage { Walls, Pillar, Service };
static FixtureStage stageOf(FixtureKind k) {
    if (k == FixtureKind::PillarSpall) return FixtureStage::Pillar;
    if (k == FixtureKind::Pipe) return FixtureStage::Service;
    return FixtureStage::Walls;
}

// A window in an x-running (north) wall: sill, head and piers round a glass
// pane. The Poolrooms have none: their glowing panes read as white squares.
static void addWindowN(WallBuilder &wa, MB &gl, const Opening &op, float gx, float gz, float nb, float nt) {
    const float a0 = op.a0, a1 = op.a1, sill = op.sillY, head = op.headY;
    addBoxSides(wa, gx - WT, nb, gz - WT, gx + CELL + WT, sill, gz + WT);
    addBoxSides(wa, gx - WT, head, gz - WT, gx + CELL + WT, nt, gz + WT, true);
    addBoxSides(wa, gx - WT, sill, gz - WT, a0, head, gz + WT);
    addBoxSides(wa, a1, sill, gz - WT, gx + CELL + WT, head, gz + WT);
    wa.quad({gx-WT,sill,gz-WT},{gx+CELL+WT,sill,gz-WT},{gx+CELL+WT,sill,gz+WT},{gx-WT,sill,gz+WT},
            {0,1,0},{0,0},{1,0},{1,0.1f},{0,0.1f}, RGBA_WHITE);   // sill top
    // a translucent pane (alpha 100, the shader's glass path)
    Rgba glass = { 20, 26, 32, 100 };
    gl.quad({a0,sill,gz},{a1,sill,gz},{a1,head,gz},{a0,head,gz},
            {0,0,-1},{0,1},{1,1},{1,0},{0,0}, glass);
}

// The same in a z-running (west) wall.
static void addWindowW(WallBuilder &wa, MB &gl, const Opening &op, float gx, float gz, float wb, float wt2) {
    const float a0 = op.a0, a1 = op.a1, sill = op.sillY, head = op.headY;
    addBoxSides(wa, gx - WT, wb, gz - WT, gx + WT, sill, gz + CELL + WT);
    addBoxSides(wa, gx - WT, head, gz - WT, gx + WT, wt2, gz + CELL + WT, true);
    addBoxSides(wa, gx - WT, sill, gz - WT, gx + WT, head, a0);
    addBoxSides(wa, gx - WT, sill, a1, gx + WT, head, gz + CELL + WT);
    wa.quad({gx-WT,sill,gz-WT},{gx+WT,sill,gz-WT},{gx+WT,sill,gz+CELL+WT},{gx-WT,sill,gz+CELL+WT},
            {0,1,0},{0,0},{1,0},{1,0.1f},{0,0.1f}, RGBA_WHITE);   // sill top
    Rgba glass = { 20, 26, 32, 100 };
    gl.quad({gx,sill,a0},{gx,sill,a1},{gx,head,a1},{gx,head,a0},
            {1,0,0},{0,1},{1,1},{1,0},{0,0}, glass);
}

// A light fitting: Level 0's flush troffer, Level 1's batten, or a tray round a
// recessed diffuser. Emissive parts are alpha 0.
static void addFitting(MB &pr, MB &ce, const LightFitting &lf, int level) {
    const Rgba panel = {255,255,255,0};
    // A fitting a wall switch has turned off: the luminous faces become a plain
    // opal diffuser (vertex alpha 254, lit by the room) in the props slot, so
    // the shader's panel path does not light them.
    const bool off = lf.gap == FittingGap::SwitchedOff;
    // A fitting the player has shot out (World::lightsBroken) keeps its frame
    // and loses its lens: the luminous faces are not drawn, a dark face stands
    // for the empty tray, and a few jagged pieces of lens are left in the frame.
    const bool broken = lf.gap == FittingGap::Broken;
    Rng shards(hash64(((uint64_t)(uint32_t)lf.gx << 32) ^ (uint32_t)lf.gz ^ 0xB80CE7ULL));
    const Rgba hollow = { 30, 29, 27, 254 }, remnant = { 214, 214, 206, 254 };
    auto lens = [&](Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec3 n) {
        if (broken) return;
        if (off) pr.quad(a, b, c, d, n, PLAIN_UV, PLAIN_UV, PLAIN_UV, PLAIN_UV, Rgba{ 208, 208, 200, 254 });
        else ce.quad(a, b, c, d, n, {0,0},{0,1},{1,1},{1,0}, panel);
    };
    const float lx = lf.pos.x, lz = lf.pos.z, hp = PANEL_HALF;
    // The empty tray of a broken square lens at height y: a dark face `back`
    // metres above the lens plane, and 2-3 pieces of lens 3 mm thick along each
    // side of the frame, 6-30 cm long and 2-9 cm deep, at the lens plane.
    auto brokenTray = [&](float y, float back) {
        pr.quad({lx-hp,y+back,lz-hp},{lx-hp,y+back,lz+hp},{lx+hp,y+back,lz+hp},{lx+hp,y+back,lz-hp},{0,-1,0},
                PLAIN_UV, PLAIN_UV, PLAIN_UV, PLAIN_UV, hollow);
        for (int side = 0; side < 4; side++) {
            const int n = 2 + (int)(shards.f01() * 2.0f);
            for (int p = 0; p < n; p++) {
                const float len = 0.06f + shards.f01() * 0.24f, dep = 0.02f + shards.f01() * 0.07f;
                const float at = -hp + len * 0.5f + shards.f01() * (2.0f * hp - len);
                const float a0 = at - len * 0.5f, a1 = at + len * 0.5f;
                // Each piece a little higher than the last, so overlapping pieces share no plane.
                const float y0 = y + 0.001f * p, y1 = y0 + 0.003f;
                if (side == 0)      addSolidBox(pr, lx + a0, y0, lz - hp, lx + a1, y1, lz - hp + dep, remnant);
                else if (side == 1) addSolidBox(pr, lx + a0, y0, lz + hp - dep, lx + a1, y1, lz + hp, remnant);
                else if (side == 2) addSolidBox(pr, lx - hp, y0, lz + a0, lx - hp + dep, y1, lz + a1, remnant);
                else                addSolidBox(pr, lx + hp - dep, y0, lz + a0, lx + hp, y1, lz + a1, remnant);
            }
        }
    };
    // The fitting hangs in the ceiling of the cell it is centred in. The 1.38 m
    // tray can overhang a neighbour at another height; that neighbour's soffit is
    // what it meets.
    const float wallTop = lf.ceilingY, yq = wallTop - LIGHT_DROP;
    // A recessed diffuser in a metal tray; the luminous plane is on uLY.
    Rgba rim = level == 2 ? Rgba{230,232,223,254} : Rgba{156,153,140,254};
    const float outer = 0.69f, lip = 0.035f;
    if (level == 1) {
        // Level 1: battens, two bare tubes under a steel reflector on two rods, with
        // the tubes on the light plane (uLY). The layout turns alternate fittings.
        const bool alongX = lf.turned;
        auto box = [&](float a0, float y0, float b0, float a1, float y1, float b1, Rgba c) {
            if (alongX) addSolidBox(pr, lx + a0, y0, lz + b0, lx + a1, y1, lz + b1, c);
            else        addSolidBox(pr, lx + b0, y0, lz + a0, lx + b1, y1, lz + a1, c);
        };
        Rgba steel = { 132, 134, 128, 254 }, rod = { 70, 70, 68, 254 };
        float yt = yq;                                   // the tubes' underside
        box(-0.82f, yt + 0.035f, -0.16f, 0.82f, yt + 0.075f, 0.16f, steel);   // reflector
        box(-0.82f, yt - 0.005f, -0.165f, 0.82f, yt + 0.075f, -0.145f, steel); // its lips
        box(-0.82f, yt - 0.005f, 0.145f, 0.82f, yt + 0.075f, 0.165f, steel);
        box(-0.84f, yt - 0.01f, -0.16f, -0.78f, yt + 0.075f, 0.16f, rod);      // end caps
        box(0.78f, yt - 0.01f, -0.16f, 0.84f, yt + 0.075f, 0.16f, rod);
        box(-0.55f, yt + 0.075f, -0.008f, -0.534f, wallTop, 0.008f, rod);     // hanger rods
        box(0.534f, yt + 0.075f, -0.008f, 0.55f, wallTop, 0.008f, rod);
        if (broken) {   // two stubs of tube left in the end caps, 4-12 cm long
            for (int t = -1; t <= 1; t += 2)
                for (int e = -1; e <= 1; e += 2) {
                    const float len = 0.04f + shards.f01() * 0.08f, c = t * 0.07f;
                    const float a0 = e < 0 ? -0.78f : 0.78f - len, a1 = e < 0 ? -0.78f + len : 0.78f;
                    box(a0, yt, c - 0.014f, a1, yt + 0.028f, c + 0.014f, remnant);
                }
            return;
        }
        for (int t = -1; t <= 1; t += 2) {                                     // the two tubes
            float c0 = t * 0.07f - 0.028f, c1 = t * 0.07f + 0.028f;
            Vec3 a, b, c, d2;
            if (alongX) { a = {lx-0.78f,yt,lz+c0}; b = {lx-0.78f,yt,lz+c1}; c = {lx+0.78f,yt,lz+c1}; d2 = {lx+0.78f,yt,lz+c0}; }
            else        { a = {lx+c0,yt,lz-0.78f}; b = {lx+c0,yt,lz+0.78f}; c = {lx+c1,yt,lz+0.78f}; d2 = {lx+c1,yt,lz-0.78f}; }
            lens(a, b, c, d2, {0,-1,0});
            // and the tubes' sides, so one seen edge-on is still a line of light
            if (alongX) lens({lx-0.78f,yt,lz+c0},{lx+0.78f,yt,lz+c0},{lx+0.78f,yt+0.03f,lz+c0},{lx-0.78f,yt+0.03f,lz+c0},
                             {0,0,-1});
            else        lens({lx+c0,yt,lz+0.78f},{lx+c0,yt,lz-0.78f},{lx+c0,yt+0.03f,lz-0.78f},{lx+c0,yt+0.03f,lz+0.78f},
                             {-1,0,0});
        }
        return;
    }
    if (level == 0) {
        // Level 0: lay-in troffers in the grid. The lens sits TROFFER_SET up inside
        // a frame TROFFER_FRAME deep, so from the side a troffer has depth: a
        // flange round it and inner faces lit by its own tubes (vertex alpha
        // 240, the backlit print), which a lens flush with a hairline frame
        // never had. The light plane (uLY) stays 12 cm down; the shader and the
        // CPU mirror use it.
        const float TROFFER_FRAME = 0.034f, TROFFER_SET = 0.016f;
        float yf = wallTop - TROFFER_FRAME + TROFFER_SET;
        const float yb = wallTop - TROFFER_FRAME;
        Rgba frame = { 186, 182, 166, 254 };
        addSolidBox(pr, lx-outer, yb, lz-outer, lx-hp, wallTop, lz+outer, frame);
        addSolidBox(pr, lx+hp, yb, lz-outer, lx+outer, wallTop, lz+outer, frame);
        addSolidBox(pr, lx-hp, yb, lz-outer, lx+hp, wallTop, lz-hp, frame);
        addSolidBox(pr, lx-hp, yb, lz+hp, lx+hp, wallTop, lz+outer, frame);
        if (!broken && !off) {   // the inner faces, between the flange and the lens, in the tubes' light
            const Rgba inner = { 236, 234, 226, 240 };
            const float e = hp - 0.003f;   // 3 mm in front of the frame boxes' own inner faces
            pr.quad({lx-e,yb,lz-e},{lx+e,yb,lz-e},{lx+e,yf,lz-e},{lx-e,yf,lz-e},{0,0,1}, PLAIN_UV,PLAIN_UV,PLAIN_UV,PLAIN_UV, inner);
            pr.quad({lx+e,yb,lz+e},{lx-e,yb,lz+e},{lx-e,yf,lz+e},{lx+e,yf,lz+e},{0,0,-1}, PLAIN_UV,PLAIN_UV,PLAIN_UV,PLAIN_UV, inner);
            pr.quad({lx-e,yb,lz+e},{lx-e,yb,lz-e},{lx-e,yf,lz-e},{lx-e,yf,lz+e},{1,0,0}, PLAIN_UV,PLAIN_UV,PLAIN_UV,PLAIN_UV, inner);
            pr.quad({lx+e,yb,lz-e},{lx+e,yb,lz+e},{lx+e,yf,lz+e},{lx+e,yf,lz-e},{-1,0,0}, PLAIN_UV,PLAIN_UV,PLAIN_UV,PLAIN_UV, inner);
        }
        lens({lx-hp,yf,lz-hp},{lx-hp,yf,lz+hp},{lx+hp,yf,lz+hp},{lx+hp,yf,lz-hp},{0,-1,0});
        if (broken) brokenTray(yf, 0.006f);   // inside the frame, under the ceiling at yf + 0.018
        return;
    }
    addSolidBox(pr, lx-outer, yq-lip, lz-outer, lx-hp, wallTop, lz+outer, rim);
    addSolidBox(pr, lx+hp, yq-lip, lz-outer, lx+outer, wallTop, lz+outer, rim);
    addSolidBox(pr, lx-hp, yq-lip, lz-outer, lx+hp, wallTop, lz-hp, rim);
    addSolidBox(pr, lx-hp, yq-lip, lz+hp, lx+hp, wallTop, lz+outer, rim);
    lens({lx-hp,yq,lz-hp},{lx-hp,yq,lz+hp},{lx+hp,yq,lz+hp},{lx+hp,yq,lz-hp},{0,-1,0});
    if (broken) brokenTray(yq, 0.06f);
}

// A fallen tube's glass on the floor (floorGlass): 22 flat shards 2-7 cm
// across and 2.5-11 mm thick, scattered over the middle 1.4 m of the cell, two
// lengths of the tube (2.6 cm square, 0.2-0.45 m) and one end cap with its
// pins. Each piece lies on the floor, not on another, so no two faces share
// a plane. The shards and tube use vertex alpha 240 (backlit print). The shapes come from a hash of the cell's position; where the
// glass is was decided in core.
static void addFloorGlass(MB &pr, float gx, float fy, float gz) {
    Rng r(hash64(((uint64_t)(uint32_t)(int)floorf(gx) << 32) ^ (uint32_t)(int)floorf(gz) ^ 0x61A55ULL));
    // The shards use vertex alpha 240, the shader's backlit print: lit by the
    // room plus part of their own texel. A dead fitting leaves its cell dark,
    // and plainly lit (254) the shards were dark grey specks under it.
    const Rgba glass = { 214, 230, 236, 240 }, tube = { 236, 236, 230, 240 }, cap = { 150, 152, 150, 254 },
               pin = { 196, 170, 90, 254 };
    const float cx = gx + CELL * 0.5f + (r.f01() - 0.5f) * 0.4f, cz = gz + CELL * 0.5f + (r.f01() - 0.5f) * 0.4f;
    for (int s = 0; s < 22; s++) {
        const float a = r.f01() * TAU, d = 0.7f * sqrtf(r.f01()), size = 0.01f + r.f01() * 0.025f;
        const float x = cx + cosf(a) * d, z = cz + sinf(a) * d;
        const float sx = size * (0.6f + r.f01() * 0.8f), sz = size * (0.6f + r.f01() * 0.8f);
        // Each shard's top 0.4 mm above the last, so overlapping shards never share a plane.
        addSolidBox(pr, x - sx, fy + 0.0015f, z - sz, x + sx, fy + 0.004f + s * 0.0004f, z + sz, glass);
    }
    for (int piece = 0; piece < 2; piece++) {   // two lengths of the tube, along x or z
        const float len = 0.2f + r.f01() * 0.25f, ox = (r.f01() - 0.5f) * 0.9f, oz = (r.f01() - 0.5f) * 0.9f;
        const bool alongX = r.f01() < 0.5f;
        const float x0 = cx + ox, z0 = cz + oz, hx = alongX ? len * 0.5f : 0.013f, hz = alongX ? 0.013f : len * 0.5f;
        addSolidBox(pr, x0 - hx, fy + 0.008f, z0 - hz, x0 + hx, fy + 0.034f, z0 + hz, tube);
    }
    const float ex = cx + (r.f01() - 0.5f) * 0.8f, ez = cz + (r.f01() - 0.5f) * 0.8f;   // an end cap and its pins
    addSolidBox(pr, ex - 0.015f, fy + 0.008f, ez - 0.015f, ex + 0.015f, fy + 0.038f, ez + 0.015f, cap);
    addSolidBox(pr, ex + 0.015f, fy + 0.016f, ez - 0.008f, ex + 0.027f, fy + 0.020f, ez - 0.004f, pin);
    addSolidBox(pr, ex + 0.015f, fy + 0.026f, ez + 0.004f, ex + 0.027f, fy + 0.030f, ez + 0.008f, pin);
}

// A drain in a pool floor (World::poolDrain): a black sump plate, a steel
// frame round it and seven bars across it, 2 * DRAIN_HALF square. The bars
// stand on the plate and the frame on the tile, so no two faces share a plane.
static void addDrain(MB &pr, float cx, float fy, float cz) {
    const Rgba sump{ 14, 17, 19, 254 }, steel{ 150, 158, 160, 254 };
    const float h = DRAIN_HALF, rim = 0.06f, in = h - rim;
    addSolidBox(pr, cx - in, fy, cz - in, cx + in, fy + 0.006f, cz + in, sump);
    addSolidBox(pr, cx - h, fy, cz - h, cx + h, fy + 0.035f, cz - in, steel);
    addSolidBox(pr, cx - h, fy, cz + in, cx + h, fy + 0.035f, cz + h, steel);
    addSolidBox(pr, cx - h, fy, cz - in, cx - in, fy + 0.035f, cz + in, steel);
    addSolidBox(pr, cx + in, fy, cz - in, cx + h, fy + 0.035f, cz + in, steel);
    for (int n = 0; n < 7; n++) {
        float z = cz - in + (2 * in) * (n + 0.5f) / 7;
        addSolidBox(pr, cx - in, fy + 0.006f, z - 0.015f, cx + in, fy + 0.028f, z + 0.015f, steel);
    }
}

void bakeChunkGeometry(World &w, int cx, int cz, ChunkGeometry &out) {
    const ChunkLayout L = chunkLayout(w, cx, cz);
    const ChunkFloorplan F = chunkFloorplan(w, cx, cz);
    MB fl, ce, pr, wt, scr, gl, ao, fx;
    WallBuilder wa;
    float wx = cx * CHUNK, wz = cz * CHUNK;
    wa.tileV = wallTileV(w.level);
    wa.tallPaper = w.storeyH > 0.0f;
    Rgba wcol = RGBA_WHITE;
    // The ceiling takes relief (alpha 255). It is lit edge-on by every fitting, so
    // any low-frequency lump in a ceiling's authored height field shows as blotches;
    // look there first if they appear.
    Rgba ccol = { 255, 255, 255, 255 };
    // ---- baked ambient occlusion: gradient strips along every crease. The strip
    // texture fades alpha from the crease (v = 0) outward (v = 1).
    auto aoStrip = [&](Vec3 e0, Vec3 e1, Vec3 off, Vec3 nn, float v0) {
        ao.quad(e0, e1, { e1.x + off.x, e1.y + off.y, e1.z + off.z },
                { e0.x + off.x, e0.y + off.y, e0.z + off.z }, nn,
                { 0, v0 }, { 1, v0 }, { 1, 1 }, { 0, 1 }, AO_TINT);
    };
    const float AOW = 0.55f;   // reach across the floor / ceiling
    const float AOH = 0.48f;   // creep up / down the wall face
    const float AOC = 0.30f;   // ceiling creases start partway down the gradient (softer)
    if (w.level == 2) {
        Rgba water = { 72, 172, 162, 128 };
        for (int i = 0; i < CCELLS; i++) for (int kk = 0; kk < CCELLS; kk++) {
            const FloorCell &c = F.cells[i][kk];
            float gx = wx + i*CELL, gz = wz + kk*CELL, fy = c.y;
            fl.quad({gx,fy,gz},{gx+CELL,fy,gz},{gx+CELL,fy,gz+CELL},{gx,fy,gz+CELL},{0,1,0},
                    {gx/2,gz/2},{(gx+CELL)/2,gz/2},{(gx+CELL)/2,(gz+CELL)/2},{gx/2,(gz+CELL)/2},wcol);
            // Tiled risers, the floorplan's: each cell's high side of a step.
            for (const Riser &r : F.risersIn(i, kk))
                fl.quad({r.x0,r.hi,r.z0},{r.x1,r.hi,r.z1},{r.x1,r.lo,r.z1},{r.x0,r.lo,r.z0},{r.nx,0,r.nz},
                        {(r.x0+r.z0)/2,-r.hi/2},{(r.x1+r.z1)/2,-r.hi/2},
                        {(r.x1+r.z1)/2,-r.lo/2},{(r.x0+r.z0)/2,-r.lo/2},wcol);
            if (c.pool)
                wt.quad({gx,WATER_Y,gz},{gx+CELL,WATER_Y,gz},{gx+CELL,WATER_Y,gz+CELL},{gx,WATER_Y,gz+CELL},{0,1,0},
                        {0,0},{1,0},{1,1},{0,1},water);
            if (c.drain) addDrain(pr, gx + CELL * 0.5f, fy, gz + CELL * 0.5f);
        }
        // Elliptical vaults over the openings in the central partitions, lowest point
        // ARCH_SPRING up, where the floorplan has them. Collision is the full-height
        // piers already in the wall grid.
        for (const Arch &arch : F.arches) {
            const int axis = arch.axis, start = arch.start;
            auto pos = [&](float t,float y,float depth) -> Vec3 {
                return axis ? Vec3{wx+16+depth,y,wz+t} : Vec3{wx+t,y,wz+16+depth};
            };
            for (int n=0;n<ARCH_SEGMENTS;++n) {
                float t0=start*CELL+6.0f*n/ARCH_SEGMENTS, t1=start*CELL+6.0f*(n+1)/ARCH_SEGMENTS;
                auto archY = [&](float t) { float u=(t-(start*CELL+3))/3;
                    return ARCH_SPRING+ARCH_RISE*sqrtf(std::max(0.0f,1-u*u)); };
                float y0=archY(t0),y1=archY(t1);
                for (float side : {-WT,WT}) {
                    Vec3 normal=axis ? Vec3{side/WT,0,0}:Vec3{0,0,side/WT};
                    wa.quad(pos(t0,y0,side),pos(t1,y1,side),pos(t1,w.wallH,side),pos(t0,w.wallH,side),normal,
                            {t0/2,-y0/2},{t1/2,-y1/2},{t1/2,-w.wallH/2},{t0/2,-w.wallH/2},wcol);
                }
                Vec3 normal=axis ? Vec3{0,-1,(y1-y0)/(t1-t0)}:Vec3{(y1-y0)/(t1-t0),-1,0};
                wa.quad(pos(t0,y0,-WT),pos(t1,y1,-WT),pos(t1,y1,WT),pos(t0,y0,WT),normal,
                        {t0/2,0},{t1/2,0},{t1/2,WT},{t0/2,WT},wcol);
            }
        }
    } else {
        // per-cell floor: sunken lounges (L0) and loading docks (L1) step, with real risers
        auto stepEdge = [&](float bx0, float bz0, float bx1, float bz1, float hi, float lo, float nx, float nz) {
            fl.quad({bx0,hi,bz0},{bx1,hi,bz1},{bx1,lo,bz1},{bx0,lo,bz0},{nx,0,nz},
                    {(bx0+bz0)/2,0},{(bx1+bz1)/2,0},{(bx1+bz1)/2,(hi-lo)/2},{(bx0+bz0)/2,(hi-lo)/2},wcol);
            float mid = (hi + lo) * 0.5f, ox = nx * 0.35f, oz = nz * 0.35f;
            fl.quad({bx0,mid,bz0},{bx1,mid,bz1},{bx1+ox,mid,bz1+oz},{bx0+ox,mid,bz0+oz},{0,1,0},
                    {0,0},{1,0},{1,0.18f},{0,0.18f},wcol);
            fl.quad({bx0+ox,mid,bz0+oz},{bx1+ox,mid,bz1+oz},{bx1+ox,lo,bz1+oz},{bx0+ox,lo,bz0+oz},{nx,0,nz},
                    {0,0},{1,0},{1,(mid-lo)/2},{0,(mid-lo)/2},wcol);
            fl.quad({bx0,mid,bz0},{bx0+ox,mid,bz0+oz},{bx0+ox,lo,bz0+oz},{bx0,lo,bz0},{bz1-bz0,0,bx0-bx1},
                    {0,0},{0.18f,0},{0.18f,(mid-lo)/2},{0,(mid-lo)/2},wcol);   // end caps
            fl.quad({bx1,mid,bz1},{bx1+ox,mid,bz1+oz},{bx1+ox,lo,bz1+oz},{bx1,lo,bz1},{bz0-bz1,0,bx1-bx0},
                    {0,0},{0.18f,0},{0.18f,(mid-lo)/2},{0,(mid-lo)/2},wcol);
        };
        for (int i = 0; i < CCELLS; i++) for (int kk = 0; kk < CCELLS; kk++) {
            float gx = wx + i * CELL, gz = wz + kk * CELL;
            const FloorCell &c = F.cells[i][kk];
            float fy = c.y;
            // The Manila Room lays its own floorboards (addManilaRoom); a hole has no
            // floor, and a flight builds its own treads (the flights, below).
            if (c.floor == FloorKind::Boards || c.floor == FloorKind::Hole || c.floor == FloorKind::Stair) continue;
            if (c.glass) addFloorGlass(pr, gx, fy, gz);
            if (c.floor == FloorKind::Soft) {
                // A rotten patch: the cell is built as a shallow bowl, darkening toward the
                // middle. SOFT_DEPTH and the falloff are World::softDip, which groundAt also
                // walks, so the dip drawn is the dip stood in.
                const int SOFTSUB = 24;
                auto dipAt = [&](float u, float v) { return w.softDip(gx + u * CELL, gz + v * CELL); };
                for (int a = 0; a < SOFTSUB; a++) for (int b = 0; b < SOFTSUB; b++) {
                    float u0 = a / (float)SOFTSUB, u1 = (a + 1) / (float)SOFTSUB;
                    float v0 = b / (float)SOFTSUB, v1 = (b + 1) / (float)SOFTSUB;
                    float x0 = gx + u0 * CELL, x1 = gx + u1 * CELL;
                    float z0 = gz + v0 * CELL, z1 = gz + v1 * CELL;
                    float y00 = fy - dipAt(u0, v0), y10 = fy - dipAt(u1, v0);
                    float y11 = fy - dipAt(u1, v1), y01 = fy - dipAt(u0, v1);
                    // The normal comes from the height field's slope, so the bowl shades as a bowl.
                    float dydx = ((y10 + y11) - (y00 + y01)) / (2 * (x1 - x0));
                    float dydz = ((y01 + y11) - (y00 + y10)) / (2 * (z1 - z0));
                    float nl = sqrtf(dydx * dydx + 1 + dydz * dydz);
                    Vec3 n = { -dydx / nl, 1 / nl, -dydz / nl };
                    // Darker toward the middle. MB::quad carries one colour and one normal per
                    // quad, so the shading is banded at the subdivision: 8 across showed a
                    // chequerboard and 12 still quilted; 24 puts the step at 8 cm, under the carpet
                    // noise.
                    float md = 1.0f - dipAt((u0 + u1) * 0.5f, (v0 + v1) * 0.5f) / SOFT_DEPTH;
                    float k2 = 0.34f + 0.66f * md * md;
                    Rgba sc = { (unsigned char)(wcol.r * k2), (unsigned char)(wcol.g * k2),
                                 (unsigned char)(wcol.b * k2), wcol.a };
                    fl.quad({x0,y00,z0},{x1,y10,z0},{x1,y11,z1},{x0,y01,z1}, n,
                            {x0/2,z0/2},{x1/2,z0/2},{x1/2,z1/2},{x0/2,z1/2}, sc);
                }
            } else if (c.floor == FloorKind::Hill) {
                // Level 94's slope: HILLSUB x HILLSUB quads on World::motionHeight,
                // each with the normal of its own slope. A hilltop cell is one quad.
                const int HILLSUB = 2;
                auto hAt = [&](float x, float z) { return w.motionHeight(x / CELL, z / CELL); };
                const bool flat = hAt(gx, gz) == 0 && hAt(gx + CELL, gz) == 0 && hAt(gx, gz + CELL) == 0 && hAt(gx + CELL, gz + CELL) == 0;
                const int sub = flat ? 1 : HILLSUB;
                for (int a = 0; a < sub; a++) for (int b = 0; b < sub; b++) {
                    const float x0 = gx + a * CELL / sub, x1 = gx + (a + 1) * CELL / sub;
                    const float z0 = gz + b * CELL / sub, z1 = gz + (b + 1) * CELL / sub;
                    const float y00 = hAt(x0, z0), y10 = hAt(x1, z0), y11 = hAt(x1, z1), y01 = hAt(x0, z1);
                    const float dydx = ((y10 + y11) - (y00 + y01)) / (2 * (x1 - x0));
                    const float dydz = ((y01 + y11) - (y00 + y10)) / (2 * (z1 - z0));
                    const float nl = sqrtf(dydx * dydx + 1 + dydz * dydz);
                    fl.quad({x0,y00,z0},{x1,y10,z0},{x1,y11,z1},{x0,y01,z1}, { -dydx / nl, 1 / nl, -dydz / nl },
                            {x0/2,z0/2},{x1/2,z0/2},{x1/2,z1/2},{x0/2,z1/2}, wcol);
                }
            } else
            fl.quad({gx,fy,gz},{gx+CELL,fy,gz},{gx+CELL,fy,gz+CELL},{gx,fy,gz+CELL},{0,1,0},
                    {gx/2,gz/2},{(gx+CELL)/2,gz/2},{(gx+CELL)/2,(gz+CELL)/2},{gx/2,(gz+CELL)/2},wcol);
            // The floorplan's risers, each once (by this cell when the neighbour is flat,
            // otherwise by the lower cell of the pair), across chunk seams too.
            for (const Riser &r : F.risersIn(i, kk)) stepEdge(r.x0, r.z0, r.x1, r.z1, r.hi, r.lo, r.nx, r.nz);
            {
                // Safety edging along every drop off a loading dock: yellow and black, 100 mm
                // wide, 250 mm stripes, just in from the lip.
                auto edging = [&](float ex0, float ez0, float ex1, float ez1, float inx, float inz) {
                    const Vec2 uv = PLAIN_UV;
                    float len = sqrtf((ex1 - ex0) * (ex1 - ex0) + (ez1 - ez0) * (ez1 - ez0));
                    int n = (int)(len / 0.25f);
                    for (int q = 0; q < n; q++) {
                        float t0 = q / (float)n, t1 = (q + 1) / (float)n;
                        Vec3 a = { ex0 + (ex1 - ex0) * t0, fy + 0.004f, ez0 + (ez1 - ez0) * t0 };
                        Vec3 b = { ex0 + (ex1 - ex0) * t1, fy + 0.004f, ez0 + (ez1 - ez0) * t1 };
                        Vec3 c = { b.x + inx * 0.10f, b.y, b.z + inz * 0.10f }, dd2 = { a.x + inx * 0.10f, a.y, a.z + inz * 0.10f };
                        Rgba col = (q & 1) ? Rgba{ 34, 32, 28, 254 } : Rgba{ 196, 160, 40, 254 };
                        // wound up whichever way round the edge runs
                        if ((ex1 - ex0) * inz - (ez1 - ez0) * inx < 0) fx.quad(a, b, c, dd2, {0,1,0}, uv, uv, uv, uv, col);
                        else                                           fx.quad(dd2, c, b, a, {0,1,0}, uv, uv, uv, uv, col);
                    }
                };
                for (const Lip &l : F.lipsIn(i, kk)) edging(l.x0, l.z0, l.x1, l.z1, l.inx, l.inz);
            }
        }
    }
    // The ceiling as the floorplan's merged rectangles: a flat chunk is one quad. A
    // quad per cell cost 4% of the frame on the software rasteriser for 5% of cells
    // that step. UVs are world-space, so the tile grid runs across merged quads.
    {
        // A cell open to the storey above has no ceiling here; the storey above's
        // chunk draws what you see.
        for (const CeilingRect &r : F.ceiling) {
            const float x0 = r.x0, x1 = r.x1, z0 = r.z0, z1 = r.z1, cy = r.y;
            ce.quad({x0,cy,z0},{x0,cy,z1},{x1,cy,z1},{x1,cy,z0},{0,-1,0},
                    {x0/2,z0/2},{x0/2,z1/2},{x1/2,z1/2},{x1/2,z0/2},ccol);
        }
        // A suspended ceiling's grid as metal, not paint: a T-bar 24 mm wide and
        // TBAR_DROP under the boards on every board line, cut round the light
        // fittings, whose frames meet it. Painted on alone, the grid was flat
        // and lit as the boards; standing proud, each bar catches the light on
        // its sides and shadows the board beside it. Lines on a rectangle's
        // far edge belong to the next one (or the next chunk), so none is
        // drawn twice. UVs sample the texture's own T-bar line (u = 0).
        const float board = CEIL_BOARD[w.level];
        if (board > 0.0f) {
            const float TBAR_HALF = 0.012f, TBAR_DROP = 0.006f;
            auto bar = [&](bool alongZ, float at, float a0, float a1, float cy) {
                if (a1 - a0 < 0.02f) return;
                const float y0 = cy - TBAR_DROP;
                const Vec2 t = { 0.0005f, 0.25f };
                if (alongZ) {
                    const float x0 = at - TBAR_HALF, x1 = at + TBAR_HALF;
                    ce.quad({x0,y0,a0},{x0,y0,a1},{x1,y0,a1},{x1,y0,a0},{0,-1,0}, t, t, t, t, ccol);
                    ce.quad({x0,cy,a0},{x0,cy,a1},{x0,y0,a1},{x0,y0,a0},{-1,0,0}, t, t, t, t, ccol);
                    ce.quad({x1,y0,a0},{x1,y0,a1},{x1,cy,a1},{x1,cy,a0},{1,0,0}, t, t, t, t, ccol);
                } else {
                    const float z0 = at - TBAR_HALF, z1 = at + TBAR_HALF;
                    ce.quad({a0,y0,z0},{a0,y0,z1},{a1,y0,z1},{a1,y0,z0},{0,-1,0}, t, t, t, t, ccol);
                    ce.quad({a0,y0,z0},{a1,y0,z0},{a1,cy,z0},{a0,cy,z0},{0,0,-1}, t, t, t, t, ccol);
                    ce.quad({a1,y0,z1},{a0,y0,z1},{a0,cy,z1},{a1,cy,z1},{0,0,1}, t, t, t, t, ccol);
                }
            };
            // The run from a0 to a1 along a line at `at`, less every fitting frame
            // it would cross (frames are 0.69 m from the centre).
            auto run = [&](bool alongZ, float at, float a0, float a1, float cy) {
                struct Cut { float a, b; } cuts[16]; int nc = 0;
                for (const LightFitting &lf : L.fittings) {
                    if (!(lf.gap == FittingGap::None || lf.gap == FittingGap::SwitchedOff || lf.gap == FittingGap::Broken)) continue;
                    const float across = alongZ ? lf.pos.x : lf.pos.z, along = alongZ ? lf.pos.z : lf.pos.x;
                    if (fabsf(at - across) > 0.69f + TBAR_HALF || nc == 16) continue;
                    cuts[nc++] = { along - 0.69f, along + 0.69f };
                }
                std::sort(cuts, cuts + nc, [](const Cut &x, const Cut &y) { return x.a < y.a; });
                float from = a0;
                for (int c = 0; c < nc; c++) {
                    if (cuts[c].b <= from || cuts[c].a >= a1) continue;
                    bar(alongZ, at, from, std::min(cuts[c].a, a1), cy);
                    from = std::max(from, cuts[c].b);
                }
                if (from < a1) bar(alongZ, at, from, a1, cy);
            };
            for (const CeilingRect &r : F.ceiling) {
                for (int j = (int)ceilf(r.x0 / board - 1e-3f); j * board < r.x1 - 1e-3f; j++)
                    run(true, j * board, r.z0, r.z1, r.y);
                for (int j = (int)ceilf(r.z0 / board - 1e-3f); j * board < r.z1 - 1e-3f; j++)
                    run(false, j * board, r.x0, r.x1, r.y);
            }
        }
        // Where the neighbour's ceiling is higher, the floorplan's soffit closes the
        // slot, or you see out of the building.
        for (const Soffit &so : F.soffits) {
            const float ax = so.ax, az = so.az, bx2 = so.bx, bz2 = so.bz, cy = so.lo, hi = so.hi;
            if (so.bulkhead) {
                // The edge of an opening into the storey above: a papered bulkhead up past
                // the void over the tiles to the floor above.
                float along0 = (ax == bx2) ? az : ax, along1 = (ax == bx2) ? bz2 : bx2;
                // From the tile's middle, so no baseboard runs under the floor above.
                auto fv = [&](float y) { return 1 - (y - 2.25f) / wa.tileV; };
                wa.quad({ax,cy,az},{bx2,cy,bz2},{bx2,hi,bz2},{ax,hi,az},
                        {(bz2-az)/CELL,0,(ax-bx2)/CELL},
                        {along0/3,fv(cy)},{along1/3,fv(cy)},{along1/3,fv(hi)},{along0/3,fv(hi)},wcol);
                continue;
            }
            ce.quad({ax,cy,az},{bx2,cy,bz2},{bx2,hi,bz2},{ax,hi,az},
                    {(bz2-az)/CELL,0,(ax-bx2)/CELL},
                    {(ax+az)/2,0},{(bx2+bz2)/2,0},{(bx2+bz2)/2,(hi-cy)/2},{(ax+az)/2,(hi-cy)/2},ccol);
        }
    }
    // Light fittings. The layout leaves out the Manila Room's (the shader masks the
    // same panels, uRoomMask) and any whose tray would overhang an opening into the
    // storey above (occupancy bit 3).
    for (const LightFitting &lf : L.fittings)
        if (lf.gap == FittingGap::None || lf.gap == FittingGap::SwitchedOff || lf.gap == FittingGap::Broken)
            addFitting(pr, ce, lf, w.level);
    // A rail on one cell edge, as the layout shapes it. Between two holes nothing
    // is drawn (the storey below draws that flight's balustrade); the edge is
    // collision only.
    auto railEdge = [&](const Opening &op) {
        if (op.overVoid) return;
        float ex0 = op.west ? op.line : op.e0, ez0 = op.west ? op.e0 : op.line;
        float ex1 = op.west ? ex0 : ex0 + CELL, ez1 = op.west ? ez0 + CELL : ez0;
        addRailRun(wa, pr, ex0, ez0, ex1, ez1, op.base, op.railTop0, op.railTop1, op.underside, op.voidSide);
    };
    const FixtureMeshes fm = { pr, fx, scr, ao };
    auto addCellFixtures = [&](int i, int kk, FixtureStage stage) {
        for (const Fixture &f : L.fixturesIn(i, kk))
            if (stageOf(f.kind) == stage) addFixture(fm, f);
    };
    for (int i = 0; i < CCELLS; i++) for (int kk = 0; kk < CCELLS; kk++) {
        float gx = wx + i * CELL, gz = wz + kk * CELL;
        const FloorCell &cell = F.cells[i][kk];
        const FloorEdge &en = cell.north, &ew = cell.west;
        // A wall between two cells of different heights runs from the lower floor to
        // the higher ceiling, or a step leaves a gap under it on one side and a slot over
        // it on the other. Everything fixed to it (sill, door head, architrave) is
        // measured off that base.
        float fyc = cell.y, cyc = cell.ceilY;
        float nb = en.base, nt = en.top, wb = ew.base, wt2 = ew.top;
        // The floorplan reads walls through the accessors, never the raw arrays: the
        // overlays (shifted walls, unlocked doors) land there, and collision reads them
        // too. Read raw, an unlocked door keeps its leaf and a shifted doorway stays
        // open on screen.
        uint8_t nv = en.wall;
        // Which sides of this cell's edges have a floor (for skirting and creases) and
        // a ceiling (for creases); trim drawn where there is none hangs in air.
        const bool flN = en.hasFloorHi, flS = en.hasFloorLo, flW = ew.hasFloorLo;
        const bool clN = en.hasCeilHi, clS = en.hasCeilLo, clW = ew.hasCeilLo;
        // The openings in this cell's north and west edges, as the layout has them.
        const Opening *on = L.opening(i, kk, false), *ow = L.opening(i, kk, true);
        auto is = [](const Opening *op, OpeningKind k) { return op && op->kind == k; };
        const Rgba exitGlow = { 255, 248, 225, 70 };
        if (is(on, OpeningKind::Rail)) railEdge(*on);
        // addBoxSides' masks: buried end caps (bits 2-3 on an x-running wall, 0-1 on a
        // z-running one) and faces that look into a hole (bits 0-1, 2-3).
        if (nv == WALL_SOLID) {
            int sk = en.buried << 2;
            int vfN = en.voidFaces;
            addBoxSides(wa, gx - WT, nb, gz - WT, gx + CELL + WT, nt, gz + WT, false, sk, RGBA_WHITE, vfN);
        }
        else if (is(on, OpeningKind::Window)) addWindowN(wa, gl, *on, gx, gz, nb, nt);
        else if (is(on, OpeningKind::Exit)) {   // exit doorway on x-running wall
            const float a0 = on->a0, a1 = on->a1, head = on->headY;
            addBoxSides(wa, gx - WT, nb, gz - WT, a0, nt, gz + WT);
            addBoxSides(wa, a1, nb, gz - WT, gx + CELL + WT, nt, gz + WT);
            addBoxSides(wa, a0, head, gz - WT, a1, nt, gz + WT, true);
            const Rgba glow = exitGlow;
            wa.quad({a0,nb,gz},{a1,nb,gz},{a1,head,gz},{a0,head,gz},{0,0,-1},
                    {0,1},{1,1},{1,0},{0,0},glow);
            wa.quad({a1,nb,gz},{a0,nb,gz},{a0,head,gz},{a1,head,gz},{0,0,1},
                    {0,1},{1,1},{1,0},{0,0},glow);
            if (w.level == 1) addSymbolDoor(pr, fx, *on);
        }
        else if (is(on, OpeningKind::Doorway)) {   // doorway on x-running wall
            // Adjacent doorways would leave a 0.7 m pier between them. generate moves
            // doors apart where it can; where two must stay adjacent (joinLo, joinHi),
            // drop the jamb between them and let the header run across, one wide
            // opening. gatherCellAABBs drops the matching jamb boxes.
            const bool mW = on->joinLo, mE = on->joinHi;
            const float a0 = on->a0, a1 = on->a1, head = on->headY;
            if (mW) addBoxSides(wa, gx - WT, head, gz - WT, a0, nt, gz + WT, true);
            else    addBoxSides(wa, gx - WT, nb, gz - WT, a0, nt, gz + WT);
            if (mE) addBoxSides(wa, a1, head, gz - WT, gx + CELL + WT, nt, gz + WT, true);
            else    addBoxSides(wa, a1, nb, gz - WT, gx + CELL + WT, nt, gz + WT);
            addBoxSides(wa, a0, head, gz - WT, a1, nt, gz + WT, true);
            // The architrave stands proud of both faces. A merged side has no jamb, so its
            // post goes and the head runs on to meet the neighbour's.
            float tx0 = mW ? gx - WT : gx + 0.29f, tx1 = mE ? gx + CELL + WT : gx + 1.71f;
            for (int sgn = -1; sgn <= 1; sgn += 2) {
                float zf = (sgn < 0) ? gz - WT - TRIM_T : gz + WT;
                if (!mW) addSolidBox(pr, gx + 0.29f, nb, zf, a0, nb + 2.36f, zf + TRIM_T, TRIM_COL);
                if (!mE) addSolidBox(pr, a1, nb, zf, gx + 1.71f, nb + 2.36f, zf + TRIM_T, TRIM_COL);
                addSolidBox(pr, tx0, head, zf, tx1, nb + 2.36f, zf + TRIM_T, TRIM_COL);
            }
            // and a threshold strip
            const float fy0 = on->floorY;
            addSolidBox(pr, mW ? gx : a0, fy0, gz - 0.07f,
                        mE ? gx + CELL : a1, fy0 + 0.013f, gz + 0.07f, SILL_COL);
        }
        else if (is(on, OpeningKind::LockedDoor) || is(on, OpeningKind::ShutDoor)) {   // a door with its leaf shut
            const float a0 = on->a0, a1 = on->a1, head = on->headY, fy0 = on->floorY;
            addBoxSides(wa, gx - WT, nb, gz - WT, a0, nt, gz + WT);
            addBoxSides(wa, a1, nb, gz - WT, gx + CELL + WT, nt, gz + WT);
            addBoxSides(wa, a0, head, gz - WT, a1, nt, gz + WT, true);
            // The leaf fills the opening: a slab, visible from both sides.
            addSolidBox(pr, gx + 0.36f, fy0, gz - 0.025f, gx + 1.64f, nb + 2.28f, gz + 0.025f, LEAF_COL);
            for (int sgn = -1; sgn <= 1; sgn += 2) {   // architrave, as on an open one
                float zf = (sgn < 0) ? gz - WT - TRIM_T : gz + WT;
                addSolidBox(pr, gx + 0.29f, nb, zf, a0, nb + 2.36f, zf + TRIM_T, TRIM_COL);
                addSolidBox(pr, a1, nb, zf, gx + 1.71f, nb + 2.36f, zf + TRIM_T, TRIM_COL);
                addSolidBox(pr, gx + 0.29f, head, zf, gx + 1.71f, nb + 2.36f, zf + TRIM_T, TRIM_COL);
                // handle and escutcheon, 1.02 m up on the latch side
                addSolidBox(pr, gx + 1.34f, fy0 + 0.97f, zf - 0.02f,
                            gx + 1.50f, fy0 + 1.07f, zf + TRIM_T, LOCK_COL);
            }
        }
        uint8_t wv = ew.wall;
        if (is(ow, OpeningKind::Rail)) railEdge(*ow);
        if (wv == WALL_SOLID) {
            int sk = ew.buried;
            int vfW = ew.voidFaces << 2;
            addBoxSides(wa, gx - WT, wb, gz - WT, gx + WT, wt2, gz + CELL + WT, false, sk, RGBA_WHITE, vfW);
        }
        else if (is(ow, OpeningKind::Window)) addWindowW(wa, gl, *ow, gx, gz, wb, wt2);
        else if (is(ow, OpeningKind::Exit)) {   // exit doorway on z-running wall
            const float a0 = ow->a0, a1 = ow->a1, head = ow->headY;
            addBoxSides(wa, gx - WT, wb, gz - WT, gx + WT, wt2, a0);
            addBoxSides(wa, gx - WT, wb, a1, gx + WT, wt2, gz + CELL + WT);
            addBoxSides(wa, gx - WT, head, a0, gx + WT, wt2, a1, true);
            const Rgba glow = exitGlow;
            wa.quad({gx,wb,a0},{gx,wb,a1},{gx,head,a1},{gx,head,a0},{1,0,0},
                    {0,1},{1,1},{1,0},{0,0},glow);
            wa.quad({gx,wb,a1},{gx,wb,a0},{gx,head,a0},{gx,head,a1},{-1,0,0},
                    {0,1},{1,1},{1,0},{0,0},glow);
            if (w.level == 1) addSymbolDoor(pr, fx, *ow);
        }
        else if (is(ow, OpeningKind::Doorway)) {   // doorway on z-running wall
            // Merged as on the x-running wall above.
            const bool mN = ow->joinLo, mS = ow->joinHi;
            const float a0 = ow->a0, a1 = ow->a1, head = ow->headY;
            if (mN) addBoxSides(wa, gx - WT, head, gz - WT, gx + WT, wt2, a0, true);
            else    addBoxSides(wa, gx - WT, wb, gz - WT, gx + WT, wt2, a0);
            if (mS) addBoxSides(wa, gx - WT, head, a1, gx + WT, wt2, gz + CELL + WT, true);
            else    addBoxSides(wa, gx - WT, wb, a1, gx + WT, wt2, gz + CELL + WT);
            addBoxSides(wa, gx - WT, head, a0, gx + WT, wt2, a1, true);
            float tz0 = mN ? gz - WT : gz + 0.29f, tz1 = mS ? gz + CELL + WT : gz + 1.71f;
            for (int sgn = -1; sgn <= 1; sgn += 2) {
                float xf = (sgn < 0) ? gx - WT - TRIM_T : gx + WT;
                if (!mN) addSolidBox(pr, xf, wb, gz + 0.29f, xf + TRIM_T, wb + 2.36f, a0, TRIM_COL);
                if (!mS) addSolidBox(pr, xf, wb, a1, xf + TRIM_T, wb + 2.36f, gz + 1.71f, TRIM_COL);
                addSolidBox(pr, xf, head, tz0, xf + TRIM_T, wb + 2.36f, tz1, TRIM_COL);
            }
            const float fy0 = ow->floorY;
            addSolidBox(pr, gx - 0.07f, fy0, mN ? gz : a0,
                        gx + 0.07f, fy0 + 0.013f, mS ? gz + CELL : a1, SILL_COL);
        }
        else if (is(ow, OpeningKind::LockedDoor) || is(ow, OpeningKind::ShutDoor)) {   // a door with its leaf shut
            const float a0 = ow->a0, a1 = ow->a1, head = ow->headY, fy0 = ow->floorY;
            addBoxSides(wa, gx - WT, wb, gz - WT, gx + WT, wt2, a0);
            addBoxSides(wa, gx - WT, wb, a1, gx + WT, wt2, gz + CELL + WT);
            addBoxSides(wa, gx - WT, head, a0, gx + WT, wt2, a1, true);
            addSolidBox(pr, gx - 0.025f, fy0, gz + 0.36f, gx + 0.025f, wb + 2.28f, gz + 1.64f, LEAF_COL);
            for (int sgn = -1; sgn <= 1; sgn += 2) {
                float xf = (sgn < 0) ? gx - WT - TRIM_T : gx + WT;
                addSolidBox(pr, xf, wb, gz + 0.29f, xf + TRIM_T, wb + 2.36f, a0, TRIM_COL);
                addSolidBox(pr, xf, wb, a1, xf + TRIM_T, wb + 2.36f, gz + 1.71f, TRIM_COL);
                addSolidBox(pr, xf, head, gz + 0.29f, xf + TRIM_T, wb + 2.36f, gz + 1.71f, TRIM_COL);
                addSolidBox(pr, xf - 0.02f, fy0 + 0.97f, gz + 1.34f,
                            xf + TRIM_T, fy0 + 1.07f, gz + 1.50f, LOCK_COL);
            }
        }
        if (w.level == 0 || w.level == LEVEL_FUN || w.level == THEATER || w.level == CASINO) {
            // Skirting on Level 0, LEVEL FUN, the theater and the casino: thin timber
            // within the collision clearance, no separate obstacle. The casino's is gilt.
            Rgba trim = w.level == 0 ? Rgba{91, 71, 39, 254} : w.level == LEVEL_FUN ? Rgba{67, 41, 34, 254}
                      : w.level == CASINO ? Rgba{150, 112, 48, 254} : Rgba{28, 22, 20, 254};
            if (nv == WALL_SOLID) {
                float tS = en.floorLo, tN = en.floorHi;
                if (flS) addSolidBox(pr, gx, tS, gz-WT-0.025f, gx+CELL, tS + 0.13f, gz-WT, trim);
                if (flN) addSolidBox(pr, gx, tN, gz+WT, gx+CELL, tN + 0.13f, gz+WT+0.025f, trim);
            }
            if (wv == WALL_SOLID) {
                float tW = ew.floorLo, tE = ew.floorHi;
                if (flW) addSolidBox(pr, gx-WT-0.025f, tW, gz, gx-WT, tW + 0.13f, gz+CELL, trim);
                if (flN) addSolidBox(pr, gx+WT, tE, gz, gx+WT+0.025f, tE + 0.13f, gz+CELL, trim);
            }
        }
        // Baked AO along this cell's walls: floor and ceiling strips and a strip up
        // and down each face. Solid walls, windows, locked doors and exits (a noclip
        // wall must match its neighbours); not doorways or rails (a rail has its own
        // contact shadow).
        bool nvWall = (blocksEdge(nv) && nv != WALL_RAIL);
        bool wvWall = (blocksEdge(wv) && wv != WALL_RAIL);
        if (nvWall) {
            float fyS = en.floorLo + 0.005f, fyN = en.floorHi + 0.005f;
            // Ceiling creases follow each side's own ceiling, or they hang in the air
            // under a raised one.
            float cyS = en.ceilLo - 0.005f, cyN = en.ceilHi - 0.005f;
            // exactly one cell long, so neighbours butt without a double blend
            float x0 = gx, x1 = gx + CELL;
            if (flS) aoStrip({ x0, fyS, gz - WT }, { x1, fyS, gz - WT }, { 0, 0, -AOW }, { 0, 1, 0 }, 0);          // floor, -z side
            if (flN) aoStrip({ x0, fyN, gz + WT }, { x1, fyN, gz + WT }, { 0, 0, AOW }, { 0, 1, 0 }, 0);           // floor, +z side
            if (clS) aoStrip({ x0, cyS, gz - WT }, { x1, cyS, gz - WT }, { 0, 0, -AOW }, { 0, -1, 0 }, AOC);       // ceiling creases
            if (clN) aoStrip({ x0, cyN, gz + WT }, { x1, cyN, gz + WT }, { 0, 0, AOW }, { 0, -1, 0 }, AOC);
            if (flS) aoStrip({ x0, fyS, gz - WT - 0.006f }, { x1, fyS, gz - WT - 0.006f }, { 0, AOH, 0 }, { 0, 0, -1 }, 0);   // skirting shadow up the faces
            if (flN) aoStrip({ x0, fyN, gz + WT + 0.006f }, { x1, fyN, gz + WT + 0.006f }, { 0, AOH, 0 }, { 0, 0, 1 }, 0);
            if (clS) aoStrip({ x0, cyS + 0.005f, gz - WT - 0.006f }, { x1, cyS + 0.005f, gz - WT - 0.006f }, { 0, -AOH, 0 }, { 0, 0, -1 }, AOC);   // and down from the ceiling
            if (clN) aoStrip({ x0, cyN + 0.005f, gz + WT + 0.006f }, { x1, cyN + 0.005f, gz + WT + 0.006f }, { 0, -AOH, 0 }, { 0, 0, 1 }, AOC);
        }
        if (wvWall) {
            float fyW = ew.floorLo + 0.005f, fyE = ew.floorHi + 0.005f;
            float cyW = ew.ceilLo - 0.005f, cyE = ew.ceilHi - 0.005f;
            float z0 = gz, z1 = gz + CELL;
            if (flW) aoStrip({ gx - WT, fyW, z0 }, { gx - WT, fyW, z1 }, { -AOW, 0, 0 }, { 0, 1, 0 }, 0);
            if (flN) aoStrip({ gx + WT, fyE, z0 }, { gx + WT, fyE, z1 }, { AOW, 0, 0 }, { 0, 1, 0 }, 0);
            if (clW) aoStrip({ gx - WT, cyW, z0 }, { gx - WT, cyW, z1 }, { -AOW, 0, 0 }, { 0, -1, 0 }, AOC);
            if (clN) aoStrip({ gx + WT, cyE, z0 }, { gx + WT, cyE, z1 }, { AOW, 0, 0 }, { 0, -1, 0 }, AOC);
            if (flW) aoStrip({ gx - WT - 0.006f, fyW, z0 }, { gx - WT - 0.006f, fyW, z1 }, { 0, AOH, 0 }, { -1, 0, 0 }, 0);
            if (flN) aoStrip({ gx + WT + 0.006f, fyE, z0 }, { gx + WT + 0.006f, fyE, z1 }, { 0, AOH, 0 }, { 1, 0, 0 }, 0);
            if (clW) aoStrip({ gx - WT - 0.006f, cyW + 0.005f, z0 }, { gx - WT - 0.006f, cyW + 0.005f, z1 }, { 0, -AOH, 0 }, { -1, 0, 0 }, AOC);
            if (clN) aoStrip({ gx + WT + 0.006f, cyE + 0.005f, z1 }, { gx + WT + 0.006f, cyE + 0.005f, z0 }, { 0, -AOH, 0 }, { 1, 0, 0 }, AOC);
        }
        // Lift doors, spalls, the building's fittings (decals and small boxes, alpha
        // 254, in their own mesh because the props mesh is the largest and uses 16-bit
        // indices with no overflow check), conduit and scrawl.
        addCellFixtures(i, kk, FixtureStage::Walls);
        if (cell.pillar) {
            addBoxSides(wa, gx + PILLAR_LO, fyc, gz + PILLAR_LO, gx + PILLAR_HI, cyc, gz + PILLAR_HI);
            addCellFixtures(i, kk, FixtureStage::Pillar);
            addContactShadow(ao, gx + 1.0f, gz + 1.0f, fyc, 0.0f, 0.58f, 0.58f);
            // AO up the pillar's foot and a ceiling crease round its head
            float pfy = fyc + 0.005f;
            float px0 = gx + PILLAR_LO, px1 = gx + PILLAR_HI, pz0 = gz + PILLAR_LO, pz1 = gz + PILLAR_HI, cy = cyc - 0.005f;
            aoStrip({ px0, pfy, pz0 - 0.006f }, { px1, pfy, pz0 - 0.006f }, { 0, AOH, 0 }, { 0, 0, -1 }, 0);
            aoStrip({ px0, pfy, pz1 + 0.006f }, { px1, pfy, pz1 + 0.006f }, { 0, AOH, 0 }, { 0, 0, 1 }, 0);
            aoStrip({ px0 - 0.006f, pfy, pz0 }, { px0 - 0.006f, pfy, pz1 }, { 0, AOH, 0 }, { -1, 0, 0 }, 0);
            aoStrip({ px1 + 0.006f, pfy, pz0 }, { px1 + 0.006f, pfy, pz1 }, { 0, AOH, 0 }, { 1, 0, 0 }, 0);
            aoStrip({ px0, cy, pz0 }, { px1, cy, pz0 }, { 0, 0, -AOW }, { 0, -1, 0 }, AOC);
            aoStrip({ px0, cy, pz1 }, { px1, cy, pz1 }, { 0, 0, AOW }, { 0, -1, 0 }, AOC);
            aoStrip({ px0, cy, pz0 }, { px0, cy, pz1 }, { -AOW, 0, 0 }, { 0, -1, 0 }, AOC);
            aoStrip({ px1, cy, pz0 }, { px1, cy, pz1 }, { AOW, 0, 0 }, { 0, -1, 0 }, AOC);
        }
        if (const PropPlacement *p = L.propIn(i, kk)) addProp(*p, w.level, pr, ce, ao, fx);
    }
    // ---- the flights rising from this storey (stampFeature has the plan). Steps
    // belong to the storey they stand on; the storey above draws its hole, rails and
    // arrival floor.
    for (const Flight &flight : F.flights) {
        const VertFeat &f = flight.feat;
        auto to = [&](float u, float y, float v) { return w.featureWorld(f, cx, cz, u, y, v); };
        for (size_t s = 0; s < flight.steps.size(); s++) {
            if (flight.landing && (int)s == flight.landingAfter) {
                // An enclosed stairwell's half landing, across the shaft at the far end.
                const float y = flight.landingY;
                Vec3 a = to(0, y, flight.landingV0), b = to(flight.landingU1, y, flight.landingV0);
                Vec3 c = to(flight.landingU1, y, flight.landingV1), e = to(0, y, flight.landingV1);
                if (flight.wooden) {
                    Rng lr(((uint64_t)(uint32_t)cx << 32) ^ (uint32_t)cz ^ 0x1A4DULL);
                    addPlanks(pr, lr, std::min(a.x, c.x), std::min(a.z, c.z), std::max(a.x, c.x), std::max(a.z, c.z),
                              y, 1.0f);
                } else {
                    fl.quad(a, b, c, e, { 0, 1, 0 }, { a.x / 2, a.z / 2 }, { b.x / 2, b.z / 2 }, { c.x / 2, c.z / 2 },
                            { e.x / 2, e.z / 2 }, RGBA_WHITE);
                }
            }
            const FlightStep &st = flight.steps[s];
            if (flight.wooden)
                addWoodStep(pr, to, st.u0, st.u1, st.va, st.vb, st.y0, st.y1, st.risesPlusV, 0.82f + 0.06f * (float)(s % 4));
            else
                addStep(fl, pr, to, st.u0, st.u1, st.va, st.vb, st.y0, st.y1, st.risesPlusV, false);
        }
        if (f.kind == VK_STAIRWELL) {
            // The landing light's steel body. Its tube is drawn by the renderer, because
            // it goes out in a blackout and a chunk mesh cannot.
            Vec3 lamp = w.landingLamp(f, cx, cz);
            Vec3 lo2 = to(CELL - 0.55f, lamp.y - 0.06f, 8 - WT - 0.13f), hi2 = to(CELL + 0.55f, lamp.y + 0.06f, 8 - WT);
            addSolidBox(pr, std::min(lo2.x, hi2.x), lamp.y - 0.06f, std::min(lo2.z, hi2.z),
                        std::max(lo2.x, hi2.x), lamp.y + 0.06f, std::max(lo2.z, hi2.z), Rgba{ 150, 150, 142, 254 });
        }
    }
    // Pipework, a second walk over the cells so a pipe run's
    // segments abut; then what belongs to the whole chunk (the Manila Room,
    // streamers).
    for (int i = 0; i < CCELLS; i++) for (int kk = 0; kk < CCELLS; kk++)
        addCellFixtures(i, kk, FixtureStage::Service);
    for (const Fixture &f : L.chunkFixtures()) {
        if (f.kind == FixtureKind::House) addHouse(pr, f, L, F);
        else addFixture(fm, f);
    }
    out.parts[MESH_FLOOR] = std::move(fl);
    out.parts[MESH_CEILING] = std::move(ce);
    out.parts[MESH_WALLS] = std::move(wa);
    out.parts[MESH_PROPS] = std::move(pr);
    out.parts[MESH_WATER] = std::move(wt);
    out.parts[MESH_SCRAWL] = std::move(scr);
    out.parts[MESH_FIXTURES] = std::move(fx);
    out.parts[MESH_GLASS] = std::move(gl);
    out.parts[MESH_AO] = std::move(ao);
}

