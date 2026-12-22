#include "../core/fp_strict.h"
#include "sim.h"
#include "../core/portable_math.h"
#include <algorithm>

// District landmarks (docs/level-generation.md, slice 3). The generator
// stands one machine near each district's centre (ChunkGen::landmark); the
// sim finds them in the chunks round the player, plays the nearest one's
// sound across the district, lets its noise cover footsteps close to it
// (loudestNoise) and names a district when the player walks into it.

namespace {

// Each machine's sound: its clip, the s between plays and how often the
// second variant plays. The fan and the engine alternate their two
// variants every gap; each clip is longer than the gap, so they overlap and
// never stop. The printer chatters in bursts, the clock ticks every 2 s.
struct LandmarkVoice {
    Sfx sfx;
    float gap, gapSpan;    // s, plus up to gapSpan by a hash of the play
    int secondEvery;       // every Nth play is variant 1; 2 alternates
    float volume;
};
constexpr LandmarkVoice VOICES[(int)District::Count] = {
    { Sfx::LandmarkPrinter, 3.2f, 3.0f, 3, 0.9f },   // Offices
    { Sfx::LandmarkClock,   2.0f, 0.0f, 15, 0.8f },  // Warren: strikes every 30 s
    { Sfx::LandmarkFan,     2.6f, 0.0f, 2, 0.7f },   // Corridors
    { Sfx::LandmarkEngine,  2.6f, 0.0f, 2, 0.8f },   // Hall
};

const char *DISTRICT_NOTE[(int)District::Count] = {
    "the offices. a teleprinter is chattering somewhere in them.",
    "the warren. a clock is ticking somewhere in it.",
    "the long corridors. a fan is droning somewhere along them.",
    "the hall. a generator is running somewhere in it.",
};

}   // namespace

void Sim::scanLandmarks() {
    landmarks.clear();
    const int pcx = fdiv(cellOf(px), CCELLS), pcz = fdiv(cellOf(pz), CCELLS);
    for (int dz = -2; dz <= 2; dz++)
        for (int dx = -2; dx <= 2; dx++) {
            const int cx = pcx + dx, cz = pcz + dz;
            const ChunkData &d = world.data(cx, cz);
            for (int i = 0; i < CCELLS; i++)
                for (int k = 0; k < CCELLS; k++) {
                    if (d.prop[i][k] != PROP_LANDMARK) continue;
                    Landmark m;
                    m.gi = cx * CCELLS + i; m.gk = cz * CCELLS + k;
                    m.x = (m.gi + 0.5f) * CELL; m.z = (m.gk + 0.5f) * CELL;
                    m.floorY = world.floorY(m.gi, m.gk);
                    m.yaw = (d.propRot[i][k] & 3) * PROP_TURN;
                    m.kind = landmarkKind(d.propRot[i][k]);
                    landmarks.push_back(m);
                }
        }
    std::sort(landmarks.begin(), landmarks.end(), [&](const Landmark &a, const Landmark &b) {
        return (a.x - px) * (a.x - px) + (a.z - pz) * (a.z - pz) < (b.x - px) * (b.x - px) + (b.z - pz) * (b.z - pz);
    });
    landmarkSeen = !landmarks.empty() && world.lineOfSight(px, pz, landmarks[0].x, landmarks[0].z);
}

void Sim::updateLandmarks(float dt) {
    if (landmarkEntry != levelEntries) {
        landmarkEntry = levelEntries;
        landmarks.clear();
        landmarkScanT = landmarkSoundT = 0;
        landmarkPlays = 0;
        districtHere = 0;
    }
    if (inMenu) { landmarks.clear(); landmarkDist = 1e9f; return; }
    landmarkScanT -= dt;
    // A storey change moves every position by a pitch: scan again at once, or
    // the old floor's machine is drawn on this one until the next scan.
    if (landmarkScanT <= 0 || world.storey != districtStorey) {
        landmarkScanT = LANDMARK_SCAN_GAP;
        scanLandmarks();
    }
    landmarkDist = landmarks.empty() ? 1e9f
                 : portableHypot(landmarks[0].x - px, landmarks[0].z - pz);

    // Walking into a district names it, and says what to listen for. Not on
    // the first tick of a level or a storey: the arrival card is up then.
    const uint32_t here = world.districtId(fdiv(cellOf(px), CCELLS), fdiv(cellOf(pz), CCELLS));
    if (here != districtHere || world.storey != districtStorey) {
        const bool first = districtHere == 0 || world.storey != districtStorey;
        districtHere = here; districtStorey = world.storey;
        if (here != 0 && !first && deathT <= 0) {
            deckNote = DISTRICT_NOTE[(int)world.district(fdiv(cellOf(px), CCELLS), fdiv(cellOf(pz), CCELLS))];
            deckNoteT = 3.5f;
        }
    }

    // The nearest machine's sound, from where it stands now.
    landmarkSoundT -= dt;
    if (landmarks.empty() || landmarkDist >= LANDMARK_HEAR || deathT > 0) return;
    if (landmarkSoundT > 0) return;
    const Landmark &m = landmarks[0];
    const LandmarkVoice &v = VOICES[(int)m.kind];
    const int variant = (landmarkPlays % v.secondEvery) == v.secondEvery - 1 ? 1 : 0;
    const float near = (1 - landmarkDist / LANDMARK_HEAR) * (1 - landmarkDist / LANDMARK_HEAR);
    const float inv = landmarkDist > 1e-4f ? 1 / landmarkDist : 0;
    const float pan = clampf(((m.x - px) * r2x + (m.z - pz) * r2z) * inv, -1.0f, 1.0f);
    play(v.sfx, variant).atPan(pan).atVolume(clampf(v.volume * near * (landmarkSeen ? 1.0f : LANDMARK_THROUGH), 0, 1));
    const uint32_t h = ih(m.gi, m.gk, (uint32_t)landmarkPlays * 0x9E3779B1u);
    landmarkSoundT = v.gap + v.gapSpan * (float)(h & 1023) / 1023.0f;
    landmarkPlays++;
}

const char *Sim::landmarkLine() const {
    if (landmarks.empty() || landmarkDist >= LANDMARK_NEAR || inMenu) return "";
    switch (landmarks[0].kind) {
    case District::Offices:   return "[ a teleprinter · its chatter covers your steps a little ]";
    case District::Warren:    return "[ a long-case clock · it covers nothing ]";
    case District::Corridors: return "[ an air handler · its roar covers your steps ]";
    default:                  return "[ a generator · its noise covers your steps ]";
    }
}
