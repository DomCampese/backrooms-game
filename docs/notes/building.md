# Building, running and capturing

## On a normal machine

Install raylib with Homebrew or pkg-config, then use `make` or `make run`. On a
Mac, keep a display connected: raylib 5.5 crashes on startup without one, so
the game checks first. Graphics also need access to WindowServer, which a
sandboxed process doesn't have.

## In a sandbox

There's no raylib package in the cloud environment, but the raylib Python wheel
contains the whole library and its headers, and C++ can link to it.

```bash
tools/sandbox-setup.sh     # fetch the wheel and generate rlshim/, once
tools/sandbox-build.sh     # or: game, mapdump, contract, replay, texdump, all
```

Look for "built" in the output. The script deletes the old binary first, so a
failed build can't leave a stale one for `shot.sh` to photograph, but piping
the output through `tail -1` can still hide the error from you.

If you need to change the setup script, two details matter. The last line of
the generated `raylib.h` ends in a `//` comment with no newline, so a closing
brace added straight after it is commented out, and the build then fails with
"template with C linkage" somewhere unrelated. And the library has to be linked
by absolute path with an rpath, or the binary only starts from the repo root.

`texdump` doesn't currently build against raylib 6.2, which removed
`ImageDraw`. To check a texture, take an in-game screenshot looking straight at
the surface.

Embedded assets are turned into headers by `tools/embed-materials.py`, which
both build paths run. Commit the assets and the script, not the generated
headers.

## For the web

`tools/web-build.sh` writes `web/dist`, and GitHub Pages runs the same script
on every push to `main`. Code specific to the browser sits behind
`PLATFORM_WEB`. A few things behave differently there:

- **The game can't own the main loop.** `main.cpp` hands `tick()` to
  Emscripten, so `shutdown()` never runs. Anything that must happen before the
  player leaves has to happen during play.
- **It needs WebGL 2**, because the world shader uses `dFdx` and `texelFetch`.
  raylib's Makefile defaults to an older version, so the script sets it.
- **You can try the web build before it ships.** Install the emsdk version named
  in `.github/workflows/pages.yml`, run `tools/web-build.sh`, and serve
  `web/dist`. It takes about a minute, and `?touch=1` shows the phone controls.
- **The splash is the icon.** `#hall` in `web/shell.html` repeats the shapes of
  `web/icon.svg`, so change both together. The grin fills in with `--p`, which is
  how much of the game has loaded.
- **Records are stored in IndexedDB.** `web/shell.html` holds `main()` back
  until they've loaded, and `Game::saveRecords` flushes them.
- **Link with `em++`**, since `emcc` leaves out the C++ library. Keep `HEAPF32`
  exported too: without it the audio callback fails and the game is silent.
- **Pages caches everything for ten minutes.** The build stamps an id onto the
  file names, and the shell reloads once if it finds it's out of date.
- **Settings don't survive the title screen**, which always starts a run on
  Level 0. `?level=3` won't take you to Level 3, so use the touch level picker
  (see [touch.md](touch.md)) or F3. Synthetic F3 presses from a browser test
  don't reach raylib.
- **Blackouts stay on in the browser.** Add `?noblackout=1` when capturing. A
  black world with a working HUD is usually a blackout, not a shader failure.

## Screenshots without a display

```bash
tools/shot.sh out.png BACKROOMS_SEED=1337 BACKROOMS_LEVEL=0 \
    BACKROOMS_POS=15,15,0.8 BACKROOMS_SHOTFRAME=80
```

This starts Xvfb if needed, runs the game to that frame, saves it to `shots/`
and exits. Use `BACKROOMS_CLEAN=1` when judging brightness, or the opening fade
may still be on screen. Run one sweep at a time, because they write the same
file names and share one slow software renderer.

| setting | what it does |
|---|---|
| `BACKROOMS_SHOT=out.png` | capture one frame and exit; `shot.sh` sets it |
| `BACKROOMS_SHOTFRAME=n` | which frame to capture (600 by default) |
| `BACKROOMS_SEED=n` | fix the world |
| `BACKROOMS_LEVEL=n` | start on a level, 0 to 6 |
| `BACKROOMS_POS=x,z,yaw[,pitch]` | where to stand and look, in metres and radians |
| `BACKROOMS_STOREY=n` | start on another floor |
| `BACKROOMS_NOBLACKOUT=0` | allow blackouts in a capture (they're off by default) |
| `BACKROOMS_FLASH=1` | flashlight on |
| `BACKROOMS_CLEAN=1` | no HUD or opening fade |
| `BACKROOMS_MENU=1` | stay on the title screen |
| `BACKROOMS_EXITS=1` | exits everywhere |
| `BACKROOMS_MANILA=1` | a Manila Room just east of the start (centre 48, 16) |
| `BACKROOMS_SPAWN=1` | bring out the hunter (or the Usher) on frame 100 |
| `BACKROOMS_CHASE=1` | the hunter chases from frame 300, and usually catches you |
| `BACKROOMS_NIGHT=1` | bring on dusk on Level 94; it's night by frame 300 |
| `BACKROOMS_TIME=t` | fix the time that drawing uses, though not the rules |
| `BACKROOMS_RECORD=path` | record a trace for `./replay` |

Three things to know when lining up a shot:

- The starting position is chosen in Level 0's maze and then reused on whatever
  level you asked for, and it snaps to the middle of a cell. That can leave you
  too far from a fixture to use it.
- Level 0 captures see the maze of visit 1, and other levels see visit 0.
  `mapdump` assumes visit 0 unless you pass `--visit 1`, so its coordinates may
  describe a different maze. `--list-exits` and `--list-stairs` print positions
  you can paste into `BACKROOMS_POS`.
- Rules advance about 0.05 s per captured frame however long the frame took to
  draw, so a flare that burns for 9 seconds needs about 180 frames. Blackouts
  and light flicker follow the real clock.

## Debug keys

Press F3 to show the debug display. While it's up:

| key | what it does |
|---|---|
| `E` | bring out the hunter ahead of you; the Usher in the theater, the lurker in deep water |
| `C` | start a chase |
| `H` | remove the hunter |
| `B` | blackout; on Level 94, skip to the next dusk or dawn |
| `G` | refill flares and ammo, and give you the revolver |
| `N` | next level by number |
| PageUp / PageDown | up or down a floor |
