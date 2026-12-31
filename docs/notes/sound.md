# Sound

Most sounds are synthesized in `shared/port/sounds.cpp`. Water and LEVEL FUN's
music are recordings, because synthesized water never sounded right.

## Adding a sound effect

Add a value at the end of `Sfx`, move `SFX_COUNT` to it, and give it a row in
`clipSpec` and `clipPcm`. The game loads every clip up to `SFX_COUNT`, so there's
nothing to add in `web/src`. Inserting one in the middle renumbers those after
it, which breaks the reference trace if it plays any of them.

The rules ask for sounds by adding `AudioEvent`s, which play in order after each
tick.

- A clip keeps its last pitch, volume and pan until told otherwise, so set
  whichever ones matter.
- Playing a variant again cuts off the previous one. Keep footsteps under half a
  second.
- The first and last 4 ms of each clip are faded, so start a sharp click at
  5 ms or later or you'll lose it.
- Compare loudness A-weighted. Plain averages overrate low sounds, such as
  footsteps on carpet.
- raylib can't filter sounds as they play, so muffled distant ones are made
  that way by `farAway`.
- `roomTail` adds a room's echo. Resonators need their input scaled by
  frequency, or a low thump drowns everything else.

For anything positioned, pan with `panFor(bearing)`. raylib 5.5 and 6.0 disagree
about what a pan value means, and this function handles both.

## Loops and ambience

A raylib `Sound` can't loop smoothly, so loops are `Music` streams. They need
feeding every frame, even while paused, or they stutter. The memory a stream was
loaded from has to stay valid.

The background hum, drones and tones are synthesized live in `ambience.cpp`.
Each numbered oscillator belongs to one sound, and sharing a number puts both
out of tune. 0 to 23 are all in use, so add more if you need them.

Most of the ambience is updated from `updateEntity`, which doesn't run fully in
the Poolrooms or on the title screen. A sound that has to work there should go
through `LoopCue`, which is sent every tick, as the exit tone is.

Distant noises have their own random stream, and draw the same amount from it
whether or not the sound plays, so skipping one doesn't change the next.
