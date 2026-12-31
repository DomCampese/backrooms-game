# Checking a change

## Which checks to run

| you changed | run |
|---|---|
| any code | `sandbox-build.sh`, `core-check.sh`, `./contract --check`, `./replay` |
| something visible, or how something behaves | the regression harness, and screenshots compared with `main` |
| rendering, a shader or the generator | `tools/sweep.sh`, and look at the pictures |
| the generator | `mapdump` before and after |
| the touch controls or `shell.html` | `node tools/mobile-check.mjs` |
| shaders the browser uses | `tools/web-render-check.mjs` in real Chrome if you have it |
| the Mannequin | `make mannequin-check` |

Passing checks tell you nothing broke. For a gameplay change you also want to
know that it does something, so write a throwaway program against
`shared/core` and `shared/sim` that plays the situation many times on `main`
and on your branch. It needs no window and runs in seconds. The hunter plan has
good examples.

If your test leaves the player standing still, switch off the hunter and the
Mannequin. Otherwise one of them kills the player partway through, the run
restarts, and your numbers are wrong without looking wrong.

## The layering check

`tools/core-check.sh` compiles core, sim and port on their own. It fails if they
include raylib, if core or sim call the maths library directly, or if a local
variable hides a member. The last one is easy to do because `Sim` has members
called `best`, `deck`, `pitch`, `taken`, `grounded` and `slotSpin`. Run it again
after your final edit, since that's often the one that breaks it.

## The contract goldens

`./contract --check` compares generated chunks, layouts, floorplans and query
answers with the files in `tests/golden`, in under a second. If you meant to
change what the generator produces, regenerate them with `--write`, check that
only the levels you expected have changed, and mention it in the commit.

`floorplan.txt` skips unremarkable cells but still includes them in each
chunk's hash. If a hash changes and no cell line does, a plain cell changed.

## Traces and replay

A trace records every input to the rules, along with a fingerprint of the game
state and sounds on each frame. `./replay` feeds the inputs back and stops at
the first difference. `tests/traces/walk-l0-l2.trace` is the reference run: a
walk through Levels 0, 1 and 2 with some shooting and a brief stalk.

It should keep passing for anything that isn't meant to alter those levels. If
you did alter them, including which sounds play, re-record it and say so:

```bash
KEY_HOLD=2 tools/record-trace.sh
grep -o 'level=[0-9]' tests/traces/walk-l0-l2.trace | sort | uniq -c
```

The second command confirms the recording reached all three levels. At sandbox
frame rates a short key press can fall between two frames and be missed, which
is why the keys are held for so long.

A new `InputFrame` field has to be added to `inputFields` in `trace.cpp`, or it
won't be recorded.

## The regression harness

`make regression` builds it on a normal machine. In a sandbox, compile
`tools/regression.cpp` with everything in `web/src` except `main.cpp`, plus all
of `shared/`, and link it the way `sandbox-build.sh` does. It needs a display
(Xvfb is fine) and `BACKROOMS_TEST_ASSET_DIR=tests/fixtures`; without that
setting it exits at its first check, as if the build were broken.

raylib 6.2 no longer fills in `animVertices`, which two checks read (near lines
59 and 235), so the harness crashes there on `main` too. Until that's fixed,
run a scratch copy that skips the first check and uses `mesh.vertices` in the
second, and mention it in the PR.

Its screenshots have no HUD. To capture a HUD change, turn `cleanShot` off and
move `runStart` back, as the `wounded.png` capture does. A test that calls
`hunterChase` directly should call `senseHunter()` first, as the game does.

## Comparing screenshots

```bash
tools/pixdiff.py diff before.png after.png                  # what changed, and where
tools/pixdiff.py crop shot.png zoom.png 850 560 500 290 2   # enlarge a detail
tools/pixdiff.py luma *.png                                 # average brightness
```

Two captures of the same build aren't identical, because lights flicker on the
real clock. Capture the old build twice to see how much noise there is before
deciding that a difference is real, and check that both runs printed the same
`fps=`. Some differences that have looked like bugs and weren't:

- LEVEL FUN's balloons drift, so it's always a little noisier.
- The title screen's camera moves, so `menu.png` never matches.
- Anything that rebuilds the shadow grid changes about 30% of a Level 0 frame.
  Force the same rebuild in the "before" capture.
- `lv0.png` and `beam.png` sometimes differ by about 5% between batches of the
  same build. The cause isn't known, so re-shoot before blaming a change.
- The picture tears when the hunter is near, even if you can't see him. That's
  the camcorder effect working.

`tools/sweep.sh` captures every level and fails on shader errors or a frame
that's far too bright or dark. It takes 10 to 20 minutes, so run it in the
background. If you changed the lighting, also shoot an open pool hall
(`BACKROOMS_LEVEL=2 BACKROOMS_POS=95,79,1.2`), where too much light turns
everything white, and the flashlight (`BACKROOMS_LEVEL=1 BACKROOMS_FLASH=1`).

Keep the error filters in `shot.sh` and `bench.sh` case-sensitive. Every
headless run prints a harmless lowercase `error:`, while raylib's own errors
are in capitals.

## Showing that nothing changed

For a refactor, use the cheapest of these that covers it:

1. The contract and the replay.
2. For code that only moved or was renamed, compile it both ways with `-S` and
   compare the assembly, ignoring `.file`, `.ident` and numbered labels.
   Extracting a function changes inlining, so this won't work for that.
3. Compile the old and new versions into one program and run both on random
   inputs. Warm the world up first, since generating chunks can change what a
   second call sees.
4. `tools/proof-shots.sh` before and after, then `--diff`.

## Frame cost

`tools/bench.sh ./backrooms.old ./backrooms 2` compares two builds. Timing in
the sandbox varies by about 15%, so use at least five runs for a close result.

## Measuring the maze

Screenshots are misleading about layout: halls that looked hundreds of metres
long had a median sightline of 7 m. `mapdump` measures it instead, in about a
second:

```bash
tools/sandbox-build.sh mapdump
./mapdump --level 0 --seed 1337 --cells 129 --no-plan --visit 1
./mapdump --level 0 --cells 33 --plan 0 0 26 12
```

It reports how enclosed the maze is, sightlines, what's reachable, and how
common each kind of object is. On Level 0, expect about 23% solid edges, a
median sightline of 4 m, and roughly a third of cells with no walls, which are
the corridors. More walls always means shorter views: the average view is
roughly one cell divided by the share of solid edges.

It also shows how full the collision buffer gets. That buffer drops boxes
beyond its limit (`MAX_NEARBY_AABBS`), which would let players walk through
walls. The worst case has been about 22 of 48.

Locked doors lower the "reachable" figure slightly because `mapdump` doesn't
have the keys. Check that the largest cut-off pocket is within `CLOSET_MAX`.
