// Touch input for the browser build. web/shell.html owns the on-screen
// controls and writes their state into Module.__touch; this reads that once a
// frame and answers the game's ordinary input questions from it.
#ifdef PLATFORM_WEB
#include "input.h"
#include <emscripten/emscripten.h>
#include <cstdint>
#include <cmath>

namespace {

// Virtual buttons. THESE BITS ARE DUPLICATED IN web/shell.html — the JS sets
// them and this file reads them, and nothing checks that the two agree. Change
// one and a button silently starts doing a different job: the symptom is a
// control that works but fires the wrong action, not one that does nothing.
enum : uint32_t {
    BTN_FIRE     = 1u << 0,
    BTN_AIM      = 1u << 1,
    BTN_RELOAD   = 1u << 2,
    BTN_FLASH    = 1u << 3,
    BTN_INTERACT = 1u << 4,
    BTN_JUMP     = 1u << 5,
    BTN_WEAPON   = 1u << 6,
    BTN_CHALK    = 1u << 7,
    BTN_DRINK    = 1u << 8,
    BTN_SPRINT   = 1u << 9,
    BTN_CROUCH   = 1u << 10,
    BTN_THROW    = 1u << 11,
    BTN_SQUEEZE  = 1u << 12,
};

// One frame's worth of touch state, filled by the EM_ASM block below. Laid out
// as 4-byte fields because that block addresses it through HEAPU32/HEAPF32 —
// so THE ORDER HERE IS THE INDEX THERE. Insert a field in the middle and every
// field after it silently starts reading its neighbour's value, which reads as
// a control that has gone haywire rather than as a layout mistake. Append.
struct TouchFrame {
    uint32_t active;    // are the touch controls on at all
    uint32_t down;      // held this frame
    uint32_t pressed;   // went down this frame (edge)
    float    lookX;     // look drag since the last poll, in pixels
    float    lookY;
    float    moveX;     // thumbstick, -1..1, already deadzoned by the shell
    float    moveY;
    float    wheel;     // weapon cycle steps
    uint32_t startGesture;  // taps on open screen + pushes of the stick (edges)
    uint32_t gotoLevel;     // dev panel: level + 1, or 0 for none (an edge)
    float    roomTop, roomBottom, roomWidth, roomLeft;   // TouchRoom (port/hud.h)
    float    tapX, tapY;    // a tap on open screen, as a share of the picture; -1 for none (an edge)
};
TouchFrame g{};

bool touchOn() { return g.active != 0; }

// AIM latches on a touch device: one tap raises the sights, another drops them.
// Hold-to-aim is what the mouse does, and it is the wrong gesture here — the
// right thumb has to stay on the AIM button for the length of a gunfight, which
// leaves nothing to fire with while the left thumb is already walking.
//
// The latch lives here rather than in the shell because the game is what decides
// whether an aim is legal at all (Sim::updateAim), and a latch the game has
// refused has to drop rather than sit lit. The shell only reports the tap and
// draws whatever state it is told.
bool aimLatch = false;

void setAimLatch(bool on) {
    if (aimLatch == on) return;
    aimLatch = on;
    // The button's lit state is not the finger's any more, so the shell cannot
    // work it out on its own.
    EM_ASM({ if (Module.__touch && Module.__touch.setHeld) Module.__touch.setHeld($0, $1 != 0); },
           (int)BTN_AIM, on ? 1 : 0);
}

} // namespace

void webReleaseAim() { setAimLatch(false); }

void webInputPoll() {
    EM_ASM({
        var p = $0 >> 2;
        var t = Module.__touch;
        if (!t || !t.active) { HEAPU32[p] = 0; return; }
        HEAPU32[p + 0] = 1;
        HEAPU32[p + 1] = t.down;
        // Edges are drained, not sampled: a tap that starts and ends between
        // two frames still has to fire exactly once. The shell accumulates
        // them and this is the only reader.
        HEAPU32[p + 2] = t.pressed; t.pressed = 0;
        HEAPF32[p + 3] = t.lookX;   t.lookX = 0;
        HEAPF32[p + 4] = t.lookY;   t.lookY = 0;
        HEAPF32[p + 5] = t.moveX;
        HEAPF32[p + 6] = t.moveY;
        HEAPF32[p + 7] = t.wheel;   t.wheel = 0;
        // Drained like `pressed`, and for the same reason: the title card is
        // dismissed by an edge, and a tap that begins and ends between two of
        // this sandbox's 4 fps frames still has to be seen exactly once.
        HEAPU32[p + 8] = t.startGesture; t.startGesture = 0;
        HEAPU32[p + 9] = t.gotoLevel | 0; t.gotoLevel = 0;
        for (var i = 0; i < 4; i++) HEAPF32[p + 10 + i] = t.room[i];
        HEAPF32[p + 14] = t.tap ? t.tap[0] : -1;
        HEAPF32[p + 15] = t.tap ? t.tap[1] : -1;
        t.tap = null;
    }, &g);

    if (!touchOn()) { setAimLatch(false); return; }
    if (g.pressed & BTN_AIM) setAimLatch(!aimLatch);
    // Reload is the one thing the latch can deadlock: Sim::canReload refuses
    // while the sights are up, so a latched aim would swallow every tap of LOAD
    // and the gun could never be reloaded again. Dropping the sights is what a
    // mouse player does before pressing R, so do it for them. Everything else
    // that makes an aim illegal is caught by webReleaseAim from the game side.
    if (g.pressed & BTN_RELOAD) setAimLatch(false);
}

float webMoveScale() {
    if (!touchOn()) return 1.0f;
    float m = sqrtf(g.moveX * g.moveX + g.moveY * g.moveY);
    if (m <= 0.001f) return 1.0f;      // not touching the stick: keys decide
    return m > 1.0f ? 1.0f : m;
}

// The thumbstick stands in for the movement keys. It is reported in the
// player's own frame — y forward, x right — which is what W/S and A/D are.
bool inKeyDown(int key) {
    if (IsKeyDown(key)) return true;
    if (!touchOn()) return false;
    const float DZ = 0.18f;
    switch (key) {
        case KEY_W:            return g.moveY >  DZ;
        case KEY_S:            return g.moveY < -DZ;
        case KEY_D:            return g.moveX >  DZ;
        case KEY_A:            return g.moveX < -DZ;
        case KEY_LEFT_SHIFT:   return (g.down & BTN_SPRINT) != 0;
        case KEY_C: return (g.down & BTN_SQUEEZE) != 0;
        case KEY_LEFT_CONTROL: return (g.down & BTN_CROUCH) != 0;
        // Swimming rises while SPACE is held (Sim::updateSwimming), so JUMP
        // has to answer the held query too, not just the press edge below —
        // without it a swimmer on a phone can only sink.
        case KEY_SPACE:        return (g.down & BTN_JUMP) != 0;
        case KEY_E:            return (g.down & BTN_INTERACT) != 0;   // holding a door shut
        default:               return false;
    }
}

bool inKeyPressed(int key) {
    if (IsKeyPressed(key)) return true;
    if (!touchOn()) return false;
    switch (key) {
        case KEY_R:     return (g.pressed & BTN_RELOAD)   != 0;
        case KEY_F:     return (g.pressed & BTN_FLASH)    != 0;
        case KEY_E:     return (g.pressed & BTN_INTERACT) != 0;
        case KEY_SPACE: return (g.pressed & BTN_JUMP)     != 0;
        case KEY_M:     return (g.pressed & BTN_CHALK)    != 0;
        case KEY_THREE: return (g.pressed & BTN_DRINK)    != 0;
        case KEY_Q:     return (g.pressed & BTN_THROW)    != 0;
        default:        return false;
    }
}

bool inMouseDown(int button) {
    if (IsMouseButtonDown(button)) return true;
    if (!touchOn()) return false;
    return button == MOUSE_BUTTON_RIGHT && aimLatch;
}

bool inMousePressed(int button) {
    if (IsMouseButtonPressed(button)) return true;
    if (!touchOn()) return false;
    return button == MOUSE_BUTTON_LEFT && (g.pressed & BTN_FIRE) != 0;
}

Vector2 inMouseDelta() {
    Vector2 d = GetMouseDelta();
    if (!touchOn()) return d;
    // The look drag is in the same pixels a mouse delta is, so the game's own
    // sensitivity — including the aim-down-sights reduction — applies unchanged.
    return { d.x + g.lookX, d.y + g.lookY };
}

float inWheel() {
    float w = GetMouseWheelMove();
    return touchOn() ? w + g.wheel : w;
}

// There is no pointer to lock on a phone, and IsCursorHidden gates nearly
// everything the player can do — looking, firing, reloading, throwing. Touch
// controls being up IS the playing state, so say so. Without this the game
// renders perfectly and ignores every input.
bool inCursorHidden() {
    return touchOn() || IsCursorHidden();
}

bool inTouchActive() { return touchOn(); }

// "I want to start" on a device with no keyboard: a tap on any open part of the
// screen, or a real push of the thumbstick. Deliberately an EDGE on both, and
// deliberately not the stick's held deflection — a thumb still resting on the
// stick at the moment you die would otherwise dismiss the death card the
// instant its read-it-first hold expires, which is the one thing that hold is
// for. A finger already down when the card appears has to lift and act again.
bool webStartGesture() { return touchOn() && g.startGesture != 0; }

TouchRoom webTouchRoom() {
    if (!touchOn()) return {};
    return { g.roomTop, g.roomBottom, g.roomWidth, g.roomLeft };
}

bool webTap(float *x, float *y) {
    if (!touchOn() || g.tapX < 0) return false;
    *x = g.tapX; *y = g.tapY;
    return true;
}

void webShowControls(bool on) {
    static int shown = -1;
    if (shown == (int)on) return;
    shown = on;
    EM_ASM({ if (Module.__touch && Module.__touch.showControls) Module.__touch.showControls($0 != 0); }, on ? 1 : 0);
}

int webGotoLevel() { return touchOn() && g.gotoLevel ? (int)g.gotoLevel - 1 : -1; }

#endif
