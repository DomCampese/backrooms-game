# Backrooms

This is a first-person horror game set in the Backrooms, written in C++17 on
raylib. You descend through seven levels while something hunts you. It runs in
the browser, on phones, and natively on desktop, all from the same code. The
mazes and nearly all of the sound are generated from a seed.

This file covers what you need for almost any task. The details of individual
systems live in [docs/notes](#where-the-details-live). Read the notes for the
part you're changing, and skip the rest.

## What we're trying to do

Make the game better to play. That usually means making what's already here
better: a scarier hunter, a level that plays more distinctly, a mechanic players
actually notice and use, a bug fixed. The game has a lot of systems already, and a
player meets only a few of them in any one run. A new one needs a good reason,
and it should give existing systems more to do. Removing something that isn't earning its place
is good work too.

Bigger reworks have plans with slice tables in `docs/`, and `hunter-ai.md` is the
current one. A slice may change or remove a mechanic if the plan calls for it;
say so in the PR.

Refactors, test harnesses and doc edits are welcome alongside that work, but
they aren't usually the point of a session. Try not to pick something because
it's easy to verify.

## Working together

Dom owns the game, plays it, and merges the PRs. You have a lot of latitude:
make reasonable decisions yourself, and mention the ones he might have made
differently.

- When work is ready, push a branch and open a PR against `main` without
  waiting to be asked. A pushed branch with no PR is easy to lose. If the
  branch already has a PR, update that one.
- Leave merging to Dom unless he asks you to do it.
- Say what a player will notice, how you checked it, and what's worth trying by
  hand. If something failed or you skipped a check, say that too.

Talk to him the way you'd talk to a colleague who knows the game but hasn't
been watching you work: complete sentences, the answer first, and no names he
hasn't seen before without a few words on what they are. The same goes for
anything you write in the repo. [docs/readability.md](docs/readability.md) has
more on that.

## How the code is laid out

| directory | what's in it | may use |
|---|---|---|
| `shared/core` | the maze: generation, collision, sight, pathfinding | the standard library |
| `shared/sim` | the rules: player, hunters, items, what happens each tick | core |
| `shared/port` | presentation without raylib: meshes, HUD, draw lists, sound synthesis | core, sim |
| `web/src` | the raylib side: window, input, textures, shaders, audio playback | everything |

Put a feature's rules in `shared/sim` (or `core`, if it decides what the maze
contains) and its drawing in `shared/port` (`sceneDraws` for the world,
`hudDraws` for the HUD). `web/src` should only need to load, draw and play it.
This split is what lets us test the game without a window and replay a recorded
run exactly, so it's worth protecting.
[docs/migration.md](docs/migration.md) describes the interfaces.

## Building and checking

In a sandbox, run `tools/sandbox-setup.sh` once. After that:

```bash
tools/sandbox-build.sh                            # the game; look for "built"
tools/core-check.sh                               # layering, shadowed names, libm use
tools/sandbox-build.sh contract && ./contract --check      # generated mazes unchanged
tools/sandbox-build.sh replay && ./replay tests/traces/walk-l0-l2.trace
tools/shot.sh out.png BACKROOMS_SEED=1337 BACKROOMS_LEVEL=0   # one screenshot
```

On a normal machine, `make` and `make run` are enough.

Run the first four for any code change. For anything visible or behavioural,
also run the regression harness and look at some screenshots, and for a
gameplay change write a small throwaway test that measures its effect.
[docs/notes/testing.md](docs/notes/testing.md) explains each tool, including
when it's right to regenerate a golden file or re-record the trace.

## Things that go wrong without an error

These have each cost someone hours, and nothing will warn you about them.

- **A broken shader doesn't crash.** raylib falls back to its default shader
  and the screen goes black, often at a higher frame rate. Read the log, and
  look at the picture.
- **A new rule must not draw from `grng`.** That random stream decides spawns
  and blackouts, so one extra draw changes everything after it. Give the
  feature its own `Rng`, or use a hash of the seed and position.
- **Core and sim use `core/portable_math.h`, not `sinf` and friends.** Math
  libraries round differently, and a replay recorded on one machine would drift
  on another.
- **Read walls through `wallNVal` and `wallWVal`.** The raw arrays don't know
  about doors that have been shut, unlocked or moved.
- **Anything with a position has to be shifted in `Sim::changeStorey`**, or it
  jumps a floor when the player takes the stairs.
- **Names for levels, not numbers.** Use `LEVEL_FUN`, `THEATER`, `CASINO` and
  `MOTION`. The numbering isn't the order you visit them (`LEVEL_DEPTH` is),
  and it has changed before.

## Where the details live

| if you're working on | read |
|---|---|
| builds, settings, captures, the web build | [building.md](docs/notes/building.md) |
| checks, goldens, traces, comparing two builds | [testing.md](docs/notes/testing.md) |
| the generator, storeys, walls, collision | [world.md](docs/notes/world.md) |
| what each level contains and how it plays | [levels.md](docs/notes/levels.md) |
| the hunters, the Usher, the parrot and other creatures | [hunters.md](docs/notes/hunters.md) |
| the player, items, doors, wall fixtures, runs | [gameplay.md](docs/notes/gameplay.md) |
| shaders, lighting, textures, meshes, HUD | [rendering.md](docs/notes/rendering.md) |
| sound effects, loops, ambience | [sound.md](docs/notes/sound.md) |
| phones and touch controls | [touch.md](docs/notes/touch.md) |

When you learn something that isn't obvious from the code, such as a surprising
library behaviour or two values that have to agree, add it to the matching
file. Explain what happens and why in a sentence or two. The notes describe the
game as it is now, so update or delete whatever your change makes untrue, and
leave the history to git.

## Credits and assets

Anything taken from the Backrooms wiki, and any external model, texture, sound
or library, needs a row in `CREDITS.md` in the same change, with its author,
link and licence. Prefer procedural content; licensed assets are fine when they
make the game look or sound more real.

Dom also keeps shared conventions for code and commits at
https://raw.githubusercontent.com/DomCampese/prompts/main/agent-conventions/AGENTS.md.
They're worth reading before a large code change. Where they differ from the
guidance here, including on tone, follow this repo.
