#include "hud.h"
#include "hud_icons.h"
#include "levels.h"
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace {

constexpr Rgba BLACK_RGBA = { 0, 0, 0, 255 };

// raylib's Fade: the colour at a clamped share of full alpha.
Rgba fade(Rgba c, float a) {
    a = a < 0.0f ? 0.0f : a > 1.0f ? 1.0f : a;
    return { c.r, c.g, c.b, (uint8_t)(255.0f * a) };
}

std::string fmt(const char *f, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, f);
    vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}

// What the escape card says about the level ahead, and the line shown on
// arriving. Null for a plain arrival.
const char *arrivalCard(Sim::Arrival a) {
    switch (a) {
    case Sim::Arrival::PowerOut: return "THE POWER IS OUT HERE";
    case Sim::Arrival::Followed: return "SOMETHING FOLLOWED YOU THROUGH";
    case Sim::Arrival::Dusk: return "NIGHT IS COMING";
    case Sim::Arrival::Stirring: return "SOMETHING IN THE WATER IS AWAKE";
    default: return nullptr;
    }
}

const char *arrivalHint(Sim::Arrival a) {
    switch (a) {
    case Sim::Arrival::PowerOut: return "the power is out  ·  find a breaker panel to turn it back on";
    case Sim::Arrival::Followed: return "something came through after you  ·  keep moving";
    case Sim::Arrival::Dusk: return "the sun is going down  ·  find a house before dark";
    case Sim::Arrival::Stirring: return "something in the deep water is awake  ·  stay in the shallows";
    default: return nullptr;
    }
}

struct ItemSlot {
    Icon icon;
    const char *name;
    char key;            // on a keyboard; 0 for a thing you never hold
    int pick;            // what a tap does: a WEAPON_, SLOT_WATER or SLOT_NONE
    std::string count;
    bool have;           // false draws it dim
    int x = 0, y = 0, size = 0;
};

struct Hud {
    const Sim &sim;
    const HudInput &in;
    const HudMeasure &measure;
    std::vector<HudDraw> out;
    int sw, sh;

    // Every HUD size was tuned for an 850 px high window; this scales it to the
    // current window height. Fractions of the screen (sh / 2, sw / 3) are
    // already resolution-independent and must not be scaled.
    int hud(float px) const {
        const float scale = in.touch ? fmaxf(sh / 850.0f, TOUCH_SCALE) : sh / 850.0f;
        int v = (int)(px * scale + 0.5f);
        return v < 1 ? 1 : v;
    }
    // A phone on its side is about 340 px high, which would make a line 6 px.
    static constexpr float TOUCH_SCALE = 0.62f;
    static constexpr int TOUCH_TEXT = 11;   // no line is drawn smaller, unless to fit its width
    int legible(int px) const { return in.touch ? std::max(px, TOUCH_TEXT) : px; }

    // Where a line of play's goes, by the distance from the window's edge it
    // has with no buttons in the way.
    int packBottom = 0;   // on touch, where the meters and items end (touchPack)
    // A notice's place in the stack under the top buttons, on touch.
    int stacked(int n) const { return std::max(packBottom, (int)(in.room.top * sh)) + hud(8) + n * hud(23); }
    int fromTop(float y) const {
        return !in.touch ? hud(y) : stacked(y < 90 ? 0 : y < 110 ? 1 : 2);
    }
    int fromBottom(float y) const {
        if (!in.touch) return sh - hud(y);
        if (y < 100)   // the cover line and the bars sit on the buttons
            return in.room.bottom > 0 ? (int)((1 - in.room.bottom) * sh) - hud(y - 20) : sh - hud(y);
        return stacked(y > 270 ? 2 : y > 220 ? 3 : y > 200 ? 4 : y > 160 ? 5 : y > 130 ? 6 : 7);
    }

    void raw(const std::string &t, int x, int y, int px, Rgba c) {
        HudDraw d{ HudDraw::Text };
        d.x = x; d.y = y; d.h = px; d.col = c; d.text = t;
        out.push_back(d);
    }
    void box(HudDraw::Kind k, int x, int y, int w, int h, Rgba c, Rgba c2 = {}) {
        HudDraw d{ k };
        d.x = x; d.y = y; d.w = w; d.h = h; d.col = c; d.col2 = c2;
        out.push_back(d);
    }
    void rect(int x, int y, int w, int h, Rgba c) { box(HudDraw::Rect, x, y, w, h, c); }

    // A dark offset copy behind every string, scaled with the text and using its
    // alpha, so a fading line fades its shadow too. Without it the inventory is
    // unreadable over the Poolrooms' white tile.
    void text(const std::string &t, int x, int y, int px, Rgba c) {
        int o = hud(1);
        raw(t, x + o, y + o, px, fade(BLACK_RGBA, c.a / 255.0f * 0.7f));
        raw(t, x, y, px, c);
    }

    // Shrink a centred line that does not fit in 92% of the screen width rather
    // than clip it (a portrait phone is narrow). Text width is close to linear
    // in size, so one proportional step is within a pixel or two; the loop only
    // rounds down.
    int fitSize(const std::string &t, int px, int maxW) const {
        if (px < 1) px = 1;
        if (maxW <= 0) return px;
        int w = measure(t.c_str(), px);
        if (w <= maxW) return px;
        px = px * maxW / (w > 0 ? w : 1);
        while (px > 1 && measure(t.c_str(), px) > maxW) px--;
        return px < 1 ? 1 : px;
    }
    int fitW() const { return (int)(sw * (in.touch ? in.room.width : 0.92f)); }

    // Centred on cx, measured at the size it is drawn at.
    void textC(const std::string &t, int cx, int y, int px, Rgba c) {
        px = fitSize(t, legible(px), fitW());
        // raylib's font goes no smaller than 10 px, so on a phone a line too
        // long at that breaks in two, at a dot if it has one.
        if (in.touch && px < 10) {
            const size_t mid = t.size() / 2;
            size_t cut = std::string::npos, skip = 1;
            for (const char *at : { " · ", " " }) {
                for (size_t i = t.find(at); i != std::string::npos; i = t.find(at, i + 1))
                    if (cut == std::string::npos || std::max(i, mid) - std::min(i, mid) < std::max(cut, mid) - std::min(cut, mid)) cut = i;
                skip = strlen(at);
                if (cut != std::string::npos) break;
            }
            if (cut != std::string::npos) {
                const std::string a = t.substr(0, cut), b = t.substr(cut + skip);
                const int p = std::max(10, std::min(fitSize(a, TOUCH_TEXT, fitW()), fitSize(b, TOUCH_TEXT, fitW())));
                text(a, cx - measure(a.c_str(), p) / 2, y, p, c);
                text(b, cx - measure(b.c_str(), p) / 2, y + p + 1, p, c);
                return;
            }
        }
        text(t, cx - measure(t.c_str(), px) / 2, y, px, c);
    }
    // Its right edge on rx.
    void textR(const std::string &t, int rx, int y, int px, Rgba c) {
        px = legible(px);
        text(t, rx - measure(t.c_str(), px), y, px, c);
    }

    void deathCard(float timeF);
    void titleCard(float timeF);
    void play(double now, double elapsed, bool &everFlashed);
    void touchPack(double now, double elapsed, bool everFlashed);

    // The item slots: a row at the bottom left, or on touch the top left corner
    // under the meters, where a tap picks one (hudSlotAt). Their place must not
    // move with what you hold, or a tap would land on a neighbour.
    std::vector<ItemSlot> slots() const;
    std::string heldHint() const;
    void drawSlots(double now);
    bool sideways() const { return in.room.bottom <= 0; }
    int slotLeft() const { return hud(in.touch ? 12 : 16); }
    int packRight() const { return (int)(in.room.left * sw) - hud(8); }
    int meterRow() const { return legible(hud(15)) + hud(5); }
    int slotTop() const { return hud(36) + meterRow() * (sideways() ? 1 : 2); }
    // Sideways one row has to clear DUCK; upright, four fit beside THROW.
    int slotSize() const {
        return !in.touch ? hud(52) : sideways() ? hud(58) : std::min(hud(60), (packRight() - slotLeft() - 3 * hud(4)) / 4);
    }
};

void Hud::deathCard(float timeF) {
    float a = clampf(sim.deathT > Sim::DEATH_CARD - 0.6f ? (Sim::DEATH_CARD - sim.deathT) / 0.6f : sim.deathT / 1.0f, 0, 1);
    if (in.replaying) {
        // The tape plays first (the platform draws it), then the text fades in
        // over its last frame.
        a = fminf(clampf(sim.deathT, 0, 1), in.cardAlpha);
        rect(0, 0, sw, sh, fade({ 10, 3, 3, 255 }, 0.66f * a));
        if (sim.deathT < 1.0f) rect(0, 0, sw, sh, fade(BLACK_RGBA, 1.0f - sim.deathT));
    } else rect(0, 0, sw, sh, fade({ 10, 3, 3, 255 }, 0.88f));
    textC(sim.deathTitle, sw / 2, sh / 3, hud(54), fade({ 178, 34, 24, 255 }, a));
    textC(fmt("%s took you on %s   ·   level %d of %d", sim.deathBy, LEVELS[sim.deathLevel].name,
              LEVEL_DEPTH[sim.deathLevel] + 1, NLEVELS), sw / 2, sh / 3 + hud(74), hud(20),
          fade({ 176, 132, 122, 255 }, a * 0.95f));
    textC(fmt("%02d:%02d   ·   %d m wandered   ·   %d hunter%s put down", (int)sim.deathTime / 60,
              (int)sim.deathTime % 60, sim.deathM, sim.deathKills, sim.deathKills == 1 ? "" : "s"),
          sw / 2, sh / 3 + hud(106), hud(18), fade({ 150, 118, 110, 255 }, a * 0.9f));
    textC(fmt("run %d   ·   deepest ever  %s   ·   longest run  %02d:%02d", sim.deathCount,
              LEVELS[sim.best.deepest].name, sim.best.longestRun / 60, sim.best.longestRun % 60),
          sw / 2, sh / 3 + hud(140), hud(16), fade({ 130, 106, 100, 255 }, a * 0.8f));
    // What the death keeps (the left pack, pack.cpp).
    const LeftPack &pk = sim.best.pack;
    textC(pk.level >= 0 ? fmt("your pack is left on %s: %s", LEVELS[pk.level].name, Sim::packContents(pk).c_str())
                        : std::string("you carried nothing. no pack is left."),
          sw / 2, sh / 3 + hud(172), hud(17), fade({ 214, 190, 120, 255 }, a * 0.9f));
    if (pk.level >= 0)
        textC("the next run can take it back on that level. die first and it is lost.", sw / 2, sh / 3 + hud(198),
              hud(15), fade({ 170, 150, 110, 255 }, a * 0.8f));
    if (sim.deathT < Sim::DEATH_CARD - Sim::DEATH_CARD_HOLD)
        textC(in.touch ? "tap anywhere to descend again" : "press any key to descend again", sw / 2,
              sh * 2 / 3 + hud(30), hud(18),
              fade({ 168, 144, 112, 255 }, a * (0.45f + 0.55f * (0.5f + 0.5f * sinf(timeF * 3.0f)))));
}

void Hud::titleCard(float timeF) {
    const Rgba paper = { 232, 234, 226, 255 };
    const Rgba muted = { 174, 182, 174, 255 };
    const Rgba red = { 196, 58, 46, 255 };
    const int margin = sw * 6 / 100;
    const int width = sw - 2 * margin;
    const int rule = hud(1);
    auto line = [&](const std::string &t, int y, int size, Rgba colour) {
        text(t, margin, y, fitSize(t, legible(hud(size)), width), colour);
    };

    box(HudDraw::GradientH, 0, 0, sw, sh, fade(BLACK_RGBA, 0.78f), fade(BLACK_RGBA, 0.08f));
    box(HudDraw::GradientV, 0, sh / 2, sw, sh - sh / 2, fade(BLACK_RGBA, 0), fade(BLACK_RGBA, 0.88f));

    const int marker = hud(9);
    const int top = sh * 7 / 100;
    rect(margin, top + hud(3), marker, marker,
         fade(red, 0.75f + 0.25f * sinf(timeF * 2.0f)));
    const std::string label = "REC / UNIDENTIFIED LOCATION";
    text(label, margin + marker + hud(12), top,
         fitSize(label, hud(16), width - marker - hud(12)), muted);
    rect(margin, top + hud(35), width, rule, { 174, 182, 174, 65 });

    line("THE", sh * 27 / 100, 28, paper);
    text("BACKROOMS", margin, sh * 32 / 100, fitSize("BACKROOMS", std::min(hud(112), sh * 14 / 100), width), paper);
    line("NO KNOWN EXIT", sh * 49 / 100, 16, muted);

    const int startY = sh * 61 / 100;
    rect(margin, startY, hud(3), hud(30), red);
    const std::string start = in.touch ? "TAP ANYWHERE TO ENTER" : "PRESS ANY KEY TO ENTER";
    text(start, margin + hud(18), startY + hud(4),
         fitSize(start, hud(23), width - hud(18)), paper);

    const Records &b = sim.best;
    int recordY = sh * 71 / 100;
    if (b.escapes || b.kills || b.metres || b.wins || b.tapes) {
        line(fmt("RECORD / %d escaped   /   %d hunters   /   %d m", b.wins, b.kills, b.metres),
             recordY, 16, muted);
        recordY += hud(24);
        if (b.tapes > 0) {
            line(fmt("%d tape%s recovered", b.tapes, b.tapes == 1 ? "" : "s"), recordY, 16, muted);
            recordY += hud(24);
        }
    }
    if (b.deepest > 0 || b.longestRun > 0)
        line(fmt("%s   /   longest run %02d:%02d", LEVELS[b.deepest].name,
                 b.longestRun / 60, b.longestRun % 60), recordY, 16, muted);

    rect(margin, sh - hud(98), width, rule, { 174, 182, 174, 65 });
    const bool narrow = sw < sh;
    if (narrow) {
        line(in.touch ? "STICK move   /   AIM sights" : "WASD move   /   SHIFT run", sh - hud(84), 16, muted);
        line(in.touch ? "LAMP torch   /   ITEM cycle" : "C squeeze   /   F flashlight", sh - hud(60), 16, muted);
    } else {
        line(in.touch ? "STICK move   /   AIM sights   /   LAMP torch   /   ITEM cycle"
                      : "WASD move   /   SHIFT run   /   C squeeze   /   F flashlight",
             sh - hud(76), 16, muted);
    }
    line(fmt("Find the way on through %d levels. The last one leads out.", NLEVELS), sh - hud(narrow ? 36 : 49), 16, muted);
}

// Everything you can carry, in the order of its keys. What you can take in your
// hand is always listed, so the row teaches what there is to find; the gun, the
// cigarettes, keys and cans join it once you have one.
std::vector<ItemSlot> Hud::slots() const {
    std::vector<ItemSlot> v;
    const bool coins = sim.coins > 0;
    v.push_back({ coins ? Icon::Coin : Icon::Hand, coins ? "coins" : "hands", '1', WEAPON_HANDS,
                  coins ? fmt("%d", sim.coins) : "", true });
    v.push_back({ Icon::Flare, "flares", '2', WEAPON_FLARE, fmt("%d", sim.flares), sim.flares > 0 });
    v.push_back({ Icon::Water, "water", '3', SLOT_WATER, fmt("%d", sim.almond), sim.almond > 0 });
    v.push_back({ Icon::Deck, sim.deck.carried ? "tapes" : "left", '4', WEAPON_DECK,
                  sim.deck.playing ? fmt("%ds", (int)sim.deck.t + 1) : fmt("%d", sim.tapes),
                  sim.deck.carried && (sim.tapes > 0 || sim.deck.playing) });
    if (sim.hasRevolver)
        v.push_back({ Icon::Revolver, "gun", '5', WEAPON_REVOLVER, fmt("%d", sim.ammo), sim.ammo > 0 });
    if (sim.hasCigs)   // the luck shows for as long as it holds
        v.push_back({ Icon::Cigs, sim.charmed ? "lucky" : "cigs", '6', WEAPON_CIGS, fmt("%d", sim.cigs),
                      sim.level == CASINO && (sim.cigs > 0 || sim.smoke.burnT > 0) });
    if (sim.keys > 0) v.push_back({ Icon::Key, "keys", 0, SLOT_NONE, fmt("%d", sim.keys), true });
    if (sim.emptyCans > 0) v.push_back({ Icon::Can, "cans", 0, WEAPON_HANDS, fmt("%d", sim.emptyCans), true });

    const int s = slotSize(), gap = hud(4), x0 = slotLeft(), right = in.touch ? packRight() : sw;
    int x = x0, y = in.touch ? slotTop() : sh - hud(12) - s;   // low enough to pass under the breath prompt
    for (ItemSlot &i : v) {
        if (x > x0 && x + s > right) { x = x0; y += s + gap; }
        i.x = x; i.y = y; i.size = s;
        x += s + gap;
    }
    return v;
}

// What the item in your hand does, and with which button.
std::string Hud::heldHint() const {
    const char *fire = in.touch ? "FIRE" : "click", *load = in.touch ? "LOAD" : "R", *use = in.touch ? "USE" : "E";
    if (sim.almond > 0 && sim.drinkT <= 0 && sim.weapon != WEAPON_REVOLVER && (sim.bleeding() || sim.sanity < 0.35f))
        return in.touch ? "tap the water to drink it" : "3 drinks the water";
    switch (sim.weapon) {
    case WEAPON_HANDS: {
        std::string t = sim.coins > 0 ? fmt("%s tosses a coin", fire) : "";
        if (sim.emptyCans > 0) t += fmt("%s%s sets down a can", t.empty() ? "" : " · ", load);
        return t.empty() && sim.hasCigs && sim.level != CASINO ? "the cigarettes only light in the casino" : t;
    }
    case WEAPON_FLARE: return sim.flares > 0 ? fmt("%s throws a flare", fire) : "no flares left";
    case WEAPON_DECK:
        if (!sim.deck.carried) return fmt("you left the tape player · %s picks it up", use);
        return sim.deck.playing ? fmt("%s throws it, still playing", fire)
             : sim.tapes > 0    ? fmt("%s plays a tape", fire) : "the tape player needs a tape";
    case WEAPON_REVOLVER:
        return sim.reloadT > 0 ? "reloading" : sim.ammo == 0 ? fmt("empty · %s reloads", load)
             : in.touch ? "FIRE shoots · AIM aims" : "click shoots · hold right click to aim";
    case WEAPON_CIGS:
        return (sim.smoke.burnT > 0 ? fmt("%s takes a drag · %s taps the ash", fire, load)
                : sim.cigs <= 0 ? std::string("none left")
                : sim.smoke.buttT > 0 ? fmt("%s lights the next from the butt", fire) : fmt("%s lights one", fire))
             + (sim.luckyLeft && sim.cigs > 0 ? " · lucky one last" : "");
    }
    return "";
}

// One box an item: its picture, its name, how many, and its key on a keyboard.
// The one in your hand is lit.
void Hud::drawSlots(double now) {
    const bool thirsty = sim.almond > 0 && (sim.bleeding() || sim.sanity < 0.35f);
    const float pulse = 0.5f + 0.5f * sinf((float)now * 4.2f);
    const Rgba paper = { 226, 218, 194, 235 }, lit = { 250, 214, 130, 255 };
    int bottom = 0, rightmost = 0;
    for (const ItemSlot &i : slots()) {
        const int s = i.size;
        const bool held = i.key && i.pick == sim.weapon, call = i.pick == SLOT_WATER && thirsty;
        rect(i.x, i.y, s, s, held ? Rgba{ 74, 58, 26, 205 } : Rgba{ 10, 10, 9, 150 });
        const Rgba edge = held ? lit : call ? Rgba{ 120, 180, 240, (unsigned char)(90 + 160 * pulse) } : Rgba{ 150, 142, 118, 70 };
        for (int k = 0; k < (held || call ? 2 : 1); ++k) box(HudDraw::RectLines, i.x + k, i.y + k, s - 2 * k, s - 2 * k, edge);

        const int namePx = std::max(10, hud(11)), art = s - namePx - hud(9);
        const int ax = i.x + (s - art) / 2, ay = i.y + hud(4);
        const char *const *rows = iconRows(i.icon);
        for (int r = 0; r < 16; ++r)
            for (int c = 0; c < 16;) {   // a run of one colour is one rectangle
                int e = c + 1;
                while (e < 16 && rows[r][e] == rows[r][c]) ++e;
                if (rows[r][c] != '.') {
                    Rgba col = iconColour(rows[r][c]);
                    if (!i.have) col.a = 70;
                    const int x0 = ax + c * art / 16, y0 = ay + r * art / 16;
                    rect(x0, y0, ax + e * art / 16 - x0, ay + (r + 1) * art / 16 - y0, col);
                }
                c = e;
            }
        const Rgba ink = held ? lit : i.have ? paper : fade(paper, 0.5f);
        const int np = fitSize(i.name, namePx, s - 4), cp = std::max(10, hud(in.touch ? 13 : 15));
        text(i.name, i.x + (s - measure(i.name, np)) / 2, i.y + s - np - 1, np, ink);
        if (!i.count.empty()) text(i.count, i.x + s - measure(i.count.c_str(), cp) - 3, i.y + 3, cp, ink);
        if (i.key && !in.touch) text(std::string(1, i.key), i.x + 4, i.y + 3, std::max(10, hud(11)), fade(paper, 0.6f));
        bottom = std::max(bottom, i.y + s);
        rightmost = std::max(rightmost, i.x + s);
    }
    const std::string hint = heldHint();
    if (!in.touch) {
        if (!hint.empty()) text(hint, slotLeft(), slots()[0].y - hud(24), fitSize(hint, hud(16), sw * 3 / 10), lit);
        return;
    }
    const int px = TOUCH_TEXT + 1;
    if (sideways()) {   // the buttons start under the row, so it goes beside it
        if (!hint.empty()) text(hint, rightmost + hud(12), bottom - px - hud(4), fitSize(hint, px, packRight() - rightmost - hud(12)), lit);
        packBottom = bottom;
    } else {
        const int y = std::max(bottom, (int)(in.room.top * sh)) + hud(7);
        if (!hint.empty()) text(hint, slotLeft(), y, fitSize(hint, px, sw - 2 * slotLeft()), lit);
        packBottom = y + px;
    }
}

// The meters and the items on a phone: along the top left, under the REC mark,
// the one corner with no buttons. Only what there is to say, and no key names.
void Hud::touchPack(double now, double elapsed, bool everFlashed) {
    const int x0 = slotLeft(), px = legible(hud(15)), rowH = meterRow(), right = packRight();
    int x = x0, y = hud(36);
    auto put = [&](const std::string &t, Rgba c) {
        const int w = measure(t.c_str(), px);
        if (x > x0 && x + w > right) { x = x0; y += rowH; }
        text(t, x, y, fitSize(t, px, right - x0), c);
        x += w + hud(14);
    };
    auto meter = [&](const char *name, float full, Rgba c) {
        const int w = hud(60), th = std::max(4, hud(6)), tw = measure(name, px) + hud(6);
        if (x > x0 && x + tw + w > right) { x = x0; y += rowH; }
        text(name, x, y, px, { 206, 198, 172, 215 });
        rect(x + tw - 1, y + (px - th) / 2 - 1, w + 2, th + 2, { 0, 0, 0, 120 });
        rect(x + tw, y + (px - th) / 2, (int)(w * full), th, c);
        x += tw + w + hud(14);
    };
    const float pulse = 0.5f + 0.5f * sinf((float)now * 4.2f);
    Rgba sane = sim.sanity > 0.5f  ? Rgba{ 168, 196, 176, 190 }
              : sim.sanity > 0.25f ? Rgba{ 214, 190, 120, 200 }
                                   : Rgba{ 214, 96, 84, (unsigned char)(150 + 80 * pulse) };
    meter("sanity", sim.sanity, sane);
    if (sim.flashOn || sim.battery < 0.99f)
        meter("lamp", sim.battery, sim.battery < 0.15f ? Rgba{ 220, 90, 70, (unsigned char)(120 + 100 * pulse) }
                                                        : Rgba{ 235, 225, 180, (unsigned char)(sim.flashOn ? 210 : 120) });
    else if (!everFlashed && elapsed > 9.0) put("LAMP · flashlight", { 190, 180, 140, 190 });
    drawSlots(now);
}

void Hud::play(double now, double elapsed, bool &everFlashed) {
    if (in.touch) touchPack(now, elapsed, everFlashed);   // first: the notices stack under it
    if (sim.drinkT <= 0 && (sim.weapon == WEAPON_REVOLVER || (sim.weapon == WEAPON_FLARE && sim.flares > 0))) {
        // The crosshair dot fades as the sights come up.
        HudDraw d{ HudDraw::Circle };
        d.x = sw / 2; d.y = sh / 2; d.r = (float)hud(1.5f); d.col = fade({ 230, 220, 190, 110 }, 1 - sim.aimBlend);
        out.push_back(d);
    }

    if (elapsed < 9.0 && sim.winT <= 0) {   // the intro, held back while the escape screen is up
        float a = 1.0f - clampf((float)elapsed / 3.0f, 0, 1);
        rect(0, 0, sw, sh, fade(BLACK_RGBA, a));
        float ta = clampf((float)elapsed / 1.5f, 0, 1) * (1.0f - clampf(((float)elapsed - 6.0f) / 3.0f, 0, 1));
        char t1[64];   // the level's name, letter-spaced
        int ti = 0;
        for (const char *p = LEVELS[sim.level].name; *p && ti < 60; p++) {
            t1[ti++] = *p;
            // A UTF-8 character is several bytes (Level 0's "·" is two), and a
            // space pushed between them draws as two '?': space characters,
            // not bytes.
            if (((unsigned char)p[1] & 0xC0) == 0x80) continue;
            t1[ti++] = ' ';
            if (*p == ' ') t1[ti++] = ' ';
        }
        t1[ti ? ti - 1 : 0] = 0;
        textC(t1, sw / 2, sh / 3, hud(52), fade({ 220, 205, 150, 255 }, ta));
        textC("if you're reading this, you've already noclipped", sw / 2, sh / 3 + hud(66), hud(18),
              fade({ 160, 150, 110, 255 }, ta * 0.9f));
        if (!in.touch)   // the touch buttons say what they do
            textC("WASD walk   SHIFT or W W run   CTRL crouch   C squeeze   SPACE jump   F flashlight   1/2/4 item   3 drink   M chalk   E vend/pick up",
                  sw / 2, sh - hud(60), hud(16), fade({ 140, 132, 100, 255 }, ta * 0.8f));
        const Records &b = sim.best;
        if (b.escapes || b.kills || b.metres || b.wins) {
            std::string tb = b.tapes > 0
                ? fmt("best: %d got out  ·  %d hunter%s put down  ·  %d m wandered  ·  %d tape%s found", b.wins,
                      b.kills, b.kills == 1 ? "" : "s", b.metres, b.tapes, b.tapes == 1 ? "" : "s")
                : fmt("best: %d got out  ·  %d hunter%s put down  ·  %d m wandered", b.wins, b.kills,
                      b.kills == 1 ? "" : "s", b.metres);
            textC(tb, sw / 2, sh / 3 + hud(98), hud(16), fade({ 150, 140, 105, 255 }, ta * 0.8f));
        }
        textC(fmt("follow the exit tone to the way on · %d levels down · the last exit leads out", NLEVELS),
              sw / 2, sh / 3 + hud(128), hud(16), fade({ 120, 200, 140, 255 }, ta * 0.75f));
    }
    if (sim.winT > 0) {   // escaped
        float a = clampf(sim.winT > 7.2f ? (8.0f - sim.winT) / 0.8f : sim.winT / 7.2f, 0, 1);
        rect(0, 0, sw, sh, fade({ 6, 12, 8, 255 }, a * 0.93f));
        textC("YOU ESCAPED THE BACKROOMS", sw / 2, sh / 3, hud(54), fade({ 120, 235, 145, 255 }, a));
        textC(fmt("out the true door   ·   %02d:%02d   ·   %d m wandered   ·   %d hunter%s put down",
                  (int)sim.winTime / 60, (int)sim.winTime % 60, sim.winM, sim.winKills, sim.winKills == 1 ? "" : "s"),
              sw / 2, sh / 3 + hud(74), hud(20), fade({ 150, 200, 160, 255 }, a * 0.95f));
        textC(fmt("escape #%d   ·   best %d", sim.winCount, sim.best.wins), sw / 2, sh / 3 + hud(106), hud(18),
              fade({ 130, 175, 140, 255 }, a * 0.9f));
        textC("...but the backrooms are patient. a new descent begins.", sw / 2, fromBottom(78), hud(16),
              fade({ 120, 150, 125, 255 }, a * 0.8f));
    }
    if (sim.fellT > 0) {   // fell through a rotten patch
        float a = clampf(sim.fellT / 4.0f, 0, 1);
        rect(0, 0, sw, sh, fade(BLACK_RGBA, a * 0.5f * clampf((sim.fellT - 3.4f) / 0.6f, 0, 1)));
        textC("THE FLOOR GIVES WAY", sw / 2, sh / 2 - hud(30), hud(46), fade({ 200, 180, 120, 255 }, a));
        textC("...there was another floor under this one", sw / 2, sh / 2 + hud(30), hud(18),
              fade({ 150, 138, 110, 255 }, a * 0.9f));
    }
    if (sim.escapeT > 0) {
        float a = clampf(sim.escapeT > 5.4f ? (6.0f - sim.escapeT) / 0.6f : sim.escapeT / 5.4f, 0, 1);
        rect(0, 0, sw, sh, fade(RGBA_WHITE, a * (sim.escapeT > 5.4f ? 0.9f : 0.12f)));
        textC("YOU FOUND AN EXIT", sw / 2, sh / 2 - hud(60), hud(48), fade({ 235, 228, 200, 255 }, a));
        textC(fmt("...it leads to %s.  %d m wandered  ·  %s", LEVELS[sim.level].name,
                  (int)sim.distWalked, fmt("%02d:%02d", (int)elapsed / 60, (int)elapsed % 60).c_str()),
              sw / 2, sh / 2 + hud(4), hud(18), fade({ 180, 170, 140, 255 }, a));
        textC(sim.finalLevel() ? fmt("LEVEL %d OF %d  ·  THE LAST  ·  ITS EXIT LEADS OUT", NLEVELS, NLEVELS)
                               : fmt("LEVEL %d OF %d", LEVEL_DEPTH[sim.level] + 1, NLEVELS),
              sw / 2, sh / 2 + hud(36), hud(20), fade(sim.finalLevel() ? Rgba{ 120, 235, 145, 255 } : Rgba{ 235, 228, 200, 255 }, a));
        if (const char *st = arrivalCard(sim.arrival))
            textC(st, sw / 2, sh / 2 + hud(68), hud(20), fade({ 225, 120, 90, 255 }, a));
        if (sim.packSpot.wanted)
            textC("YOUR PACK IS ON THIS LEVEL", sw / 2, sh / 2 + hud(98), hud(18), fade({ 214, 190, 120, 255 }, a));
    }
    if (sim.killT > 0) {
        float a = clampf(sim.killT / 3.0f, 0, 1);
        const char *t = (sim.level == LEVEL_FUN) ? "THE PARTYGOER IS DOWN" : sim.clarkLevel() ? "PIRATE CLARK IS DOWN"
                      : sim.level == MOTION ? "THE ANIMATION IS DOWN" : "THE SMILER IS DOWN";
        textC(t, sw / 2, sh / 2 - hud(96), hud(44), fade({ 205, 60, 40, 255 }, a));
        textC(fmt("...but nothing stays down, down here   ·   %d put down", sim.killCount), sw / 2, sh / 2 - hud(44),
              hud(18), fade({ 150, 122, 100, 255 }, a * 0.9f));
    }
    if (sim.closeCallT > 0) {   // the hunter passed close by while the player was hidden
        float a = clampf(sim.closeCallT > 2.3f ? (3.0f - sim.closeCallT) / 0.7f : sim.closeCallT / 1.4f, 0, 1);
        textC("IT STOOD RIGHT THERE", sw / 2, sh / 2 - hud(130), hud(30), fade({ 200, 70, 60, 255 }, a));
        textC("...and never saw you", sw / 2, sh / 2 - hud(98), hud(15), fade({ 160, 130, 120, 220 }, a * 0.9f));
    }
    if (sim.mannequin.active) {
        const char *state = sim.mannequin.warded ? "THE MANNEQUIN · HELD BACK BY THE FLARE"
                          : sim.mannequin.pinned ? "THE MANNEQUIN · PINNED IN FRAME"
                          : "THE MANNEQUIN · KEEP IT IN VIEW";
        textC(state,sw/2,fromTop(95),hud(18),{225,206,164,255});
        textC(in.touch ? "Keep it centred · FLARE to make room · break sight and get away"
                       : "Keep it centred · Q for a flare · break sight and get away",
              sw/2,fromTop(122),hud(15),{185,179,157,255});
    }
    if (sim.level == LEVEL_FUN && sim.deathT <= 0 && sim.winT <= 0) {   // LEVEL FUN's music stops
        if (sim.music.heardT > 0)
            textC("it heard you", sw / 2, fromBottom(190), hud(20), fade({ 230, 110, 100, 230 }, fminf(1.0f, sim.music.heardT)));
        else if (!sim.music.playing)
            textC("the music stopped · stand still", sw / 2, fromBottom(190), hud(18),
                  fade({ 236, 214, 160, 220 }, fminf(1.0f, sim.music.stopped * 3.0f)));
    }
    if (sim.level == 0 && sim.deathT <= 0 && sim.winT <= 0) {   // Clark's parrot (parrot.cpp)
        const Sim::Parrot &pr = sim.parrot;
        if (pr.st == Sim::PState::Call)
            textC("the parrot is calling him · shoot it or get out of its sight", sw / 2, fromBottom(236), hud(18),
                  { 236, 150, 120, 230 });
        else if (pr.st == Sim::PState::Fly && pr.spotT > 0.15f)
            textC("a parrot is watching you", sw / 2, fromBottom(236), hud(18),
                  fade({ 230, 200, 150, 220 }, clampf(pr.spotT / Sim::PARROT_SPOT, 0.3f, 1.0f)));
        else if (pr.st == Sim::PState::Peck)
            textC("the parrot went for the doubloon", sw / 2, fromBottom(236), hud(17), { 214, 200, 160, 200 });
    }
    if (sim.ent.st == EState::Stalk && sim.deathT <= 0 && sim.winT <= 0) {   // his suspicion (Sim::stalkSuspicion)
        if (sim.ent.looking)
            textC("it heard something · it is going to look", sw / 2, sh / 2 - hud(72), hud(15), { 220, 190, 140, 200 });
        else if (sim.ent.sus >= Sim::SUS_ALERT)
            textC("it has noticed you · look away, get out of its sight", sw / 2, sh / 2 - hud(72), hud(15),
                  { 230, 160, 120, (unsigned char)(120 + 110 * fminf(1.0f, sim.ent.sus)) });
    }
    if (sim.pistol.aiming && sim.deathT <= 0 && sim.winT <= 0)   // Clark aims his flintlock (Level 0)
        textC("he is aiming at you · get out of his sight", sw / 2, sh / 2 - hud(72), hud(16), { 230, 150, 120, 220 });
    if (sim.deathT <= 0 && sim.winT <= 0) {   // a wall phone (Levels 0 and 1)
        static const char *const WAY[8] = { "ahead", "ahead, to your right", "to your right", "behind you, to the right",
                                            "behind you", "behind you, to the left", "to your left", "ahead, to your left" };
        const Sim::PhoneCall &c = sim.phone;
        float dist;
        int eighth;
        if (c.falseT > 0)   // the hunter's ring (Sim::PHONE_FALSE_*)
            textC("it was him on the line · he knows where you are", sw / 2, fromBottom(190), hud(18),
                  fade({ 230, 150, 120, 230 }, fminf(1.0f, c.falseT / 1.0f)));
        else if (c.voiceT > 0 || c.searching)
            textC("a voice on the line, too faint to make out", sw / 2, fromBottom(190), hud(18), { 200, 196, 170, 220 });
        else if (sim.phoneWay(dist, eighth))
            textC(fmt("%s · %.0f m · %s", sim.finalLevel() ? "the way out" : "the way on", dist, WAY[eighth]), sw / 2, fromBottom(190), hud(18),
                  fade({ 214, 222, 190, 230 }, fminf(1.0f, c.hintT / 3.0f)));
        else if (c.dead && c.hintT > Sim::PHONE_HINT_TIME - 4.0f)
            textC("the line went dead", sw / 2, fromBottom(190), hud(18), { 190, 180, 160, 210 });
        else if (c.ringing && !sim.phoneNear &&
                 (c.x - sim.px) * (c.x - sim.px) + (c.z - sim.pz) * (c.z - sim.pz) < Sim::PHONE_HEAR_M * Sim::PHONE_HEAR_M)
            textC("a phone is ringing", sw / 2, fromBottom(190), hud(18), { 214, 200, 160, 200 });
    }
    if (sim.deathT <= 0 && sim.winT <= 0 && !sim.inMenu) {   // the left pack (pack.cpp)
        static const char *const WAY[8] = { "ahead", "ahead, to your right", "to your right", "behind you, to the right",
                                            "behind you", "behind you, to the left", "to your left", "ahead, to your left" };
        float dist;
        int eighth;
        if (sim.packFoundT > 0)
            textC(sim.packLine, sw / 2, fromBottom(286), hud(18), fade({ 236, 214, 150, 235 }, fminf(1.0f, sim.packFoundT)));
        else if (sim.packWay(dist, eighth))
            textC(fmt("your pack · %.0f m · %s", dist, WAY[eighth]), sw / 2, fromBottom(286), hud(17), { 214, 190, 120, 210 });
    }
    if (sim.deathT <= 0 && sim.winT <= 0) {   // empty cans (cans.cpp): one knocked over, or one at the feet
        static const char *const WAY[8] = { "ahead", "ahead, to your right", "to your right", "behind you, to the right",
                                            "behind you", "behind you, to the left", "to your left", "ahead, to your left" };
        float dist;
        int eighth;
        if (sim.canAlarmWay(dist, eighth))
            textC(fmt("a can fell over · %.0f m · %s", dist, WAY[eighth]), sw / 2, fromBottom(214), hud(18),
                  fade({ 236, 190, 150, 230 }, fminf(1.0f, sim.canAlarmT / 2.0f)));
        if (sim.switchHeardT > 0)   // the Smiler put a light out (lights.cpp)
            textC("a switch clicked · the lights went out", sw / 2, fromBottom(262), hud(18),
                  fade({ 214, 206, 180, 220 }, fminf(1.0f, sim.switchHeardT / 1.0f)));
        if (sim.canNear && sim.crouchCur <= Sim::CAN_PICK_CROUCH && sim.emptyCans < Sim::CAN_CARRY)
            textC(fmt("crouch (%s) over the can to pick it up · walking into it knocks it over", in.touch ? "DUCK" : "CTRL"),
                  sw / 2, sh / 2 + hud(86), hud(13), { 190, 200, 210, 140 });
    }
    if (sim.level == 1 && sim.deathT <= 0 && sim.winT <= 0) {   // Level 1's lifts (lift.cpp)
        if (sim.lift.state == Sim::LiftState::Riding) {   // dark for the ride, fading in over 0.5 s and out over 0.6 s
            const float t = Sim::LIFT_RIDE - sim.lift.t;
            const float dark = clampf(fminf(t / 0.5f, sim.lift.t / 0.6f), 0, 1);
            rect(0, 0, sw, sh, fade(BLACK_RGBA, dark));
            textC("the lift moves", sw / 2, sh / 2, hud(20), fade({ 200, 196, 180, 255 }, clampf(fminf(t - 0.4f, sim.lift.t - 0.5f), 0, 1)));
        } else if (sim.lift.state == Sim::LiftState::Called) {
            textC(fmt("the lift is coming · %.0f s · stay by the doors", ceilf(sim.lift.t)), sw / 2, fromBottom(190), hud(18),
                  { 214, 200, 160, 210 });
        } else if (sim.liftNear) {
            textC(fmt("%s · call the lift", in.touch ? "USE" : "E"), sw / 2, sh / 2 + hud(68), hud(14), { 214, 200, 160, 170 });
        }
        if (sim.liftMissedT > 0)
            textC("the lift came and went", sw / 2, fromBottom(190), hud(18), fade({ 214, 200, 160, 220 }, clampf(sim.liftMissedT, 0, 1)));
    }
    if (levelHasVents(sim.level) && sim.deathT <= 0 && sim.winT <= 0) {   // duct grilles (vents.cpp)
        if (sim.vent.crawling) {   // dark for the crawl, fading in over 0.4 s and out over 0.5 s
            const float t = sim.vent.total - sim.vent.t;
            const float dark = clampf(fminf(t / 0.4f, sim.vent.t / 0.5f), 0, 1);
            rect(0, 0, sw, sh, fade(BLACK_RGBA, dark));
            const float a = clampf(fminf(t - 0.3f, sim.vent.t - 0.4f), 0, 1);
            const float left = fmaxf(0.0f, sim.vent.len * fminf(1.0f, sim.vent.t / fmaxf(sim.vent.total - Sim::VENT_ENTER, 0.01f)));
            textC(fmt("crawling through the duct · %.0f m", ceilf(left)), sw / 2, sh / 2, hud(20), fade({ 200, 196, 180, 255 }, a));
            const int bw = (int)hud(220), bx = sw / 2 - bw / 2, by = sh / 2 + (int)hud(34), bh = (int)fmaxf(2.0f, (float)hud(3));
            rect(bx, by, bw, bh, fade({ 90, 88, 80, 255 }, a * 0.6f));
            rect(bx, by, (int)(bw * clampf(1.0f - sim.vent.t / sim.vent.total, 0, 1)), bh, fade({ 200, 196, 180, 255 }, a * 0.8f));
        } else if (sim.ventNear) {
            if (sim.crouchCur > Sim::VENT_CROUCH)
                textC(fmt("%s · crawl into the vent", in.touch ? "USE" : "E"), sw / 2, sh / 2 + hud(68), hud(14), { 214, 200, 160, 170 });
            else
                textC(fmt("crouch (%s) to crawl into the vent", in.touch ? "DUCK" : "CTRL"), sw / 2, sh / 2 + hud(68), hud(14),
                      { 190, 200, 210, 140 });
        }
    }
    if (sim.level == MOTION && sim.deathT <= 0 && sim.winT <= 0) {   // Level 94's night
        // Falling asleep fades out to black; waking fades back in.
        const float dark = sim.sleepT > 0 ? clampf(sim.sleepT / (Sim::SLEEP_FADE * 0.8f), 0, 1) : clampf(sim.wakeT / 2.0f, 0, 1);
        if (dark > 0) rect(0, 0, sw, sh, fade(BLACK_RGBA, dark));
        if (sim.sleepT > 0)
            textC("you sleep.", sw / 2, sh / 2, hud(20), fade({ 200, 190, 170, 255 }, clampf(sim.sleepT - 0.6f, 0, 1)));
        const float toDusk = Sim::DAY_TIME - sim.sky.t;
        if (sim.sky.night && sim.sheltered && sim.siegeT >= Sim::SIEGE_WARN)   // updateSiege: the glass goes at SIEGE_TIME
            textC("it is trying the windows · get out", sw / 2, fromBottom(190), hud(18), { 246, 96, 80, 245 });
        else if (sim.sky.night && sim.sheltered && sim.knockedT < 2.5f)
            textC("something is knocking", sw / 2, fromBottom(190), hud(18), { 236, 120, 100, 235 });
        else if (sim.sky.night && sim.inBrokenHouse)
            textC("this house is broken into · it cannot hide you", sw / 2, fromBottom(190), hud(18), { 236, 120, 100, 235 });
        else if (sim.sky.night)
            textC(sim.sheltered ? "night · indoors, it cannot find you" : "night · the Animations are out · get indoors",
                  sw / 2, fromBottom(190), hud(18), sim.sheltered ? Rgba{ 200, 190, 160, 200 } : Rgba{ 230, 150, 120, 230 });
        else if (toDusk > 0 && toDusk < 20.0f)
            textC("the sun is going down", sw / 2, fromBottom(190), hud(18), fade({ 236, 214, 160, 220 }, fminf(1.0f, (20.0f - toDusk) / 2.0f)));
    }
    if (sim.deckNoteT > 0 && sim.winT <= 0 && sim.deathT <= 0) {   // a tape deck message
        // In over its first 0.6 s, out over its last 1.2 s. Timed from 2.6 s
        // alone, a note set for longer was invisible until 2.6 s were left.
        // A note set after the countdown this tick has no length yet: it
        // starts at 0.
        const float len = sim.deckNote == sim.deckNoteShown ? sim.deckNoteLen : sim.deckNoteT;
        float a = clampf(fminf((len - sim.deckNoteT) / 0.6f, sim.deckNoteT / 1.2f), 0, 1);
        textC(sim.deckNote, sw / 2, fromBottom(150), hud(16), fade({ 196, 168, 214, 230 }, a * 0.9f));
    }
    if (sim.tapeFoundT > 0) {   // a tape was found
        float a = clampf(sim.tapeFoundT > 2.6f ? (3.2f - sim.tapeFoundT) / 0.6f : sim.tapeFoundT / 1.6f, 0, 1);
        textC("TAPE RECOVERED", sw / 2, fromBottom(150), hud(22), fade({ 190, 178, 150, 255 }, a));
        textC(sim.tapeLine, sw / 2, fromBottom(122), hud(15), fade({ 150, 140, 118, 230 }, a * 0.9f));
    }
    if (sim.revolverFoundT > 0) {   // the revolver was found, faded like the tape's banner
        float t = sim.revolverFoundT, a = clampf(t > 2.6f ? (Sim::REVOLVER_FOUND - t) / 0.6f : t / 1.6f, 0, 1);
        textC("A REVOLVER", sw / 2, fromBottom(150), hud(22), fade({ 236, 196, 98, 255 }, a));
        textC(in.touch ? "six rounds, loaded.  ITEM to put it away" : "six rounds, loaded.  1 to put it away  ·  5 to draw it",
              sw / 2, fromBottom(122), hud(15), fade({ 190, 164, 104, 230 }, a * 0.9f));
    }
    if (sim.cigsFoundT > 0) {   // the casino's pack was found, faded like the revolver's banner
        float t = sim.cigsFoundT, a = clampf(t > 2.6f ? (Sim::CIGS_FOUND - t) / 0.6f : t / 1.6f, 0, 1);
        textC("A GOLD PACK OF CIGARETTES", sw / 2, fromBottom(150), hud(22), fade({ 236, 196, 98, 255 }, a));
        textC(in.touch ? "ten left.  tap to light one" : "ten left.  click to light one  ·  6 to take one out",
              sw / 2, fromBottom(122), hud(15), fade({ 190, 164, 104, 230 }, a * 0.9f));
    }
    if (in.captureHint) textC("click to capture mouse", sw / 2, sh / 2 + hud(80), hud(20), { 200, 190, 150, 200 });
    if (!in.touch) textR(fmt("%d", in.fps), sw - hud(14), hud(12), hud(16), { 190, 180, 140, 150 });
    // The flashlight hint until it is first used, then its state.
    if (sim.flashOn) everFlashed = true;
    if (!in.touch && !everFlashed && elapsed > 9.0)   // on touch, in touchPack
        // Not an em dash: raylib's default font stops at Latin-1, and anything
        // past it draws as a "?". U+00B7 is inside the range.
        textR("F · flashlight", sw - hud(16), fromBottom(28), hud(16), { 190, 180, 140, 160 });
    else if (!in.touch && sim.flashOn)
        textR("[ flashlight ]", sw - hud(16), fromBottom(26), hud(14), { 235, 225, 180, 120 });
    if (!in.touch) {   // the sanity meter, always shown
        const int w = hud(90), x = sw - w - hud(16), y = sh - hud(60), th = hud(5);
        rect(x - hud(1), y - hud(1), w + hud(2), th + hud(2), { 0, 0, 0, 120 });
        // Cream, shading to red as it empties; it pulses near the end.
        Rgba bar = sim.sanity > 0.5f  ? Rgba{ 168, 196, 176, 165 }
                 : sim.sanity > 0.25f ? Rgba{ 214, 190, 120, 180 }
                                      : Rgba{ 214, 96, 84, 200 };
        if (sim.sanity < 0.25f) bar.a = (unsigned char)(150 + 80 * (0.5f + 0.5f * sinf((float)now * 4.2f)));
        rect(x, y, (int)(w * sim.sanity), th, bar);
        textR("sanity", x - hud(6), y - hud(4), hud(12), { 150, 142, 122, 120 });
    }
    if (sim.manilaCardT > 0 && sim.winT <= 0 && sim.deathT <= 0) {   // entered the Manila Room
        float a = clampf(sim.manilaCardT > 4.2f ? (5.0f - sim.manilaCardT) / 0.8f : sim.manilaCardT / 1.6f, 0, 1);
        textC("THE MANILA ROOM", sw / 2, sh / 2 - hud(150), hud(34), fade({ 226, 206, 158, 255 }, a));
        textC(fmt("...the hum is quieter here.  someone left notes on the table  [%s]", in.touch ? "USE" : "E"), sw / 2, sh / 2 - hud(112), hud(16),
              fade({ 190, 172, 132, 255 }, a * 0.9f));
    }
    if (sim.noteT > 0 && sim.winT <= 0 && sim.deathT <= 0) {   // a Manila Room note
        float a = clampf(sim.noteT > 8.6f ? (9.0f - sim.noteT) / 0.4f : sim.noteT / 0.8f, 0, 1);
        int pw = std::min(sw - hud(40), hud(720)), ph = hud(170);
        int x0 = sw / 2 - pw / 2, y0 = sh / 2 - ph / 2 + hud(40);
        rect(x0, y0, pw, ph, fade({ 232, 222, 190, 255 }, 0.92f * a));
        box(HudDraw::RectLines, x0, y0, pw, ph, fade({ 150, 130, 96, 255 }, a));
        for (int ln = 0; ln < 4; ln++) {
            const char *t = MANILA_NOTES[sim.notePage][ln];
            if (!*t) continue;
            int fs = hud(18), tw = measure(t, fs);
            if (tw > pw - hud(30)) { fs = fs * (pw - hud(30)) / tw; tw = measure(t, fs); }
            raw(t, sw / 2 - tw / 2, y0 + hud(22) + ln * hud(34), fs,
                fade(ln == 3 ? Rgba{ 110, 96, 80, 255 } : Rgba{ 58, 50, 44, 255 }, a));
        }
    }
    if (sim.reading.t > 0 && sim.winT <= 0) {   // a note from a wall (notes.cpp)
        const float a = clampf(fminf((Sim::NOTE_SHOW - sim.reading.t) / 0.3f, sim.reading.t / 0.4f), 0, 1);
        int lines = 0;
        for (int ln = 0; ln < 4; ln++) if (*wallNoteLine(sim.reading.level, sim.reading.text, ln)) lines = ln + 1;
        const int pw = std::min(sw - hud(40), hud(560)), ph = hud(56) + std::max(0, lines - 1) * hud(30);
        // Above the crosshair, clear of the use line under it (sh / 2 + 46).
        const int x0 = sw / 2 - pw / 2, y0 = sh / 2 - ph - hud(60);
        rect(x0, y0, pw, ph, fade({ 236, 232, 214, 255 }, 0.94f * a));   // ruled paper
        rect(x0 + hud(34), y0, std::max(1, hud(1)), ph, fade({ 214, 150, 150, 255 }, 0.7f * a));   // the margin
        for (int ln = 0; ln < lines; ln++) {
            const int ruleY = y0 + hud(42) + ln * hud(30);
            rect(x0 + hud(8), ruleY, pw - hud(16), std::max(1, hud(1)), fade({ 168, 188, 212, 255 }, 0.6f * a));
            const char *t = wallNoteLine(sim.reading.level, sim.reading.text, ln);
            if (!*t) continue;
            int fs = hud(18), tw = measure(t, fs);
            if (tw > pw - hud(56)) { fs = fs * (pw - hud(56)) / tw; tw = measure(t, fs); }
            raw(t, x0 + hud(44), ruleY - fs - hud(3), fs, fade({ 40, 44, 70, 255 }, a));   // blue-black ink
        }
        textC(fmt("%s · put it back", in.touch ? "USE" : "E"), sw / 2, y0 + ph + hud(10), hud(13),
              fade({ 214, 200, 160, 255 }, 0.6f * a));
    }
    if (sim.sanityWarnT > 0 && sim.winT <= 0 && sim.deathT <= 0) {   // a sanity warning
        float a = clampf(sim.sanityWarnT / 1.2f, 0, 1) * clampf((4.0f - sim.sanityWarnT) / 0.4f, 0, 1);
        textC(sim.sanityLine, sw / 2, in.touch ? fromBottom(122) : sh / 2 + hud(96), hud(19), fade({ 206, 176, 176, 255 }, a * 0.9f));
    }
    if (!in.touch && (sim.flashOn || sim.battery < 0.99f)) {   // the battery meter, once the flashlight has been used
        const int w = hud(90), x = sw - w - hud(16), y = sh - hud(44), th = hud(5);   // a row below the sanity meter
        rect(x - hud(1), y - hud(1), w + hud(2), th + hud(2), { 0, 0, 0, 120 });
        Rgba bar = sim.battery < 0.15f ? Rgba{ 220, 90, 70, 190 } : Rgba{ 200, 190, 150, 150 };
        rect(x, y, (int)(w * sim.battery), th, bar);
        if (sim.flashOn && sim.battery < 0.15f) {
            float pulse = 0.5f + 0.5f * sinf((float)now * 5.0f);
            textR("battery low", sw - hud(16), fromBottom(78), hud(13), fade({ 220, 120, 100, 220 }, pulse));
        }
    }
    if (!in.touch) drawSlots(now);
    // The last level: for its first 14 s, say that its exits lead out.
    if (sim.wayOpen() && sim.levelT < 14.0f && sim.winT <= 0 && sim.deathT <= 0 && sim.escapeT <= 0) {
        float pl = (0.55f + 0.45f * sinf((float)now * 2.5f)) * clampf((14.0f - sim.levelT) / 2.0f, 0, 1);
        textC("the last level  ·  its exits lead out", sw / 2, fromTop(70), hud(20), fade({ 120, 235, 145, 255 }, pl));
    }
    // The state the level was in on arrival, for its first ARRIVE_SHOW s.
    if (const char *st = arrivalHint(sim.arrival);
        st && sim.arrivalT < Sim::ARRIVE_SHOW && sim.winT <= 0 && sim.deathT <= 0 && sim.escapeT <= 0) {
        float pl = (0.55f + 0.45f * sinf((float)now * 2.5f)) * clampf((Sim::ARRIVE_SHOW - sim.arrivalT) / 2.0f, 0, 1);
        textC(st, sw / 2, fromTop(96), hud(18), fade({ 225, 120, 90, 255 }, pl));
    }
    // No health bar. A hit flashes the screen edges red, and they stay red while
    // the player is wounded. When the red is gone, a hit is survivable again.
    if ((sim.hurtT > 0 || sim.health < 0.999f) && sim.deathT <= 0) {
        float a = fmaxf(sim.hurtT / Sim::HURT_GRACE * 0.55f, (1.0f - sim.health) * 0.45f);
        Rgba r0 = fade({ 120, 0, 0, 255 }, a), r1 = fade({ 120, 0, 0, 255 }, 0);
        int e = sh / 4;
        box(HudDraw::GradientV, 0, 0, sw, e, r0, r1);
        box(HudDraw::GradientV, 0, sh - e, sw, e, r1, r0);
        box(HudDraw::GradientH, 0, 0, e, sh, r0, r1);
        box(HudDraw::GradientH, sw - e, 0, e, sh, r1, r0);
    }
    if (sim.stamina < 0.98f) {   // the sprint bar, bottom centre
        const int w = hud(220), x = sw / 2 - w / 2, y = fromBottom(42), th = hud(6);
        rect(x - hud(1), y - hud(1), w + hud(2), th + hud(2), { 0, 0, 0, 120 });
        rect(x, y, (int)(w * sim.stamina), th, sim.sprintExhausted ? Rgba{ 190, 100, 66, 180 } : Rgba{ 200, 180, 120, 160 });
        if (sim.sprintExhausted) text("catch your breath", x + hud(48), y + hud(11), hud(12), { 195, 156, 119, 180 });
    }
    if ((sim.headUnder || sim.breath < 0.995f) && sim.deathT <= 0) {   // breath, above the sprint bar
        const int w = hud(220), x = sw / 2 - w / 2, y = fromBottom(60), th = hud(6);
        const bool low = sim.breath < (sim.headUnder ? 0.25f : Sim::HOLD_QUIET);   // hiding, letting go from here is a gasp
        rect(x - hud(1), y - hud(1), w + hud(2), th + hud(2), { 0, 0, 0, 120 });
        rect(x, y, (int)(w * sim.breath), th, low ? Rgba{ 210, 90, 70, 200 } : Rgba{ 150, 200, 225, 170 });
        if (sim.headUnder && sim.breath <= 0) text("out of air · surface", x + hud(44), y - hud(16), hud(12), { 225, 120, 100, 210 });
    }
    if (sim.drainNear.grip > 0.08f && sim.deathT <= 0)   // a running drain has hold of the player (Sim::updateDrains)
        textC("[ a drain is pulling you down · swim away from it ]", sw / 2, fromBottom(100), hud(14), { 150, 215, 230, 200 });
    if (sim.level == 2 && sim.deathT <= 0) {   // the lurker (Sim::updateLurker)
        const Sim::Lurker &L = sim.lurk;
        const float dx = L.x - sim.px, dz = L.z - sim.pz;
        if (L.st == Sim::LState::Grab)
            textC("it has you · tap SPACE (JUMP) to kick free", sw / 2, fromBottom(122), hud(15), { 230, 150, 130, 220 });
        else if (L.st == Sim::LState::Hunt && dx * dx + dz * dz < 14.0f * 14.0f)
            textC("[ something is in the deep water · get out ]", sw / 2, fromBottom(122), hud(14), { 150, 215, 230, 200 });
        else if (L.st == Sim::LState::Wait && dx * dx + dz * dz < 14.0f * 14.0f)
            textC("[ it cannot leave the deep water ]", sw / 2, fromBottom(122), hud(14), { 150, 215, 230, 160 });
    }
    // The hiding hint, one per state. It used to say "hold still" even when
    // there was no cover.
    const char *coverLine = nullptr;
    Rgba coverCol = { 140, 210, 165, 160 };
    if (sim.bleeding()) {   // a hunter that is out can follow the blood
        coverLine = sim.ent.st != EState::Hidden ? "[ bleeding · it can follow the blood ]"
                                                 : "[ bleeding · almond water stops it ]";
        coverCol = { 220, 110, 100, 200 };
    } else if (sim.hidden && sim.hideBreakT > 0) {   // hidden, but moving too fast
        coverLine = "[ hidden · you're giving it away ]";
        coverCol = { 228, 196, 128, 200 };
    } else if (sim.sheltered) {   // Level 94: a house hides the player whatever they do
        coverLine = "[ indoors ]";
        coverCol = { 220, 200, 160, 150 };
    } else if (sim.holdingBreath) {   // the search cannot find the player while this lasts
        const bool canBreathe = !sim.breathCue() && sim.breath > Sim::HOLD_QUIET;   // any lower, letting go is a gasp
        coverLine = canBreathe ? "[ hidden · it isn't close · breathe ]" : "[ hidden · holding your breath ]";
        coverCol = { 150, 200, 225, 190 };
    } else if (sim.hidden && sim.breathSpent) {
        coverLine = "[ hidden · catching your breath ]";
        coverCol = { 210, 150, 120, 180 };
    } else if (sim.breathCue()) {   // only now: held any earlier, it runs out while he is still here
        coverLine = in.touch ? "[ it's close · hold JUMP to hold your breath ]" : "[ it's close · hold SPACE to hold your breath ]";
        coverCol = { 236, 206, 140, 230 };
    } else if (sim.panting() && sim.ent.st != EState::Hidden) {   // a hunter out can hear it (PANT_NOISE)
        coverLine = sim.hidden ? "[ hidden · panting · hold still ]" : "[ out of breath · it can hear you panting ]";
        coverCol = { 220, 170, 130, 190 };
    } else if (sim.hidden) {
        coverLine = "[ hidden · hold still ]";
    } else if (sim.nearCover) {   // next to cover, but moving too fast to hide
        coverLine = "[ cover · stop to hide ]";
        coverCol = { 190, 180, 150, 140 };
    } else if (sim.squeezing) {
        coverLine = "[ squeezing ]";
    } else if (sim.onGlass) {   // fallen tube glass: each step is a noise (Sim::GLASS_NOISE)
        coverLine = sim.crouchCur > Sim::GLASS_CROUCH ? "[ broken glass · crouched, your steps are quiet ]"
                                                      : "[ broken glass · crouch to cross quietly ]";
        coverCol = { 214, 222, 228, 170 };
    } else if (sim.filmLevel >= Sim::FILM_LOUD) {   // the theater: the soundtrack covers footsteps
        coverLine = "[ loud scene · it covers your steps ]";
        coverCol = { 200, 180, 150, 150 };
    } else if (sim.filmLevel >= 0 && sim.filmLevel <= FILM_DARK) {
        // The audience turns in a dark shot (Sim::updateAudience).
        coverLine = sim.crouchCur >= Sim::AUDIENCE_CROUCH || sim.hidden ? "[ quiet scene · your steps carry ]"
                                                                        : "[ dark scene · the audience is turning · crouch ]";
        coverCol = { 220, 150, 120, 170 };
    } else if (sim.landmarkLine()[0]) {   // a district's machine (landmarks.cpp): what its noise covers
        coverLine = sim.landmarkLine();
        coverCol = { 200, 196, 176, 150 };
    } else if (sim.inSmilerLight) {   // the Smiler will not come into the light
        coverLine = "[ in the light · it will not come in ]";
        coverCol = { 236, 224, 170, 190 };
    } else if (sim.inShadow()) {   // a hunter is out and cannot see this spot from far
        coverLine = sim.crouchCur > 0.5f ? "[ crouched · in shadow ]" : "[ in shadow ]";
        coverCol = { 150, 170, 200, 150 };
    } else if (sim.crouchCur > 0.5f) {
        coverLine = "[ crouched ]";
        coverCol = { 180, 170, 140, 120 };
    }
    // Moth swarms (moths.cpp), on the Smiler's levels; Level 0's mantraps use
    // the same line, on a level with no moths.
    if (sim.camWatch > 0 && sim.level == CASINO) {   // a casino camera (cameras.cpp)
        textC("a camera sees you · get out of its view, or shoot it", sw / 2, sh / 2 + hud(28), hud(15),
              { 236, 120, 110, (unsigned char)(150 + 100 * fminf(1.0f, sim.camWatch / Sim::CAM_SPOT)) });
    } else if (sim.mothsOnPlayer) {
        textC("moths · outrun them, shut a door between, or throw a flare", sw / 2, sh / 2 + hud(28), hud(15),
              { 230, 200, 150, 210 });
    } else if (sim.mothsNear) {
        textC("moths at the light · walk slowly past, keep the torch off it", sw / 2,
              sh / 2 + hud(28), hud(14), { 214, 200, 160, 150 });
    }
    // Level 0's mantraps (traps.cpp), above the use line: crouched, the use
    // key springs one; first in useWhatIsNear.
    if (sim.trapHeldT > 0) {
        textC(fmt("a trap has your foot · tap %s to prise it open", in.touch ? "JUMP" : "SPACE"), sw / 2, sh / 2 + hud(28),
              hud(15), { 230, 150, 120, 210 });
    } else if (sim.trapReachable) {
        if (sim.crouchCur >= Sim::LOCK_CROUCH)
            textC(fmt("%s · spring the trap", in.touch ? "USE" : "E"), sw / 2, sh / 2 + hud(28), hud(14), { 214, 190, 160, 170 });
        else
            textC(fmt("a mantrap · crouch (%s) to spring it", in.touch ? "DUCK" : "CTRL"), sw / 2, sh / 2 + hud(28), hud(14),
                  { 214, 190, 160, 140 });
    }
    // Above the breath bar when it shows, or the two overlap.
    const bool breathBar = (sim.headUnder || sim.breath < 0.995f) && sim.deathT <= 0;
    const bool cueNow = sim.breathCue() && !sim.holdingBreath && !sim.breathSpent;   // the one line that cannot wait
    if (coverLine) textC(coverLine, sw / 2, fromBottom((breathBar || (cueNow && !in.touch) ? 82.0f : 62.0f) + (cueNow ? 6 : 0)), hud(cueNow ? 20 : 14), coverCol);
    if (sim.exitNear) {   // an exit on the last level: walking through it escapes
        textC("walk through · leave the backrooms", sw / 2, sh / 2 + hud(46), hud(14), { 236, 248, 236, 235 });   // near white: the exit glows green behind it
    } else if (sim.phoneNear) {   // a ringing phone the use key would answer; it comes first in useWhatIsNear too
        textC(fmt("%s · answer the phone", in.touch ? "USE" : "E"), sw / 2, sh / 2 + hud(46), hud(14), { 214, 200, 160, 170 });
    } else if (sim.breakerNear != Sim::BreakerUse::None) {   // a breaker panel; second in useWhatIsNear too
        const char *what = sim.breakerNear == Sim::BreakerUse::Cut ? "cut the power"
                         : sim.breakerNear == Sim::BreakerUse::Restore ? "turn the power back on"
                         : "the breaker will not hold yet";
        textC(sim.breakerNear == Sim::BreakerUse::Resting ? std::string(what)
                                                         : fmt("%s · %s", in.touch ? "USE" : "E", what),
              sw / 2, sh / 2 + hud(46), hud(14), { 200, 196, 176, 160 });
    } else if (sim.atmNear) {   // an ATM; third in useWhatIsNear, after the breaker
        static const char *const NAME[5] = { "almond water", "batteries", "a flare", "a tape", "a key" };
        const Sim::AtmStock st = sim.atmNearStock;
        const int price = Sim::ATM_PRICE[(int)st];
        const bool full = (st == Sim::AtmStock::Flare && sim.flares >= Sim::MAXFLARES)
                       || (st == Sim::AtmStock::Battery && sim.battery >= 0.95f);
        textC(fmt("%s · buy %s · %d doubloon%s", in.touch ? "USE" : "E", NAME[(int)st], price, price == 1 ? "" : "s"),
              sw / 2, sh / 2 + hud(46), hud(14), { 150, 200, 214, 170 });
        if (full || sim.coins < price)
            textC(full ? (st == Sim::AtmStock::Flare ? "your flares are full" : "the torch is charged")
                       : fmt("you have %d", sim.coins),
                  sw / 2, sh / 2 + hud(64), hud(12), { 150, 200, 214, 130 });
    } else if (sim.bedNear) {   // a bed the use key would sleep in (Level 94); it comes before a door
        textC(fmt("%s · sleep until morning", in.touch ? "USE" : "E"), sw / 2, sh / 2 + hud(46), hud(14), { 200, 190, 160, 150 });
    } else if (sim.usherNear) {   // the theater's Usher, in reach of a tip
        if (sim.usher.paidT > 0)
            textC("tipped · it looks the other way", sw / 2, sh / 2 + hud(46), hud(14), { 214, 196, 150, 150 });
        else
            textC(fmt("%s · tip the usher · one doubloon", in.touch ? "USE" : "E"), sw / 2, sh / 2 + hud(46), hud(14),
                  { 214, 196, 150, 170 });
    } else if (sim.truckNear) {   // an almond water truck with a can on its counter (Level 94)
        textC(fmt("%s · take the almond water", in.touch ? "USE" : "E"), sw / 2, sh / 2 + hud(46), hud(14), { 200, 214, 220, 160 });
    } else if (sim.switchNear) {   // a light switch beside a doorway (lights.cpp), aimed at; before the door
        textC(fmt("%s · turn the lights %s", in.touch ? "USE" : "E", sim.switchNearOff ? "on" : "off"), sw / 2,
              sh / 2 + hud(46), hud(14), { 214, 206, 180, 170 });
    } else if (sim.noteNear && sim.reading.t <= 0) {   // a note pinned to a wall (notes.cpp); before the door
        textC(fmt("%s · read the note%s", in.touch ? "USE" : "E", sim.noteNearRead ? " again" : ""), sw / 2,
              sh / 2 + hud(46), hud(14), { 214, 206, 180, 170 });
    } else if (sim.presentNear) {   // a wrapped present beside a party table (LEVEL FUN); first in useWhatIsNear
        textC(fmt("%s · open the present", in.touch ? "USE" : "E"), sw / 2, sh / 2 + hud(46), hud(14), { 230, 190, 210, 170 });
    } else if (sim.hunterAtDoor(sim.doorReach)) {   // the hunter pushing the shut door in reach
        // Each shove is paid from the sprint bar, which shows below.
        if (sim.bracing) {
            float jolt = clampf(1.0f - sim.shoveT / 0.4f, 0.0f, 1.0f);
            textC("holding the door", sw / 2, sh / 2 + hud(46), hud(14 + (int)(4 * jolt)), { 230, 170, 120, 200 });
        } else {
            textC(fmt("hold %s · hold the door shut", in.touch ? "USE" : "E"), sw / 2, sh / 2 + hud(46), hud(14),
                  { 230, 170, 120, 180 });
        }
    } else if (sim.doorReach.ok) {   // the doorway the use key would shut or open
        const char *use = in.touch ? "USE" : "E";
        const char *verb = sim.doorReach.locked ? "unlock it, take the key back"
                         : sim.canLockDoor() ? (sim.doorReach.shut ? "lock the door" : "shut and lock the door")
                         : sim.doorReach.shut ? "open the door" : "shut the door";
        textC(fmt("%s · %s", use, verb), sw / 2, sh / 2 + hud(46), hud(14), { 200, 190, 160, 150 });
        if (sim.doorReach.locked)
            textC("locked · he cannot open it", sw / 2, sh / 2 + hud(64), hud(13), { 200, 190, 160, 120 });
        else if (sim.keys > 0 && !sim.canLockDoor())
            textC(fmt("crouch (%s) to lock it with a key", in.touch ? "DUCK" : "CTRL"), sw / 2, sh / 2 + hud(64), hud(13),
                  { 200, 190, 160, 110 });
    } else if (sim.slotNear) {   // a slot machine the use key would play
        textC(fmt("%s · pull the handle · one doubloon", in.touch ? "USE" : "E"), sw / 2, sh / 2 + hud(46), hud(14),
              { 220, 190, 120, 160 });
    } else if (sim.cardsNear) {   // a card table with no hand running (the casino)
        textC(fmt("%s · deal a hand of blackjack · one doubloon", in.touch ? "USE" : "E"), sw / 2, sh / 2 + hud(46), hud(14),
              { 200, 220, 190, 160 });
    } else if (sim.pokerNear) {   // a three card poker table
        textC(fmt("%s · three card poker · ante one doubloon", in.touch ? "USE" : "E"), sw / 2, sh / 2 + hud(46), hud(14),
              { 200, 220, 190, 160 });
    } else if (sim.wheelNear) {   // a roulette wheel
        textC(fmt("%s · one doubloon on red    %s + %s · on black", in.touch ? "USE" : "E", in.touch ? "DUCK" : "CTRL",
                  in.touch ? "USE" : "E"), sw / 2, sh / 2 + hud(46), hud(14), { 200, 220, 190, 160 });
    }
    if (sim.level == CASINO && (sim.poker.active || sim.poker.showT > 0) && sim.deathT <= 0) {   // the poker hands
        static const char *const RANK[14] = { "?", "A", "2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K" };
        static const char *const SUIT = "shdc";
        static const char *const CLASS[6] = { "high card", "a pair", "a flush", "a straight", "three of a kind", "a straight flush" };
        const Sim::PokerHand &c = sim.poker;
        auto hand = [&](const uint8_t *h, bool shown) {
            std::string s;
            for (int i = 0; i < 3; i++) {
                if (i) s += " ";
                s += shown ? std::string(RANK[h[i] % 13 + 1]) + SUIT[h[i] / 13] : std::string("?");
            }
            return s;
        };
        int tb[3];
        std::string line = fmt("you %s (%s)    dealer %s", hand(c.you, true).c_str(), CLASS[Sim::pokerRank(c.you, tb)],
                               hand(c.dealer, c.revealed).c_str());
        if (c.revealed) line += fmt(" (%s)", CLASS[Sim::pokerRank(c.dealer, tb)]);
        textC(line, sw / 2, sh / 2 + hud(68), hud(16), { 236, 232, 214, 220 });
        if (c.active)
            textC(fmt("%s · play one more doubloon    %s · fold", in.touch ? "USE" : "E", in.touch ? "JUMP" : "SPACE"),
                  sw / 2, sh / 2 + hud(90), hud(13), { 200, 220, 190, 160 });
    }
    if (sim.level == CASINO && (sim.wheel.spinning || sim.wheel.showT > 0) && sim.deathT <= 0) {   // the roulette spin
        const Sim::RouletteSpin &w = sim.wheel;
        const char *bet = w.onBlack ? "black" : "red";
        if (w.spinning)
            textC(fmt("one doubloon on %s · the ball goes round", bet), sw / 2, sh / 2 + hud(68), hud(16), { 236, 232, 214, 220 });
        else
            textC(fmt("%d %s · %s", w.result, w.result == 0 ? "green" : Sim::rouletteRed(w.result) ? "red" : "black",
                      w.won ? "you win" : "the house wins"), sw / 2, sh / 2 + hud(68), hud(16), { 236, 232, 214, 220 });
    }
    if (sim.level == CASINO && (sim.cards.active || sim.cards.showT > 0) && sim.deathT <= 0) {   // the hand on the table
        static const char *const RANK[14] = { "?", "A", "2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K" };
        const Sim::CardHand &c = sim.cards;
        std::string you, dealer;
        for (int i = 0; i < c.nYou; i++) you += std::string(i ? " " : "") + RANK[c.you[i]];
        for (int i = 0; i < c.nDealer; i++) dealer += std::string(i ? " " : "") + ((i == 1 && !c.revealed) ? "?" : RANK[c.dealer[i]]);
        std::string line = fmt("you %s (%d)    dealer %s", you.c_str(), Sim::handValue(c.you, c.nYou), dealer.c_str());
        if (c.revealed) line += fmt(" (%d)", Sim::handValue(c.dealer, c.nDealer));
        textC(line, sw / 2, sh / 2 + hud(68), hud(16), { 236, 232, 214, 220 });
        if (c.active)
            textC(fmt("%s · take a card    %s · stand", in.touch ? "USE" : "E", in.touch ? "JUMP" : "SPACE"),
                  sw / 2, sh / 2 + hud(90), hud(13), { 200, 220, 190, 160 });
    }
    if (sim.paused) {
        rect(0, 0, sw, sh, fade(BLACK_RGBA, 0.55f));
        textC("P A U S E D", sw / 2, sh / 2 - hud(42), hud(46), { 225, 212, 160, 235 });
        textC("P to resume", sw / 2, sh / 2 + hud(16), hud(18), { 165, 155, 120, 200 });
    }
    if (in.debug) {
        text(fmt("%d fps  pos(%.0f, %.0f)  %s  chunks %d  entity %s  d=%.0fm  hidden=%d  batt=%.2f", in.fps, sim.px, sim.pz,
                 districtName(sim.world.district(fdiv(cellOf(sim.px), CCELLS), fdiv(cellOf(sim.pz), CCELLS))),
                 (int)sim.world.chunks.size(),
                 sim.ent.st == EState::Hidden  ? "hidden"
                 : sim.ent.st == EState::Stalk ? "STALKING"
                 : sim.ent.st == EState::Chase ? "CHASING"
                 : sim.ent.st == EState::Flee  ? "FLEEING"
                                               : "DYING",
                 sim.entDist > 1e8 ? 0.0f : sim.entDist, sim.hidden ? 1 : 0, sim.battery),
             hud(12), hud(12), hud(18), { 230, 220, 160, 220 });
        text("dev: B blackout   E spawn   C chase   H hide   G flares   N next level", hud(12), hud(34), hud(16),
             { 200, 190, 140, 180 });
    }
}

}  // namespace

int hudSlotAt(const Sim &sim, const HudInput &in, int x, int y, const HudMeasure &measure) {
    if (!in.touch || sim.inMenu) return SLOT_NONE;
    Hud h{ sim, in, measure, {}, in.width, in.height };
    const int near = h.hud(2);   // half the gap, so there is no dead strip between two
    for (const ItemSlot &i : h.slots())
        if (x >= i.x - near && x < i.x + i.size + near && y >= i.y - near && y < i.y + i.size + near) return i.pick;
    return SLOT_NONE;
}

std::vector<HudDraw> hudDraws(const Sim &sim, const HudInput &in, bool &everFlashed, const HudMeasure &measure) {
    Hud h{ sim, in, measure, {}, in.width, in.height };
    const float timeF = (float)in.now;
    const double elapsed = in.now - sim.runStart;
    if (sim.swimming && !sim.inMenu)
        h.textC(in.touch ? "hold JUMP  stay up   ·   let go  dive"
                         : "hold SPACE  stay up   ·   let go  dive   ·   SHIFT  swim faster",
                h.sw / 2, h.fromBottom(42), h.hud(16), { 174, 221, 214, 230 });
    if (sim.inMenu && sim.deathT > 0) h.deathCard(timeF);   // the death card, over the title screen
    else if (sim.inMenu) h.titleCard(timeF);              // over the drifting title camera
    else h.play(in.now, elapsed, everFlashed);
    return std::move(h.out);
}
