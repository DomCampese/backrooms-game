# THE BACKROOMS

### ▶ [Play it in your browser](https://backrooms.domcampese.com/)

No install. Works on a phone: touch controls appear automatically.

Disclaimer: just for fun, mostly generated with Claude models

A Backrooms horror game with an infinite, procedurally generated world, written
in C++ and running natively and on WebAssembly. The levels and sounds are
generated in code; an animated CC0 revolver and a few CC0 textures are
embedded at build time.

The game is on raylib, in `web/`. It runs in any browser, on phones (touch
controls) and natively on desktop. The game itself is in `shared/`, with no
raylib in it: the generator (`core`), the rules (`sim`) and what the renderer
needs from them (`port`).

## License and credits

This unofficial hobby game is released under the **MIT License**. See [LICENSE](LICENSE)
and [Credits and third-party notices](CREDITS.md) for the full terms, Backrooms
wiki author acknowledgments, and the separate licenses for adapted lore and assets.
Thanks to the Backrooms community, especially 1000dumplings and the other authors
credited there, for the shared lore behind Smilers, Partygoers, Level Fun, the Poolrooms and Almond Water.

The software is provided without warranty. Source and build instructions are
available in this repository; released builds must include access to their
corresponding source. This project is not affiliated with or endorsed by the wiki
or other Backrooms creators.

## Play it in a browser

**https://backrooms.domcampese.com/**

The game compiles to WebAssembly and runs on WebGL 2. Every push to `main`
publishes it to GitHub Pages via `.github/workflows/pages.yml`, which runs the
same `tools/web-build.sh` you would run locally.

```bash
source /path/to/emsdk/emsdk_env.sh   # emscripten on PATH
tools/web-build.sh                   # -> web/dist/index.{html,js,wasm}
cd web/dist && python3 -m http.server 8099
```

The first run compiles raylib for the browser from the tag the script pins; it
is cached in `.raylib-web/` afterwards. Both are gitignored.

The dev knobs are URL query parameters rather than environment variables:
`?seed=1337`, `?level=2`, `?pos=95,79,1.2`, `?flash=1`, `?exits=1`,
`?noblackout=1`. Pass `noblackout=1` for any screenshot: there is no
`BACKROOMS_SHOT` on the web to turn blackouts off, and a capture during a
blackout is a black frame that looks like a failed shader compile.

Records are kept in IndexedDB rather than `$HOME`, so they survive a reload but
are per-browser.

### On a phone

Touch controls appear automatically on a coarse pointer: a floating thumbstick
in the lower left (push it all the way to run), drag anywhere else to look, and
a button cluster for fire, aim, reload, jump, use, torch, item, throw, chalk
and drink. Force them on or off with `?touch=1` / `?touch=0`.

**Tap anywhere to begin**, or push the stick. The title card and the death
card both start a run on a tap of open screen, and a stick push starts one
with you already walking. Both trigger on the press, not while held, so a
thumb still on the stick when you die does not dismiss the death card.

**Sprint is a push past the ring.** The drawn edge of the thumbstick is the
line, and the ring lights up while you run. Sprint is currently unlimited: the
stamina meter is still drawn and still recovers, but nothing drains it.
(`SPRINT_DRAIN` in `updateSprint` restores the limit: it was 16 s of sprint
against 6 s to recover.)

**Look sensitivity** is set so one thumb drag across the screen turns you about
half way round (it was a quarter turn). `tools/mobile-check.mjs` checks the
resulting degrees per drag rather than the constant, since the game's own
radians per pixel are the other half of it.

**AIM is a toggle** rather than a hold: one tap raises the sights, another
lowers them, so the right thumb is free to fire. The game owns the toggle, so
anything that makes aiming impossible lowers the sights, and tapping LOAD
lowers them first (a reload cannot start while they are up).

The controls are drawn by the page, not the game. `web/src/input.h` turns them
into the same input calls the desktop build makes, so the game does not know
which it is running on.

`node tools/mobile-check.mjs` loads `web/shell.html` in Chromium at eight phone
and desktop sizes and checks that no two controls overlap, that the splash fits
or scrolls with ENTER on screen, that the canvas keeps its aspect ratio at any
size raylib gives it, and that a tap or a stick push starts a run while a
button press or a look drag does not.

![screenshot](docs/screenshot.png)

## Model asset pipeline

Prepared `.glb` models use Raylib's standard model and animation loaders through
`ModelAsset`. Add models under `assets/models`; build-time packaging discovers them
automatically. See [the asset workflow and validation](docs/model-pipeline.md).

## Object realism pass

The held revolver uses a complete CC0 model by loafbrr_1, with authored textures,
normal detail, and firing/reload animation. It retains the six-shot mechanics and
fits the existing wall-clearance envelope. [Import details and screenshots](docs/revolver-import.md)
and [source/license](assets/revolver/README.md).

Wood and fabric furniture has bevelled edges. Scanned metal, wood and
upholstery textures are in the shared prop atlas; object gloss is independent
of each level's floor gloss.

The external tiles add about 45 KB compressed, are embedded in the executable,
and need no runtime downloads. [Sources and licensing](assets/materials/README.md).
Python 3 is required at build time to embed them; no additional Python libraries
are needed. See [validation](docs/object-realism-pass-two.md).

## Surface realism pass

Every floor, wall and ceiling texture is generated in code at real size, with
a height field for its relief:

- **Relief comes from a height map, not from the colour.** Each surface paints
  colour, height in millimetres and gloss together. Printed patterns on the
  wallpaper stay flat while roll seams are raised; the ceiling grid stands
  above the boards; mortar sits behind the brick face; pool grout sits below
  the tile. The old bump maps were the colour's brightness, so every printed
  pattern and stain was embossed.
- **Real dimensions.** Level 0's ceiling is 2 ft boards on a white grid, with
  each light filling a 2 x 2 bay. Pool tile is 6 inches on walls and floors, so the grout
  lines meet. The skirting is a 12 cm board (it was a 27 cm band).
- **No visible repeats.** Every texture wraps exactly; the old ones had a
  visible seam every 2-3 m. The shader also varies tone in world space so
  grime does not repeat in a grid. Each ceiling board has its own shade, and
  about one in twenty is water-stained, different on every floor.
- **Materials.** Formed concrete with plywood marks, form-tie holes, rust runs
  and a damp band at the foot; a trowelled concrete slab; loop-pile carpet; a
  patterned carpet for LEVEL FUN; a carpet with coloured shapes, fabric wall
  panels and a black board ceiling for the theater.
- **Objects.** Cartons have tape and a barcoded label. The almond water can
  and tape deck are redrawn at 3-4x the resolution with printed lettering.
  Outlets are duplex receptacles.
- **The revolver.** Its steel reflects an approximation of the room (the
  ceiling and its lights along the top, the walls in the level's colour, the
  floor below) instead of shading as grey plastic, and the grips are walnut.

Each surface keeps its predecessor's mean brightness, so exposure did not
change. `tools/sandbox-build.sh texdump && ./texdump out/` writes every
texture to PNG with its mean colour.

## Graphics update

The renderer uses generated, mipmapped surface-detail maps, recessed fluorescent
housings and baseboard trim. Tile grout has lower gloss than the glaze.
Flashlight haze is kept faint so lit surfaces stay readable. The revolver and
flare are 3D, with recoil, reload dip and muzzle effects; the almond water in
hand sits lower and is smaller. Model transforms also transform lighting
positions and normals, which fixed misplaced lighting on cans and tape decks.

Furniture has separate wood and fabric atlas regions, cushion seams, cabinet
handles, wardrobe panels, round lampshades, cooler bottles and leaf geometry.
Post-processing uses less grain and chromatic aberration, with 12 bloom taps
instead of 20. Chunks outside the camera are culled and opaque chunks draw
nearest first.

Chalk marks are arrows. When sprint is exhausted it waits for recovery instead
of switching between running and walking; a new run restores stamina.
Footsteps and distance records follow actual travel. Batteries can be picked up
later even when the flashlight is full.

See [validation and limitations](docs/graphics-update.md).

## The camcorder and the tape

The player carries a camcorder that records the whole run. It is never held
up. The view is drawn through a lighter version of its tape effect (see
"Camcorder view" below), and a small blinking **REC** mark sits in the top
left during play.

- **Interference.** When a hunter is near, the tape shows interference
  through walls: torn lines, a rolling tracking band and dropouts. It gets
  stronger as the hunter gets closer, and strongest in a chase. You see it
  when the tape plays back.
- **Playback on death.** When you die, the death card plays back the last four
  seconds of the tape, with the sounds from that stretch. The last second
  plays at a third of the speed and pitch, then holds on the last frame, and
  the card's text appears over it. Any key skips it after 1.6 s.

The tape is stored at 15 frames a second in one 2048-pixel texture (14 MB at
1440x850), whatever the window size. None of this reaches the sim, so traces
and replays are unchanged.

## The levels

Seven procedurally generated levels, each with its own palette, lighting,
sounds and hunter. Exits lead to the next level.

Exits can be heard. Within 64 m of one you hear a low two-tone note, two
sines 3 Hz apart, panned toward it. It grows louder as you get closer, and is
quieter with a wall in between. Exits are rare, about one in a 250 m square
on Level 0, so most of the time there is nothing to hear.

| | |
|---|---|
| ![Level 0](docs/levels/level_0.png) **LEVEL 0 · THRESHOLD**: empty rooms, yellow chevron wallpaper, damp carpet, an uneven grid of ceiling lights that hums, stairs up to more floors like this one, and railed openings down to others. The exits are walls you walk through. The hunter is Pirate Clark. | ![Level 1](docs/levels/level_1.png) **LEVEL 1 · HABITABLE ZONE**: a concrete warehouse with dim tube lights, many of them dead, low fog on the floor, exposed rebar, supply crates that move during blackouts, and exit doors marked with symbols. The hunter is a Smiler. |
| ![The Poolrooms](docs/levels/level_2.png) **THE POOLROOMS**: white tile and water: colonnaded halls, flooded tunnels and staircases down into deep water. No hunter and no blackouts, but you can drown, something lives in the deep water, and doubloons lie on its floor. | ![Level Fun](docs/levels/level_3.png) **LEVEL FUN =)**: red carpet, a black ceiling, bunting, balloons and party tables. The hunter is the Partygoer. Every 20-40 s the music stops for 6-9 s. Stand still until it starts again: if you move once the first 0.8 s are up, the Partygoer hears you and comes for you. While the music plays it covers your footsteps, so the Partygoer hears them at 60% of the usual distance. |
| ![The Theater](docs/levels/level_4.png) **THE THEATER**: a cinema that does not end. Lobbies are two halls with film posters, a concession counter with a roped queue, and drink and snack machines (a snack costs two doubloons and heals you). Dark auditoriums have stepped rows of red seats facing a screen that is still showing a film; the screen is the only light in the room. Slip past either end of the screen to reach backstage, where a tape and loose doubloons lie among the cartons. The Usher, a faceless figure in a burgundy uniform, walks the aisles with a torch: if its beam holds you, it whistles and the Smiler comes running. Walk up to it and press E (USE) to tip it a doubloon: for 60 s it turns its torch away from you and its beam does not see you (a whistle it has already blown still stands). Crouch still between the rows to hide from both. The film's soundtrack fills the auditorium you are in: during a loud scene the hunter hears your footsteps at half the distance, and during a dark, quiet scene at 1.4 times. The HUD says which. Some seats hold a dark, seated audience facing the screen. When the film goes black between scenes, they turn round to look at you; if you are still standing after 0.7 s, they shush you, which the Smiler hears from 24 m and which brings it sooner. Crouch when the screen goes dark. It is the second level: Level 0's exits lead here. | ![The Casino](docs/levels/level_5.png) **THE CASINO**: a gaming floor that does not end. Gold damask walls, busy carpet, banks of lit slot machines back to back, and card tables with the chips still on them. A slot machine takes one doubloon a pull: it can pay two doubloons, a can of almond water, or an eight-doubloon jackpot, and on average it pays back a little less than you put in. The reels are loud while they turn, and the hunter can hear them. A jackpot rings bells that carry 40 m and bring the Smiler straight to you. Crouch beside a bank of machines to hide. Somewhere on the floor a gold pack of cigarettes hangs in a column of light, like the revolver. Press 6 to take one out and click to light it; each click is a drag that steadies your nerves, but one drag in four ends in a cough the hunter can hear, and a lit ember means he can see you in the dark. Ash builds up on the tip as it burns: press R (LOAD on touch) to flick it off, or it drops by itself at about 2 cm. Running shakes it off sooner. A cigarette burns all the way down to the filter, and the butt smoulders for 4 s: click (FIRE) then to light the next one from it. The lighter sometimes only sparks; strike it again. The pack has one lucky cigarette, turned upside down and smoked last: lighting it means the next hit that would land on you misses (the pack in your inventory says "lucky" until it does). They only light in the casino. It is the fourth level: Level 94's exits lead here, and its exits lead to Level 1. |
| ![Level 94](docs/levels/level_6.png) **LEVEL 94 · MOTION**: grass hills under an open sky, built like a stop-motion set: green clay grass pressed with thumbprints, and towns of pastel clapboard houses (pink, mint, sky blue, butter yellow, lavender, peach) on the level hilltops, with shutters, flower boxes, a canopy over the door and a plank floor inside. Houses are laid out differently inside: one open room, a front room with a bedroom behind it, a front room with two back rooms, or a room with a small back room in the corner. Some houses have a second floor: climb the stairwell to a bedroom, a sitting room or an attic, with windows over the hills. On the slopes stand pieces of houses with nothing round them: a wall with a couch in front of it, or a room with no roof. By day nothing hunts and the sun crosses the sky. About a minute after you arrive it goes down, the moon comes up, and for about a minute and a half the hills are dark; then it comes round again every four minutes. At night the Animations come out: tall clay cartoons with mismatched staring eyes and a grin full of teeth, which move one jerky pose at a time with the click of a camera's shutter and laugh when they see you. Get inside a house: they cannot find you there, though they knock, and if one waits at your door for 20 s it breaks a window and comes in (see "Smaller details"). In the dark they see you only within 9 m unless your flashlight is on. Lie down in a bed (E) to sleep until morning, healed, if nothing is hunting you. The hills roll in smooth slopes down into valleys 4 m deep, and here and there on a hilltop an old almond water truck is parked with its hatch open and nobody inside; there is a can left on its counter (E). The exits are glowing doors in the back walls of houses. It is the third level: the theater's exits lead here, and its exits lead to the casino. | |

All hunters use the same rules: look at one for about 1.6 s, or let it get
within 8 m of you in view, and it chases you.

<p align="center"><img src="docs/partygoer.png" width="300" alt="The Partygoer"></p>

## Build & run

Running the Web build natively on desktop needs [raylib](https://www.raylib.com)
5.x (`brew install raylib` on macOS; any distro package or pkg-config install
works on Linux).

```sh
make run
```

## Code layout

| path | contents |
|---|---|
| `shared/core/` | the infinite maze: generation, storeys, collision, line of sight, pathfinding, chunk layout. No engine |
| `shared/sim/` | the rules (`Sim`): the player, weapons, pickups, the hunter, levels, blackouts. No engine |
| `shared/port/` | what the renderer needs from the sim: the camera, items held and loose, sprite poses, the sound clips and ambience. No raylib |
| `web/src/` | the Web build: window, input, mesher, textures, shaders, rendering and audio on raylib |
| `web/shell.html` | the browser page around the WebAssembly build, with the touch controls |
| `tools/` | build scripts, the contract and replay checks, mapdump, texdump, captures |
| `tests/` | the goldens and recorded traces the game is checked against |

Notes on each part of the code are in [docs/notes](docs/notes).

## How it works

- **Infinite world.** Chunks of 32 m are generated from the world seed (wall
  runs with doorways, rooms, pillars, props) and meshed. They load around you
  and unload behind you.
- **Districts.** Levels 0, 1 and LEVEL FUN are split into districts about
  100 m across, each with one room layout: offices (rooms of 6 m or more),
  a warren (rooms of 4 m, short sightlines), corridors (parallel 4-6 m
  strips 26 m long) or a hall (open floor with a column every 8 m and
  more cartons). The district under you is shown on F3's debug line.
- **District landmarks.** Each district has one machine near its middle,
  standing in a small cleared space, and you can tell the districts apart
  by its sound: a teleprinter chattering in the offices, a long-case clock
  ticking (and striking every 30 s) in the warren, an air handler's fan in
  the corridors, and a generator with a turning amber beacon in a hall. You
  hear the nearest one out to 56 m, quieter through walls, so you can walk
  toward it or away from it. Within 7 m its noise covers your footsteps
  (the clock's does not), and you can hide by it as by a cabinet. Walking
  into a new district names it on the note line.
- **The way on is in another district.** On Levels 0, 1 and LEVEL FUN the
  level's exit is placed in a district other than the one you arrive in,
  nearly always of another kind, so leaving a level means crossing into a
  different layout. A few seconds after you arrive the note line says which
  district it is in and which machine to listen for.

  <p align="center"><img src="docs/landmarks.png" width="720" alt="The four landmark machines on Level 0: a teleprinter, a long-case clock, an air handler and a generator"></p>
- **Storeys.** Level 0 is a stack of floors 4.32 m apart, joined by enclosed
  stairwells, straight flights through openings in the ceiling, and
  double-height halls with railings on the floor above. Each floor is its own
  maze. The floor you stand on is always at y = 0, so collision, pathfinding,
  line of sight and shadows stay two-dimensional; other floors are drawn
  offset by the storey height, and only through an opening you can see.
  Crossing the middle of a flight moves the world one storey. Stairs,
  openings and railings are computed from the chunk and the two floors they
  join, so both floors build the same stairwell independently. Light from the
  floor above comes down through openings, stairwells have a light on the
  half landing, the hunter follows you up stairs, and falling over a railing
  hurts.
- **Lighting.** Ceiling lights sit on a grid (4 m on Level 0, 12 m on Level 1,
  8 m elsewhere), so the fragment shader computes the 9 nearest lights from
  their positions with no light data. A hash decides which tubes are dead and
  which flicker. Blackouts turn off every light on the level for a while.
- **Light stops at walls.** The ceiling lights, the flashlight, flares and the
  muzzle flash are all blocked by walls. Each floor is a 2D floorplan extruded
  to the ceiling, so whether a light reaches a point is a 2D question. The
  cells around you are packed into a 64 x 64 byte texture (one bit per wall
  edge, one for pillars), and the fragment shader walks a line across it
  toward each light, testing the wall edges it crosses. There are no shadow
  maps and no extra passes. Doorways and window glass are not in the grid, so
  light passes through them.
- **Soft shadows.** A ceiling panel is about a metre wide, so each is traced
  from both ends and the two results are averaged, which softens shadow
  edges. A wall blocks the direct light only; a fixed fraction still reaches
  the far side to stand in for bounced light, so rooms next to lit ones are
  not black.
- **The hunter casts a shadow** when lit by the flashlight or a flare. It is
  treated as a body rather than a column, so a beam that passes over its head
  still lights the ceiling behind it.
- **Audio.** One synthesized stream: a 120 Hz hum with harmonics, room tone,
  and a growl that gets louder when a hunter is near. Footsteps and other
  one-shots are synthesized samples.
- **The hum.** The Backrooms wiki describes the hum as louder than ordinary
  fluorescent lights and as causing headaches, so it is mixed prominently on
  Level 0. Two tones 0.6 Hz apart beat about twice a second, and standing
  under a working light makes it louder. In a blackout the hum stops and a
  thin high tone remains.
- **Reverb.** A Schroeder reverb on the ambience, with decay and wet level set
  from the average open distance around you, so a corridor and a warehouse
  hall sound different. The left and right channels use different all-pass
  chains, which gives the stream stereo width.
- **Sound through walls.** Every positional one-shot has a second version for
  when there is a wall in the way: low-passed, with a softer attack, quieter,
  and falling off faster with distance. Which one plays is decided by line of
  sight when it plays.
- **Props.** Carton stacks, filing cabinets, folding tables and fallen ceiling
  tiles, placed by the generator. All are solid.
- **Pirate Clark** (Level 0): tricorn hat, one glowing eye, a hook and a peg
  leg. He carries a flintlock pistol. After 5 s of a chase, if he can see you
  from 6-18 m away, he stops and aims for 1 s: you hear the hammer cock, a
  light shows at his hand and the HUD says "he is aiming at you". Get out of
  his line of sight and he lowers it. If he fires, the ball takes 0.3 of your
  health. Inside 9 m it always hits; further out, sprinting dodges it. He
  stands in the smoke for 0.6 s, then comes on, and reloads for 14 s.
- **The Smiler** (Levels 1 and 3, and the theater), from the
  [Backrooms wiki](https://backrooms.fandom.com/wiki/Entity_3): a dark shape
  with two glowing eyes and a glowing grin, drawn unlit so it shows in dark
  corridors. Lights go out around it.
- **Health.** A landed lunge takes 0.6 of your health, so you can
  survive one; a second before you recover kills you. Health starts coming
  back after 6 s without being hit and is full about 10 s later.
- **Walk cycle.** The hunter's six-frame walk is generated by the same code
  that draws it, and is driven by the distance it has covered, so the frame
  where a foot lands matches the footstep sound. It bobs and leans forward
  when chasing and further when lunging.
- **Turning to look.** A second row of the sprite sheet has the hunter facing
  you. It is used while the same timer that starts a chase is running, so it
  shows just before it chases.
- **Where it appears.** About a third of the time the hunter appears close to
  you and out of sight: around the corner you are heading for, or at the far
  end of a corridor you are about to walk down. The rest of the time it
  appears in the distance.
- **Death.** When you die, a card shows the level, the time, the metres walked
  and what killed you, then the title screen returns. Your deepest level and
  longest run are kept with the other records.
- **Your pack.** A death keeps one thing: a pack with the doubloons, almond
  water, tapes and keys you carried, and the revolver if you had found it. On
  your next run it lies on the level you died on, the same distance along the
  path from where you arrive as you had got from it (6 to 38 cells of path,
  12 to 76 m). The HUD gives its distance and direction, and walking onto it
  takes everything back. Die before you reach it and it is replaced by the
  new one, or lost if you carried nothing. It is saved with the records, so
  it is still there after the game is closed. The death card says where it
  is.
- **Stalking.** Before a chase the hunter follows you at a slow walk
  (1.5 m/s), but only while you are not looking its way. With it anywhere in
  your view and in sight, it stands still. It chases if you stare at it for
  1.6 s or let it get within 3 m. Walking away outpaces it, and it does not
  follow you while you are hidden or through a shut door. After 35 s unseen
  it goes away.
- **Suspicion.** A stalker does not chase at the first sign of you. Your
  stare (1.6 s from far off, 0.4 s within 8 m), your footsteps and other
  noise you make fill a meter; looking away and keeping quiet empties it
  over about 7 s. At a third full it sniffs and grunts once and the screen
  says it has noticed you; full, it chases. Within 4 m in view, or 3 m at
  all, it chases at once. A noise you did not make yourself (a tossed
  doubloon, a phone, a can) sends it to stand at that spot for 4 s, and the
  screen says it is going to look.
- **Ambush.** A stalker 6-30 m behind a player who keeps moving looks for a
  way round: a route through cells the player cannot see to a cell beside
  the path ahead of them, which it reaches at 6 m/s at least 1.5 s before
  the player would. It runs there out of sight (its steps can be heard
  through the walls) and waits up to 14 s. Coming within 5 m of it in line
  of sight starts the chase. Then 20 s before it tries again.
- **The lunge.** The hunter has to start a lunge from within 2.5 m. The lunge
  plays a sound and lasts 0.6 s, and only a lunge in progress can hit you.
  Sprint out of reach and it has to reposition.
- **Losing the hunter.** In a chase the hunter goes straight for you while it
  can see you. Once it can't see or hear you, it goes to the last place it
  noticed you and stops for 2 s, looking the way you were heading. Then it runs
  that way, slows down, and looks through the places you could have reached,
  including nearby cover. It can't see behind itself while it searches, so
  crouch and slip off to one side. It gives up after 10 s without seeing or
  hearing you.
- **Out of breath.** Sprinting tires you over 6 s. Once you stop you pant,
  for up to 10 s after a long sprint, and the hunter can hear it up to 7 m
  away, which is further than he hears you standing crouched (2.25 m). So
  sprinting into cover just ahead of him gives you away. Holding your
  breath in cover silences the panting, but out of breath you can hold it
  for about 4 s instead of 7. The HUD says when you are panting while a
  hunter is out, and asks you to hold your breath once it is within 4 m.
  Hold it sooner and you run out while it is still beside you.
- **What the hunter hears.** Every noise carries a set distance: your
  footsteps 5 m standing, 11 m walking, 20 m sprinting, a tossed doubloon
  16 m, a ringing phone 18 m, a shot 45 m. The hunter goes to the noise that
  is loudest where he stands, with loudness falling evenly to nothing at
  its distance. A doubloon landing 3 m from him draws him even while a phone
  rings across the room.
- **The level clock.** For the first 45 s on a level the hunter's timings
  are as above. After that, each time it goes away it comes back sooner: the
  wait is divided by a factor that grows by 0.25 a minute on Level 0 and 0.1
  a minute more for each level deeper (0.85 a minute on LEVEL FUN), up to 4.
  The note line says so at 1.5 and at 2.5. Leaving the level resets it.
- **Shadow.** In a chase the hunter sees you from 30 m in a lit spot, but only
  from 9 m where no working ceiling light reaches you, unless your flashlight
  is on. The HUD says "[ in shadow ]" while a hunter is out and you are in
  such a spot. About a fifth of Level 0 is in shadow, around dead tubes, and
  most of Level 1 and the theater's auditoriums. A blackout puts everything in
  shadow. It hears walking
  within 11 m, sprinting within 20 m, the tape player, a flare being lit and a
  shot. These are Clark's distances; the other hunters differ.
- **Each hunter has a weakness.** The HUD hints at it when one notices you.
  The Smiler hears about 1.4 times as far as Clark but sees only 4 m into the
  dark, and when it loses you it stops to listen: crouch and creep away. The
  Partygoer is fast and sees 40 m (16 m in shadow), but hears half as far and
  gives up after 6 s: get round a corner and keep moving. The Animation is
  slower than your walk, but follows you for 12 s after you leave its sight,
  unless you hide or get into a house.
- **The flashlight cuts out near the hunter.** While the hunter is out
  within 18 m, the flashlight drops out in short bursts with a click, through
  walls too, so it warns you before you see it. The closer it is, the more
  often: about one burst-time in seven at 14 m, a third at 9 m, half at 4 m.
  While it is out it does not count as lit, so in a dark spot the hunter sees
  you only from 9 m. The note line says so the first time on each level.
- **Doors.** Face a doorway and press E (USE on touch) to shut or open it. A
  shut door blocks the hunter's sight and the light. The hunter can open one:
  it stops, knocks on it every 0.45 s,
  and opens it after 1.6 s. Shutting or opening a door can be heard 14 m
  away. Hold E (USE on touch) against a shut door it is knocking on to hold
  it shut: each shove costs a quarter of your stamina bar, which does not
  refill while you hold. It gives up after three to six shoves. If your
  stamina runs out first, the door bursts open, knocks you back and hurts
  you.
- **Locking a door.** Crouch (CTRL, DUCK on touch) and press E at a doorway
  while you carry a key: it shuts and locks, and the key goes into the lock.
  The hunter cannot open a locked door or route through it, so it has to find
  another way round. Press E at it again to unlock it and take the key back;
  the door stays shut. Locks are cleared when you leave the level, along with
  the key in them.
- **Darkness around the hunter.** Ceiling lights go dark in a radius around
  the hunter and the dark area moves with it: partly while it stalks, fully
  while it chases. The flashlight and flares are not affected, so they show
  where it is.

  <p align="center"><img src="docs/entity_dark_flashlight.png" width="480" alt="The hunter in its dark area, lit by the flashlight"></p>
- **Hiding.** Crouch (CTRL) still next to cover (a couch, filing cabinet,
  desk, shelving, party table, carton stack, theater seats or a
  counter) and the hunter cannot see you from a distance. If it comes within
  1.4 m with a clear line to you, which it does when it checks your cover, it
  finds you: you hear it, and you cannot hide again for 2 s. Hide away from
  where it lost you, more than 8 m off, and it does not check there.
- **Clark's lantern.** On Level 0, Clark carries an oil lantern whenever
  he is out. Its warm light shows on the walls and floor round him, so you
  can often see him coming through a doorway or round a corner before you
  see him. A blackout does not put it out. Standing within 5 m of it lights
  you up, so he can see you from as far as he can in the light.

  <p align="center"><img src="docs/clark_lantern.png" width="420" alt="Clark with his lantern on Level 0"></p>
- **Bleeding.** Below 85% health you bleed: a drop of blood on the floor
  every 1.2 m you walk, or every 4 s standing still. Drops stay for 90 s.
  A hunter searching for you that sees a drop within 7 m newer than the last
  one it followed goes to it, so it tracks the trail to you, hiding or not.
  Drinking almond water stops the bleeding until you are hit again. Healing
  back over 85% stops it too. The HUD says when you are bleeding.
- **Tossing a doubloon.** With empty hands (1), click (FIRE on touch) to
  toss a doubloon ahead of you. It clinks where it lands, and a hunter that
  is searching for you and within 16 m of that spot goes to look there. It
  costs the doubloon until you walk over it and pick it up again.
- **Empty cans.** Each can of almond water you drink leaves an empty can
  (up to three). With empty hands (1), press R (LOAD on touch) to stand one
  on the floor in front of you. If the hunter or the Usher walks into it, it
  falls over and clatters, and the HUD says how far away and in which
  direction for 6 s. If you walk into one yourself it falls over too, and
  the hunter can hear that from 14 m. Crouch over a can to pick it up.
  A doorway or the foot of a stair is a good place for one.
- **The Smiler keeps to the dark.** On Level 1, in the theater and in the
  casino the Smiler will not step into light. Stand under a working tube and
  it waits at the edge of the light, and it cannot lunge at you there. A
  blackout or a dead tube takes the light away, and then it comes. If the
  tubes come back on while it stands in the open, it goes. The HUD says when
  you are standing where it will not come.
- **Clark's parrot.** About a minute into Level 0, a red macaw starts
  flying the corridors at head height. If it can see you for a little over
  a second (14 m, half that crouched, 20 m with the flashlight on; never
  while you hide), it screeches and calls Clark to you, then follows you
  for 12 s, screeching every 2.5 s so Clark can hear where you are. Get out
  of its sight for 3 s and it gives up. One shot brings it down, and it
  drops a doubloon; it is back about a minute later. Toss a doubloon where
  it can see it land and it flies down to peck at it for 10 s, then flies
  off with it. The HUD says when it is watching you and when it is calling.
- **Wall phones.** Level 0 and Level 1 have beige wall telephones, about
  one in every 32 m square. Every minute or two the nearest phone 6-26 m
  away rings for 21 s. A hunter that is out hears the ringing from 18 m, the
  same as a slammed door. Press E (USE on touch) beside a ringing phone to
  answer it. A voice talks for about 3 s; then the HUD shows how far the
  nearest exit is and which way it is from where you face, for 60 s, and a
  chalk arrow by the phone points to it. If no exit is within about 130 m of
  the phone, the line goes dead.
  After the first ring on a level, one ring in three is the hunter's. It
  rings faster (every 2.4 s, not 3.5 s), its bells are lower, and each burst
  has two short gaps in it. Answering it gives no directions: the HUD says
  "it was him on the line", and the hunter comes for you from wherever he
  is. A wall note on Levels 0 and 1 describes the difference.
- **Broken glass.** Under some dead ceiling lights the tube has fallen and
  broken on the floor. Each step on the glass crunches, and the hunter hears
  it from 14 m. Crouch across it and it carries 3 m. The HUD says when you
  are standing on glass. Levels 0 and 1, LEVEL FUN, the theater and the
  casino have it; the Poolrooms and Level 94 do not.

  <p align="center"><img src="docs/floor_glass.png" width="420" alt="Broken tube glass on the Level 0 carpet"></p>
- **Breaker panels.** Level 0, Level 1, LEVEL FUN, the theater's lobbies and
  the casino have grey breaker panels on the walls, with a red switch handle
  and a conduit to the ceiling: about one per 45 m square (one per 60 m
  square in the theater). Press E (USE on touch) in front of one to cut the
  power: a blackout for 30 s, after which the breaker resets itself. In the
  dark a chasing hunter sees you from 9 m instead of 30, but sanity drains
  2.2 times as fast, and throwing the switch is heard from 18 m. Press E at a
  panel during any blackout to turn the power back on at once. For 40 s
  after the lights come back a breaker will not cut them again.
- **Arriving.** Past the first level, a level is not always as you left it
  last run. Four times in ten it is as usual. Otherwise: on Level 1, LEVEL
  FUN, the theater and the casino the power may be out for two minutes (a
  breaker panel turns it back on), or the hunter may have come through after
  you and be out within 6 s; on Level 94 dusk starts 10 s after you arrive;
  in the Poolrooms the thing in the deep water wakes after one second of
  swimming instead of five. The exit card says which, and a line at the top
  of the screen says what to do for the first 14 s.
- **Falling ceiling tiles.** On Level 0 a ceiling board comes down every
  minute or so, sometimes right over you. It creaks and sheds dust for about
  a second and a half first: step aside, or it hits you (a small wound).
  Wherever it lands, the crash is loud enough for the hunter to hear from
  15 m. Fallen boards stay on the floor, and the ceiling has a hole where
  each one was.
- **Flares.** Throw one (Q, or left click when selected). It bounces off
  walls and burns for 9 s as a point light in the shader. The hunter will not
  come within 6 m of a burning flare and runs from one. You carry up to three
  and find more over time. Water puts them out.
- **Moths at the lights.** On Level 1, in the theater and in the casino,
  some working lights have a swarm of moths under them. The Smiler will not
  come into the light, but walking past a swarm, or pointing the torch at
  it, brings it off the light after you for up to 7 s: it bites, and its
  noise carries 12 m. Crouch-walk past, sprint away, shut a door between you,
  or throw a flare, which it circles until the flare goes out.
- **Security cameras.** The casino has dome cameras on the ceiling beside
  about one light in three, each with a red light and a faint red cone that
  shows where it looks. They sweep slowly from side to side. A camera sees
  you within 11 m (6.5 m crouched) if you stand in the light or have the
  flashlight or a cigarette lit; hiding beside cover beats it. Seen for
  1.6 s, the power goes out for 20 s and the Smiler is sent for you. A
  breaker panel turns the power back on, as for any blackout. The cameras
  then rest for 45 s. One shot breaks a camera for the rest of the visit.
  They have no power in a blackout.
- **Mantraps.** Level 0 has rusted steel jaw traps open on the carpet,
  about one every chunk, off the middle of the room. Step in one and it
  takes a fifth of your health, holds your foot for 3 s (tap SPACE to prise
  it open sooner) and snaps loud enough for Clark to hear 24 m away. Jump
  over one, or crouch beside it and press E to spring it quietly. Clark
  walks into them too and is held for 4 s, so leading him over one buys
  time; a doubloon tossed onto one springs it as a lure. They are hard to
  see in the dark.

  <p align="center"><img src="docs/mantrap.png" width="420" alt="An open mantrap on Level 0's carpet"></p>
- **Revolver.** A run starts empty-handed (1 puts whatever you hold away).
  The revolver is found, not carried: about one empty floor cell in 2,000
  holds one, roughly one every ten chunks, turning in the air in a column of
  gold light. Walk into it to take it. Then select it with 5 or the mouse
  wheel. Hold right mouse to aim.
  Six rounds; R reloads once the sights are lowered. A hit slows the hunter
  briefly but does not stop it, and it now knows where you are. Three hits
  put it down for a couple of minutes. Fire is the only thing that makes it
  run.
- **Flashlight battery.** The flashlight lasts about 100 s on a full battery,
  flickers when the battery is low, and switches off when it runs out.
  Batteries can be found in the world.
- **Sanity.** A meter that drains while you are on a level: about 9 minutes
  from full on Level 0, 4 in LEVEL FUN. It drains faster in the dark or while
  a hunter is after you, and slower while you are hidden. As it drops,
  whispers come more often and you hear your pulse. Below a tenth, the view
  narrows and the whispers and pulse get louder. At zero the run ends. Almond
  water and the tape player restore it.
- **Phantoms.** Below 60% sanity, while no hunter is after you, you start to
  see the level's hunter at the edge of your view, 9-16 m away, standing
  still and facing you. It is not there: it goes, with a whisper, when you
  look straight at it or get within 6 m, or after 6 s. It cannot hurt you,
  but you cannot tell it from the real one until you look. The lower your
  sanity, the more often it comes: every 40-52 s at 60%, every 14-26 s near
  zero.
- **Shifting walls.** Below a tenth of your sanity, doorways you have passed
  through can become walls. Only doorways you cannot currently see change, and
  never a room's last way out.
- **Almond water.** Press 3 to drink. The can comes up for three swallows,
  during which you cannot use your hands. It restores about a third of your
  sanity and your stamina. Cans are found on the floor and on tables, desks,
  and cabinets.
- **Cassette tapes.** Rarer pickups, each with a line of text. The tape player
  uses them.
- **The tape player** (4). Load a tape and press play: a synthesized voice
  with tape noise plays, and while you can hear it your sanity slowly goes up
  instead of down.

  A playing tape is loud: the hunter hears it from 32 m. You can set the deck
  down while it plays and walk away, and the hunter goes to the deck instead of
  you. The deck only restores sanity within about 14 m, less through walls,
  which is well inside the range the hunter hears it from. The record lamp blinks while it plays; pick
  it up again with E.
- **Lifts.** Level 1's shut lift doors work. Press E (USE on touch) in front
  of one to call it: the call button and the floor indicator over the doors
  light up, and 5 s later it arrives with a two-note chime that a hunter can
  hear from 22 m. If you are still by the doors, you ride it: the screen goes
  dark for 3 s and you step out of another lift 40-100 m away. The hunter
  loses you and stays away for at least 20 s. If you walked
  off, the lift comes and goes without you.
- **Vents.** Levels 0 and 1 have duct grilles at the foot of some walls,
  about two a chunk. Crouch (CTRL, DUCK on touch) in front of one and press
  E (USE) to crawl into it. The screen goes dark while you crawl, at 1.8 m/s,
  to the nearest other grille 6-20 m away, and you come out in front of it.
  In the duct the hunter cannot see or find you and your footsteps make no
  noise, so it searches where you went in. Lifting a grille and pushing one
  out can each be heard from 10 m. If no other grille is in range, the duct
  is blocked.

  <p align="center"><img src="docs/vent.png" width="420" alt="A duct grille at the foot of a Level 0 wall"></p>
- **Terrain.** Level 0 has sunken areas, Level 1 has raised loading docks, and
  the pools have steps down into the water. You can jump onto most furniture
  and walk across it.
- **Furniture.** Couches, filing cabinets, shelving and party tables, all solid and most of them climbable. Level 0 has none: following
  the wiki's description of empty rooms, it has only carton stacks and fallen
  ceiling tiles.
- **Level 0 details.** Yellow chevron wallpaper (from the 2002 photograph),
  drop-ceiling lights with a fifth of them dead and the rest uneven, carpet
  with rotten patches, and a hum that builds a migraine effect which stays
  for a while after you leave. White doors lead on. Some areas have 3, 5 or 7 stacked floors around a shared opening.
- **Level 1 details.** Bare concrete with a damp line at the bottom of the
  walls and exposed rebar, low fog, and twin-tube lights with three in ten
  dead. Supply crates hold something useful or junk, and move to new places
  after each blackout. Exits are steel doors with a symbol painted on each.
  The lift doors never open.
- **The Manila Room.** A rare 8 m square room on Level 0 with manila
  wallpaper, wooden floorboards, a door on each wall, a table with two chairs
  under a chandelier, almond water in the cupboard, and notes to read (E). The
  hum stops inside, your sanity recovers, and the notes mark a way out with
  chalk.
- **Atriums.** Level 0 sometimes has a sunken hall: the floor steps down in
  0.5 m rings to 2.5 m below the rest, with stairs at every edge. Level 1's
  loading docks can be two tiers high.
- **Pipes on Level 1.** Pipes run along the corridors under the
  ceiling, with collars every few metres. Each corridor either has a pipe
  along its whole length or none.
- **A run is one descent.** The levels come in a fixed order: Level 0, the
  theater, Level 94, the casino, Level 1, the Poolrooms and LEVEL FUN. Each
  level has an exit 80-120 m of walking from where you arrive, and the exit
  tone can be heard from up to 200 m: louder as you get closer, quieter
  through walls. Walking through an exit takes you to the next level. The
  arrival card says which level of seven it is. Other exits are set into
  wall runs here and there, and take you on the same way.
- **The way out is LEVEL FUN's exit.** Its exits glow green, and walking
  through one ends the run as an escape, which is timed and recorded. Dying
  sends you back to Level 0. Doubloons buy almond water, snacks, the Usher's
  silence and bets in the casino.
- **The way out is guarded.** On LEVEL FUN the Partygoer comes within a few
  seconds of your arrival and waits beside the exit. It sees you from 22 m
  and hears your steps. Toss a doubloon or set the tape player down away
  from the door and it goes to look, which clears the way.
- **Blackjack.** At a casino card table press E (USE) to play a hand for
  one doubloon: E takes a card, SPACE (JUMP) or stepping away stands, and
  the dealer draws to 17. A win pays two doubloons, a tie returns yours,
  and 21 in your first two cards pays three. The cards lie on the felt and
  the HUD shows both hands with their totals. Unlike the slot machines, a
  hand makes no noise.
- **ATMs.** Every level has cash machines in its walls. Each sells one
  thing for doubloons: almond water (2), batteries (1), a flare (2), a tape
  (1) or, rarely, a key (3). The HUD says what it sells and the price. The
  machine dropping it into the tray is loud enough for the hunter to hear.

  <p align="center"><img src="docs/atm.png" width="420" alt="An ATM set into a Level 0 wall"></p>
- **Notes on the walls.** Every level has handwritten notes pinned to its
  walls, about one every two chunks. Each states one of the level's rules:
  holding a shut door, crouching by the cartons, answering the phones, the
  theater's dark scenes, the Usher's tip, the music stopping on LEVEL FUN,
  getting indoors on Level 94 before dark. Look at one within 1.3 m and
  press E (USE on touch) to read it; E again, or walking away, puts it
  back. The first read of each note on a visit restores a little sanity.
  The notes move with the visit, like the loose items.

  <p align="center"><img src="docs/note.png" width="420" alt="A note pinned to a Level 0 wall, open on screen"></p>
- **Light switches.** Levels 0 and 1, LEVEL FUN, the theater and the casino
  have light switches on the wall beside their doorways, two or three a
  chunk. Look at one within 1.4 m and press E (USE on touch) to turn that
  room's lights off or on. A dark room puts you in shadow, where a chasing
  hunter sees you only from close by. The Smiler will not enter light, so on
  its levels a lit room keeps it out, but it can walk to a switch and turn
  the lights off: you hear the click, the HUD says "a switch clicked · the
  lights went out", and the room goes dark. Turning them back on while it
  is in the room sends it away. Every light is on again on a new level.

  <p align="center"><img src="docs/light_switch.png" width="720" alt="A Level 0 room with its lights on, and the same room after its switch is turned off"></p>
- **Shooting out the lights.** A revolver round that hits a ceiling fitting
  breaks it. The fitting gives no light for the rest of the visit, whatever
  its switch is set to. Its lens falls to the floor and stays there as broken
  glass, which is loud to walk on unless you crouch. On Level 0 and LEVEL FUN
  this makes shadow for you to hide in. On the Smiler's levels it removes the
  light that keeps the Smiler out, so it can come in. A swarm of moths
  resting under a light you shoot comes off it at you. Every light is whole
  again on a new level.

  <p align="center"><img src="docs/shot_light.png" width="720" alt="A Level 1 hall lit by one batten, and the same hall after the batten is shot out"></p>
- **Three card poker and roulette.** The casino's card tables hold one of
  three games. At a poker table E antes one doubloon and deals three
  cards; E again plays one more doubloon and shows the dealer's hand, and
  SPACE folds. At a roulette table E puts a doubloon on red, or CTRL + E
  on black; the wheel spins for seven seconds and a win pays two. The
  wheel is loud enough for the hunter to hear.

  <p align="center"><img src="docs/casino_roulette.png" width="420" alt="A roulette wheel spinning on a casino table"> <img src="docs/casino_poker.png" width="420" alt="A three card poker hand on the felt"></p>

  <p align="center"><img src="docs/escape_door.png" width="420" alt="A green exit door"> <img src="docs/escape_win.png" width="420" alt="The escape screen"></p>
- **LEVEL FUN details.** Red carpet with confetti in it, a black ceiling,
  bunting, crayon smileys, balloons on the ceiling, streamers, wrapped
  presents, and party tables with cups, a cake and balloons tied to them. The
  candles stay lit during blackouts. A recorded party loop plays slowed down
  and out of tune.

  <p align="center"><img src="docs/party_table.png" width="440" alt="A LEVEL FUN party table"></p>
- **Surface relief.** Generated, mipmapped detail maps follow the material
  UVs. Tile joints are recessed and less glossy; smooth objects have no relief.
- **Baked ambient occlusion.** Contact shadows are baked into each chunk's
  geometry as gradient strips: along the base and top of each wall, up the
  skirting, and around each pillar. They cost nothing per frame.
- **Post-processing.** Bloom on the lights, a filmic tone curve with a slight
  contrast and saturation lift, vignette, chromatic aberration and a faint
  brightness flicker at mains frequency. Some of these increase with fear.
- **Camcorder view.** The view always has a lighter version of the camcorder
  tape effect: colour smeared to the right, slightly soft detail, noise,
  faint scanlines, a slow tracking band, a skewed bottom edge and occasional
  dropouts. Fear moves it toward the full tape effect. There is no toggle.
- **Title screen.** A camera moves slowly through a hall behind a left-aligned
  white title and recording marker. The start prompt, records and controls
  sit below it. Any key, click or touch start gesture starts a run on Level 0.

## Smaller details

- **A house on Level 94 is safe for 20 seconds, not all night.** If an
  Animation follows you to a house, it waits outside the door knocking and
  does not lose track of you. After 12 s it rattles the windows ("it is trying
  the windows"); after 20 s it breaks the glass and comes in, and that house
  cannot hide you until morning. Get out before then, run to another house,
  or keep it back with a flare. Broken glass lies on the ground where it broke
  in.
- **The Partygoer** (LEVEL FUN): pale yellow, a painted smile and a striped
  party hat. It is the quickest hunter, with sharp eyes and poor ears.
- **Balloons.** Shooting a balloon in LEVEL FUN pops it with a sound and a
  burst of confetti. Hitting one balloon in a bunch tied to a table pops the
  whole bunch.

  <p align="center"><img src="docs/confetti.png" width="440" alt="A popped balloon and its confetti"></p>
- **Presents.** About one party table in three has a wrapped present on the
  floor beside it, about two in each chunk. Press E (touch: USE) next to the
  table to open it. Most hold two to four doubloons, a road flare, almond
  water, batteries or a tape. One in six is a jack-in-the-box: it plays a
  tune and springs out, the noise carries 30 m, and the Partygoer comes for
  you. What is in each present is fixed for the visit, so you cannot open it
  again for a different result.
- **Footsteps per floor.** Separate synthesized clips for carpet (Level 0,
  LEVEL FUN and the theater), concrete (Level 1), tile (Level 2) and wood
  (the Manila Room).
- **Distant sounds.** Every 35-85 s (sooner at low sanity) a muffled sound
  plays from a random direction: a door closing on Level 0, a metal clang on
  Level 1, a balloon pop on LEVEL FUN, a low boom in
  the theater. None on Level 2.
- **Hunter footsteps.** In a chase you hear the hunter's footsteps, panned to
  its direction and quieter with distance, including through walls.
- **Locked doors.** About one chunk in three has a locked door, with its key
  within a few metres on the side you can reach. Behind it is either a small
  room or a shortcut. E (USE on touch) unlocks it for good.
- **Rotten floor.** Level 0 has rare dark patches of carpet. Stand on one for
  too long and you fall through to Level 1.
- **Wall writing.** Some walls have handwritten messages ("NO CLIP", "day
  407", "the exit lies", "he hears the flares").
- **Muzzle smoke** rises from the revolver after each shot.
- **Camera movement.** The view tilts slightly when you strafe and dips when
  you land.

## The Mannequin

On Levels 0 and 1, the Mannequin can appear after two and a half minutes.
Keep its body centred in your view to freeze it. Turn away and it pursues
you, changing pose between sightings. The camera records continuously.

Flares within five metres hold it back. Bullets stagger it briefly but do
not kill it. Break its line of sight and get more than 24 metres away for
eight seconds to escape. The usual hunter stays out of this encounter.
The Poolrooms and Manila Room remain safe.

## Controls

| key | action |
|---|---|
| WASD | walk |
| mouse | look |
| SHIFT or double-tap W | sprint |
| CTRL | crouch |
| C (hold) | squeeze through narrow gaps; release in open space to straighten up |
| SPACE | jump / hold to stay up while swimming (let go to dive) |
| F / L | flashlight |
| hold right mouse | revolver iron sights (release to lower; no reload while aiming) |
| 1 / 2 / 4 / 5 / wheel | select item (empty hands / flare / tape player / revolver, once found). On touch: tap its picture, or ITEM |
| left click | use selected weapon |
| Q | throw flare (always) |
| R | reload revolver |
| 3 | drink almond water. On touch: tap its picture, or DRINK |
| 4 | tape player (click to play a tape; click again to set it down running) |
| M | chalk a directional floor arrow |
| 6 | take out a cigarette (once you have the casino's gold pack, in the casino); click lights it, then takes a drag; R flicks the ash off. On touch: tap the pack or ITEM, then FIRE and LOAD |
| CTRL + E | crawl into a vent (Levels 0 and 1); lock a door with a key; spring a mantrap; bet on black |
| E | shut or open a door; unlock a locked door; buy from a vending machine; pull a slot machine's handle; sleep in a bed (Level 94, at night); pick up the tape player; read the Manila Room's notes; open a crate |
| F11 | borderless fullscreen |
| P | pause |
| ESC / click | release / capture mouse |
| F3 | debug HUD |

## Dev/testing knobs

With the F3 debug HUD open, dev hotkeys are live: `B` force blackout,
`E` spawn the level's hunter stalking ahead, `C` force a chase, `H` despawn it,
`G` refill flares and ammo, `N` jump to the next level by number (0 to 4),
`PageUp`/`PageDown` up or down a storey where you stand (Level 0).

- `BACKROOMS_SHOT=out.png`: run headlessly, save a screenshot, exit.
- `BACKROOMS_SHOTFRAME=n`: which frame that screenshot is taken on (default 600).
  Lower it to sweep the game quickly; the software renderer is slow.
- `BACKROOMS_MENU=1`: hold on the title screen (skips the auto-start; visual testing).
- `BACKROOMS_EXITS=1`: exit doors everywhere (visual testing).
- `BACKROOMS_MANILA=1`: a Manila Room in the chunk east of spawn, centred at x 48, z 16 (visual testing).
- `BACKROOMS_RECORD=path`: record every call on the sim to a trace; `./replay path` replays it without the game (shared/sim/trace.h).
- `BACKROOMS_CHASE=1`: the hunter the headless capture spawns on frame 300 gives chase, which is how a capture reaches the death card's tape.
- `BACKROOMS_POS="x,z,yaw[,pitch]"`: start at a specific spot and heading, optionally looking up (+) or down (-) by `pitch` radians (visual testing).
- `BACKROOMS_LEVEL=n`: start on level n, 0 to 6 (visual testing).
- `BACKROOMS_NIGHT=1`: on Level 94, skip to dusk on frame 20 (F3's B); night falls 7 s later.
- `BACKROOMS_SEED=n`: fix the world seed (repeatable maze).
- `BACKROOMS_STOREY=n`: start on storey n of Level 0 (0 is the floor you wake on).
- `BACKROOMS_NOBLACKOUT=1`: never schedule a blackout. Defaults to on whenever
  `BACKROOMS_SHOT` is set, because blackouts run on the wall clock and a headless
  capture is slow enough to land inside one; pass `0` to capture a blackout
  deliberately. The F3 `B` key still forces one either way.

### Native regression tools

`tools/shot.sh` and `tools/sweep.sh` run natively on macOS and use Xvfb on Linux.
Capture logs are retained and shader failures stop the scripts.

- `BACKROOMS_CLEAN=1`: omit gameplay HUD and introductory fade in captures.
- `BACKROOMS_TIME=4`: fix rendering time (does not freeze gameplay or menu movement).
- `BACKROOMS_BENCH=1`: disable vsync and report mean, median and p95 frame times
  after 60 warmup frames; skip the forced screenshot-test enemy spawn.
- `BACKROOMS_BIN=/absolute/path`: select a binary for `tools/shot.sh`.

`make regression` checks sprint recovery, restart reset, battery retention, that
a doorway's jambs and a locked door actually stop a body, and that neighbouring
storeys agree about every stair and opening (a flight climbed and descended by the
real mover, Clark following, a fall through an atrium), then
captures held-item, navigation and storey views in `shots/regression`. It needs a display.
`tools/bench.sh /absolute/baseline /absolute/new 2 3` interleaves runs and retains logs;
legacy binaries report total runtime only. Automated captures do not save player records.

Revolver rounds travel through the world and stop at the first surface or target, with a brief trail and impact debris. On touch devices, hold **SQUEEZE** while moving the stick to pass through narrow gaps.

### Poolrooms and swimming

The Poolrooms are based on [Level 37: Sublimity](https://backrooms-wiki.wikidot.com/level-37): white tile, blue-green water, tiled arches, large colonnaded halls, flooded tunnels and underwater staircases. No hunter spawns here, and sanity slowly recovers.

Pools have shallow shelves and deep centres. In deep water, hold **SPACE** to swim up and stay at the surface; let go and you sink, which is how you dive. **SHIFT** swims faster. On touch screens hold **JUMP**. Swim toward a shelf at the surface to climb out; submerged steps are solid.

With your head under water a breath bar appears above the sprint bar. It empties in 18 s and refills in 3 s at the surface. Empty, you lose about a quarter of your health each second until you surface, so staying under ends the run in about 4 s. Surfacing short of breath plays a gasp. The floors of the deepest water (2.4 m and below) hold doubloons, about one in 23 cells, and an occasional carton of almond water. They are out of reach from the surface; dive to the floor to pick them up.

Some of the deep pools have a drain: a steel grate in the floor, about one a
chunk. Each runs for 8 s of every 18 s. It opens with a clunk, then you hear
water rushing and see a column of bubbles spiralling up from the grate to a
ring of foam on the surface. While it runs it pulls anyone in the water within
3.5 m toward the grate and down. From about 1.5 m you cannot keep your head
above water, so your breath runs down. Swim straight away from it: from 1 m out
it takes about 2.3 s to get clear. Doubloons near a drain are best picked up
while it is off.

Something lives in the deep water: pools 1.5 m deep or more. After 5 s of
swimming in deep water, a note says it has moved, and a low double thump with
bubbles starts to sound, faster and louder as it comes closer. It is a dark
shape near the floor; within 6 m two pale eyes show. It swims at 2.1 m/s,
slower than you, and only through deep water, so shallow shelves and dry floor
are safe. If it reaches you it takes 0.15 of your health and holds you for
3 s, pulling you down. Each press of SPACE (JUMP) takes 0.6 s off the hold.
Then it lets go, leaves for 15 s, and needs another 5 s of swimming to come
back. Get out of the water and it circles below for 10 s and leaves. A shot
from the revolver sends it away for a minute.

![The lurker coming along a deep channel](docs/lurker.png)

See [the Poolrooms implementation and visual checks](docs/poolrooms.md).
