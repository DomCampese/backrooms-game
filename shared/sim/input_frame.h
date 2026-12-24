#pragma once
#include "sim_math.h"

// Keys that only act while the F3 debug HUD is up. The platform leaves them
// false otherwise.
struct DevKeys {
    bool blackout = false;     // B: a blackout now; on Level 94, the next dusk or dawn
    bool spawnAhead = false;   // E: the hunter stalking ~12 m ahead; in the theater, the Usher facing the player
    bool chase = false;        // C: a chase, spawning him first if hidden
    bool banish = false;       // H
    bool refill = false;       // G: flares and ammo
    bool storeyUp = false, storeyDown = false;   // PageUp / PageDown
    bool nextLevel = false;    // N
    // The touch dev panel's level buttons (web/shell.html, opened by three taps
    // on REC): go straight to this level. -1 is none. Not gated by F3, because
    // a phone has no F3.
    int gotoLevel = -1;
};

// What the player asked for on one tick. The platform fills it once from
// web/src/input.h before stepping the sim, and the sim reads input through nothing
// else. `...Pressed` fields and the single actions are down edges; the rest
// are held state.
struct InputFrame {
    // The mouse is captured, or the touch controls are up (inCursorHidden).
    // Looking, aiming, firing, throwing, reloading and squeezing need it.
    bool observing = false;       // the raised viewfinder can pin the Mannequin
    float observationCos = 1;    // inner cone of the actual zoomed view
    bool playing = false;
    bool touch = false;          // touch controls are up: the stick sprints, so no double-tap run

    bool forward = false, back = false, left = false, right = false;
    bool forwardPressed = false;  // for the double-tap run
    float moveScale = 1.0f;       // a thumbstick's share of full speed; 1 for keys
    bool sprint = false, crouch = false, squeeze = false;
    bool jumpHeld = false, jumpPressed = false;
    Vec2 look{};               // mouse or touch-drag delta, px

    float wheel = 0;              // weapon-cycle steps
    bool pickHands = false, pickRevolver = false, pickFlare = false, pickDeck = false, pickCigs = false;
    bool fire = false;            // primary press, less a click that captured the mouse
    bool aim = false;             // secondary held (touch latches it)
    bool reload = false, throwFlare = false, flashlight = false;
    bool use = false, drink = false, chalk = false;
    bool useHeld = false;          // the use key down: holds a shut door (Sim::bracing)
    // Peek round a corner (Sim::updatePeek): -1 left, +1 right, PEEK_EITHER
    // when touch's one PEEK button is held and the sim picks the side.
    int peek = 0;

    bool begin = false;           // title screen: any key except F11, a click, or a touch start gesture
    DevKeys dev;
    float screenFov = 70.0f;      // base vertical FOV for the window, deg (windowFovY, shared/port/view.h)
    bool forceSpawn = false;      // headless capture: put the hunter in view on this tick
};
