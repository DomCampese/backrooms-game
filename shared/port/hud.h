#pragma once
// What the Web build draws over the world each frame (render.cpp's renderUI):
// the title card, the death card, the intro and level name, the cards that
// come and go (an exit, a kill, the Manila Room, a note, the escape), the
// meters, the inventory and the hints, as a list of draws in window pixels.
// render.cpp draws from it; keeping the layout free of raylib lets a harness
// check it without a window.
//
// Sizes come from the Web build's 850-pixel-high window, scaled to the one in
// hand. Text is measured by the caller's font, so a line is centred on the
// font that draws it.
#include "../sim/sim.h"
#include "mesh_builder.h"
#include <functional>
#include <string>
#include <vector>

struct HudDraw {
    enum Kind : uint8_t {
        Text,         // text at (x, y), top left, h pixels high
        Rect,         // filled, (x, y) to (x + w, y + h)
        RectLines,    // the same, outlined one pixel wide
        GradientV,    // filled, col at the top fading to col2 at the bottom
        GradientH,    // filled, col at the left fading to col2 at the right
        Circle,       // filled, centred on (x, y), radius r
        Triangle,     // filled, pointing right: (x, y), (x, y + h), (x + r, y + h / 2)
    };
    Kind kind;
    int x = 0, y = 0, w = 0, h = 0;
    float r = 0;
    Rgba col = {}, col2 = {};
    std::string text;
};

// The part of the window the touch buttons leave free, as fractions of it
// (web/shell.html's measureRoom). Upright, the buttons fill the bottom and the
// top right; sideways, both sides, and the middle is free from top to bottom.
struct TouchRoom {
    float top = 0;       // how far down the top buttons reach; 0 sideways
    float bottom = 0;    // how far up the bottom ones do; 0 sideways
    float width = 0.92f; // of the free middle
    float left = 1;      // the left edge of the top buttons
};

// What the HUD needs that the sim does not hold.
struct HudInput {
    int width, height;        // the window, pixels
    double now;               // the frame's clock (BACKROOMS_TIME pins it)
    bool replaying;           // the death card's tape is playing
    float cardAlpha;          // and how far its last frame has faded under the card
    bool touch;               // the touch controls are up: hints name buttons, not keys
    bool captureHint;         // the cursor is free and this is not a capture
    int fps;
    bool debug;               // the F3 overlay
    TouchRoom room = {};
};

// Measures a line of text at a size, in pixels, as the font that draws it does.
using HudMeasure = std::function<int(const char *text, int px)>;

// The frame's draws, in order. `everFlashed` remembers that the torch has been
// used, so its reminder goes for good; it is set here, where the reminder
// would be drawn.
std::vector<HudDraw> hudDraws(const Sim &sim, const HudInput &in, bool &everFlashed, const HudMeasure &measure);

// Which item slot a tap at (x, y) is on: a WEAPON_ to take in hand, SLOT_WATER
// to drink one, or SLOT_NONE.
constexpr int SLOT_NONE = -1, SLOT_WATER = -2;
int hudSlotAt(const Sim &sim, const HudInput &in, int x, int y, const HudMeasure &measure);
