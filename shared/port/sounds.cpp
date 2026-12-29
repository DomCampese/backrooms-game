#include "../core/fp_strict.h"
#include "sounds.h"
#include "../core/hash.h"
#include "../core/level_rules.h"
#include "../core/vec.h"
#include "../sim/sim.h"
#include <cmath>
#include <utility>

namespace {

constexpr float HALF_TURN = TAU * 0.5f;

float clampf1(float v) { return v < -1 ? -1 : (v > 1 ? 1 : v); }

// `through` builds the same one-shot as heard through geometry: two poles of
// low-pass, a softened transient and a level drop. On Level 0 a point 20 m out
// is occluded 83% of the time, so without it a footfall through two walls
// sounded like one down an open corridor.
Pcm makeFootstep(uint32_t seed, bool through = false)
{
    const int n = (int)(0.22f * SAMPLE_RATE);
    float wallA = 0, wallB = 0;   // two poles, for the through-a-wall variant

    Pcm d(n);

    Rng r((uint64_t)seed * 2000u + 3u);

    float thump = 52.0f + r.f01() * 8.0f;
    float knock = 92.0f + r.f01() * 12.0f;
    float toeDelay = 0.055f + r.f01() * 0.02f;

    for (int i = 0; i < n; i++)
    {
        float t = (float)i / SAMPLE_RATE;

        // Heel impact
        float env1 = (1.0f - expf(-t * 1200.0f)) * expf(-t * 18.0f);

        float heel =
            (sinf(TAU * thump * t) * 1.45f +
             sinf(TAU * knock * t) * 0.50f)
            * env1;

        // Toe impact
        float toe = 0.0f;
        float tt = t - toeDelay;
        if (tt > 0.0f)
        {
            float env2 = (1.0f - expf(-tt * 900.0f)) * expf(-tt * 42.0f);

            toe =
                (sinf(TAU * 120.0f * tt) * 0.50f +
                 sinf(TAU * 180.0f * tt) * 0.18f)
                * env2;
        }

        // a little decaying noise
        float noise =
            (r.f01() * 2.0f - 1.0f) *
            expf(-t * 120.0f) *
            0.03f;

        float sample = heel + toe + noise;

        // soft saturation
        sample = tanhf(sample * 1.45f);

        // Through a wall: two-pole low-pass, which removes the transient and
        // everything above a few hundred Hz.
        if (through) {
            wallA += 0.055f * (sample - wallA);
            wallB += 0.055f * (wallA - wallB);
            sample = wallB * 0.62f;
        }

        d[i] = (short)(clampf1(sample) * 32000.0f);
    }

    return d;
}

// Footstep on the Manila Room's wood floor: band-passed noise for the heel and
// toe, a decaying sine for the body, a one-pole low-pass, then one low-passed
// echo tap. Carpet uses makeFootstep, concrete and tile makeShoeStep.
Pcm makeWoodStep(uint32_t seed)
{
    struct Voice {
        float click;      // heel band-pass centre, Hz
        float clickQ;
        float clickDecay; // 1/s
        float body;       // body sine, Hz
        float bodyDecay;
        float bodyGain;
        float echo1, echo1Gain, echo2, echo2Gain;   // echo tap delays (s) and gains
        float gain;       // output gain; about 5 dB(A) over carpet
        float top;        // one-pole low-pass cutoff, Hz
    };
    const Voice v{ 1300.0f, 1.1f, 70.0f, 165.0f, 26.0f, 0.95f, 0.021f, 0.18f, 0.0f, 0.0f, 0.52f, 3000.0f };
    Rng r((uint64_t)seed * 2000u + 7u);
    const float toeDelay = 0.055f + r.f01() * 0.02f;
    const float detune = 0.92f + r.f01() * 0.16f;   // per-variant frequency scale
    const float tail = v.echo2 > 0 ? v.echo2 : v.echo1;
    const int dry = (int)(0.16f * SAMPLE_RATE);
    const int n = dry + (int)(tail * SAMPLE_RATE) + (int)(0.02f * SAMPLE_RATE);

    // Dry signal: two RBJ band-passes over the same noise, heel and toe (toe at
    // 1.35x the heel's centre).
    std::vector<float> d(dry);
    auto band = [](float f, float q, float &b0, float &a1, float &a2) {
        float w = TAU * f / SAMPLE_RATE, alpha = sinf(w) / (2.0f * q), a0 = 1.0f + alpha;
        b0 = alpha / a0;
        a1 = -2.0f * cosf(w) / a0;
        a2 = (1.0f - alpha) / a0;
    };
    float hb0, ha1, ha2, tb0, ta1, ta2;
    band(v.click * detune, v.clickQ, hb0, ha1, ha2);
    band(v.click * detune * 1.35f, v.clickQ, tb0, ta1, ta2);
    float hx1 = 0, hx2 = 0, hy1 = 0, hy2 = 0, tx1 = 0, tx2 = 0, ty1 = 0, ty2 = 0;
    const float body = v.body * detune;
    const float soften = 1.0f - expf(-TAU * v.top / SAMPLE_RATE);
    float sole = 0;
    for (int i = 0; i < dry; i++) {
        float t = (float)i / SAMPLE_RATE;
        float x = r.f01() * 2.0f - 1.0f;
        float h = hb0 * x - hb0 * hx2 - ha1 * hy1 - ha2 * hy2;   // b1 = 0, b2 = -b0
        hx2 = hx1; hx1 = x; hy2 = hy1; hy1 = h;
        float y = tb0 * x - tb0 * tx2 - ta1 * ty1 - ta2 * ty2;
        tx2 = tx1; tx1 = x; ty2 = ty1; ty1 = y;
        float heelEnv = (1.0f - expf(-t * 2500.0f)) * expf(-t * v.clickDecay);
        float bodyEnv = (1.0f - expf(-t * 900.0f)) * expf(-t * v.bodyDecay);
        float sample = h * 3.2f * heelEnv + sinf(TAU * body * t) * v.bodyGain * bodyEnv;
        // A second body mode at 2.37x.
        sample += sinf(TAU * body * 2.37f * t) * 0.35f * expf(-t * 48.0f) * bodyEnv;
        float tt = t - toeDelay;
        if (tt > 0.0f) {
            float toeEnv = (1.0f - expf(-tt * 2500.0f)) * expf(-tt * v.clickDecay * 1.4f);
            sample += y * 1.6f * toeEnv;
        }
        sole += soften * (sample - sole);
        d[i] = sole;
    }
    // Echo taps: each a delayed, low-passed copy of the dry signal.
    std::vector<float> out(n, 0.0f);
    const struct { float delay, gain; } taps[3] = { { 0.0f, 1.0f }, { v.echo1, v.echo1Gain }, { v.echo2, v.echo2Gain } };
    for (const auto &tap : taps) {
        if (tap.gain <= 0.0f) continue;
        int at = (int)(tap.delay * SAMPLE_RATE);
        float lp = 0, k = tap.delay > 0.0f ? 0.35f : 1.0f;   // echo taps are low-passed
        for (int i = 0; i < dry && at + i < n; i++) {
            lp += k * (d[i] - lp);
            out[at + i] += lp * tap.gain;
        }
    }
    Pcm pcm(n);
    for (int i = 0; i < n; i++) {
        // 10 ms fade-out, so the clip ends on zero.
        float fade = clampf1((float)(n - 1 - i) / (0.01f * SAMPLE_RATE));
        pcm[i] = (short)(clampf1(tanhf(out[i] * v.gain * 1.3f) * fade) * 30000.0f);
    }
    return pcm;
}

Pcm makeJumpscare() {
    int n = (int)(1.1f * SAMPLE_RATE);
    Pcm d(n);
    Rng r(0xDEADULL);
    float lp = 0;
    for (int i = 0; i < n; i++) {
        float t = i / (float)SAMPLE_RATE;
        float wn = r.f01() * 2 - 1;
        lp += 0.35f * (wn - lp);
        float shriek = lp * expf(-t * 3.2f) * 1.6f;
        float sweep = sinf(TAU * (210 - 150 * t) * t) * expf(-t * 2.4f);
        float sub = sinf(TAU * 38 * t) * expf(-t * 1.6f);
        d[i] = (short)(clampf1(tanhf((shriek + sweep * 0.8f + sub * 1.1f) * 2.4f) * expf(-t * 1.1f)) * 32000);
    }
    return d;
}

// The player hurt: a body thud (a sine falling 110 to 50 Hz, 60 ms time
// constant), a slap of noise through a 700 Hz band-pass, and a low-passed
// noise breath 25 ms later. 0.32 s. It replaced the floor groan pitched up,
// whose 1.3 s of low-passed noise sounded like rushing water.
Pcm makeHurt() {
    const int n = (int)(0.32f * SAMPLE_RATE);
    std::vector<float> d(n);
    Rng r(0x4027ULL);
    const float w = TAU * 700.0f / SAMPLE_RATE, alpha = sinf(w) / (2.0f * 0.9f), a0 = 1.0f + alpha;
    const float b0 = alpha / a0, a1 = -2.0f * cosf(w) / a0, a2 = (1.0f - alpha) / a0;
    float x1 = 0, x2 = 0, y1 = 0, y2 = 0, breath = 0, phase = 0, peak = 1e-6f;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SAMPLE_RATE;
        float x = r.f01() * 2.0f - 1.0f;
        float slap = b0 * x - b0 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = slap;
        breath += 0.05f * (x - breath);
        phase += TAU * (50.0f + 60.0f * expf(-t * 30.0f)) / SAMPLE_RATE;
        float thud = sinf(phase) * expf(-t * 16.0f);
        float tb = t - 0.025f;
        float breathEnv = tb > 0.0f ? (1.0f - expf(-tb * 60.0f)) * expf(-tb * 14.0f) : 0.0f;
        const float onset = 1.0f - expf(-t * 2000.0f);
        d[i] = (thud + slap * 5.0f * expf(-t * 60.0f)) * onset + breath * 6.0f * breathEnv;
        peak = fmaxf(peak, fabsf(d[i]));
    }
    Pcm pcm(n);
    for (int i = 0; i < n; i++) {
        float fade = clampf1((float)(n - 1 - i) / (0.03f * SAMPLE_RATE));
        pcm[i] = (short)(clampf1(d[i] / peak * 0.85f * fade) * 30000.0f);
    }
    return pcm;
}

Pcm makeClick() {
    int n = (int)(0.035f * SAMPLE_RATE);
    Pcm d(n);
    Rng r(0xC11CULL);
    for (int i = 0; i < n; i++) {
        float t = i / (float)SAMPLE_RATE;
        float s = (r.f01() * 2 - 1) * expf(-t * 320) * 0.5f + sinf(TAU * 2100 * t) * expf(-t * 260) * 0.35f;
        d[i] = (short)(clampf1(s) * 32000);
    }
    return d;
}

// Balloon pop: a short noise burst, then a falling-pitch sine for the skin.
Pcm makeBalloonPop() {
    int n = (int)(0.16f * SAMPLE_RATE);
    Pcm d(n);
    Rng r(0xBA11ULL);
    float lp = 0;
    for (int i = 0; i < n; i++) {
        float t = i / (float)SAMPLE_RATE;
        float wn = r.f01() * 2 - 1;
        lp += 0.5f * (wn - lp);
        float burst = (wn * 0.7f + lp) * expf(-t * 150.0f) * 2.4f;             // burst
        float flap = sinf(TAU * (150.0f - 320.0f * t) * t) * expf(-t * 26.0f) * 0.5f; // skin
        float s = tanhf((burst + flap) * 1.6f);
        d[i] = (short)(clampf1(s) * 30000);
    }
    return d;
}

Pcm makeFlareStrike() {
    int n = (int)(0.8f * SAMPLE_RATE);
    Pcm d(n);
    Rng r(0xF1A2EULL);
    float lp = 0;
    for (int i = 0; i < n; i++) {
        float t = i / (float)SAMPLE_RATE;
        float wn = r.f01() * 2 - 1;
        lp += 0.30f * (wn - lp);
        float scratch = (wn - lp) * expf(-t * 34.0f) * 1.3f;                  // striker scrape
        float pop = sinf(TAU * 150.0f * t) * expf(-t * 42.0f) * 0.8f;  // ignition pop
        float swell = (wn - lp) * (1 - expf(-t * 9.0f)) * expf(-t * 2.6f) * 0.5f; // hiss onset; the ambience synth continues it
        d[i] = (short)(clampf1(tanhf(scratch + pop + swell)) * 30000);
    }
    return d;
}

Pcm makeGunshot() {
    int n = (int)(0.9f * SAMPLE_RATE);
    Pcm d(n);
    Rng r(0x6A17ULL);
    float lp = 0, lp2 = 0;
    for (int i = 0; i < n; i++) {
        float t = i / (float)SAMPLE_RATE;
        float wn = r.f01() * 2 - 1;
        lp += 0.60f * (wn - lp);
        lp2 += 0.07f * (wn - lp2);
        float crack = lp * expf(-t * 170.0f) * 2.8f;                          // crack
        float body = lp2 * expf(-t * 16.0f) * 2.4f;                           // body
        float thump = sinf(TAU * (72.0f - 30.0f * t) * t) * expf(-t * 8.0f) * 1.2f;
        float tail = lp2 * expf(-t * 3.2f) * 0.4f;                            // tail
        float s = tanhf((crack + body + thump + tail) * 1.9f) * expf(-t * 0.9f);
        d[i] = (short)(clampf1(s) * 32000);
    }
    return d;
}

Pcm makeWinChime() {
    int n = (int)(1.8f * SAMPLE_RATE);
    Pcm d(n);
    const float freqs[3] = { 392.0f, 523.25f, 659.25f };
    const float starts[3] = { 0.0f, 0.28f, 0.56f };
    for (int i = 0; i < n; i++) {
        float t = i / (float)SAMPLE_RATE, s = 0;
        for (int k = 0; k < 3; k++) {
            float lt = t - starts[k];
            if (lt < 0) continue;
            s += sinf(TAU * freqs[k] * lt) * (1 - expf(-lt * 30)) * expf(-lt * 2.4f) * 0.20f;
        }
        d[i] = (short)(clampf1(s) * 32000);
    }
    return d;
}

// Heartbeat: two low thumps close together.
Pcm makeHeartbeat() {
    int n = (int)(1.0f * SAMPLE_RATE);
    Pcm d(n);
    const float starts[2] = { 0.0f, 0.34f };
    for (int i = 0; i < n; i++) {
        float t = i / (float)SAMPLE_RATE, s = 0;
        for (int k = 0; k < 2; k++) {
            float lt = t - starts[k];
            if (lt < 0) continue;
            float env = (1 - expf(-lt * 500.0f)) * expf(-lt * 14.0f);
            s += sinf(TAU * 58.0f * lt) * env * 0.85f;
        }
        d[i] = (short)(clampf1(tanhf(s * 1.3f)) * 30000);
    }
    return d;
}

// Tape found: two detuned low tones with pitch wobble, over hiss.
Pcm makeTapeChime() {
    int n = (int)(1.6f * SAMPLE_RATE);
    Pcm d(n);
    Rng r(0x7A9EULL);
    float lp = 0;
    for (int i = 0; i < n; i++) {
        float t = i / (float)SAMPLE_RATE;
        float wn = r.f01() * 2 - 1;
        lp += 0.02f * (wn - lp);
        float wobble = sinf(TAU * 4.2f * t) * 3.5f;   // tape-wow pitch waver
        float env = (1 - expf(-t * 18.0f)) * expf(-t * 1.5f);
        float tone = sinf(TAU * (220.0f + wobble) * t) * 0.5f
                   + sinf(TAU * (277.2f + wobble * 1.3f) * t) * 0.32f;
        float hiss = lp * 1.8f * expf(-t * 2.2f);
        d[i] = (short)(clampf1((tone * env + hiss) * 0.9f) * 30000);
    }
    return d;
}

// Schroeder reverb with an RT60 of `tail` s: four combs with a one-pole
// low-pass in the feedback path, then two all-passes. Returns the wet signal,
// as long as `near`.
std::vector<float> roomTail(const std::vector<float> &near, float tail)
{
    const int n = (int)near.size();
    const float combs[4] = { 0.0297f, 0.0371f, 0.0411f, 0.0437f };
    std::vector<float> room(n, 0.0f);
    for (float delay : combs) {
        const int len = (int)(delay * SAMPLE_RATE);
        const float g = powf(10.0f, -3.0f * delay / tail);
        std::vector<float> line(len, 0.0f);
        float damp = 0;
        for (int i = 0, at = 0; i < n; i++) {
            const float out = line[at];
            damp += 0.45f * (out - damp);
            line[at] = near[i] + damp * g;
            room[i] += out * 0.25f;
            if (++at == len) at = 0;
        }
    }
    for (float delay : { 0.0050f, 0.0017f }) {
        const int len = (int)(delay * SAMPLE_RATE);
        std::vector<float> line(len, 0.0f);
        for (int i = 0, at = 0; i < n; i++) {
            const float held = line[at], in = room[i];
            room[i] = held - 0.7f * in;
            line[at] = in + 0.7f * held;
            if (++at == len) at = 0;
        }
    }
    return room;
}

// Processing shared by the distant one-shots: two-pole low-pass at `cutoff`,
// a 30 Hz DC block, then roomTail with an RT60 of `tail` s, mixed `wet`. Normalised to a peak of
// `level`; each kind's level puts its loudest 100 ms at 0-6 dB(A) over a
// carpet footstep. Starts and ends on zero.
Pcm farAway(const std::vector<float> &dry, float cutoff, float tail, float wet, float level)
{
    const int n = (int)dry.size() + (int)(tail * SAMPLE_RATE);
    const float k = 1.0f - expf(-TAU * cutoff / SAMPLE_RATE);
    std::vector<float> near(n, 0.0f);
    // Without the DC block the low-passed door clip had a 3% offset.
    const float hold = expf(-TAU * 30.0f / SAMPLE_RATE);
    float a = 0, b = 0, prev = 0, dc = 0;
    for (int i = 0; i < n; i++) {
        a += k * ((i < (int)dry.size() ? dry[i] : 0.0f) - a);
        b += k * (a - b);
        dc = b - prev + hold * dc;
        prev = b;
        near[i] = dc;
    }
    const std::vector<float> room = roomTail(near, tail);
    std::vector<float> mix(n);
    float peak = 1e-6f;
    for (int i = 0; i < n; i++) {
        mix[i] = near[i] * (1.0f - wet) + room[i] * wet * 2.2f;
        peak = fmaxf(peak, fabsf(mix[i]));
    }
    Pcm pcm(n);
    const float g = level / peak;
    for (int i = 0; i < n; i++) {
        float edge = clampf1(fminf((float)i, (float)(n - 1 - i)) / (0.004f * SAMPLE_RATE));
        float fade = clampf1((float)(n - 1 - i) / (0.25f * SAMPLE_RATE));   // 250 ms fade-out
        pcm[i] = (short)(clampf1(mix[i] * g * edge * fade) * 30000.0f);
    }
    return pcm;
}

// Shoe on concrete or tile. One noise source feeds a low and a high RBJ
// band-pass (the heel's knock), a two-pole low-pass (the thud under it) and,
// 45-65 ms later, the toe through the same band-passes. roomTail adds the
// room. No tonal component: a sine body read as a drum hit.
Pcm makeShoeStep(uint32_t seed, Footing floor)
{
    struct Voice {
        float lo, hi, q;      // knock band-pass centres (Hz) and Q
        float hiGain;
        float decay;          // knock decay, 1/s
        float thudCut, thudDecay, thudGain;
        float toeGain;
        float tail, wet;      // roomTail RT60 (s) and mix
        float length;         // clip length, s; a variant replayed restarts its clip
        float level;          // peak; about 5 dB(A) over carpet
    };
    const Voice v = floor == Footing::Tile ? Voice{ 820.0f, 2500.0f, 1.2f, 0.75f, 105.0f, 210.0f, 60.0f, 0.30f,
                                                    0.55f, 1.0f, 0.10f, 0.50f, 0.84f }
                                           : Voice{ 430.0f, 1350.0f, 0.8f, 0.60f, 75.0f, 150.0f, 45.0f, 0.45f,
                                                    0.45f, 0.7f, 0.07f, 0.42f, 0.86f };
    Rng r((uint64_t)seed * 2000u + 11u);
    const float toeDelay = 0.045f + r.f01() * 0.02f;
    const float detune = 0.9f + r.f01() * 0.2f;   // per-variant frequency scale
    const int n = (int)(v.length * SAMPLE_RATE);

    struct Band {
        float b0, a1, a2, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        Band(float f, float q) {
            float w = TAU * f / SAMPLE_RATE, alpha = sinf(w) / (2.0f * q), a0 = 1.0f + alpha;
            b0 = alpha / a0;
            a1 = -2.0f * cosf(w) / a0;
            a2 = (1.0f - alpha) / a0;
        }
        float operator()(float x) {   // b1 = 0, b2 = -b0
            float y = b0 * x - b0 * x2 - a1 * y1 - a2 * y2;
            x2 = x1; x1 = x; y2 = y1; y1 = y;
            return y;
        }
    };
    Band lo(v.lo * detune, v.q), hi(v.hi * detune, v.q);
    const float k = 1.0f - expf(-TAU * v.thudCut * detune / SAMPLE_RATE);
    float thudA = 0, thudB = 0;
    std::vector<float> near(n);
    for (int i = 0; i < n; i++) {
        float t = (float)i / SAMPLE_RATE, tt = t - toeDelay;
        float x = r.f01() * 2.0f - 1.0f;
        float knock = lo(x) + hi(x) * v.hiGain;
        thudA += k * (x - thudA);
        thudB += k * (thudA - thudB);
        float heelEnv = (1.0f - expf(-t * 4000.0f)) * expf(-t * v.decay);
        float thudEnv = (1.0f - expf(-t * 1500.0f)) * expf(-t * v.thudDecay);
        float toeEnv = tt > 0.0f ? (1.0f - expf(-tt * 4000.0f)) * expf(-tt * v.decay * 1.3f) : 0.0f;
        near[i] = knock * (heelEnv + toeEnv * v.toeGain) + thudB * 8.0f * v.thudGain * thudEnv;
    }
    const std::vector<float> room = roomTail(near, v.tail);
    std::vector<float> mix(n);
    float peak = 1e-6f;
    for (int i = 0; i < n; i++) {
        mix[i] = near[i] * (1.0f - v.wet) + room[i] * v.wet * 2.2f;
        peak = fmaxf(peak, fabsf(mix[i]));
    }
    Pcm pcm(n);
    const float g = v.level / peak;
    for (int i = 0; i < n; i++) {
        float fade = clampf1((float)(n - 1 - i) / (0.12f * SAMPLE_RATE));   // 120 ms fade-out
        pcm[i] = (short)(clampf1(mix[i] * g * fade) * 30000.0f);
    }
    return pcm;
}

// Door: a latch click, then a low thud; variants 1 and 2 add a second, quieter
// thud 100-150 ms later.
Pcm makeFarDoor(int variant)
{
    Rng r(0xD0025ULL + (uint64_t)variant * 977u);
    std::vector<float> d((int)(0.7f * SAMPLE_RATE));
    const float slamAt = 0.07f + r.f01() * 0.05f, thud = 52.0f + r.f01() * 20.0f;
    const float bounceAt = slamAt + 0.10f + r.f01() * 0.05f, bounce = variant == 0 ? 0.0f : 0.30f + r.f01() * 0.12f;
    float lp = 0;
    for (int i = 0; i < (int)d.size(); i++) {
        float t = (float)i / SAMPLE_RATE;
        float x = r.f01() * 2.0f - 1.0f;
        lp += 0.06f * (x - lp);
        float latch = (x * 0.6f + sinf(TAU * 1850.0f * t) * 0.5f) * expf(-t * 380.0f) * 0.35f;
        float s = latch;
        for (const auto &hit : { std::pair<float, float>{ slamAt, 1.0f }, { bounceAt, bounce } }) {
            float u = t - hit.first;
            if (u <= 0.0f || hit.second <= 0.0f) continue;
            float env = (1.0f - expf(-u * 1400.0f)) * expf(-u * 22.0f);
            s += hit.second * env * (sinf(TAU * thud * u) * 1.1f + lp * 3.0f + sinf(TAU * thud * 2.6f * u) * 0.25f);
        }
        d[i] = s;
    }
    return farAway(d, 650.0f, 1.5f, 0.55f, 0.60f);
}

// Clang: four inharmonic bar modes (1, 2.76, 5.40, 8.93) at 190-310 Hz;
// variant 1 adds one bounce, variant 2 two.
Pcm makeFarClang(int variant)
{
    Rng r(0xC1A26ULL + (uint64_t)variant * 1201u);
    std::vector<float> d((int)(2.0f * SAMPLE_RATE));
    const float f0 = 190.0f + r.f01() * 120.0f;
    const float ratio[4] = { 1.0f, 2.76f, 5.40f, 8.93f }, amp[4] = { 1.0f, 0.6f, 0.35f, 0.2f },
                decay[4] = { 3.5f, 5.0f, 8.0f, 12.0f };
    struct Strike { float at, gain; };
    const Strike strikes[3] = { { 0.0f, 1.0f },
                                { 0.20f + r.f01() * 0.08f, variant == 0 ? 0.0f : 0.45f },
                                { 0.36f + r.f01() * 0.06f, variant == 2 ? 0.2f : 0.0f } };
    for (int i = 0; i < (int)d.size(); i++) {
        float t = (float)i / SAMPLE_RATE;
        float x = r.f01() * 2.0f - 1.0f, s = 0;
        for (const Strike &k : strikes) {
            float u = t - k.at;
            if (u <= 0.0f || k.gain <= 0.0f) continue;
            float ring = 0;
            for (int m = 0; m < 4; m++) ring += sinf(TAU * f0 * ratio[m] * u) * amp[m] * expf(-u * decay[m]);
            s += k.gain * (ring * (1.0f - expf(-u * 3000.0f)) + x * 0.8f * expf(-u * 250.0f));
        }
        d[i] = s;
    }
    return farAway(d, 1500.0f, 2.6f, 0.7f, 0.22f);
}

// Pop: the makeBalloonPop burst, run through farAway with a high wet mix.
Pcm makeFarPop(int variant)
{
    Rng r(0xFA2B0ULL + (uint64_t)variant * 409u);
    std::vector<float> d((int)(0.18f * SAMPLE_RATE));
    const float flapHz = 130.0f + r.f01() * 50.0f;
    float lp = 0;
    for (int i = 0; i < (int)d.size(); i++) {
        float t = (float)i / SAMPLE_RATE;
        float x = r.f01() * 2.0f - 1.0f;
        lp += 0.5f * (x - lp);
        d[i] = (x * 0.7f + lp) * expf(-t * 150.0f) * 2.4f + sinf(TAU * (flapHz - 320.0f * t) * t) * expf(-t * 26.0f) * 0.5f;
    }
    return farAway(d, 1200.0f, 1.4f, 0.7f, 0.32f);
}

// Boom: a film's soundtrack through a wall. Variant 0 is one explosion (a
// 38-50 Hz drop under rumble), 1 two of them, 2 a low chord swelling up and
// cutting off.
Pcm makeFarBoom(int variant)
{
    Rng r(0xB0011ULL + (uint64_t)variant * 653u);
    std::vector<float> d((int)(2.2f * SAMPLE_RATE));
    const float f0 = 38.0f + r.f01() * 12.0f;
    const float hits[2] = { 0.05f, variant == 1 ? 0.55f + r.f01() * 0.2f : -1.0f };
    float lp = 0, lp2 = 0;
    for (int i = 0; i < (int)d.size(); i++) {
        float t = (float)i / SAMPLE_RATE;
        float x = r.f01() * 2.0f - 1.0f;
        lp += 0.03f * (x - lp);
        lp2 += 0.03f * (lp - lp2);
        float s = 0;
        if (variant == 2) {
            // Root, fifth and octave, rising for 1.4 s and cut, as a scene ends.
            float env = t < 1.4f ? t / 1.4f : expf(-(t - 1.4f) * 30.0f);
            s = (sinf(TAU * 55.0f * t) + 0.6f * sinf(TAU * 82.4f * t) + 0.6f * sinf(TAU * 110.0f * t)) * env * env * 0.4f
              + (lp2 * 6.0f + lp * 1.6f) * env;
        } else {
            for (float at : hits) {
                float u = t - at;
                if (at < 0.0f || u <= 0.0f) continue;
                float env = (1.0f - expf(-u * 60.0f)) * expf(-u * 2.6f);
                s += env * (sinf(TAU * f0 * u * (1.0f - 0.12f * fminf(u, 1.0f))) * 0.6f + lp2 * 12.0f + lp * 1.5f);
            }
        }
        d[i] = s;
    }
    return farAway(d, 900.0f, 1.8f, 0.45f, 0.62f);
}

// Vend: the spiral motor (a 96 Hz buzz with three harmonics, pulsing at the
// 2.5 Hz the spiral turns) for 0.85 s, the drop (a 70 Hz thud and a noise
// burst) at 0.95 s, then 0.35 s of wrapper crinkle (sparse 2-5 kHz clicks).
Pcm makeVend()
{
    Rng r(0x5AC1ULL);
    Pcm d((int)(1.6f * SAMPLE_RATE));
    float lp = 0, hp = 0, prev = 0;
    for (int i = 0; i < (int)d.size(); i++) {
        float t = (float)i / SAMPLE_RATE;
        float x = r.f01() * 2.0f - 1.0f;
        lp += 0.2f * (x - lp);
        hp = 0.7f * (hp + x - prev); prev = x;
        float s = 0;
        if (t < 0.85f) {
            float env = fminf(1.0f, t * 40.0f) * fminf(1.0f, (0.85f - t) * 40.0f);
            float pulse = 0.7f + 0.3f * sinf(TAU * 2.5f * t);
            float buzz = sinf(TAU * 96.0f * t) + 0.5f * sinf(TAU * 192.0f * t) + 0.3f * sinf(TAU * 288.0f * t)
                       + 0.2f * sinf(TAU * 384.0f * t);
            s += env * pulse * (buzz * 0.22f + lp * 0.12f);
        }
        float u = t - 0.95f;
        if (u > 0) s += (1.0f - expf(-u * 900.0f)) * expf(-u * 28.0f) * (sinf(TAU * 70.0f * u) * 0.9f + lp * 0.8f);
        float c = t - 1.08f;
        if (c > 0 && c < 0.35f && r.f01() < 0.03f) s += hp * 0.9f * (1.0f - c / 0.35f);
        d[i] = (short)(clampf1(tanhf(s * 1.4f)) * 28000);
    }
    return d;
}

// Whistle: a pea whistle, two blasts (0.22 s and 0.75 s). A 2.9 kHz tone whose
// pitch and level the pea trills at 26 Hz, over breath noise.
Pcm makeWhistle()
{
    Rng r(0x9EA1ULL);
    Pcm d((int)(1.25f * SAMPLE_RATE));
    const float blasts[2][2] = { { 0.0f, 0.22f }, { 0.36f, 1.11f } };
    float phase = 0, hp = 0, prev = 0;
    for (int i = 0; i < (int)d.size(); i++) {
        float t = (float)i / SAMPLE_RATE;
        float x = r.f01() * 2.0f - 1.0f;
        hp = 0.85f * (hp + x - prev); prev = x;
        float env = 0;
        for (const auto &b : blasts)
            if (t > b[0] && t < b[1]) env = fminf(1.0f, (t - b[0]) * 60.0f) * fminf(1.0f, (b[1] - t) * 30.0f);
        float trill = sinf(TAU * 26.0f * t);
        phase += TAU * (2900.0f + 140.0f * trill) / SAMPLE_RATE;
        float tone = sinf(phase) + 0.15f * sinf(2.0f * phase);
        float s = env * (tone * (0.72f + 0.28f * trill) * 0.7f + hp * 0.12f);
        d[i] = (short)(clampf1(s) * 26000);
    }
    return d;
}

// A float buffer to 16-bit PCM at peak `level`, with 4 ms ramps at both ends
// so it starts and ends on zero.
Pcm toPcm(const std::vector<float> &d, float level) {
    float peak = 1e-6f;
    for (float v : d) peak = fmaxf(peak, fabsf(v));
    const int n = (int)d.size();
    Pcm pcm(n);
    for (int i = 0; i < n; i++) {
        float edge = clampf1(fminf((float)i, (float)(n - 1 - i)) / (0.004f * SAMPLE_RATE));
        pcm[i] = (short)(clampf1(d[i] / peak * level * edge) * 30000.0f);
    }
    return pcm;
}

// Shush: an audience hushing, 1.6 s. Five voices, each starting 0-0.4 s in
// and lasting 0.45-0.8 s: noise through two RBJ-style resonators at
// 2.6-3.6 kHz and 5.5-6.5 kHz (decay 900 and 1400 per second), under a
// 0.12 s rise and a 0.15 s fall. roomTail (1.2 s), a third wet: the
// auditorium. Peak 0.8.
Pcm makeShush()
{
    Rng r(0x5405ULL);
    const int n = (int)(1.6f * SAMPLE_RATE);
    std::vector<float> near(n, 0.0f);
    for (int v = 0; v < 5; v++) {
        const float at = r.f01() * 0.4f, len = 0.45f + r.f01() * 0.35f, amp = 0.6f + r.f01() * 0.4f;
        const float f1 = 2600.0f + r.f01() * 1000.0f, f2 = 5500.0f + r.f01() * 1000.0f;
        const float r1 = expf(-900.0f / SAMPLE_RATE), r2 = expf(-1400.0f / SAMPLE_RATE);
        const float w1 = TAU * f1 / SAMPLE_RATE, w2 = TAU * f2 / SAMPLE_RATE;
        float a1 = 0, a2 = 0, b1 = 0, b2 = 0;
        const int i0 = (int)(at * SAMPLE_RATE), i1 = i0 + (int)(len * SAMPLE_RATE);
        for (int i = i0; i < i1 && i < n; i++) {
            const float u = (float)(i - i0) / SAMPLE_RATE;
            const float x = r.f01() * 2.0f - 1.0f;
            const float y1 = x * (1.0f - r1) * 4.0f + 2.0f * r1 * cosf(w1) * a1 - r1 * r1 * a2;
            a2 = a1; a1 = y1;
            const float y2 = x * (1.0f - r2) * 4.0f + 2.0f * r2 * cosf(w2) * b1 - r2 * r2 * b2;
            b2 = b1; b1 = y2;
            const float env = fminf(1.0f, u / 0.12f) * fminf(1.0f, (len - u) / 0.15f);
            near[i] += (y1 + 0.6f * y2) * env * amp;
        }
    }
    const std::vector<float> room = roomTail(near, 1.2f);
    std::vector<float> d(n);
    for (int i = 0; i < n; i++) d[i] = near[i] * 0.67f + room[i] * 0.33f * 2.2f;
    return toPcm(d, 0.8f);
}

// Gasp: a sharp breath in, then out. The inhale is noise through a resonator
// swept 1.4-2.6 kHz over 0.38 s with a 0.04 s attack; the exhale is 0.3 s
// through a 700-500 Hz resonator at half the level.
Pcm makeGasp()
{
    Rng r(0x6A5BULL);
    std::vector<float> d((int)(0.8f * SAMPLE_RATE));
    float y1 = 0, y2 = 0;
    for (int i = 0; i < (int)d.size(); i++) {
        float t = (float)i / SAMPLE_RATE;
        float x = r.f01() * 2.0f - 1.0f;
        float f, env;
        if (t < 0.42f) {
            f = 1400.0f + 1200.0f * (t / 0.42f);
            env = fminf(1.0f, t / 0.04f) * expf(-t * 2.5f) * fminf(1.0f, (0.42f - t) * 30.0f);
        } else {
            float u = t - 0.48f;
            f = 700.0f - 200.0f * fmaxf(0.0f, u) / 0.3f;
            env = u > 0 ? 0.5f * fminf(1.0f, u / 0.03f) * expf(-u * 7.0f) : 0.0f;
        }
        // Two-pole resonator, radius 0.97: about 300 Hz wide.
        float w = TAU * f / SAMPLE_RATE, rr = 0.97f;
        float y = x * (1.0f - rr) + 2.0f * rr * cosf(w) * y1 - rr * rr * y2;
        y2 = y1; y1 = y;
        d[i] = y * env;
    }
    return toPcm(d, 0.8f);
}

// TileCreak: a ceiling board working loose, 1.3 s. Four creaks at 0, 0.35,
// 0.7 and 1.0 s, each 0.12-0.2 s of a click train (a 3 ms noise
// burst through a resonator at 900-1300 Hz, decay 300 per second) whose rate
// slides from 40 to 90 per second, at 0.6, 0.8, 0.7 and 1.0. Under them,
// grit: 0.5 ms noise taps at random, about 60 a second, at 0.15. Peak 0.7.
Pcm makeTileCreak()
{
    Rng r(0x7C2EAULL);
    const int n = (int)(1.3f * SAMPLE_RATE);
    std::vector<float> d(n, 0.0f);
    const float at[4] = { 0.0f, 0.35f, 0.7f, 1.0f }, amp[4] = { 0.6f, 0.8f, 0.7f, 1.0f };
    for (int c = 0; c < 4; c++) {
        const float len = 0.12f + r.f01() * 0.08f, f = 900.0f + r.f01() * 400.0f;
        const float rr = expf(-300.0f / SAMPLE_RATE), w = TAU * f / SAMPLE_RATE;
        float y1 = 0, y2 = 0, next = 0, click = -1;
        const int i0 = (int)(at[c] * SAMPLE_RATE), i1 = i0 + (int)(len * SAMPLE_RATE);
        for (int i = i0; i < n && i < i1 + (int)(0.05f * SAMPLE_RATE); i++) {
            const float u = (float)(i - i0) / SAMPLE_RATE;
            if (i < i1 && u >= next) { click = u; next = u + 1.0f / (40.0f + 50.0f * u / len); }
            const float x = click >= 0 && u - click < 0.003f ? r.f01() * 2.0f - 1.0f : 0.0f;
            const float y = x * (1.0f - rr) * 6.0f + 2.0f * rr * cosf(w) * y1 - rr * rr * y2;
            y2 = y1; y1 = y;
            d[i] += y * amp[c];
        }
    }
    for (int i = 0; i < n; i++) if (r.f01() < 60.0f / SAMPLE_RATE) {
        for (int k = 0; k < (int)(0.0005f * SAMPLE_RATE) && i + k < n; k++) d[i + k] += (r.f01() * 2.0f - 1.0f) * 0.15f;
    }
    return toPcm(d, 0.7f);
}

// TileCrash: a ceiling board landing, 0.9 s. A low-passed noise thud (one-pole
// at 220 Hz, decay 18 per second) with a 90 Hz sine under it at 0.4, then the
// board breaking: 10-16 crumbles between 20 and 260 ms, each a 4 ms noise
// burst through a resonator at 1.4-3.2 kHz (decay 140 per second), and a
// fine grit of band-passed noise at 2 kHz falling away by 0.8 s. roomTail
// (0.6 s), a fifth wet. Variants differ by seed. Peak 0.85.
Pcm makeTileCrash(int variant)
{
    Rng r(0x7C2A5ULL + (uint64_t)variant * 7703u);
    const int n = (int)(0.9f * SAMPLE_RATE);
    std::vector<float> near(n, 0.0f);
    float lp = 0;
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE, x = r.f01() * 2.0f - 1.0f;
        lp += (x - lp) * (1.0f - expf(-TAU * 220.0f / SAMPLE_RATE));
        near[i] += (lp * 2.2f + sinf(TAU * 90.0f * t) * 0.4f) * expf(-t * 18.0f);
    }
    const int bits = 10 + (int)(r.f01() * 6.99f);
    for (int b = 0; b < bits; b++) {
        const float at = 0.02f + r.f01() * 0.24f, f = 1400.0f + r.f01() * 1800.0f;
        const float rr = expf(-140.0f / SAMPLE_RATE), w = TAU * f / SAMPLE_RATE, amp = 0.3f + r.f01() * 0.5f;
        float y1 = 0, y2 = 0;
        for (int i = (int)(at * SAMPLE_RATE); i < n && i < (int)((at + 0.08f) * SAMPLE_RATE); i++) {
            const float u = (float)i / SAMPLE_RATE - at;
            const float x = u < 0.004f ? r.f01() * 2.0f - 1.0f : 0.0f;
            const float y = x * (1.0f - rr) * 6.0f + 2.0f * rr * cosf(w) * y1 - rr * rr * y2;
            y2 = y1; y1 = y;
            near[i] += y * amp;
        }
    }
    float g1 = 0, g2 = 0;
    const float gr = expf(-600.0f / SAMPLE_RATE), gw = TAU * 2000.0f / SAMPLE_RATE;
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE, x = r.f01() * 2.0f - 1.0f;
        const float y = x * (1.0f - gr) * 3.0f + 2.0f * gr * cosf(gw) * g1 - gr * gr * g2;
        g2 = g1; g1 = y;
        near[i] += y * 0.25f * clampf(1.0f - t / 0.8f, 0.0f, 1.0f) * fminf(1.0f, t / 0.03f);
    }
    const std::vector<float> room = roomTail(near, 0.6f);
    std::vector<float> d(n);
    for (int i = 0; i < n; i++) d[i] = near[i] * 0.8f + room[i] * 0.2f * 2.2f;
    return toPcm(d, 0.85f);
}

// HoldBreath: a quick breath in through the mouth, then the throat closing.
// Noise through a resonator swept 900-1700 Hz over 0.22 s with a 0.02 s
// attack, stopped short by a 6 ms click low-passed at about 1 kHz. Quieter
// and shorter than the gasp, which is the same breath let out too late.
Pcm makeHoldBreath()
{
    Rng r(0xB4EAULL);
    std::vector<float> d((int)(0.34f * SAMPLE_RATE));
    float y1 = 0, y2 = 0, lp = 0;
    for (int i = 0; i < (int)d.size(); i++) {
        float t = (float)i / SAMPLE_RATE;
        float x = r.f01() * 2.0f - 1.0f;
        float f = 900.0f + 800.0f * fminf(1.0f, t / 0.22f);
        float env = t < 0.24f ? fminf(1.0f, t / 0.02f) * (0.6f + 0.4f * t / 0.24f) * fminf(1.0f, (0.24f - t) * 60.0f) : 0.0f;
        float w = TAU * f / SAMPLE_RATE, rr = 0.965f;
        float y = x * (1.0f - rr) + 2.0f * rr * cosf(w) * y1 - rr * rr * y2;
        y2 = y1; y1 = y;
        float ct = t - 0.245f;   // the throat closing
        lp += 0.13f * (x - lp);
        float click = ct > 0 && ct < 0.006f ? lp * 2.5f * (1.0f - ct / 0.006f) : 0.0f;
        d[i] = y * env + click;
    }
    return toPcm(d, 0.6f);
}

// NotePaper: a sheet of paper pulled off a pin and unfolded, 0.5 s. Five
// grains at 0, 60, 130, 220 and 310 ms, each 40-70 ms of noise through a
// two-pole resonator at 2.2-4.5 kHz (pole radius 0.9) with a 3 ms attack and
// an exponential decay, plus the same noise one-pole low-passed at 600 Hz at
// 0.3 for the sheet's body; then 34 crackles, each a 0.4 ms noise burst into
// a resonator at 5-7.5 kHz (pole radius 0.97), at random times in 0-0.42 s.
// Peak 0.6.
Pcm makeNotePaper()
{
    Rng r(0x9A9E5ULL);
    const int n = (int)(0.5f * SAMPLE_RATE);
    std::vector<float> d(n, 0.0f);
    const float starts[5] = { 0.0f, 0.06f, 0.13f, 0.22f, 0.31f };
    for (float st : starts) {
        const float len = 0.04f + 0.03f * r.f01(), f = 2200.0f + 2300.0f * r.f01(), amp = 0.6f + 0.4f * r.f01();
        const float w = TAU * f / SAMPLE_RATE, rr = 0.9f;
        float y1 = 0, y2 = 0, lp = 0;
        const int i0 = (int)(st * SAMPLE_RATE), i1 = std::min(n, i0 + (int)((len + 0.03f) * SAMPLE_RATE));
        for (int i = i0; i < i1; i++) {
            const float t = (float)(i - i0) / SAMPLE_RATE, x = r.f01() * 2.0f - 1.0f;
            const float env = amp * fminf(1.0f, t / 0.003f) * expf(-t * 3.0f / len);
            const float y = x * (1.0f - rr) + 2.0f * rr * cosf(w) * y1 - rr * rr * y2;
            y2 = y1; y1 = y;
            lp += (x - lp) * (1.0f - expf(-TAU * 600.0f / SAMPLE_RATE));
            d[i] += (y * 3.0f + lp * 0.3f) * env;
        }
    }
    for (int c = 0; c < 34; c++) {
        const int i0 = (int)(r.f01() * 0.42f * SAMPLE_RATE);
        const float f = 5000.0f + 2500.0f * r.f01(), w = TAU * f / SAMPLE_RATE, rr = 0.97f, amp = 0.3f + 0.5f * r.f01();
        float y1 = 0, y2 = 0;
        const int burst = (int)(0.0004f * SAMPLE_RATE) + 1, i1 = std::min(n, i0 + (int)(0.02f * SAMPLE_RATE));
        for (int i = i0; i < i1; i++) {
            const float x = i - i0 < burst ? (r.f01() * 2.0f - 1.0f) : 0.0f;
            const float y = x * (1.0f - rr) + 2.0f * rr * cosf(w) * y1 - rr * rr * y2;
            y2 = y1; y1 = y;
            d[i] += y * amp * 2.5f;
        }
    }
    return toPcm(d, 0.6f);
}

// LightSwitch: a wall rocker switch, 0.12 s. Two clicks: the press at 5 ms
// (a 1.2 ms noise burst into two-pole resonators at 3.4 kHz, pole radius
// 0.985, and 1.6 kHz, 0.97) and the snap over centre at 23 ms (a 0.8 ms burst
// into 4.6 kHz, 0.985, and 2.2 kHz, 0.975, 1.3 times as loud), each with the
// same burst one-pole low-passed at 700 Hz at 0.4 for the plate against the
// wall. Both start after toPcm's 4 ms fade-in. Peak 0.7.
Pcm makeLightSwitch()
{
    Rng r(0x5A17CULL);
    const int n = (int)(0.12f * SAMPLE_RATE);
    std::vector<float> d(n, 0.0f);
    struct Click { float at, burst, amp, f1, r1, f2, r2; };
    const Click clicks[2] = { { 0.005f, 0.0012f, 1.0f, 3400.0f, 0.985f, 1600.0f, 0.97f },
                              { 0.023f, 0.0008f, 1.3f, 4600.0f, 0.985f, 2200.0f, 0.975f } };
    for (const Click &c : clicks) {
        const int i0 = (int)(c.at * SAMPLE_RATE), burst = (int)(c.burst * SAMPLE_RATE) + 1;
        const float w1 = TAU * c.f1 / SAMPLE_RATE, w2 = TAU * c.f2 / SAMPLE_RATE;
        const float lpk = 1.0f - expf(-TAU * 700.0f / SAMPLE_RATE);
        float a1 = 0, a2 = 0, b1 = 0, b2 = 0, lp = 0;
        for (int i = i0; i < n; i++) {
            const float x = i - i0 < burst ? (r.f01() * 2.0f - 1.0f) : 0.0f;
            const float ya = x * (1.0f - c.r1) + 2.0f * c.r1 * cosf(w1) * a1 - c.r1 * c.r1 * a2;
            a2 = a1; a1 = ya;
            const float yb = x * (1.0f - c.r2) + 2.0f * c.r2 * cosf(w2) * b1 - c.r2 * c.r2 * b2;
            b2 = b1; b1 = yb;
            lp += (x - lp) * lpk;
            d[i] += c.amp * (ya * 6.0f + yb * 3.0f + lp * 0.4f);
        }
    }
    return toPcm(d, 0.7f);
}

// GlassStep: a shoe on broken tube glass, 0.3 s. A low-passed noise thud
// (one-pole at 300 Hz, decay 40 per second) for the heel, then 9-14 cracks
// between 5 and 160 ms, each a 1.5 ms noise burst into two resonators at
// 2.6-5.8 kHz and 1.4-1.9 times that (decay 90-160 per second), each 0.85 as
// loud as the last, then six grit taps of 0.5 ms out to 0.26 s. Variants
// differ by seed. Peak 0.8.
Pcm makeGlassStep(int variant)
{
    Rng r(0x61A55ULL + (uint64_t)variant * 7919u);
    const int n = (int)(0.3f * SAMPLE_RATE);
    std::vector<float> d(n, 0.0f);
    float lp = 0;
    for (int i = 0; i < (int)(0.08f * SAMPLE_RATE); i++) {   // the heel
        const float t = (float)i / SAMPLE_RATE, x = r.f01() * 2.0f - 1.0f;
        lp += (x - lp) * (1.0f - expf(-TAU * 300.0f / SAMPLE_RATE));
        d[i] += lp * 1.6f * expf(-t * 40.0f);
    }
    const int cracks = 9 + (int)(r.f01() * 5.99f);
    float amp = 0.9f;
    for (int c = 0; c < cracks; c++) {
        const float at = 0.005f + r.f01() * 0.155f, f = 2600.0f + r.f01() * 3200.0f, f2 = f * (1.4f + r.f01() * 0.5f);
        const float dk = 90.0f + r.f01() * 70.0f;
        const int i0 = (int)(at * SAMPLE_RATE);
        for (int i = i0; i < n && i < i0 + (int)(0.05f * SAMPLE_RATE); i++) {
            const float u = (float)(i - i0) / SAMPLE_RATE;
            const float burst = u < 0.0015f ? (r.f01() * 2.0f - 1.0f) * (1.0f - u / 0.0015f) : 0.0f;
            d[i] += amp * (burst * 0.6f + (0.5f * sinf(TAU * f * u) + 0.3f * sinf(TAU * f2 * u)) * expf(-u * dk));
        }
        amp *= 0.85f;
    }
    for (int g = 0; g < 6; g++) {   // grit settling
        const int i0 = (int)((0.12f + r.f01() * 0.14f) * SAMPLE_RATE);
        for (int i = i0; i < n && i < i0 + (int)(0.0005f * SAMPLE_RATE); i++) d[i] += (r.f01() * 2.0f - 1.0f) * 0.25f;
    }
    return toPcm(d, 0.8f);
}

// Choke: air escaping under water. Five to eight bubbles in 0.6 s, each a sine
// chirping up from 260-520 Hz by half again over 25-45 ms, over noise
// low-passed at about 400 Hz. Variants differ by seed.
Pcm makeChoke(int variant)
{
    Rng r(0xC40CULL + (uint64_t)variant * 977u);
    std::vector<float> d((int)(0.75f * SAMPLE_RATE));
    int n = 5 + (int)(r.f01() * 3.99f);
    for (int b = 0; b < n; b++) {
        float at = 0.02f + r.f01() * 0.55f, len = 0.025f + r.f01() * 0.02f;
        float f0 = 260.0f + r.f01() * 260.0f, amp = 0.5f + r.f01() * 0.5f, ph = 0;
        int i0 = (int)(at * SAMPLE_RATE), i1 = i0 + (int)(len * SAMPLE_RATE);
        for (int i = i0; i < i1 && i < (int)d.size(); i++) {
            float u = (float)(i - i0) / SAMPLE_RATE;
            ph += TAU * f0 * (1.0f + 0.5f * u / len) / SAMPLE_RATE;
            d[i] += sinf(ph) * amp * fminf(1.0f, u * 400.0f) * expf(-u * 90.0f);
        }
    }
    float lp = 0;
    for (int i = 0; i < (int)d.size(); i++) {
        float t = (float)i / SAMPLE_RATE;
        lp += 0.055f * ((r.f01() * 2.0f - 1.0f) - lp);
        d[i] += lp * 0.9f * fminf(1.0f, t / 0.03f) * expf(-t * 4.0f);
    }
    return toPcm(d, 0.7f);
}

// A door. Variant 0, shut: a latch click (noise and a 2.1 kHz ring, 12 ms)
// then the leaf meeting the frame, a 95 Hz thud and a 210 Hz panel mode over
// 0.18 s. Variant 1, opened: the latch, then 0.35 s of hinge creak, noise
// through a 230-300 Hz resonance swept up. Variant 2, opened by the hunter: a harder
// thud at 80 Hz with 0.25 s of broadband splintering.
Pcm makeDoorShut(int variant)
{
    Rng r(0xD0035ULL + (uint64_t)variant * 811u);
    std::vector<float> d((int)((variant == 1 ? 0.55f : 0.45f) * SAMPLE_RATE));
    float bp1 = 0, bp2 = 0, lp = 0;
    const float hitAt = variant == 1 ? 0.0f : 0.03f;
    for (int i = 0; i < (int)d.size(); i++) {
        float t = (float)i / SAMPLE_RATE;
        float x = r.f01() * 2.0f - 1.0f;
        lp += 0.08f * (x - lp);
        float latch = (x * 0.5f + sinf(TAU * 2100.0f * t) * 0.6f) * expf(-t * 400.0f) * 0.5f;
        float s = latch;
        if (variant == 1) {
            float u = t - 0.04f;
            if (u > 0.0f) {
                // Two-pole resonator on noise, its centre swept 230 -> 300 Hz.
                float f = 230.0f + 70.0f * fminf(u / 0.35f, 1.0f), q = 0.985f;
                float w = TAU * f / SAMPLE_RATE;
                float y = x * 0.08f + 2.0f * q * cosf(w) * bp1 - q * q * bp2;
                bp2 = bp1; bp1 = y;
                s += y * expf(-fmaxf(0.0f, u - 0.3f) * 25.0f);
            }
        } else {
            float u = t - hitAt;
            if (u > 0.0f) {
                float f0 = variant == 2 ? 80.0f : 95.0f;
                float env = (1.0f - expf(-u * 900.0f)) * expf(-u * (variant == 2 ? 14.0f : 22.0f));
                s += env * (sinf(TAU * f0 * u) * 1.2f + sinf(TAU * 210.0f * u) * 0.35f + lp * 2.5f);
                if (variant == 2) s += x * 0.9f * expf(-u * 9.0f) * (0.5f + 0.5f * sinf(TAU * 37.0f * u));
            }
        }
        d[i] = s;
    }
    return toPcm(d, variant == 2 ? 0.80f : 0.62f);
}

// The hunter knocking on a shut door: a 70-90 Hz thud, the panel's
// 180 Hz mode and the frame's rattle, 0.32 s. Each variant has its own pitch.
Pcm makeDoorKnock(int variant)
{
    Rng r(0xBA26ULL + (uint64_t)variant * 557u);
    std::vector<float> d((int)(0.32f * SAMPLE_RATE));
    const float f0 = 70.0f + variant * 9.0f + r.f01() * 4.0f;
    float lp = 0;
    for (int i = 0; i < (int)d.size(); i++) {
        float t = (float)i / SAMPLE_RATE;
        float x = r.f01() * 2.0f - 1.0f;
        lp += 0.10f * (x - lp);
        float env = (1.0f - expf(-t * 700.0f)) * expf(-t * 16.0f);
        float rattle = x * 0.25f * expf(-t * 30.0f) * (0.5f + 0.5f * sinf(TAU * 23.0f * t));
        d[i] = env * (sinf(TAU * f0 * t) * 1.3f + sinf(TAU * 180.0f * t) * 0.4f + lp * 2.0f) + rattle;
    }
    return toPcm(d, 0.75f);
}

// Floor groan (rotten patch): a low resonant groan with a stick-slip stutter
// over it and no final impact, so it does not sound finished.
Pcm makeFloorGroan() {
    int n = (int)(1.30f * SAMPLE_RATE);
    Pcm d(n);
    Rng r(0x50F7ULL);
    float lp = 0, lp2 = 0;
    for (int i = 0; i < n; i++) {
        float t = i / (float)SAMPLE_RATE;
        float wn = r.f01() * 2 - 1;
        lp += 0.08f * (wn - lp);        // low-passed noise body
        lp2 += 0.35f * (wn - lp2);
        // stick-slip gating; the rate rises over the clip so it does not sound
        // like a loop
        float ph = t * (5.0f + 6.0f * t); ph -= floorf(ph);
        float slip = ph < 0.22f ? 1.0f : 0.25f;
        float body = (sinf(TAU * (74.0f - 12.0f * t) * t) * 0.55f
                    + sinf(TAU * (113.0f - 18.0f * t) * t) * 0.25f) * slip;
        float fibre = (lp2 - lp) * 0.30f * slip;          // high band noise
        float env = (1.0f - expf(-t * 12.0f)) * (t < 1.12f ? 1.0f : expf(-(t - 1.12f) * 14.0f));
        d[i] = (short)(clampf1(tanhf((body + lp * 1.4f + fibre) * 1.25f)) * env * 26000);
    }
    return d;
}

} // namespace

// Soft liquid movement and three short swallows, synchronized with heldCan (port/held.h).
// Smooth attacks avoid the old full-amplitude noise discontinuity; integrating
// frequency keeps the bubble pitch from reversing into an electronic bass chirp.
Pcm gulpPcm() {
    const int n=(int)(1.55f*SAMPLE_RATE);
    Pcm d(n);
    Rng r(0xA1B0ULL);
    float low=0, smooth=0, phase[3]={}, bubble[3]={};
    for (int i=0;i<n;++i) {
        float t=i/(float)SAMPLE_RATE;
        float noise=r.f01()*2-1;
        low+=0.045f*(noise-low);
        smooth+=0.012f*(low-smooth);
        float sig=0;
        for (int g=0;g<3;++g) {
            float gt=t-(0.40f+g*0.36f);
            if (gt<0 || gt>0.26f) continue;
            float env=sinf(HALF_TURN*gt/0.26f);
            env*=env;
            float freq=310.0f+g*37.0f-90.0f*gt/0.26f;
            phase[g]+=TAU*freq/SAMPLE_RATE;
            bubble[g]+=TAU*(610.0f+70*sinf(gt*31+g))/SAMPLE_RATE;
            // Mostly filtered liquid noise, with restrained, irregular bubbles.
            float wet=(low-smooth)*0.48f+smooth*0.22f;
            float throat=sinf(phase[g])*0.035f*(0.65f+0.35f*sinf(gt*47));
            float bubbles=sinf(bubble[g])*0.025f*expf(-gt*18);
            sig+=(wet+throat+bubbles)*env*(1-g*0.12f);
        }
        d[i]=(short)(clampf1(sig)*26000);
    }
    return d;
}

// The tape voice: a pulse train through two formant resonators, in syllables
// and phrases with pauses, under tape hiss, pitch wobble and dropouts. Not
// intelligible on purpose.
//
// The deck loops it for the length of a tape, so it starts and ends in a pause
// and the seam is crossfaded.
Pcm tapeVoicePcm() {
    const int SR = SAMPLE_RATE;
    const float LEN = 7.5f;
    const int n = (int)(LEN * SR);
    Pcm d(n);
    Rng r(0x7A9E4D02ULL);

    // ---- phrasing first: a syllable is a pitch, two formants and an envelope;
    // phrases are runs of syllables with pauses between them.
    struct Syl { float t0, t1, f0, F1, F2, amp; };
    const int MAXSYL = 96;
    Syl syl[MAXSYL];
    int nsyl = 0;
    float cur = 0.30f;                            // starts in silence, so the loop seam is in a pause
    while (cur < LEN - 0.70f && nsyl < MAXSYL) {
        int words = 2 + (int)(r.f01() * 4.0f);
        float base = 96.0f + r.f01() * 26.0f;     // this phrase's base pitch
        for (int i = 0; i < words && cur < LEN - 0.70f && nsyl < MAXSYL; i++) {
            float dur = 0.10f + r.f01() * 0.16f;
            // pitch falls over each phrase
            float fall = 1.0f - 0.16f * (i / (float)words);
            Syl &s = syl[nsyl++];
            s.t0 = cur; s.t1 = cur + dur;
            s.f0 = base * fall * (0.94f + r.f01() * 0.12f);
            // F1/F2 pairs, roughly matching real vowels
            s.F1 = 300.0f + r.f01() * 480.0f;
            s.F2 = 1000.0f + r.f01() * 1150.0f;
            s.amp = 0.72f + r.f01() * 0.28f;
            cur = s.t1 + 0.012f + r.f01() * 0.045f;
        }
        cur += 0.34f + r.f01() * 0.62f;           // pause between phrases
    }

    // dropouts: short gaps in the signal
    const int NDROP = 5;
    float dropT[NDROP], dropL[NDROP];
    for (int i = 0; i < NDROP; i++) { dropT[i] = r.f01() * LEN; dropL[i] = 0.03f + r.f01() * 0.09f; }

    std::vector<float> tmp(n);
    // two 2-pole resonators (the formants), one shared lowpass for the hiss bed
    float y1a = 0, y2a = 0, y1b = 0, y2b = 0, hissLp = 0, phase = 0, dcx = 0, dcy = 0;
    int si = 0;
    float peak = 1e-6f;
    for (int i = 0; i < n; i++) {
        float t = i / (float)SR;
        // wow and flutter
        float wow = 1.0f + 0.013f * sinf(TAU * 2.9f * t) + 0.006f * sinf(TAU * 0.63f * t);

        while (si < nsyl && t > syl[si].t1) si++;
        float voice = 0.0f;
        if (si < nsyl && t >= syl[si].t0) {
            const Syl &s = syl[si];
            float u = (t - s.t0) / (s.t1 - s.t0);
            // envelope: quick on, slower off, so syllables run into each other
            float env = clampf1(fminf(u / 0.16f, (1.0f - u) / 0.34f)) * s.amp;

            // source: a sawtooth plus a little noise, through the formant filters
            phase += s.f0 * wow / SR;
            phase -= floorf(phase);
            float src = (2.0f * phase - 1.0f) * 0.75f + (r.f01() * 2.0f - 1.0f) * 0.10f;
            src *= env;

            // resonator: y = x + 2rcos(w)y1 - r^2 y2, one per formant
            const float ra = 0.976f, rb = 0.962f;
            float wa = TAU * s.F1 * wow / SR, wb = TAU * s.F2 * wow / SR;
            float ya = src + 2.0f * ra * cosf(wa) * y1a - ra * ra * y2a;
            y2a = y1a; y1a = ya;
            float yb = src + 2.0f * rb * cosf(wb) * y1b - rb * rb * y2b;
            y2b = y1b; y1b = yb;
            voice = (ya * (1.0f - ra * ra) * 1.9f + yb * (1.0f - rb * rb) * 1.1f);
        } else {
            // let the filters decay rather than cutting to zero
            y1a *= 0.995f; y2a *= 0.995f; y1b *= 0.995f; y2b *= 0.995f;
        }

        // tape hiss plus a little mains hum
        float wn = r.f01() * 2.0f - 1.0f;
        hissLp += 0.30f * (wn - hissLp);
        float bed = hissLp * 0.075f + sinf(TAU * 50.0f * t) * 0.010f;

        float drop = 1.0f;
        for (int k = 0; k < NDROP; k++) {
            float dt2 = t - dropT[k];
            if (dt2 > 0 && dt2 < dropL[k]) drop *= 0.12f;
        }

        float s2 = voice * drop * 0.85f + bed;
        // DC block, so the resonators do not drift off centre
        dcy = s2 - dcx + 0.995f * dcy; dcx = s2;
        tmp[i] = dcy;
        float av = fabsf(dcy);
        if (av > peak) peak = av;
    }

    // crossfade the seam so looping the clip doesn't click
    const int XF = (int)(0.05f * SR);
    for (int i = 0; i < XF; i++) {
        float m = i / (float)XF;
        tmp[i] = tmp[i] * m + tmp[n - XF + i] * (1.0f - m);
    }
    float g = 0.86f / peak;
    for (int i = 0; i < n; i++) d[i] = (short)(clampf1(tmp[i] * g) * 30000);
    return d;
}

// A slot machine's beep: a square wave softened by its third harmonic only,
// as a cheap speaker plays it.
static float slotBeep(float hz, float t) {
    return sinf(TAU * hz * t) + 0.33f * sinf(3.0f * TAU * hz * t);
}

// A coin landing in a metal tray: three inharmonic partials, 2.6-5.6 kHz,
// gone in about 60 ms.
static float coinClink(float hz, float t) {
    if (t < 0) return 0;
    float env = (1.0f - expf(-t * 4000.0f)) * expf(-t * 70.0f);
    return env * (sinf(TAU * hz * t) + 0.6f * sinf(TAU * hz * 1.47f * t) + 0.35f * sinf(TAU * hz * 2.13f * t));
}

// GiftOpen: 0.55 s, wrapping paper torn off. Four rips starting at 0, 90,
// 200 and 330 ms, 60-110 ms each: noise through an RBJ band-pass at 2.8 kHz
// (Q 0.8), plus crackle (single-sample impulses 2-6 ms apart) through a
// one-pole high-pass at 1.5 kHz, with a 3 ms attack and a decay to e^-3 at
// the rip's end. roomTail (0.5 s, 0.15 wet). Peak 0.6.
Pcm makeGiftOpen()
{
    const int n = (int)(0.55f * SAMPLE_RATE);
    Rng r(0x61F70ULL);
    std::vector<float> near(n, 0.0f);
    const float w = TAU * 2800.0f / SAMPLE_RATE, alpha = sinf(w) / (2.0f * 0.8f), a0 = 1.0f + alpha;
    const float b0 = alpha / a0, a1 = -2.0f * cosf(w) / a0, a2 = (1.0f - alpha) / a0;
    const float hp = expf(-TAU * 1500.0f / SAMPLE_RATE);
    const float START[4] = { 0.0f, 0.09f, 0.2f, 0.33f };
    for (int rip = 0; rip < 4; rip++) {
        const float len = 0.06f + 0.05f * r.f01();
        const int i0 = (int)(START[rip] * SAMPLE_RATE), i1 = std::min(n, i0 + (int)(len * SAMPLE_RATE));
        float x1 = 0, x2 = 0, y1 = 0, y2 = 0, hx = 0, hy = 0;
        int nextTick = i0;
        for (int i = i0; i < i1; i++) {
            const float u = (float)(i - i0) / SAMPLE_RATE;
            const float env = fminf(u / 0.003f, 1.0f) * expf(-3.0f * u / len);
            const float x = r.f01() * 2.0f - 1.0f;
            const float y = b0 * x - b0 * x2 - a1 * y1 - a2 * y2;
            x2 = x1; x1 = x; y2 = y1; y1 = y;
            float tick = 0;
            if (i >= nextTick) { tick = (r.f01() * 2.0f - 1.0f) * 1.5f; nextTick = i + (int)((0.002f + 0.004f * r.f01()) * SAMPLE_RATE); }
            hy = hp * (hy + tick - hx); hx = tick;
            near[i] += (y * 2.0f + hy) * env;
        }
    }
    const std::vector<float> room = roomTail(near, 0.5f);
    std::vector<float> mix(n);
    for (int i = 0; i < n; i++) mix[i] = near[i] * 0.85f + room[i] * 0.15f;
    return toPcm(mix, 0.6f);
}

// JackInBox: 1.9 s. Seven music-box plinks 0.13 s apart (1046.5, 1318.5,
// 1568, 1046.5, 1318.5, 1568, 1760 Hz; a sine plus its octave at 0.3,
// decaying at 12 per second). At 0.95 s a 15 ms low-passed noise pop, then
// the spring: a sine at 160 Hz whose pitch swings +-50% at 9 Hz, the swing
// and the level decaying at 2.5 and 3 per second over 0.7 s; and at 1.05 s a
// squeak, a sine rising from 900 to 1700 Hz over 0.18 s with a 30 Hz
// vibrato. roomTail (0.6 s, 0.2 wet). Peak 0.85.
Pcm makeJackInBox()
{
    const int n = (int)(1.9f * SAMPLE_RATE);
    Rng r(0x7AC40ULL);
    std::vector<float> near(n, 0.0f);
    const float NOTE[7] = { 1046.5f, 1318.5f, 1568.0f, 1046.5f, 1318.5f, 1568.0f, 1760.0f };
    for (int k = 0; k < 7; k++) {
        const int i0 = (int)(k * 0.13f * SAMPLE_RATE);
        for (int i = i0; i < n; i++) {
            const float u = (float)(i - i0) / SAMPLE_RATE;
            if (u > 0.5f) break;
            near[i] += 0.3f * (sinf(TAU * NOTE[k] * u) + 0.3f * sinf(TAU * 2.0f * NOTE[k] * u)) * expf(-u * 12.0f)
                     * fminf(u / 0.001f, 1.0f);
        }
    }
    const int pop = (int)(0.95f * SAMPLE_RATE);
    float lp = 0, ph = 0;
    for (int i = pop; i < n; i++) {
        const float u = (float)(i - pop) / SAMPLE_RATE;
        if (u < 0.015f) { lp += 0.3f * ((r.f01() * 2.0f - 1.0f) - lp); near[i] += lp * 2.5f * (1.0f - u / 0.015f); }
        if (u < 0.7f) {
            const float f = 160.0f * (1.0f + 0.5f * sinf(TAU * 9.0f * u) * expf(-2.5f * u));
            ph += TAU * f / SAMPLE_RATE;
            near[i] += 0.7f * sinf(ph) * expf(-3.0f * u) * fminf(u / 0.002f, 1.0f);
        }
    }
    const int sq = (int)(1.05f * SAMPLE_RATE);
    float sph = 0;
    for (int i = sq; i < n; i++) {
        const float u = (float)(i - sq) / SAMPLE_RATE;
        if (u > 0.18f) break;
        const float f = (900.0f + 800.0f * u / 0.18f) * (1.0f + 0.04f * sinf(TAU * 30.0f * u));
        sph += TAU * f / SAMPLE_RATE;
        near[i] += 0.3f * sinf(sph) * sinf(0.5f * TAU * u / 0.18f);
    }
    const std::vector<float> room = roomTail(near, 0.6f);
    std::vector<float> mix(n);
    for (int i = 0; i < n; i++) mix[i] = near[i] * 0.8f + room[i] * 0.2f;
    return toPcm(mix, 0.85f);
}

// CoinDrop: 0.6 s. A doubloon landing: four strikes of coinClink at
// 3.3 kHz (partials 1, 1.47 and 2.13 times), 0, 0.12, 0.21 and 0.27 s
// apart as its bounces shorten, each 0.55 times the last, then a 6 ms tap
// as it falls flat.
Pcm makeCoinDrop()
{
    std::vector<float> d((int)(0.6f * SAMPLE_RATE));
    const float at[4] = { 0.0f, 0.12f, 0.21f, 0.27f };
    const float hz[4] = { 3300.0f, 3320.0f, 3290.0f, 3310.0f };
    for (int i = 0; i < (int)d.size(); i++) {
        float t = (float)i / SAMPLE_RATE, s = 0, lv = 1.0f;
        for (int k = 0; k < 4; k++, lv *= 0.55f) s += coinClink(hz[k], t - at[k]) * lv;
        float ft = t - 0.31f;   // falling flat: a short low tap
        if (ft > 0 && ft < 0.006f) s += 0.25f * sinf(TAU * 900.0f * ft) * (1.0f - ft / 0.006f);
        d[i] = s;
    }
    return toPcm(d, 0.7f);
}

// SlotSpin: Sim::SLOT_SPIN s. The reels tick past the window (clicks at 24 Hz) under a
// quiet looping arpeggio, and stop one at a time with a clunk at 0.85, 1.15
// and 1.45 s; each stop takes a third of the ticking away.
Pcm makeSlotSpin()
{
    Rng r(0x5107ULL);
    std::vector<float> d((int)(Sim::SLOT_SPIN * SAMPLE_RATE));
    const float stops[3] = { 0.85f, 1.15f, 1.45f };
    const float notes[4] = { 523.25f, 659.25f, 783.99f, 1046.5f };
    float hp = 0, prev = 0;
    for (int i = 0; i < (int)d.size(); i++) {
        float t = (float)i / SAMPLE_RATE;
        float x = r.f01() * 2.0f - 1.0f;
        hp = 0.6f * (hp + x - prev); prev = x;
        int turning = 0;
        float s = 0;
        for (float st : stops) {
            if (t < st) turning++;
            float u = t - st;
            if (u > 0) s += (1.0f - expf(-u * 900.0f)) * expf(-u * 40.0f) * (sinf(TAU * 140.0f * u) * 0.8f + hp * 0.4f);
        }
        float tick = fmodf(t * 24.0f, 1.0f);
        s += hp * expf(-tick * 30.0f) * 0.35f * turning / 3.0f;
        float nt = t * 12.0f;
        float note = notes[(int)nt % 4], nu = (nt - floorf(nt)) / 12.0f;
        s += slotBeep(note, nu) * expf(-nu * 30.0f) * 0.10f * (turning > 0 ? 1.0f : 0.0f);
        d[i] = s;
    }
    return toPcm(d, 0.7f);
}

// SlotWin: 1.3 s. A rising run of six beeps an octave and a fifth wide, and
// coins dropping into the tray at about 16 a second for the first 0.9 s.
Pcm makeSlotWin()
{
    Rng r(0x5108ULL);
    std::vector<float> d((int)(1.3f * SAMPLE_RATE));
    const float run[6] = { 523.25f, 659.25f, 783.99f, 1046.5f, 1318.5f, 1568.0f };
    float coinT[16], coinHz[16];
    for (int c = 0; c < 16; c++) { coinT[c] = c * 0.056f + r.f01() * 0.03f; coinHz[c] = 2600.0f + r.f01() * 3000.0f; }
    for (int i = 0; i < (int)d.size(); i++) {
        float t = (float)i / SAMPLE_RATE, s = 0;
        for (int k = 0; k < 6; k++) {
            float u = t - k * 0.09f;
            if (u > 0) s += slotBeep(run[k], u) * (1.0f - expf(-u * 200.0f)) * expf(-u * (k == 5 ? 4.0f : 14.0f)) * 0.22f;
        }
        for (int c = 0; c < 16; c++) s += coinClink(coinHz[c], t - coinT[c]) * 0.30f;
        d[i] = s;
    }
    return toPcm(d, 0.8f);
}

// Jackpot: 3.2 s. An electric bell (partials at 1, 2.76 and 5.4 times
// 1.1 kHz) struck 18 times a second, a fanfare of beeps over it, and coins
// pouring for the whole clip.
Pcm makeJackpot()
{
    Rng r(0x5109ULL);
    std::vector<float> d((int)(3.2f * SAMPLE_RATE));
    const float fan[4] = { 783.99f, 1046.5f, 1318.5f, 1568.0f };
    const int NCOIN = 60;
    float coinT[NCOIN], coinHz[NCOIN];
    for (int c = 0; c < NCOIN; c++) { coinT[c] = r.f01() * 3.0f; coinHz[c] = 2400.0f + r.f01() * 3400.0f; }
    for (int i = 0; i < (int)d.size(); i++) {
        float t = (float)i / SAMPLE_RATE, s = 0;
        float strike = fmodf(t * 18.0f, 1.0f) / 18.0f;
        float bell = sinf(TAU * 1100.0f * t) + 0.5f * sinf(TAU * 3036.0f * t) + 0.25f * sinf(TAU * 5940.0f * t);
        s += bell * (0.35f + 0.65f * expf(-strike * 60.0f)) * fminf(1.0f, (3.2f - t) * 3.0f) * 0.30f;
        float nt = t * 8.0f;
        float nu = (nt - floorf(nt)) / 8.0f;
        s += slotBeep(fan[(int)nt % 4], nu) * expf(-nu * 18.0f) * 0.18f;
        for (int c = 0; c < NCOIN; c++) s += coinClink(coinHz[c], t - coinT[c]) * 0.22f;
        d[i] = s;
    }
    return toPcm(d, 0.9f);
}

// Jingle: a slot machine paying out somewhere across the floor. Each variant
// is a short beep tune with a few coins, through farAway.
Pcm makeFarJingle(int variant)
{
    Rng r(0xF1A6ULL + (uint64_t)variant * 211u);
    static const float TUNES[3][5] = {
        { 523.25f, 659.25f, 783.99f, 1046.5f, 783.99f },
        { 659.25f, 587.33f, 659.25f, 783.99f, 1046.5f },
        { 392.0f,  523.25f, 392.0f,  523.25f, 659.25f },
    };
    std::vector<float> d((int)(1.0f * SAMPLE_RATE));
    float coinT[6], coinHz[6];
    for (int c = 0; c < 6; c++) { coinT[c] = 0.5f + r.f01() * 0.4f; coinHz[c] = 2600.0f + r.f01() * 2600.0f; }
    for (int i = 0; i < (int)d.size(); i++) {
        float t = (float)i / SAMPLE_RATE, s = 0;
        int k = (int)(t / 0.11f);
        float u = t - k * 0.11f;
        if (k < 5) s += slotBeep(TUNES[variant % 3][k], u) * (1.0f - expf(-u * 300.0f)) * expf(-u * 12.0f) * 0.5f;
        for (int c = 0; c < 6; c++) s += coinClink(coinHz[c], t - coinT[c]) * 0.3f;
        d[i] = s;
    }
    return farAway(d, 1400.0f, 1.8f, 0.65f, 0.30f);
}

// Lighter: 0.9 s. The flint wheel (a dozen sharp clicks over 60 ms, a
// spark of high noise), then the flame catching as low rushing noise that
// swells and settles.
Pcm makeLighter()
{
    Rng r(0x11A7ULL);
    std::vector<float> d((int)(0.9f * SAMPLE_RATE));
    float lp = 0, hp = 0, prev = 0;
    for (int i = 0; i < (int)d.size(); i++) {
        float t = (float)i / SAMPLE_RATE;
        float x = r.f01() * 2.0f - 1.0f;
        lp += 0.04f * (x - lp);
        hp = 0.5f * (hp + x - prev); prev = x;
        float s = 0;
        if (t < 0.06f) {
            float click = fmodf(t * 200.0f, 1.0f);
            s += hp * expf(-click * 12.0f) * 0.9f;
        }
        float u = t - 0.07f;
        if (u > 0) s += lp * 6.0f * (1.0f - expf(-u * 30.0f)) * (0.55f + 0.45f * expf(-u * 6.0f)) * fminf(1.0f, (0.9f - t) * 8.0f);
        d[i] = s;
    }
    return toPcm(d, 0.55f);
}

// LighterSpark: 0.25 s. The flint wheel of makeLighter (a dozen sharp clicks
// over 60 ms) and a thin hiss of spark that dies in 0.1 s, with no flame.
Pcm makeLighterSpark()
{
    Rng r(0x11A9ULL);
    std::vector<float> d((int)(0.25f * SAMPLE_RATE));
    float hp = 0, prev = 0;
    for (int i = 0; i < (int)d.size(); i++) {
        float t = (float)i / SAMPLE_RATE;
        float x = r.f01() * 2.0f - 1.0f;
        hp = 0.5f * (hp + x - prev); prev = x;
        float s = 0;
        if (t < 0.06f) s += hp * expf(-fmodf(t * 200.0f, 1.0f) * 12.0f) * 0.9f;
        float u = t - 0.05f;
        if (u > 0) s += hp * 0.35f * expf(-u * 30.0f);
        d[i] = s;
    }
    return toPcm(d, 0.32f);   // the clicks are the peak here, with no flame to scale against
}

// Drag: 1.1 s, Sim::DRAG_IN. Air drawn in (band noise rising slowly) and the
// paper crackling as the ember brightens: sparse clicks, denser midway.
Pcm makeDrag()
{
    Rng r(0x11A8ULL);
    std::vector<float> d((int)(Sim::DRAG_IN * SAMPLE_RATE));
    float lp = 0, lp2 = 0, hp = 0, prev = 0;
    for (int i = 0; i < (int)d.size(); i++) {
        float t = (float)i / SAMPLE_RATE, u = t / Sim::DRAG_IN;
        float x = r.f01() * 2.0f - 1.0f;
        lp += 0.25f * (x - lp); lp2 += 0.08f * (lp - lp2);
        hp = 0.6f * (hp + x - prev); prev = x;
        float breath = (lp - lp2) * sinf(u * 3.14159f) * 0.8f;
        float crackle = r.f01() < 0.004f + 0.012f * sinf(u * 3.14159f) ? hp * 0.9f : 0.0f;
        d[i] = breath + crackle;
    }
    return toPcm(d, 0.45f);
}

// Exhale: 1.2 s of breath out through the lips: band noise falling in
// pitch and level.
Pcm makeExhale()
{
    Rng r(0x11A9ULL);
    std::vector<float> d((int)(1.2f * SAMPLE_RATE));
    float lp = 0, lp2 = 0;
    for (int i = 0; i < (int)d.size(); i++) {
        float t = (float)i / SAMPLE_RATE;
        float x = r.f01() * 2.0f - 1.0f;
        float k = 0.30f - 0.18f * (t / 1.2f);
        lp += k * (x - lp); lp2 += 0.05f * (lp - lp2);
        float env = (1.0f - expf(-t * 25.0f)) * expf(-t * 1.8f);
        d[i] = (lp - lp2) * env;
    }
    return toPcm(d, 0.5f);
}

// Cough: two or three barks. Each is a burst of noise through a 400-700 Hz
// resonance with a voiced 140-180 Hz buzz under it, sharp at the start and
// gone in about 0.15 s.
Pcm makeCough(int variant)
{
    Rng r(0xC0C0ULL + (uint64_t)variant * 97u);
    const int barks = 2 + variant % 2;
    std::vector<float> d((int)(0.25f * barks * SAMPLE_RATE + 0.2f * SAMPLE_RATE));
    float starts[3], f0[3], res[3];
    for (int b = 0; b < barks; b++) {
        starts[b] = b * (0.20f + r.f01() * 0.06f);
        f0[b] = 140.0f + r.f01() * 40.0f;
        res[b] = 400.0f + r.f01() * 300.0f;
    }
    float y1 = 0, y2 = 0;
    for (int i = 0; i < (int)d.size(); i++) {
        float t = (float)i / SAMPLE_RATE, s = 0;
        float x = r.f01() * 2.0f - 1.0f;
        for (int b = 0; b < barks; b++) {
            float u = t - starts[b];
            if (u < 0 || u > 0.25f) continue;
            float env = (1.0f - expf(-u * 400.0f)) * expf(-u * (b == 0 ? 16.0f : 20.0f));
            float rr = 0.97f, w = TAU * res[b] / SAMPLE_RATE;   // a two-pole resonator on the noise
            float y = x * 0.3f + 2.0f * rr * cosf(w) * y1 - rr * rr * y2;
            y2 = y1; y1 = y;
            s += env * (y * 0.5f + sinf(TAU * f0[b] * u) * 0.35f * expf(-u * 10.0f));
        }
        d[i] = s;
    }
    return toPcm(d, 0.75f);
}

// Shoe on grass (Level 94): a heel thud (white noise through a two-pole
// 140 Hz low-pass, 35/s decay), then the blades: noise through RBJ band-passes
// at 3.2 kHz and 1.7 kHz (Q 0.7), rising over 15 ms and decaying at 28/s,
// and the toe's rustle 50-70 ms later at 0.6. No room tail: it is outdoors.
// Peak 0.62; 0.30 s.
Pcm makeGrassStep(uint32_t seed)
{
    struct Band {
        float b0, a1, a2, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        Band(float f, float q) {
            float w = TAU * f / SAMPLE_RATE, alpha = sinf(w) / (2.0f * q), a0 = 1.0f + alpha;
            b0 = alpha / a0;
            a1 = -2.0f * cosf(w) / a0;
            a2 = (1.0f - alpha) / a0;
        }
        float operator()(float x) {   // b1 = 0, b2 = -b0
            float y = b0 * x - b0 * x2 - a1 * y1 - a2 * y2;
            x2 = x1; x1 = x; y2 = y1; y1 = y;
            return y;
        }
    };
    Rng r((uint64_t)seed * 2000u + 13u);
    const float toeDelay = 0.05f + r.f01() * 0.02f, detune = 0.9f + r.f01() * 0.2f;
    const int n = (int)(0.30f * SAMPLE_RATE);
    Band hiB(3200.0f * detune, 0.7f), midB(1700.0f * detune, 0.7f);
    const float k = 1.0f - expf(-TAU * 140.0f / SAMPLE_RATE);
    float thudA = 0, thudB = 0;
    std::vector<float> d(n);
    for (int i = 0; i < n; i++) {
        float t = (float)i / SAMPLE_RATE, tt = t - toeDelay;
        float x = r.f01() * 2.0f - 1.0f;
        thudA += k * (x - thudA);
        thudB += k * (thudA - thudB);
        float blades = hiB(x) + midB(x) * 0.5f;
        float heelEnv = (1.0f - expf(-t * 1000.0f)) * expf(-t * 35.0f);
        float rustle = (1.0f - expf(-t / 0.015f)) * expf(-t * 28.0f);
        float toe = tt > 0.0f ? 0.6f * (1.0f - expf(-tt / 0.015f)) * expf(-tt * 28.0f) : 0.0f;
        d[i] = thudB * 9.0f * heelEnv + blades * (rustle + toe);
    }
    return toPcm(d, 0.62f);
}

// GlassBreak: 1.4 s, a window pane smashed. An 8 ms noise burst through a
// one-pole high-pass at 2 kHz and a 90 Hz thump decaying at 20 per second;
// then 40 shards landing over 0.9 s, more of them early, each three sines at
// 1, 2.32 and 4.25 times a random 2.5-6 kHz, decaying at 40-80 per second and
// quieter the later they land. roomTail (0.6 s, 0.2 wet). Peak 0.9.
Pcm makeGlassBreak()
{
    const int n = (int)(1.4f * SAMPLE_RATE);
    Rng r(0x61A55ULL);
    std::vector<float> near(n, 0.0f);
    const float hp = expf(-TAU * 2000.0f / SAMPLE_RATE);
    float hx = 0, hy = 0;
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE;
        float v = 0.8f * sinf(TAU * 90.0f * t) * expf(-20.0f * t) * fminf(t / 0.001f, 1.0f);
        if (t < 0.008f) {
            const float x = (r.f01() * 2.0f - 1.0f) * (1.0f - t / 0.008f);
            hy = hp * (hy + x - hx); hx = x;
            v += hy * 2.5f;
        }
        near[i] += v;
    }
    const float RATIO[3] = { 1.0f, 2.32f, 4.25f }, AMP[3] = { 1.0f, 0.5f, 0.25f };
    for (int s = 0; s < 40; s++) {
        const float u0 = r.f01(), t0 = 0.004f + 0.9f * u0 * u0;
        const float f0 = 2500.0f + 3500.0f * r.f01(), decay = 40.0f + 40.0f * r.f01();
        const float amp = (0.12f + 0.1f * r.f01()) * (1.0f - 0.7f * t0 / 0.9f);
        const int i0 = (int)(t0 * SAMPLE_RATE);
        for (int i = i0; i < n; i++) {
            const float u = (float)(i - i0) / SAMPLE_RATE;
            if (u > 0.12f) break;
            float v = 0;
            for (int m = 0; m < 3; m++) v += AMP[m] * sinf(TAU * f0 * RATIO[m] * u);
            near[i] += amp * v * expf(-decay * u) * fminf(u / 0.0005f, 1.0f);
        }
    }
    const std::vector<float> room = roomTail(near, 0.6f);
    std::vector<float> mix(n);
    for (int i = 0; i < n; i++) mix[i] = near[i] * 0.8f + room[i] * 0.2f;
    return toPcm(mix, 0.9f);
}

// The Animation's stop-motion camera: the shutter (white noise through an RBJ
// band-pass at 3.2 kHz, Q 1.2, decaying at 900/s), then the film advancing:
// three ratchet clicks 22-30 ms apart at 2.2 kHz, each at 0.45 of the one
// before. 0.14 s, peak 0.6.
Pcm makeShutter(int variant)
{
    Rng r((uint64_t)variant * 1000u + 41u);
    const int n = (int)(0.14f * SAMPLE_RATE);
    const float gap = 0.022f + 0.004f * variant;
    std::vector<float> d(n);
    auto bandOf = [](float f, float q, float &b0, float &a1, float &a2) {
        float w = TAU * f / SAMPLE_RATE, alpha = sinf(w) / (2.0f * q), a0 = 1.0f + alpha;
        b0 = alpha / a0; a1 = -2.0f * cosf(w) / a0; a2 = (1.0f - alpha) / a0;
    };
    float sb0, sa1, sa2, rb0, ra1, ra2;
    bandOf(3200.0f, 1.2f, sb0, sa1, sa2);
    bandOf(2200.0f + 150.0f * variant, 2.0f, rb0, ra1, ra2);
    float sx1 = 0, sx2 = 0, sy1 = 0, sy2 = 0, rx1 = 0, rx2 = 0, ry1 = 0, ry2 = 0;
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE, x = r.f01() * 2.0f - 1.0f;
        float s = sb0 * x - sb0 * sx2 - sa1 * sy1 - sa2 * sy2; sx2 = sx1; sx1 = x; sy2 = sy1; sy1 = s;
        float k = rb0 * x - rb0 * rx2 - ra1 * ry1 - ra2 * ry2; rx2 = rx1; rx1 = x; ry2 = ry1; ry1 = k;
        float ratchet = 0;
        for (int c = 0; c < 3; c++) {
            const float tc = t - 0.03f - c * gap;
            if (tc > 0) ratchet += powf(0.45f, (float)c) * expf(-tc * 600.0f);
        }
        d[i] = s * expf(-t * 900.0f) * 3.0f + k * ratchet * 2.0f;
    }
    return toPcm(d, 0.6f);
}

// DrainRun: 1.6 s of a pool drain running, played every Sim::DRAIN_GURGLE_GAP
// s on alternating variants. Noise through two one-pole low-passes at 320 Hz,
// its level swaying at 2.6 Hz (0.6 to 1.0), and 14 bubbles at random times:
// each a sine rising from 250-700 Hz to 1.6 times that over 40 ms, decaying
// at 60 per second. 0.15 s fades at both ends, so overlapping plays join.
// roomTail (0.9 s, 0.3 wet) for a tiled hall. Peak 0.6.
Pcm makeDrainRun(int variant)
{
    const int n = (int)(1.6f * SAMPLE_RATE);
    Rng r(0xD4A10ULL + variant);
    std::vector<float> near(n, 0.0f);
    const float k = 1.0f - expf(-TAU * 320.0f / SAMPLE_RATE);
    float a = 0, b = 0;
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE;
        a += k * ((r.f01() * 2.0f - 1.0f) - a);
        b += k * (a - b);
        near[i] = b * 2.2f * (0.8f + 0.2f * sinf(TAU * 2.6f * t + variant * 1.7f));
    }
    for (int m = 0; m < 14; m++) {
        const float t0 = 0.05f + 1.45f * r.f01(), f0 = 250.0f + 450.0f * r.f01(), amp = 0.12f + 0.12f * r.f01();
        const int i0 = (int)(t0 * SAMPLE_RATE);
        float ph = 0;
        for (int i = i0; i < n; i++) {
            const float u = (float)(i - i0) / SAMPLE_RATE;
            if (u > 0.09f) break;
            ph += TAU * f0 * (1.0f + 0.6f * fminf(u / 0.04f, 1.0f)) / SAMPLE_RATE;
            near[i] += amp * sinf(ph) * expf(-u * 60.0f) * fminf(u / 0.002f, 1.0f);
        }
    }
    const std::vector<float> room = roomTail(near, 0.9f);
    std::vector<float> mix(n);
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE, edge = fminf(fminf(t, 1.6f - t) / 0.15f, 1.0f);
        mix[i] = (near[i] * 0.7f + room[i] * 0.3f) * edge;
    }
    return toPcm(mix, 0.6f);
}

// DrainStart: 1.3 s, a drain's valve opening. A steel clunk (75 Hz decaying
// at 9 per second, 820 and 1370 Hz at 14 per second, 3 ms of noise) and noise
// through a one-pole low-pass sweeping 150 to 600 Hz, rising over 0.8 s and
// fading over the last 0.3 s. roomTail (0.9 s, 0.35 wet). Peak 0.75.
Pcm makeDrainStart()
{
    const int n = (int)(1.3f * SAMPLE_RATE);
    Rng r(0xD4A12ULL);
    std::vector<float> near(n, 0.0f);
    float lp = 0;
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE;
        float v = 0.9f * sinf(TAU * 75.0f * t) * expf(-t * 9.0f)
                + 0.35f * sinf(TAU * 820.0f * t) * expf(-t * 14.0f)
                + 0.2f * sinf(TAU * 1370.0f * t) * expf(-t * 14.0f);
        if (t < 0.003f) v += (r.f01() * 2.0f - 1.0f) * 0.8f;
        const float cut = 150.0f + 450.0f * fminf(t / 0.8f, 1.0f);
        lp += (1.0f - expf(-TAU * cut / SAMPLE_RATE)) * ((r.f01() * 2.0f - 1.0f) - lp);
        const float rush = fminf(t / 0.8f, 1.0f) * fminf((1.3f - t) / 0.3f, 1.0f);
        near[i] = v * fminf(t / 0.0005f, 1.0f) + lp * rush * 2.5f;
    }
    const std::vector<float> room = roomTail(near, 0.9f);
    std::vector<float> mix(n);
    for (int i = 0; i < n; i++) mix[i] = near[i] * 0.65f + room[i] * 0.35f;
    return toPcm(mix, 0.75f);
}

// TrapSnap: 0.9 s, a steel mantrap's jaws closing. A 4 ms burst of noise
// (the spring letting go), then the jaws meeting 12 ms later: inharmonic
// partials at 1180, 1910, 2870 and 4230 Hz decaying at 18-40 per second,
// a 95 Hz thump decaying at 30 per second and 2 ms of noise. Then the chain:
// nine ticks of high-passed noise, 3 ms each, at random times over 0.35 s,
// fading. roomTail (0.6 s, 0.3 wet). Peak 0.85.
Pcm makeTrapSnap()
{
    const int n = (int)(0.9f * SAMPLE_RATE);
    Rng r(0x7A9ULL);
    std::vector<float> near(n, 0.0f);
    const float parts[4][3] = { { 1180.0f, 18.0f, 0.5f }, { 1910.0f, 24.0f, 0.35f },
                                { 2870.0f, 31.0f, 0.25f }, { 4230.0f, 40.0f, 0.18f } };
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE;
        float v = t < 0.004f ? (r.f01() * 2.0f - 1.0f) * 0.5f * (1.0f - t / 0.004f) : 0.0f;
        const float u = t - 0.012f;   // the jaws meet
        if (u >= 0) {
            for (const auto &pt : parts) v += pt[2] * sinf(TAU * pt[0] * u) * expf(-u * pt[1]);
            v += 0.8f * sinf(TAU * 95.0f * u) * expf(-u * 30.0f);
            if (u < 0.002f) v += (r.f01() * 2.0f - 1.0f) * 0.9f;
            v *= fminf(u / 0.0003f, 1.0f);
        }
        near[i] = v;
    }
    for (int k = 0; k < 9; k++) {   // the chain settling
        const float at = 0.05f + r.f01() * 0.35f, amp = 0.35f * (1.0f - at / 0.45f);
        const int i0 = (int)(at * SAMPLE_RATE), len = (int)(0.003f * SAMPLE_RATE);
        float prev = 0;
        for (int i = i0; i < i0 + len && i < n; i++) {
            const float x = r.f01() * 2.0f - 1.0f;
            near[i] += (x - prev) * amp * (1.0f - (float)(i - i0) / len);   // first difference: a high-pass
            prev = x;
        }
    }
    const std::vector<float> room = roomTail(near, 0.6f);
    std::vector<float> mix(n);
    for (int i = 0; i < n; i++) mix[i] = near[i] * 0.7f + room[i] * 0.3f;
    return toPcm(mix, 0.85f);
}

// MothFlutter: 0.8 s of a swarm of moths, played every Sim::MOTH_BUZZ_GAP
// while one is out and every MOTH_REST_BUZZ_GAP near a resting one, so the
// overlapping plays make a continuous sound. Seven moths, each band-passed
// noise (one-pole low-passes at 1400 and 280 Hz, subtracted) gated by its
// wingbeat: (0.5 + 0.5 sin(2 pi f t))^3 at 24-41 Hz. Three soft knocks of a
// body against a tube: 5 ms of noise ringing a 2300-2900 Hz sine that decays
// at 90 per second. Fades in over 80 ms and out over the last 0.3 s. Peak 0.6.
Pcm makeMothFlutter()
{
    const int n = (int)(0.8f * SAMPLE_RATE);
    Rng r(0x307E5ULL);
    std::vector<float> out(n, 0.0f);
    const float aHi = 1.0f - expf(-TAU * 1400.0f / SAMPLE_RATE), aLo = 1.0f - expf(-TAU * 280.0f / SAMPLE_RATE);
    for (int m = 0; m < 7; m++) {
        const float f = 24.0f + 17.0f * r.f01(), ph = r.f01() * TAU, amp = 0.5f + 0.5f * r.f01();
        float hi = 0, lo = 0;
        for (int i = 0; i < n; i++) {
            const float t = (float)i / SAMPLE_RATE, x = r.f01() * 2.0f - 1.0f;
            hi += aHi * (x - hi); lo += aLo * (x - lo);
            const float g = 0.5f + 0.5f * sinf(TAU * f * t + ph);
            out[i] += (hi - lo) * g * g * g * amp;
        }
    }
    for (int k = 0; k < 3; k++) {
        const int i0 = (int)((0.05f + 0.6f * r.f01()) * SAMPLE_RATE);
        const float fr = 2300.0f + 600.0f * r.f01();
        for (int i = i0; i < n && i < i0 + (int)(0.06f * SAMPLE_RATE); i++) {
            const float u = (float)(i - i0) / SAMPLE_RATE;
            float v = 0.5f * sinf(TAU * fr * u) * expf(-u * 90.0f);
            if (u < 0.005f) v += (r.f01() * 2.0f - 1.0f) * 0.4f * (1.0f - u / 0.005f);
            out[i] += v;
        }
    }
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE;
        out[i] *= fminf(t / 0.08f, 1.0f) * fminf((0.8f - t) / 0.3f, 1.0f);
    }
    return toPcm(out, 0.6f);
}

// PhoneRing: one 1.5 s burst of a wall phone's bells, 2.0 s with the tail.
// A clapper strikes two bells in turn at 20 Hz; each strike starts three
// partials per bell (1050/2630/4170 Hz and 1110/2790/4410 Hz) decaying at
// 7/11/16 per second, plus a 2 ms high-passed noise tick. roomTail (0.6 s,
// a fifth wet) for the corridor. Peak 0.8.
// Variant 1 is the hunter's ring (Sim::PHONE_FALSE_*): the bells 8% lower,
// struck at 16 Hz for 1.5 s, with strikes 8-11 and 16-19 (counting from 0)
// left out: two 0.25 s gaps in the burst.
Pcm makePhoneRing(int variant)
{
    const int n = (int)(2.0f * SAMPLE_RATE);
    const bool hunter = variant == 1;
    const float tune = hunter ? 0.92f : 1.0f, rate = hunter ? 16.0f : 20.0f;
    const int strikes = hunter ? 24 : 30;
    const float BELL[2][3] = { { 1050.0f * tune, 2630.0f * tune, 4170.0f * tune },
                               { 1110.0f * tune, 2790.0f * tune, 4410.0f * tune } };
    const float AMP[3] = { 1.0f, 0.55f, 0.3f }, DECAY[3] = { 7.0f, 11.0f, 16.0f };
    Rng r(0x7E1E1ULL);
    std::vector<float> near(n, 0.0f);
    float prev = 0;
    for (int s = 0; s < strikes; s++) {
        if (hunter && ((s >= 8 && s < 12) || (s >= 16 && s < 20))) continue;
        const float ts = s / rate;
        const int bell = s & 1, i0 = (int)(ts * SAMPLE_RATE);
        const float hit = 0.85f + 0.15f * r.f01();
        for (int i = i0; i < n; i++) {
            const float u = (float)(i - i0) / SAMPLE_RATE;
            if (u > 0.6f) break;
            float v = 0;
            for (int m = 0; m < 3; m++) v += AMP[m] * sinf(TAU * BELL[bell][m] * u) * expf(-u * DECAY[m]);
            if (u < 0.002f) { float x = r.f01() * 2.0f - 1.0f; v += (x - prev) * 0.6f; prev = x; }
            near[i] += v * hit * 0.25f;
        }
    }
    const std::vector<float> room = roomTail(near, 0.6f);
    std::vector<float> mix(n);
    for (int i = 0; i < n; i++) mix[i] = near[i] * 0.8f + room[i] * 0.2f;
    return toPcm(mix, 0.8f);
}

// LiftCall: 1.2 s. The call button: a 3 ms click through a one-pole
// high-pass at 1.8 kHz. Then the motor starting far up the shaft: a 52 Hz
// sawtooth (harmonics 1-6 at 1/n) through two one-pole low-passes at 260 Hz,
// rising over 0.6 s from 0.1 s and fading over the last 0.3 s, with a 7 Hz
// wobble of 15%. roomTail (0.8 s, 0.3 wet) for the concrete. Peak 0.6.
Pcm makeLiftCall()
{
    const int n = (int)(1.2f * SAMPLE_RATE);
    Rng r(0x11F7ULL);
    std::vector<float> near(n, 0.0f);
    const float hp = expf(-TAU * 1800.0f / SAMPLE_RATE), k = 1.0f - expf(-TAU * 260.0f / SAMPLE_RATE);
    float hx = 0, hy = 0, a = 0, b = 0;
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE;
        float click = 0;
        if (t < 0.003f) { const float x = r.f01() * 2.0f - 1.0f; hy = hp * (hy + x - hx); hx = x; click = hy * 1.5f; }
        float saw = 0;
        for (int h = 1; h <= 6; h++) saw += sinf(TAU * 52.0f * h * t) / (float)h;
        a += k * (saw - a);
        b += k * (a - b);
        const float env = clampf((t - 0.1f) / 0.6f, 0, 1) * clampf((1.2f - t) / 0.3f, 0, 1) * (0.85f + 0.15f * sinf(TAU * 7.0f * t));
        near[i] = click + b * env * 1.2f;
    }
    const std::vector<float> room = roomTail(near, 0.8f);
    std::vector<float> mix(n);
    for (int i = 0; i < n; i++) mix[i] = near[i] * 0.7f + room[i] * 0.3f;
    return toPcm(mix, 0.6f);
}

// Squawk: a macaw's screech, 0.38-0.5 s by seed. Eight harmonics at 1/k
// over a fundamental that rises from 650-750 Hz to 1150-1350 Hz over the
// first 40% and falls to 800 Hz, amplitude-modulated at 70-85 Hz (depth
// 0.45), plus noise through a 2.6 kHz resonator at 0.35, under a 15 ms
// attack and a decay over the last 60%, clipped by tanh(1.8 x). roomTail
// (0.5 s), a fifth wet. Peak 0.85.
Pcm makeSquawk(int variant)
{
    Rng r(0x5A9A11ULL + (uint64_t)variant * 6151u);
    const float len = 0.38f + r.f01() * 0.12f;
    const float f0 = 650.0f + r.f01() * 100.0f, f1 = 1150.0f + r.f01() * 200.0f, f2 = 800.0f;
    const float am = 70.0f + r.f01() * 15.0f;
    const int n = (int)((len + 0.5f) * SAMPLE_RATE);
    std::vector<float> near(n, 0.0f);
    float ph = 0, y1 = 0, y2 = 0;
    const float rr = expf(-260.0f / SAMPLE_RATE), w = TAU * 2600.0f / SAMPLE_RATE;
    for (int i = 0; i < (int)(len * SAMPLE_RATE); i++) {
        const float t = (float)i / SAMPLE_RATE, u = t / len;
        const float f = u < 0.4f ? f0 + (f1 - f0) * (u / 0.4f) : f1 + (f2 - f1) * ((u - 0.4f) / 0.6f);
        ph += f / SAMPLE_RATE;
        ph -= floorf(ph);
        float tone = 0;
        for (int k = 1; k <= 8; k++) tone += sinf(TAU * ph * k) / k;
        tone *= 1.0f - 0.45f * (0.5f + 0.5f * sinf(TAU * am * t));
        const float x = r.f01() * 2.0f - 1.0f;
        const float nz = x * (1.0f - rr) * 6.0f + 2.0f * rr * cosf(w) * y1 - rr * rr * y2;
        y2 = y1; y1 = nz;
        const float env = fminf(1.0f, t / 0.015f) * (u < 0.4f ? 1.0f : 1.0f - (u - 0.4f) / 0.6f);
        near[i] = tanhf(1.8f * (tone * 0.6f + nz * 0.35f) * env);
    }
    const std::vector<float> room = roomTail(near, 0.5f);
    std::vector<float> d(n);
    for (int i = 0; i < n; i++) d[i] = near[i] * 0.8f + room[i] * 0.2f * 2.2f;
    return toPcm(d, 0.85f);
}

// VentGrate: 0.7 s, a sheet-steel duct grille lifted off a wall. A 3 ms
// noise click, then the panel struck twice (0 and 0.09 s, the second at 0.6):
// partials at 412, 1130, 1870 and 2950 Hz decaying at 9, 14, 20 and 28 per
// second. Between 0.15 and 0.45 s a scrape: noise through a first difference
// and a one-pole low-pass at about 4 kHz, at 0.12. roomTail (0.4 s), a
// quarter wet. Peak 0.8.
Pcm makeVentGrate()
{
    const int n = (int)(0.7f * SAMPLE_RATE);
    Rng r(0x7E47ULL);
    std::vector<float> near(n, 0.0f);
    const float parts[4][3] = { { 412.0f, 9.0f, 0.5f }, { 1130.0f, 14.0f, 0.4f },
                                { 1870.0f, 20.0f, 0.3f }, { 2950.0f, 28.0f, 0.2f } };
    const float hits[2][2] = { { 0.0f, 1.0f }, { 0.09f, 0.6f } };
    float prev = 0, lp = 0;
    const float a = 1.0f - expf(-TAU * 4000.0f / SAMPLE_RATE);
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE;
        float v = t < 0.003f ? (r.f01() * 2.0f - 1.0f) * 0.6f * (1.0f - t / 0.003f) : 0.0f;
        for (const auto &h : hits) {
            const float u = t - h[0];
            if (u < 0) continue;
            float ring = 0;
            for (const auto &pt : parts) ring += pt[2] * sinf(TAU * pt[0] * u) * expf(-u * pt[1]);
            v += h[1] * ring * fminf(u / 0.0005f, 1.0f);
        }
        const float x = r.f01() * 2.0f - 1.0f;
        lp += a * ((x - prev) - lp);
        prev = x;
        if (t > 0.15f && t < 0.45f) v += 0.12f * lp * sinf(3.14159f * (t - 0.15f) / 0.3f);
        near[i] = v;
    }
    const std::vector<float> room = roomTail(near, 0.4f);
    std::vector<float> mix(n);
    for (int i = 0; i < n; i++) mix[i] = near[i] * 0.75f + room[i] * 0.25f;
    return toPcm(mix, 0.8f);
}

// VentCrawl: 0.35 s, a knee or hand landing on a sheet-steel duct. A 2 ms
// noise click, an 85 Hz sine (92 Hz for variant 1) decaying at 25 per
// second, and the duct wall's partials at 310, 720 and 1340 Hz (x1.08 for
// variant 1) decaying at 18, 30 and 45. Then a comb filter, 9 ms delay and
// 0.45 feedback, for the duct's own resonance. Peak 0.8.
Pcm makeVentCrawl(int variant)
{
    const int n = (int)(0.35f * SAMPLE_RATE);
    Rng r(0x7E45ULL + (uint64_t)variant);
    const float k = variant ? 1.08f : 1.0f, low = variant ? 92.0f : 85.0f;
    const float parts[3][3] = { { 310.0f, 18.0f, 0.35f }, { 720.0f, 30.0f, 0.25f }, { 1340.0f, 45.0f, 0.15f } };
    std::vector<float> d(n, 0.0f);
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE;
        float v = t < 0.002f ? (r.f01() * 2.0f - 1.0f) * 0.5f * (1.0f - t / 0.002f) : 0.0f;
        v += 0.9f * sinf(TAU * low * t) * expf(-t * 25.0f);
        for (const auto &pt : parts) v += pt[2] * sinf(TAU * pt[0] * k * t) * expf(-t * pt[1]);
        d[i] = v * fminf(t / 0.0004f, 1.0f);
    }
    const int delay = (int)(0.009f * SAMPLE_RATE);
    for (int i = delay; i < n; i++) d[i] += 0.45f * d[i - delay];
    return toPcm(d, 0.8f);
}

// LiftDing: 1.6 s. A two-note chime, 1318.5 Hz then 1046.5 Hz 0.35 s later,
// each partials at 1, 2.76 and 5.4 times (1, 0.4, 0.15) decaying at 3, 6 and
// 12 per second; then from 0.5 s the doors rolling open, noise through two
// one-pole low-passes at 180 Hz, rising over 0.15 s and falling over 0.6 s,
// with a 4 Hz judder of 30%. roomTail (0.8 s, 0.3 wet). Peak 0.8.
Pcm makeLiftDing()
{
    const int n = (int)(1.6f * SAMPLE_RATE);
    Rng r(0x11F8ULL);
    std::vector<float> near(n, 0.0f);
    const float NOTE[2] = { 1318.5f, 1046.5f }, START[2] = { 0.0f, 0.35f };
    const float RATIO[3] = { 1.0f, 2.76f, 5.4f }, AMP[3] = { 1.0f, 0.4f, 0.15f }, DECAY[3] = { 3.0f, 6.0f, 12.0f };
    for (int nt = 0; nt < 2; nt++) {
        const int i0 = (int)(START[nt] * SAMPLE_RATE);
        for (int i = i0; i < n; i++) {
            const float u = (float)(i - i0) / SAMPLE_RATE;
            float v = 0;
            for (int m = 0; m < 3; m++) v += AMP[m] * sinf(TAU * NOTE[nt] * RATIO[m] * u) * expf(-DECAY[m] * u);
            near[i] += 0.35f * v * fminf(u / 0.002f, 1.0f);
        }
    }
    const float k = 1.0f - expf(-TAU * 180.0f / SAMPLE_RATE);
    float a = 0, b = 0;
    for (int i = (int)(0.5f * SAMPLE_RATE); i < n; i++) {
        const float u = (float)i / SAMPLE_RATE - 0.5f;
        a += k * ((r.f01() * 2.0f - 1.0f) - a);
        b += k * (a - b);
        const float env = clampf(u / 0.15f, 0, 1) * clampf((0.75f - u) / 0.6f, 0, 1) * (0.7f + 0.3f * sinf(TAU * 4.0f * u));
        near[i] += b * env * 6.0f;
    }
    const std::vector<float> room = roomTail(near, 0.8f);
    std::vector<float> mix(n);
    for (int i = 0; i < n; i++) mix[i] = near[i] * 0.7f + room[i] * 0.3f;
    return toPcm(mix, 0.8f);
}

// PhoneVoice: 3.4 s down a phone line. The handset's lift (two clicks 50 ms
// apart), line hiss, then 2.6 s of speech-like syllables: a 105-150 Hz
// sawtooth with a falling contour through two RBJ band-passes at one of five
// vowels' formants, 0.11-0.22 s each with gaps of 0.03-0.1 s and a 0.25 s
// pause between words. All of it through the line: one-pole high-pass at
// 300 Hz and two low-passes at 3.4 kHz. The line clicks dead at 3.2 s.
Pcm makePhoneVoice()
{
    const int n = (int)(3.4f * SAMPLE_RATE);
    const float VOWEL[5][2] = { { 700, 1220 }, { 300, 2300 }, { 500, 1000 }, { 400, 1900 }, { 600, 1700 } };
    Rng r(0x7E1E2ULL);
    std::vector<float> d(n, 0.0f);
    float t0 = 0.4f, phase = 0;
    int syl = 0;
    while (t0 < 3.0f) {
        const float len = 0.11f + 0.11f * r.f01();
        const int v = (int)(r.f01() * 4.99f);
        const float pitch = 150.0f - 45.0f * (t0 / 3.0f) + 12.0f * (r.f01() - 0.5f);
        float b[2][3];
        for (int f = 0; f < 2; f++) {
            float w = TAU * VOWEL[v][f] / SAMPLE_RATE, alpha = sinf(w) / (2.0f * (f ? 6.0f : 4.0f)), a0 = 1.0f + alpha;
            b[f][0] = alpha / a0; b[f][1] = -2.0f * cosf(w) / a0; b[f][2] = (1.0f - alpha) / a0;
        }
        float st[2][4] = {};
        const int i0 = (int)(t0 * SAMPLE_RATE), i1 = std::min(n, i0 + (int)(len * SAMPLE_RATE));
        for (int i = i0; i < i1; i++) {
            const float u = (float)(i - i0) / SAMPLE_RATE;
            phase += pitch * (1.0f - 0.1f * u / len) / SAMPLE_RATE;
            phase -= floorf(phase);
            const float x = 2.0f * phase - 1.0f;
            float out = 0;
            for (int f = 0; f < 2; f++) {   // st: x1, x2, y1, y2
                float y = b[f][0] * x - b[f][0] * st[f][1] - b[f][1] * st[f][2] - b[f][2] * st[f][3];
                st[f][1] = st[f][0]; st[f][0] = x; st[f][3] = st[f][2]; st[f][2] = y;
                out += y * (f ? 0.7f : 1.0f);
            }
            const float env = fminf(1.0f, u / 0.015f) * fminf(1.0f, (len - u) / 0.03f);
            d[i] += out * env;
        }
        t0 += len + 0.03f + 0.07f * r.f01();
        if (++syl % 3 == 0) t0 += 0.25f;   // between words
    }
    float lp1 = 0, lp2 = 0, hpPrev = 0, hp = 0, hiss = 0;
    const float aLow = 1.0f - expf(-TAU * 3400.0f / SAMPLE_RATE), aHigh = expf(-TAU * 300.0f / SAMPLE_RATE);
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE;
        float x = d[i];
        hiss += 0.3f * ((r.f01() * 2.0f - 1.0f) - hiss);
        if (t > 0.05f && t < 3.2f) x += hiss * 0.06f;
        for (float click : { 0.0f, 0.05f, 3.2f })
            if (t >= click && t < click + 0.003f) x += (r.f01() * 2.0f - 1.0f) * 1.2f;
        hp = aHigh * (hp + x - hpPrev); hpPrev = x;
        lp1 += aLow * (hp - lp1);
        lp2 += aLow * (lp1 - lp2);
        d[i] = lp2;
    }
    return toPcm(d, 0.75f);
}

// AshTap: a finger tapping a cigarette, 0.18 s. Two taps 70 ms apart, each a
// 4 ms burst of noise through a resonator at 2.1 kHz (the paper) over a
// 180 Hz thump decaying at 60 per second (the finger), then the ash's fall:
// 40 ms of quiet high-passed noise at 0.11 s. Peak 0.7.
Pcm makeAshTap()
{
    Rng r(0xA5A7ULL);
    std::vector<float> d((int)(0.18f * SAMPLE_RATE));
    float y1 = 0, y2 = 0, prev = 0, hp = 0;
    const float w = TAU * 2100.0f / SAMPLE_RATE, rr = 0.93f;
    for (int i = 0; i < (int)d.size(); i++) {
        const float t = (float)i / SAMPLE_RATE;
        const float x = r.f01() * 2.0f - 1.0f;
        float drive = 0, thump = 0;
        for (float at : { 0.0f, 0.07f }) {
            const float u = t - at;
            if (u >= 0 && u < 0.004f) drive += x * (1.0f - u / 0.004f);
            if (u >= 0) thump += sinf(TAU * 180.0f * u) * expf(-u * 60.0f) * (at > 0 ? 0.7f : 1.0f);
        }
        const float y = drive * (1.0f - rr) * 6.0f + 2.0f * rr * cosf(w) * y1 - rr * rr * y2;
        y2 = y1; y1 = y;
        hp = 0.8f * (hp + x - prev); prev = x;
        const float fall = t > 0.11f && t < 0.15f ? hp * 0.12f * sinf((t - 0.11f) / 0.04f * 3.14159f) : 0.0f;
        d[i] = y + thump * 0.35f + fall;
    }
    return toPcm(d, 0.7f);
}

// CanKick: an empty can knocked over, 1.1 s (Sim::knockCan). Each strike is
// a 3 ms noise burst into resonators at f, 2.76 f and 5.4 f (decay 30, 45 and
// 70 per second, at 1, 0.6 and 0.35), f 1.7-2.1 kHz by seed: the first at 0,
// then four to six bounces from 0.11 s, the gaps 0.72 of the last and each
// 0.6 as loud, f wandering 4% per bounce. From the last bounce the roll: noise
// band-passed at 900 Hz, gated by a 12 Hz square falling to 5 Hz, fading at 4
// per second to 1.1 s, at 0.25. roomTail (0.8 s), a quarter wet. Peak 0.8.
Pcm makeCanKick(int variant)
{
    Rng r(0xCA9C1ULL + (uint64_t)variant * 104729u);
    const int n = (int)(1.1f * SAMPLE_RATE);
    std::vector<float> near(n, 0.0f);
    auto strike = [&](float at, float f, float amp) {
        const float fs[3] = { f, 2.76f * f, 5.4f * f }, dk[3] = { 30.0f, 45.0f, 70.0f }, g[3] = { 1.0f, 0.6f, 0.35f };
        for (int k = 0; k < 3; k++) {
            float y1 = 0, y2 = 0;
            const float rr = expf(-dk[k] / SAMPLE_RATE), w = TAU * fs[k] / SAMPLE_RATE;
            for (int i = (int)(at * SAMPLE_RATE); i < n; i++) {
                const float u = (float)i / SAMPLE_RATE - at;
                if (u > 0.4f) break;
                const float x = u < 0.003f ? (r.f01() * 2.0f - 1.0f) * (1.0f - u / 0.003f) : 0.0f;
                const float y = x * (1.0f - rr) * 8.0f + 2.0f * rr * cosf(w) * y1 - rr * rr * y2;
                y2 = y1; y1 = y;
                near[i] += y * g[k] * amp;
            }
        }
    };
    float f = 1700.0f + r.f01() * 400.0f, at = 0, gap = 0.11f, amp = 1.0f;
    strike(at, f, amp);
    const int bounces = 4 + (int)(r.f01() * 2.99f);
    for (int b = 0; b < bounces; b++) {
        at += gap; gap *= 0.72f; amp *= 0.6f;
        f *= 1.0f + (r.f01() - 0.5f) * 0.08f;
        strike(at, f, amp);
    }
    float y1 = 0, y2 = 0;
    const float rr = 0.985f, w = TAU * 900.0f / SAMPLE_RATE;
    for (int i = (int)(at * SAMPLE_RATE); i < n; i++) {   // the roll
        const float u = (float)i / SAMPLE_RATE - at, x = r.f01() * 2.0f - 1.0f;
        const float y = x * (1.0f - rr) * 4.0f + 2.0f * rr * cosf(w) * y1 - rr * rr * y2;
        y2 = y1; y1 = y;
        const float rate = 12.0f - 7.0f * clampf(u / 0.6f, 0.0f, 1.0f);
        const float gate = fmodf(u * rate, 1.0f) < 0.35f ? 1.0f : 0.15f;
        near[i] += y * gate * expf(-u * 4.0f) * 0.25f;
    }
    const std::vector<float> room = roomTail(near, 0.8f);
    std::vector<float> d(n);
    for (int i = 0; i < n; i++) d[i] = near[i] * 0.75f + room[i] * 0.25f * 2.2f;
    return toPcm(d, 0.8f);
}

// CanSet: an empty can stood on the floor, 0.2 s. A 2 ms noise burst into
// resonators at 2300 and 3900 Hz (decay 60 and 90 per second) over a 220 Hz
// thump decaying at 50 per second, then the same at 0.35 as loud 30 ms later
// as it settles. Peak 0.6.
Pcm makeCanSet()
{
    Rng r(0xCA5E7ULL);
    const int n = (int)(0.2f * SAMPLE_RATE);
    std::vector<float> d(n, 0.0f);
    for (float at : { 0.0f, 0.03f }) {
        const float amp = at > 0 ? 0.35f : 1.0f;
        const float fs[2] = { 2300.0f, 3900.0f }, dk[2] = { 60.0f, 90.0f };
        for (int k = 0; k < 2; k++) {
            float y1 = 0, y2 = 0;
            const float rr = expf(-dk[k] / SAMPLE_RATE), w = TAU * fs[k] / SAMPLE_RATE;
            for (int i = (int)(at * SAMPLE_RATE); i < n; i++) {
                const float u = (float)i / SAMPLE_RATE - at;
                const float x = u < 0.002f ? (r.f01() * 2.0f - 1.0f) * (1.0f - u / 0.002f) : 0.0f;
                const float y = x * (1.0f - rr) * 8.0f + 2.0f * rr * cosf(w) * y1 - rr * rr * y2;
                y2 = y1; y1 = y;
                d[i] += y * amp * (k == 0 ? 1.0f : 0.5f);
                if (k == 0) d[i] += sinf(TAU * 220.0f * u) * expf(-u * 50.0f) * 0.3f * amp;
            }
        }
    }
    return toPcm(d, 0.6f);
}

// LurkPulse: 1.1 s, the Poolrooms' lurker nearby (Sim::updateLurker plays it
// every 0.7-1.6 s). Two thumps at 0 and 0.24 s, each sines at 46, 92 and
// 138 Hz with a 12 ms attack decaying at 7 per second (the second at 0.6),
// so a phone's speaker still carries the upper two. Under them noise through
// two one-pole low-passes at 220 Hz, swelling over the first 0.3 s and fading
// to the end, and six bubbles: a sine rising from 160-420 Hz to 1.5 times
// that over 50 ms, decaying at 40 per second. roomTail (0.8 s, 0.25 wet).
// 0.05 s fades at both ends. Peak 0.7.
Pcm makeLurkPulse()
{
    const int n = (int)(1.1f * SAMPLE_RATE);
    Rng r(0x1E4C5ULL);
    std::vector<float> near(n, 0.0f);
    const float k = 1.0f - expf(-TAU * 220.0f / SAMPLE_RATE);
    float a = 0, b = 0;
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE;
        float v = 0;
        for (int h = 0; h < 2; h++) {
            const float u = t - 0.24f * h;
            if (u < 0) continue;
            const float env = fminf(u / 0.012f, 1.0f) * expf(-u * 7.0f) * (h ? 0.6f : 1.0f);
            v += env * (0.8f * sinf(TAU * 46.0f * u) + 0.5f * sinf(TAU * 92.0f * u) + 0.3f * sinf(TAU * 138.0f * u));
        }
        a += k * ((r.f01() * 2.0f - 1.0f) - a);
        b += k * (a - b);
        v += b * 1.6f * fminf(t / 0.3f, 1.0f) * (1.0f - t / 1.1f);
        near[i] = v;
    }
    for (int m = 0; m < 6; m++) {
        const float t0 = 0.1f + 0.85f * r.f01(), f0 = 160.0f + 260.0f * r.f01(), amp = 0.10f + 0.08f * r.f01();
        float ph = 0;
        for (int i = (int)(t0 * SAMPLE_RATE); i < n; i++) {
            const float u = (float)i / SAMPLE_RATE - t0;
            if (u > 0.12f) break;
            ph += TAU * f0 * (1.0f + 0.5f * fminf(u / 0.05f, 1.0f)) / SAMPLE_RATE;
            near[i] += amp * sinf(ph) * expf(-u * 40.0f) * fminf(u / 0.002f, 1.0f);
        }
    }
    const std::vector<float> room = roomTail(near, 0.8f);
    std::vector<float> mix(n);
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE, edge = fminf(fminf(t, 1.1f - t) / 0.05f, 1.0f);
        mix[i] = (near[i] * 0.75f + room[i] * 0.25f) * edge;
    }
    return toPcm(mix, 0.7f);
}

// RouletteSpin: 7 s, Sim::ROULETTE_SPIN. The ball rolling round the rim:
// noise through an RBJ band-pass at 2.4 kHz (Q 1.5), its level swaying once
// per lap as the ball passes, the lap rate falling from 3 to 0.8 per second
// over 5.2 s and the level with it. Then the drop: eight bounces from 5.2 s,
// each a 4 ms noise burst into resonators at 1100 and 3200 Hz, the gaps
// shrinking from 0.18 s by 0.78 each and each 0.7 as loud as the last, and
// the rattle stops by 6.3 s. roomTail (0.7 s, 0.25 wet). Peak 0.7.
Pcm makeRouletteSpin()
{
    const int n = (int)(7.0f * SAMPLE_RATE);
    Rng r(0x2011E7ULL);
    std::vector<float> near(n, 0.0f);
    const float w = TAU * 2400.0f / SAMPLE_RATE, alpha = sinf(w) / (2.0f * 1.5f), a0 = 1.0f + alpha;
    const float b0 = alpha / a0, a1 = -2.0f * cosf(w) / a0, a2 = (1.0f - alpha) / a0;
    float x1 = 0, x2 = 0, y1 = 0, y2 = 0, lap = 0;
    for (int i = 0; i < (int)(5.3f * SAMPLE_RATE); i++) {
        const float t = (float)i / SAMPLE_RATE, f = clampf(t / 5.2f, 0, 1);
        const float rate = 3.0f + (0.8f - 3.0f) * f;
        lap += rate / SAMPLE_RATE;
        const float x = r.f01() * 2.0f - 1.0f;
        const float y = b0 * x - b0 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = y;
        const float sway = 0.6f + 0.4f * sinf(TAU * lap);
        const float level = (1.0f - 0.6f * f) * fminf(t / 0.2f, 1.0f) * fminf((5.3f - t) / 0.1f, 1.0f);
        near[i] = y * 3.0f * sway * level;
    }
    float bt = 5.2f, gap = 0.18f, amp = 1.0f;
    for (int k = 0; k < 8 && bt < 6.3f; k++) {
        const int i0 = (int)(bt * SAMPLE_RATE);
        for (int i = i0; i < n && i < i0 + (int)(0.12f * SAMPLE_RATE); i++) {
            const float u = (float)(i - i0) / SAMPLE_RATE;
            const float hit = u < 0.004f ? (r.f01() * 2.0f - 1.0f) * (1.0f - u / 0.004f) : 0.0f;
            near[i] += amp * (hit * 0.6f + 0.35f * sinf(TAU * 1100.0f * u) * expf(-u * 60.0f)
                              + 0.25f * sinf(TAU * 3200.0f * u) * expf(-u * 90.0f));
        }
        bt += gap; gap *= 0.78f; amp *= 0.7f;
    }
    const std::vector<float> room = roomTail(near, 0.7f);
    std::vector<float> mix(n);
    for (int i = 0; i < n; i++) mix[i] = near[i] * 0.75f + room[i] * 0.25f;
    return toPcm(mix, 0.7f);
}

// One keypad beep: a sine at f with a fifth of its octave, 10 ms in and out.
static float atmTone(float f, float u, float len) {
    if (u < 0 || u >= len) return 0.0f;
    const float env = fminf(u / 0.01f, 1.0f) * fminf((len - u) / 0.01f, 1.0f);
    return (sinf(TAU * f * u) + 0.2f * sinf(TAU * 2.0f * f * u)) * env;
}

// AtmBeep: an ATM's keypad, 0.75 s. Three key beeps at 1250 Hz, 70 ms each,
// 0.11 s apart, then the machine's two-note answer at 1660 and 2090 Hz from
// 0.38 s. roomTail (0.4 s), 0.15 wet. Peak 0.55. Played at 0.7 for a
// refusal, which lowers it.
Pcm makeAtmBeep()
{
    const int n = (int)(0.75f * SAMPLE_RATE);
    std::vector<float> near(n);
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE;
        float s = 0;
        for (int k = 0; k < 3; k++) s += atmTone(1250.0f, t - k * 0.11f, 0.07f);
        s += atmTone(1660.0f, t - 0.38f, 0.12f) + atmTone(2090.0f, t - 0.52f, 0.16f);
        near[i] = s;
    }
    const std::vector<float> room = roomTail(near, 0.4f);
    std::vector<float> d(n);
    for (int i = 0; i < n; i++) d[i] = near[i] * 0.85f + room[i] * 0.15f;
    return toPcm(d, 0.55f);
}

// AtmCash: an ATM counting doubloons out, 1.9 s. Two key beeps, then from
// 0.3 s the dispenser's motor (90 Hz with its second and third harmonics,
// clipped at 0.7) under a band-passed rattle at 1.8 kHz pulsing at 22 Hz,
// rising over 50 ms and stopping at 1.25 s. From 1.15 s nine doubloons land in
// the tray: a 3 ms burst into resonators at 2900 and 4700 Hz each, 55-90 ms
// apart. roomTail (0.6 s), a fifth wet. Peak 0.7.
Pcm makeAtmCash()
{
    const int n = (int)(1.9f * SAMPLE_RATE);
    Rng r(0xA7A3ULL);
    std::vector<float> near(n, 0.0f);
    const float w = TAU * 1800.0f / SAMPLE_RATE, alpha = sinf(w) / (2.0f * 2.0f), a0 = 1.0f + alpha;
    const float b0 = alpha / a0, a1 = -2.0f * cosf(w) / a0, a2 = (1.0f - alpha) / a0;
    float x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE;
        float s = 0.6f * (atmTone(1250.0f, t, 0.07f) + atmTone(1250.0f, t - 0.11f, 0.07f));
        const float x = r.f01() * 2.0f - 1.0f;
        const float y = b0 * x - b0 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = y;
        const float u = t - 0.3f;
        if (u >= 0 && u < 0.95f) {
            const float env = fminf(u / 0.05f, 1.0f) * fminf((0.95f - u) / 0.05f, 1.0f);
            const float m = sinf(TAU * 90.0f * u) + 0.5f * sinf(TAU * 180.0f * u) + 0.3f * sinf(TAU * 270.0f * u);
            const float pulse = 0.55f + 0.45f * sinf(TAU * 22.0f * u);
            s += env * (clampf(m, -0.7f, 0.7f) * 0.35f + y * 2.2f * pulse);
        }
        near[i] = s;
    }
    float ct = 1.15f;
    for (int k = 0; k < 9; k++) {
        const int i0 = (int)(ct * SAMPLE_RATE);
        const float amp = 0.8f - k * 0.05f;
        for (int i = i0; i < n && i < i0 + (int)(0.15f * SAMPLE_RATE); i++) {
            const float u = (float)(i - i0) / SAMPLE_RATE;
            const float hit = u < 0.003f ? (r.f01() * 2.0f - 1.0f) * (1.0f - u / 0.003f) : 0.0f;
            near[i] += amp * (hit * 0.5f + 0.4f * sinf(TAU * 2900.0f * u) * expf(-u * 45.0f)
                              + 0.3f * sinf(TAU * 4700.0f * u) * expf(-u * 70.0f));
        }
        ct += 0.055f + r.f01() * 0.035f;
    }
    const std::vector<float> room = roomTail(near, 0.6f);
    std::vector<float> d(n);
    for (int i = 0; i < n; i++) d[i] = near[i] * 0.8f + room[i] * 0.2f;
    return toPcm(d, 0.7f);
}

// The district landmarks (Sim::updateLandmarks). A two-pole resonator, struck
// by whatever is fed to it: the shared piece of all four. Its input is scaled
// by sin(w), so a unit impulse rings at about 1 whatever the pitch; without
// it a 140 Hz thump came out twenty times louder than a 2 kHz click.
namespace {
struct Ring {
    float a1 = 0, a2 = 0, g = 0, y1 = 0, y2 = 0;
    Ring(float hz, float decay) {
        const float r = expf(-decay / SAMPLE_RATE), w = TAU * hz / SAMPLE_RATE;
        a1 = 2.0f * r * cosf(w); a2 = -r * r; g = sinf(w);
    }
    float step(float x) { const float y = g * x + a1 * y1 + a2 * y2; y2 = y1; y1 = y; return y; }
};
// Adds a struck click at sample i0: `ms` of noise into two resonators.
void strike(std::vector<float> &out, int i0, float amp, float f1, float f2, float decay, Rng &r, float ms = 2.0f) {
    Ring a(f1, decay), b(f2, decay * 1.3f);
    const int n = (int)out.size(), burst = (int)(ms * 0.001f * SAMPLE_RATE);
    const int len = (int)(6.0f / decay * SAMPLE_RATE);
    for (int i = 0; i < len && i0 + i < n; i++) {
        const float x = i < burst ? (r.f01() * 2.0f - 1.0f) : 0.0f;
        out[i0 + i] += amp * (a.step(x) * 0.06f + b.step(x) * 0.04f);
    }
}
}   // namespace

// LandmarkPrinter: 2.4 s, a teleprinter typing a line at ten characters a
// second. Each character is a 2 ms noise burst into resonators at 1.6-2.2 kHz
// and 3.1-3.7 kHz (decay 260/s), words of 3-8 characters with 0.15-0.3 s
// between, over the motor's 60 and 120 Hz hum. Variant 1 stops typing at
// 1.5 s for the carriage return: 24 ratchet clicks over 0.35 s, a 1250 Hz
// bell (decay 3/s) and a thump. roomTail (0.7 s), a quarter wet. Peak 0.7.
Pcm makeLandmarkPrinter(int variant)
{
    const float len = 2.4f;
    const int n = (int)(len * SAMPLE_RATE);
    Rng r(0x7E1E7ULL + variant);
    std::vector<float> near(n, 0.0f);
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE;
        near[i] = 0.05f * sinf(TAU * 60.0f * t) + 0.03f * sinf(TAU * 120.0f * t + 0.4f);
    }
    const float stop = variant ? 1.5f : len - 0.15f;
    float t = 0.05f;
    while (t < stop) {
        const int chars = 3 + (int)(r.f01() * 6.0f);
        for (int c = 0; c < chars && t < stop; c++, t += 0.1f)
            strike(near, (int)(t * SAMPLE_RATE), 0.8f + 0.4f * r.f01(), 1600.0f + 600.0f * r.f01(),
                   3100.0f + 600.0f * r.f01(), 260.0f, r);
        t += 0.15f + 0.15f * r.f01();
    }
    if (variant) {
        for (int c = 0; c < 24; c++)
            strike(near, (int)((1.55f + c * 0.0146f) * SAMPLE_RATE), 0.35f, 2600.0f, 4200.0f, 400.0f, r, 1.0f);
        Ring bell(1250.0f, 3.0f), thud(140.0f, 30.0f);
        const int i0 = (int)(1.92f * SAMPLE_RATE);
        for (int i = i0; i < n; i++) {
            const float x = i - i0 < 30 ? 1.0f : 0.0f;
            near[i] += bell.step(x) * 0.3f + thud.step(x) * 0.5f;
        }
    }
    const std::vector<float> room = roomTail(near, 0.7f);
    std::vector<float> mix(n);
    for (int i = 0; i < n; i++) mix[i] = near[i] * 0.75f + room[i] * 0.25f;
    return toPcm(mix, 0.7f);
}

// LandmarkClock: a long-case clock. The tick at 0 s and the tock at 1 s are
// each a 2 ms burst into resonators (2.4 and 4.1 kHz, decay 500/s; the tock
// 0.85 times the pitch) over the case's 900 Hz knock (decay 120/s). Variant 1
// is 4 s and strikes a gong at 0.25 s and 1.75 s: 196 Hz with partials at 2.0,
// 2.76 and 5.4 times, decaying at 0.9-3/s. roomTail (0.8 s), a fifth wet.
// Peak 0.75.
Pcm makeLandmarkClock(int variant)
{
    const float len = variant ? 4.0f : 2.0f;
    const int n = (int)(len * SAMPLE_RATE);
    Rng r(0xC10CULL + variant);
    std::vector<float> near(n, 0.0f);
    for (int s = 0; s < 2; s++) {
        const float k = s ? 0.85f : 1.0f;
        const int i0 = (int)((0.01f + s * 1.0f) * SAMPLE_RATE);
        strike(near, i0, 1.0f, 2400.0f * k, 4100.0f * k, 500.0f, r);
        strike(near, i0, 0.8f, 900.0f * k, 1500.0f * k, 120.0f, r);
    }
    if (variant)
        for (float at : { 0.25f, 1.75f }) {
            const int i0 = (int)(at * SAMPLE_RATE);
            const float parts[4] = { 1.0f, 2.0f, 2.76f, 5.4f }, amps[4] = { 0.5f, 0.25f, 0.18f, 0.08f };
            const float decays[4] = { 0.9f, 1.4f, 2.0f, 3.0f };
            for (int i = i0; i < n; i++) {
                const float u = (float)(i - i0) / SAMPLE_RATE;
                float v = 0;
                for (int p = 0; p < 4; p++) v += amps[p] * sinf(TAU * 196.0f * parts[p] * u) * expf(-u * decays[p]);
                near[i] += v * fminf(u / 0.002f, 1.0f) * 0.6f;
            }
        }
    const std::vector<float> room = roomTail(near, 0.8f);
    std::vector<float> mix(n);
    for (int i = 0; i < n; i++) mix[i] = near[i] * 0.8f + room[i] * 0.2f;
    return toPcm(mix, 0.75f);
}

// LandmarkFan: 3 s of an air handler, faded in and out over 0.4 s so two
// plays 2.6 s apart cross. Noise low-passed at 500 Hz and swelling at the
// blade rate (8 blades at 12 turns a second, 96 Hz), a 96 and 192 Hz tone,
// a 40 Hz rumble, and a loose panel rattling on one turn in three. roomTail
// (0.6 s), a fifth wet. Peak 0.6.
Pcm makeLandmarkFan(int variant)
{
    const float len = 3.0f;
    const int n = (int)(len * SAMPLE_RATE);
    Rng r(0xFA4ULL + variant);
    std::vector<float> near(n, 0.0f);
    const float k = 1.0f - expf(-TAU * 500.0f / SAMPLE_RATE);
    float a = 0, b = 0;
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE;
        a += k * ((r.f01() * 2.0f - 1.0f) - a);
        b += k * (a - b);
        const float blade = 0.75f + 0.25f * sinf(TAU * 96.0f * t);
        near[i] = b * 2.0f * blade + 0.10f * sinf(TAU * 96.0f * t) + 0.05f * sinf(TAU * 192.0f * t)
                + 0.12f * sinf(TAU * 40.0f * t + variant);
    }
    for (int turn = 0; turn < 36; turn++)
        if (r.f01() < 0.34f) strike(near, (int)((turn / 12.0f + 0.01f) * SAMPLE_RATE), 0.5f, 700.0f, 1900.0f, 180.0f, r);
    const std::vector<float> room = roomTail(near, 0.6f);
    std::vector<float> mix(n);
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE, edge = fminf(fminf(t, len - t) / 0.4f, 1.0f);
        mix[i] = (near[i] * 0.8f + room[i] * 0.2f) * edge;
    }
    return toPcm(mix, 0.6f);
}

// Pant: one breath of a player out of breath, 0.62 s. The inhale (0.20-0.24 s
// from 5 ms) is noise through two-pole resonators at 1.1 and 2.4 kHz (radius
// 0.96), level 0.55, attack 30 ms, release 40 ms. After a 40 ms gap the
// exhale (0.26-0.30 s) is noise through 650 Hz and 1.5 kHz, level 1.0, with
// a 115-130 Hz pulse train under it at 0.12 for the voice, attack 15 ms and
// exp(-6t) decay. The variant moves the formants by up to 8% and the lengths
// by 20 ms each, so three breaths in a row do not repeat. Peak 0.7.
Pcm makePant(int variant)
{
    Rng r(0x9A47ULL + (uint64_t)variant * 131u);
    const float shift = 1.0f + 0.04f * (float)(variant - 1);
    const float inLen = 0.20f + 0.02f * (float)variant, gap = 0.04f;
    const float outLen = 0.30f - 0.02f * (float)variant, f0 = 115.0f + 7.5f * (float)variant;
    const float t0 = 0.005f, outAt = t0 + inLen + gap;
    std::vector<float> d((int)(0.62f * SAMPLE_RATE), 0.0f);
    struct Res { float y1 = 0, y2 = 0; float step(float x, float f, float rr) {
        const float w = TAU * f / SAMPLE_RATE, y = x * (1.0f - rr) * 4.0f + 2.0f * rr * cosf(w) * y1 - rr * rr * y2;
        y2 = y1; y1 = y; return y; } } a, b, c, e;
    float phase = 0;
    for (int i = 0; i < (int)d.size(); i++) {
        const float t = (float)i / SAMPLE_RATE, x = r.f01() * 2.0f - 1.0f;
        float v = 0;
        const float u = t - t0;
        if (u >= 0 && u < inLen) {
            const float env = fminf(1.0f, u / 0.03f) * fminf(1.0f, (inLen - u) / 0.04f);
            v += 0.55f * env * (a.step(x, 1100.0f * shift, 0.96f) + 0.6f * b.step(x, 2400.0f * shift, 0.96f));
        }
        const float o = t - outAt;
        if (o >= 0 && o < outLen) {
            const float env = fminf(1.0f, o / 0.015f) * expf(-o * 6.0f) * fminf(1.0f, (outLen - o) / 0.03f);
            phase += f0 / SAMPLE_RATE;
            const float pulse = phase - floorf(phase) < 0.08f ? 1.0f : 0.0f;
            v += env * (c.step(x, 650.0f * shift, 0.96f) + 0.5f * e.step(x, 1500.0f * shift, 0.96f) + 0.12f * pulse);
        }
        d[i] = v;
    }
    return toPcm(d, 0.7f);
}

// HunterAlert: the hunter's suspicion rising, 0.8 s. Two sniffs at 5 and
// 150 ms, each 70 ms of noise through a two-pole resonator at 1.8 kHz (radius
// 0.95) with a 10 ms attack; then from 0.32 s a 0.38 s grunt, a pulse train
// at 82 Hz (88 Hz for variant 1) falling 15% over its length, through 420 Hz
// and 1.1 kHz resonators, attack 30 ms and exp(-4t) decay. roomTail (0.6 s),
// a quarter wet. Peak 0.69.
Pcm makeHunterAlert(int variant)
{
    const int n = (int)(0.8f * SAMPLE_RATE);
    Rng r(0xA1E27ULL + (uint64_t)variant * 17u);
    std::vector<float> near(n, 0.0f);
    struct Res { float y1 = 0, y2 = 0; float step(float x, float f, float rr) {
        const float w = TAU * f / SAMPLE_RATE, y = x * (1.0f - rr) * 4.0f + 2.0f * rr * cosf(w) * y1 - rr * rr * y2;
        y2 = y1; y1 = y; return y; } } sn, g1, g2;
    const float f0 = variant ? 88.0f : 82.0f, gruntAt = 0.32f, gruntLen = 0.38f;
    float phase = 0;
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE, x = r.f01() * 2.0f - 1.0f;
        float v = 0;
        for (float s0 : { 0.005f, 0.15f }) {
            const float u = t - s0;
            if (u >= 0 && u < 0.07f) v += 0.6f * fminf(1.0f, u / 0.01f) * fminf(1.0f, (0.07f - u) / 0.02f) * sn.step(x, 1800.0f, 0.95f);
        }
        const float o = t - gruntAt;
        if (o >= 0 && o < gruntLen) {
            const float env = fminf(1.0f, o / 0.03f) * expf(-o * 4.0f) * fminf(1.0f, (gruntLen - o) / 0.04f);
            phase += f0 * (1.0f - 0.15f * o / gruntLen) / SAMPLE_RATE;
            const float pulse = phase - floorf(phase) < 0.1f ? 1.0f : 0.0f;
            const float src = pulse + 0.15f * x;
            v += env * (g1.step(src, 420.0f, 0.97f) + 0.5f * g2.step(src, 1100.0f, 0.96f));
        }
        near[i] = v;
    }
    const std::vector<float> room = roomTail(near, 0.6f);
    std::vector<float> mix(n);
    for (int i = 0; i < n; i++) mix[i] = near[i] * 0.75f + room[i] * 0.25f;
    return toPcm(mix, 0.75f);
}

// LandmarkEngine: 3 s of a diesel generator at 1500 rpm, four cylinders:
// 50 firings a second, each a 55 Hz thump (decay 40/s) and 4 ms of noise into
// a 320 Hz resonator, at 0.75-1.0 by a draw, over a 400 Hz whine from the
// alternator. Faded in and out over 0.4 s, as the fan. roomTail (0.7 s), a
// quarter wet. Peak 0.7.
Pcm makeLandmarkEngine(int variant)
{
    const float len = 3.0f;
    const int n = (int)(len * SAMPLE_RATE);
    Rng r(0xD1E5ULL + variant);
    std::vector<float> near(n, 0.0f);
    for (int f = 0; f < 150; f++) {
        const int i0 = (int)((f / 50.0f) * SAMPLE_RATE);
        const float amp = 0.75f + 0.25f * r.f01();
        for (int i = i0; i < n && i < i0 + SAMPLE_RATE / 8; i++) {
            const float u = (float)(i - i0) / SAMPLE_RATE;
            near[i] += amp * 0.5f * sinf(TAU * 55.0f * u) * expf(-u * 40.0f);
        }
        strike(near, i0, amp * 1.4f, 320.0f, 760.0f, 90.0f, r, 4.0f);
    }
    for (int i = 0; i < n; i++) near[i] += 0.025f * sinf(TAU * 400.0f * i / SAMPLE_RATE);
    const std::vector<float> room = roomTail(near, 0.7f);
    std::vector<float> mix(n);
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE, edge = fminf(fminf(t, len - t) / 0.4f, 1.0f);
        mix[i] = (near[i] * 0.75f + room[i] * 0.25f) * edge;
    }
    return toPcm(mix, 0.7f);
}


// Breaker: a main switch thrown, 0.9 s. The lever's impact at 0: a 6 ms
// noise burst into three resonators at 410, 1130 and 2380 Hz (decay 22, 35
// and 60 per second) over a 75 Hz thump decaying at 25 per second. The
// contactor at 55 ms: a 2 ms burst through a 3.2 kHz resonator. From the
// contactor, 100 Hz mains buzz (harmonics 1-3 at 1, 0.5, 0.33, clipped at
// 0.6) decaying at 5 per second, at 0.12. Then roomTail (0.7 s), a fifth
// wet. Peak 0.8.
Pcm makeBreaker()
{
    Rng r(0xB4E1ULL);
    const int n = (int)(0.9f * SAMPLE_RATE);
    std::vector<float> near(n);
    const float fr[3] = { 410.0f, 1130.0f, 2380.0f }, dk[3] = { 22.0f, 35.0f, 60.0f };
    float y1[4] = {}, y2[4] = {};
    auto reson = [&](int k, float f, float decay, float x) {
        const float rr = expf(-decay / SAMPLE_RATE), w = TAU * f / SAMPLE_RATE;
        const float y = x * (1.0f - rr) * 8.0f + 2.0f * rr * cosf(w) * y1[k] - rr * rr * y2[k];
        y2[k] = y1[k]; y1[k] = y;
        return y;
    };
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE, x = r.f01() * 2.0f - 1.0f;
        const float hit = t < 0.006f ? x * (1.0f - t / 0.006f) : 0.0f;
        float metal = 0;
        for (int k = 0; k < 3; k++) metal += reson(k, fr[k], dk[k], hit) * (k == 0 ? 1.0f : 0.6f);
        const float thump = sinf(TAU * 75.0f * t) * expf(-t * 25.0f);
        const float u = t - 0.055f;
        const float snap = reson(3, 3200.0f, 120.0f, u >= 0 && u < 0.002f ? x : 0.0f);
        float buzz = 0;
        if (u >= 0) {
            float b = sinf(TAU * 100.0f * u) + 0.5f * sinf(TAU * 200.0f * u) + 0.33f * sinf(TAU * 300.0f * u);
            buzz = clampf(b, -0.6f, 0.6f) * expf(-u * 5.0f) * 0.12f;
        }
        near[i] = metal + thump * 0.5f + snap * 0.7f + buzz;
    }
    const std::vector<float> room = roomTail(near, 0.7f);
    std::vector<float> d(n);
    for (int i = 0; i < n; i++) d[i] = near[i] * 0.8f + room[i] * 0.2f * 2.2f;
    return toPcm(d, 0.8f);
}

// The Animation's laugh: five "ha"s on old film. Each is a sawtooth pulse
// train through two RBJ band-passes at 700 and 1200 Hz (an "ah"), 0.13 s with a
// 10 ms rise, 0.06 s apart. The pitch falls from 270 to 140 Hz across the
// laugh, with a 7 Hz vibrato of 6% and a 0.8 Hz wow of 4%, as film running off
// speed. A one-pole low-pass at 3.5 kHz and roomTail (0.9 s, a quarter wet)
// put it outside, somewhere. 1.3 s, peak 0.8.
Pcm makeCackle()
{
    const int n = (int)(1.3f * SAMPLE_RATE);
    Rng r(9401u);
    auto bandOf = [](float f, float q, float &b0, float &a1, float &a2) {
        float w = TAU * f / SAMPLE_RATE, alpha = sinf(w) / (2.0f * q), a0 = 1.0f + alpha;
        b0 = alpha / a0; a1 = -2.0f * cosf(w) / a0; a2 = (1.0f - alpha) / a0;
    };
    float f1b, f1a1, f1a2, f2b, f2a1, f2a2;
    bandOf(700.0f, 2.5f, f1b, f1a1, f1a2);
    bandOf(1200.0f, 3.0f, f2b, f2a1, f2a2);
    float x1 = 0, x2 = 0, y1 = 0, y2 = 0, u1 = 0, u2 = 0, v1 = 0, v2 = 0, phase = 0, lp = 0;
    const float soften = 1.0f - expf(-TAU * 3500.0f / SAMPLE_RATE);
    std::vector<float> near(n);
    for (int i = 0; i < n; i++) {
        const float t = (float)i / SAMPLE_RATE;
        const float f0 = (270.0f - 130.0f * fminf(t / 1.0f, 1.0f)) * (1.0f + 0.06f * sinf(TAU * 7.0f * t))
                       * (1.0f + 0.04f * sinf(TAU * 0.8f * t));
        phase += f0 / SAMPLE_RATE;
        phase -= floorf(phase);
        const float x = (2.0f * phase - 1.0f) + 0.15f * (r.f01() * 2.0f - 1.0f);
        float a = f1b * x - f1b * x2 - f1a1 * y1 - f1a2 * y2; x2 = x1; x1 = x; y2 = y1; y1 = a;
        float b = f2b * x - f2b * u2 - f2a1 * v1 - f2a2 * v2; u2 = u1; u1 = x; v2 = v1; v1 = b;
        const float st = fmodf(t, 0.19f);
        const int syl = (int)(t / 0.19f);
        float env = syl < 5 && st < 0.13f ? (1.0f - expf(-st / 0.010f)) * expf(-st * 9.0f) : 0.0f;
        env *= 1.0f - 0.1f * syl;
        lp += soften * ((a + 0.7f * b) * env - lp);
        near[i] = lp;
    }
    const std::vector<float> room = roomTail(near, 0.9f);
    std::vector<float> mix(n);
    for (int i = 0; i < n; i++) mix[i] = near[i] * 0.75f + room[i] * 0.25f * 2.2f;
    return toPcm(mix, 0.8f);
}

ClipSpec clipSpec(Sfx sfx) {
    switch (sfx) {
    case Sfx::Step: case Sfx::SwimStroke:
    case Sfx::EntStep: case Sfx::EntStepThrough:
    case Sfx::StepConcrete: case Sfx::StepTile: case Sfx::StepWood: case Sfx::StepGrass: return { 4, 1.0f, 1.0f };
    case Sfx::SplashIn: case Sfx::SplashOut:
    case Sfx::FarDoor: case Sfx::FarClang: case Sfx::FarPop:
    case Sfx::FarBoom: case Sfx::FarJingle:
    case Sfx::DoorShut: case Sfx::DoorKnock: case Sfx::Choke: case Sfx::Cough:
    case Sfx::Shutter: return { 3, 1.0f, 1.0f };
    case Sfx::GlassBreak: return { 1, 1.0f, 0.9f };
    case Sfx::GlassStep:  return { 3, 1.0f, 0.8f };
    case Sfx::Hit:       return { 1, 1.7f, 0.40f };
    case Sfx::Kill:      return { 1, 0.55f, 0.80f };
    case Sfx::Heartbeat: return { 1, 1.0f, 0.55f };
    case Sfx::TapeChime: return { 1, 1.0f, 0.6f };
    case Sfx::Gulp:      return { 1, 1.0f, 0.60f };
    case Sfx::Groan:     return { 1, 1.0f, 0.85f };
    case Sfx::Hurt:      return { 1, 1.0f, 0.8f };
    case Sfx::TileCreak: return { 1, 1.0f, 0.7f };
    case Sfx::TileCrash: return { 2, 1.0f, 0.85f };
    case Sfx::Vend:      return { 1, 1.0f, 0.75f };
    case Sfx::Shush:     return { 1, 1.0f, 0.8f };
    case Sfx::SlotSpin:  return { 1, 1.0f, 0.55f };
    case Sfx::SlotWin:   return { 1, 1.0f, 0.65f };
    case Sfx::Jackpot:   return { 1, 1.0f, 0.85f };
    case Sfx::GiftOpen:  return { 1, 1.0f, 0.65f };
    case Sfx::JackInBox: return { 1, 1.0f, 0.9f };
    case Sfx::CoinDrop:  return { 1, 1.0f, 0.7f };
    case Sfx::Lighter:   return { 1, 1.0f, 0.6f };
    case Sfx::Drag:      return { 1, 1.0f, 0.5f };
    case Sfx::Exhale:    return { 1, 1.0f, 0.5f };
    case Sfx::HoldBreath: return { 1, 1.0f, 0.6f };
    case Sfx::NotePaper:  return { 1, 1.0f, 0.7f };
    case Sfx::LightSwitch: return { 1, 1.0f, 0.75f };
    case Sfx::DrainRun:   return { 2, 1.0f, 0.6f };
    case Sfx::DrainStart: return { 1, 1.0f, 0.7f };
    case Sfx::TrapSnap:   return { 1, 1.0f, 0.85f };
    case Sfx::MothFlutter: return { 1, 1.0f, 0.6f };
    case Sfx::PhoneRing:  return { 2, 1.0f, 0.75f };
    case Sfx::PhoneVoice: return { 1, 1.0f, 0.8f };
    case Sfx::Squawk:     return { 3, 1.0f, 0.85f };
    case Sfx::VentGrate:  return { 1, 1.0f, 0.75f };
    case Sfx::VentCrawl:  return { 2, 1.0f, 0.6f };
    case Sfx::LiftCall:   return { 1, 1.0f, 0.7f };
    case Sfx::LiftDing:   return { 1, 1.0f, 0.85f };
    case Sfx::CanKick:    return { 2, 1.0f, 0.8f };
    case Sfx::CanSet:     return { 1, 1.0f, 0.6f };
    case Sfx::LurkPulse:  return { 1, 1.0f, 0.7f };
    case Sfx::AshTap:     return { 1, 1.0f, 0.8f };
    case Sfx::LighterSpark: return { 1, 1.0f, 0.6f };
    case Sfx::Breaker:    return { 1, 1.0f, 0.8f };
    case Sfx::RouletteSpin: return { 1, 1.0f, 0.7f };
    case Sfx::AtmBeep:    return { 1, 1.0f, 0.6f };
    case Sfx::AtmCash:    return { 1, 1.0f, 0.7f };
    case Sfx::LandmarkPrinter: return { 2, 1.0f, 0.8f };
    case Sfx::LandmarkClock:   return { 2, 1.0f, 0.85f };
    case Sfx::LandmarkFan:     return { 2, 1.0f, 0.7f };
    case Sfx::LandmarkEngine:  return { 2, 1.0f, 0.8f };
    case Sfx::Pant:            return { 3, 1.0f, 0.5f };
    case Sfx::HunterAlert:     return { 2, 1.0f, 0.8f };
    default:             return { 1, 1.0f, 1.0f };
    }
}

std::string clipRecording(Sfx sfx, int variant) {
    const char *stem = sfx == Sfx::SplashIn ? "sounds/water/splash_in_"
                     : sfx == Sfx::SplashOut ? "sounds/water/splash_out_"
                     : sfx == Sfx::SwimStroke ? "sounds/water/swim_" : nullptr;
    if (!stem) return {};
    return stem + std::to_string(variant + 1) + ".ogg";
}

// Each variant has its own seed. The hunter's steps use different seeds from
// the player's.
Pcm clipPcm(Sfx sfx, int variant) {
    switch (sfx) {
    case Sfx::Step:           return makeFootstep(100 + variant * 17);
    case Sfx::EntStep:        return makeFootstep(300 + variant * 23);
    case Sfx::EntStepThrough: return makeFootstep(300 + variant * 23, true);
    case Sfx::StepConcrete:   return makeShoeStep(500 + variant * 19, Footing::Concrete);
    case Sfx::StepTile:       return makeShoeStep(600 + variant * 29, Footing::Tile);
    case Sfx::StepWood:       return makeWoodStep(700 + variant * 13);
    case Sfx::SplashIn: case Sfx::SplashOut: case Sfx::SwimStroke: return {};
    case Sfx::MannequinStep:  return makeWoodStep(739);
    case Sfx::Click:          return makeClick();
    case Sfx::Scare: case Sfx::Hit: case Sfx::Kill: return makeJumpscare();
    case Sfx::Win:            return makeWinChime();
    case Sfx::FlareStrike:    return makeFlareStrike();
    case Sfx::Shot:           return makeGunshot();
    case Sfx::Pop:            return makeBalloonPop();
    case Sfx::Heartbeat:      return makeHeartbeat();
    case Sfx::TapeChime:      return makeTapeChime();
    case Sfx::Gulp:           return gulpPcm();
    case Sfx::Groan:          return makeFloorGroan();
    case Sfx::Hurt:           return makeHurt();
    case Sfx::TileCreak:      return makeTileCreak();
    case Sfx::TileCrash:      return makeTileCrash(variant);
    case Sfx::FarDoor:        return makeFarDoor(variant);
    case Sfx::FarClang:       return makeFarClang(variant);
    case Sfx::FarPop:         return makeFarPop(variant);
    case Sfx::FarBoom:        return makeFarBoom(variant);
    case Sfx::DoorShut:       return makeDoorShut(variant);
    case Sfx::DoorKnock:       return makeDoorKnock(variant);
    case Sfx::Vend:           return makeVend();
    case Sfx::Shush:          return makeShush();
    case Sfx::Whistle:        return makeWhistle();
    case Sfx::Gasp:           return makeGasp();
    case Sfx::Choke:          return makeChoke(variant);
    case Sfx::GlassStep:      return makeGlassStep(variant);
    case Sfx::FarJingle:      return makeFarJingle(variant);
    case Sfx::SlotSpin:       return makeSlotSpin();
    case Sfx::SlotWin:        return makeSlotWin();
    case Sfx::Jackpot:        return makeJackpot();
    case Sfx::Lighter:        return makeLighter();
    case Sfx::Drag:           return makeDrag();
    case Sfx::Exhale:         return makeExhale();
    case Sfx::Cough:          return makeCough(variant);
    case Sfx::StepGrass:      return makeGrassStep(800 + variant * 31);
    case Sfx::GiftOpen:       return makeGiftOpen();
    case Sfx::JackInBox:      return makeJackInBox();
    case Sfx::CoinDrop:       return makeCoinDrop();
    case Sfx::Shutter:        return makeShutter(variant);
    case Sfx::Cackle:         return makeCackle();
    case Sfx::GlassBreak:     return makeGlassBreak();
    case Sfx::HoldBreath:     return makeHoldBreath();
    case Sfx::NotePaper:      return makeNotePaper();
    case Sfx::LightSwitch:    return makeLightSwitch();
    case Sfx::DrainRun:       return makeDrainRun(variant);
    case Sfx::DrainStart:     return makeDrainStart();
    case Sfx::TrapSnap:       return makeTrapSnap();
    case Sfx::MothFlutter:    return makeMothFlutter();
    case Sfx::PhoneRing:      return makePhoneRing(variant);
    case Sfx::PhoneVoice:     return makePhoneVoice();
    case Sfx::Squawk:         return makeSquawk(variant);
    case Sfx::VentGrate:      return makeVentGrate();
    case Sfx::VentCrawl:      return makeVentCrawl(variant);
    case Sfx::LiftCall:       return makeLiftCall();
    case Sfx::LiftDing:       return makeLiftDing();
    case Sfx::CanKick:        return makeCanKick(variant);
    case Sfx::CanSet:         return makeCanSet();
    case Sfx::LurkPulse:      return makeLurkPulse();
    case Sfx::AshTap:         return makeAshTap();
    case Sfx::LighterSpark:   return makeLighterSpark();
    case Sfx::Breaker:        return makeBreaker();
    case Sfx::RouletteSpin:   return makeRouletteSpin();
    case Sfx::AtmBeep:        return makeAtmBeep();
    case Sfx::AtmCash:        return makeAtmCash();
    case Sfx::LandmarkPrinter: return makeLandmarkPrinter(variant);
    case Sfx::LandmarkClock:   return makeLandmarkClock(variant);
    case Sfx::LandmarkFan:     return makeLandmarkFan(variant);
    case Sfx::LandmarkEngine:  return makeLandmarkEngine(variant);
    case Sfx::Pant:            return makePant(variant);
    case Sfx::HunterAlert:     return makeHunterAlert(variant);
    }
    return {};
}

PanGains panGains(float bearing) {
    float right = clampf((bearing + 1.0f) * 0.5f, 0.0f, 1.0f), left = 1.0f - right;
    return { 0.5f * left * (3.0f - left * left), 0.5f * right * (3.0f - right * right) };
}

void LoopLevels::step(const LoopCue &cue, float dt, float hum) {
    float k = 1 - expf(-3.0f * dt);
    underwater += ((cue.underwater ? 0.5f : 0.0f) - underwater) * (1 - expf(-8.0f * dt));
    // LEVEL FUN: the music plays a little flat, with a slowly wandering pitch
    // like a worn tape, and is quieter during a blackout. Slowed to 0.84 it
    // dragged; the tune should still bounce.
    // A stop (Sim::music) winds it down like a turntable losing power: pitch
    // to 0.35 of its own and level to nothing over 0.7 s. It comes back up
    // over 0.4 s.
    partyStop = fminf(1.0f, fmaxf(0.0f, partyStop + (cue.partyStopped ? dt / 0.7f : -dt / 0.4f)));
    float spin = 1.0f - partyStop;
    partyBase += ((cue.party ? 0.32f * hum : 0.0f) - partyBase) * k;
    party = partyBase * spin;
    t += dt;
    partyPitch = (0.97f + 0.012f * sinf(t * 0.41f) + 0.004f * sinf(t * 1.9f)) * (0.35f + 0.65f * spin);
}
