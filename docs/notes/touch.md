# Phones and touch controls

The controls are in `web/shell.html`, and `web/src/input_web.cpp` turns them into
the same input the keyboard gives. Read player input through the functions in
`web/src/input.h`, or a new control will work on desktop and do nothing on a
phone.

Run `node tools/mobile-check.mjs` after changing any of this. It's the only
automated check the page has. It tries a range of screen sizes and makes sure
controls don't overlap, the title screen fits, and the right gestures start a
game.

## Values that have to match

- Button numbers are listed in both `input_web.cpp` and `BTN` in `shell.html`.
- `TouchFrame`'s fields are read by position, so add new ones at the end.
- `LEVELS` in the shell is in level-number order.

## Layout

`layoutControls()` sizes everything from the stage, meaning the part of the page
the game has, and not from the browser's viewport units. On iPhones in
landscape those can be very different, and buttons used to overlap. Position
each button from its nearest corner.

The top buttons stay clear of the phone's clock and camera using the safe-area
values the browser reports. Don't put in fixed numbers, because Safari
sometimes moves the page itself. The picture still fills the whole width.

`fitCanvas()` keeps the picture's proportions, since raylib sizes its canvas
from the window.

Below about 330 px there isn't room for every button at 40 px, so the check asks
for that size only on real devices.

## The HUD around the buttons

The page tells the game which part of the picture the buttons leave free
(`measureRoom()` in the shell, `TouchRoom` in `shared/port/hud.h`). On a phone
the HUD puts the meters and items in the top left, stacks notices under them,
and sets the cover line and bars just above the lower buttons. Place a new line
with `fromTop` or `fromBottom` in `hud.cpp`, not with `sh - hud(...)`, or it will
end up under someone's thumb. The regression harness fails if a line of play
touches a button or another line.

raylib's font can't be drawn smaller than 10 px. Shrinking a long line past that
does nothing, so on a phone it breaks in two.

Tapping an item slot takes that item in hand, and tapping the water drinks one.
The page sends where the tap was (`tapAt`) and `hudSlotAt` finds the slot.
Playwright's `touchscreen.tap` reports pointer events at 0,0 here, so a test has
to dispatch its own `PointerEvent` with a position.

The buttons are hidden on the title and death cards, and a tap there counts as
open screen.

## How the controls behave

- The movement stick appears wherever your thumb lands. Pushing well past its
  ring sprints.
- Aim is a toggle, so your thumb is free to fire. If the rules refuse an aim or
  you reload, the toggle is released.
- Starting a run takes a tap or a fresh push on the stick. Checking whether the
  stick is held would skip the death screen for anyone still moving.
- `inCursorHidden()` means "the player is playing". Phones have no mouse to
  capture, so it's always true while touch controls are up.
- Touch is chosen when the main pointer is a finger. A laptop with a
  touchscreen gets the desktop controls, and `?touch=1` or `?touch=0` overrides
  that.
- Double-tap zoom is turned off for the whole document. Turning it off only on
  the controls isn't enough on iPhones.
- `setPointerCapture` can throw on a very quick tap, so it's wrapped. Otherwise
  the button stays stuck down.

## The level picker

Tap the REC mark three times quickly to open a list of levels, which stands in
for F3. Its buttons respond to `pointerup`, because the double-tap guard blocks
clicks.

## Testing with synthetic events

Send events to the element under the point and let them bubble, as a real touch
would. Find the stick by its own position, and read the touch state before
releasing it.
