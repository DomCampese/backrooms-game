#include "../core/fp_strict.h"
#include "draw.h"
#include "../core/hash.h"
#include "../sim/sim_math.h"
#include "levels.h"
#include "palette.h"
#include "scene.h"
#include "sheets.h"
#include "sprites.h"
#include <cmath>
#include <cstring>

namespace {

// raylib's PI, which its shapes turn by.
constexpr float PI_F = 3.14159265358979323846f;

// One flare's current intensity: a fast ramp at ignition, a fade over the last
// 1.5 s, and flicker. The point light and the halo spheres both read it, so
// they dim together.
float flareGlow(const FlareProj &f, float flick) {
    return clampf((Sim::FLAREBURN - f.burn) * 6.0f, 0, 1) * clampf(f.burn / Sim::FLAREFADE, 0, 1) * flick;
}

float dist(Vec3 a, Vec3 b) {
    Vec3 d = sub(a, b);
    return sqrtf(d.x * d.x + d.y * d.y + d.z * d.z);
}

Rgba lit(Rgba c, float f) { return { cl8(c.r * f), cl8(c.g * f), cl8(c.b * f), c.a }; }

// What an auditorium's screen shows at time t: the colour of the current shot
// (a few seconds each, hashed from the auditorium's seed) and how bright it is,
// with the slight flicker of a projector. One shot in nine is black, as
// between scenes. The screen and the light it throws both use this.
struct FilmFrame { Vec3 col; float level; };
FilmFrame filmFrame(uint32_t seed, float t) {
    static const Vec3 SHOTS[6] = { { 0.55f, 0.66f, 0.95f }, { 1.0f, 0.78f, 0.52f }, { 0.86f, 0.88f, 0.90f },
                                   { 0.60f, 0.86f, 0.66f }, { 0.95f, 0.42f, 0.36f }, { 0.78f, 0.74f, 0.96f } };
    const FilmShot shot = filmShot(seed, t);   // core: the rules read the same shot
    FilmFrame f;
    f.col = SHOTS[shot.colour];
    f.level = shot.level;
    f.level *= 0.96f + 0.04f * sinf(t * TAU * 24.0f) * sinf(t * 7.1f + (float)(seed & 63));
    return f;
}

// The auditorium whose tubes are masked and whose screen lights the room: the
// one the player stands in, else the one whose floor is nearest.
const Auditorium *nearestAuditorium(const std::vector<Auditorium> &auds, float px, float pz) {
    const Auditorium *best = nullptr;
    float bestD = 1e30f;
    for (const Auditorium &a : auds) {
        float dx = fmaxf(fmaxf(a.rect[0] - px, px - a.rect[2]), 0.0f);
        float dz = fmaxf(fmaxf(a.rect[1] - pz, pz - a.rect[3]), 0.0f);
        float d = dx * dx + dz * dz;
        if (d < bestD) { bestD = d; best = &a; }
    }
    return best;
}

// raylib's MatrixRotateY, MatrixRotateX and MatrixTranslate, and its
// MatrixMultiply(a, b): a first, then b.
Xform rotY(float a) {
    Xform m;
    float c = cosf(a), s = sinf(a);
    m.x = { c, 0, -s };
    m.z = { s, 0, c };
    return m;
}
Xform rotX(float a) {
    Xform m;
    float c = cosf(a), s = sinf(a);
    m.y = { 0, c, s };
    m.z = { 0, -s, c };
    return m;
}
Xform translate(float x, float y, float z) {
    Xform m;
    m.t = { x, y, z };
    return m;
}
Vec3 apply3(const Xform &m, Vec3 v) { return add(add(scale(m.x, v.x), scale(m.y, v.y)), scale(m.z, v.z)); }
Xform then(const Xform &a, const Xform &b) {
    Xform r;
    r.x = apply3(b, a.x);
    r.y = apply3(b, a.y);
    r.z = apply3(b, a.z);
    r.t = add(apply3(b, a.t), b.t);
    return r;
}

Shape cube(Vec3 c, float w, float h, float l, Rgba col) {
    Shape s{ ShapeKind::Cube };
    s.a = c; s.size = { w, h, l }; s.colour = col;
    return s;
}
Shape sphere(Vec3 c, float r, Rgba col) {
    Shape s{ ShapeKind::Sphere };
    s.a = c; s.r0 = r; s.colour = col;
    return s;
}
Shape cylinder(Vec3 base, float rTop, float rBottom, float h, int sides, Rgba col) {
    Shape s{ ShapeKind::Cylinder };
    s.a = base; s.r0 = rTop; s.r1 = rBottom; s.h = h; s.sides = sides; s.colour = col;
    return s;
}
Shape cylinderEx(Vec3 a, Vec3 b, float r0, float r1, int sides, Rgba col) {
    Shape s{ ShapeKind::CylinderEx };
    s.a = a; s.b = b; s.r0 = r0; s.r1 = r1; s.sides = sides; s.colour = col;
    return s;
}
// DrawBillboardRec.
Shape billboard(ShapeTex t, float sx, float sy, float sw, float sh, Vec3 c, float w, float h, Rgba col) {
    Shape s{ ShapeKind::Billboard };
    s.tex = t; s.src[0] = sx; s.src[1] = sy; s.src[2] = sw; s.src[3] = sh;
    s.a = c; s.size = { w, h, 0 }; s.colour = col;
    return s;
}
// DrawBillboard: the whole texture, `size` tall and as wide as its aspect.
Shape billboardWhole(ShapeTex t, Vec3 c, float size, Rgba col) {
    int w, h;
    shapeTexSize(t, w, h);
    return billboard(t, 0, 0, (float)w, (float)h, c, size * fabsf((float)w / (float)h), size, col);
}

void put(std::vector<SceneDraw> &out, const Shape &s) { out.push_back({ false, {}, s }); }
void put(std::vector<SceneDraw> &out, ObjMesh m, const Xform &xf, float tint = 1.0f) {
    SceneDraw d{ true, {}, {} };
    d.mesh.mesh = m; d.mesh.xf = xf; d.mesh.tint = tint;
    out.push_back(d);
}

// Where a sprite's frame sits on its sheet, pixels.
void spriteSrc(const ActorSprite &sp, int frame, float src[4]) {
    src[0] = (float)frame * ENT_FRAME_W; src[1] = (float)sp.row * ENT_FRAME_H;
    src[2] = (float)ENT_FRAME_W; src[3] = (float)ENT_FRAME_H;
}
void spriteDraw(std::vector<SceneDraw> &out, ShapeTex t, const ActorSprite &sp, int frame, Rgba col) {
    float src[4];
    spriteSrc(sp, frame, src);
    put(out, billboard(t, src[0], src[1], src[2], src[3], sp.centre, sp.w, sp.h, col));
}

// One tape player: the body, the two turning reels, and the record lamp while
// the tape runs. The lamp pulses, because a steady red dot is easy to miss.
void deckDraws(const Sim &sim, const Xform &xf, bool lamp, float now, std::vector<SceneDraw> &out) {
    put(out, ObjMesh::Deck, xf);
    for (int i = 0; i < 2; i++) {
        // both hubs turn the same way
        Xform r = then(rotY(sim.deck.reel), translate(i ? 0.024f : -0.024f, 0.0505f, 0.0f));
        put(out, ObjMesh::Reel, then(r, xf));
    }
    if (lamp) {
        float pu = 0.45f + 0.55f * (0.5f + 0.5f * sinf(now * 4.2f));
        put(out, ObjMesh::DeckLamp, xf, cl8(255 * pu) / 255.0f);
    }
}

// A loose revolver hangs at chest height and turns, so it reads from across a
// room as something placed, not dropped.
constexpr float REVOLVER_HOVER = 0.95f;       // m above the floor, the model's middle
constexpr float REVOLVER_SHOW_SCALE = 1.3f;   // larger than life, to read at a distance
// The middle of the model's bind pose (revolver.glb's "gun" bounds), in its frame.
constexpr Vec3 REVOLVER_MIDDLE = { 0.0f, -0.0127f, 0.0648f };

float revolverBob(const SceneItem &it, float now) { return sinf(now * 1.7f + it.gi * 1.3f + it.gk) * 0.05f; }

// The gold halo, a column of light and a pool on the floor under it, and
// motes rising through it: drawn unlit, so the find shows even in a blackout.
// The revolver and the casino's cigarettes both have it.
void findGlowDraws(const SceneItem &it, float now, std::vector<SceneDraw> &out) {
    const Vec3 base = it.pos;
    const Vec3 mid = { base.x, base.y + REVOLVER_HOVER + revolverBob(it, now), base.z };
    const float pulse = 0.8f + 0.2f * sinf(now * 2.6f + it.gi);
    Shape halo = billboardWhole(ShapeTex::Particle, mid, 0.95f * pulse, { 255, 196, 80, cl8(120 * pulse) });
    Shape core = billboardWhole(ShapeTex::Particle, mid, 0.42f, { 255, 236, 170, 150 });
    halo.additive = core.additive = true;
    halo.depthWrite = core.depthWrite = false;
    put(out, halo);
    put(out, core);
    Shape column = cylinderEx({ base.x, base.y + 0.01f, base.z }, { base.x, base.y + 2.3f, base.z },
                              0.36f, 0.05f, 16, { 255, 205, 110, cl8(20 * pulse) });
    column.depthWrite = false;
    put(out, column);
    Shape pool = cylinder({ base.x, base.y + 0.006f, base.z }, 0.55f, 0.55f, 0.004f, 20, { 255, 200, 96, cl8(70 * pulse) });
    pool.depthWrite = false;
    put(out, pool);
    for (int i = 0; i < 6; i++) {
        float phase = fmodf(now * 0.35f + i / 6.0f, 1.0f);   // each rises from the floor and fades out above the gun
        float ang = i * 1.047f + now * 0.6f, r = 0.22f + 0.08f * sinf(i * 2.3f);
        Vec3 p = { base.x + cosf(ang) * r, base.y + 0.1f + phase * 1.9f, base.z + sinf(ang) * r };
        Shape mote = billboardWhole(ShapeTex::Particle, p, 0.07f, { 255, 222, 140, cl8(200 * sinf(phase * PI_F)) });
        mote.additive = true;
        mote.depthWrite = false;
        put(out, mote);
    }
}

// The casino's pack of cigarettes, gold and larger than life, hanging where
// a loose revolver would: unlit like its glow, so it reads across the floor.
// Three cigarettes stand out of the open top, and the pack rocks as it bobs.
void cigarettePackDraws(const SceneItem &it, float now, std::vector<SceneDraw> &out) {
    const float s = 1.5f;   // to read at a distance
    const Vec3 mid = { it.pos.x, it.pos.y + REVOLVER_HOVER + revolverBob(it, now), it.pos.z };
    const float w = 0.055f * s, h = 0.085f * s;   // half width and half height
    const float rock = sinf(now * 1.3f + it.gi) * 0.12f;          // tilt of the pack's long axis
    const Vec3 up = { sinf(rock) * 0.6f, cosf(rock), sinf(rock) * 0.8f };
    const Vec3 lo = sub(mid, scale(up, h)), hi = add(mid, scale(up, h));
    put(out, cylinderEx(lo, hi, w * 1.41f, w * 1.41f, 4, { 232, 186, 70, 255 }));            // the gold card
    put(out, cylinderEx(add(lo, scale(up, h * 1.15f)), add(lo, scale(up, h * 1.35f)),
                        w * 1.43f, w * 1.43f, 4, { 120, 22, 30, 255 }));                       // its red band
    put(out, cylinderEx(sub(hi, scale(up, 0.02f * s)), add(hi, scale(up, 0.002f)),
                        w * 1.44f, w * 1.44f, 4, { 250, 236, 200, 255 }));                     // the foil at the top
    for (int c = 0; c < 3; c++) {
        const Vec3 base = add(hi, { (c - 1) * 0.022f * s * cosf(rock), 0, (c - 1) * 0.005f * s });
        const Vec3 tip = add(base, scale(up, (0.03f + 0.012f * c) * s));
        put(out, cylinderEx(base, tip, 0.0055f * s, 0.0055f * s, 8, { 214, 140, 70, 255 }));   // filter
    }
}

}   // namespace

bool looseRevolver(Sim &sim, float now, Xform &xf) {
    if (sim.hasRevolver) return false;
    const int ci = cellOf(sim.px), ck = cellOf(sim.pz), reach = SCENE_PICKUP_CELLS;
    float nearest = 1e30f;
    SceneItem found{ SceneKind::Revolver };
    for (int dx = -reach; dx <= reach; dx++)
        for (int dz = -reach; dz <= reach; dz++) {
            int a = ci + dx, b = ck + dz;
            if (!sim.revolverAt(a, b) || sim.pickupAt(a, b) != Pickup::Revolver) continue;
            if (sim.taken.count(sim.cellKey(a, b))) continue;
            float d = (float)(dx * dx + dz * dz);
            if (d >= nearest) continue;
            nearest = d;
            Vec2 spot = sim.pickupSpot(a, b);
            found.pos = { spot.x, sim.world.floorY(a, b), spot.y };
            found.gi = a, found.gk = b;
        }
    if (nearest > 1e29f) return false;
    const float spin = now * 1.2f + found.gi;
    const Vec3 forward = { cosf(spin), 0, sinf(spin) }, up = { 0, 1, 0 };
    const Vec3 right = cross(forward, up);
    xf.x = scale(right, REVOLVER_SHOW_SCALE);
    xf.y = scale(up, REVOLVER_SHOW_SCALE);
    xf.z = scale(forward, REVOLVER_SHOW_SCALE);
    const Vec3 mid = { found.pos.x, found.pos.y + REVOLVER_HOVER + revolverBob(found, now), found.pos.z };
    xf.t = sub(mid, apply3(xf, REVOLVER_MIDDLE));
    return true;
}

Xform xformOf(const HeldFrame &f) {
    Xform m;
    m.x = scale(f.right, f.scale);
    m.y = scale(f.up, f.scale);
    m.z = scale(f.forward, f.scale);
    m.t = f.pos;
    return m;
}

ObjMat objMat(ObjMesh m) {
    switch (m) {
    case ObjMesh::Can: return ObjMat::Can;
    case ObjMesh::Deck: case ObjMesh::Reel: case ObjMesh::DeckLamp: return ObjMat::Deck;
    default: return ObjMat::Props;
    }
}

float objGloss(ObjMesh m) { return m == ObjMesh::Flare ? FLARE_GLOSS : -1.0f; }

// Level 94's sun rises at the start of dawn, crosses from +x to -x, peaks at
// SUN_PEAK_DEG in the middle of the lit span (dawn, day and dusk, starting at
// sky.t = DAY + DUSK + NIGHT) and sets at the end of dusk; the moon takes the
// same path over the night. lit is true from dawn to the end of dusk, and p
// runs 0 (rising) to 1 (set) over that span or over the night.
static constexpr float SUN_PEAK_DEG = 55.0f;
struct SkyPos { bool lit; float p; };
static SkyPos skyPos(const Sim &sim) {
    const float dawnAt = Sim::DAY_TIME + Sim::DUSK_TIME + Sim::NIGHT_TIME;
    const float cycle = dawnAt + Sim::DAWN_TIME;
    const float span = Sim::DAWN_TIME + Sim::DAY_TIME + Sim::DUSK_TIME;
    float u = sim.sky.t - dawnAt;
    if (u < 0) u += cycle;
    if (u < span) return { true, u / span };
    return { false, (u - span) / (cycle - span) };
}

// The direction toward a body p of the way across the sky, and its height in
// radians.
static Vec3 skyDir(float p, float &elev) {
    elev = sinf(p * 3.14159265f) * SUN_PEAK_DEG * 0.01745329f;
    const float az = p * 3.14159265f;   // 0 rising at +x, pi setting at -x
    // The heading leans 0.35 toward +z so shadows are not square to the
    // grid; normalised on its own, so the height above stays exactly elev.
    const float hx = cosf(az), hz = 0.35f, hl = sqrtf(hx * hx + hz * hz);
    return { hx / hl * cosf(elev), sinf(elev), hz / hl * cosf(elev) };
}

FrameLight frameLight(Sim &sim, float now) {
    FrameLight l{};
    l.time = now;
    l.blackout = sim.blackoutCur * (sim.whisperT > 0 ? 0.86f : 1.0f);   // lights dim during a whisper
    l.flash = sim.flashCur;
    if (sim.flashOn && sim.battery < 0.15f) {   // low battery: flicker
        float lowFlick = 0.55f + 0.45f * sinf(now * 19.0f) * sinf(now * 31.0f + 1.7f);
        l.flash *= clampf(sim.battery / 0.15f, 0.15f, 1.0f) * (0.7f + 0.3f * lowFlick);
    }
    l.flashDir = sim.fwd;
    l.flick = 0.91f + 0.09f * sinf(now * 31.0f) * sinf(now * 47.3f + 1.3f);
    // One flare point light: the flare with the most presence at the player
    // (Sim::dominantFlare), so a nearly burnt-out flare does not keep the light
    // from a fresh one.
    const FlareProj *lead = sim.dominantFlare(sim.px, sim.pz);
    l.flareInt = lead ? flareGlow(*lead, l.flick) : 0.0f;
    l.flarePos = lead ? Vec3{ lead->x, lead->y + 0.06f, lead->z } : Vec3{ sim.px, sim.eyeY, sim.pz };
    if (!lead && sim.muzzleT > 0) {   // the muzzle flash uses the flare light
        l.flareInt = sim.muzzleT / Sim::MUZZLE_FLASH * 1.3f;
        l.flarePos = { sim.px + sim.f2x * 0.6f, sim.eyeY - 0.05f, sim.pz + sim.f2z * 0.6f };
    }
    if (!lead && sim.muzzleT <= 0 && sim.pistol.flashT > 0) {   // so does Clark's flintlock
        l.flareInt = sim.pistol.flashT / Sim::PISTOL_FLASH * 1.6f;
        l.flarePos = sim.pistol.muzzle;
    }
    // the hunter dims lights around him and casts a shadow
    l.entPos = { sim.ent.x, sim.ent.dispY + 1.0f, sim.ent.z };
    l.entDark = (sim.ent.st == EState::Hidden) ? 0.0f : sim.entDarkCur;
    l.entBlock = (sim.ent.st == EState::Hidden || sim.ent.st == EState::Die) ? 0.0f : 1.0f;
    // The nearest enclosed stairwell's landing light, in this storey's frame:
    // the one rising from here, or the one arriving here, whose landing is a
    // storey down. The ceiling grid has no fitting over an opening, so without
    // this a stair shaft is dark.
    const int pcx = fdiv(cellOf(sim.px), CCELLS), pcz = fdiv(cellOf(sim.pz), CCELLS);
    Vec3 wellLamp = { 0, 0, 0 };
    float wellD2 = 1e30f;
    for (const LandingLight &well : sim.world.landingLights(pcx, pcz)) {
        const Vec3 &lp = well.lamp;
        float d2 = (lp.x - sim.px) * (lp.x - sim.px) + (lp.y - sim.eyeY) * (lp.y - sim.eyeY) + (lp.z - sim.pz) * (lp.z - sim.pz);
        if (d2 < wellD2) { wellD2 = d2; wellLamp = lp; }
    }
    // The Manila Room, when one is near: its tubes off, its chandelier on. An
    // inverted rectangle masks nothing. The chandelier ignores blackouts and
    // flickers smoothly rather than stuttering like a tube.
    const float noMask[4] = { 1e6f, 1e6f, -1e6f, -1e6f };
    for (int i = 0; i < 4; i++) { l.roomMask[i] = noMask[i]; l.lamp[i] = 0; }
    l.lampCol = { 1.0f, 0.70f, 0.42f };
    float manD2 = sim.manilaNear ? (sim.manilaX - sim.px) * (sim.manilaX - sim.px) + (sim.manilaZ - sim.pz) * (sim.manilaZ - sim.pz) : 1e30f;
    if (sim.manilaNear) {
        l.roomMask[0] = sim.manilaX - 4.0f; l.roomMask[1] = sim.manilaZ - 4.0f;
        l.roomMask[2] = sim.manilaX + 4.0f; l.roomMask[3] = sim.manilaZ + 4.0f;
    }
    if (sim.manilaNear && manD2 <= wellD2) {
        float waver = 0.96f + 0.04f * sinf(now * 7.3f) * sinf(now * 2.9f + 1.1f);
        l.lamp[0] = sim.manilaX; l.lamp[1] = sim.world.ceilY(cellOf(sim.manilaX), cellOf(sim.manilaZ)) - 0.80f;
        l.lamp[2] = sim.manilaZ; l.lamp[3] = 1.0f * waver;
    } else if (wellD2 < 22.0f * 22.0f) {
        // Like any tube: it goes out in a blackout and stutters.
        l.lamp[0] = wellLamp.x; l.lamp[1] = wellLamp.y; l.lamp[2] = wellLamp.z;
        // Level 94's is a house lamp: warm, and lit through the night.
        const bool house = sim.level == MOTION;
        l.lamp[3] = 0.95f * (house ? 1.0f : sim.blackoutCur) * l.flick;
        l.lampCol = house ? Vec3{ 1.0f, 0.78f, 0.50f } : Vec3{ 0.95f, 0.93f, 0.80f };
    }
    // Clark's lantern takes the spare light when it is nearer than the
    // chandelier or a landing's tube, within 26 m. It is oil, so a blackout
    // does not put it out, and it wavers rather than stutters.
    if (sim.lanternLit()) {
        const Vec3 lp = sim.lanternPos();
        const float d2 = (lp.x - sim.px) * (lp.x - sim.px) + (lp.z - sim.pz) * (lp.z - sim.pz);
        const float cur = l.lamp[3] > 0.0f ? (l.lamp[0] - sim.px) * (l.lamp[0] - sim.px) + (l.lamp[2] - sim.pz) * (l.lamp[2] - sim.pz) : 1e30f;
        if (d2 < 26.0f * 26.0f && d2 < cur) {
            const float waver = 0.9f + 0.1f * sinf(now * 9.1f) * sinf(now * 3.7f + 0.6f);
            l.lamp[0] = lp.x; l.lamp[1] = lp.y; l.lamp[2] = lp.z; l.lamp[3] = 0.6f * waver;
            l.lampCol = { 1.0f, 0.64f, 0.30f };
        }
    }
    // The theater: the nearest auditorium's tubes are masked, and its screen
    // lights the front of the room in the colour of the film. The shader has one
    // mask, so only that auditorium is dark; the others are seen only through
    // their doors. A blackout cuts the projector too.
    if (sim.level == THEATER) {
        std::vector<Auditorium> auds = sim.world.auditoriums(pcx, pcz);
        if (const Auditorium *a = nearestAuditorium(auds, sim.px, sim.pz)) {
            for (int i = 0; i < 4; i++) l.roomMask[i] = a->rect[i];
            FilmFrame film = filmFrame(a->seed, now);
            l.lamp[0] = a->lamp.x; l.lamp[1] = a->lamp.y; l.lamp[2] = a->lamp.z;
            l.lamp[3] = 2.6f * film.level * sim.blackoutCur;
            l.lampCol = film.col;
        }
    }
    if (sim.level == MOTION) {
        constexpr float NIGHT_AMB = 0.22f;
        const float day = clampf((sim.blackoutCur - Sim::NIGHT_LIGHT) / (1.0f - Sim::NIGHT_LIGHT), 0.0f, 1.0f);
        l.ambScale = NIGHT_AMB + (1.0f - NIGHT_AMB) * day;
    }
    setLightExtrasCPU(l.roomMask, l.lamp);
    return l;
}

// Level 94's sun by day and moon by night ("the sun is replaced by the moon"),
// painted discs SKY_DISC_M away from the eye so they never get nearer, on
// skyPos's path: rising at +x and setting at -x. Drawn unlit and unfogged;
// anything nearer hides them.
static void skyDraws(const Sim &sim, std::vector<SceneDraw> &out) {
    if (sim.level != MOTION) return;
    constexpr float SKY_DISC_M = 160.0f;
    const SkyPos pos = skyPos(sim);
    const bool sun = pos.lit;
    float elev = 0;
    const Vec3 dir = skyDir(pos.p, elev);   // a unit vector
    const Vec3 at = { sim.px + dir.x * SKY_DISC_M, sim.eyeY + dir.y * SKY_DISC_M, sim.pz + dir.z * SKY_DISC_M };
    if (sun) {
        const unsigned char a = cl8(255 * clampf(sim.blackoutCur * 1.4f - 0.2f, 0.0f, 1.0f));
        put(out, billboardWhole(ShapeTex::Particle, at, 46.0f, { 255, 236, 180, cl8(a * 0.35f) }));
        put(out, billboardWhole(ShapeTex::Particle, at, 20.0f, { 255, 248, 214, a }));
    } else {
        const unsigned char a = cl8(255 * clampf(1.6f - sim.blackoutCur * 4.0f, 0.0f, 1.0f));
        put(out, billboardWhole(ShapeTex::Particle, at, 30.0f, { 170, 190, 255, cl8(a * 0.20f) }));
        put(out, billboardWhole(ShapeTex::Particle, at, 11.0f, { 226, 232, 255, a }));
    }
}

void sceneDraws(Sim &sim, const FrameLight &light, float now, std::vector<SceneDraw> &out) {
    const int pcx = fdiv(cellOf(sim.px), CCELLS), pcz = fdiv(cellOf(sim.pz), CCELLS);
    const int pci = cellOf(sim.px), pck = cellOf(sim.pz);
    const float flick = light.flick, flareInt = light.flareInt;
    const Vec3 flarePos = light.flarePos;
    // Stairwell landing lights: the tube on each nearby batten, at the current
    // tube brightness. Drawn here, not in the chunk mesh, so it can go out.
    // Level 94's lamps are a house's own and stay lit at night.
    const float tubeOn = sim.level == MOTION ? 1.0f : sim.blackoutCur;
    for (const LandingLight &well : sim.world.landingLights(pcx, pcz)) {
        unsigned char g8 = cl8(60 + 195 * tubeOn * flick);
        put(out, cube(well.tube, well.alongX ? 0.96f : 0.035f, 0.035f, well.alongX ? 0.035f : 0.96f, { g8, g8, cl8(g8 * 0.92f), 255 }));
    }
    skyDraws(sim, out);
    // The theater's screens, showing a film, and the projector's beam through
    // the haze from the port in the back wall: translucent, writing no depth.
    for (const Auditorium &a : sim.world.auditoriums(pcx, pcz)) {
        FilmFrame film = filmFrame(a.seed, now);
        float lv = film.level * sim.blackoutCur;
        Rgba sc = { cl8(255 * film.col.x * lv), cl8(255 * film.col.y * lv), cl8(255 * film.col.z * lv), 255 };
        Vec3 c = add(a.screen, scale(a.normal, 0.01f));
        float w = a.halfW * 2.0f, h = a.y1 - a.y0;
        put(out, cube(c, a.across.x != 0.0f ? w : 0.02f, h, a.across.z != 0.0f ? w : 0.02f, sc));
        Shape beam = cylinderEx(a.booth, add(a.screen, scale(a.normal, 0.3f)), 0.12f, h * 0.48f, 16,
                                { sc.r, sc.g, sc.b, cl8(11 * lv) });
        beam.depthWrite = false;
        if (lv > 0.02f) put(out, beam);
    }
    // Small objects draw unlit, so the room light at each is estimated on the
    // CPU (plus the flare or muzzle light); otherwise balloons would stay lit
    // in a blackout.
    const LevelCfg &lc = LEVELS[sim.level];
    float ambLumP = (lc.amb.x + lc.amb.y + lc.amb.z) / 3.0f * light.ambScale;
    float edSend = (sim.ent.st == EState::Hidden) ? 0.0f : sim.entDarkCur;
    auto propLum = [&](float x, float y, float z) {
        float lum = lightAtCPU(x, y, z, sim.blackoutCur, lc.ls, lc.wallH - LIGHT_DROP, lc.dead, lc.lightMul, ambLumP,
                               sim.ent.x, sim.ent.z, edSend, lc.vary);
        if (flareInt > 0.01f) {
            float fx = x - flarePos.x, fy = y - flarePos.y, fz = z - flarePos.z;
            lum = clampf(lum + flareInt * 3.0f / (1.0f + 0.30f * (fx * fx + fy * fy + fz * fz)), 0.0f, 1.0f);
        }
        lum = clampf(lum, 0.0f, 1.0f);
        return 0.18f + 0.82f * lum;   // minimum brightness
    };
    // Something on a wall beside a doorway: lightAtCPU has no walls, so the lit
    // room on the other side of the wall would light it. Capped by the sim's
    // lightAt, which tests line of sight to each fitting and leaves out the
    // ones a switch has turned off (lights.cpp), lifted as the shader lifts
    // its darkest corners.
    auto wallLum = [&](float x, float y, float z) {
        const float lum = propLum(x, y, z);
        const float cap = 0.18f + 0.82f * clampf(0.25f + 0.75f * sim.lightAt(x, z, false), 0.0f, 1.0f);
        return fminf(lum, cap);
    };
    // Loose objects, placed by the same rules the sim uses (simScene); only the
    // look, the bob and the sway are decided here.
    struct MarkSunken {   // flags every draw this item adds, on any way out of the loop body
        std::vector<SceneDraw> &o; size_t first; bool on;
        ~MarkSunken() { if (on) for (size_t i = first; i < o.size(); ++i) o[i].sunken = true; }
    };
    for (const SceneItem &it : simScene(sim)) {
        const int a = it.gi, b = it.gk;
        const float x = it.pos.x, gy = it.pos.y, z = it.pos.z;
        MarkSunken mark{ out, out.size(), gy < WATER_Y - 0.05f && sim.world.poolAt(a, b) };
        switch (it.kind) {
        case SceneKind::Crate:
        case SceneKind::CrateOpen: {
            Xform xf = then(rotY(-it.yaw), translate(x, gy, z));
            put(out, ObjMesh::Crate, xf);
            if (it.kind == SceneKind::Crate)
                put(out, ObjMesh::CrateLid, then(translate(0, 0.564f, 0), xf));
            else   // lid off, leaning against the side
                put(out, ObjMesh::CrateLid, then(then(rotX(1.35f), translate(0, 0.02f, 0.42f)), xf));
            break;
        }
        case SceneKind::Present: {
            // A box in party paper with a ribbon of the next colour round it
            // both ways and a bow on top. Opened, its walls are cut to 55% of
            // the height with pale tissue showing at the top, and the lid lies
            // beside it; a jack-in-the-box has a spring
            // and a head standing out of it. At full height with a pale
            // bottom, an opened box looked closed from eye height: the far
            // wall hid the bottom.
            const float hw = it.amount, hh = it.normal.y;
            const float pl = propLum(x, gy + hh, z);
            const Rgba paper = lit(PARTY_RGBA[it.variant], pl);
            const Rgba ribbon = lit(PARTY_RGBA[(it.variant + 1) % PARTY_COLOURS], pl);
            const Rgba inside = lit({ 244, 236, 240, 255 }, pl);   // white tissue paper
            const float rw = 0.022f;   // the ribbon's width
            if (it.index == 0) {
                put(out, cube({ x, gy + hh, z }, 2 * hw, 2 * hh, 2 * hw, paper));
                // The ribbon stands 3 mm proud of the paper on each face it crosses.
                put(out, cube({ x, gy + hh, z }, 2 * hw + 0.006f, 2 * hh + 0.006f, rw, ribbon));
                put(out, cube({ x, gy + hh, z }, rw, 2 * hh + 0.006f, 2 * hw + 0.006f, ribbon));
                const float by = gy + 2 * hh + 0.03f;
                put(out, cube({ x - 0.035f, by, z }, 0.06f, 0.05f, 0.016f, ribbon));
                put(out, cube({ x + 0.035f, by, z }, 0.06f, 0.05f, 0.016f, ribbon));
                break;
            }
            const float t = 0.008f, wh = 1.1f * hh;   // wall thickness and height
            put(out, cube({ x, gy + 0.5f * (wh - 0.01f), z }, 2 * hw - 2 * t, wh - 0.01f, 2 * hw - 2 * t, inside));   // the tissue
            put(out, cube({ x - hw + t / 2, gy + wh / 2, z }, t, wh, 2 * hw, paper));
            put(out, cube({ x + hw - t / 2, gy + wh / 2, z }, t, wh, 2 * hw, paper));
            put(out, cube({ x, gy + wh / 2, z - hw + t / 2 }, 2 * hw - 2 * t, wh, t, paper));
            put(out, cube({ x, gy + wh / 2, z + hw - t / 2 }, 2 * hw - 2 * t, wh, t, paper));
            // The lid, on the floor beside it along the table's side, so it
            // stays clear of the table and of a wall on the cell's edge.
            const float dx = x - (a * CELL + 1.0f), dz = z - (b * CELL + 1.0f), dl = fmaxf(sqrtf(dx * dx + dz * dz), 1e-3f);
            const float lx = x - dz / dl * (2 * hw + 0.06f), lz = z + dx / dl * (2 * hw + 0.06f);
            put(out, cube({ lx, gy + 0.02f, lz }, 2 * hw + 0.02f, 0.04f, 2 * hw + 0.02f, paper));
            put(out, cube({ lx, gy + 0.02f, lz }, rw, 0.046f, 2 * hw + 0.026f, ribbon));
            if (it.index == 2) {   // the jack: a coiled spring and a grinning head on it
                const float sy = gy + wh - 0.01f, top = gy + 2 * hh + 0.22f;
                const Rgba steel = lit({ 170, 172, 176, 255 }, pl);
                for (int c = 0; c < 6; c++) {
                    const float y0 = sy + (top - sy) * c / 6.0f, y1 = sy + (top - sy) * (c + 1) / 6.0f;
                    const float ox = (c & 1) ? 0.03f : -0.03f;
                    put(out, cylinderEx({ x - ox, y0, z }, { x + ox, y1, z }, 0.008f, 0.008f, 6, steel));
                }
                put(out, sphere({ x, top + 0.07f, z }, 0.075f, lit({ 238, 214, 190, 255 }, pl)));
                put(out, cube({ x, top + 0.155f, z }, 0.09f, 0.05f, 0.09f, ribbon));   // its hat
                put(out, cube({ x, top + 0.055f, z - 0.07f }, 0.07f, 0.014f, 0.01f, lit({ 150, 30, 40, 255 }, pl)));   // its grin
            }
            break;
        }
        case SceneKind::AlmondWater:   // the mesh's base is at y = 0, and pos is on the floor or the shelf
            put(out, ObjMesh::Can, then(rotY(-it.yaw), translate(x, gy, z)));
            break;
        case SceneKind::Doubloon: {
            float bob = sinf(now * 2.0f + a * 1.7f + b) * 0.03f;
            if (mark.on) {
                // On a pool floor the water darkens and tints it toward the
                // floor's colour, and at 10 m a 17 cm coin drawn by the room's
                // light was a dark 5 px dot. It is drawn at 1.6x the size and
                // at a brightness that pulses 1.3-1.7 (a glint), so it reads as
                // gold through 1-3 m of water.
                float glint = 1.5f + 0.2f * sinf(now * 3.1f + a * 2.3f + b * 1.1f);
                put(out, cylinder({ x, gy + 0.03f, z }, 0.136f, 0.136f, 0.03f, 12,
                                  lit({ 234, 188, 74, 255 }, glint)));
                break;
            }
            put(out, cylinder({ x, gy + 0.06f + bob, z }, 0.085f, 0.085f, 0.024f, 12,
                              lit({ 234, 188, 74, 255 }, propLum(x, gy + 0.15f, z))));
            break;
        }
        case SceneKind::Battery: {   // standing on end
            float pl = propLum(x, gy + 0.15f, z);
            put(out, cube({ x, gy + 0.05f, z }, 0.06f, 0.10f, 0.06f, lit({ 70, 150, 90, 255 }, pl)));
            put(out, cylinder({ x, gy + 0.10f, z }, 0.018f, 0.018f, 0.02f, 8, lit({ 200, 180, 90, 255 }, pl)));
            break;
        }
        case SceneKind::Tape: {   // a cassette, label up, two hubs showing
            float pl = propLum(x, gy + 0.15f, z);
            float bob = sinf(now * 1.6f + a * 2.1f + b) * 0.02f;
            put(out, cube({ x, gy + 0.02f + bob, z }, 0.11f, 0.04f, 0.07f, lit({ 40, 38, 42, 255 }, pl)));
            put(out, cube({ x, gy + 0.041f + bob, z }, 0.075f, 0.001f, 0.05f, lit({ 210, 202, 182, 255 }, pl)));
            put(out, cylinder({ x - 0.028f, gy + 0.041f + bob, z }, 0.014f, 0.014f, 0.002f, 8, lit({ 30, 28, 30, 255 }, pl)));
            put(out, cylinder({ x + 0.028f, gy + 0.041f + bob, z }, 0.014f, 0.014f, 0.002f, 8, lit({ 30, 28, 30, 255 }, pl)));
            break;
        }
        case SceneKind::Key: {   // a brass mortice key, bit up, turning slowly
            float bob = sinf(now * 1.9f + a * 1.3f + b) * 0.025f;
            float spin = now * 0.8f + a;
            Rgba brass = lit({ 214, 172, 86, 255 }, propLum(x, gy + 0.15f, z));
            float y = gy + 0.055f + bob;
            // bow, shank and bit
            put(out, cylinderEx({ x, y, z }, { x, y + 0.012f, z }, 0.035f, 0.035f, 10, brass));
            put(out, cube({ x + cosf(spin) * 0.045f, y, z + sinf(spin) * 0.045f }, 0.09f, 0.012f, 0.012f, brass));
            put(out, cube({ x + cosf(spin) * 0.082f, y + 0.014f, z + sinf(spin) * 0.082f }, 0.022f, 0.028f, 0.012f, brass));
            break;
        }
        case SceneKind::Revolver:   // the model itself is each build's (looseRevolver)
            findGlowDraws(it, now, out);
            break;
        case SceneKind::Cigarettes:
            cigarettePackDraws(it, now, out);
            findGlowDraws(it, now, out);
            break;
        case SceneKind::Deck:   // where it was set down, facing the throw direction
            deckDraws(sim, then(rotY(-it.yaw), translate(x, gy, z)), it.variant != 0, now, out);
            break;
        case SceneKind::Coin: {   // gy is the floor they fell on, in this storey's frame
            float bob = sinf(now * 2.4f + x) * 0.03f;
            put(out, cylinder({ x, gy + 0.06f + bob, z }, 0.085f, 0.085f, 0.024f, 12,
                              lit({ 234, 188, 74, 255 }, propLum(x, gy + 0.1f, z))));
            break;
        }
        case SceneKind::EmptyCan:
            // The almond water can's mesh (base at y = 0, 66 mm across, 122 mm
            // tall). Knocked over it lies on its side, centred, its axis 33 mm
            // up: rotX(pi/2) lays +y along +z.
            if (it.variant == 0)
                put(out, ObjMesh::Can, then(rotY(-it.yaw), translate(x, gy, z)));
            else
                put(out, ObjMesh::Can, then(then(then(translate(0, -0.061f, 0), rotX(1.5707963f)), translate(0, 0.033f, 0)),
                                            then(rotY(-it.yaw), translate(x, gy, z))));
            break;
        case SceneKind::Pack: {
            // The left pack: a rucksack standing on its base, 0.32 m across,
            // 0.20 m deep and 0.50 m tall with its rounded top, olive canvas,
            // a flap and a pocket on the front and straps on the back, under
            // the find glow so it shows across a dark room. Parts overlap the
            // body by a few mm rather than sitting on its faces, so no two
            // faces share a plane. Cubes are axis-aligned, so `yaw` picks one
            // of four ways it faces.
            const int quarter = ((int)floorf(it.yaw / (0.5f * PI_F)) % 4 + 4) % 4;
            const bool alongX = (quarter & 1) != 0;          // its width runs along z
            const float s = quarter >= 2 ? -1.0f : 1.0f;      // its front is at -s along its depth
            auto at = [&](float u, float y, float v) {        // u across, v back from the front
                return alongX ? Vec3{ x + s * v, gy + y, z + u } : Vec3{ x + u, gy + y, z + s * v };
            };
            auto box = [&](float u, float y, float v, float wu, float h, float wv, Rgba c) {
                put(out, alongX ? cube(at(u, y, v), wv, h, wu, c) : cube(at(u, y, v), wu, h, wv, c));
            };
            const float pl = propLum(x, gy + 0.3f, z);
            const Rgba canvas = lit({ 92, 96, 60, 255 }, pl), dark = lit({ 70, 74, 46, 255 }, pl);
            const Rgba strap = lit({ 30, 30, 28, 255 }, pl), buckle = lit({ 150, 146, 130, 255 }, pl);
            box(0, 0.20f, 0, 0.32f, 0.40f, 0.20f, canvas);
            put(out, cylinderEx(at(-0.16f, 0.40f, 0), at(0.16f, 0.40f, 0), 0.10f, 0.10f, 12, canvas));
            box(0, 0.37f, -0.104f, 0.27f, 0.17f, 0.012f, dark);                       // the flap
            box(0, 0.14f, -0.12f, 0.24f, 0.16f, 0.06f, dark);                         // the pocket
            for (float u : { -0.07f, 0.07f }) {
                box(u, 0.33f, -0.112f, 0.026f, 0.13f, 0.01f, strap);                  // the flap's straps
                box(u, 0.27f, -0.118f, 0.032f, 0.022f, 0.006f, buckle);
                box(u * 1.15f, 0.22f, 0.104f, 0.045f, 0.34f, 0.02f, strap);           // the shoulder straps
            }
            put(out, cylinderEx(at(-0.04f, 0.50f, 0), at(0.04f, 0.50f, 0), 0.012f, 0.012f, 6, strap));   // the carry loop
            findGlowDraws(it, now, out);
            break;
        }
        case SceneKind::Balloon:
            if (it.index == 0) {   // against the ceiling, string hanging down
                float by = gy + sinf(now * 0.8f + a * 1.3f + b * 2.1f) * 0.05f;
                float pl = propLum(x, by, z) * 0.85f;
                put(out, sphere({ x, by, z }, 0.17f, lit(PARTY_RGBA[it.variant], pl)));
                put(out, cylinderEx({ x, by - 0.15f, z }, { x + 0.04f, by - 0.95f, z + 0.02f },
                                    0.005f, 0.005f, 4, lit({ 190, 185, 175, 150 }, pl)));
            } else {   // one of a bunch tied to a party table
                float bx = x + sinf(now * 0.9f + a * 1.7f + (it.index - 1) * 2.3f) * 0.04f;
                float pl = propLum(bx, gy, z) * 0.9f;
                put(out, sphere({ bx, gy, z }, 0.15f, lit(PARTY_RGBA[it.variant], pl)));
                put(out, cylinderEx({ bx, gy - 0.13f, z }, { it.anchor.x + 0.02f, it.anchor.y + 0.02f, it.anchor.z },
                                    0.004f, 0.004f, 4, lit({ 200, 195, 185, 150 }, pl)));
            }
            break;
        case SceneKind::Confetti: {   // falling confetti
            float fade = clampf(it.amount * 1.6f, 0, 1);
            Rgba base = PARTY_RGBA[it.variant];
            put(out, cube({ x, gy, z }, 0.05f, 0.05f, 0.05f,
                          lit({ base.r, base.g, base.b, (unsigned char)(255 * fade) }, propLum(x, gy, z))));
            break;
        }
        case SceneKind::Chalk: {
            // The pre-placed marks are drawn duller and yellower than the
            // player's, with the same arrow shape.
            const Vec3 cm = it.pos;
            Rgba cc = it.variant ? lit({ 228, 228, 218, 210 }, propLum(cm.x, cm.y + 0.1f, cm.z))
                                 : lit({ 186, 180, 156, 150 }, propLum(cm.x, cm.y + 0.1f, cm.z));
            Vec3 along{ cosf(it.yaw), 0, sinf(it.yaw) }, side{ -along.z, 0, along.x };
            Vec3 tip = add(cm, scale(along, 0.25f));
            Vec3 tail = sub(cm, scale(along, 0.25f));
            Vec3 shoulder = add(cm, scale(along, 0.04f));
            put(out, cylinderEx(tail, tip, 0.011f, 0.011f, 4, cc));
            put(out, cylinderEx(tip, add(shoulder, scale(side, 0.17f)), 0.011f, 0.011f, 4, cc));
            put(out, cylinderEx(tip, sub(shoulder, scale(side, 0.17f)), 0.011f, 0.011f, 4, cc));
            break;
        }
        case SceneKind::Blood: {
            // A drop and two or three spatters, flat on the floor. Fresh it is
            // red; it dries to brown over its life and fades in the last fifth.
            const float age = it.amount, fade = clampf((1.0f - age) * 5.0f, 0.0f, 1.0f);
            const float lum = propLum(it.pos.x, it.pos.y + 0.1f, it.pos.z);
            const Rgba col = lit({ cl8(120 - 60 * age), cl8(14 + 10 * age), cl8(12 + 8 * age), cl8(235 * fade) }, lum);
            const Vec3 up{ 0, 0.0015f, 0 }, along{ cosf(it.yaw), 0, sinf(it.yaw) }, side{ -along.z, 0, along.x };
            put(out, cylinderEx(it.pos, add(it.pos, up), 0.035f + 0.008f * it.variant, 0.035f, 10, col));
            for (int n = 0; n < 2 + (it.variant & 1); n++) {
                Vec3 p = add(it.pos, add(scale(along, 0.06f + 0.035f * n), scale(side, (n - 1) * 0.025f)));
                put(out, cylinderEx(p, add(p, up), 0.012f - 0.003f * n, 0.012f - 0.003f * n, 6, col));
            }
            break;
        }
        default:   // flares, impacts and the actors are drawn below, from the sim
            break;
        }
    }
    // The Poolrooms' lurker (Sim::updateLurker): five dark spheres along its
    // yaw, 0.24 m down to 0.10 m, 0.22 m apart, each offset sideways by a
    // sine of its swim phase so the body undulates. Within 6 m, or while it
    // holds the player, two pale eyes 3 cm across at the head. While it
    // hunts, 10 rings of particles on the surface over it. The body is under
    // the water, so it is marked sunken.
    if (sim.level == 2 && sim.lurk.st != Sim::LState::Gone) {
        const Sim::Lurker &L = sim.lurk;
        const Vec3 fwd{ cosf(L.yaw), 0, sinf(L.yaw) }, side{ -fwd.z, 0, fwd.x };
        const float lum = propLum(L.x, L.y, L.z);
        const Rgba skin = lit({ 18, 28, 30, 255 }, fmaxf(lum, 0.15f));
        for (int i = 0; i < 5; i++) {
            const float back = 0.22f * i, wave = 0.10f * (float)i / 4.0f * sinf(L.swim - i * 0.9f);
            const Vec3 p = add(Vec3{ L.x, L.y, L.z }, add(scale(fwd, -back), scale(side, wave)));
            put(out, sphere(p, 0.24f - 0.035f * i, skin));
            out.back().sunken = true;
        }
        const float dx = L.x - sim.px, dz = L.z - sim.pz;
        if (L.st == Sim::LState::Grab || dx * dx + dz * dz < 36.0f) {
            for (int e = -1; e <= 1; e += 2) {
                const Vec3 p = add(Vec3{ L.x, L.y + 0.08f, L.z }, add(scale(fwd, 0.21f), scale(side, 0.08f * e)));
                Shape s = billboardWhole(ShapeTex::Particle, p, 0.05f, { 200, 215, 190, 255 });
                s.additive = true;
                s.depthWrite = false;
                put(out, s);
                out.back().sunken = true;
            }
        }
        if (L.st == Sim::LState::Hunt || L.st == Sim::LState::Grab) {
            for (int i = 0; i < 10; i++) {
                const float ang = i * (TAU / 10) + now * 0.7f, r = 0.35f + 0.1f * sinf(now * 3.0f + i);
                const Vec3 p{ L.x + r * cosf(ang), WATER_Y + 0.012f, L.z + r * sinf(ang) };
                Shape s = billboardWhole(ShapeTex::Particle, p, 0.12f, lit({ 90, 105, 105, 255 }, lum));
                s.additive = true;
                s.depthWrite = false;
                put(out, s);
            }
        }
    }
    // A running drain (Sim::updateDrains): 28 bubbles, 6-10 cm, rising from the
    // grate to the surface at 0.8 m/s on a spiral that widens from 0.05 to 0.4 m, and a
    // ring of 14 flecks of foam turning on the surface over it, all additive and
    // writing no depth, faded by how hard it runs. The bubbles
    // under the water are marked sunken, so the Web build draws them first.
    if (sim.level == 2 && sim.drainNear.found && sim.drainNear.run > 0.01f) {
        const Sim::Drain &dr = sim.drainNear;
        const float depth = WATER_Y - dr.floorY, run = dr.run;
        const float lum = propLum(dr.x, WATER_Y - 0.5f, dr.z);
        for (int i = 0; i < 28; i++) {
            const float h = fmodf(now * 0.8f + i * 0.377f * depth, depth);
            const float u = h / depth, r = 0.05f + 0.35f * u, ang = now * 2.6f + i * 2.4f + u * 3.0f;
            const Vec3 p{ dr.x + r * cosf(ang), dr.floorY + h, dr.z + r * sinf(ang) };
            const float size = (0.06f + 0.04f * (float)((i * 7) % 5) / 4.0f) * (0.7f + 0.6f * u);
            Rgba c = lit({ 150, 175, 175, 255 }, lum * run * fminf(h / 0.15f, 1.0f));
            Shape s = billboardWhole(ShapeTex::Particle, p, size, c);
            s.additive = true;
            s.depthWrite = false;
            put(out, s);
            out.back().sunken = true;
        }
        for (int i = 0; i < 14; i++) {
            const float ang = now * 1.8f + i * (TAU / 14), r = 0.45f + 0.25f * (float)(i % 3) / 2.0f;
            const Vec3 p{ dr.x + r * cosf(ang), WATER_Y + 0.012f, dr.z + r * sinf(ang) };
            Shape s = billboardWhole(ShapeTex::Particle, p, 0.16f, lit({ 120, 135, 135, 255 }, lum * run));
            s.additive = true;
            s.depthWrite = false;
            put(out, s);
        }
    }
    if (sim.smilerLevel() && !sim.inMenu) {
        // Moth swarms (Sim::mothSwarmAt, moths.cpp): 44 moths a swarm, each a
        // particle billboard 5 cm tall whose width beats between 35% and 100%
        // of 9 cm at 9-20 Hz, grey-brown lit like a loose object, so they
        // show dark against a lit ceiling, writing no depth. Larger than life:
        // at 4 cm they were 3 px dots at 4 m. Resting, each circles the
        // swarm's centre 0.15-0.7 m out at 1.5-4 rad/s and 0.3 m either side
        // of its height, some up at the tube; out, 0.2-0.8 m out at twice the speed. In a blackout a
        // resting swarm sits still on the ceiling. Within 3 fittings.
        const float ls = LEVEL_RULES[sim.level].ls;
        const int gx0 = (int)floorf(sim.px / ls), gz0 = (int)floorf(sim.pz / ls);
        auto swarm = [&](Vec3 c, int gx, int gz, bool out_, bool settled) {
            const float ceil = c.y + Sim::MOTH_HANG + LIGHT_DROP - 0.012f;
            for (int i = 0; i < 44; i++) {
                const uint32_t h = ih(gx * 47 + i, gz, 0x307E7u);
                const float u1 = (float)(h & 255) / 255.0f, u2 = (float)((h >> 8) & 255) / 255.0f;
                const float u3 = (float)((h >> 16) & 255) / 255.0f, ph = (float)(h >> 24) / 255.0f * TAU;
                Vec3 p;
                float span = 0.09f;
                if (settled) {
                    const float r = 0.1f + 0.5f * u1;
                    p = { c.x + r * cosf(ph), ceil, c.z + r * sinf(ph) };
                    span *= 0.6f;
                } else {
                    const float r = out_ ? 0.2f + 0.6f * u1 : 0.15f + 0.55f * u1;
                    const float w = (1.5f + 2.5f * u2) * (out_ ? 2.0f : 1.0f) * ((i & 1) ? 1.0f : -1.0f);
                    const float a = now * w + ph;
                    const float y = (u3 - 0.5f) * (out_ ? 0.8f : 0.6f) + 0.06f * sinf(now * 7.0f + ph);
                    p = { c.x + r * cosf(a), fminf(c.y + y, ceil - 0.03f), c.z + r * sinf(a) };
                    span *= 0.35f + 0.65f * fabsf(sinf(now * (28.0f + 34.0f * u2) + ph));
                }
                Shape s = billboard(ShapeTex::Particle, 0, 0, 32, 32, p, span, 0.05f,
                                    lit({ 118, 100, 78, 245 }, propLum(p.x, p.y, p.z)));
                s.depthWrite = false;
                put(out, s);
            }
        };
        const bool settled = sim.blackoutCur < 0.5f;
        for (int ox = -3; ox <= 3; ox++) for (int oz = -3; oz <= 3; oz++) {
            Vec3 home;
            const int gx = gx0 + ox, gz = gz0 + oz;
            if (!sim.mothSwarmAt(gx, gz, home)) continue;
            if (sim.moths.mode != Sim::MothMode::Off && sim.moths.gx == gx && sim.moths.gz == gz) continue;
            swarm(home, gx, gz, false, settled);
        }
        if (sim.moths.mode != Sim::MothMode::Off) swarm(sim.moths.pos, sim.moths.gx, sim.moths.gz, true, false);
    }
    // The districts' landmark machines (Sim::landmarks): their moving parts,
    // on the bodies the mesher built (addProp's PROP_LANDMARK), in the same
    // turned frame: local -z is the front. The teleprinter's head steps
    // along its slot ten characters a second and returns; the clock's
    // pendulum beats once a second with its second hand; the fan turns
    // three times a second; the generator's amber beacon sweeps a beam round
    // and its stack puffs smoke. Lamps and the beacon are additive and lit
    // by nothing, so they show in a blackout: the machines have their own
    // power.
    for (const Sim::Landmark &m : sim.landmarks) {
        if ((m.x - sim.px) * (m.x - sim.px) + (m.z - sim.pz) * (m.z - sim.pz) > Sim::LANDMARK_DRAW * Sim::LANDMARK_DRAW) continue;
        const float ca = cosf(m.yaw), sa = sinf(m.yaw);
        auto at = [&](float ox, float y, float oz) {
            return Vec3{ m.x + ox * ca - oz * sa, m.floorY + y, m.z + ox * sa + oz * ca };
        };
        const Vec3 side{ ca, 0, sa };   // local +x
        const float lum = propLum(m.x, m.floorY + 1.0f, m.z);
        auto glow = [&](Vec3 p, float size, Rgba col) {
            Shape g = billboardWhole(ShapeTex::Particle, p, size, col);
            g.additive = true;
            put(out, g);
        };
        switch (m.kind) {
        case District::Offices: {
            // Ten steps a second across 0.56 m, a line every 5.6 s.
            const float line = fmodf(now, 5.6f), step = floorf(fminf(line, 5.0f) * 10.0f) / 50.0f;
            const Vec3 head = at(-0.28f + 0.56f * step, 1.005f, -0.11f);
            put(out, cube(head, 0.045f, 0.03f, 0.045f, lit({ 60, 58, 54, 255 }, lum)));
            glow(at(0.32f, 0.915f, -0.14f), 0.08f, { 120, 255, 150, 200 });
            break;
        }
        case District::Warren: {
            // The pendulum: 0.72 m of brass rod from a pivot behind the hood,
            // swinging 7 degrees each side, at the end of a beat each second.
            const float th = 0.12f * sinf(3.14159265f * now);
            const Vec3 pivot = at(0, 1.33f, -0.192f);
            const Vec3 down = add(scale(side, sinf(th)), Vec3{ 0, -cosf(th), 0 });
            const Vec3 bob = add(pivot, scale(down, 0.72f));
            const Rgba brass = lit({ 196, 160, 80, 255 }, lum);
            const Vec3 nrm{ sa, 0, -ca };   // local -z: out of the dial
            put(out, cylinderEx(pivot, bob, 0.006f, 0.006f, 6, brass));
            put(out, cylinderEx(add(bob, scale(nrm, -0.004f)), add(bob, scale(nrm, 0.004f)), 0.07f, 0.07f, 16, brass));
            // Hands, 3 mm in front of the dial: the second hand ticks.
            const Vec3 dial = at(0, 1.72f, -0.216f);
            auto hand = [&](float turns, float len, float r, Rgba col, float off) {
                const float a = TAU * turns;
                const Vec3 dir = add(scale(side, -sinf(a)), Vec3{ 0, cosf(a), 0 });
                const Vec3 base = add(dial, scale(nrm, off));
                put(out, cylinderEx(base, add(base, scale(dir, len)), r, r * 0.5f, 4, col));
            };
            const Rgba black = lit({ 24, 20, 18, 255 }, lum);
            hand(now / 43200.0f + 0.3f, 0.09f, 0.007f, black, 0.003f);
            hand(now / 3600.0f + 0.6f, 0.14f, 0.005f, black, 0.006f);
            hand(floorf(now) / 60.0f, 0.15f, 0.002f, lit({ 150, 30, 24, 255 }, lum), 0.009f);
            break;
        }
        case District::Corridors: {
            // Six blades 0.40 m long behind the grille, three turns a second.
            const Vec3 hub = at(-0.10f, 0.80f, -0.478f);
            const Rgba blade = lit({ 150, 156, 154, 255 }, lum);
            for (int b = 0; b < 6; b++) {
                const float a = TAU * (b / 6.0f + 3.0f * now);
                const Vec3 dir = add(scale(side, cosf(a)), Vec3{ 0, sinf(a), 0 });
                put(out, cylinderEx(add(hub, scale(dir, 0.05f)), add(hub, scale(dir, 0.40f)), 0.035f, 0.055f, 4, blade));
            }
            put(out, sphere(hub, 0.06f, lit({ 60, 62, 64, 255 }, lum)));
            glow(at(0.56f, 0.835f, -0.49f), 0.07f, { 140, 200, 255, 220 });
            break;
        }
        case District::Hall:
        default: {
            // The beacon: an amber dome, and a beam 1.4 m long turning once
            // every 1.2 s, writing no depth.
            const Vec3 top = at(0.56f, 1.29f, 0);
            put(out, sphere(top, 0.065f, { 255, 170, 40, 255 }));
            const float a = TAU * now / 1.2f;
            Shape beam = cylinderEx(top, add(top, { cosf(a) * 1.4f, 0, sinf(a) * 1.4f }), 0.03f, 0.32f, 12, { 255, 160, 40, 20 });
            beam.depthWrite = false;
            put(out, beam);
            glow(top, 0.30f + 0.10f * fmaxf(0.0f, sinf(a * 2.0f)), { 255, 150, 40, 170 });
            glow(at(0.48f, 0.965f, -0.48f), 0.05f, { 120, 255, 120, 200 });
            glow(at(0.60f, 0.965f, -0.48f), 0.05f, { 255, 80, 50, 200 });
            // Exhaust: four puffs rising 1.2 m over 2 s from the stack, growing
            // and fading.
            for (int p = 0; p < 4; p++) {
                const float u = fmodf(now * 0.5f + p * 0.25f, 1.0f);
                const Vec3 c = add(at(-0.36f, 1.66f, 0.26f), { 0.15f * u, 1.2f * u, 0.05f * u });
                Shape puff = billboardWhole(ShapeTex::Particle, c, 0.12f + 0.4f * u,
                                            lit({ 90, 90, 92, (unsigned char)(120 * (1.0f - u)) }, lum));
                puff.depthWrite = false;
                put(out, puff);
            }
            break;
        }
        }
    }
    if (sim.level == CASINO && !sim.inMenu) {
        // The casino's security cameras (Sim::cams, cameras.cpp): a 3 cm stem
        // from the ceiling, a smoked dome 0.26 m across, and a housing and
        // lens along where it points, tilted 29 degrees down. Powered, a red
        // LED blinks at 1 Hz (steady and brighter while it sees the player)
        // and a red cone 3.5 m long, as wide as CAM_HALF_COS, shows its view,
        // writing no depth. Broken or in a blackout, neither; broken, the
        // housing hangs straight down.
        const bool powered = sim.blackoutCur > 0.5f;
        const bool awake = powered && sim.camClock >= sim.camRestUntil;
        for (const Sim::SecurityCam &cm : sim.cams) {
            const Vec3 p = cm.pos;
            const float pl = propLum(p.x, p.y, p.z);
            const Rgba metal = lit({ 64, 64, 68, 255 }, pl), dome = lit({ 26, 26, 30, 255 }, pl);
            put(out, cylinderEx({ p.x, p.y + Sim::CAM_DROP, p.z }, { p.x, p.y + 0.05f, p.z }, 0.03f, 0.03f, 8, metal));
            put(out, cube({ p.x, p.y + Sim::CAM_DROP - 0.012f, p.z }, 0.14f, 0.024f, 0.14f, metal));
            put(out, sphere(p, 0.13f, dome));
            Vec3 dir = cm.broken ? Vec3{ 0.15f, -1.0f, 0.0f } : Vec3{ cosf(cm.yaw), -0.55f, sinf(cm.yaw) };
            dir = normalize(dir);
            const Vec3 tip = add(p, scale(dir, 0.22f));
            put(out, cylinderEx(add(p, scale(dir, 0.04f)), tip, 0.05f, 0.045f, 10, metal));
            put(out, cylinderEx(tip, add(tip, scale(dir, 0.008f)), 0.032f, 0.032f, 10, { 10, 12, 18, 255 }));
            if (cm.broken || !powered) continue;
            const bool watching = cm.seeing && sim.camWatch > 0;
            const bool blink = fmodf(now, 1.0f) < 0.5f;
            if (watching || blink) {
                Shape led = billboardWhole(ShapeTex::Particle, add(p, { 0, -0.135f, 0 }), watching ? 0.11f : 0.07f,
                                           { 255, 40, 30, (unsigned char)(watching ? 255 : 190) });
                led.additive = true;
                put(out, led);
            }
            if (!awake) continue;
            const float len = 3.5f, wide = len * sqrtf(1.0f - Sim::CAM_HALF_COS * Sim::CAM_HALF_COS) / Sim::CAM_HALF_COS;
            Shape cone = cylinderEx(tip, add(tip, scale(dir, len)), 0.03f, wide, 16,
                                    { 255, 60, 50, (unsigned char)(watching ? 24 : 11) });
            cone.depthWrite = false;
            put(out, cone);
        }
    }
    if (sim.level == 0 && !sim.inMenu) {
        // Level 0's mantraps (Sim::trapAt), within 20 m: rusted iron, so they
        // are lit like any loose object and hard to see in the dark. Open,
        // two half rings of bar (0.20 m) lie flat round a 12 cm pan, with 12
        // teeth standing 4 cm off them, a looped spring out either side, a
        // chain to a stake and a rust stain 0.54 m across under it. Sprung,
        // the half rings stand upright and meet over the pan.
        const int tci = cellOf(sim.px), tck = cellOf(sim.pz);
        for (int ox = -10; ox <= 10; ox++) for (int oz = -10; oz <= 10; oz++) {
            Vec3 p;
            const int a = tci + ox, b = tck + oz;
            if (!sim.trapAt(a, b, p)) continue;
            const bool shut = sim.trapsSprung.count(sim.cellKey(a, b)) != 0;
            const float yaw = (float)(ih(a, b, 0x7A9C3u) & 1023) / 1023.0f * TAU;
            const Vec3 ux{ cosf(yaw), 0, sinf(yaw) }, uz{ -sinf(yaw), 0, cosf(yaw) };
            auto at = [&](float u, float y, float w) { return add(p, add(scale(ux, u), add(Vec3{ 0, y, 0 }, scale(uz, w)))); };
            const float lum = propLum(p.x, p.y + 0.1f, p.z);
            const Rgba iron = lit({ 96, 64, 44, 255 }, lum), steel = lit({ 132, 124, 112, 255 }, lum), dark = lit({ 54, 40, 30, 255 }, lum);
            const float R = 0.20f, bar = 0.012f;
            // A rust stain on the carpet under it, 2 mm thick, then the pan
            // the foot comes down on.
            put(out, cylinderEx(at(0, 0.0f, 0), at(0, 0.002f, 0), 0.27f, 0.27f, 16, lit({ 158, 132, 96, 255 }, lum)));
            put(out, cube(at(0, 0.012f, 0), 0.12f, 0.012f, 0.12f, dark));
            put(out, cylinderEx(at(-0.07f, 0.014f, 0), at(0.07f, 0.014f, 0), 0.012f, 0.012f, 6, iron));   // the trigger bar
            for (int side = -1; side <= 1; side += 2) {   // the spring arms
                put(out, cylinderEx(at(side * 0.06f, 0.016f, 0), at(side * 0.36f, 0.016f, 0.03f), 0.016f, 0.012f, 6, iron));
                put(out, cylinderEx(at(side * 0.06f, 0.016f, 0), at(side * 0.36f, 0.016f, -0.03f), 0.016f, 0.012f, 6, iron));
                put(out, cylinderEx(at(side * 0.36f, 0.016f, -0.04f), at(side * 0.36f, 0.016f, 0.04f), 0.018f, 0.018f, 6, iron));
            }
            for (int half = 0; half < 2; half++) {
                const float sg = half ? 1.0f : -1.0f;
                Vec3 prev{};
                for (int i = 0; i <= 7; i++) {
                    const float th = (float)i / 7.0f * 3.14159265f;
                    // Open: flat, on the floor; shut: upright over the plate,
                    // both halves meeting in the middle.
                    const Vec3 q = shut ? at(R * cosf(th), 0.016f + R * sinf(th) * 0.92f, sg * 0.016f)
                                        : at(R * cosf(th), 0.016f, sg * R * sinf(th));
                    if (i > 0) put(out, cylinderEx(prev, q, bar, bar, 5, iron));
                    if (i > 0 && i < 7) {   // a tooth, pointing in toward the other jaw
                        const Vec3 tip = shut ? at(R * cosf(th) * 0.8f, 0.016f + R * sinf(th) * 0.92f * 0.8f, sg * 0.004f)
                                              : at(R * cosf(th), 0.016f + 0.04f, sg * R * sinf(th) * 0.9f);
                        put(out, cylinderEx(q, tip, 0.008f, 0.0015f, 4, steel));
                    }
                    prev = q;
                }
            }
            for (int i = 0; i < 6; i++) {   // the chain to its stake
                const float u = 0.36f + 0.05f * i, w = 0.03f * sinf(1.3f * i + yaw);
                put(out, cylinderEx(at(u, 0.008f, w), at(u + 0.045f, 0.008f, 0.03f * sinf(1.3f * (i + 1) + yaw)), 0.008f, 0.008f, 4, dark));
            }
            put(out, cylinderEx(at(0.66f, 0.0f, 0.03f * sinf(7.8f + yaw)), at(0.66f, 0.06f, 0.03f * sinf(7.8f + yaw)), 0.018f, 0.012f, 6, iron));
        }
    }
    if (!sim.inMenu) {
        // Notes pinned to walls (Sim::wallNoteAt), within 9 cells: an A5 sheet
        // 2 mm thick standing 3 mm off the wall, a stroke of ink 4 mm tall per
        // word of the note at 2.2 mm a character (55 to a 0.12 m line), 35 mm
        // between lines and up to 1.2 mm off the line by a hash, 1.5 mm proud
        // of the sheet, and a red pin 12 mm across at the top. Lit like any
        // loose object.
        const int nci = cellOf(sim.px), nck = cellOf(sim.pz);
        for (int ox = -9; ox <= 9; ox++) for (int oz = -9; oz <= 9; oz++)
            for (int west = 0; west < 2; west++) {
                Sim::WallNote n;
                if (!sim.wallNoteAt(nci + ox, nck + oz, west != 0, n)) continue;
                const Vec3 nrm = n.normal, side{ nrm.z, 0, -nrm.x };   // side: the reader's right
                auto at = [&](float u, float y, float off) { return add(n.pos, add(scale(side, u), add(Vec3{ 0, y, 0 }, scale(nrm, off)))); };
                auto slab = [&](Vec3 c, float wide, float tall, float thick, Rgba col) {
                    put(out, west ? cube(c, thick, tall, wide, col) : cube(c, wide, tall, thick, col));
                };
                const float lum = wallLum(n.pos.x + nrm.x * 0.3f, n.pos.y, n.pos.z + nrm.z * 0.3f);
                slab(at(0, 0, 0.004f), Sim::NOTE_W, Sim::NOTE_H, 0.002f, lit({ 226, 222, 204, 255 }, lum));
                const Rgba ink = lit({ 52, 56, 84, 255 }, lum);
                for (int ln = 0; ln < 4; ln++) {   // a stroke per word, left to right
                    const char *t = wallNoteLine(sim.level, n.text, ln);
                    const float ch = 0.12f / 55.0f;
                    int w = 0;   // the length of the word ending at t[i]
                    for (int i = 0;; i++) {
                        if (t[i] && t[i] != ' ') { w++; continue; }
                        if (w > 0) {
                            const float u0 = -0.06f + ch * (float)(i - w), len = ch * (float)w;
                            const float dy = 0.0006f * ((float)(ih((uint32_t)i, (uint32_t)ln, (uint32_t)n.text) % 5) - 2.0f);
                            slab(at(u0 + len * 0.5f, 0.06f - 0.035f * ln + dy, 0.0058f), len, 0.004f, 0.0015f, ink);
                        }
                        if (!t[i]) break;
                        w = 0;
                    }
                }
                put(out, sphere(at(0, Sim::NOTE_H * 0.5f - 0.015f, 0.008f), 0.006f, lit({ 190, 40, 36, 255 }, lum)));
            }
    }
    if (!sim.inMenu && sim.levelHasSwitches()) {
        // Light switches (Sim::switchAt), within 9 cells: a cream plate 80 x 120 mm
        // and 8 mm thick, 5 mm off the wall, and a rocker 24 x 46 mm standing 7 mm
        // proud of it, shifted 9 mm up when the lights are on and down when off,
        // with a dark slot showing on the side pressed in. Lit like any loose object.
        const int sci = cellOf(sim.px), sck = cellOf(sim.pz);
        for (int ox = -9; ox <= 9; ox++) for (int oz = -9; oz <= 9; oz++)
            for (int west = 0; west < 2; west++) {
                Sim::LightSwitch sw;
                if (!sim.switchAt(sci + ox, sck + oz, west != 0, sw)) continue;
                const Vec3 nrm = sw.normal;
                auto at = [&](float y, float off) { return add(sw.pos, add(Vec3{ 0, y, 0 }, scale(nrm, off))); };
                auto slab = [&](Vec3 c, float wide, float tall, float thick, Rgba col) {
                    put(out, west ? cube(c, thick, tall, wide, col) : cube(c, wide, tall, thick, col));
                };
                const float lum = wallLum(sw.pos.x + nrm.x * 0.3f, sw.pos.y, sw.pos.z + nrm.z * 0.3f);
                const bool off = sim.switchIsOff(sw);
                slab(at(0, 0.009f), Sim::SWITCH_W, Sim::SWITCH_H, 0.008f, lit({ 228, 222, 200, 255 }, lum));
                slab(at(off ? 0.012f : -0.012f, 0.0135f), 0.020f, 0.018f, 0.001f, lit({ 40, 38, 34, 255 }, lum));
                slab(at(off ? -0.009f : 0.009f, 0.0165f), 0.024f, 0.046f, 0.007f, lit({ 240, 236, 220, 255 }, lum));
            }
    }
    if (sim.mannequin.active && sim.mannequin.storey == sim.world.storey) {
        const auto &m = sim.mannequin;
        Vec3 forward{cosf(m.yaw),0,sinf(m.yaw)}, side{-forward.z,0,forward.x};
        auto at = [&](float x,float y,float z) { return add(m.pos,add(scale(side,x),add(Vec3{0,y,0},scale(forward,z)))); };
        float brightness = propLum(m.pos.x,m.pos.y+1.4f,m.pos.z);
        Rgba ivory = lit({205,194,166,255},brightness), joint = lit({65,58,48,255},brightness);
        auto limb = [&](Vec3 a,Vec3 b,float radius) {
            put(out,cylinderEx(a,b,radius,radius*0.8f,8,ivory));
            put(out,sphere(a,radius*1.12f,joint));
        };
        limb(at(0,0.98f,0),at(0,1.55f,0),0.19f);
        limb(at(0,1.58f,0),at(0,1.83f,0),0.07f);
        Vec3 head = at(m.pose==1 ? 0.09f : -0.035f,1.99f,0.03f);
        put(out,sphere(head,0.18f,ivory));
        for (int sign : {-1,1}) {
            float reach = m.pose==2 ? 0.42f : 0.05f;
            Vec3 shoulder=at(sign*0.24f,1.56f,0), elbow=at(sign*0.37f,m.pose==1 ? 1.55f : 1.18f,reach);
            Vec3 wrist=at(sign*0.30f,m.pose==1 ? 1.91f : 0.81f,reach+0.08f);
            limb(shoulder,elbow,0.07f); limb(elbow,wrist,0.055f);
            put(out,sphere(wrist,0.07f,ivory));
            Vec3 hip=at(sign*0.13f,0.98f,0), knee=at(sign*0.16f,0.52f,sign*0.12f), foot=at(sign*0.17f,0.08f,sign*0.1f);
            limb(hip,knee,0.095f); limb(knee,foot,0.065f);
            put(out,cylinderEx(foot,add(foot,scale(forward,0.22f)),0.07f,0.08f,8,ivory));
        }
    }
    // Broken glass where the Animation broke into a house (Sim::updateSiege):
    // 24 flat shards, 5-12 cm across and 4 mm thick, within 0.9 m of where it
    // stood, placed by a hash of the house, each on the ground under it (on a
    // slope a shard at the centre's height sank into the grass), on the storey
    // it was on.
    for (const Sim::BrokenHouse &b : sim.brokenHouses) {
        if (b.storey != sim.world.storey) continue;
        if (fabsf(b.x - sim.px) > 40.0f || fabsf(b.z - sim.pz) > 40.0f) continue;
        const float lum = propLum(b.x, b.y + 0.3f, b.z);
        for (int s = 0; s < 24; s++) {
            const uint32_t h = (uint32_t)(b.key * 2654435761ULL) ^ ((uint32_t)s * 2246822519u);
            const float ang = (float)(h & 1023) / 1023.0f * TAU, r = 0.9f * sqrtf((float)((h >> 10) & 1023) / 1023.0f);
            const float w = 0.05f + 0.07f * (float)((h >> 20) & 63) / 63.0f;
            const float sx = b.x + r * cosf(ang), sz = b.z + r * sinf(ang);
            const float gy = sim.world.groundAt(sx, sz, b.y + 0.5f);
            const Rgba glass = lit({ 196, 222, 228, 255 }, lum * (0.8f + 0.4f * (float)((h >> 26) & 7) / 7.0f));
            put(out, cube({ sx, gy + 0.004f + 0.002f * (s & 1), sz },
                          w, 0.004f, w * (0.4f + 0.6f * (float)((h >> 5) & 15) / 15.0f), glass));
        }
    }
    // A light just shot out (Sim::lightBursts): 18 pieces of lens fall from it
    // under gravity (9.8 m/s2), each 2-6 cm across with a hashed start within
    // the lens and a sideways speed of 0.2-1.2 m/s, and vanish at the floor,
    // where the mesh's floor glass already lies.
    for (const Sim::LightBurst &b : sim.lightBursts) {
        if (b.storey != sim.world.storey) continue;
        const float lum = propLum(b.pos.x, b.floorY + 1.0f, b.pos.z);
        for (int s = 0; s < 18; s++) {
            const uint32_t h = b.seed ^ ((uint32_t)s * 2246822519u);
            const float t = b.t - 0.02f * (float)(h & 7);   // they let go over 0.14 s
            if (t < 0) continue;
            const float y = b.pos.y - 4.9f * t * t;
            if (y <= b.floorY + 0.01f) continue;
            const float ang = (float)((h >> 3) & 1023) / 1023.0f * TAU, v = 0.2f + (float)((h >> 13) & 255) / 255.0f;
            const float ox = PANEL_HALF * ((float)((h >> 21) & 63) / 63.0f - 0.5f);
            const float oz = PANEL_HALF * ((float)((h >> 27) & 31) / 31.0f - 0.5f);
            const float w = 0.02f + 0.04f * (float)((h >> 9) & 15) / 15.0f;
            const Rgba glass = lit({ 214, 226, 230, 255 }, lum * 1.2f);
            put(out, cube({ b.pos.x + ox + cosf(ang) * v * t, y, b.pos.z + oz + sinf(ang) * v * t },
                          w, 0.004f, w * 0.6f, glass));
        }
    }
    if (sim.wayOpen()) {   // enough doubloons: exits glow green
        float pulse = 0.7f + 0.3f * sinf(now * 3.0f);
        for (int dx = -6; dx <= 6; dx++) for (int dz = -6; dz <= 6; dz++) {
            int i = pci + dx, k = pck + dz;
            float doorX = 0, doorZ = 0;
            if (sim.world.wallNVal(i, k) == WALL_EXIT) { doorX = i * CELL + 1.0f; doorZ = k * CELL; }
            else if (sim.world.wallWVal(i, k) == WALL_EXIT) { doorX = i * CELL; doorZ = k * CELL + 1.0f; }
            else continue;
            Vec3 gp = { doorX, 1.15f, doorZ };
            put(out, sphere(gp, 0.34f, { 150, 255, 170, (unsigned char)(150 * pulse) }));   // bright core
            put(out, sphere(gp, 0.62f, { 90, 255, 120, (unsigned char)(95 * pulse) }));
            put(out, sphere(gp, 1.35f, { 60, 235, 110, (unsigned char)(40 * pulse) }));     // wide halo
        }
    }
    // A called lift (Sim::lift): its call button and the floor indicator over
    // the doors glow (the mesh's lamps are fixed), the indicator pulsing at
    // 2 Hz as the car comes down. Additive, with no depth write.
    if (sim.level == 1 && sim.lift.state == Sim::LiftState::Called) {
        const LiftDoor &d = sim.lift.door;
        const float face = d.pos.z + d.normal.z * 0.05f, pulse = 0.6f + 0.4f * sinf(now * TAU * 2.0f);
        Shape button = billboardWhole(ShapeTex::Particle, { d.x0 + 1.91f, d.pos.y + 1.15f, face }, 0.16f, { 255, 236, 180, 255 });
        Shape lamp = billboardWhole(ShapeTex::Particle, { d.x0 + 1.0f, d.pos.y + 2.61f, face }, 0.45f,
                                    { (unsigned char)(255 * pulse), (unsigned char)(140 * pulse), (unsigned char)(50 * pulse), 255 });
        button.additive = lamp.additive = true;
        button.depthWrite = lamp.depthWrite = false;
        put(out, button);
        put(out, lamp);
    }
    for (const FlareProj &f : sim.litFlares) {   // each flare: core, orange halo, and the stick
        if (!f.active) continue;
        // its own intensity, not the point light's, which belongs to the
        // dominant flare only
        float glow = flareGlow(f, flick);
        Vec3 fp = { f.x, f.y + 0.05f, f.z };
        put(out, cylinder({ f.x, f.y - 0.03f, f.z }, 0.018f, 0.022f, 0.09f, 8, { 130, 30, 22, 255 }));
        put(out, sphere(fp, 0.035f + 0.012f * flick, { 255, 240, 208, 255 }));
        put(out, sphere(fp, 0.13f, { 255, 120, 40, (unsigned char)(90 * glow) }));
        put(out, sphere(fp, 0.30f, { 255, 70, 20, (unsigned char)(28 * glow) }));
    }
    if (ActorSprite sp; hunterSprite(sim, sp)) {
        const LevelCfg &c = LEVELS[sim.level];
        float ambLum = (c.amb.x + c.amb.y + c.amb.z) / 3.0f * light.ambScale;
        float lum = lightAtCPU(sp.litAt.x, sp.litAt.y, sp.litAt.z, sim.blackoutCur,
                               c.ls, c.wallH - LIGHT_DROP, c.dead, c.lightMul, ambLum,
                               sim.ent.x, sim.ent.z, sim.entDarkCur, c.vary);   // the light at his position, dimmed by entDarkCur
        if (sim.flashCur > 0.05f) {   // lit by the flashlight
            float vx2 = sim.ent.x - sim.px, vz2 = sim.ent.z - sim.pz;
            float d2 = vx2 * vx2 + vz2 * vz2 + 1e-4f, dl = sqrtf(d2);
            float cone = powf(fmaxf((vx2 * sim.fwd.x + vz2 * sim.fwd.z) / dl, 0.0f), 26.0f);
            lum = clampf(lum + sim.flashCur * cone * 7.5f / (1.0f + 0.10f * d2), 0.0f, 1.0f);
        }
        if (flareInt > 0.01f) {   // lit by the flare or muzzle flash
            float fvx = sim.ent.x - flarePos.x, fvz = sim.ent.z - flarePos.z;
            lum = clampf(lum + flareInt * 3.0f / (1.0f + 0.30f * (fvx * fvx + fvz * fvz)), 0.0f, 1.0f);
        }
        lum = clampf(lum, 0.0f, 1.0f);
        float fogf = expf(-sim.entDist * c.fogDen);
        unsigned char lum8 = cl8(40 + 215 * lum);
        unsigned char al = cl8(255 * clampf(fogf * 1.6f, 0, 1) * sp.fade);
        ShapeTex t = sp.sheet == SpriteSheet::Partygoer ? ShapeTex::Partygoer
                   : sp.sheet == SpriteSheet::Clark ? ShapeTex::Clark
                   : sp.sheet == SpriteSheet::Animation ? ShapeTex::Animation : ShapeTex::Smiler;
        spriteDraw(out, t, sp, sp.frame0, { lum8, lum8, lum8, cl8(al * (1.0f - sp.blend)) });
        spriteDraw(out, t, sp, sp.frame1, { lum8, lum8, lum8, cl8(al * sp.blend) });
        if (sp.glow) {   // the Smiler's eyes and grin are drawn unlit
            unsigned char ga = cl8(255 * clampf(fogf * 2.2f, 0, 1) * sp.fade);
            spriteDraw(out, ShapeTex::SmilerGlow, sp, sp.frame0, { 255, 255, 255, cl8(ga * (1.0f - sp.blend)) });
            spriteDraw(out, ShapeTex::SmilerGlow, sp, sp.frame1, { 255, 255, 255, cl8(ga * sp.blend) });
        }
    }
    for (const Sim::CeilingTile &t : sim.tiles) {
        // Level 0's falling ceiling tiles (Sim::updateTiles). Creaking, the
        // board sags up to 4 cm under the ceiling and dust falls from its
        // edges; once it has dropped, its bay is a dark hole and the board
        // lies on the floor in two pieces.
        if (t.storey != sim.world.storey) continue;
        if (fabsf(t.x - sim.px) > 30.0f || fabsf(t.z - sim.pz) > 30.0f) continue;
        const float bw = Sim::TILE_BOARD - 0.04f;
        const Rgba board = { 196, 188, 160, 255 };
        if (t.st == Sim::TileState::Creak) {
            const float k = 1.0f - t.t / Sim::TILE_CREAK;
            const float sag = 0.04f * k;
            put(out, cube({ t.x, t.ceil - 0.012f - sag, t.z }, bw, 0.018f, bw, lit(board, propLum(t.x, t.ceil - 0.2f, t.z))));
            for (int i = 0; i < 6; i++) {
                const float ph = fmodf(now * 0.9f + i * 0.37f, 1.0f);
                const float ox = (i & 1 ? 0.5f : -0.5f) * bw * (0.4f + 0.12f * i), oz = (i & 2 ? 0.5f : -0.5f) * bw * (0.9f - 0.1f * i);
                const Vec3 p{ t.x + ox, t.ceil - 0.05f - ph * 1.6f, t.z + oz };
                put(out, billboardWhole(ShapeTex::Particle, p, 0.03f + 0.02f * ph,
                                        { 200, 192, 170, cl8(170 * k * (1.0f - ph)) }));
            }
            continue;
        }
        put(out, cube({ t.x, t.ceil - 0.005f, t.z }, bw + 0.02f, 0.006f, bw + 0.02f, { 10, 9, 8, 255 }));   // the hole
        const Rgba lb = lit(board, propLum(t.x, t.y + 0.3f, t.z));
        if (t.st == Sim::TileState::Falling) {
            put(out, cube({ t.x, t.y + 0.01f, t.z }, bw, 0.018f, bw, lb));
            continue;
        }
        put(out, cube({ t.x - bw * 0.22f, t.y + 0.012f, t.z + 0.03f }, bw * 0.52f, 0.018f, bw * 0.95f, lb));
        put(out, cube({ t.x + bw * 0.30f, t.y + 0.009f, t.z - 0.05f }, bw * 0.42f, 0.014f, bw * 0.80f, lb));
    }
    if (sim.clarkLevel() && sim.ent.st != EState::Hidden) {   // Clark's flintlock: the glint of the aim, the flash, the smoke
        const Sim::Flintlock &g = sim.pistol;
        if (g.aiming) {
            float pulse = 0.5f + 0.5f * sinf(now * 9.0f);
            Shape glint = billboardWhole(ShapeTex::Particle, sim.pistolMuzzle(), 0.06f + 0.05f * pulse, { 255, 214, 150, cl8(150 + 90 * pulse) });
            glint.additive = true;
            put(out, glint);
        }
        if (g.flashT > 0) {
            float life = g.flashT / Sim::PISTOL_FLASH;
            Shape outer = billboardWhole(ShapeTex::Particle, g.muzzle, 0.55f * life, { 255, 175, 70, 230 });
            Shape core = billboardWhole(ShapeTex::Particle, g.muzzle, 0.2f * life, { 255, 245, 190, 255 });
            outer.additive = core.additive = true;
            put(out, outer);
            put(out, core);
        }
        if (g.smokeT > 0) {   // black powder: a grey cloud that rises and spreads
            float age = 1.0f - g.smokeT / Sim::PISTOL_SMOKE;
            for (int i = 0; i < 4; ++i) {
                Vec3 puff = add(g.muzzle, { 0.05f * (float)(i - 1), age * 0.5f + i * 0.06f, 0.05f * (float)((i * 3) % 4 - 1) });
                put(out, billboardWhole(ShapeTex::Particle, puff, 0.25f + age * 0.6f + i * 0.06f,
                                        { 214, 210, 200, cl8((1.0f - age) * (190 - i * 30)) }));
            }
        }
    }
    if (sim.lanternLit()) {
        // Clark's lantern: a dark iron frame round a glass chimney, with the
        // flame's glow additive over it, swinging a little as he walks.
        Vec3 lp = sim.lanternPos();
        const float swing = 0.03f * sinf(sim.ent.gait * TAU * 0.5f);
        lp.x += swing; lp.z += swing * 0.5f;
        const Rgba iron = lit({ 40, 36, 32, 255 }, 0.9f);
        put(out, cylinderEx({ lp.x, lp.y + 0.09f, lp.z }, { lp.x, lp.y + 0.20f, lp.z }, 0.006f, 0.006f, 4, iron));   // the bail
        put(out, cube({ lp.x, lp.y + 0.085f, lp.z }, 0.11f, 0.02f, 0.11f, iron));   // the cap
        put(out, cube({ lp.x, lp.y - 0.085f, lp.z }, 0.12f, 0.02f, 0.12f, iron));   // the base
        put(out, cylinder({ lp.x, lp.y - 0.075f, lp.z }, 0.045f, 0.045f, 0.15f, 8, { 255, 214, 150, 200 }));   // the glass, lit from inside
        const float waver = 0.9f + 0.1f * sinf(now * 9.1f) * sinf(now * 3.7f + 0.6f);
        Shape glow = billboardWhole(ShapeTex::Particle, lp, 0.42f * waver, { 255, 170, 80, 150 });
        Shape flame = billboardWhole(ShapeTex::Particle, lp, 0.10f, { 255, 236, 180, 255 });
        glow.additive = flame.additive = true;
        put(out, glow);
        put(out, flame);
    }
    if (ActorSprite sp; phantomSprite(sim, sp)) {   // lit as the hunter is, with no dark area of its own
        const LevelCfg &c = LEVELS[sim.level];
        float ambLum = (c.amb.x + c.amb.y + c.amb.z) / 3.0f * light.ambScale;
        float lum = lightAtCPU(sp.litAt.x, sp.litAt.y, sp.litAt.z, sim.blackoutCur,
                               c.ls, c.wallH - LIGHT_DROP, c.dead, c.lightMul, ambLum, 0, 0, 0, c.vary);
        float px2 = sp.litAt.x - sim.px, pz2 = sp.litAt.z - sim.pz, pd = sqrtf(px2 * px2 + pz2 * pz2) + 1e-4f;
        if (sim.flashCur > 0.05f) {
            float cone = powf(fmaxf((px2 * sim.fwd.x + pz2 * sim.fwd.z) / pd, 0.0f), 26.0f);
            lum = clampf(lum + sim.flashCur * cone * 7.5f / (1.0f + 0.10f * pd * pd), 0.0f, 1.0f);
        }
        const float fogf = expf(-pd * c.fogDen);
        unsigned char l8 = cl8(40 + 215 * lum);
        unsigned char al = cl8(255 * clampf(fogf * 1.6f, 0, 1) * sp.fade);
        ShapeTex t = sp.sheet == SpriteSheet::Partygoer ? ShapeTex::Partygoer
                   : sp.sheet == SpriteSheet::Clark ? ShapeTex::Clark
                   : sp.sheet == SpriteSheet::Animation ? ShapeTex::Animation : ShapeTex::Smiler;
        spriteDraw(out, t, sp, sp.frame0, { l8, l8, l8, al });
        if (sp.glow)
            spriteDraw(out, ShapeTex::SmilerGlow, sp, sp.frame0,
                       { 255, 255, 255, cl8(255 * clampf(fogf * 2.2f, 0, 1) * sp.fade) });
    }
    if (sim.level == THEATER) {
        // The audience: one seat in five of the nearest auditorium's rows,
        // tipped-up seats left empty, has a dark seated figure facing the
        // screen. In a dark shot (FILM_DARK) the heads turn to the player over
        // 0.6 s and two pale eyes show, as Sim::updateAudience shushes a
        // player standing then. Figures within AUDIENCE_DRAW_M are drawn.
        constexpr float AUDIENCE_DRAW_M = 16.0f;
        const int acx = fdiv(cellOf(sim.px), CCELLS), acz = fdiv(cellOf(sim.pz), CCELLS);
        std::vector<Auditorium> auds = sim.world.auditoriums(acx, acz);
        if (const Auditorium *a = nearestAuditorium(auds, sim.px, sim.pz)) {
            static struct { int cx = 1 << 30, cz = 0, storey = 0, visit = -1; uint32_t seed = 0; std::vector<PropPlacement> seats; } rows;
            if (rows.cx != a->cx || rows.cz != a->cz || rows.storey != sim.world.storey ||
                rows.visit != (int)sim.world.visit || rows.seed != sim.world.seed) {
                rows.cx = a->cx; rows.cz = a->cz; rows.storey = sim.world.storey;
                rows.visit = (int)sim.world.visit; rows.seed = sim.world.seed;
                rows.seats.clear();
                for (const PropPlacement &pp : chunkLayout(sim.world, a->cx, a->cz).props)
                    if (pp.kind == PROP_SEATS) rows.seats.push_back(pp);
            }
            const FilmShot shot = filmShot(a->seed, now);
            const bool dark = shot.level <= FILM_DARK && sim.blackoutCur > 0.5f;
            float look = dark ? clampf(shot.into / 0.6f, 0.0f, 1.0f) : 0.0f;
            look = look * look * (3.0f - 2.0f * look);
            for (const PropPlacement &pp : rows.seats) {
                if (fabsf(pp.x - sim.px) > AUDIENCE_DRAW_M || fabsf(pp.z - sim.pz) > AUDIENCE_DRAW_M) continue;
                const float ca = cosf(pp.yaw), sa = sinf(pp.yaw);
                const Vec3 face{ sa, 0, -ca };   // local -z: toward the screen
                for (int seat = 0; seat < 4; seat++) {
                    if ((pp.hash >> (seat * 3)) % 7 == 0 || (pp.hash >> (13 + seat * 4)) % 5 != 0) continue;
                    const float ox = -0.75f + seat * 0.5f, oz = 0.46f;
                    const float fx = pp.x + ox * ca - oz * sa, fz = pp.z + ox * sa + oz * ca, ey = pp.floorY;
                    const float pl = propLum(fx, ey + 1.0f, fz);
                    const bool across = (pp.turn & 1) != 0;
                    put(out, cube({ fx, ey + 0.80f, fz }, across ? 0.22f : 0.40f, 0.50f, across ? 0.40f : 0.22f,
                                  lit({ 22, 20, 22, 255 }, pl)));
                    const Vec3 head{ fx, ey + 1.17f, fz };
                    put(out, sphere(head, 0.10f, lit({ 30, 27, 27, 255 }, pl)));
                    if (look <= 0.05f) continue;
                    Vec3 to{ sim.px - fx, 0, sim.pz - fz };
                    const float tl = sqrtf(to.x * to.x + to.z * to.z);
                    if (tl < 0.01f) continue;
                    to = scale(to, 1.0f / tl);
                    Vec3 dir = normalize(add(scale(face, 1.0f - look), scale(to, look)));
                    const Vec3 side{ -dir.z, 0, dir.x };
                    const Rgba eye{ 214, 208, 190, cl8(255 * look) };
                    for (float sd : { -1.0f, 1.0f })
                        put(out, sphere(add(head, add(scale(dir, 0.088f), add(scale(side, sd * 0.036f), Vec3{ 0, 0.02f, 0 }))),
                                        0.014f, eye));
                }
            }
        }
    }
    if (ActorSprite sp; usherSprite(sim, sp)) {
        const LevelCfg &c = LEVELS[sim.level];
        float ambLum = (c.amb.x + c.amb.y + c.amb.z) / 3.0f * light.ambScale;
        float lum = lightAtCPU(sp.litAt.x, sp.litAt.y, sp.litAt.z, sim.blackoutCur,
                               c.ls, c.wallH - LIGHT_DROP, c.dead, c.lightMul, ambLum, 0, 0, 0, c.vary);
        float ux = sp.litAt.x - sim.px, uz = sp.litAt.z - sim.pz, ud = sqrtf(ux * ux + uz * uz) + 1e-4f;
        if (sim.flashCur > 0.05f) {
            float cone = powf(fmaxf((ux * sim.fwd.x + uz * sim.fwd.z) / ud, 0.0f), 26.0f);
            lum = clampf(lum + sim.flashCur * cone * 7.5f / (1.0f + 0.10f * ud * ud), 0.0f, 1.0f);
        }
        if (flareInt > 0.01f) {
            float fx = sp.litAt.x - flarePos.x, fz = sp.litAt.z - flarePos.z;
            lum = clampf(lum + flareInt * 3.0f / (1.0f + 0.30f * (fx * fx + fz * fz)), 0.0f, 1.0f);
        }
        // Its own torch lights its front a little, so it shows in a dark auditorium.
        lum = clampf(lum + (sp.row == ENT_ROW_FACE ? 0.22f : 0.08f), 0.0f, 1.0f);
        const float fogf = expf(-ud * c.fogDen);
        unsigned char l8 = cl8(40 + 215 * lum);
        unsigned char al = cl8(255 * clampf(fogf * 1.6f, 0, 1) * sp.fade);
        spriteDraw(out, ShapeTex::Usher, sp, sp.frame0, { l8, l8, l8, cl8(al * (1.0f - sp.blend)) });
        spriteDraw(out, ShapeTex::Usher, sp, sp.frame1, { l8, l8, l8, cl8(al * sp.blend) });
        Vec3 torch, dir;
        if (usherTorch(sim, torch, dir)) {
            // The lens, then the beam through the haze: a cone USHER_BEAM_M long
            // and USHER_BEAM_HALF wide, as the sim sees with it. Brighter when
            // it has found the player.
            bool spot = sim.usher.st == UState::Spot;
            const float len = Sim::USHER_BEAM_M * 0.75f;
            Shape lens = billboardWhole(ShapeTex::Particle, torch, 0.20f, { 255, 238, 196, cl8(230 * fminf(1.0f, fogf * 2.0f)) });
            lens.additive = true;
            put(out, lens);
            Shape beam = cylinderEx(torch, add(torch, scale(dir, len)), 0.05f, len * tanf(Sim::USHER_BEAM_HALF), 16,
                                    { 255, 228, 176, cl8((spot ? 20 : 10) * fogf + 3) });
            beam.depthWrite = false;
            put(out, beam);
        }
    }
    if (sim.parrot.st != Sim::PState::Gone) {
        // Clark's parrot (Sim::parrot), a scarlet macaw from shapes: a red body
        // and head, a white face, a dark hooked beak, a red tail tipped blue,
        // and wings of a yellow inner half and a blue outer half beating at
        // sim.parrot.flap. Folded on the floor while it pecks; limp as it falls.
        const Sim::Parrot &pr = sim.parrot;
        const Vec3 c{ pr.x, pr.y, pr.z };
        const Vec3 f{ cosf(pr.yaw), 0, sinf(pr.yaw) }, sd{ -f.z, 0, f.x }, up{ 0, 1, 0 };
        auto at = [&](float fw, float sw, float uw) { return add(c, add(scale(f, fw), add(scale(sd, sw), scale(up, uw)))); };
        const float pl = propLum(pr.x, pr.y, pr.z);
        const Rgba red = lit({ 196, 30, 34, 255 }, pl), blue = lit({ 36, 78, 196, 255 }, pl);
        const Rgba yellow = lit({ 232, 188, 40, 255 }, pl), face = lit({ 236, 230, 222, 255 }, pl);
        const Rgba beak = lit({ 52, 46, 40, 255 }, pl), eye = { 14, 12, 10, 255 };
        put(out, sphere(c, 0.085f, red));
        put(out, sphere(at(-0.06f, 0, -0.02f), 0.07f, red));
        const Vec3 head = at(0.10f, 0, 0.07f);
        put(out, sphere(head, 0.065f, red));
        put(out, sphere(add(head, add(scale(f, 0.03f), scale(up, -0.005f))), 0.04f, face));
        for (float side : { -1.0f, 1.0f })
            put(out, sphere(add(head, add(scale(f, 0.045f), add(scale(sd, side * 0.038f), scale(up, 0.015f)))), 0.012f, eye));
        put(out, cylinderEx(add(head, add(scale(f, 0.055f), scale(up, -0.01f))),
                            add(head, add(scale(f, 0.115f), scale(up, -0.045f))), 0.028f, 0.004f, 6, beak));
        put(out, cylinderEx(at(-0.07f, 0, 0), at(-0.27f, 0, -0.08f), 0.04f, 0.022f, 6, red));
        put(out, cylinderEx(at(-0.27f, 0, -0.08f), at(-0.42f, 0, -0.13f), 0.022f, 0.008f, 6, blue));
        const bool onFloor = pr.st == Sim::PState::Peck && pr.y < 1.0f;
        const float beat = pr.st == Sim::PState::Down ? -0.5f : onFloor ? -1.25f + 0.08f * sinf(pr.flap) : 0.9f * sinf(pr.flap);
        for (float side : { -1.0f, 1.0f }) {
            const Vec3 root = at(-0.01f, side * 0.06f, 0.03f);
            const float reach = onFloor ? 0.16f : 0.30f;
            const Vec3 tip = at(onFloor ? -0.16f : -0.05f, side * reach * cosf(beat), 0.03f + reach * sinf(beat));
            const Vec3 mid = scale(add(root, tip), 0.5f);
            put(out, cylinderEx(root, mid, 0.05f, 0.036f, 6, yellow));
            put(out, cylinderEx(mid, tip, 0.036f, 0.012f, 6, blue));
        }
    }
    for (const Sim::Feather &fe : sim.parrot.feathers) {   // feathers from a shot parrot
        if (fe.life <= 0) continue;
        const Rgba cols[3] = { { 196, 30, 34, 255 }, { 36, 78, 196, 255 }, { 232, 188, 40, 255 } };
        Rgba col = lit(cols[(&fe - sim.parrot.feathers) % 3], propLum(fe.pos.x, fe.pos.y, fe.pos.z));
        col.a = cl8(255 * clampf(fe.life / 0.8f, 0.0f, 1.0f));
        put(out, cube(fe.pos, 0.03f, 0.006f, 0.055f, col));
    }
    for (const Sim::Bullet &b : sim.bullets) {
        Vec3 tail = sub(b.pos, scale(b.direction, fminf(1.2f, dist(b.pos, b.tail))));
        put(out, cylinderEx(tail, b.pos, 0.006f, 0.009f, 5, { 255, 211, 126, 220 }));
        put(out, sphere(b.pos, 0.012f, { 255, 237, 187, 255 }));
    }
    if (sim.level == 1) {
        // Level 1's ground mist (the wiki's "low-hanging fog"): wide, faint
        // billboards on the floor, drifting slowly. One per floor cell with a
        // hashed offset, lit by the room light at its position. No depth
        // writes, or each bank would cut a hole in the one behind it; faded out
        // near the player.
        int mci = cellOf(sim.px), mck = cellOf(sim.pz);
        for (int dx = -11; dx <= 11; dx++) for (int dz = -11; dz <= 11; dz++) {
            int a = mci + dx, b = mck + dz;
            uint32_t h = ih(a, b, 0xF06u);
            if ((h & 3) == 0 || sim.world.pillarAt(a, b)) continue;         // three cells in four
            float mxp = a * CELL + 1.0f + (((h >> 4) & 255) / 255.0f - 0.5f) * 1.2f + sinf(now * 0.07f + (h & 63)) * 0.35f;
            float mzp = b * CELL + 1.0f + (((h >> 12) & 255) / 255.0f - 0.5f) * 1.2f + cosf(now * 0.05f + (h & 31)) * 0.35f;
            float ddx = mxp - sim.px, ddz = mzp - sim.pz, d = sqrtf(ddx * ddx + ddz * ddz);
            if (d > 22.0f || d < 1.2f) continue;
            float fade = clampf((d - 1.2f) / 2.5f, 0.0f, 1.0f) * clampf((22.0f - d) / 6.0f, 0.0f, 1.0f);
            float gy = sim.world.floorY(a, b);
            float my = gy + 0.26f + ((h >> 20) & 7) * 0.03f;
            float lum = propLum(mxp, my, mzp);
            float breathe = 0.75f + 0.25f * sinf(now * 0.3f + (h >> 24));
            Rgba mc = { cl8(170 * lum), cl8(178 * lum), cl8(168 * lum), cl8(78 * fade * breathe) };
            float w = 3.0f + ((h >> 26) & 3) * 0.5f;
            Shape s = billboard(ShapeTex::Particle, 0, 0, 32, 32, { mxp, my, mzp }, w, w * 0.30f, mc);
            s.depthWrite = false;
            put(out, s);
        }
    }
    if (sim.level == CASINO && (sim.cards.active || sim.cards.showT > 0)) {   // blackjack: the hand's cards on the felt
        const Sim::CardHand &c = sim.cards;
        const float cx = c.a * CELL + 1.0f, cz = c.b * CELL + 1.0f;
        float ux = sim.px - cx, uz = sim.pz - cz;
        const float ul = sqrtf(ux * ux + uz * uz);
        if (ul > 0.01f) { ux /= ul; uz /= ul; } else { ux = 0; uz = -1; }
        const float rx = -uz, rz = ux;
        const float top = sim.world.floorY(c.a, c.b) + PROP_SHAPES[PROP_CARD_TABLE].top + 0.002f;
        const float lum = propLum(cx, top, cz);
        // A card is 63 x 88 mm, its long side toward the player; a cube is
        // axis-aligned, so the long side goes on the axis nearer that line.
        const bool longX = fabsf(ux) > fabsf(uz);
        auto card = [&](int i, int n, float along, bool faceUp) {
            const float off = (i - (n - 1) * 0.5f) * 0.075f;
            const Vec3 p = { cx + ux * along + rx * off, top, cz + uz * along + rz * off };
            const Rgba col = faceUp ? Rgba{ cl8(236 * lum), cl8(234 * lum), cl8(226 * lum), 255 }
                                    : Rgba{ cl8(128 * lum), cl8(28 * lum), cl8(34 * lum), 255 };
            put(out, cube(p, longX ? 0.088f : 0.063f, 0.003f, longX ? 0.063f : 0.088f, col));
        };
        for (int i = 0; i < c.nYou; i++) card(i, c.nYou, 0.26f, true);
        for (int i = 0; i < c.nDealer; i++) card(i, c.nDealer, -0.26f, i != 1 || c.revealed);
    }
    if (sim.level == CASINO && (sim.poker.active || sim.poker.showT > 0)) {   // three card poker: both hands on the felt
        const Sim::PokerHand &c = sim.poker;
        const float cx = c.a * CELL + 1.0f, cz = c.b * CELL + 1.0f;
        float ux = sim.px - cx, uz = sim.pz - cz;
        const float ul = sqrtf(ux * ux + uz * uz);
        if (ul > 0.01f) { ux /= ul; uz /= ul; } else { ux = 0; uz = -1; }
        const float rx = -uz, rz = ux;
        const float top = sim.world.floorY(c.a, c.b) + PROP_SHAPES[PROP_CARD_TABLE].top + 0.002f;
        const float lum = propLum(cx, top, cz);
        const bool longX = fabsf(ux) > fabsf(uz);
        // As blackjack's, with a pip in the suit's colour on a card face up
        // (hearts and diamonds red, spades and clubs black), standing 1 mm
        // proud of the card.
        auto card = [&](int i, uint8_t v, float along, bool faceUp) {
            const float off = (i - 1) * 0.075f;
            const Vec3 p = { cx + ux * along + rx * off, top, cz + uz * along + rz * off };
            const Rgba col = faceUp ? Rgba{ cl8(236 * lum), cl8(234 * lum), cl8(226 * lum), 255 }
                                    : Rgba{ cl8(128 * lum), cl8(28 * lum), cl8(34 * lum), 255 };
            put(out, cube(p, longX ? 0.088f : 0.063f, 0.003f, longX ? 0.063f : 0.088f, col));
            if (!faceUp) return;
            const int suit = v / 13;
            const Rgba pip = suit == 1 || suit == 2 ? Rgba{ cl8(170 * lum), cl8(26 * lum), cl8(30 * lum), 255 }
                                                    : Rgba{ cl8(24 * lum), cl8(24 * lum), cl8(26 * lum), 255 };
            put(out, cube({ p.x, p.y + 0.002f, p.z }, 0.018f, 0.001f, 0.018f, pip));
        };
        for (int i = 0; i < 3; i++) card(i, c.you[i], 0.26f, true);
        for (int i = 0; i < 3; i++) card(i, c.dealer[i], -0.26f, c.revealed);
    }
    if (sim.level == CASINO) {   // roulette wheels (World::tableGame) within 12 m, the one being spun turning
        // A wooden bowl 0.68 m across on the felt, the rotor in it, 37 pockets
        // in Sim::ROULETTE_ORDER round a 0.23 m ring (green zero, red and
        // black), a brass turret, and while a spin runs or its result shows,
        // the ball. The rotor turns at 4 rad/s falling to rest at
        // ROULETTE_SPIN; the ball runs the other way round the rim at 0.31 m
        // and is at its pocket's angle when it drops, from 5.2 s, bouncing in
        // to 0.23 m by 6.3 s, as Sfx::RouletteSpin times its rattle.
        // wci, ox and the like: pci, dx and dz are this function's already
        // (-Wshadow).
        const int wci = cellOf(sim.px), wck = cellOf(sim.pz);
        const Sim::RouletteSpin &w = sim.wheel;
        const float T = Sim::ROULETTE_SPIN;
        for (int ox = -6; ox <= 6; ox++) for (int oz = -6; oz <= 6; oz++) {
            const int a = wci + ox, b = wck + oz;
            if (sim.world.tableGame(a, b) != TableGame::Roulette) continue;
            const float cx = a * CELL + 1.0f, cz = b * CELL + 1.0f;
            const float top = sim.world.floorY(a, b) + PROP_SHAPES[PROP_CARD_TABLE].top;
            const float lum = propLum(cx, top + 0.1f, cz);
            // The last table spun keeps its rotor where it stopped; the ball
            // shows while the spin runs and its result is on the HUD.
            const bool last = w.result >= 0 && w.a == a && w.b == b;
            const bool mine = last && (w.spinning || w.showT > 0);
            const float t = last ? (w.spinning ? w.t : T) : 0.0f;
            const float rotor = 4.0f * (t - t * t / (2.0f * T));
            put(out, cylinder({ cx, top, cz }, 0.34f, 0.34f, 0.05f, 24, lit({ 70, 42, 26, 255 }, lum)));
            put(out, cylinder({ cx, top + 0.05f, cz }, 0.27f, 0.27f, 0.008f, 24, lit({ 44, 32, 26, 255 }, lum)));
            int resultIdx = 0;
            for (int i = 0; i < 37; i++) {
                const int num = Sim::ROULETTE_ORDER[i];
                if (mine && num == w.result) resultIdx = i;
                const float ang = rotor + i * (TAU / 37.0f);
                const Rgba col = num == 0 ? Rgba{ 22, 112, 52, 255 } : Sim::rouletteRed(num) ? Rgba{ 168, 26, 26, 255 } : Rgba{ 22, 22, 24, 255 };
                put(out, cube({ cx + 0.23f * cosf(ang), top + 0.061f, cz + 0.23f * sinf(ang) }, 0.034f, 0.006f, 0.034f, lit(col, lum)));
            }
            put(out, cylinder({ cx, top + 0.058f, cz }, 0.035f, 0.045f, 0.05f, 12, lit({ 196, 156, 74, 255 }, lum)));
            if (!mine) continue;
            const float pocket = rotor + resultIdx * (TAU / 37.0f);
            const float rel = -TAU * 7.0f * (1.0f - fminf(t / 6.3f, 1.0f)) * (1.0f - fminf(t / 6.3f, 1.0f));
            const float drop = clampf((t - 5.2f) / 1.1f, 0.0f, 1.0f);
            const float radius = 0.31f + (0.23f - 0.31f) * drop;
            const float hop = drop > 0.0f && drop < 1.0f ? 0.012f * fabsf(sinf(drop * 18.0f)) * (1.0f - drop) : 0.0f;
            const float ang = pocket + rel;
            put(out, sphere({ cx + radius * cosf(ang), top + 0.075f + hop, cz + radius * sinf(ang) }, 0.012f, lit({ 240, 238, 232, 255 }, lum)));
        }
    }
    for (const Sim::BulletImpact &impact : sim.bulletImpacts) {
        float age = 0.24f - impact.life;
        Rgba color = impact.body ? Rgba{ 125, 32, 24, 190 } : Rgba{ 211, 188, 144, 190 };
        color.a = cl8(190 * impact.life / 0.24f);
        put(out, billboardWhole(ShapeTex::Particle, impact.pos, 0.06f + age * 0.7f, color));
        for (int i = 0; i < 5; ++i) {
            Vec3 spread{ cosf(i * 2.4f) * 0.7f, sinf(i * 3.7f) * 0.7f, sinf(i * 2.4f) * 0.7f };
            Vec3 p = add(impact.pos, scale(add(impact.normal, spread), age * 1.4f));
            p.y -= age * age * 2;
            put(out, sphere(p, 0.009f, color));
        }
    }
}

// A cigarette between the fingers, low on the right, raised to the mouth
// for the inhale of a drag. It shortens as it burns. Lit, it has an ember
// that flares on the inhale and a thread of smoke; after each breath out
// a cloud drifts away from the eye.
static void cigaretteDraws(const Sim &sim, const SimView &view, float now, std::vector<SceneDraw> &out) {
    const Sim::Smoke &sm = sim.smoke;
    const Vec3 F = view.forward, U = view.up, R = normalize(cross(F, U));
    float raise = 0;   // 0 at rest, 1 at the lips
    if (sm.dragT > 0) {
        float el = Sim::DRAG_TIME - sm.dragT;   // s into the drag
        raise = el < Sim::DRAG_IN ? fminf(1.0f, el / 0.3f) : fmaxf(0.0f, 1.0f - (el - Sim::DRAG_IN) / 0.4f);
        raise = raise * raise * (3 - 2 * raise);
    }
    // A flick of the ash jerks the hand down and back, once.
    const float jolt = sm.flickT > 0 ? sinf((1.0f - sm.flickT / Sim::FLICK_TIME) * 3.14159f) : 0.0f;
    const Vec3 rest = add(view.eye, add(scale(F, 0.24f), add(scale(R, 0.085f), scale(U, -0.085f - 0.012f * jolt))));
    const Vec3 lips = add(view.eye, add(scale(F, 0.07f), scale(U, -0.055f)));
    const Vec3 filterEnd = add(scale(rest, 1 - raise), scale(lips, raise));
    // Away from the hand, a little left and up; pointing out of the mouth when raised.
    const Vec3 dir = normalize(add(scale(F, 0.55f + 0.4f * raise), add(scale(R, -0.65f * (1 - raise)), scale(U, 0.12f - 0.35f * jolt))));
    const bool lit = sm.burnT > 0, butt = sm.buttT > 0;
    const float burnt = lit ? 1.0f - sm.burnT / Sim::SMOKE_TIME : butt ? 1.0f : 0.0f;
    const float filterLen = 0.024f, paperLen = Sim::CIG_PAPER_M * (1.0f - Sim::CIG_BURNS * burnt), r = 0.0042f;
    const Vec3 filterTip = add(filterEnd, scale(dir, filterLen));
    const Vec3 tip = add(filterTip, scale(dir, paperLen));
    put(out, cylinderEx(filterEnd, filterTip, r, r, 8, { 206, 132, 66, 255 }));
    put(out, cylinderEx(filterTip, tip, r, r, 8, { 236, 232, 222, 255 }));
    for (int i = 0; i < 3 && sm.ashFallT < 0.6f && sm.ashFallen > 0.002f; i++) {   // ash that just came off, falling
        const float t = sm.ashFallT, size = 0.004f + sm.ashFallen * (0.25f + 0.15f * i);
        const Vec3 p = add(tip, add(scale(U, -4.9f * t * t - 0.004f * i), scale(R, (i - 1) * 0.006f * t * 4.0f)));
        Shape flake = billboardWhole(ShapeTex::Particle, p, size, { 120, 116, 110, cl8(230 * (1.0f - t / 0.6f)) });
        flake.depthWrite = false;
        put(out, flake);
    }
    if (sm.sparkT > 0) {   // the lighter struck and did not catch
        Shape spark = billboardWhole(ShapeTex::Particle, add(tip, scale(dir, 0.012f)), 0.018f, { 255, 236, 170, 255 });
        spark.additive = true;
        spark.depthWrite = false;
        put(out, spark);
    }
    if (butt) {   // burnt down: the char at the filter, its last glow fading, a thread of smoke
        const float fade = sm.buttT / Sim::BUTT_TIME;
        put(out, cylinderEx(tip, add(tip, scale(dir, 0.0018f)), r, r * 0.9f, 8, { 46, 34, 26, 255 }));
        Shape glow = billboardWhole(ShapeTex::Particle, add(tip, scale(dir, 0.001f)), 0.008f + 0.01f * fade,
                                    { 255, 100, 30, cl8(200 * fade) });
        glow.additive = true;
        glow.depthWrite = false;
        put(out, glow);
        float ph = fmodf(now * 0.5f, 1.0f);
        Shape wisp = billboardWhole(ShapeTex::Particle, add(tip, { 0, ph * 0.1f, 0 }), 0.01f + ph * 0.03f,
                                    { 190, 190, 196, cl8(70 * fade * (1 - ph)) });
        wisp.depthWrite = false;
        put(out, wisp);
        return;
    }
    if (!lit) return;
    const bool inhaling = sm.dragT > Sim::DRAG_TIME - Sim::DRAG_IN;
    // Grey ash from the burning end, drooping as it lengthens; it shades the ember.
    const float ashShare = sm.ash / Sim::ASH_MAX;
    const Vec3 ashDir = normalize(add(dir, scale(U, -0.3f * ashShare)));
    const Vec3 ashEnd = add(tip, scale(ashDir, 0.0038f + sm.ash));
    const Vec3 charEnd = add(tip, scale(ashDir, 0.0018f));   // the charred ring the ember burns in
    put(out, cylinderEx(tip, charEnd, r, r, 8, { 52, 40, 32, 255 }));
    put(out, cylinderEx(charEnd, ashEnd, r, r * 0.92f, 8, { 84, 80, 76, 255 }));
    const float glow = (inhaling ? 1.0f : 0.45f + 0.1f * sinf(now * 7.0f)) * (1.0f - 0.4f * ashShare);
    const Vec3 emberAt = add(tip, scale(ashDir, 0.002f));   // where the paper meets the ash
    Shape ember = billboardWhole(ShapeTex::Particle, emberAt, 0.022f + 0.022f * glow, { 255, 110, 30, cl8(255 * glow) });
    Shape coal = billboardWhole(ShapeTex::Particle, emberAt, 0.008f + 0.006f * glow, { 255, 220, 150, 255 });
    ember.additive = coal.additive = true;
    ember.depthWrite = coal.depthWrite = false;
    put(out, ember);
    put(out, coal);
    for (int i = 0; i < 4; i++) {   // the thread off the tip, rising and fading
        float ph = fmodf(now * 0.5f + i * 0.25f, 1.0f);
        Vec3 p = add(ashEnd, { sinf(now * 1.7f + i * 2.1f) * 0.01f * ph, ph * 0.12f, cosf(now * 1.3f + i) * 0.01f * ph });
        Shape wisp = billboardWhole(ShapeTex::Particle, p, 0.01f + ph * 0.04f, { 190, 190, 196, cl8(90 * (1 - ph)) });
        wisp.depthWrite = false;
        put(out, wisp);
    }
    const float EXHALE_S = 1.6f;   // how long a breath's cloud hangs
    if (sm.exhaleT < EXHALE_S) {
        float e = sm.exhaleT / EXHALE_S;
        for (int i = 0; i < 3; i++) {
            Vec3 p = add(lips, add(scale(F, 0.12f + 0.45f * e + i * 0.05f), scale(U, 0.03f * e + i * 0.015f)));
            Shape cloud = billboardWhole(ShapeTex::Particle, p, 0.06f + 0.30f * e + i * 0.03f,
                                         { 200, 200, 206, cl8(70 * (1 - e) * (1 - i * 0.25f)) });
            cloud.depthWrite = false;
            put(out, cloud);
        }
    }
}

void heldDraws(const Sim &sim, const SimView &view, float now, std::vector<SceneDraw> &out) {
    switch (heldItem(sim)) {
    case Held::Can: put(out, ObjMesh::Can, xformOf(heldCan(sim, view))); break;   // drinking hides the deck
    case Held::Deck: deckDraws(sim, xformOf(heldDeck(sim, view)), sim.deck.playing, now, out); break;
    case Held::Flare: put(out, ObjMesh::Flare, xformOf(heldWeapon(sim, view))); break;
    case Held::Cigarette: cigaretteDraws(sim, view, now, out); break;
    default: break;
    }
}

void muzzleDraws(const Sim &sim, Vec3 muzzle, Vec3 up, std::vector<SceneDraw> &out) {
    if (sim.muzzleT > 0) {
        float life = sim.muzzleT / Sim::MUZZLE_FLASH;
        Shape outer = billboardWhole(ShapeTex::Particle, muzzle, 0.07f * life, { 255, 175, 70, 230 });
        Shape core = billboardWhole(ShapeTex::Particle, muzzle, 0.025f * life, { 255, 245, 190, 255 });
        outer.additive = core.additive = true;
        put(out, outer);
        put(out, core);
    }
    if (sim.muzzleSmoke > 0.02f) {
        for (int i = 0; i < 3; ++i) {
            Vec3 puff = add(muzzle, scale(up, (1 - sim.muzzleSmoke) * 0.025f + i * 0.009f));
            put(out, billboardWhole(ShapeTex::Particle, puff, 0.022f + i * 0.011f,
                                    { 155, 151, 142, cl8(sim.muzzleSmoke * (55 - i * 12)) }));
        }
    }
}

void shapeTexSize(ShapeTex t, int &w, int &h) {
    switch (t) {
    case ShapeTex::Particle: w = 32; h = 32; return;
    case ShapeTex::Clark: case ShapeTex::Smiler: case ShapeTex::SmilerGlow: case ShapeTex::Partygoer:
    case ShapeTex::Usher: case ShapeTex::Animation:
        w = ENT_FRAME_W * ENT_FRAMES; h = ENT_FRAME_H * ENT_ROWS; return;
    default: w = h = 1; return;
    }
}

Vec3 cameraRight(const SimView &view) {
    // MatrixLookAt: x = normalize(cross(up, eye - target)), and eye - target
    // is -forward.
    return normalize(cross(view.up, scale(view.forward, -1.0f)));
}

// raylib's shapes (rmodels.c), triangle for triangle. Normals are the face's
// or zero: these draw unlit.
void shapeTriangles(const Shape &s, Vec3 camRight, int texW, int texH, MB &out) {
    const Vec2 uv0 = PLAIN_UV;
    const Vec3 n0 = { 0, 1, 0 };
    auto tri = [&](Vec3 a, Vec3 b, Vec3 c) { out.tri(a, b, c, n0, uv0, uv0, uv0, s.colour); };
    switch (s.kind) {
    case ShapeKind::Cube: {
        float x = s.a.x, y = s.a.y, z = s.a.z;
        float w = s.size.x * 0.5f, h = s.size.y * 0.5f, l = s.size.z * 0.5f;
        auto quad = [&](Vec3 a, Vec3 b, Vec3 c, Vec3 d) { tri(a, b, c); tri(a, c, d); };
        quad({ x - w, y - h, z + l }, { x + w, y - h, z + l }, { x + w, y + h, z + l }, { x - w, y + h, z + l });   // front
        quad({ x - w, y - h, z - l }, { x - w, y + h, z - l }, { x + w, y + h, z - l }, { x + w, y - h, z - l });   // back
        quad({ x - w, y + h, z - l }, { x - w, y + h, z + l }, { x + w, y + h, z + l }, { x + w, y + h, z - l });   // top
        quad({ x - w, y - h, z - l }, { x + w, y - h, z - l }, { x + w, y - h, z + l }, { x - w, y - h, z + l });   // bottom
        quad({ x + w, y - h, z - l }, { x + w, y + h, z - l }, { x + w, y + h, z + l }, { x + w, y - h, z + l });   // right
        quad({ x - w, y - h, z - l }, { x - w, y - h, z + l }, { x - w, y + h, z + l }, { x - w, y + h, z - l });   // left
        break;
    }
    case ShapeKind::Sphere: {   // DrawSphere: DrawSphereEx at 16 rings and 16 slices
        const int rings = 16, slices = 16;
        const float ringangle = (PI_F / 180.0f) * (180.0f / (rings + 1)), sliceangle = (PI_F / 180.0f) * (360.0f / slices);
        const float cosring = cosf(ringangle), sinring = sinf(ringangle);
        const float cosslice = cosf(sliceangle), sinslice = sinf(sliceangle);
        Vec3 v[4] = {};
        v[2] = { 0, 1, 0 };
        v[3] = { sinring, cosring, 0 };
        auto at = [&](Vec3 p) { return add(s.a, scale(p, s.r0)); };
        for (int i = 0; i < rings + 1; i++) {
            for (int j = 0; j < slices; j++) {
                v[0] = v[2];
                v[1] = v[3];
                v[2] = { cosslice * v[2].x - sinslice * v[2].z, v[2].y, sinslice * v[2].x + cosslice * v[2].z };
                v[3] = { cosslice * v[3].x - sinslice * v[3].z, v[3].y, sinslice * v[3].x + cosslice * v[3].z };
                tri(at(v[0]), at(v[3]), at(v[1]));
                tri(at(v[0]), at(v[2]), at(v[3]));
            }
            v[2] = v[3];
            v[3] = { cosring * v[3].x + sinring * v[3].y, -sinring * v[3].x + cosring * v[3].y, v[3].z };
        }
        break;
    }
    case ShapeKind::Cylinder: {   // base at a, top radius r0, bottom radius r1
        const int sides = s.sides < 3 ? 3 : s.sides;
        const float step = (PI_F / 180.0f) * (360.0f / sides);
        auto ring = [&](int i, float r, float y) {
            return Vec3{ s.a.x + sinf(i * step) * r, s.a.y + y, s.a.z + cosf(i * step) * r };
        };
        const Vec3 top = { s.a.x, s.a.y + s.h, s.a.z };
        for (int i = 0; i < sides; i++) {
            if (s.r0 > 0) {
                tri(ring(i, s.r1, 0), ring(i + 1, s.r1, 0), ring(i + 1, s.r0, s.h));
                tri(ring(i, s.r0, s.h), ring(i, s.r1, 0), ring(i + 1, s.r0, s.h));
                tri(top, ring(i, s.r0, s.h), ring(i + 1, s.r0, s.h));
            } else {
                tri(top, ring(i, s.r1, 0), ring(i + 1, s.r1, 0));
            }
            tri(s.a, ring(i + 1, s.r1, 0), ring(i, s.r1, 0));
        }
        break;
    }
    case ShapeKind::CylinderEx: {
        const int sides = s.sides < 3 ? 3 : s.sides;
        Vec3 dir = sub(s.b, s.a);
        if (dir.x == 0 && dir.y == 0 && dir.z == 0) break;
        // Vector3Perpendicular: across the direction's smallest component
        float mn = fabsf(dir.x);
        Vec3 axis = { 1, 0, 0 };
        if (fabsf(dir.y) < mn) { mn = fabsf(dir.y); axis = { 0, 1, 0 }; }
        if (fabsf(dir.z) < mn) axis = { 0, 0, 1 };
        Vec3 b1 = normalize(cross(dir, axis));
        Vec3 b2 = normalize(cross(b1, dir));
        const float base = 2.0f * PI_F / sides;
        auto ring = [&](Vec3 c, float r, int i) {
            float sn = sinf(base * i) * r, cs = cosf(base * i) * r;
            return Vec3{ c.x + sn * b1.x + cs * b2.x, c.y + sn * b1.y + cs * b2.y, c.z + sn * b1.z + cs * b2.z };
        };
        for (int i = 0; i < sides; i++) {
            Vec3 w1 = ring(s.a, s.r0, i), w2 = ring(s.a, s.r0, i + 1);
            Vec3 w3 = ring(s.b, s.r1, i), w4 = ring(s.b, s.r1, i + 1);
            if (s.r0 > 0) tri(s.a, w2, w1);
            tri(w1, w2, w3);
            tri(w2, w4, w3);
            if (s.r1 > 0) tri(s.b, w3, w4);
        }
        break;
    }
    case ShapeKind::Billboard: {   // DrawBillboardPro, up the world's y, centred
        Vec3 right = scale(camRight, s.size.x), up = { 0, s.size.y, 0 };
        Vec3 o = add(scale(normalize(right), s.size.x * 0.5f), scale(normalize(up), s.size.y * 0.5f));
        Vec3 p0 = sub(s.a, o), p1 = add(p0, right), p2 = add(p1, up), p3 = add(p0, up);
        float u0 = s.src[0] / texW, u1 = (s.src[0] + s.src[2]) / texW;
        float vTop = s.src[1] / texH, vBottom = (s.src[1] + s.src[3]) / texH;
        out.quad(p0, p1, p2, p3, n0, { u0, vBottom }, { u1, vBottom }, { u1, vTop }, { u0, vTop }, s.colour);
        break;
    }
    }
}
