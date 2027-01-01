# Rendering

`render.cpp` draws lists that `shared/port` prepares: `frameLight` for the
lights, `sceneDraws` for everything around the chunks, `heldDraws` for what's in
your hands, and `hudDraws` for the HUD. Add new drawing to those, so tests can
look at it without a window.

## Shaders

The shaders are strings in `web/src/shaders.cpp`. Load the world shader through
`worldFragmentShader()`, which fills in constants shared with core.

- **Keep `lightState` as plain arithmetic with a single return.** An early exit
  or a short-circuit there made desktop Chrome draw black streaks on walls and
  holes in the revolver, while native builds looked fine. `pillarBlocks` has a
  similar problem on Metal.
- `flat` is a reserved word in GLSL.
- Colour bytes are coarse. 254 out of 255 is 0.9961, so a test for "above
  0.995" also catches it.

**Vertex alpha chooses how a surface is lit:**

| alpha | what it means |
|---|---|
| below 0.1 | a light panel, glowing and flickering |
| below 0.3 | plain glow, such as exits and screens |
| below 0.45 | window glass |
| below 0.62 | water |
| 0.62 and up | textured |
| about 0.94 (240) | a backlit print: textured, plus some of its own light |
| 0.965 to 0.99 (250) | torn wallpaper; nothing uses it now |
| 0.996 (254) | textured, without surface relief |
| 1.0 (255) | textured, with relief |

Use 254 for small or moving things, because relief is fixed in the world and
would slide across them.

## Lighting

Lights sit on a grid, and the shader adds up the nine nearest. Each fades out
before the edge of that area, or you'd see a seam.

- **`lightAtCPU` repeats this lighting for sprites and props.** If you change one,
  change the other: the panel size, falloff, tone curve and ambient.
- Lights are shaded as squares, not points, and their edges soften with
  distance.
- The tone curve darkens shadows heavily, so ambient light is lifted to
  compensate, and lifted less where it's already bright. A flat lift turned the
  Poolrooms white. Change the curve and you'll need to redo the lift.
- Shadows are traced through a flat grid of walls (`buildOccupancy`), for at
  most 8 cells, and fade before that limit so you don't see where it stops. The
  bias uses the flat surface direction, not the bumpy one, or bright strips
  appear in corners.
- That grid also records missing lights and openings to other floors, packed to
  keep it to one lookup. Bit 6 means an opening may be near, and has to err on
  the side of being set.
- Every material needs the grid bound. Without it the shader reads walls
  everywhere and the object comes out black.
- There's one spare point light (`uLamp`), shared by the chandelier, stairwell
  lamps, cinema screen and Clark's lantern, and one for flares and gunfire. The
  flare light goes to the strongest flare as you'd see it (`flarePresence`), not
  the nearest, or it jumps across the room as one burns out.

Fog, the flashlight beam and flare halos share the level's fog density.

## Surfaces

`surfaces.cpp` generates each surface's colour, height and gloss together, at
real size. Every pattern has to repeat cleanly at the edge of its tile, or
there's a line every few metres; `Canvas::nz` and `wrapd` help with that. Each
surface is also adjusted to a set average brightness, since the lighting was
tuned around it.

- Floors and ceilings repeat every 2 m, and walls every 3 m across.
- Level 0's ceiling boards are 2/3 m, so the grid lines up with the lights. The
  shader's stains depend on the same number (`CEIL_BOARD`).
- Level 0's skirting is part of the wallpaper. Taller walls repeat only the
  clean middle section.
- Pool tiles are 1/6 m on walls and floors, so the grout lines meet.

raylib's anisotropic setting doesn't turn on mipmaps by itself, so set
trilinear filtering first.

## Meshes

The chunk mesher is `shared/port/chunk_mesh.cpp`, and builds what the floorplan
and layout describe.

- **Surfaces a few millimetres apart flicker**, especially on phones, even when
  they look fine in the sandbox. For anything the size of a door, leave out the
  hidden face altogether. Small details on walls need about 1.5 mm, and
  separate parts of a fixture at least 8 mm.
- Measure decals from the wall's face, not its centre. Walls are 0.22 m thick,
  and one placed near the centre line is inside.
- A mesh holds at most 65,536 vertices.
- Merge flat areas. One square per ceiling cell cost 4% of the frame.
- `addSolidBox` takes its colour from one spot in the texture atlas
  (`PLAIN_UV`). Move that patch of metal and boxes disappear.
- `addPropBox` mirrors its sides, so lettering is painted backwards in the
  atlas. The vending machine's door is mirrored for the same reason.
- An atlas region and the shape that shows it need the same proportions.
  `FIXTURES` holds both. The wall writing's grid is defined in both
  `makeScrawlTex` and `SCRAWL_PHRASES`, which have to agree.
- `PROP_SHAPES` gives a piece of furniture its size for both drawing and
  collision.
- The first four mesh slots match the first four materials, in order.
- Rotten floor patches need fine subdivision, or the dip shows as squares.

Underwater items are marked `sunken` and drawn before the water, because the
water would otherwise hide them. raylib's batch has to be flushed in between.

## Things in your hands

Keep them within 0.34 m of the eye. Collision never lets a wall closer than
that, so they won't poke through one. Leave depth testing on, turn world shadows
off while drawing them, and give them some minimum light, then restore both.

The firing and reload times in `weapon_timing.h` also set the animation speeds.
The revolver's metal reflects a simple version of the room, switched on only
while it's being drawn, because doing it for everything was too slow.

## Models

Models are ordinary GLB files under `assets/models`, loaded by `ModelAsset`.
[model-pipeline.md](../model-pipeline.md) covers exporting one. raylib 5.5 and
6.0 store skeletons differently, and only `model_asset.cpp` should know about
that. Version 6 blends between frames, so a single pose needs two identical
frames or the game crashes on startup.

`RED`, `WHITE` and the other colour names are raylib macros, so a variable with
one of those names gives a confusing error inside `raylib.h`.

## Characters

Characters are flat sprites facing the camera, painted by `textures.cpp` on a
sheet laid out in `port/sheets.h`.

- A walk needs a planted foot, not a sine wave, or half the frames look the
  same. `legPose` does this.
- Details such as Clark's eyepatch have to follow the body's lean (`bodyOff`),
  or they miss him and vanish.
- To tilt a sprite, draw it slanted in the sheet. Rotating billboards didn't
  work reliably.
- The Smiler's grin is a second sheet drawn at full brightness, so you can see
  it in the dark.

## Field of view and HUD

The horizontal view stays the same, and the vertical follows the shape of the
window, so a phone held upright still sees enough. `windowFovY` handles that.

Wrap HUD sizes in `hud(px)`, which scales with the window's height. Positions
that are already a fraction of the screen shouldn't be scaled again. Draw text
with `text`, `textC` and `textR` in `hud.cpp`, which add a shadow. `textC` also
shrinks a line that's too wide. Fonts don't go below 10 pixels, so split long lines on narrow screens. The
font has no em dash, so use `·`.

What you carry is a row of boxes with pictures (`Hud::slots`, and the pictures
in `hud_icons.h`). The one in your hand is lit, things you have none of are dim,
and one line says what the button does (`heldHint`). A new item needs an entry
in `slots`, a picture, and a hint if you can hold it. Names are short because a
box is only 36 pixels wide on a phone held sideways.

`TextFormat` reuses a few buffers, so don't hold on to its result.

## The camcorder

The game always looks slightly like videotape, and dying plays back the last few
seconds. `shared/port/camcorder.cpp` keeps the recording and `web/src` stores
the pictures in one texture. The rules never know about it.

Call `fitReel` before the first tick, since recording divides by the number of
frames. Copy frames without blending, or transparent parts of the scene come out
dark. Slowed-down sounds play on copies, so their pitch doesn't carry over into
the next run.
