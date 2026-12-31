# How the parts fit together

The game's rules are kept apart from how it's drawn and heard. The maze and the
rules know nothing about raylib, so we can test them without a window, replay a
recorded run exactly, and run the same code natively and in the browser.

## Layers

| layer | directory | may use | what it does |
|---|---|---|---|
| core | `shared/core/` | the standard library | the maze: generation, storeys, collision, sight, pathfinding, and descriptions of what each chunk holds |
| sim | `shared/sim/` | core | the rules and all game state |
| port | `shared/port/` | core, sim | presentation without raylib: meshes, draw lists, HUD, camera, sound synthesis |
| platform | `web/src/` | everything | raylib: window, input, textures, shaders, drawing, audio playback |

`tools/core-check.sh` compiles the first three on their own and fails if one
reaches outside its layer. Core and sim also avoid exceptions and runtime type
information, never read the clock, and take their randomness from seeded
generators.

## From core to the screen

`chunkFloorplan` describes a chunk's structure, and `chunkLayout` describes the
things in it. `bakeChunkGeometry` in port turns those into meshes, and the
platform uploads them. [notes/world.md](notes/world.md) explains how to add to
each.

The mesher still decides how things look: the shape and variation of each prop,
light fitting styles, and the Manila Room's boards and notes, which share one
random stream and so have to stay together.

Core doesn't know that meshes exist. When a chunk changes or unloads, it's added
to `World::staleChunks`, and `ChunkMeshCache` drains that list to free the old
mesh.

The shader and the C++ side share constants such as the light panel's size and
the hash that decides which lights are broken. They live in core, and
`worldFragmentShader` writes them into the shader when it loads. The shader's
lighting maths is still its own copy.

## The simulation

`Game` in `web/src` owns one `Sim`. Each frame it fills in an `InputFrame`, calls
`Sim::step(input, dt, now)`, plays the sounds that were requested, and draws the
state that results.

**Starting up.** `simBegin`, then `applyLevel`, then `simPlace`. Keep that order,
because each draws random numbers that the next relies on. The title screen runs
`menuDrift` and `menuBegin` instead of `step`, and `setPaused` moves every
scheduled event along by the length of the pause.

**Order within a tick.** It's in `Sim::step`, with comments where it matters.
Broadly: input and movement, then weapons and items, then the level's systems,
then the hunter and other creatures, then exits and timers.

**Time.** `dt` is the frame time, capped at 0.05 s. `now` is read once per tick,
and blackouts, spawns and similar events are scheduled against it.

**Randomness.** `Sim::grng` drives spawns and blackouts, and the order in which
it's used matters, since an extra draw shifts everything later. Features added
since have streams of their own.

**Input** (`input_frame.h`) holds everything the player can do in a tick. `look`
is in pixels. `playing` means the mouse is captured or the touch controls are up.
Fields ending in `Pressed` are true only on the tick a button goes down.

**Sound** (`audio_events.h`) is a queue the platform plays in order:

| event | what the platform does |
|---|---|
| `PLAY` | play a clip, setting only the properties that were given |
| `VOICE`, `VOICE_STOP` | the tape deck's voice |
| `LOOPS` | keep the looping sounds going, using `LoopCue` |
| `AMBIENCE` | pass the new mix to the ambience synth |

**What the platform tells the rules.** The one thing the rules can't work out is
where a bullet meets the level's geometry, so the platform answers through
`SolidTracer`. It checks the loaded meshes, so a shot into an unloaded chunk
carries on.

**What the rules tell the platform.** `shadowsStale` asks for the light grid to be
rebuilt, `dropAimLatch` releases a phone's aim toggle, and `recordsChanged` asks
for a save. The platform clears each one once it has acted. When `levelEntries`
changes, it applies the new level's look.

Positions use core's `Vec2` and `Vec3`. `toRl` and `fromRl` convert them for
raylib.

## Contract tests

`./contract --check` compares what core produces with files in `tests/golden`.
The numbers are printed precisely enough that the comparison is exact, and any
compiler should give the same answers. A failure names the file, chunk and field.

| file | what it covers |
|---|---|
| `chunks.txt` | a hash of 141 chunks, and of each field in them |
| `chunks_full.txt` | 18 of those chunks in full |
| `queries.txt` | collision, floor heights, sight, pathfinding and light occlusion |
| `mutations.txt` | moving and unlocking doors |
| `layout.txt`, `floorplan.txt` | the descriptions the mesher builds from |

Regenerate them with `./contract --write` only when you meant to change the
output, and say in the commit what moved.

## Traces

`BACKROOMS_RECORD=path` records every call made to the rules, along with a
fingerprint of the state after each frame. `./replay path` runs it again and
stops at the first difference. New input fields go in `inputFields`, and new
state worth checking goes in `simDigest`, both in `shared/sim/trace.cpp`.

## Floating point

Core and sim have to produce identical numbers everywhere. The generator compares
noise with thresholds, so a difference in the last digit can produce a different
maze. Three things keep that true:

- **No fused multiply-adds.** Compilers can combine a multiply and an add into
  one step that rounds differently. Builds pass `-ffp-contract=off`, and every
  core and sim file includes `fp_strict.h` first, for compilers that take the
  setting from the source. GCC needs the flag. Never build core with
  `-ffast-math`, which overrides both.
- **Our own trigonometry.** `portable_math.h` provides `portableSin` and the
  others, which return the same bits on every compiler we've tried. The system
  versions don't. `sqrtf`, `floorf`, `ceilf` and `fabsf` are exact, so they're
  fine to use directly.
- **One side effect per statement.** Compilers can evaluate a function's
  arguments in any order. If two of them change something, give each its own
  line.

Port can use the normal maths library, since nothing there affects the rules.
MSVC is untested, so run the contract tests first if you try it.
