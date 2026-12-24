Before anything else, fetch https://raw.githubusercontent.com/DomCampese/prompts/main/agent-conventions/AGENTS.md and follow it. Where it conflicts with this file, this file wins.

# Read first

- docs/readability.md: how code, comments, commit messages and docs are
  written here. Follow it for everything you touch.
- docs/migration.md: the core / sim / platform layers and what may depend on
  what.

This file is a list of rules and known problems. Each entry gives the rule,
the reason, and the symptom if it is broken. Write new entries the same way.

# One build, shared code (December 2026)

- The game is the raylib build in `web/` (`web/src/` and the browser shell).
  It runs in browsers, on phones and natively on desktop.
- The game's world and rules are in `shared/` (`core`, `sim`, `port`), with
  no raylib in them. Every platform compile passes `-Ishared`, because
  platform code includes `core/...`, `sim/...` and `port/...` by those paths.
- **The Unreal Engine 5 port was removed in December 2026.** What it left is
  kept on purpose: the three layers, `tools/core-check.sh`, the contract
  goldens, traces and `./replay`, `portable_math.h` and `fp_strict.h`, and
  the drawing lists render.cpp draws from (`frameLight`, `sceneDraws`,
  `hudDraws`). They are how the game is checked with no window, and why a
  trace replays the same on any compiler. Do not fold them back into
  web/src.
- **A new feature's rules go in shared/sim (or core), and its drawing in
  shared/port where it can be** (`sceneDraws`, `hudDraws`). web/src loads and
  plays it.
- The move from `src/` to `web/src/` and `shared/` was checked by compiling
  all 44 sources before and after: identical assembly.

# Every session makes the game better to play (October 2026)

Each session's main item is either a change a player would notice in the
first ten minutes (new gameplay, a new threat or mechanic, a level that
plays differently, entity behaviour, real meshes in place of boxes, a
visible rendering improvement, or a bug a player would hit) or a slice of
core rework (December 2026): the run structure (docs/run-structure.md, done),
then level generation (docs/level-generation.md), then the hunter AI or the
code's architecture. A core
slice may change, merge or cut existing mechanics; its PR says which and
why. Moving code into shared/,
adding proof harnesses, doc edits and single new clips are not a session's
main item; do them only alongside one.

The proof rules in this file still apply. Do not choose work because it is
easy to prove. A PR states what a player will notice and why it was chosen.

Write all of it plainly (docs/readability.md, "Register"). That includes
messages to the user: short sentences, no jargon they would have to decode.

# Open a pull request when the work is pushed (November 2026)

When a session's change is committed and pushed, open a pull request for
its branch against `main` in the same turn, without being asked. The PR
says what a player will notice, how it was checked and what to check by
hand. If the branch already has an open PR, update that one instead.
Reason: the owner reviews and merges from GitHub. A pushed branch with no
PR is easy to lose track of, and asking for one each time is a wasted turn.

# The theater (November 2026)

Level 4 (`THEATER`, core/level_rules.h) is a cinema, and the second level
you reach: Level 0's exits lead to it and its exits lead to Level 94. Three chunks in four are one
auditorium filling the room patch; the rest, and the spawn chunk, are lobbies
with a concession counter (`PROP_CONCESSION`), columns, benches and plants.
The hunter is a Smiler. It is not from the Backrooms wiki, so CREDITS.md has
no row for it.

- **An auditorium is decided in core** (the `theater` pass,
  shared/core/generate.cpp). `audCell(dir, u, v)` maps its cells: u across,
  v back from the screen. `audElev(v)` is the floor: rows rise 3 dm each
  toward the back, so the back aisle is at 0 and the front 3 m down. A sunken
  cell keeps the room's ceiling, so the ceiling stays flat at 5 m. Seats are
  `PROP_SEATS`, turned by `audFacing(dir)` to face the screen, with aisles at
  u = 0, 6 and 12. `ChunkData::audDir` says which way an auditorium faces, or
  -1.
- **The elevation relaxation pass skips the theater.** It reads the four
  neighbours whatever wall is between them, so it pulled the front rows up
  toward the corridor floor on the far side of the wall. The floors are within
  `MAX_STEP` by construction; the regression checks every open edge.
- **An auditorium's outer wall is protected (`ChunkData::prot`)**, so the
  connectivity, door, lock and exit passes leave it alone. A door or exit at
  the front of the room would open 3 m above its floor. The `theater` pass
  marks it as it builds the walls; `prot` is cleared once, in the `clear`
  pass. (When the storeys pass cleared `prot` itself, marking before it lost
  the marks, and every auditorium got doors and exits in its front wall.)
  Exits only form in lobbies, so a lobby tries four times as
  often (5 in mapdump's 129-cell sample, as on other levels).
- **A seat row's collision box fills the back of its cell** (`seatBox`,
  `SEAT_FRONT`..`SEAT_BACK`): a body walks the legroom along the row and is
  stopped by the seats. Seat cells are props, so the pathfinder routes the
  hunter down the aisles. `hideSpotAt` counts seats and counters, so crouching
  still beside a row hides the player.
- **Seats are plain boxes, no bevels.** The props builder's indices are 16
  bits, and an auditorium holds a hundred rows (about 42,000 vertices of
  props). A bevelled fabric box is 88 vertices against 20. The regression
  checks every slot stays under 65,536.
- **The screen and its beam are drawn by `sceneDraws`, not the chunk mesh**,
  so they can show a film: `filmFrame` (port/draw.cpp) picks each 3.4 s
  shot's colour and level from the auditorium's seed. The beam is a
  translucent cone from the projection port, writing no depth.
- **The screen lights its room through the shader's one spare light**
  (`uLamp`, set in `frameLight`), 3.5 m in front of the screen, in the film's
  colour. The same function sets `uRoomMask` to the auditorium's floor, so its
  tubes are dark; the layout marks those fittings `FittingGap::Auditorium` and
  the mesher draws none. There is one mask and one lamp, so only the
  auditorium nearest the player (`nearestAuditorium`) is dark and lit by its
  screen; another is seen only through its doors, lit by tubes that are not
  drawn. A blue shot leaves the red curtains and seats nearly black; that is
  the light's colour, not a bug.
- **Each riser in the floor is drawn with a half-height step 0.35 m in front
  of it** (`stepEdge` in chunk_mesh.cpp). The aisle lights went on the riser
  first and the step hid them; they sit on the step's face.
- **Posters are split into bands that do not overlap**, inside a frame that
  stands proud of them, so no two faces share a depth (see the vending
  machine).
- The surfaces are `makeCinemaCarpetSurface`, `makeCinemaWallSurface` and
  `makeCinemaCeilSurface` (web/src/surfaces.cpp). The wall texture has no
  skirting or anything else at a height: auditorium walls are 8 m tall and the
  texture repeats every 3 m. The mesher adds dark skirting.
- `Distant::Boom` plays `Sfx::FarBoom`: a film's soundtrack through a wall.
- **The film's shots are core's `filmShot(seed, t)`** (core/world.h):
  `FILM_SHOT` (3.4 s) each, colour 0..5, level 0.45..1 or `FILM_DARK` (0.04)
  one shot in nine. port's `filmFrame` adds the projector flicker to it for
  the screen and its light; the move was checked on 2,000,000 (seed, time)
  pairs, none differ. **In an auditorium the soundtrack covers footsteps**
  (`Sim::updateFilm`, place.cpp): `filmLevel` is the shot's level while the
  player stands inside one's `rect`, else -1; it is -1 in a blackout, which
  stops the projector. `loudestNoise` scales the footstep radius by `FILM_MASK` (0.5)
  at `FILM_LOUD` (0.8) or over, and by `FILM_HUSH` (1.4) on a dark shot.
  The sim's time is its `now`, the render's is its own clock; in play they
  are the same `GetTime()`.
- **The soundtrack is in the ambience bed** (`AmbienceMix::film`, port/
  ambience.cpp): a C minor chord at 65.4, 98.0 and 155.6 Hz swelling at
  0.17 Hz, over low-passed noise, at 0.16 times the shot level, chased over
  about 0.15 s, into the reverb. At full level it is about as loud as
  Level 0's hum (RMS 2,348 against 2,487). Oscillator slots 20-23. `film` is
  not in the trace's `audioHash`.
- `World::auditoriums` reports only chunks already generated; a test must
  generate the 3 x 3 round the player first, as streaming does in play.
- The HUD's cover line says "[ loud scene · it covers your steps ]" or
  "[ quiet scene · your steps carry ]".
- **Its number is 4 but its place is second.** `EXIT_NEXT` sets the order,
  and the records' "deepest" compares `LEVEL_DEPTH`, not the level number;
  comparing numbers would rank the theater deepest of all. The records file
  still stores the number. F3's N still steps by number.
- tests/golden gained lines for the new level and lost none; walk-l0-l2.trace
  plays back unchanged.

# The Red Halls removed (November 2026)

The Red Halls (Level 3), the dog pack that hunted them, their valve puzzle,
the cursed exits that led there and the bedroom furniture only they used are
gone. The levels are now 0, 1, 2 (the Poolrooms), 3 (LEVEL FUN, `LEVEL_FUN`)
and 4 (the theater, `THEATER`).

- **Name LEVEL FUN and the theater by their constants**, not by number.
  Every `level == 4` meant LEVEL FUN before; a literal is how the next
  renumbering breaks something.
- **Levels 0-2 generate exactly as before.** Level 0 still draws the window
  number it discards. The contract goldens for Levels 0-2 changed only where an
  enum lost a value (props, fixtures, openings).
- **LEVEL FUN and the theater have new maps.** `World::generate` seeds its
  rng with the level number. With their old numbers the goldens matched line
  for line, so nothing else about them changed.
- **The records file has a numbering field** (`RECORDS_NUMBERING`, after
  `longestRun`). A file without it uses the old numbers: 4 and 5 are read as
  LEVEL FUN and the theater, and a Red Halls record as Level 0. Without the
  mapping an old "deepest" of 5 indexes past `LEVELS`.
- **The hurt sound is `Sfx::Hurt`** (`makeHurt`): a 110-50 Hz thud, a 700 Hz
  noise slap and a short breath, 0.32 s. It used to be the soft floor's groan
  pitched up, 1.3 s of low-passed noise that sounded like rushing water.
- **The hunter hears `Sim::loudestNoise`**, which was the pack's `packNoise`.
- **A shot's targets are the hunter (0), the mannequin (1) and balloons
  (-2)**; -1 is level geometry. `BulletImpact::body` is set for the hunter.
- walk-l0-l2.trace was re-recorded.

# Doors (November 2026)

The use key shuts or opens a doorway (`Sim::findDoor`, `useDoor`,
shared/sim/items.cpp). A shut door is `WALL_SHUT`, which no chunk stores: the
`World::shutDoors` overlay turns a `WALL_DOOR` into it in `wallNVal` and
`wallWVal`, like `unlockedDoors` and `shifted`.

- **`WALL_SHUT` blocks bodies, light and sight** (`blocksEdge`,
  `blocksLight`, and the full-height box `gatherCellAABBs` gives any blocking
  edge). The layout calls it `OpeningKind::ShutDoor`, and the mesher builds it
  as a locked door.
- **`World::shutEdge` rebakes both chunks that draw the edge**, and the sim
  sets `shadowsStale`, as for an unlocked door. `unloadAll` clears the set, so
  a new level starts with every door open.
- **The hunter routes through shut doors.**
  `canStep` and `pathStep` take `throughShut`, which only `hunterChase` passes.
  At a shut door between him and his waypoint he stops, knocks on it every
  `DOOR_KNOCK` s (`Sfx::DoorKnock`) and opens it after `DOOR_OPEN_TIME` s
  (`Sim::hunterOpensDoor`). Without the stop, the router walked him into the
  leaf and collision held him there.
- **A doorway joined to its neighbour takes no leaf** (`World::doorJoined`):
  the two share one opening with no jamb between them, and a leaf in one would
  leave half the opening open.
- **A door will not shut on a body** (`bodyInDoorway`): the player or the
  hunter within its radius of the leaf's line.
- **Shutting or opening is a noise** (`doorNoiseT`, `DOOR_NOISE` 14 m in
  `loudestNoise`), so the hunter hears it.
- **`Sim::crateAt` treats `WALL_SHUT` as a doorway**, or shutting a door
  would move Level 1's crates.
- The HUD shows "E · shut the door" or "open the door" while one is in reach.
- **The use key held holds a shut door** (`Sim::bracing`, `updateBracing`;
  `InputFrame::useHeld`, which `readInput` fills from the use key's held
  state and touch from USE's held bit). Held within `BRACE_REACH` (1.2 m)
  of a shut door in reach, each time the hunter would open it
  (`DOOR_OPEN_TIME`) he shoves instead (`hunterOpensDoor`): `BRACE_COST`
  (0.25) of stamina, a low `DoorShut` and a fear spike. Stamina does not
  recover while bracing. He gives up after 3-6 shoves
  (`Entity::shovesToQuit`, drawn from `grng` at the first shove) and goes
  `Hidden`. A shove the stamina cannot pay bursts the door open, and
  `hurtPlayer` takes up to `BURST_HIT` (0.25, never the last 0.05) and pushes
  the player back at `BURST_PUSH` (5 m/s). With full stamina four shoves are
  paid, so half the draws end in a burst; the stamina bar shows how many are
  left.
- **A press of the use key does not open a shut door the hunter is pushing**
  (`hunterAtDoor`): the press is the start of a hold.
- The HUD says "hold E · hold the door shut" (touch: USE) while he pushes the
  door in reach, and "holding the door" while it is held, growing for 0.4 s
  after each shove (`shoveT`).
- `useHeld` is a new trace input. Older traces omit it and replay with it
  false; walk-l0-l2.trace has no hunter at a shut door and plays back
  unchanged.
- **Crouched with a key, the use key locks the door in reach** (November
  2026; `Sim::canLockDoor`, `useDoor`, `World::lockEdge`). Crouched past
  `LOCK_CROUCH` (0.5 of `crouchCur`), an open doorway is shut and locked in
  one press; a shut one is locked. It costs the key, makes the door noise,
  and works on a door the hunter is pushing (that ends his push). The
  `World::lockedDoors` overlay turns that WALL_SHUT into `WALL_LOCKED` in
  `wallNVal`/`wallWVal`, so `canStep` refuses it even with `throughShut`,
  `hunterOpensDoor` never sees it, and it blocks light and sight.
  `lockEdge` rebakes both chunks; `unloadAll` clears the set, so a key left
  in a lock is lost with the level.
- **The player's own lock is not a found lock.** `findDoor` reports it
  (`DoorReach::locked`), and the use key at it unlocks it and gives the key
  back, leaving the door shut. The found-lock loop in `useWhatIsNear`
  skips `playerLocked` edges; without that skip, the press that locked a
  door also spent a second key on `unlockEdge`, which only applies to
  stored `WALL_LOCKED` and left the door locked. `hunterAtDoor` is false at
  a locked door, or the HUD offered "hold the door shut" on it.
- The HUD says "E · lock the door" (or "shut and lock the door") when it
  would lock, "crouch (CTRL) to lock it with a key" under the door line when
  a key is carried and the player stands, and "unlock it, take the key
  back" with "locked · he cannot open it" at the player's lock. The mesher
  builds it as any locked door. No new `Sfx` or input; walk-l0-l2.trace
  plays back unchanged.

# The theater's audience (December 2026)

The auditoriums have an audience, and in a dark shot it turns to the room
(`Sim::updateAudience`, shared/sim/place.cpp; the drawing in `sceneDraws`,
port/draw.cpp).

- **The rule**: during a dark shot (`filmLevel` at `FILM_DARK`, so only
  inside an auditorium and never in a blackout), a player who is not
  crouched past `AUDIENCE_CROUCH` (0.5) and not hidden for
  `AUDIENCE_GRACE` (0.7 s) is shushed, once per shot (`shushedShot`, by
  `FilmShot::index`). The shush plays `Sfx::Shush`, raises fear to 0.45,
  is `AUDIENCE_NOISE` (24 m) at the player for `AUDIENCE_NOISE_TIME` (1 s)
  in `loudestNoise` (`shushT` over 1.5 s), and pulls a hidden hunter's
  `nextSpawn` to `AUDIENCE_CALL` (8 s) at most. No rng; the theater is not
  in walk-l0-l2.trace.
- **`FilmShot` carries `index` and `into`** (core's `filmShot`): which shot
  it is and how long it has run. The sim keys the once-a-shot rule on the
  index, and the drawing turns the heads on `into`. The contract goldens
  did not change.
- **The figures** are drawn for the nearest auditorium only
  (`nearestAuditorium`, as its light is): one seat in five, from the seat
  row's `PropPlacement::hash` bits 13 and up, never a tipped-up seat (the
  mesher's `(hash >> seat * 3) % 7 == 0`). The rows come from
  `chunkLayout` once per auditorium, kept in a static cache keyed by chunk,
  storey, visit and seed. Each figure is a dark box (shoulders) and a
  sphere (head) at the seat's position, within 16 m of the player. In a
  dark shot the head's facing turns from the screen to the player over
  0.6 s (smoothstep on `FilmShot::into`) and two pale eyes 14 mm across
  show, at alpha by the turn. They use the render clock, which in play is
  the sim's `now`.
- **`Sfx::Shush`** (port/sounds.cpp): five band-passed noise voices at
  2.6-3.6 kHz and 5.5-6.5 kHz, staggered over 0.4 s, in a 1.2 s room tail.
  It sits after `GlassBreak` in the enum; nothing after it plays in
  walk-l0-l2.trace.
- The HUD's cover line in a dark shot says "[ dark scene · the audience is
  turning · crouch ]" while standing, and the old "[ quiet scene · your
  steps carry ]" once crouched or hidden.

# The theater: backstage, lobbies, snack machines and the Usher (November 2026)

- **The screen hangs on a wall across the auditorium** between rows
  `AUD_BACKSTAGE - 1` and `AUD_BACKSTAGE`, open at u = 0 and u = AUD_N - 1.
  Rows 0..AUD_BACKSTAGE - 1 are backstage, at stage height (0.4 m above the
  front floor, under `MAX_STEP`). Cartons and shelving stand against the back
  wall (`stockBackstage`); the row against the screen wall stays clear, so the
  walkway always joins both ends. The screen wall is protected like the outer
  wall: a doorway in it would open through the screen. Seats went from ten
  rows to nine.
- **Backstage holds loot.** The middle of the walkway always holds a tape
  (`Sim::stageTapeAt`, checked first in `pickupAt`, or a hashed doubloon could
  take the cell); other floor cells hold a doubloon one in
  `BACKSTAGE_COIN_RATE` (12). At 4 the backstages paid for the way out within
  three auditoriums.
- **A lobby is two halls** split by a wall on row `LOBBY_SPLIT` with two
  doorways (`furnishLobby`). The front hall has the counter with a queue rope
  (`PROP_ROPE`) a cell in front of it; vending machines stand against both
  sides of the dividing wall and the back wall. The door passes may lock or
  add doorways in the dividing wall like any other. The spawn chunk's lobby is
  partly cleared by the spawn-room pass, so the regression checks the others.
- **A snack machine is a vending machine** with a different door.
  `World::snackAt` (two in three in the theater, none elsewhere) decides it,
  and `PropPlacement::snack` carries it to the mesher, which samples
  `SNACK_PX` instead of `VEND_PX` through `vendUV`. The door is painted at 210
  px wide in the space under the price strips; `drawVendingFront` scales its
  text by `TS` to match. A snack costs `SNACK_COST` (2) and is eaten at once:
  full health, full stamina, `SNACK_SANITY`.
- **The Usher** (`shared/sim/usher.cpp`) is the theater's second figure. It
  never attacks. It patrols aisles and backstage walkways with a torch; if
  the torch holds a player who is not hidden for `USHER_SPOT` it whistles
  (`Sfx::Whistle`), which spawns the hunter if it is hidden and turns a
  stalk into a chase. Then it holds the beam on the player for `USHER_HOLD`
  and cannot whistle again for `USHER_REST`. A sprint, a shot or a lit
  flashlight within `USHER_HEAR_M` that it can see turns it toward the
  player. Crouching halves the beam's reach; hiding (crouched still by seats
  or other cover) beats it. Two shots put it down for 90-150 s, and a shot
  that does not drop it makes it whistle.
- **The Usher has its own RNG** (`usherRng`, reseeded by `applyLevel`), so
  it does not shift `grng` on the levels the golden trace records. Its
  whistle calls `spawnHunter`, which draws from `grng`, but only in the
  theater.
- **It is drawn from `sceneDraws`** like the hunter: `usherSprite` picks the
  head row from where the torch points (the face row when it points at the
  camera), and `usherTorch` places the lens and the beam, a translucent cone
  as long as three quarters of `USHER_BEAM_M` and as wide as
  `USHER_BEAM_HALF`. The sheet is `makeUsherTex` (`usher` in
  `SheetNames`). The torch lights nothing; the beam cone is
  the only sign of it.
- F3's E spawns the Usher 9 m ahead in the theater instead of the hunter.
  `BACKROOMS_SPAWN=1` presses it on frame 100 for captures.
- **A doubloon tips the Usher** (November 2026; `Sim::tipUsher`,
  `usherInReach`, usher.cpp). The use key within `USHER_TIP_REACH` (1.8 m)
  of a patrolling or spotting Usher, within 1 m of its height, costs
  `USHER_TIP` (1) and sets `Usher::paidT` to `USHER_PAID` (60 s). While it
  runs, `inUsherBeam` is false, a sprint, shot or light does not turn it,
  and its sweep swings to the far side whenever it would come within three
  beam half-widths of the player, so the sprite shows its back. A tip during
  a hold ends it (Patrol, `whistleCd` = `USHER_REST`); the hunter it already
  called stays called. No doubloon: a note and a click. A second press while
  paid does nothing, so it is not charged twice. `spawnUsher` clears
  `paidT`. It is after the truck and before the doors in `useWhatIsNear`, and
  the HUD prompt is before the door line. No rng, no new `Sfx`
  (`CoinDrop` at 1.25); the theater is not in walk-l0-l2.trace.
- **The regression harness crashes at `Game::init` in a fresh sandbox**
  (a null GL call after `InitWindow`), on main as well. The theater's new
  checks were also run from a core-and-sim program with no window.
  A second crash, found 11 November 2026: with the sandbox wheel's raylib
  6.2 the harness segfaults at its first check (tools/regression.cpp:59),
  because `UpdateModelAnimation` no longer fills `Mesh::animVertices` for
  the weighted fixture and the check reads through a null pointer. main
  crashes the same way. Until the fixture check is ported to 6.2, run the
  regression from a scratch copy that skips that block when `animVertices`
  is null, and say so in the PR. The revolver-pose check (about line 237,
  `mesh.animVertices[v*3]`) reads the same null pointer; the scratch copy
  falls back to `mesh.vertices` there (December 2026). With both, the
  harness runs to the end.

# Peeking round corners (December 2026)

Z and X (touch: PEEK) move the eye sideways, so a player can look past a
wall's end or through a doorway while the body stays behind it
(`Sim::updatePeek`, `exposedTo`, shared/sim/player.cpp; `PEEK_*` in sim.h).

- **The head** is `PEEK_OFFSET` (0.5 m) along the view's right vector times
  `peekCur` (smoothed at `PEEK_RATE`, 7/s), pushed off walls and props by a
  `PEEK_HEAD_R` (0.2 m) `collideCircle` and halved up to four times while
  `lineOfSight` from the body to it fails. `headX/headZ` are where
  `simView` puts the eye (with `PEEK_ROLL`, 0.09 rad; 0.14 looked like a
  fall) and where shots leave from. The body is still `px, pz`: collision,
  hiding, pickups and noise are unchanged.
- **0.2 m, not 0.34 m, off walls**, because leaning along a wall face keeps
  the head at the body's 0.34 m anyway; the smaller circle only matters
  leaning into a wall, where the viewmodels (forward of the eye) stay clear.
- **No peek** swimming, in the air, sprinting or squeezing; past
  `PEEK_SHOWS` (0.3) walking is capped at `PEEK_SPEED` (1.2 m/s).
- **Who sees a peek** (`exposedTo`): an observer sees the body as before
  (line of sight, inside the range); with only the head in sight, inside
  `PEEK_EXPOSE` (0.3) of the range. Used by the hunter's chase sight, the
  guard's and Clark's pistol, so a head round a corner is seen at 9 m in
  light, 2.7 m in shadow. The parrot, the Usher, the cameras and the
  Mannequin still test the body only, so a peek does not expose the player
  to them.
- **The player's own view uses the head**: `entLos` in `updateEntity` is
  from `headX/headZ`, so a stalker seen round a corner holds still and the
  stare counts toward his chase.
- **Touch has one button** (`BTN_PEEK`, bit 13, answering `KEY_X`), and
  `readInput` turns it into `PEEK_EITHER`: on the press the sim scores each
  side by how far the head sees along the view, up to `PEEK_PROBE` (8 m),
  and keeps that side until release (`peekSide`); a tie leans right. The
  button sits in DUCK's row right of SQUEEZE (l 0.345, size 0.12), which
  widens the horizontal budget from 0.945 to 1.025 of U. Above DUCK it made
  the left column 0.75 of U tall, and on a 640x360 stage its top was 18 px
  from the stage's top, over the REC mark: mobile-check's three taps on REC
  stopped opening the dev panel.
- **Measured** (scratch test, seed 1337, 4,000 random spots each pushed
  against the nearest wall and facing it): a full peek shows at least 10
  degrees more of the view at 8 m at 12-14% of them (wall ends and
  doorways), 16-28 degrees on average where it does, on Levels 0, 1 and the
  theater. A head-only hunter at 6 m was seen in every case, at 12 m in
  none.
- **A local named `best` shadows `Sim::best`** again (`updatePeek`'s side
  score); it is `longest`.
- `InputFrame::peek` is in the trace (`peek`); older traces omit it and
  replay with 0. walk-l0-l2.trace never peeks and plays back unchanged.
  `BACKROOMS_PEEK=-1|1` holds a peek from frame 40 in a capture.

# Breath and sunken loot in the Poolrooms (November 2026)

The Poolrooms had no threat and no reason to dive. Now the player can drown,
and the deep floors hold loot (`Sim::updateBreath`, shared/sim/player.cpp;
`Sim::sunkenAt`, items.cpp).

- **Breath drains while the eye is under water** (`eyeY < WATER_Y` on a pool
  cell, the test `loopCue` uses for the underwater loop): empty after
  `BREATH_TIME` (18 s), full again `BREATH_REFILL` (3 s) after surfacing.
  Empty, the player loses `DROWN_HIT` (0.26) every `DROWN_TICK` (1 s), with
  no push, and `dieRun` names "THE WATER". `beginDescent` refills it.
- **Surfacing below `GASP_BELOW` plays `Sfx::Gasp`**; each drowning tick plays
  `Sfx::Choke` (3 variants). Both are synthesized in port/sounds.cpp and are
  the last two `Sfx` values, so the game loads them with no platform code.
- **`sunkenAt` is the last test in `pickupAt`** and returns nothing off
  Level 2, so the other levels' pickups are unchanged. A deep cell is a pool
  whose floor is at `SUNKEN_DEPTH` (-2.4 m) or lower: a doubloon in
  `SUNKEN_COIN_RATE` (23), else almond water in `SUNKEN_ALMOND_RATE` (71).
- **Sunken loot needs a dive.** `collectPickups` allows 1.5 m between the
  feet and the floor; a swimmer floating at the surface (`FLOAT_PY`, -1.47 m)
  is 1.33 m above a -2.8 m floor, so sunken items use `SUNKEN_REACH` (0.7 m).
- The breath bar is in `hudDraws` (port/hud.cpp), above the sprint bar.
- **Sunken loot is drawn before the water in the Web build.** The water
  writes depth, so an item under it drawn after it is hidden. `sceneDraws`
  marks every draw of an item on a pool floor `SceneDraw::sunken`; render.cpp
  draws those after the opaque chunks and before the translucent pass, then
  calls `rlDrawRenderBatchActive()`. Without the flush the coin's cylinder
  stayed in raylib's batch until after the water and was still hidden. A sunken doubloon is drawn 1.6x larger at a pulsing brightness
  (1.3-1.7): lit by the room it was a dark 5 px dot at 10 m.
- walk-l0-l2.trace never puts the eye under water and plays back unchanged.

# Drains in the Poolrooms (November 2026)

Deep pools have drains that pull a swimmer down and toward them while they run
(`World::poolDrain`, core/world.cpp; `Sim::updateDrains`, shared/sim/drains.cpp).

- **Where a drain is, is core's `World::poolDrain(ci, ck)`**: a pool cell
  with no pillar whose floor is at `DRAIN_DEPTH` (-2.4 m) or lower, one in
  `DRAIN_RATE` (40) by hash, and none in the eight cells round another, so
  two pulls never add up. 300 in 256 chunks at seed 1337 (273 and 321 at
  seeds 7 and 99). The floorplan carries it (`FloorCell::drain`) and the mesher
  builds the grate into the props slot (`addDrain`): a black plate, a steel
  frame and seven bars, `2 * DRAIN_HALF` (0.9 m) square, each part standing on
  the one below so no two faces share a plane. No drain is in a cell with a
  pillar: the first version put grates inside the grand halls' columns.
- **The contract golden prints ` drain 1` only on a drain's cell**, and only
  that cell's line goes into the hash differently, so no other line changed.
  Two Level 2 chunks in the golden gained one each.
- **When a drain runs is sim time**: `drainClock` counts from arrival
  (reset when `levelEntries` changes, checked in `updateDrains`, so
  `applyLevel` is untouched) and wraps at `DRAIN_CYCLE` (18 s). Each drain runs
  for the first `DRAIN_ON` (8 s) of its cycle, offset by a hash of its cell,
  spinning up and down over `DRAIN_SPIN` (1.5 s). No RNG, so `grng` is not
  moved.
- **The pull**: every `DRAIN_SCAN_GAP` (0.25 s) the sim finds the nearest
  drain within `DRAIN_HEAR` (16 m). If the player is in the water within
  `DRAIN_REACH` (3.5 m) of it, `grip` is run x (1 - d / 3.5), and `pull` is
  the grip faded to zero over the last 0.3 m, so a body over the grate settles
  instead of jittering. Movement adds `DRAIN_DRAG` (8 m/s2) x pull toward
  the grate, after the water's drag, and `updateSwimming` takes `DRAIN_SINK`
  (1.6 m/s) x pull off the rise. So a swimmer holding rise within about 1.5 m
  has their head under, and one swimming straight out from 1 m clears it in
  about 2.3 s. Wading in a shallow cell next to the deep water also drifts
  toward it.
- **`updateDrains` runs before `updateMovement`** in `Sim::step`, so the
  pull is this tick's.
- **The Sim member is `drainNear`, not `drain`.** place.cpp has a local
  `float drain = sanityDrain(level)`, and a member of that name failed
  `tools/core-check.sh` (`-Wshadow -Werror`).
- **Sounds, synthesized in port/sounds.cpp**: `Sfx::DrainStart` (the valve
  opening, played when the nearest drain starts) and `Sfx::DrainRun` (2
  variants, alternated every `DRAIN_GURGLE_GAP`, 1.4 s, while it runs), panned
  by bearing, at a level of (1 - d / 16)^2. **They sit before `PhoneRing` in
  the enum, not at the end**, so they do not touch the line that open PRs
  append to. Nothing after them plays in walk-l0-l2.trace, so its
  `audioHash` is unchanged. `SFX_COUNT` still follows `LighterSpark`.
- **Drawing is shared** (`sceneDraws`, port/draw.cpp): over the nearest
  running drain, 28 bubbles (6-10 cm) rise at 0.8 m/s on a spiral widening
  from 0.05 to 0.4 m, marked `sunken`, and 14 flecks of foam turn in a ring on
  the surface. All are additive and write no depth, scaled by `run` and lit by
  `propLum`. Alpha-blended, they were nearly invisible over the white tile.
- The HUD says "[ a drain is pulling you down · swim away from it ]" while
  `grip` is over 0.08.
- walk-l0-l2.trace replays unchanged.

# The lurker in the Poolrooms (December 2026)

The Poolrooms had drowning and drains but nothing that hunts. Now something
lives in the deep water (`Sim::updateLurker`, shared/sim/lurker.cpp; `LURK_*`
and `Sim::Lurker` in sim.h). It is the game's own, not from the Backrooms
wiki, so CREDITS.md has no row for it.

- **Deep is `Sim::lurkDeep`**: a pool cell whose floor is at `LURK_DEEP`
  (-1.5 m) or lower. It never leaves deep cells (`swimTo` refuses a step
  out of one), so a shelf, a walkway or shallow water is safe.
- **It wakes after `LURK_WAKE` (5 s) of `swimming`** (`lurkWet`), in a deep
  cell 9-15 m off that a flood through deep water from the player's cell
  reaches (`floodDeep`, `LURK_ROUTE` 16 cells either side). The first
  version picked any deep cell at that range; it often woke in another pool
  and never arrived. One draw from `lurkRng` picks among the cells in flood
  order. None fits: it looks again in 1 s.
- **It moves along the same flood**, run from the player's cell each tick:
  the next cell is the parent of its own. Three 60 s swims, generation
  included, took 0.12 s in the scratch test. No route (the player is out of deep water, or in a pool it
  cannot reach) for `LURK_PATIENCE` (10 s) sends it away for `LURK_REST`
  (30 s); meanwhile it circles where it is (`Wait`).
- **A grab** within `LURK_GRAB_R` (0.85 m) of a player in the water:
  `hurtPlayer(LURK_HIT)` (0.15, "THE DEEP WATER"), fear 1, and a hold of
  `LURK_HOLD` (3 s), less `LURK_KICK` (0.6 s) per `jumpPressed`. While it
  holds, `lurkPull` is 1: `updateSwimming` takes `LURK_SINK` (2.2 m/s) off
  the rise and `updateMovement` damps the velocity at 6/s. Then it backs off
  for `LURK_BACK` (3 s) and is gone for `LURK_AGAIN` (15 s), and the 5 s of
  swimming starts again. Without that rest it grabbed every 4 s and killed a
  swimmer in 20 s.
- **`updateLurker` runs before `updateMovement`** in `Sim::step`, so the
  hold is this tick's.
- **A shot**: weapons.cpp tests a box round it as target 4.
  `bulletHitsLurker` sends it away for `LURK_SHOT_REST` (60 s).
- **The pulse** within `LURK_HEAR` (18 m): `Sfx::LurkPulse` every 0.7-1.6 s,
  panned by bearing, at 0.25-1.0 by distance. `makeLurkPulse`
  (port/sounds.cpp): two thumps 0.24 s apart, sines at 46, 92 and 138 Hz
  with a 12 ms attack and exp(-7t) decay, low-passed noise and six rising
  sine bubbles, through `roomTail`. It sits after `CanSet` in the enum, not
  at the end; nothing after it plays in walk-l0-l2.trace.
- **`lurkRng` is its own stream**, reseeded when `levelEntries` changes
  (checked in `updateLurker`, so `applyLevel` is untouched). `grng` is not
  moved. walk-l0-l2.trace spends about a second on Level 2 and plays back
  unchanged.
- **F3's E on Level 2 wakes it** (when the player is in deep water); the
  Poolrooms have no hunter. `BACKROOMS_SPAWN=1` presses it on frame 100.
- **Drawn by `sceneDraws`** (shared/port): five dark spheres
  along its heading, 0.24 m down to 0.10 m, swaying with `Lurker::swim`,
  marked `sunken`; two pale additive eyes within 6 m or while it holds; a
  ring of particles on the surface over it while it hunts.
- The HUD (`hudDraws`, `sh - hud(122)`, above the drain's line) says
  "[ something is in the deep water · get out ]" within 14 m, "it has you ·
  tap SPACE (JUMP) to kick free" while it holds, and "[ it cannot leave the
  deep water ]" while it waits.
- No core change, so the contract goldens are unchanged.

# LEVEL FUN's music stops (November 2026)

LEVEL FUN had nothing to play around but the Partygoer. Now its music stops
at intervals and the player has to stand still until it starts again
(`Sim::updatePartyMusic`, shared/sim/place.cpp; `Sim::music`).

- **The schedule is sim time from `musicRng`**, seeded per visit in
  `applyLevel`: the first stop `MUSIC_FIRST` + 0..`MUSIC_PLAY_SPAN` s after
  arrival, then plays of `MUSIC_PLAY_MIN` + 0..20 s and stops of
  `MUSIC_STOP_MIN` + 0..3 s. Its own stream, so `grng` is not shifted.
  Nothing the player does moves it.
- **Moving faster than `MUSIC_STILL` (0.6 m/s) after `MUSIC_GRACE` (0.8 s)
  of a stop calls the Partygoer**, once per stop: the same as the Usher's
  whistle (spawn if hidden, then chase with `hunterNotice` at the player).
  It plays `Sfx::Scare` at pitch 0.8 and the HUD says "it heard you" for
  2.5 s. A crouched walk (1.9 m/s) counts as moving.
- **While the music plays, `loudestNoise`'s footstep radius is scaled by
  `MUSIC_MASK` (0.6)** on LEVEL FUN. Shots, flares, doors and the deck are
  not scaled.
- **The stop is `LoopCue::partyStopped`.** `LoopLevels::step` (port/sounds.cpp)
  winds the recording down: `partyStop` rises over 0.7 s, the pitch falls to
  0.35 of its own and the level to zero, and it comes back over 0.4 s.
  `party` is `partyBase * (1 - partyStop)`; scaling the smoothed `party`
  itself compounded every frame. `GameAudio::feedLoops` reads `party` and
  `partyPitch` and stops the stream at silence, so the record restarts from its beginning.
- `partyStopped` is not in the trace's `audioHash`: adding a byte there
  changes every digest of the golden trace, which never reaches LEVEL FUN.
- The HUD line "the music stopped · stand still" is in `hudDraws`.

# LEVEL FUN's presents (November 2026)

LEVEL FUN's party tables have presents beside them. Opening one is a gamble:
loot, or a jack-in-the-box that brings the Partygoer (`Sim::presentAt`,
`openPresent`, `updatePresents`, shared/sim/presents.cpp).

- **Where a present is and what is in it is one hash** of the table's cell
  with `pickupSalt` (level, visit, storey): one `PROP_PARTY_TABLE` in
  `PRESENT_ODDS` (3), on the floor 0.74 m from the cell's centre on one of
  the four sides, 0.20-0.28 m across and 0.18-0.30 m tall. 0.74 m keeps it
  between the table's collision box (0.6 m) and a wall's face (0.89 m); the
  scratch test checks every one. Under the table, the first place tried, an
  opened box and a sprung jack could not be seen past the tabletop. 374 in
  192 chunks over seeds 1337, 7 and 99 (1.95 a chunk).
- **Contents** (hash >> 16, mod 12): doubloons 4 in 12 (2-4), a flare 2
  (almond water when the flares are full), almond water 2, batteries 1 (+0.6),
  a tape 1, a jack-in-the-box 2. The note line (`deckNote`) says what it was.
- **A jack-in-the-box** plays `Sfx::JackInBox`, sets `presentNoiseT`
  (`PRESENT_NOISE_TIME`, 1.5 s), which `loudestNoise` returns as
  `PRESENT_NOISE` (30 m) at the box, raises fear to 0.8, bursts 24 confetti
  from an Rng seeded from the cell, and calls `callHunter` (spawn if hidden,
  then chase), as the music stopping does. `callHunter`'s spawn draws from
  `grng`; the confetti does not.
- **The use key opens it first** in `useWhatIsNear`, and the HUD says
  "E · open the present" (`presentNear`). LEVEL FUN has no phones, beds or
  trucks, but it has breaker panels: with both in reach, E opens the present.
  The check sits at the top of the function because the breaker panels add a
  line after the phone's, and the two edits conflicted there.
- **Opened presents are kept per visit** in `presentsOpened`, cleared when
  `levelEntries` changes (checked in `updatePresents`, so `applyLevel` is
  untouched). A new visit has new presents, since `pickupSalt` has the visit.
- **The scene lists them** (`SceneKind::Present`, `presents` in
  port/scene.cpp; `index` 0 wrapped, 1 opened, 2 a sprung jack) and
  `sceneDraws` draws them from shapes: a box in a party colour with a ribbon
  of the next colour 3 mm proud of it both ways and a bow; opened, four walls cut to 55% of the
  height round white tissue, and the lid on the floor beside it along the
  table's side; a jack adds a zig-zag spring and a head with a hat. At full
  height an opened box looked closed from eye height, because the far wall
  hid its bottom.
- **Sounds, synthesized in port/sounds.cpp**: `Sfx::GiftOpen` (four torn
  rips of band-passed noise and crackle) and `Sfx::JackInBox` (seven
  music-box notes, a spring and a squeak). **They sit before `CoinDrop` in
  the enum, not at the end**, so they do not touch the line that open PRs
  append to. Nothing after them plays in walk-l0-l2.trace, so its
  `audioHash` is unchanged. `SFX_COUNT` still follows `LighterSpark`.
- walk-l0-l2.trace never reaches LEVEL FUN and replays unchanged. No core
  change, so the contract goldens are unchanged.

# LEVEL FUN's play rug and song (November 2026)

LEVEL FUN's floor is a children's city play rug, and its music is an original
toy-band tune.

- **The rug is `makePartyCarpetSurface`** (web/src/surfaces.cpp, slot
  `partycarpet`). Roads run along
  every whole metre, so the 2 m tile makes one road grid with four different
  1 m blocks: houses, a park, shops with a car park, and a hospital beside a
  fire station, with a roundabout at (1, 1). Every shape is a distance in
  metres on wrapped coordinates (`playrug::box`, `circle`), so a car on a road
  at the tile edge is drawn whole on both sides. Anything placed near (1, 1)
  must stay outside the roundabout's 0.225 m, or the roundabout paints over it.
- **The song is `tools/compose-fun.py`**, which writes
  `assets/sounds/music/level_fun.ogg`. The notes are text in the script.
  Every note's tail is added modulo the loop length, so the end runs into the
  start without a click. `LoopLevels::step` plays it at 0.97 with a small
  wander; the previous recording was slowed to 0.84 and dragged.
- **texdump does not build against raylib 6.2** (the sandbox wheel since
  November 2026): `ImageDraw` is gone. Check a surface with an in-game
  capture instead, pitched down at the floor (`BACKROOMS_POS=x,z,yaw,-0.6`).

# Footstep clip per floor material (October 2026)

Player footsteps and landings use a clip per floor material: carpet on
Level 0, LEVEL FUN and the theater (`Sfx::Step`, unchanged), concrete on
Level 1 (`StepConcrete`), tile on Level 2 (`StepTile`), wood inside the Manila Room
(`StepWood`).

- **The floor material is `LevelRules::footing`** (core/level_rules.h), so
  the sim can read it; `Sim::stepSfx()` picks the clip. It must match the
  floor surface `LEVEL_SURFACES` (shared/port/levels.cpp) draws. If a level
  gets a new floor, change both.
- **New `Sfx` values go at the end of the enum**, and `SFX_COUNT` follows the
  last. `GameAudio::load` loads every clip up to it, so a new
  clip needs no platform code.
- **Compare loudness A-weighted, not RMS.** Without gain the hard-floor clips
  measured 10-12 dB(A) over carpet; each clip's level puts it about 5 dB over.
  Carpet's energy is mostly below 200 Hz, so RMS overstates it.
- **Concrete and tile are `makeShoeStep`; wood is `makeWoodStep`.** The first
  hard-floor synth (November 2026 rewrite) used a 74 Hz sine for the concrete
  body and a 3.6 kHz band-pass for tile, with nothing between 150 and 1500 Hz,
  and gave tile two discrete echoes at 47 and 96 ms. Players heard a drum hit
  and a doubled hiss. `makeShoeStep` is noise only: band-passes at
  430/1350 Hz (concrete) or 820/2500 Hz (tile), a low-passed noise thud, the
  toe 45-65 ms later, and `roomTail` (the reverb `farAway` uses) for the room.
  Keep a footstep clip under about 0.5 s: a variant played again restarts it.
- **The trace records which sounds play** (`audioHash` in each digest), so
  changing which clip plays changes the golden trace. walk-l0-l2.trace was
  re-recorded for this change.
- **`tools/record-trace.sh` takes `KEY_HOLD`** (seconds each key is held,
  default 0.9). At 1.4 fps, 0.9 s was too short: F3 and N fell between
  frames and two recordings never left Level 0. Use `KEY_HOLD=2` on a slow
  machine, and check a new recording reached every level with
  `grep -o 'level=[0-9]' | sort | uniq -c`.

# Clark's lantern (December 2026)

On Level 0 Clark carries an oil lantern while he is out (`Sim::lanternLit`,
`lanternPos`, shared/sim/flintlock.cpp). Its light reaches round corners
before he does.

- **Where**: his left hand at the hip, 0.18 m toward the player and 0.32 m
  to his left, 0.92 m over his floor (`lanternPos`), whenever he is in
  Stalk, Chase or Flee on Level 0 (`lanternLit`).
- **Its light is the shader's spare point light** (`uLamp`, set in
  `frameLight`), in (1.0, 0.64, 0.30) at 0.6 with a 9.1 Hz and 3.7 Hz waver.
  It takes the light from a landing tube or the Manila Room's chandelier
  only when it is nearer to the player, and only within 26 m. It is oil, so
  a blackout does not put it out. `lightAtCPU` lights sprites with it.
- **The rule**: `lightAtPlayer` takes the larger of the tubes' light and
  `LANTERN_LIGHT` (0.9) x (1 - d / `LANTERN_REACH`, 5 m) when the player is
  in line of sight of it, so a player beside his lantern is not in shadow and
  he sees them at `HUNTER_SIGHT`, not `DARK_SIGHT`. With Clark 2 m off in a
  blackout the scratch test read 0.53; 40 m off, 0.
- **Drawn by `sceneDraws`** (before the phantom): an iron bail, cap and base,
  a lit glass chimney, and an additive glow and flame, swinging 3 cm with
  his gait. No new texture or `Sfx`.
- A Level 0 capture at `BACKROOMS_TIME=4` (Clark out of sight beyond a
  doorway) differs from main by 0.84% of pixels: the room past the doorway
  is lit warm (docs/clark_lantern_doorway.png). That is the feature, not
  noise. walk-l0-l2.trace has a stalk at frame 21 and replays unchanged.

# The hunter can lose the player (October 2026)

In a chase the hunter used to path to the player's cell through any number of
walls, and gave up only after a fixed time unseen. Now he chases what he
knows (`Sim::hunterChase`, shared/sim/hunters.cpp).

- **He sees the player** within `HUNTER_SIGHT` (30 m) with line of sight,
  unless they are hidden or crouched more than 7 m away. **He hears them**
  inside `loudestNoise`'s radius: 5 m standing, 11 m
  walking, 20 m sprinting (x0.45 crouched), the tape player, a flare strike, a
  shot. Either sets `Entity::lastX/lastZ` and zeroes `lostT`
  (`Sim::hunterNotice`).
- **Without contact** he walks at `SEARCH_SPEED` to the last-known spot, then
  to open spots 3-7 m around it, and goes `Hidden` after `SEARCH_TIME` (10 s).
  He cannot lunge without sight.
- **Every way into a chase must call `hunterNotice`** (the stare, the shot
  alert in weapons.cpp, F3's C). Without it he searches wherever the last
  chase ended.
- **The search draws from `grng`.** walk-l0-l2.trace has no chase, so it still
  plays back the same; a recording with a chase out of sight would not.
- No platform code changed.

# The stalking hunter follows the player (November 2026)

A stalking hunter used to stand where he spawned until the player stared at
him, came within 3 m, or 24 s passed. Now he follows (`Sim::hunterStalk`,
shared/sim/hunters.cpp), on every level with a hunter.

- **He walks toward the player at `STALK_SPEED` (1.5 m/s) only while they
  are not looking his way.** Watched is his direction within
  `STALK_WATCH_COS` (0.64, 50 degrees) of the player's forward, under 36 m,
  with line of sight. That is wider than the stare's 30 degree cone
  (`entVisible`, which still counts `gaze` toward the 1.6 s chase), so a
  hunter at the edge of the view holds still without starting a chase.
- **The chase still starts at 3 m**, so a player who never looks back is
  caught up with. A player walking (3 m/s) outpaces him.
- **He does not follow a hidden player**, route through a shut door
  (`throughShut` false), or step indoors on Level 94.
- **`STALK_TIME` (35 s, was 24) unseen sends him away.**
- **The router step is `hunterWaypoint`**, taken out of `hunterChase`
  unchanged, and shared by both.
- **His footfalls draw from `grng`** (the variant), so a moving stalker
  shifts everything after it. walk-l0-l2.trace has a stalk at frame 21 and
  was re-recorded.

# The stalker's ambush (December 2026)

A stalker walks at 1.5 m/s, so a player who kept walking was never caught:
in a scratch test (40 seeds, a walker at 3.6 m/s pausing 2 s in 6 to look
round, the stalker spawned 12 m behind) no stalk on Levels 0, 1 or LEVEL FUN
became a chase. Now a stalker behind a moving player goes round to wait
ahead of them (`Sim::planAmbush`, `ambushStep`, shared/sim/ambush.cpp;
`AMBUSH_*` and `Sim::Ambush` in sim.h). Same test: 13 of 40 chases on
Level 0 and 12 on LEVEL FUN, about half met from in front; 3 plans and none
taken on Level 1, where the lights bar the Smiler's routes.

- **When**: in `hunterStalk`, not guarding, every `AMBUSH_SCAN` (0.5 s),
  with the player `AMBUSH_MIN_D`..`AMBUSH_MAX_D` (6-30 m) away, their
  velocity smoothed over about 1 s (`trackVx/trackVz`, updated in
  `updateEntity`) over `AMBUSH_MOVING` (1.4 m/s), and him not ahead of them
  (`AMBUSH_BEHIND_COS`, 0.3). After one ends, `AMBUSH_REST` (20 s).
- **The route ahead** is a breadth-first search over `canStep` from the
  player's cell (window `AMBUSH_CELLS`, 18 cells either way) and the path to
  the reached cell nearest the point `AMBUSH_LOOK` (34 m) along their
  heading.
- **His way there** is a breadth-first search from his cell through cells
  more than `AMBUSH_CLEAR` (5 m) from the player, not indoors, and hidden
  from them. The goal is the first cell beside the route (else on it) that
  he reaches at `AMBUSH_SPEED` (6 m/s) `AMBUSH_MARGIN` (1.5 s) before the
  player at their smoothed speed; it must also fail `World::lineOfSight`.
  On the Smiler's levels the path is then refused if any cell on it is
  `smilerBarred`.
- **Hidden uses `cellSight`** (ambush.cpp), a cell walk that stops at
  `blocksLight` edges and ignores pillars. `World::lineOfSight` samples every
  0.22 m and gathers nine cells of boxes per sample; per cell of the search
  it took 8 ms a plan. With `cellSight` a plan is 0.3 ms (worst 0.55 ms);
  testing `smilerBarred` per cell instead of on the path cost 1.7 ms a plan
  on Level 1.
- **Running it** (`ambushStep`): cell centre to cell centre at 6 m/s through
  `collideCircle`, while not watched (the stalk's hold applies), ending on a
  door shut across the next edge, on the player going `AMBUSH_DRIFT` (8 m)
  farther from the goal than at the plan, or `AMBUSH_MAX_D` from him. At the
  goal he stands for `AMBUSH_WAIT` (14 s). `STALK_TIME` does not send him
  away while an ambush is planned.
- **The chase**: within `AMBUSH_SPRING` (5 m) of him while he waits, in line
  of sight and not hidden, as well as the stalk's other rules.
- **His running is heard**: the footfalls are the gait's, by distance, so at
  6 m/s through a wall they are `EntStepThrough` at four steps a second. No
  new `Sfx`.
- `spawnHunter`, F3's E and any state but Stalk clear it. No rng of its own,
  but a moving hunter's footfalls draw from `grng`; walk-l0-l2.trace never
  plans one and plays back unchanged. No core change.

# The Smiler keeps to the dark (November 2026)

On the Smiler's levels (`smilerLevel`: Level 1, the theater, the casino) the
hunter will not come into light (`Sim::smilerBarred`, shared/sim/hunters.cpp).
Clark, the Partygoer and the Animation are unchanged.

- **Light is `Sim::lightAt(x, z, hunterDims)`**, `lightAtPlayer`'s sum taken
  at any point (`lightAtPlayer` is `lightAt(px, pz, true)`). The rule passes
  `hunterDims` false. A point at `SMILER_LIGHT` (0.35) or more is barred.
  Faulty tubes count as on; a blackout scales everything by `blackoutCur`, so
  in a blackout nothing is barred. The flashlight does not count.
- **It does not dim the lights near it**: `darkT` is 0 on these levels, so
  `entDarkCur` and the shader's `uEntDark` see no dark area.
  With it, the tubes went out as it came and nothing would have stayed lit.
- **In a chase it stops when its next waypoint is barred** (`chaseSpd` 0,
  lunge cancelled), so it waits at the edge of the light. On Level 1 a
  working batten bars a circle of about 6 m. It cannot start a lunge at a
  player who stands in a barred spot. Stalking, it does not step into one.
- **Caught in light for `SMILER_BURN` (0.6 s)** (its own spot barred, as when
  the tubes come back after a blackout, or a spawn in a lit spot), it goes
  `Hidden` and is due back `SMILER_RETURN` (8 s) later (`Entity::litT`).
- `inSmilerLight` (set in `updateEntity` while the hunter is out) drives the
  HUD's cover line "[ in the light · it will not come in ]".
- **It turns lights off at the wall switches** to get at a player in light
  (December 2026; "Light switches", `smilerToSwitch`).

- walk-l0-l2.trace plays back unchanged: its Level 1 stretch has no hunter
  near a lit edge.

# The searching hunter checks cover (November 2026)

When the hunter loses the player it walks to the last-known spot and then
checks the cover near it (`Sim::nextCover`, shared/sim/hunters.cpp), before
the random spots it used to try.

- **Cover is a `hideSpotAt` cell within `SEARCH_COVER_R` (8 m) of the search
  centre** (`Entity::searchX/searchZ`, set by `hunterNotice`). He stands in an
  open neighbour 0.4 m toward it, waits `CHECK_TIME` (1 s), and takes the
  nearest unchecked one next. `Entity::checked` holds the last six cells, so
  he does not check one twice. `hunterNotice` clears it.
- **He finds a hidden player within `FIND_REACH` (2.6 m, 1.4 m before the
  breath could be held) with line of sight, unless they hold their breath.**
  That clears `hidden`, plays `Sfx::Scare` low, and sets `foundT`
  (`FOUND_TIME`, 2 s), during which `updateHiding` will not hide the player
  again. Without it the player re-hid on the next frame and the find did
  nothing.
- **A local named `best` shadows `Sim::best`** (the records). `tools/core-check.sh` (clang's `-Wshadow`) refuses it. It happened twice (`findDoor`, `nextCover`); `tools/core-check.sh`
  catches it. Call such locals `nearest`.
- No new `Sfx` and no platform code. walk-l0-l2.trace
  has no chase and plays back unchanged.

# Holding the breath in cover (November 2026)

Hiding used to be safe until the searching hunter stood within 1.4 m. Now a
hidden player breathes, and can hold it (`Sim::updateBreath`,
shared/sim/player.cpp; the find in `hunterChase`).

- **The jump key held while hidden holds the breath** (`holdingBreath`), on
  any level, out of the water. Hidden, the jump key no longer jumps, so a
  touch player holds JUMP. It empties `breath` (the Poolrooms' meter) in
  `HOLD_TIME` (7 s), and the breath bar shows.
- **Held, the search cannot find the player, and standing still makes no
  noise** (`loudestNoise` returns 0 instead of the 2.25 m crouched base).
  Not held, `FIND_REACH` is 2.6 m (was 1.4).
- **`HOLD_TIME` must stay under `SEARCH_TIME` (10 s).** At 12 s one breath
  held from the start of a search outlasted it, so holding always won. At 7 s
  the player has to wait until he is close.
- **Letting go below `HOLD_QUIET` (0.3), or running out, is a gasp**
  (`Sfx::Gasp`, a `GASP_NOISE` of 12 m for `GASP_NOISE_TIME`), and the breath
  cannot be held again until it is back over `HOLD_AGAIN` (0.5), 1.5 s later.
  Letting go earlier is a quiet `Exhale`.
- While held a heartbeat plays, 0.95 s apart at full breath and 0.45 s empty.
  The start is `Sfx::HoldBreath`, appended to `Sfx` and synthesized in
  port/sounds.cpp, so the game loads it with no platform code.
- The HUD's cover line says "hold SPACE (JUMP) to hold your breath" while a
  hunter is out, and sits above the breath bar when the bar shows; they
  overlapped at `sh - 62`.
- The new fields are not in the trace digest, and walk-l0-l2.trace never
  hides with the jump key down, so it plays back unchanged.

# Shadow hides the player from a chasing hunter (November 2026)

In a chase the hunter saw the player from `HUNTER_SIGHT` (30 m) anywhere. Now
dark spots matter: `Sim::inShadow()` cuts his sight to `DARK_SIGHT` (9 m)
(`hunterChase`, shared/sim/hunters.cpp).

- **Which fittings work is core's `fittingAt(world, gx, gz)`** (core/layout.h),
  the same function `chunkLayout`'s fittings loop now calls (`fittingFor`), so
  the sim and the mesher agree on dead tubes and gaps. The extraction left the
  contract goldens unchanged.
- **`Sim::lightAtPlayer`** sums the working fittings of the 3 x 3 nearest the
  player with no wall in between, each its `output` falling linearly to zero
  at 0.55 x the grid pitch + 1.5 m, times 1.6, times `blackoutCur`, clamped to
  0..1. The hunter's dark area dims each fitting as the shader's `uEntDark`
  does (smoothstep 2-9 m). Faulty tubes count as on. Gaps (the Manila Room,
  auditoriums, openings) count as off.
- **`playerLight` is that value smoothed (4/s), updated in `updateEntity` only
  while the hunter is out**, so a run with no hunter calls none of it.
- **In shadow is `playerLight < SHADOW_LIT` (0.3) with `flashCur < 0.5`.**
  Measured over 120 x 120 cells, seed 1337: 20% of Level 0, 68% of Level 1,
  46% of LEVEL FUN and 61% of the theater.
- The HUD's cover line says "[ in shadow ]" (or "crouched · in shadow").
- walk-l0-l2.trace has no chase and plays back unchanged.

# Bleeding leaves a trail the hunter follows (November 2026)

Below `BLEED_BELOW` (0.85) health the player bleeds (`Sim::updateBleeding`,
sim.cpp), and a searching hunter follows the blood (`Sim::followBlood`,
hunters.cpp).

- **A drop every `BLEED_STEP` (1.2 m) walked, or every `BLEED_STILL` (4 s)
  standing** (`bleedAcc`), placed within 0.2 m of the feet by a hash of the
  seed, the count and `bloodClock`. None on a pool cell or swimming. Drops
  are `Sim::blood` with their storey, kept `BLOOD_LIFE` (90 s), at most
  `BLOOD_MAX` (160). `applyLevel` clears them. After a 0.6 hit the player
  bleeds about 13 s (regeneration starts after `REGEN_DELAY`).
- **Almond water stops it** (`stanched`, set at the swallow in
  `updateDrink`); `hurtPlayer` clears it on a hit with damage.
- **The hunter follows only in a chase he has lost**: in `hunterChase`'s
  branch where he neither sees nor hears the player, the newest drop within
  `BLOOD_SCENT` (7 m) with line of sight and newer than `Entity::trailT`
  calls `hunterNotice` on it. Each drop he reaches shows him the next, so he
  walks the trail to its end, where the player is, and checks the cover
  there. `trailT` stops him going back to a drop he has followed.
- **Drawn by `simScene` and `sceneDraws`** as `SceneKind::Blood`: a flat
  drop and two or three spatters, red when fresh, brown with age, fading over
  the last fifth of its life. It needs no platform code.
- The HUD's cover line says "[ bleeding · it can follow the blood ]" while a
  hunter is out, or "[ bleeding · almond water stops it ]".
- None of it draws from `grng`, and walk-l0-l2.trace never takes damage, so
  it plays back unchanged.

# A tossed doubloon lures the hunter (November 2026)

With empty hands (key 1) the fire button tosses a doubloon
(`Sim::tossCoin`, `updateTossedCoins`, shared/sim/weapons.cpp). It is a
noise where it lands, so a searching hunter goes there.

- **It flies like a flare**: `TOSS_SPEED` (9 m/s) along the view plus
  `TOSS_LIFT` (1.6 m/s) up, gravity 18 m/s2, walls reflect 0.35 of the
  speed, one toss every `TOSS_GAP` (0.6 s). It costs a doubloon from `coins`.
- **Each landing faster than 2 m/s plays `Sfx::CoinDrop`** (panned and
  scaled by distance) and sets `coinNoiseT` (`COIN_NOISE_TIME`, 0.5 s) at
  the landing spot. `loudestNoise` returns `COIN_NOISE` (16 m) there, so a
  chasing hunter that cannot see the player calls `hunterNotice` on the
  spot, as for any noise. A hunter that sees the player ignores it.
- **At rest it joins `coinsWorld`**, the spilled doubloons
  `collectPickups` gives back. Coins in flight are `coinsFlying`;
  `changeStorey` shifts them, `applyLevel` clears them, and `simScene` draws
  them as `SceneKind::Coin` at their height.
- **`Sfx::CoinDrop` is not the last value of the enum.** It sits before
  `Shutter`, because the open PR #214 appends `HoldBreath` after `Cackle`;
  two appends at the same line conflict whichever merges second. Shutter and
  Cackle play only on Level 94, which walk-l0-l2.trace never reaches, so the
  renumbering does not change its `audioHash`. `GameAudio::load` loads clips
  by enum up to `SFX_COUNT`, which is unchanged.
- The HUD's doubloon line adds "click tosses one" (touch: "FIRE tosses
  one") while hands are out.
- walk-l0-l2.trace never fires with empty hands and a doubloon, and plays
  back unchanged.

# Empty cans as alarms (November 2026)

Each drink of almond water leaves its can. With empty hands the reload input
(R, touch LOAD) stands one on the floor, and whatever walks into it knocks it
over (`Sim::updateCans`, `setCan`, `knockCan`, shared/sim/cans.cpp).

- **Carried**: `emptyCans`, one added at the swallow in `updateDrink`, at
  most `CAN_CARRY` (3). `beginDescent` empties it; a level change keeps it.
- **Setting one down** (`setCan`): `CAN_SET_AHEAD` (0.55 m) along the view,
  refused with a low click on a pool, a pillar, a flight or a hole, past a
  wall (`lineOfSight`), where `collideCircle` moves it more than 0.3 m or its
  floor is 0.4 m off the player's, or with `CAN_SET_MAX` (6) standing. It
  needs empty hands, the ground and no drink up. `Sfx::CanSet` at 0.7.
- **Standing cans** (`Sim::cans`, `SetCan` with its storey) are knocked over
  by the hunter (any state but `Hidden`) or the Usher (Patrol or Spot) within
  `CAN_BUMP_R` (0.5 m) and 0.8 m of its height. That sets `canAlarmT`
  (`CAN_ALARM_TIME`, 6 s) at the can, and the HUD says "a can fell over"
  with the distance and the direction in eighths (`canAlarmWay`, as
  `phoneWay`). It is not a noise: the hunter does not react to it.
- **The player knocks one over** moving faster than `CAN_KICK_SPEED`
  (2.4 m/s, so a walk but not a crouched walk) within 0.5 m, standing or
  lying. That is `CAN_NOISE` (14 m) for `CAN_NOISE_TIME` (0.6 s) at the can
  in `loudestNoise`, so a can set in the player's own way is a hazard.
- **Picked up** by being within `CAN_PICK_R` (0.45 m) crouched past
  `CAN_PICK_CROUCH` (0.5), standing or lying, while fewer than three are
  carried. No use key: E in a doorway would shut the door.
- **Knocked over** it slides at `CAN_SLIDE` (3.2 m/s) along the knocker's
  velocity (or away from it when still), slowing at `CAN_DRAG` (5 m/s2),
  reflecting off walls at 0.4, stopped by a step up of more than 0.25 m or a
  pool. A knocked can is not knocked again by the hunter, so one that walks
  along it sounds once.
- **`Sfx::CanKick`** (2 variants, synthesized in port/sounds.cpp): three
  resonators per strike, four to six bounces and a gated roll; level
  `(1 - d / 40)^2` from 0.2, halved for the hunter's and Usher's when out of
  sight, panned by bearing. `CanKick` and `CanSet` sit after `LiftDing` in
  the enum, not at the end; nothing after them plays in walk-l0-l2.trace.
- **Drawn by `simScene`/`sceneDraws`** as `SceneKind::EmptyCan` with the
  almond water can's mesh (`ObjMesh::Can`), standing or on its side
  (variant 1), on its own storey only.
- `applyLevel` clears the standing cans. None of it draws from `grng` and the
  new fields are not in the trace digest. walk-l0-l2.trace presses R only
  with the revolver out, and plays back unchanged.

# Wall phones (November 2026)

Level 0 and Level 1 have wall telephones. One rings now and then; answering
it shows the way to the nearest exit (`Sim::updatePhone`, shared/sim/place.cpp).

- **Where a phone is, is core's `wallPhone(world, gi, gk, west)`**
  (core/layout.h). The layout lists it as `FixtureKind::Phone` and the sim
  scans it, so the two cannot disagree. One solid edge in `PHONE_RATE` (100),
  on the face bit 4 of the hash picks, only where that side has floor and no
  prop, pillar or pool, and the edge has no other wall fitting, scrawl, lift
  or spall. `levelHasPhones` reads the `phones` column of `DECOR`. About 0.95
  a chunk on Level 0 and 0.72 on Level 1 (seed 1337, 64 chunks). At 150 it was
  0.55, and a ring often found no phone in range.
- **The mesher builds it from boxes** (`addPhone`, chunk_mesh.cpp): plate,
  body, keypad, a darker handset on its left and a coiled cord. Each part
  stands at least 8 mm off the one behind it (see the vending machine).
- **The schedule is sim time** (`phoneWait` counts down `dt`), from
  `phoneRng`, reseeded when `levelEntries` changes. The first ring is
  `PHONE_FIRST` + 0..`PHONE_FIRST_SPAN` (25-60 s) after arriving. walk-l0-l2.trace
  spends about 19 s of sim time on Levels 0 and 1, so it never hears one and
  plays back unchanged. Scheduled on `now`, a trace recorded at 1.4 fps would
  have rung several.
- **A ring picks the nearest phone `PHONE_PICK_MIN`..`MAX` (6-26 m) away**
  (`ringAPhone`), or retries in `PHONE_RETRY` s. It rings `PHONE_RING_TIME`
  (21 s): `Sfx::PhoneRing` every `PHONE_BELL_GAP` (3.5 s), level
  `(1 - d / 40)^2`, halved without line of sight. `loudestNoise` returns
  `PHONE_NOISE` (18 m) at the phone while it rings. A storey change stops it.
- **Answering** (E within `PHONE_REACH`, 1.55 m, first in
  `useWhatIsNear`) plays `Sfx::PhoneVoice` and searches for the exit nearest
  the phone (`searchForExit`): `PHONE_SEARCH_CHUNKS` (2) chunks a tick, ring
  by ring out to `PHONE_SEARCH_RINGS` (4), stopping after the first ring with
  an exit. At most 0.3 ms a tick in the scratch test. Found, a chalk arrow
  (not the player's) goes 0.7 m out from the phone, and `phoneWay` gives the
  distance and the direction in eighths of a turn for `PHONE_HINT_TIME` (60 s).
- Both sounds are synthesized in port/sounds.cpp and are the last two `Sfx`
  values, so the game loads them with no platform code. The HUD lines are in
  `hudDraws`. No platform code changed.
- The contract golden gained only phone lines (and their chunks' fixture
  counts).

# Falling ceiling tiles (December 2026)

Level 0's ceiling boards come down (`Sim::updateTiles`, `dropTile`,
shared/sim/tiles.cpp; `TILE_*` in sim.h), as the wiki's Threshold article
has it.

- **When**: `TILE_FIRST` + 0..`TILE_FIRST_SPAN` (30-60 s) of sim time after
  each level entry, then every `TILE_GAP` + 0..`TILE_GAP_SPAN` (35-80 s),
  from `tileRng` (reseeded when `levelEntries` changes, checked in
  `updateTiles`, so `applyLevel` is untouched; `grng` is not moved). Level 0
  only, not on the title or death cards.
- **Which board**: over the player one time in `TILE_OVERHEAD` (4), else
  `TILE_NEAR`..`TILE_FAR` (3-9 m) off in line of sight, six tries. A board
  is a cell of the 2/3 m grid (`TILE_BOARD`, the same pitch as port's
  `CEIL_BOARD`), not in the 1.5 m bay round a fitting centre (2 + 4k m), not
  on a pool, pillar, stair, hole or open-above cell, not within 8 m of the
  Manila Room while the player is in it, and not one already down.
- **The creak**: `TILE_CREAK` (1.4 s) with `Sfx::TileCreak` panned from the
  board. The drawing sags the board up to 4 cm and drops dust from it.
- **The fall**: from the ceiling (`ceilY`) under gravity (9.8 m/s2). It
  hurts once (`TILE_HIT`, 0.15, through `hurtPlayer`, so its push and grace
  apply) if it passes within `TILE_HIT_R` (0.5 m) of the player between
  0.2 m over the feet and 0.15 m over the eye, outside the hurt grace. At
  the floor it plays `Sfx::TileCrash` and is `TILE_NOISE` (15 m) at the
  board for `TILE_NOISE_TIME` (0.6 s) in `loudestNoise`, so a searching
  hunter goes to look. A player who stays still under a creaking board is
  hit; one who moves a step is not.
- **Kept**: the last `TILE_KEEP` (16) boards of the visit, on their storey.
  `sceneDraws` draws each fallen board's bay as a dark hole (a 6 mm slab
  under the ceiling) and the board on the floor in two pieces.
- Over 3 seeds and 600 s each standing still: 31 boards, the first at
  34.8 s, 3 over the player, 3 hits.
- **A local named `taken` shadows `Sim::taken`** (the collected pickups);
  `tools/core-check.sh` refused it. `dropTile`'s is `down`.
- **`TileCreak` and `TileCrash` sit after `HoldBreath` in the enum.** Put
  after `MannequinStep` first, they renumbered a sound walk-l0-l2.trace
  plays, and its `audioHash` failed at frame 190. Nothing after `HoldBreath`
  plays in it.

# Breaker panels (November 2026)

The levels with blackouts (Levels 0 and 1, LEVEL FUN, the theater and the
casino) have breaker panels. The use key at one cuts the power or turns it
back on (`Sim::throwBreaker`, shared/sim/place.cpp).

- **Where a panel is, is core's `wallBreaker(world, gi, gk, west)`**
  (core/layout.h), as for the phones: one solid edge in `BREAKER_RATE`
  (130), or `BREAKER_RATE_OPEN` (55) in the theater and the casino, whose
  open floors have fewer walls. Its own hash salt; the phone's exclusions
  plus a poster's edge, a phone's edge and an auditorium cell. The layout
  lists it as `FixtureKind::Breaker` with `h` the conduit's length to the
  ceiling (`ceilY` of the cell it faces), and the sim scans it, so the two
  cannot disagree. Seeds 1337, 7 and 99 over 64 chunks: 0.41-0.64 a chunk on
  Levels 0, 1 and LEVEL FUN, 0.25-0.34 in the theater, 0.56-0.72 in the
  casino. The `breakers` column of `DECOR` turns them on.
- **The mesher builds it from boxes** (`addBreaker`, chunk_mesh.cpp):
  cabinet, door, hinges, latch, a yellow label, the switch handle on its
  right side (always up: the mesh does not change with the power) and the
  conduit. Each part stands at least 8 mm off the one behind it.
- **A cut is an ordinary blackout that lasts `BREAKER_CUT` (30 s)**:
  `blackoutEnd` is set and `powerCut` marks it as the breaker's. Everything
  that follows a blackout follows it: the tubes and the hum, `inShadow`
  (the hunter's `DARK_SIGHT`), the 2.2x sanity drain, the migraine easing,
  the theater's projector, and Level 1's crates moving when it ends.
- **The use key in any blackout ends it at once**, the building's too.
- **`breakerRestUntil`**: for `BREAKER_REST` (40 s) after the lights come
  back, by the key or by the cut running out, a breaker will not cut them;
  the handle clicks back and the HUD says so. `setPaused` shifts it.
- **A throw is a noise**: `BREAKER_NOISE` (18 m) at the panel for
  `BREAKER_NOISE_TIME` (0.5 s) in `loudestNoise`. A refused throw is not.
- **A cut pushes `nextBlackout` to at least `BREAKER_AFTER` (45 s) after it
  ends, with `fmax`, not `blackoutIn`**, so it draws nothing from `grng`.
- **Reach** (`breakerInReach`): `BREAKER_REACH` (1.4 m) from the panel's
  face point, on the side it faces; the 4 x 4 cells from one behind to two
  ahead of the player's, both edges each. It is second in `useWhatIsNear`,
  after a ringing phone, and the HUD line ("E · cut the power", "turn the
  power back on", "the breaker will not hold yet") is second in the same
  chain.
- `Sfx::Breaker` (`makeBreaker`, port/sounds.cpp) is the last `Sfx` value,
  so the game loads it with no platform code. Restoring plays it at 1.12.
- The new fields are not in the trace digest, and walk-l0-l2.trace presses
  no use key by a panel, so it plays back unchanged. The contract golden
  gained only breaker lines (`kind 19`) and their chunks' fixture counts.

# Broken glass under dead fittings (November 2026)

Under one dead fitting in two (one in four on Level 0's 4 m grid) the tube's
glass lies on the floor of one of the four cells round its centre. A step on
it is a noise; crouched it is a quiet one (`floorGlass`, core/layout.cpp;
`Sim::onGlass` and the footfall in `updateGait`, shared/sim/player.cpp).

- **Where glass is, is core's `floorGlass(world, gi, gk)`**: the fitting
  whose centre is a corner of the cell (`fittingAt`, dead, `FittingGap::None`),
  a hash of the fitting's grid index with its own salt (`% GLASS_ODDS`, 2, or
  `GLASS_ODDS_DENSE`, 4, under an 8 m grid), and bits 4 and 5 of the hash pick
  the cell. Only on levels whose `DECOR` has fittings, and only on plain
  floor: no prop, pillar, pool, rotten patch, flight or hole. Seeds 1337, 7
  and 99 over 64 chunks: 3.0 a chunk on Level 0, 0.8-1.0 on Level 1, LEVEL
  FUN, the theater and the casino, none in the Poolrooms or on Level 94.
- **The floorplan carries it** (`FloorCell::glass`), not the layout, so it
  does not add a `FixtureKind` beside the open ATM PR's. The floorplan
  golden prints ` glass 1` on a glass cell, and `plainCell` is false for
  one, so a glass cell on plain floor is printed. The golden gained 33 cell
  lines (22 of them existing lines with ` glass 1` added) and 19 changed
  hashes; nothing else moved.
- **The mesher builds it into the props slot** (`addFloorGlass`,
  chunk_mesh.cpp): 22 flat shards 2-7 cm across, each 0.4 mm higher than the
  last so overlapping shards never share a plane, two lengths of tube and an
  end cap with pins. The shards and tube use vertex alpha 240, the shader's
  backlit print: under their own dead fitting, plainly lit (254) they were
  dark grey specks.
- **Each footfall on a glass cell** (the integer crossing of `bobPhase`,
  where the footstep plays) plays `Sfx::GlassStep` (3 variants, picked by
  the footfall count, not `grng`) and sets `glassNoiseT` (`GLASS_NOISE_TIME`,
  0.4 s), which `loudestNoise` returns as `GLASS_NOISE` (14 m) at the foot,
  or `GLASS_NOISE_QUIET` (3 m) with crouch past `GLASS_CROUCH` (0.5).
- `Sfx::GlassStep` is synthesized in port/sounds.cpp (a low-passed heel thud,
  9-14 resonant cracks at 2.6-5.8 kHz, grit) and **sits before `Breaker` in
  the enum, not at the end**, so it does not touch the line the open ATM PR
  appends to. Breaker and RouletteSpin do not play in walk-l0-l2.trace.
- The HUD's cover line says "[ broken glass · crouch to cross quietly ]" or
  "[ broken glass · crouched, your steps are quiet ]" (`onGlass`).
- walk-l0-l2.trace never steps on glass and plays back unchanged.

# Exits can be heard (November 2026)

Exits are rare (mapdump finds one in a 258 m square on Levels 0, 1 and LEVEL
FUN at seed 1337), so a player could walk for many minutes without seeing one.
Now the nearest exit within `EXIT_HEAR_M` (64 m) sounds a tone
(`Sim::scanExits`, `Sim::exitCue`, shared/sim/place.cpp).

- **`scanExits` runs every `EXIT_SCAN_GAP` (0.25 s) from `updateExits`**: about
  3,700 edge reads through `wallNVal`/`wallWVal`, 0.08 ms. `applyLevel` clears
  the result, or the last level's exit would sound in the new maze. Scanning
  64 m generates no chunk the game would not keep: `unloadFar` keeps 5 chunks
  (160 m).
- **`exitCue` computes the level and pan each tick** from the stored exit and
  the player's current position and right vector, so turning pans at once:
  level `(1 - d / 64)^2`, times `EXIT_THROUGH` (0.4) with no line of sight
  at the last scan.
- **It travels in `LoopCue` (`exit`, `exitPan`), not `AmbienceMix`.** The mix
  is sent only from `updateEntity`, which returns early on Level 2, so a cue
  there would stick at the level of the exit just walked through. The LOOPS
  event goes out every tick. `GameAudio::play` passes it on in one line:
  `Ambience::exitCue`. The two fields are
  not in the trace's `audioHash`, so walk-l0-l2.trace plays back unchanged.
- **The tone is in the ambience bed** (port/ambience.cpp): sines at 311 and
  314.2 Hz plus 155.5 Hz at a third, 0.08 each, dry and panned equal-power. At full level it is about as loud as Level 0's hum; at 32 m (level 0.25) about 12 dB under it.
  It uses oscillator slots 11, 12 and 15, which were free.
- **The regression's distant-sound table had five levels** and failed on main
  once the casino made six (`want[5]` read as `Sfx::Step`). It lists
  `FarJingle` now.

# Districts (December 2026)

Levels 0, 1 and LEVEL FUN are divided into districts of about 3 x 3 chunks,
each with its own room template (`World::district`, `District`,
core/world.h; slice 1 of docs/level-generation.md, which has the numbers).

- **The district is a pure function** of the chunk, `sseed()`, level and
  visit: jittered centres on a `DISTRICT_PITCH` (3) chunk grid, nearest of
  the 3 x 3 round the chunk's square. Do not read a neighbouring chunk to
  decide it.
- **Offices is the old template and must stay byte-identical.**
  The `wall runs` pass reads the district after the draws the old template
  made, and only the other kinds draw more. A change to the Offices path
  changes every golden line of Levels 0, 1 and LEVEL FUN.
- **Warren** cuts rooms to 2 cells (`MINR` 2, none left whole),
  **Corridors** cuts along one axis only (from the district's hash, so the
  strips line up across chunks), **Hall** has no BSP and no baffles, a
  column on every world cell that is a multiple of `HALL_COLUMN` (4) both
  ways, and 1.5x the props. The ring corridor and the connectivity flood
  are the same in every kind.
- **No hall column is clear of a light on Level 0**: every cell's pillar
  footprint is within 0.2 m of a 4 m grid panel's corner. Moving the
  columns does not fix it; a fitting gap would.
- The contract goldens changed only in Level 0, 1 and LEVEL FUN sections.
  walk-l0-l2.trace was re-recorded: at seed 1337 the chunks it walks on
  Level 0 are not Offices, so its audio digest first differed at frame 26.
- F3's debug line names the district under the player.

# Generator passes (December 2026)

`World::generate` runs the passes in `GEN_PASSES` (shared/core/generate.cpp;
slice 2 of docs/level-generation.md). Each pass is a `ChunkGen` member with a
comment saying what it reads and writes. The split was checked
byte-identical: every field of 82,350 chunks (7 levels, 3 visits, seeds
1337, 7 and 99, storeys -2 to 2 on Levels 0 and 94, `exitTest` and
`manilaTest`) hashed the same before and after, apart from the Manila Room's
`prot` bits (next to last bullet). Swapping two passes in the table changed
137 of the 270 hashed sets.

- **A new pass is a row in `GEN_PASSES`**, with its levels as a mask
  (`ON(level)`, `ALL`). A condition on the level goes in the mask; any other
  condition (a plaza, the district, the storey, chunk (0, 0)) goes in the
  pass. Do not add a `level == ...` branch to a pass that runs on all levels.
- **Order is part of the output.** The passes share one `Rng`, and the
  connectivity and locked-door passes draw from it last. A pass that draws
  moves every draw after it, so a new pass that needs random numbers seeds
  its own `Rng` from a hash of the chunk (as the Poolrooms' quarters do)
  unless it is meant to change the layout.
- **Some passes run where their output is thrown away.** The wall runs,
  rooms, pillars and props run on the Poolrooms, the theater, the casino and
  Level 94, and those levels' own passes clear what they made. Their draws
  keep the seam doorways and the lock where they have always been; taking
  those levels out of the masks changes every one of their chunks.
- **`ChunkGen` copies `level`, `qs`, `visit` and `exitTest` from the World**
  and forwards `sseed()` and `district()`, so a pass body reads them as the
  one function did. Call other World members through `world.`.
- **`prot`, `vflag` and `vfeat` are cleared once, in `clear`.** The storeys
  pass used to clear them, so the theater could only protect its walls after
  it; now the `theater` pass protects them as it builds them.
- **The Manila Room is stamped once and its solid walls protected**, in place
  of a second stamp after the exit. Its four doorways are not protected: the
  locked-door pass builds its list of doorways from unprotected edges, so
  protecting them changes which door it draws. Over 248,172 Manila chunks
  (seeds 1-400, visits 0-2, storeys -2 to 2) the second stamp changed none.
  `prot` is read outside the generator only by `World::edgeProtected`, which
  the way on's edge test calls, and that test already refuses an edge with
  the Manila Room on either side.
- **Door thinning stays a pass.** The three passes that cut doorways (wall
  runs, rooms, connectivity) cannot see where the others will cut, so the
  adjacent pairs they leave are only known once all three have run.

# Arrival states (December 2026)

Each level entry after the first level of a run rolls the state the level is
in when the player arrives (`Sim::rollArrival`, `updateArrival`,
shared/sim/arrival.cpp). The same level plays differently from run to run.

- **The roll is `ih(level, visit, world.seed ^ 0x51A7E00D)`**, `(h >> 8) % 10`:
  0-3 is `Arrival::Plain`, the rest a state the level supports. Levels with
  blackouts and a hunter (0, 1, LEVEL FUN, the theater, the casino) split
  4-6 `PowerOut` and 7-9 `Followed`; Level 94 is `Dusk`; the Poolrooms
  `Stirring`. The first level of a run (`LEVEL_DEPTH` 0) is always Plain.
  Over 2,000 seeds: 38-42% plain on each level. No rng stream is drawn.
- **It is applied the tick after `applyLevel`**, when `levelEntries` differs
  from `arrivalEntry`, before `updateAmbience` and `updateEntity`. On the
  title screen nothing is rolled.
  - `PowerOut`: `blackoutEnd` is `now + ARRIVE_DARK` (120 s), `powerCut`
    false, and `nextBlackout` at least 45 s after it. The use key at a
    breaker panel ends it, as for any blackout. Under `noBlackout`
    (captures) it is Plain.
  - `Followed`: a hidden hunter's `nextSpawn` is pulled to `ARRIVE_FOLLOW`
    (6 s) at most. `updateExits` sets it to 30 s, and the roll runs after.
  - `Dusk`: `sky.t` is `DAY_TIME - ARRIVE_DUSK`, so dusk starts 10 s in.
  - `Stirring`: `lurkWake()` is `ARRIVE_STIR` (1 s) instead of `LURK_WAKE`.
- **The HUD** (`arrivalCard`, `arrivalHint` in port/hud.cpp): the escape card
  adds a line in red under "LEVEL n OF 7" ("THE POWER IS OUT HERE",
  "SOMETHING FOLLOWED YOU THROUGH", "NIGHT IS COMING", "SOMETHING IN THE
  WATER IS AWAKE"), and after the card a pulsing line at `hud(96)` says what
  to do, until `arrivalT` reaches `ARRIVE_SHOW` (14 s).
- walk-l0-l2.trace plays back unchanged. A recording whose run rolls a
  state on a level it reaches would record it like any other change.
  No core change, so the contract goldens are unchanged.

# A run is one descent (December 2026)

The twelve-doubloon escape is gone (it was "The escape is a choice at the
door", November 2026). A run goes through the levels in `EXIT_NEXT` order,
and the last level's exits lead out. docs/run-structure.md has the plan and
the slices still to come.

- **`finalLevel()`** is `LEVEL_DEPTH[level] == NLEVELS - 1`: LEVEL FUN.
  Walking through an exit there calls `winRun` instead of `applyLevel`
  (`updateExits`). `wayOpen()` is `finalLevel()`, so the exits glow green and
  the hunter guards one there (next section). The use key no longer escapes.
- **Every level has a way on** (`Sim::updateWayOn`, shared/sim/wayon.cpp).
  On each level entry a breadth-first search by `canStep` from the arrival
  cell, on storey 0 (`StoreyScope`), `WAYON_CELLS_TICK` (160) cells a tick,
  out to `WAYON_MAX` (60) cells of path. Among cells `WAYON_MIN` (40) to 60
  cells of path away, the usable edge with the lowest hash of the edge and
  `pickupSalt` becomes an exit through core's `World::placeExit`; failing
  that, the farthest usable edge found. Usable (`wayOnEdge`) is the
  generator's test for its exits: solid, solid either side along the wall,
  not protected (`World::edgeProtected`), bare (`wallEdgeBare`), plain floor
  at one height on both sides with no prop, pillar, pool, flight, hole,
  Manila Room or auditorium.
- **On Levels 0, 1 and LEVEL FUN the band prefers another district**
  (`wayOnRank`, December 2026; slice 4 of docs/level-generation.md): a cell
  in a district of another kind than the arrival chunk's ranks over another
  district of the same kind, which ranks over the arrival district; the hash
  only orders edges of one rank. In 300 arrivals per level the way on was in
  another district in all, of another kind in 98-100% (69-74% and 43-51%
  before). Once the arrival card is gone and 2 s in, the note line says
  which district and which landmark to listen for (`WAYON_NOTE`).
- **The note line fades in from `Sim::deckNoteLen`**, the length the note
  was set to, caught in `updateTapeDeck` when `deckNoteT` rises or
  `deckNote` changes. The HUD timed the fade-in from 2.6 s, so a note set
  for longer (the district names at 3.5 s, this one at 5 s, and ten
  others) stayed invisible until 2.6 s were left.
- **`World::placedExits`** is an overlay like `shutDoors`: `wallNVal` and
  `wallWVal` return `WALL_EXIT` for it after the `shifted` test, so the
  mesher, collision, sight, `scanExits` and the phone's search all see an
  exit. `placeExit` rebakes both chunks; `unloadAll` clears it.
- **Measured** (scratch test, 7 levels x seeds 1337, 7, 99, 5, 42): every
  case placed in the 40-60 band, 38-98 m from arrival in a straight line,
  in 26-45 ticks, the slowest tick 0.38 ms. Walking through each went on
  to `EXIT_NEXT`, and on LEVEL FUN ended the run.
- **The exit tone hears it across the level**: `exitCue` takes the louder
  of the nearest exit within `EXIT_HEAR_M` and the way on within
  `WAYON_HEAR_M` (200 m), the same curve, `EXIT_THROUGH` out of sight
  (`wayOn.los` is tested in `scanExits` within 64 m only).
- **The HUD**: the arrival card says "LEVEL n OF 7" (from `LEVEL_DEPTH`),
  the death card the level number reached, and the last level says for 14 s
  (`Sim::levelT`) that its exits lead out. The doubloon line has no "/ 12".
- No rng (the hash is `ih`), no new `Sfx`, nothing in the trace digest.
  walk-l0-l2.trace plays back unchanged.

# The left pack (December 2026)

A death keeps what the player carried, in one pack on the level of the death
(`Sim::leavePack`, `updatePack`, `considerPackCell`, `placePack`,
shared/sim/pack.cpp; slice 4 of docs/run-structure.md). Nothing else carries
between runs but the records.

- **What it holds** (`LeftPack`, sim.h): `coins`, `almond`, `tapes`, `keys`
  and `revolver` (`hasRevolver`). Flares, ammo and battery are full at every
  run start, so they are not kept. `leavePack` runs in `dieRun` before
  `beginDescent`; a win does not touch it. A death before the pack is taken
  replaces it, with nothing if nothing was carried (`LeftPack::any`).
- **Where**: `cells`, the straight distance from the arrival cell
  (`wayOn.si/sk`) to the death point in cells, clamped to `PACK_MIN_CELLS`
  (6) .. `PACK_MAX_CELLS` (`WAYON_MIN - 2`, 38). A new run has a new seed,
  so the maze is not the one the player died in. On the run's first arrival
  on that level (`world.visit == 0`), `updateWayOn`'s search calls
  `considerPackCell` for every cell it reaches: among open cells (`packCell`:
  no prop, pillar, pool, stair, hole, `VF_KEEP`, `VF_NOWALK`, Manila Room or
  auditorium) at exactly `cells` of path, the lowest hash of the cell with
  `pickupSalt`; failing that, the farthest open cell short of it.
  `placePack` puts it up to 0.4 m off the cell's centre on storey 0, with a
  hashed facing. Scratch test, 7 levels x seeds 1337, 7, 99 x targets 6, 20,
  38: placed 63 of 63, 62 at exactly the target, one at 5 of 6.
- **Taken** (`updatePack`, after `updateWayOn` in `Sim::step`) within
  `PACK_REACH` (0.9 m) of it on storey 0, within 1.5 m of its height, in line
  of sight. Everything is added at once; a revolver gives `hasRevolver` and
  full ammo. `Sfx::GiftOpen` at 0.8 and a click; `packLine` names the
  contents for `packFoundT` (4 s).
- **Saved in the records file** (`Records::pack`), as a line appended after
  the numbering field: level + 1 (0 for none), coins, almond, tapes, keys,
  revolver, cells. A file without the line has no pack. `leavePack` and the
  take set `recordsChanged` only under `keepRecords`, so captures do not
  write it; captures still load it, so a records file in the capture's
  `$HOME` puts a pack in the capture (that is how the PR's capture was made).
- **The trace header carries it** (`packLevel` .. `packCells` in
  `startFields`). Older traces omit them and replay with no pack. Without
  this, a recording made with a pack in the player's records would not
  replay.
- **Drawn by `simScene`/`sceneDraws`** as `SceneKind::Pack` within
  `SCENE_PICKUP_CELLS` (14 m on each axis), on storey 0: an olive rucksack
  from axis-aligned cubes (0.32 x 0.20 x 0.40 m and a rounded top), with
  flap, pocket and straps overlapping the body by a few mm so no faces share
  a plane, under `findGlowDraws`. `yaw` picks one of four facings.
- **The HUD**: "your pack · N m · direction" at `sh - hud(286)` while it
  lies on the current level and storey 0, then the contents for 4 s; the
  escape card adds "YOUR PACK IS ON THIS LEVEL"; the death card says where
  it is left and what it holds, or "you carried nothing. no pack is left."
- No rng (the placement is a hash), no new `Sfx`, nothing in the trace
  digest. walk-l0-l2.trace has no death and replays unchanged.

# The level clock (December 2026)

The longer the player stays on a level, and the deeper it is, the sooner the
hunter comes back (`Sim::pressure`, `Sim::hunterGap`, sim.h; slice 2 of
docs/run-structure.md, which has the numbers).

- **Pressure is exactly 1 for `PRESSURE_GRACE` (45 s) after arrival**, then
  rises by `PRESSURE_RATE` (0.25) + `PRESSURE_DEPTH` (0.10) x
  `LEVEL_DEPTH` per minute, to `PRESSURE_MAX` (4). `levelT` is reset with
  the way on's search (`updateWayOn`), so it counts from the first tick on
  the level.
- **Only the waits set when the hunter goes away are divided**
  (`hunterGap`): stalk timeout, lost search, flee, death, a braced door it
  gives up on, a storey change it does not follow. The `grng` draws stay,
  so the stream is unchanged. A new place that sends the hunter away after
  an encounter should go through `hunterGap`; an arrival timer or a call
  that pulls the spawn forward should not.
- **The grace keeps walk-l0-l2.trace unchanged**: it spends under 20 s on
  each level. `entNextSpawn` is in the digest, so a grace under that would
  change it.
- The note line announces pressure 1.5 and 2.5 once each per level
  (`pressureWarned`). It needs no platform code.

# Clark's flintlock (November 2026)

On Level 0 a chasing Clark can shoot the player (`Sim::updateFlintlock`,
shared/sim/flintlock.cpp; `PISTOL_*` and `Sim::Flintlock` in sim.h).

- **When he aims**: in a chase, after `PISTOL_FIRST` (5 s; any state but
  Chase puts the wait back to it), with the player `PISTOL_NEAR`..`PISTOL_FAR`
  (6-18 m) away, not hidden, within 1.4 m of his height and in his line of
  sight, and with no lunge or stagger running. The aim lasts `PISTOL_AIM`
  (1 s): `Sfx::Click` at 0.45 (the cock), a fear spike, a glint at
  `pistolMuzzle()` and the HUD line "he is aiming at you · get out of his
  sight". Sight lost during the aim lowers it; he aims again `PISTOL_REAIM`
  (1.5 s) later.
- **He stands still while he aims and for `PISTOL_RECOVER` (0.6 s) after the
  shot**: `updateFlintlock` puts him back at `holdX/holdZ` after
  `hunterChase` has moved him, and runs before the gait in `updateEntity`,
  so his walk cycle and footsteps stop too. Without the stand after the shot
  he walked through his own smoke at once and his billboard, which writes
  depth over its whole quad, hid it.
- **The shot**: `Sfx::Shot` at 0.62. Inside `PISTOL_SURE` (9 m) it hits;
  beyond, a player moving at `PISTOL_DODGE` (4.2 m/s, a sprint) or faster
  dodges it. A hit is `hurtPlayer(PISTOL_HIT)` (0.3), with its push and
  grace; a hit during the grace, or a dodge, is a miss ("the ball goes past
  you."). Then `PISTOL_RELOAD` (14 s). No rng, so `grng` is not moved.
- **Drawing is shared** (port/draw.cpp, after the hunter's sprite): the
  glint, the flash (`PISTOL_FLASH`, 0.1 s) and four smoke puffs
  (`PISTOL_SMOKE`, 1.6 s). The flash lights the room through the flare light
  in `frameLight` when no flare burns and the player's own muzzle flash is
  out. It needs no platform code.
- **It resets per level entry** in `updateFlintlock` (`pistolEntry`), not in
  `applyLevel`, so a chase's first tick on a new level starts with
  `PISTOL_FIRST`.
- No new `Sfx`, no new input, and the new fields are not in the trace
  digest. walk-l0-l2.trace has no chase and plays back unchanged.

# The hunter guards the way out (November 2026)

On the last level (`wayOpen`, which until December 2026 was 12 doubloons
carried), the hunter's next spawn waits beside the way on (`wayOn`), or the
nearest exit the exit tone has found (`nearExit`),
and stays there instead of following the player (`Entity::guarding`,
`Sim::hunterGuard`, the stalk block in `updateEntity`, shared/sim/hunters.cpp).

- **The spawn** (top of `spawnHunter`): when the player is
  `GUARD_SPAWN_MIN` (14 m) or more from the exit, the first of five spots
  (the exit point and 2.5 m either way on each axis, through
  `findOpenSpot`) within 4 m of it that the player cannot see and that is
  not indoors. It draws nothing from `grng`, so a run below 12 doubloons
  spawns exactly as before. No spot fits: an ordinary spawn.
- **The call**: the tick the way opens (`wayWasOpen`, in `updateEntity`), a
  hidden hunter's `nextSpawn` is pulled to `GUARD_CALL` (6 s) at most, with
  the note "something has gone to wait by the way out."
- **Guarding** is a stalk (`EState::Stalk`, so every place that tests the
  state is unchanged) that walks back to its spot when more than
  `GUARD_LEASH` (3.5 m) off it and otherwise stands, and never times out
  (`STALK_TIME` does not apply). It chases on sight inside `GUARD_SIGHT`
  (22 m; `DARK_SIGHT` in shadow; not a hidden player, not one crouched more
  than 7 m away), or when the player's own noise reaches it. A noise that
  is not the player's own (`loudestNoise` at another point: a tossed
  doubloon, a set-down deck, a door the player is not at) within its radius
  sends it to search there (`hunterNotice`, Chase), which ends the guard.
  Dropping under 12 doubloons ends it too.
- **`loudestNoise` reports one noise**, the loudest. A ringing phone (18 m)
  anywhere outranks a tossed doubloon (16 m) beside the guard, so the lure
  fails while a phone rings. The chase has the same limit.
- No new `Sfx`, input or rng. walk-l0-l2.trace never holds 12 doubloons and
  plays back unchanged.

# Phantoms at low sanity (November 2026)

Below `PHANTOM_BELOW` (0.6) sanity, with the hunter `Hidden`, the level's
hunter is shown standing still at the edge of the view (`Sim::phantom`,
`updatePhantom`, `placePhantom`, shared/sim/place.cpp). It is not an entity:
nothing hears, routes or catches through it.

- **Placement:** `PHANTOM_NEAR`..`FAR` (9-16 m) out, 30-48 degrees to a
  random side of the forward, through `findOpenSpot`, in line of sight, not
  indoors on Level 94, and outside `PHANTOM_LOOK_COS` (so never where the
  player is already looking). Six tries, three draws each; none fits, it
  tries again in 3 s.
- **It goes** when the player looks within `PHANTOM_LOOK_COS` (0.94, about
  20 degrees) of it with line of sight for `PHANTOM_LOOK_TIME` (0.25 s),
  comes within `PHANTOM_CLOSE` (6 m), after `PHANTOM_LIFE` (6 s), or when it
  is no longer allowed (the hunter came out, sanity recovered). Seen or
  approached, it sets `whisperT` (1.5 s of the whisper bed).
- **Gaps:** `PHANTOM_GAP_MAX` (40 s) at 0.6 sanity down to `PHANTOM_GAP_MIN`
  (14 s) at zero, plus up to 12 s.
- **`phantomRng` is its own stream**, reseeded from the seed, level and visit
  whenever `levelEntries` changes (checked in `updatePhantom`, so
  `applyLevel` is untouched). It never draws from `grng`; the regression
  checks the state is unchanged across a placement.
- **Drawn by `sceneDraws`** (`phantomSprite`, port/sprites.cpp): the
  hunter's sheet for the level, face row, frame 0, faded in over 0.5 s and
  out over 0.3 s, lit by `lightAtCPU` without the hunter's dark area. It is not in `actorSprites`, so
  it casts no shadow.
- walk-l0-l2.trace never drops below 0.6 sanity and plays back unchanged.

# Clark's parrot (December 2026)

Level 0 has a second figure, a scout that calls Clark (`Sim::updateParrot`,
`Sim::Parrot`, shared/sim/parrot.cpp; `PARROT_*` in sim.h). It never
attacks.

- **Arrival**: `PARROT_FIRST` + 0..`PARROT_FIRST_SPAN` (45-85 s) of sim time
  after each level entry (reset when `levelEntries` changes, checked in
  `updateParrot`, so `applyLevel` is untouched), 18-30 m off and out of the
  player's sight (`spawnParrot`, 12 tries through `findOpenSpot`; none
  fits, again in 5 s). Level 0 only. A storey change sends it away for
  `PARROT_GAP / 2`; it does not follow the player up or down.
- **Flight**: `PARROT_Y` (2.2 m) over `groundAt`, at `PARROT_FLY` (3.2 m/s),
  to roam targets 6-16 m off (one in three around the player), through
  doorways by `pathStep`, `collideCircle` at 0.2 m.
- **Sight** (`parrotSees`): all round, `PARROT_SIGHT` (14 m), half crouched,
  `PARROT_SIGHT_LIT` (20 m) with the flashlight on, none when hidden, within
  1.5 m of the player's height, with line of sight. While it sees the player
  it hovers facing them and `spotT` builds; it drains at half rate.
- **The call**: at `PARROT_SPOT` (1.2 s) it squawks, raises fear to 0.6 and
  calls `callHunter` (spawn if hidden, then chase with `hunterNotice`), the
  step the Usher's whistle takes. For `PARROT_CALL_TIME` (12 s) it follows
  the player `PARROT_KEEP` (4.5 m) off at `PARROT_FOLLOW` (3.8 m/s) and
  squawks every `PARROT_SQUAWK_GAP` (2.5 s); each squawk is `PARROT_NOISE`
  (22 m) at the parrot for `PARROT_NOISE_TIME` (0.6 s) in `loudestNoise`,
  and calls `callHunter` again while it sees the player. Out of sight
  `PARROT_LOSE` (3 s) ends it early. Then `PARROT_REST` (25 s) without
  spotting.
- **The lure**: a tossed doubloon's first landing (`coinNoiseT` just set)
  within `PARROT_LURE_M` (16 m) in its sight sends it there (`Peck`). Within
  0.5 m it drops to 0.3 m over the floor for the rest of `PARROT_PECK`
  (10 s), then takes the `coinsWorld` doubloon nearest the landing within
  2 m (a bounce can carry it on) and rests.
- **A shot**: weapons.cpp tests a 0.4 x 0.3 m box round it as target 3.
  One round: `Sfx::Squawk` at 0.7, `Sfx::Hit`, a doubloon on the floor
  under it, 12 feathers (`Parrot::feathers`, from an `Rng` seeded by the
  seed and its position), and it is back `PARROT_GAP` (70 s) + 0..30 s
  later.
- **`updateParrot` runs before `updateEntity`** in `Sim::step`, so a call
  is acted on in the same tick.
- **`parrotRng` is its own stream**, reseeded per level entry. Only
  `callHunter`'s spawn draws from `grng`. walk-l0-l2.trace spends about
  19 s of sim time on Levels 0 and 1, so it never meets the parrot and
  plays back unchanged.
- **`parrotSquawk` takes `rate`, not `pitch`**: a parameter named `pitch`
  shadows `Sim::pitch`, which `tools/core-check.sh` refuses.
- **Drawn by `sceneDraws` from shapes** (port/draw.cpp, after the Usher): a
  red body and head, a white face, eyes, a dark beak (a cone), a red tail
  tipped blue, and wings of a yellow inner and blue outer segment that beat
  with `Parrot::flap` (11 rad/s flying, 7 hovering, folded on the floor),
  lit by `propLum`. The feathers are small cubes fading over their last
  0.8 s. It needs no platform code and no new texture.
- **`Sfx::Squawk`** (3 variants, port/sounds.cpp): eight harmonics on a
  rising and falling fundamental, amplitude-modulated at 70-85 Hz, with
  resonated noise, clipped by `tanh`. It sits after `PhoneVoice` in the enum,
  not at the end; nothing after it plays in walk-l0-l2.trace.
- The HUD says "a parrot is watching you", "the parrot is calling him ·
  shoot it or get out of its sight" and "the parrot went for the doubloon"
  at `sh - hud(236)`.

# Distant one-shots (October 2026)

Levels 0, 1, 3 and 4 play a muffled one-shot at intervals from a random
bearing: `Sfx::FarDoor`, `FarClang`, `FarKnock`, `FarPop`. Level 2 has none.

- **`LevelRules::distant`** (core/level_rules.h) says which sound a level
  plays. `Sim::updateDistant` (place.cpp) picks the time, variant, bearing,
  pitch and volume: first 20-70 s after entering, then every 35-85 s, the gap
  scaled down to 45% at zero sanity. None on the title and death cards or in
  the Manila Room.
- **It draws from `distantRng`, never `grng`.** grng decides blackouts and
  spawns, so drawing from it would move those, and every capture and trace
  with them. `distantRng` is seeded per level and visit in `applyLevel`. It
  draws its five numbers whether or not the sound is skipped, so a skipped
  sound does not change the next one. The regression checks both.
- **The filtering is baked into the clip.** raylib cannot
  filter a one-shot, so `farAway` (port/sounds.cpp) applies a two-pole
  low-pass, a 30 Hz DC block and a Schroeder reverb when the clip is made.
  Each clip's loudest 100 ms sits 0-6 dB(A) over a carpet footstep, before the
  play volume of 0.32-0.54. Without the DC block the door clip had a 3%
  offset.
- **A local named `pitch` in the sim shadows `Sim::pitch`.**
  `tools/core-check.sh` (clang's `-Wshadow`) catches it. The playback rate is `rate`.
- walk-l0-l2.trace was re-recorded. The previous code's replay of the new one
  first differs at frame 89, in the sound only.

# Mantraps on Level 0 (December 2026)

Level 0 has steel jaw traps open on the carpet (`Sim::trapAt`,
`updateTraps`, `trapHunter`, shared/sim/traps.cpp).

- **Where a trap is, is one hash** of the cell with `pickupSalt` (level,
  visit, storey): one open floor cell in `TRAP_ODDS` (150), placed up to
  0.45 m off the cell's centre. Not on a prop, pillar, pool, rotten patch,
  the Manila Room, a stair, hole or feature margin (`VF_KEEP`, `VF_NOWALK`),
  or a cell whose `pickupAt` is not `None`, so it never hides an item.
  Level 0 only. 85-97 in 64 chunks at seeds 1337, 7 and 99 (about 1.4 a
  chunk).
- **The player's feet within `TRAP_R` (0.26 m) of an armed trap spring it**,
  only while `grounded`, so a jump clears one. It is `hurtPlayer(TRAP_HIT)`
  (0.2) from the player's own position, so there is no push; the player is
  held for `TRAP_HOLD` (3 s), and each jump press takes `TRAP_PRY` (0.3 s)
  off. While held, `Sim::step` clears the movement and jump input before
  `updateMovement`, and `updateTraps` (after movement) puts the feet back.
  A snap is a `TRAP_NOISE` (24 m) noise for `TRAP_NOISE_TIME` (0.6 s) in
  `loudestNoise`. From full health one trap starts the bleeding (0.8 is
  under `BLEED_BELOW`).
- **The hunter springs them too**: his feet within `TRAP_HUNTER_R` (0.32 m)
  in Stalk, Chase or Flee. `trapHunter` runs after `updateFlintlock` in
  `updateEntity` and holds him where he was caught for `TRAP_PIN` (4 s),
  with no lunge. He can still aim the pistol. He does not route round
  traps.
- **Crouched past `LOCK_CROUCH`, the use key springs one within
  `TRAP_REACH` (1.2 m)** at `TRAP_SPRUNG_NOISE` (8 m). It is first in
  `useWhatIsNear`. A tossed doubloon in flight or at rest within
  `TRAP_COIN_R` (0.35 m) springs one at full noise, a lure.
- **No trap within 3 m of where the player arrives is armed**: on the tick
  after a level entry (`trapClear`), as the chalk is laid, because
  `applyLevel` runs before the player is placed. A capture standing within
  3 m of a trap shows it sprung.
- **Sprung traps are kept per visit and storey** (`trapsSprung`, keyed by
  `cellKey`), cleared when `levelEntries` changes. No rng: `grng` is not
  moved.
- **Drawn by `sceneDraws` within 20 m** (port/draw.cpp, before the
  Mannequin): a rust stain, a pan and trigger bar, two half rings of bar
  with teeth, looped springs, a chain and a stake, lit by `propLum`. Sprung,
  the half rings stand upright. It needs no platform code.
- **`Sfx::TrapSnap`** (`makeTrapSnap`, port/sounds.cpp) sits after
  `DrainStart`, not at the end, so it does not touch the lines open PRs
  append to; nothing after it plays in walk-l0-l2.trace.
- The HUD line above the use line says "a mantrap · crouch (CTRL) to spring
  it", "E · spring the trap", or while held "a trap has your foot · tap
  SPACE to prise it open".
- **A local named `grounded` shadows `Sim::grounded`** (`tools/core-check.sh`,
  `-Wshadow`). Read the member: it is false mid-jump.
- walk-l0-l2.trace steps on no trap and plays back unchanged. No core
  change, so the contract goldens are unchanged.

# Moth swarms at the lights (December 2026)

On the Smiler's levels (Level 1, the theater, the casino) the lights keep the
Smiler away, and some of them have a swarm of moths under them
(`Sim::mothSwarmAt`, `updateMoths`, shared/sim/moths.cpp). The moths are the
game's own, not the wiki's Deathmoths, so CREDITS.md has no row for them.

- **Where a swarm is, is one hash** of the fitting's grid index with
  `pickupSalt` (level, visit, storey): one working fitting (no gap, not dead)
  in `mothOdds()`, which is `MOTH_AREA` (600 m2) over the grid pitch squared,
  rounded: 4 on Level 1's 12 m grid, 9 on the 8 m grids. It hangs
  `MOTH_HANG` (0.35 m) under the luminous plane. Seeds 1337, 7 and 99 over 64
  chunks: 1.0-1.4 a chunk on Level 1, 0.7-0.8 in the theater (auditoriums
  have no fittings), 1.4-1.6 in the casino. None on other levels.
- **What disturbs one**, checked over the 3 x 3 fittings round the player,
  with line of sight: within `MOTH_DISTURB` (2.4 m) moving faster than
  `MOTH_CALM` (2.2 m/s), so a crouched walk (1.9) gets past and a walk (3.6)
  does not; or the flashlight on within `MOTH_LAMP_R` (6 m) pointed within
  `MOTH_LAMP_COS` (0.94) of it. In a blackout (`blackoutCur` < 0.5) the swarm
  sits on the ceiling and only a lit flashlight within 6 m disturbs it,
  wherever it points.
- **A disturbed swarm** flies at the player's head at `MOTH_SPEED` (4.6 m/s;
  a sprint is 6.8) for up to `MOTH_CHASE` (7 s). Within `MOTH_BITE_R` (1 m)
  it calls `hurtPlayer(MOTH_HIT)` (0.06) from the player's own spot, so no
  push; `HURT_GRACE` limits it to about five bites (0.3 of health) a chase.
  It is a `MOTH_NOISE` (12 m) noise at the swarm in `loudestNoise`, so it
  calls the Smiler.
- **It gives up** after `MOTH_LOSE` (1.5 s) without line of sight (a shut
  door, a corner), at the end of the chase, or for a burning flare within
  `MOTH_FLARE_R` (12 m) in its sight, which it circles until the flare is out.
  Then it flies home, at most 6 s (walls can stop it), and cannot be
  disturbed for `MOTH_REST` (15 s). One swarm is out at a time.
- **It moves through `collideCircle`** (radius 0.2 m, feet 0.4 m under it), so
  walls and shut doors stop it and furniture does not.
- **Drawn by `sceneDraws` within 3 fittings** (port/draw.cpp): 44 particle
  billboards a swarm, 9 x 5 cm with the width beating at 9-20 Hz, grey-brown
  lit by `propLum`, writing no depth. At 4 cm and pale they were 3 px dots
  that did not show against a lit ceiling.
- **`Sfx::MothFlutter`** (`makeMothFlutter`, port/sounds.cpp): wingbeats and
  knocks on a tube, 0.8 s, played every `MOTH_BUZZ_GAP` (0.35 s) while a swarm
  is out and every 0.7 s within `MOTH_HEAR` (7 m) of a resting one. It sits
  after `TrapSnap`, not at the end.
- The HUD says "moths at the light · walk slowly past, keep the torch off it"
  near a resting swarm and "moths · outrun them, shut a door between, or
  throw a flare" while one is within 3 m. It shares Level 0's mantrap line.
- **walk-l0-l2.trace was re-recorded** (KEY_HOLD=2; 207 frames on Level 0,
  90 on Level 1, 22 on Level 2): its Level 1 walk passes a resting swarm, and
  the flutter changed its `audioHash` at frame 251. No rng; `grng` is not
  moved. No core change, so the contract goldens are unchanged.

# Drawing from shared/port (October 2026)

- **Per-frame lighting is `frameLight` and per-frame drawing is
  `sceneDraws`** (shared/port/draw.h). render.cpp draws from them (checked:
  0 pixels differ over seven captures against the inline code they
  replaced). Anything new that render.cpp draws around the chunks goes
  there, so the regression harness and scratch tests can check it with no
  window.
- **The HUD is `hudDraws`** (shared/port/hud.h): text, rectangles, gradients
  and a dot in window pixels, drawn by render.cpp. The caller measures text
  (`HudMeasure`: `MeasureText`), so centred lines centre on the font that
  draws them. The move was checked by running main's `renderUI` against
  logging stubs over 200,000 random sim states (5.9 M draws, none differ). To
  redirect raylib calls, use object-like macros (`#define DrawText logText`).
  A function-like macro breaks on braced colours, whose commas count as
  arguments.

# Camcorder and recovered tape (October 2026)

The camera is never held (removed 31 October 2026: no V, no CAM button, no
viewfinder, zoom, night shot or infrared lamp). It records the whole run, a
small REC mark (`Camcorder::recMark`) sits in the top left in play, and the
tape plays back on the death card.

The code: shared/port/camcorder.{h,cpp} (`Camcorder`: interference, the
tape's frames and sounds, the playback clock, the clips, the REC mark and the
playback's OSD as `HudDraw`s) and web/src/camcorder.{h,cpp} (`CamcorderReel`:
the reel, `TAPE_FS`, the sound handles).

- **The sim never sees the camera.** The tape reads the sim after each step
  and touches no input.
- **The REC mark hides while F3 is up**, which writes in the same corner.
- **The reel is one render texture, at most 2048 px on a side**, which is all
  WebGL 2 guarantees. A frame is 288 px on its long side and the reel holds
  64 of them, 4.3 s at 15 Hz; at 1440x850 that is 7 x 10 cells and 14 MB.
- **A frame is copied into its slot unblended** (`BLEND_CUSTOM`, ONE and
  ZERO). The scene target's alpha is below 1 wherever something translucent
  was drawn (decals, contact-shadow strips, water, glass), but the screen
  shows the colour regardless. Blending put colour times alpha on the tape,
  darker than what the player saw. Where nothing is drawn, a frame holds the
  level's clear colour.
- **`TAPE_FS` takes its coordinates from `gl_FragCoord`, not the quad.** It
  samples reel frames through `uCellA`/`uCellB` as uv rectangles with v up
  the picture. raylib's
  y runs down and a framebuffer's rows run up; `cellUV` converts.
- **Echoed sounds play on aliases** (`GameAudio::echo`, `LoadSoundAlias`). A
  raylib clip keeps the pitch it was last given. Setting the slow-motion
  pitch on the clip itself would carry it into the next run's footsteps,
  which the sim plays without `SET_PITCH`.
- **`Sim::DEATH_CARD` is 12 s (was 7)**, to fit the playback (about 6 s) and
  then the card. `DEATH_CARD_HOLD` is unchanged, so a key still skips it.
- **The camera requests its sounds; it does not play them.**
  `Camcorder::noises` is the list, drained by `CamcorderReel::playNoises`.
  `Hiss` means "unless already playing", which only the platform knows.
- **Call `fitReel` before the first tick, with or without a reel.** It sizes
  the list of frames, and `record` reads the oldest frame to trim the logged
  sounds; with no frames that divides by zero. The Web build fits it again on
  a resize.
- **The move to shared/port was checked call for call.** main's
  camcorder.cpp (renamed with `-DCamcorder=CamcorderOld`) and the new code ran
  side by side over 1.31 M random ticks (2,000 runs, with deaths, playbacks,
  resizes and a failed reel), logging every raylib call, sound, echo and
  light. None differed, and each of ten small changes planted in the new code
  was caught.
- **The eye sees a clean picture** (`POST_FS`, December 2026; it saw a
  lighter tape from 31 October). Fear brings back TAPE_FS's line wobble,
  chroma smear, lifted blacks, scanlines, block noise, tracking band, head
  switching and dropouts, each scaled by `uFear`; at no fear only a fine
  grain in the dark is left. On the death card `TAPE_FS` replaces the post
  pass as before. The numbers are its own, not shared with TAPE_FS, so
  tuning the tape does not move the eye.
- **The tape's interference reacts to the hunter.** At frame 40 of a
  seed-1337 Level 0 capture the tape is torn because Clark has spawned about
  12 m away, out of sight. That is intended, not a shader bug.

# Checks on the shared code (September 2026)

- **The sim includes `fp_strict.h`, as core does.** Without it (or the
  compiler flag) a trace replayed with gcc or clang at `-march=native`
  diverged at frame 31.
- **Traces** (`BACKROOMS_RECORD=path`, `./replay path`, shared/sim/trace.h)
  record every input the sim gets and a digest of its state each frame.
  `./replay` feeds the inputs back and fails at the first frame whose state
  differs. A new `InputFrame` field must go into `inputFields` in trace.cpp,
  or it is not recorded. `tests/traces/walk-l0-l2.trace` is the golden
  recording. A change that alters the sim on purpose re-records it with
  `tools/record-trace.sh` (needs xdotool) and says so in the commit.
- **xdotool taps are shorter than a frame.** At the sandbox's 2-3 fps a
  `xdotool key` press and release land inside one poll and raylib never sees
  the key. Hold every key across a frame (record-trace.sh's `key`).
- **A run starts through `SimStart`** (shared/sim/start.h). `Game::init` fills
  it from the BACKROOMS_* settings and calls `simBegin`, `enterLevel` and
  `simPlace`; a replay calls the same three.
- **The records file format is shared/sim/records.h** (moved from game.cpp
  unchanged and checked on 80,001 valid, truncated and corrupted files).
- **A capture's spawn spot is chosen before any level is entered.**
  `simBegin` runs `findOpenSpot` in Level 0's maze at visit 0 on one storey,
  and the capture then stands at that spot in whatever level it enters. A tool that picks its spot in the
  final level's maze photographs somewhere else (the stairwell shot did).
- **`mapdump --cells N` with an even N overflowed a buffer** (the window is
  `-half..half`, one more than N) and aborted with "double free or
  corruption". It now rounds up to odd.
- **The revolver's placement and pose are in shared/port/held.cpp**
  (`heldWeapon`, `revolverPose`), read by render.cpp and revolver.cpp.
- **The sound clips are PCM from shared/port/sounds.cpp** and the ambience
  bed is shared/port/ambience.cpp. sfx.cpp, audio.cpp and `GameAudio` only
  load them into raylib. A new `Sfx` gets its row in `clipSpec`/`clipPcm`
  (or `clipRecording`).
- **The chunk mesher is shared/port/chunk_mesh.cpp** (October 2026). It moved
  from web/src/world_mesh.cpp together with its builder (`MB`, now
  `Vec3`/`Vec2`/`Rgba` and no `bake()`), the fixtures atlas table (port/atlas.h:
  `FIXTURES`, the vending door rects, `vendUV`, `FLOOR_TILE_M`,
  `WALL_TILE_M`, `wallTileV`) and the party colours (port/palette.h,
  `PARTY_RGBA`). Checked by dumping every array of 686 baked chunks (5 levels,
  2 visits, 3 storeys) before and after: identical bytes, object meshes too.
  port's white is `RGBA_WHITE`, because raylib defines `WHITE` as a macro
  and web/src's files see both. texdump links port/atlas.cpp for
  `FIXTURES`.
- **render.cpp draws loose objects from `simScene`** (shared/port/scene.cpp):
  pickups, crates, the set-down deck, coins, balloons, confetti and chalk, in
  the same order and at the same distances (`SCENE_*`) as before. Flares,
  impacts and the actors are still drawn from sim state.
- **A `SceneItem`'s yaw turns +x toward +z; raylib's `MatrixRotateY` turns
  the other way.** So the spins of cans, crates and the deck are stored
  negated and render.cpp undoes it.
- **The can and deck in hand are `heldCan`/`heldDeck`** (shared/port/held.cpp),
  moved from render.cpp's `drawDrinkCan`/`drawHeldDeck` and checked bit for
  bit against the old code over 200k states. port/draw.cpp's `heldDraws` turns
  them into draws.
- **The hunter's pose is in shared/port/sprites.h** (`hunterSprite`: sheet,
  walk frames, row, size, fade).
  port/draw.cpp reads them and lights and fogs them; checked
  against the old inline code over 169k poses. The sheet layout
  (`ENT_FRAMES`, `ENT_FRAME_W`, `EntRow`, ...) is port/sheets.h, which
  textures.cpp paints to.
- **The layout golden (`tests/golden/layout.txt`) prints every field**, so an
  uninitialised field shows up as a line that changes from run to run.
  `Fixture::end` was garbage for most kinds until it was zeroed. A new field
  needs a value for every kind.

# Core library (September 2026)

The generator is a library with no raylib in it, so an engine port can reuse
it (docs/migration.md has the layers and their status).

- **`shared/core/` includes only itself and the standard library.** It holds
  the math types (`Vec2`, `Vec3`, `TAU`, `clampf`), hashes and noise
  (`hash.h`), the per-level rules (`level_rules.h`: wall height, light pitch,
  storey pitch, name, which tubes work, `EXIT_NEXT`), the world
  (`world.{h,cpp}`: generation, storeys, collision, sight, pathfinding, the
  occupancy grid) and the chunk layout (`layout.{h,cpp}`).
  `tools/core-check.sh` compiles each file alone with `-fno-exceptions
  -fno-rtti` and fails on any include outside the layer, raylib or GL. Run it
  after touching core. Platform code converts types with `toRl`/`fromRl`
  (`web/src/vec_rl.h`).
- **`./contract --check` is core's acceptance test** (`tools/sandbox-build.sh
  contract`). It compares generated chunks, query answers and wall changes with
  `tests/golden`, in under a second. Run it after touching core, with the
  mapdump set. Regenerate with `--write` only for a deliberate generator
  change, and say so in the commit (docs/migration.md, "Contract tests").
- **No fused multiply-adds in core.** Every build passes `-ffp-contract=off`,
  and each core .cpp includes `fp_strict.h` first, which sets the same by
  pragma. Without them, clang with FMA changed a `stairY` answer; a flipped
  noise threshold would change the maze. Never build core with fast math
  (docs/migration.md, "Floating point").
- **Core and the sim take sin, cos, exp, atan2 and hypot from
  `core/portable_math.h`, never from libm.** glibc's `sinf` is one ULP off the
  true value for 0.2% of floats and its `atan2f` for 16% of pairs, and other
  libms round differently again. The tube hash multiplies by 43758.5453 and
  then 53.7, so one ULP of sine moved a fitting's output by up to 0.42
  (switching re-recorded 5 lines of `layout.txt`). In the sim, one ULP of a
  yaw's cosine moves the player, and a trace replayed on a Mac would diverge
  there. `tools/core-check.sh` fails on any transcendental libm symbol in a
  core or sim object. The port (sound, poses, meshes) still calls libm, since
  nothing there affects game decisions.
- **`LevelCfg` extends `LevelRules`.** `LEVELS[lv].wallH` and
  `LEVEL_RULES[lv].wallH` are one number. Add a rule field to `LevelRules`, a
  look field (colour, fog, gloss, light output) to `LevelCfg`.
- **The mesher is `bakeChunkGeometry` in `shared/port/chunk_mesh.cpp`, and
  `ChunkData` holds no meshes.** It fills one `MB` per slot with plain arrays;
  the Web build's `bakeChunk` (web/src/world_mesh.cpp) uploads them as raylib
  meshes. `Game::chunkMeshes` (`ChunkMeshCache`) keys baked chunks by absolute
  storey and chunk.
- **Core appends to `World::staleChunks` wherever a chunk's geometry goes
  stale** (`unloadFar`, `unloadAll`, `rebuildChunk`, and so `shiftEdge` and
  `unlockEdge`), and every cache call drains that list first. Draw or ray-test
  a chunk only through `chunkMeshes.find`; a pointer kept across a world change
  can outlive its mesh. New core code that drops or invalidates a chunk must
  append to `staleChunks`, or the old meshes stay on screen and in GPU memory.
- **Numbers shared by collision and the mesher live in core/world.h**: the
  doorway opening (`DOOR_LO`, `DOOR_HI`, `DOOR_HEAD`), the pillar footprint,
  the rail size (`RAIL_T`, `RAIL_H`), the vending body (`VEND_HW`, `VEND_Y1`,
  depths, `vendFootprint`), `PROP_TURN`, `PROP_HASH_SALT`. textures.h reads
  the vending body from core.
- **The wallpaper's vertical mapping is state on the wall builder**
  (`WallBuilder::tileV`, `tallPaper` in chunk_mesh.cpp), set per bake. It used
  to be two file globals (`gWallV`, `gTallPaper`).

# Simulation and platform (September 2026)

The game rules live in `shared/sim/` as `Sim`. `Game` (game.cpp, render.cpp,
game_audio.cpp) is the raylib platform around it. docs/migration.md has the
interfaces.

- **The sim reads input only through `InputFrame`.** `Game::readInput` fills
  it once a tick from web/src/input.h, after the cursor is captured or
  released, so `playing` is what the rest of the tick sees. A new control is a
  field there and a line in `readInput`.
- **The sim never reads the clock.** `Sim::step(in, dt, now)` gets the tick's
  `GetTime()`. `captureTime` (BACKROOMS_TIME) fixes only what rendering sees.
- **Sound is a list of `AudioEvent`s, played in order after the step.** A
  raylib clip keeps its pitch, volume and pan between plays, and the rules rely
  on that, so a PLAY changes only the properties it flags. The tape voice, the looping
  recordings and the synth feed are events too.
- **The synth is fed once a tick, from `updateEntity`.** So it is not fed on
  Level 2 or the title screen, where that function returns early or does not
  run. The move kept this behaviour.
- **Flags the platform clears:** `shadowsStale` (`Game::updateOccupancy`),
  `dropAimLatch` and `recordsChanged` (`Game::finishStep`). `levelEntries`
  counts `applyLevel` calls; when it changes, `Game::syncLevelLook` applies the
  new level's surfaces and uniforms, after the step and before rendering.
- **shared/sim includes core and the standard library only.**
  - Its math is core's `Vec2`/`Vec3` and `sim_math.h` (`add`, `scale`,
    `normalize`, ..., `Ray3`, `Box3`, `RayHit`, `rayBox`). Each function uses
    raymath's formula in raymath's order, so results match the Web build to
    the bit.
  - Level numbers come from `LEVEL_RULES`, never `LEVELS`.
  - Colours are presentation: balloons and confetti carry an index below
    `PARTY_COLOURS`, and render.cpp looks it up in `PARTY`.
  - Convert at the boundary with `toRl`/`fromRl`. `tools/core-check.sh` fails
    on any other include.
- **Bullets hit level geometry through `SolidTracer`** (`MeshTracer` in
  game.cpp tests the chunk meshes). Actor bodies use `rayBox`, which follows
  raylib's `GetRayCollisionBox` step for step; the regression compares them on
  200k rays.
- **proof-shots' menu.png changes from run to run.** The title camera's pitch
  is `sin(GetTime() * 0.22)`, so the frame depends on how long 60 frames took:
  the same binary differed from itself by 26% of pixels under load. The world
  frames are fixed and must match to the pixel. One exception, cause not
  found (October 2026): lv0.png (and once beam.png) can differ between batches
  of the same binary by 5-6% of pixels, in the back wall's light, while six
  single `tools/shot.sh` runs all matched. Before blaming a change for an lv0
  or beam difference, re-shoot that frame a few times from both binaries.

# Chunk layout (September 2026)

`chunkLayout(world, cx, cz)` (shared/core/layout.h) decides what a chunk holds
besides its floorplan: props, wall and ceiling fixtures, light fittings and
the openings in its walls, in metres. `bakeChunk` builds each item and decides
nothing about where it goes. Walls, floors, ceilings, stairs and pools are in
the floorplan (next section).

- **A new decoration is decided in core and built in the mesher.** Add a
  `FixtureKind`, push it in `cellFixtures` (or the chunk-wide list), and build
  it in `addFixture`. Do not add a hash in chunk_mesh.cpp that decides whether
  something exists; the sim and tools would have to copy it.
- **Emission order is part of the output.** Fixtures are pushed in cell order
  and, inside a cell, in the order the mesher used to decide them. The mesher
  builds them at three points in its cell walk (`FixtureStage`: with the
  walls, on the pillar, in the service pass after the flights), then the
  chunk's own. Moving a kind to another stage reorders quads in a shared
  builder, which changes translucent blending and depth ties.
- **Which tubes work is a rule.** `dead`, `vary` and `faulty` are in
  `LevelRules`; `tubeHash` and `storeyHashOffset` are in core, and
  `lightAtCPU` calls them. The layout's `LightFitting::dead/output/faulty` come
  from the same hash.
- **The shader gets the hash's numbers written in.** `lhash` and `lightState`
  use `TUBE_HASH_*`, `TUBE_STOREY_SKEW`, `TUBE_OUTPUT_SPREAD` and
  `TUBE_STUTTER_SPREAD` (core/layout.h), inserted by `worldFragmentShader()`.
  Each prints as the shortest decimal that reads back as the same float:
  `lhash`'s 43758.5453123 reads 43758.547 in the compiled source, and both are
  43758.546875. The stutter's numbers (`TUBE_STUTTER_*`, `TUBE_BUZZ_*`) are
  inserted the same way, so `tubeStutter` and the shader use
  one set. A number used twice is replaced everywhere it appears
  (`TUBE_HASH_SCALE` scales all three hashes). A whole number prints as
  `10.0`, not `%g`'s `1e+01`.
- **Conduit groups cells with unsigned division** (`gi / CONDUIT_RUN` on a
  `uint32_t`), so a negative cell's group is not `fdiv`'s. Making it signed
  moves every conduit run west or north of the origin.
- `./mapdump --layout CX CZ` prints a chunk's layout (with `--level`,
  `--visit`, `--storey` as for the plan).

# Chunk floorplan (October 2026)

`chunkFloorplan(world, cx, cz)` (shared/core/floorplan.h) describes what a
chunk is built from: each cell's floor kind, height, pool, pillar and ceiling;
each north and west edge's wall, base and top, buried ends, void faces, and the
floor and ceiling either side; the risers and which cell draws each; Level 1's
dock lips; the ceiling as merged rectangles; soffits and bulkheads; the
flights' steps and the stairwell's landing; the Poolrooms' arches. The mesher
builds from it.

- **A new floorplan rule goes in core; the mesher only reads it.** Which cell
  draws a shared riser, which edges get a bulkhead, how the ceiling is merged:
  each is decided in floorplan.cpp. Do not test `vflag`, `elev`, `wallNVal` or
  `floorY` in chunk_mesh.cpp.
- **The lists keep the mesher's emission order**, as the layout's do: risers
  and lips per cell (N, S, W, E; `risersIn`, `lipsIn`), soffits per cell after
  every ceiling rectangle, steps in the order they were laid. Reordering one
  reorders quads in a shared builder.
- **Riser ownership has two rules.** On Level 2 every cell draws the high side
  of each of its steps. Elsewhere a cell draws a riser when the neighbour is
  flat; otherwise the lower cell does; a cell with no floor of its own or at
  height 0 draws none. A renderer that draws every riser in the list draws
  each once either way.
- **The arches read the raw wall arrays** (`d.wallW[8][t]`), as the mesher
  always did. They are partitions the overlays never touch.
- **`tests/golden/floorplan.txt` prints only cells that are not plain**, and
  leaves out open edges between plain cells, but hashes all 256 cells with
  both edges. A failure on a `cells hash=` line with no differing cell line
  means a plain cell or a buried bit changed. `./mapdump --floorplan CX CZ`
  prints one chunk.
- The move was proved byte-identical: 2,500 chunk bakes (every array of every
  slot, 57 M vertices each side) and 5,000 greyboxes (74 M) against the old
  code, over every level, both visits, exits everywhere, three storeys, the
  Manila Room, and shifted and unlocked edges. The harness compiled the old
  chunk_mesh.cpp and greybox.cpp with `-DbakeChunkGeometry=bakeChunkGeometryOld`
  (and `-DgreyboxChunk=greyboxChunkOld -Dtriangles=trianglesOld`) beside the
  new. No GL is needed, since both produce plain arrays. Moving any field by
  1 mm failed it in 105 to 2,412 chunks.

# Vending machine (September 2026)

`PROP_VENDING` (Levels 1 and 4) is a glass-front drink machine at real size
(0.88 x 1.83 x 0.72 m) selling almond water. It was a grey box with a blue
quad.

- **The door is painted into the fixtures atlas, which is 1024 x 512.** The
  fittings keep the left half at the same pixels (`FIXPX`); `FIXTURES`
  divides u by 1024. The door is `VEND_PX` and the price strips
  `VEND_STRIP_PX`, both in the right half. Every rect on the door is in metres
  in textures.h (`VEND_WIN`, `VEND_BIN`, ...; the body's `VEND_HW` and
  `VEND_Y1` are core's). Both the painter (`drawVendingFront`) and the mesher
  go through `vendUV`, so moving a rect there moves the paint with the
  geometry.
- **The plain-metal swatch moved when the atlas widened.** UV (0.375, 0.75)
  went from pixel (192, 384) to (384, 384), so the swatch `addSolidBox`
  samples (`PLAIN_UV`) now sits in the strip between the diffuser and the exit
  sign. If it is lost, every conduit, sprinkler and lift door disappears.
- **Door x is mirrored against local x.** Seen from the front (local -z),
  local +x is on the viewer's left; the same thing mirrored the carton
  lettering. The mesher's `P(x, y, lz)` takes the door's x and negates it.
- **Vertex alpha 240 is backlit** (shader: `backlit`, band 0.93-0.955, in the
  textured path): lit by the room plus 0.62 of its own texel, opaque, and it
  raises `gLightLum` so the fog does not hide it. The header, display, price
  strips and cabinet interior use it; one machine in six is dead (254). At
  1.15 the white cans on a white back blew out to white, so the back of the
  cabinet is dark grey, as on real machines.
- **The cans are painted on the back of the cabinet**, 6 cm behind the glass.
  The shelf lips are geometry, so they move across the cans as you move. The
  first build put that quad 1.5 mm inside the cabinet body and the glass showed
  a dark box: front is -z, so "in front of" is `ZBODY - 0.0015`.
- **No face on the machine is layered a few millimetres over another.** The
  first version stood each painted door face, the display, the price strips
  and the cans 1.5 mm off the face behind them. The sandbox's software
  rasteriser showed no problem, but on an iPhone the whole front flickered:
  box fronts showed through the keypad and door, and patches of cans
  disappeared. The 1.5 mm offset rule is for a small decal on a wall, not a
  face the size of a door. The local `sbox` takes a mask of faces to emit and
  leaves out any face that something else covers or that lies in another
  face's plane (box fronts under the paint, the cabinet front under the cans,
  shelf ends in the stiles). The paint is the door's front, and the display is
  cut into the control column rather than laid on it. Keep new parts that way.
- **Machines stand with their backs to a wall.** The last pass in
  `World::generate` turns each one so a `WALL_SOLID` is behind it and open
  floor in front (skipping lift doors, via `liftHash`), and sets
  `PROP_AGAINST_WALL` (bit 2 of `propRot`). `vendFootprint` pushes it back to
  8 cm off the wall face; both the mesher and `gatherCellAABBs` call it, so
  collision follows the machine. Anything that reads `propRot` as a turn must
  mask it with `& 3`. About three in four find a wall; the rest stand in the
  middle of their cell.

# Surface and asset realism pass (September 2026)

Every world surface was rebuilt in `web/src/surfaces.cpp`, and the held and
loose objects were redrawn.

- **Relief is authored in metres, never derived from colour.** Each generator
  paints colour, height (metres, + toward the viewer) and a gloss mask on the
  same pixels. `finishSurface` turns height into slopes per metre, which is
  what `detailNormal()` takes. The old maps ran luminance through a gradient,
  so printed chevrons were embossed, every stain was a dent, and grout was
  recessed only because it was darker. `makeSurfaceDetail` (luminance) is kept
  only for the props atlas, whose scanned regions carry their relief.
- **Every term must wrap at the tile edge.** `fbm2` is not periodic. The old
  generators sampled it straight across 0..W, so Level 1's tide line jumped
  every 3 m along every wall and the slab showed lines across the floor at its
  2 m repeat. Use `Canvas::nz` (whole lattice cells per tile) and `wrapd` for
  anything scattered. `./texdump out/` writes each surface plus a `_wrap` copy
  shifted half a tile, so a seam shows in the middle of the picture.
- **Surfaces are at real size.**
  - Floors and ceilings map 2 m to a repeat. Walls map 3 m across and
    `WallBuilder::tileV` down.
  - Level 0's ceiling boards are 2/3 m (three to a repeat), so a grid line
    runs through every light centre (2 + 4k m), and the tray's 0.69 m
    half-width lands on the next line: a troffer fills a 2 x 2 bay.
  - Brick is 13 x 40 to a 3 m wall (231 x 75 mm on centre).
  - Pool tile is 1/6 m on floors and walls, in two textures (12 and 18 tiles),
    so the grout lines meet at the foot of the wall.
  - `CEIL_BOARD` (levels.cpp) must equal the board pitch the generator draws,
    or the shader's stains straddle the T-bars.
- **Each surface keeps its old mean brightness.** Each generator ends in
  `matchLuma(old mean)`, because the ambients, light multipliers and
  `tools/sweep.sh` bands were tuned against the old surfaces. Measure a region
  of the capture, not the frame mean, which can hide a regional change. `./texdump` prints every mean.
- **Level 0's wallpaper repeats every 1.5 m down the tile** (noise period
  512 px). Tall walls reuse the 0.75-2.25 m band (`wallV`/`voidFace`).
  Anything that depends on height (damp, the dust line, the skirting) stays
  outside that band. The skirting is 12 cm (was a 27 cm band) and stands
  14 mm proud with a bullnose; outlets at 0.32 m sit above it.
- **Ceilings take relief (vertex alpha 255).** They were opted out at 254
  because the old world-space noise blotched them under edge-on panel light.
  Authored ceiling height has no low-frequency term. If blotches return, look
  for a low-frequency term in a ceiling's height field first.
- **World-space variation** (`uMacro` = `SURF_MACRO`, `uBoard` =
  `CEIL_BOARD`) applies where the detail alpha is above 0.99. World maps are
  255, object maps 128, and the 1x1 neutral map is 250 for exactly this test.
  Set it to 255 and every decal, fixture and held object gets floor mottling.
  - The board term tones each ceiling board, yellows some, and water-stains
    about one in twenty, hashed per board and storey. Arithmetic only (see
    lightState).
  - Cost, best of 3 on the software rasteriser: +3.4% frame on Level 0 (board
    term included), about +4% on the Poolrooms. Each `vnoise` is four sin
    hashes; a second octave of each term cost another 3% and was removed.
- **Surfaces are generated on first entry to a level** (`Game::surface`), not
  at startup. A level's set costs 0.2-0.7 s natively, and only Level 0's is
  paid before the first frame. Levels can share a slot (the pool ceiling is
  its floor tile).
- **Lettering** (`printText` in textures.cpp) uses the scrawl glyph splines
  with an even pen, because raylib's 8 px bitmap font came out as a staircase
  on the can. It renders to a scratch buffer and composites by coverage,
  because `inkDab` only draws onto transparent pixels and skips opaque ones.
- **Carton UVs are two regions**: side (v 0.004-0.58) and top (v 0.61-0.99)
  of the props atlas' left strip. The old single region put a band of tape
  round the middle of every face. The Level 1 crate's label samples the
  carton-top shipping label's exact rect (`crateBody`); move one, move both.
- **`addPropBox` maps side faces mirrored as seen from outside**, so anything
  lettered on a side region is drawn flipped in the atlas. The first capture
  had "ALMOND WATER" backwards on every carton. Tops map the right way round.
- The can (576 px) and deck (512 px) are their old layouts at 3x and 4x, so
  the mesh UVs did not change; both are mipmapped.
- **The revolver reflects the room.**
  - `detailMap` (model_asset.cpp) writes metalness into detail alpha (128
    dielectric to 188 metal).
  - For object maps only, the world shader adds a reflection of an
    approximate room: floor and walls in the level's fog colour, the ceiling
    and a bright band of tubes overhead in the light's colour, scaled by the
    fragment's `gLightLum`. It is weighted by Fresnel against the metal's
    colour (albedo x 2.6, undoing the importer's 0.35), and metal's diffuse is
    cut to a fifth.
  - Roughness sharpens the band but never dims a metal's reflection.
    Weighting it by gloss the first time left the gun grey.
  - It runs only while `uObjRefl` is 1, which render.cpp sets around the
    revolver's draw. Evaluated for every fragment it cost 2.2% of the frame.
    The branch is on a uniform; inside it the code stays arithmetic, because
    this model is the one desktop ANGLE drew black shards on.
- **Walnut stocks** are baked into the prepared GLB by
  `tools/revolver-finish.py`, idempotent via `asset.extras.gripFinish`, and run
  by `import-revolver.py`. The grip mask is "non-metal in the metallic map and
  inside a UV island in the normal map". The background is non-metal too, and
  tinting it would bleed brown into the steel's mip edges.
- `RED` and every other named colour is a raylib macro, so `const Vector3 RED
  = {...}` fails with "too many initializers" pointing into raylib.h.

# Room routes and taller courts (September 2026)

- Level 0 exits are visible, two-sided glowing doors. Do not replace them with
  noclip wall geometry: players need to recognise an exit from either side.
  Placement clears both landing cells; detection checks both axes and returns
  immediately after changing level.
- Ordinary floors have clean albedo and no procedural wet patches. Rotten
  Level 0 cells keep their dark sagging geometry and gameplay.
- Seam baffles and paired BSP entrances make interior rooms into
  through-routes. This runs before vertical features are stamped, so protected
  stairs stay intact.
- Rare courts align openings through 3, 5 or 7 storeys. Their eight-storey
  band reserves its caps against conflicting pair features. Intermediate
  storeys carry both HOLE and OPENUP; the arriving feature supplies the rails.
- Streaming, portal-chain rendering, retention and falling use
  `STOREY_REACH = 6`. Only the linked chunk streams beyond adjacent storeys; do
  not stream whole distant floorplans. Detailed occupancy lighting still
  covers only ±1 storey.

# Storeys (September 2026)

Level 0 is a stack of floors joined by enclosed stairwells, straight flights
under openings in the ceiling, and double-height atria railed on the floor
above (from the wiki's Threshold article and its photograph; CREDITS.md).
`LevelRules::storeyH` is the floor-to-floor pitch: 4.32 m on Level 0 (24
risers of 180 mm) and 0 on every other level, which is how those levels stay
byte-identical.

- **Every floor is a whole maze, and the one you are on is at y = 0.**
  Collision, BFS, line of sight and the shader's shadow march all work on one
  storey in local coordinates. The other storeys live in `World::layers` and
  are drawn offset by a pitch.
- **Crossing the middle of a flight changes storey.** At `py > H/2 + 0.1` (or
  below `-H/2 - 0.1` going down), `Sim::changeStorey` swaps the chunk maps and
  shifts everything with a position by one pitch: player, eye, fall height,
  flares, the tape deck, bullets, impacts, coins, confetti, the hunter.
  **A new object with a position must go in that list**, or it jumps a storey
  when you cross one.
- **`World::qs` is the storey the accessors read**, not `storey`. `data()`,
  `generate()` and the mesher all go through it, and `StoreyScope` changes it
  for a scope (meshing the floor below, looking down a hole, building the grid
  of the floor above).
- **`sseed()` is the per-storey seed.** Storey 0 keeps the bare seed, so a
  fresh run opens on the same maze as before, and every capture away from a
  feature is pixel-identical. Use `sseed()`, not `seed`, wherever the
  generator or mesher hashes.
- **Features are pure functions of (chunk, pair of storeys).** `pairFeature`
  hashes the seed, level, visit and coordinates and never reads a floorplan,
  so both storeys stamp their half of the same stairwell independently, the
  way neighbouring chunks meet at a seam. The pair's parity picks the chunk
  half (x 2..6 or 9..13), so the feature rising from a storey and the one
  arriving at it never overlap.
- **The one-cell gap between the halves is required.** With 2..7 and 8..13,
  two footprints could touch: the storey carrying both stamped a stairwell
  wall over the neighbour's rail, the storeys either side kept the rail, and
  the regression's boundary probe saw a body pushed 3 cm differently either
  side of the switch.
- **Protected edges** (`ChunkData::prot`, bit 0 N, bit 1 W) are the feature's
  walls, rails and doors. Connectivity punching, `tidyLine`'s door thinning,
  the locked door and the noclip exits all skip them, because each could turn
  a stairwell wall into a doorway on one floor only. A new pass that edits
  edges after the stamp must skip them too.
- **Cell flags** (`VertFlag`):
  - `VF_STAIR`: the floor is a flight (`stairY`).
  - `VF_OPENUP`: no ceiling.
  - `VF_HOLE`: no floor.
  - `VF_WALKHOLE`: a flight comes up through the hole.
  - `VF_KEEP`: feature or margin; place nothing.
  - `VF_NOWALK`: not in the 2D floor graph.

  The regression asserts the pair agrees: OPENUP below if and only if HOLE
  above, and a flight below implies WALKHOLE above. The stairwell's foot is
  plain floor (OPENUP only) on purpose, because `findOpenSpot` refuses stair
  cells and an actor had nowhere to stand at the bottom of the shaft.
- **Rails are `WALL_RAIL`**: `blocksEdge` yes, `blocksLight` no, and an AABB
  with `seeThrough` that `lineOfSight` ignores. Walls, jambs, pillars and
  rails report `FULL_H` as their top, because an actor on a flight is well
  above a 3 m wall top, so `wallH` no longer means "too tall to step over".
  Rail boxes stop at the edge ends; an overhang poked into the next cell and
  made the storeys disagree at the corner of an opening.
- **`groundAt` looks down holes.** On a `VF_HOLE` cell it recurses into
  storey `qs - 1` (up to `STOREY_REACH`), so a fall into an atrium lands on
  the floor below. Landing calls `Sim::landFrom`: about 0.4 of the health
  meter for one storey, most of it for two.
- **Occupancy is RGBA and twice as tall as it is wide.**
  - Rows 0..n-1 are cells: byte 0 your storey, 1 the one below, 2 the one
    above.
  - The bits are `OccBit` (core/world.h), which `worldFragmentShader()` writes
    into the GLSL and `lightAtCPU` reads: bit 3 `OCC_NO_FITTING` (no fitting
    at this cell's min corner, because it would hang in an opening), bit 4
    `OCC_OPEN_ABOVE` (no ceiling), bit 5 `OCC_HOLE_CORNER` (a hole touches the
    corner), bit 6 `OCC_NEAR_OPENING` (an opening is within reach of the nine
    fittings the shader sums here).
  - Rows n..2n-1 are fitting masks: per light block, a 9-bit "which of the
    nine exist" for each storey (a byte each, the ninth bits in alpha).
  - The shader picks its byte by `gRel` (`floor((y + 0.3) / H)`). It lights
    OPENUP cells with a second pass over the storey above's fittings that
    exist up there and are missing here, since a hole above is an opening
    below. It hashes each storey's tubes with its own offset (`storeyOffset`,
    using core's `STOREY_HASH_STEP` and `STOREY_HASH_SPAN`, which
    `storeyHashOffset` also uses). `lightAtCPU` mirrors this through
    `StoreyLightCPU`, looking bit 3 up per fitting, which is fine on the CPU.
- **Why the occupancy data is shaped like this.** Looking bit 3 up per
  fitting in the shader cost 13% of the frame everywhere, so bit 6 gates it
  and only cells near an opening pay. In a stair shaft every cell is near one,
  and nine fetches per storey per fragment made the view up a stairwell cost
  2.3x the old frame. The masks make it one fetch.
  - Bit 6 must stay conservative: if it is clear where a fitting could be
    missing, that fragment is lit by a tube that is not there. The radius is
    `ceil(0.75 * ls) + 2` cells: 1.5 pitches, one for rounding, one for the
    shadow lookup's 16 cm bias.
  - The masks assume the grid pitch is a whole number of cells, and are keyed
    by the block's first cell.
  - Fittings one storey up are not shadow-traced. The line to them stays
    inside the opening's footprint, where only rails (which pass light) and a
    stairwell's core wall (directly under them) stand.
  - Moving the per-fitting lookup after the cheap early-outs was tried and
    was slower: a missing fitting then did its arithmetic before being
    discarded.
- **Other storeys are drawn only through an opening you can see.** Outside a
  footprint the slab is closed (ceiling below, floor above, fascia round the
  edge). `visibleChunks` (shared/port/visible.h) projects each candidate
  chunk's box from the eye onto the plane of the upper floor and keeps it only
  if it overlaps a footprint. render.cpp draws that list. The frustum alone let in 22 chunks of other
  storeys behind 9 of this one. Stacked flights chain through each opening in
  turn, up to `STOREY_REACH` storeys. A new kind of opening outside a feature
  footprint breaks this. The move out of render.cpp was checked against main's
  code over 200,000 random views (2.1 M chunks, 650k on other storeys): same
  chunks, same order, offsets and distances to the bit.
- **Wallpaper on tall walls.** The Level 0 tile has its baseboard baked into
  the bottom, so a wall taller than 3 m (a shaft, the fascia round an opening,
  the void side of a rail) would repeat it at 3 m. `WallBuilder::tallPaper`
  (storeyed levels only) continues from the tile's clean middle instead, and
  faces over a void (`voidFace`) never show the baseboard. Every other level
  keeps its repeat, byte for byte.
- **Streaming.** Adjacent storeys are generated and meshed only around chunks
  that link to them (and on through tall courts, one chunk per storey).
  `unloadFar` drops layers more than `STOREY_REACH` storeys away. The order is
  `streamChunks` (shared/port/stream.h), which `Game::streamChunks` walks.
  The move out of game.cpp was checked against main's code over
  100,000 cases (storeys -3..3, both budgets, part-built caches): 4 M
  `ensure` calls, none differ.
- **The regression's `capture()` runs `streamChunks` 24 times, not 7.** With 7
  the storey above had not been meshed yet and every opening in a capture was
  black.
- **The landing lamp.** Enclosed stairwells have no ceiling grid over them, so
  the nearest one within 22 m gets the shader's spare point light (`uLamp`,
  colour `uLampCol`). The Manila Room's chandelier wins when it is nearer.
  `World::landingLights` says which landings are near and where each lamp and
  tube is; `frameLight` and `sceneDraws` both read it. It only looks at chunks
  already generated, and `sceneDraws` generates chunks around the view, so two
  calls in a row can see different landings. A harness comparing two versions
  must warm the world up with one call first, or it reports 4% of states
  differing between a build and itself.

Tools: `BACKROOMS_STOREY=n` starts on storey n. With F3 up, PageUp/PageDown
move a storey where you stand. `./mapdump --visit 1 --list-stairs` prints
every feature near the origin as a `BACKROOMS_POS` (use `--visit 1`: captures
are visit 1, and features move with the visit). `--storey n` dumps another
floor's plan (`S` stair, `v` walkable hole, `X` void, `O` open above, `:`/`..`
rails). The regression's storey block checks flag agreement, 11k boundary
points of `groundAt` and collision agreeing either side of the switch, a climb
and descent by the real mover with Clark following, the atrium rail, a fall,
per-storey pickups, and captures `storey-stairwell/stair/atrium.png`.

# Level 1 (September 2026)

Level 1 follows the wiki's "Habitable Zone" article (CREDITS.md).

- **Puddles.** The floor used to be gloss 0.22 everywhere, which gave every
  square metre of slab a specular sheen and looked flooded. Gloss is 0.07 now
  (below the shader's 0.10 specular cut). Puddles come from the same
  world-space field as Level 0's wet carpet, gated by `wetFrom` (`uWetFrom`):
  0.60 wets a quarter of Level 0, 0.78 about 1-3% of Level 1. The regression
  asserts the share, and that Level 1's gloss stays under the cut.
- **Light.** Twin-tube battens (not trays) on a 12 m grid, three in ten dead,
  a fifth stuttering, faint green-white; the tubes sit on `uLY`. An 8 m grid
  cost 58% more frame, because nearly all nine summed fittings then fall
  inside shadow-trace range. Brighter or more working tubes cost frame the same
  way.
- **Walls map one texture tile floor to ceiling.** `WallBuilder::tileV`
  (port/chunk_mesh.cpp) is the vertical metres per wall-texture tile: 3
  everywhere, `wallH` on Level 1. The concrete has a damp band, tide line and
  pour joints at real heights, and a 3 m repeat drew a second tide line under
  the 4.2 m slab. Anything baked at a height in `makeConcreteWallTex` assumes
  4.2 m.
- **Ground mist** is billboards in `renderScene`, not shader fog: no depth
  writes (or each bank cuts a hole in the next), lit by `propLum`, faded out
  within 1.2 m of the eye.
- **Supply crates are not in any chunk mesh.** `Sim::crateAt` hashes the cell
  with `crateEpoch`, which advances when a blackout ends, so crates move while
  nobody can see. They are drawn with `MAT_PROPS` and pushed out of the player
  in `updateCrates` (world collision does not know about them). They never
  stand in a cell with a door, exit or lock on any edge. Clark walks through
  them.
- **Exits** are steel doors with a glyph painted over them (`addSymbolDoor`):
  strokes between 3x3 lattice points chosen by the edge hash.
- **Lifts can be ridden** (November 2026; `Sim::callLift`, `updateLift`,
  shared/sim/lift.cpp). Where a lift is, is core's `liftDoor(world, gi, gk)`
  (core/layout.h): the rule `cellFixtures` used, moved into one function
  that the layout and the sim both call. The contract goldens did not
  change.
  - The use key within `LIFT_REACH` (1.6 m) of the point 0.7 m out from the
    doors, on the side they face, calls it. It arrives `LIFT_WAIT` (5 s)
    later: `Sfx::LiftDing`, and a `LIFT_NOISE` (22 m) noise at the doors for
    `LIFT_NOISE_TIME` (1.2 s) in `loudestNoise`.
  - If the player is then within `LIFT_STAY` (2.4 m) they ride: held at the
    doors with the screen dark (`hudDraws`) for `LIFT_RIDE` (3 s), then put
    0.7 m out of another lift facing out. Otherwise the HUD says it came and
    went.
  - The destination (`findLiftDest`) is the nearest `liftHash` cell
    `LIFT_MIN`..`LIFT_MAX` (20-50) cells away whose `liftDoor` holds and
    whose front cell has no prop, pillar or crate. The hash is tested over
    the whole square first and only candidates in distance order are
    checked against the walls, so few chunks are generated. Rides of 43-65
    m on seeds 1337, 7 and 99.
  - On every ride the hunter goes `Hidden` with `nextSpawn` no sooner than
    `LIFT_LOSE` (20 s) later, whether it was out or not. Doing it only for a
    hunter that was out let one already sent away for less (a lit Smiler
    returns in 8 s in #224) come straight back.
  - While called, `sceneDraws` adds two additive glows: the call button and
    the floor indicator, pulsing at 2 Hz. The doors do not open on screen:
    the ride is the dark screen.
  - Sounds, synthesized in port/sounds.cpp: `Sfx::LiftCall` (a click and a
    52 Hz motor) and `Sfx::LiftDing` (two bell notes and the doors rolling).
    They sit after `PhoneVoice` in the enum, not at the end, so they do not
    touch the line open PRs append to; nothing after them plays in
    walk-l0-l2.trace.
  - State resets when `levelEntries` changes (checked in `updateLift`, so
    `applyLevel` is untouched). No RNG.
- Rebar spalls (`addSpall`), dock safety edging, lift doors and the pipework
  are fixtures or props geometry.
- **A capture with `BACKROOMS_LEVEL=1` shows Level 1's visit 0** (init
  applies Level 0, then Level 1 for the first time). Level 0 captures are
  visit 1. A tool that assumes the other visit points the camera at an empty
  corridor.

# Level 0 (September 2026)

Level 0 follows the wiki's "Threshold" article, the Manila Room entry, and
the 2002 photograph (CREDITS.md).

- **Empty rooms.** Level 0 furniture is cartons and fallen tiles only, and
  one landmark machine per district (`PROP_LANDMARK`, which the regression
  allows). Windows are still drawn from the rng and discarded, so the random
  stream stays aligned. The regression asserts zero other furnished cells and
  zero windows. Cartons are nearly all the level's cover from Clark, so check
  `hide spot` in mapdump before thinning them.
- **Light grid.** Level 0's `ls` is 4 m (was 8). The panel mesher reads
  `LEVEL_RULES[].ls`; it used to hardcode `level == 1 ? 12 : 8` and would
  have drawn fittings where no light came from. `vary` and `faulty`
  (LevelRules) make tubes uneven and stutter; `lightState()`, `lightAtCPU`
  and `chunkLayout` all apply them, so change all three. Level 0's trays are
  flush lay-in troffers, and the light plane stays at `wallH - LIGHT_DROP`
  (0.12 m).
- **Wet carpet** is world-space in the shader (`uWet`), not in the carpet
  tile, because a puddle in a 2 m texture repeats every 2 m. `carpetWetCPU`
  mirrors it on the CPU (the wet footstep sounds it fed were removed on
  request).
- **The wallpaper is 1024 px for the 3 m wall UV span**, with the CC0 chevron
  repeating exactly 4 times (256 px). Any other period puts half a chevron at
  every seam.
- **Noclip exits.** On Level 0 a `WALL_EXIT` is drawn as a full wall with
  vertex alpha 250 and has no collision. The shader tears those fragments with
  `textureGrad`; plain `texture()` on the jittered UV picks the smallest mip at
  every tear edge and draws lines.
- **The Manila Room.**
  - One chunk in `MANILA_RATE`, never within one chunk of spawn.
  - The `manila room` pass stamps it before the connectivity flood and
    protects its solid walls (`prot`), so connectivity, door thinning and the
    exit put no doorway in them. Its four doorways are not protected: the
    locked-door pass skips them itself, and protected they would leave its
    list of doorways and change which door it draws. It used to be stamped
    again at the end instead; over 248,172 Manila chunks that changed none.
  - The table is anchored on room cell (7,7) but built on that cell's far
    corner, so `Sim::pickupSpot` offsets the can; the render and the pickup
    test both go through it.
  - The room's tubes are masked in the shader (`uRoomMask`) and the CPU
    mirror (`setLightExtrasCPU`), and its chandelier is `uLamp`.
  - `applyLevel` must clear `inManila` and `manilaNear`. The first version did
    not, and the regression's grip-meter death stopped firing because a room
    from an earlier test was still raising the player's sanity on a fresh
    descent.
- **Migraine** (`Sim::migraine`, post-process `uMigraine`) builds up on Level 0
  under working tubes and survives a noclip on purpose, because the lore says
  it persists after you leave. `beginDescent` resets it.
- **UTF-8 in level names.** The intro card letter-spaces the name byte by
  byte, so "LEVEL 0 · THRESHOLD" came out with the "·" split into two `?`. It
  now skips continuation bytes. `tools/mapdump --list-exits` prints exit and
  noclip positions as `BACKROOMS_POS` coordinates.

# Texture filtering and Pages caching (September 2026)

- raylib 5.5's `SetTextureFilter(ANISOTROPIC_*)` only sets the anisotropy
  level. Set TRILINEAR first, or min/mag stay GL_NEAREST from `LoadTexture`
  and the generated mips are never sampled.
- Panel centres are always cell corners. `lightVis` starts 1 cm along the
  ray; otherwise the DDA crosses corner edges at t = 0, a wall touching the
  corner falsely shadows the light, and you get rings round every panel and
  dark ceiling patches.
- Near panels, `panelVis` clamps both penumbra taps into that same start cell.
  A tap pushed across a wall through the corner halved the light inside 6 m
  (hard dark ovals). The taps also fade into the single far tap at 4-6 m.
- GitHub Pages serves everything with max-age=600 and no header control.
  web-build.sh stamps a build id: index.js and index.wasm load with `?v=ID`,
  and the shell fetches version.txt with no-store and reloads once under
  `?b=ID` when it is stale.

# Web reflection and pillar shadow fixes (September 2026)

- Desktop Chrome/ANGLE drew black shards on the revolver when `lightState`
  returned early for dead lamps inside the reflection branch. Keep its single
  return with the dead-lamp mask. Depth-buffer changes did not fix this.
- Pillar shadows must intersect the actual 0.42-1.58 m footprint, including
  the first and last ray cells; skipping those cells made a bright square
  halo. Keep `pillarBlocks` single-exit too: the native Metal compiler stalled
  with an extra early return in this nested lighting path.
- Pillar contact shadows use the same fading AO skirt as furniture. A flat
  dark quad in the wall mesh made a visible rectangular border.
- `tools/web-render-check.mjs` needs Playwright (resolvable by Node or
  NODE_PATH), a served web build in `GAME_URL`, and `BROWSER_CHANNEL=chrome`
  for hardware ANGLE. It tests 20 GPU visibility cases and a fixed-seed
  barrel crop. The old build fails the pixel check (16); the fixed build
  passes (70).

# Flashlight

- **The hunter cuts the flashlight out** (December 2026;
  `Sim::updateTorchStutter`, shared/sim/player.cpp). While the hunter is out
  within `TORCH_FEEL_M` (18 m, `entDist`, no line of sight needed), sim time
  is cut into `TORCH_SLOT` (0.07 s) slots and a slot is dark when
  `ih(slot, levelEntries, seed ^ 0x70C4)` falls under `TORCH_DARK_MAX` (0.6)
  x (1 - d / 18). A dark slot drives `flashCur` to 0, so `inShadow`, the
  Usher, the parrot and the moths all see the torch off. Measured with the
  torch on: dark 14% of the time at 14 m, 32% at 9 m, 49% at 4 m. A cut-out
  plays `Sfx::Click` at 1.7 (at most every `TORCH_CLICK_GAP`, 0.25 s), and
  the note line says why once per level entry (`torchNoteEntry`). It reads
  last tick's `entDist`, since `updateFlashlight` runs before
  `updateEntity`. No rng. walk-l0-l2.trace has its stalk at frame 21 with
  the torch on and was re-recorded.
- The low-battery flicker is drawing only (`frameLight`); the sim does not
  see it.
- Flashlight air scattering has its own 0.20 weight and uses the same cone
  exponent as the surface light (26). Keep surface lighting independent:
  raising the air term washes out the view. The shared fog factor also
  controls flare halos.

# Revolver

- **A run starts empty-handed, and the revolver is found** (November 2026).
  Key 1 is `WEAPON_HANDS` (no viewmodel, no crosshair); the revolver is key 5
  and the wheel skips it until `Sim::hasRevolver`. `Sim::revolverAt` places
  one in one empty floor cell in `REVOLVER_ODDS` (2003): about 0.1 per chunk
  on Levels 0, 1 and the theater, counted with seed 1337 over 128 x 128
  cells. It is the lowest-priority `Pickup`, so it never moves another item.
- **A found revolver stays placed** in `pickupAt` once the player has one;
  `collectPickups` and the scene skip it. Removing it from `pickupAt` would
  change `crateAt`'s answer for that cell and move a Level 1 crate.
- **The floating gun is each build's own model** at `looseRevolver`'s
  transform (render.cpp's `drawRevolver`); its gold halo, light column, floor pool and
  motes are `sceneDraws`.
- G (F3's refill) also hands over the revolver. tools/record-trace.sh presses
  G and 5 before it shoots; walk-l0-l2.trace was re-recorded for this.
- Hold RMB to aim. F or L toggles the flashlight. Aiming never toggles or
  queues a reload.
- A reload needs the sights fully lowered; a reload already running finishes
  before aiming.
- Aiming changes the viewmodel transform, FOV and look sensitivity, not the
  skinning. The imported rear frame rib is solid, so the eye must clear it
  slightly to see the front blade. Keep the blade tip on the camera ray when
  changing the placement.
- `SHOT_INTERVAL` (shared/sim/weapon_timing.h) sets both the firing rate and
  the Shoot clip's playback, and `RELOAD_TIME` the reload and its clip. One
  definition each; the revolver's pose reads them.
- Rounds travel at 220 m/s and ray-test the whole frame's segment against
  solid world meshes and actor bounds. Keep one nearest-hit selection across
  actors and walls; separate damage loops let one round hit several targets.
  Mesh bounds must accept a ray that starts inside the box; rejecting it by
  the distance to the box exit skips nearby triangles inside.
- The source Reload clip already opens and closes the cylinder. Appending the
  separate open and close clips caused a visible snap. Shoot contains six
  shots; play its first cycle and keep the accumulated cylinder index.
- Live cartridges stay attached while shooting; spent cases are visible only
  while unloading. The source reload uses quarter-size live rounds as a
  visibility switch: export those as hidden and keep full-size spent cases
  during ejection. Omitting the cases leaves tiny live bullets floating round
  the cylinder.
- The reload hinge and cartridge paths are reversed together at import, in the
  handle's local frame, so it opens to the left. Do not mirror the whole gun
  or its UVs.

# Model pipeline (September 2026)

- Imported models are standard GLB files under assets/models. `ModelAsset`
  uses `LoadModel`, `LoadModelAnimations` and `UpdateModelAnimation`; revolver
  code only adds gameplay pose adjustments. The old mesh.bin/poses.bin format
  is gone.
- The packaging callback embeds GLB bytes and falls back to normal file
  reads, so new models need no custom parser. Reuse one loaded asset for
  static instances.
- raylib 5.5's CPU skinning wrongly translates normals. A version-gated fix
  removes the weighted translation after its update; keep the weighted
  fixture test.
- raylib samples animation every 17 ms. Prepared clips hold their final pose
  for 34 ms so the last sample reaches it.
- The revolver is the user-authorized CC0 model in assets/revolver; see its
  README for provenance and the optional NumPy/Pillow reimport.
  web/src/revolver.cpp skins two material batches only when the pose changes;
  idle frames reuse the buffers.
- Metallic albedo needs diffuse attenuation in this renderer. The silver
  albedo imported unchanged looked like white paint. (The shader also reflects
  the room off metal and keeps a fifth of its diffuse; see the surface pass.
  Attenuation alone left it looking like grey plastic.)
- make and sandbox-build.sh run tools/embed-materials.py. Do not commit the
  generated headers; commit the converted assets and the import script.
- See docs/model-pipeline.md for supported exports, limits and performance.

# Rendering notes (September 2026)

- `texture1` / `MATERIAL_MAP_SPECULAR` carries packed tangent slopes in RG and
  a gloss mask in B. The neutral map is (128,128,255). `texture2` is the
  occupancy grid.
- Object detail maps use alpha 128 to mark an absolute gloss value in B
  (128-188, which also carries metalness). World maps use alpha 255 and the
  neutral map 250, both level-relative gloss. This keeps cloth matte and metal
  reflective on carpeted levels. Vertex alpha 254 still turns off normal
  relief, independently of material gloss.
- The props atlas is 1024x512: cardboard and metal in the left half, veneer
  and fabric in the right. Flat metal is at UV (0.375, 0.75).
- `WORLD_VS` must transform positions with `matModel` and normals with
  `matNormal`. Before, moved cans and decks were shaded as if at their mesh
  origin.
- Fluorescent emissive geometry sits 0.12 m below the ceiling of its cell
  (`ceilY`, not a fixed `wallH`), matching the light height.
- The revolver and flare are 3D and share the viewmodel shadow and ambient
  handling. Keep depth testing and wall clearance.
- Can caps must map the triangle fan's centre to the atlas disc's centre.
  Mapping that vertex to angle zero stretched the lid detail into wedges.
- Shadow lookup bias uses the geometric surface normal, not the detail-map
  normal: tile relief pushed floor samples across walls and made bright strips
  in Poolrooms corners. Occluded panels contribute no sharp reflection.
- Regression captures must stream all 25 visible chunks after moving the
  camera. Three render-only frames left black rooms in some screenshots.
- Native macOS startup checks for an active display before `InitWindow`:
  raylib 5.5 crashed inside `rlglInit` with a null function when the laptop
  had no display. Keep the lid open or a monitor connected for remote graphics
  tests.
- Native macOS captures need WindowServer access; a sandboxed executable can
  hang with an XPC connection error. Linux uses Xvfb.
- Use `BACKROOMS_CLEAN=1` to remove the intro fade and HUD when judging
  exposure; on a fast native GPU, frame 80 otherwise lands in the opening
  fade. `BACKROOMS_TIME` fixes rendering time only. See README for benchmark
  settings.
- Run `make regression`, the five-level and menu sweep, and the pool and
  flashlight shots. The regression harness needs a native display or a
  running Xvfb.

# What this is

A first-person horror game set in the Backrooms, in C++17 on raylib and OpenGL
3.3. World generation and sound are procedural. The user authorized external
assets for realism: assets/materials has CC0 tiles and assets/revolver an
animated CC0 gun. Keep provenance and licence information next to each asset,
and embed assets at build time so the executable does not depend on its
working directory.

## Module map

Paths under `core/`, `sim/` and `port/` are in `shared/`; the rest are the Web
build's, in `web/src/`.

| file | contents |
|---|---|
| `main.cpp` | `init()`, the `while (!WindowShouldClose())` loop, `shutdown()` |
| `sim/` | game state and rules (`Sim`), stepped once a tick by `Sim::step` |
| `sim/sim.cpp` | tick order, levels, descents, death and escape |
| `sim/player.cpp`, `weapons.cpp`, `items.cpp`, `hunters.cpp`, `flintlock.cpp`, `usher.cpp`, `casino.cpp`, `motion.cpp`, `place.cpp` | the player; held items; pickups, the deck and the use key; the hunter; Clark's pistol; the theater's Usher; the casino's slot machines and cigarettes; Level 94's day and night and the Animation's pose; blackouts, sanity, exits, the Manila Room |
| `sim/input_frame.h`, `audio_events.h` | what the platform tells the sim, and the sounds the sim requests |
| `game.{h,cpp}` | the platform: window, assets, input into an `InputFrame`, chunk streaming, the occupancy grid; `Game::tick` |
| `game_audio.{h,cpp}` | every `Sound`/`Music` handle and the synth; plays the sim's `AudioEvent`s in order |
| `render.cpp` | 3D scene, viewmodels, HUD, overlays, drawn from `sim` |
| `core/generate.cpp` | chunk generation: `World::generate` runs the passes in `GEN_PASSES`, each a `ChunkGen` member that says what it reads and writes |
| `core/world.{h,cpp}` | the infinite maze: storeys, collision, line of sight, pathfinding, occupancy grid. `WallKind` / `PropKind` name the codes stored per cell. No raylib |
| `core/level_rules.h` | per-level rules: wall height, light pitch, storey pitch, name, which tubes work, exits, floor material, distant sound; `THEATER`, `CASINO`, `MOTION` |
| `core/layout.{h,cpp}` | `ChunkLayout`: a chunk's props, fixtures, light fittings and openings, decided from the seed |
| `core/floorplan.{h,cpp}` | `ChunkFloorplan`: a chunk's floors, walls, risers, ceilings, soffits, flights and arches |
| `core/hash.{h,cpp}`, `core/vec.h`, `core/portable_math.{h,cpp}` | hashes, RNG, value noise; `Vec2`/`Vec3`, `TAU`, `clampf`; sin, cos, exp, atan2, hypot that round the same on every platform |
| `sim/start.{h,cpp}`, `sim/trace.{h,cpp}`, `sim/records.{h,cpp}` | how a run starts (`SimStart`); recording and replaying the sim's inputs; the records file |
| `port/view.{h,cpp}`, `port/draw.{h,cpp}` | what the camera shows; the lights, scene and held items as draws (`frameLight`, `sceneDraws`, `heldDraws`) |
| `port/hud.{h,cpp}` | the HUD (`hudDraws`): cards, meters, inventory and hints as draws in window pixels |
| `port/held.{h,cpp}`, `port/scene.{h,cpp}`, `port/sprites.{h,cpp}`, `port/sheets.h` | items in hand, loose objects in the world, and the actors' billboard poses and sheet layout |
| `port/sounds.{h,cpp}`, `port/ambience.{h,cpp}` | the synthesized clips and which are recordings; the ambience synth |
| `port/chunk_mesh.{h,cpp}` | the chunk mesher (`bakeChunkGeometry`), `ChunkMesh` slots |
| `port/mesh_builder.{h,cpp}`, `port/atlas.{h,cpp}`, `port/palette.h` | `MB`, `addPropBox`, `addSolidBox`, `PLAIN_UV`; the fixtures atlas layout and tile sizes; `cl8`, `PARTY_RGBA` |
| `port/camcorder.{h,cpp}` | the camcorder's tape: interference, the frames and their playback, clips, the REC mark and the playback's OSD |
| `sim/entity.h` | `Entity`: Clark on Level 0, a Smiler on Level 1, the theater and the casino, the Partygoer on LEVEL FUN, the Animation on Level 94 |
| `world_mesh.{h,cpp}`, `mesh_upload.h` | `bakeChunk` (the mesher's output as raylib meshes), `ChunkMeshCache` |
| `object_meshes.{h,cpp}` | can, tape deck, reels, flare, supply crate |
| `vec_rl.h` | `toRl` / `fromRl` between core's math types and raylib's |
| `levels.{h,cpp}` | per-level look table (`LevelCfg` extends `LevelRules`); CPU copy of the shader's lighting |
| `shaders.cpp` | the world, post-process and tape GLSL, as string literals |
| `surfaces.cpp` | the world surfaces: colour, height (m) and gloss per surface, tiling and at real scale |
| `textures.cpp` | sprites, decals, fixtures, the props atlas (with the CC0 tiles), can, deck |
| `revolver.{h,cpp}` | the embedded revolver, pose interpolation, two material batches |
| `sfx.cpp` | loads the clips (`port/sounds.h`) and the embedded recordings into raylib |
| `audio.cpp` | feeds the ambience bed (`port/ambience.h`) to a raylib stream; recorded loops are in `GameAudio::feedLoops` |
| `camcorder.{h,cpp}` | the camcorder's reel (one render texture), the tape shader (`TAPE_FS`) and its sound handles |
| `util.{h,cpp}` | platform helpers (`cl8`, `PARTY`); includes core's math and hashes. `SAMPLE_RATE` is in port/sounds.h |

`Sim::step` calls the update functions in a fixed order: flashlight, look,
movement, dev keys, weapons, bullets, flare, tape deck, interaction, drink,
ambience, Manila Room, crates, loop-audio cue, entity, exits, timers.
`Game::tick` then plays the audio events, streams chunks, rebuilds the
occupancy grid and renders. The order matters: weapons run before the entity,
so a shot lands before the entity reacts to it.

# Building

## Normal machine

`make` needs raylib installed (Homebrew or pkg-config). `make run` builds and
runs.

## Sandbox with no system raylib

The Claude Code web environment has no raylib package, but the raylib Python
wheel ships a complete raylib shared object and cffi-preprocessed headers, and
C++ can link against both.

```bash
tools/sandbox-setup.sh     # fetch the wheel, generate rlshim/ (once)
tools/sandbox-build.sh     # build ./backrooms
```

`rlshim/` and `.rlwheel/` are generated and gitignored. The setup script
copies the wheel's `{raylib,raymath,rlgl}.h.modified` into `rlshim/`, wraps
each in `extern "C"`, restores the `#define`s cffi strips (`PI`, `DEG2RAD`,
`RAD2DEG`, the named `Color` constants, `MATERIAL_MAP_DIFFUSE`,
`RAYLIB_VERSION_*`), and strips raymath's `inline` so its functions resolve
against the shared object. Two details matter:

- `raylib.h.modified`'s last line is a declaration with a trailing `//`
  comment and no newline. Appending `}` directly puts the brace inside the
  comment; the `extern "C"` never closes and the build fails far away in
  `<initializer_list>` with "template with C linkage".
- Link the wheel's `.so` by absolute path with an `-rpath`. Linked relatively,
  the binary only runs from the repo root and fails with "cannot open shared
  object file" when run from elsewhere, as `tools/shot.sh` does.

**Check that a build printed "built".** `sandbox-build.sh` deletes its target
before compiling, so a failed build leaves no binary and `tools/shot.sh`
fails, rather than capturing an old binary. But `build.sh 2>&1 | tail -1`
shows a compiler note, not the error. Two debugging sessions were lost to a
missing `#include <cstdio>` this way.

**`tools/sandbox-build.sh` has no regression target.** Build it by hand from
`web/src/*.cpp` (minus `main.cpp`), `shared/core/*.cpp`, `shared/sim/*.cpp`,
`shared/port/*.cpp` and `tools/regression.cpp`, with `-Ishared -Iweb/src`.
Run it with `BACKROOMS_TEST_ASSET_DIR=tests/fixtures`, or it exits on its
first `CHECK` as if the build were broken.

## Building for the web

`tools/web-build.sh` produces `web/dist/index.{html,js,wasm}`. The GitHub
Pages workflow runs the same script. It compiles raylib for the browser from a
pinned tag into `.raylib-web/`. Platform-specific code is behind
`PLATFORM_WEB`; the native build is unaffected (checked by assembly diff).

- **`main()` cannot loop in a browser.** `while (!WindowShouldClose())` hangs
  the page before the first frame. `web/src/main.cpp` passes `tick()` to
  `emscripten_set_main_loop` instead, so `shutdown()` never runs on the web.
  Nothing that must happen before the player leaves can live there.
- **It must be WebGL 2.** The world shader uses `dFdx` and `texelFetch`, which
  GLSL ES 2.0 lacks. A failed shader compile does not crash: raylib falls back
  to its default shader and draws a black frame, faster. raylib's Makefile
  defaults to ES2; the build script passes
  `GRAPHICS=GRAPHICS_API_OPENGL_ES3` and `-sMIN_WEBGL_VERSION=2`.
- **Records live in IndexedDB.** A tab's filesystem disappears with the page.
  `web/shell.html` mounts IDBFS over `$HOME` in `preRun` and holds `main()`
  with `addRunDependency` until it loads, because `Game::init()` reads the
  records file at startup. `Game::saveRecords` flushes with `FS.syncfs`; it is
  the only place records are written on the web.
- **Link with `em++`, not `emcc`.** `emcc` compiles but does not link libc++,
  so every C++ symbol comes back undefined (`operator new`,
  `std::__2::__next_prime`).
- **Export `HEAPF32` (`-sEXPORTED_RUNTIME_METHODS=...,HEAPF32`).** miniaudio's
  callback reads `Module.HEAPF32.buffer`; without the export every callback
  throws and the game runs completely silent.
- **A browser capture can land in a blackout.** Headless native captures turn
  blackouts off; the web build does not. Pass `?noblackout=1`. A black world
  with a working HUD looks like a shader failure but is usually a blackout.
- **The env settings do not survive the title screen on the web.**
  `BACKROOMS_LEVEL` is applied in `init()`, then `startRun` calls
  `beginDescent`, which goes to Level 0, and `Sim::menuDrift` clears
  `flashOn`. Natively `BACKROOMS_SHOT` skips the menu
  (`sim.inMenu = shotPath == nullptr`); the web cannot, so `?level=3` starts
  on Level 0. Three sweeps that claimed to test every level in a browser were
  all photographing Level 0. To reach another level in a browser, descend or
  use the F3 keys. Synthetic `F3`/`N` key events from a test driver do not
  reach raylib.

## Touch controls

A phone has no keyboard, mouse or pointer lock. `web/src/input.h` is the one
place the game asks for player input. Natively and in a desktop browser every
wrapper is the raylib call it is named after (identical generated code, 0
pixels different). On a touch device `web/src/input_web.cpp` answers from the
on-screen controls in `web/shell.html`.

- **Read player input through those wrappers**, not raylib directly, or a new
  control works on desktop and does nothing on a phone. Window keys (F11) are
  not player input and stay direct.
- **`IsCursorHidden()` is the game's "playing" test**, at nine call sites
  (look, fire, reload, throw, aim). A phone has no pointer lock, so it is
  always false there, and the game would ignore every input.
  `inCursorHidden()` returns true whenever the touch controls are up.
- **The button bits are defined in two places that nothing checks**: the enum
  in `web/src/input_web.cpp` and `BTN` in `web/shell.html`. If they disagree, a
  button does another button's job.
- **`TouchFrame`'s field order in `input_web.cpp` is the
  `HEAPU32`/`HEAPF32` index in the `EM_ASM` block below it.** Append new
  fields. Inserting one in the middle makes every later field read its
  neighbour's value.
- **The thumbstick floats** to wherever the thumb lands in the lower-left
  zone; a fixed stick turned most slightly-off grabs into look drags. It
  reaches full deflection at 72% of its radius, because a thumb pivots rather
  than reaches.
- **Sprint is a push past the drawn ring**: `SPRINT_ON` at 1.08 radii,
  `SPRINT_OFF` at 0.98 (a dead band, so a thumb on the line does not flicker
  in and out of sprint). It used to fire at 0.66 of the radius, inside the
  ring, where players crossed it by accident. The ring gets a `.run` class
  while sprinting, because the knob stops moving at 0.62 of the radius and
  nothing else shows where the line is.
- **Sprint limiting is off**, by one number: `SPRINT_DRAIN` in
  `Sim::updateSprint` is 0, so stamina never falls. The hysteresis, the 6 s
  recovery, the HUD meter and the regression check are all still there; the
  check sets `stamina = 0` by hand, so it still tests the mechanism. To turn
  it back on, set `SPRINT_DRAIN` to 1/seconds (it was 1/16, and before that
  1/10).
- **Lay out each button from the corner it sits in**, not from the far edge.
  `DUCK` at `left: 42vmin` and `USE` at `right: 40vmin` overlap on a 412 px
  phone.
- **Position controls in px from the stage's own size, not `vmin`.** The
  controls are inside `#stage` (the viewport minus the footer), but `vmin`
  resolves against the viewport. In iOS Safari landscape the stage is about
  two thirds of the viewport height, so controls overlapped: JUMP over DRINK,
  MARK over LOAD, USE over AIM. `layoutControls()` computes one unit from the
  stage's box and writes px.
  - The vertical budget is per side: the left column (stick, DUCK) and the
    right (FIRE/AIM/LOAD/JUMP under the top cluster) never share a row.
    Horizontally they do, so that budget is a sum.
  - `GAP` is 4% of the unit. Without clearance the clusters met to the pixel
    and rounded into an overlap.
  - Do not clamp to `min(stageW, stageH)`; the budgets already account for
    shape.
- **Below about a 330 px stage, 40 px buttons and no overlap are
  impossible**: 13 controls, the smallest at 0.12 of the unit, need a unit of
  333 to reach 40 px. `mobile-check` requires 40 px only on real device sizes
  and only no overlap on the squeezed stress case. Do not lower the 40 px
  floor to make it pass.
- **`setPointerCapture` throws if the pointer is already gone** (a fast tap,
  or a synthetic test event). The throw skipped the rest of the handler, so a
  press was registered and never released, leaving the player walking or
  firing forever. Both calls are wrapped.
- **raylib sizes the web canvas from `window.innerWidth`/`innerHeight`**, not
  the element's box (`EmscriptenResizeCallback` in `rcore_web.c`), and clamps
  to the minimum window size first. The canvas is stretched over `#stage`, so
  the world was drawn squashed, and `SetWindowMinSize(640, 400)` rendered a
  412 px phone at 640 wide. The web build asks for a 240 px minimum, and
  `fitCanvas()` gives the element its backing store's aspect ratio inside the
  stage, letterboxing the rest. (The clamp is `CORE.Window.screenMin`.)
- **A flex container centring content taller than itself clips both ends and
  does not scroll.** On a landscape phone the splash's title went off the top
  and ENTER off the bottom. The fix is `overflow-y: auto` on the scroller and
  `margin: auto` on an inner block.
- **HUD text scales with window height, but a phone is narrow.** At 412 px
  wide, the title card's name was about 700 px and ran off both edges.
  `hudTextC` shrinks a line to 92% of the screen width (`fitSize`).
  `hudText`/`hudTextR` are corner blocks and do not. The title is drawn
  through `DrawText` for its own shadow and calls `fitSize` itself; change one,
  change both.
- **AIM on touch is a toggle, not a hold**, because holding it occupies the
  thumb needed to fire. The latch is in `input_web.cpp` because the game
  decides whether an aim is allowed (`Sim::updateAim`): when the sim refuses,
  it sets `dropAimLatch`, `Game::finishStep` releases it through
  `webReleaseAim()`, and the button does not stay lit. `canReload()` refuses while aiming, so a latched aim would
  block every LOAD tap: the poll drops the latch on a RELOAD press. A reload
  already running keeps the latch, matching holding RMB through a reload
  natively.
- **Starting a run must be a press, not a held state.** The title screen
  starts on `webStartGesture()`: a tap on open screen, or the stick crossing
  into a real push, recorded once per grab (`r.pushed` in the shell). Reading
  the stick's deflection instead dismissed the death card the moment its hold
  expired if the thumb was still on the stick, so the player never saw it. A
  tap is counted on `pointerup`, not `pointerdown`.
- **Double tap on iOS zooms the page.** `touch-action: manipulation` on
  `html, body` keeps pan and pinch and drops double-tap zoom; the canvas has
  `touch-action: none`. It must be on the document, not just `#touch`.
  `user-scalable=no` does nothing on iOS 10 and later.
- **`navigator.maxTouchPoints` describes capability, not the main input.** A
  touchscreen laptop reports touch points while the player uses a mouse.
  Default to touch from `(pointer: coarse)`, with `?touch=1` and `?touch=0`
  as overrides. The mobile check simulates a fine-pointer desktop with ten
  touch points.
- **Touch look sensitivity is `LOOK_GAIN * px * 0.0030` rad.** A thumb cannot
  lift and reposition mid-drag, so what matters is how far one drag turns
  you. At 1.35 a full swipe across a 412 px phone was about 95 degrees.
  `LOOK_GAIN` is 2.4, and `mobile-check` asserts the product (a 200 px drag
  turns 60-110 degrees), not either factor.
- **Testing touch with synthetic events:**
  - The handler checks `e.target.closest('.tbtn')` to tell a button from open
    screen. Dispatch events at `document.elementFromPoint(x, y)` and let them
    bubble; dispatching everything at `#touch` makes every gesture look like
    open screen. Test the cases that must not start a run as well as those
    that must.
  - Grab the stick by its own bounding rect. A probe at a fixed fraction of
    the viewport (0.14w, 0.72h) landed on DUCK on a tall phone.
  - Read the touch state before `pointerup`: lifting zeroes `moveX`/`moveY`.
  - `flex: 0 0 auto` shrinks a flex item to its content height, so measure
    the stage before setting it. The squeeze test read 132 px instead of 891.
- **`node tools/mobile-check.mjs` is the only check for the shell.** It loads
  `web/shell.html` in Chromium at eight sizes (including an iPhone in
  landscape with both Safari bars) and checks that:
  - no two controls overlap, at full stage size and with the stage squeezed
    to 64%;
  - the splash fits or scrolls with ENTER on screen;
  - the canvas keeps its aspect ratio at three backing sizes;
  - of the seven title-screen gestures, a middle tap, a sloppy tap, a stick
    push and a stick tap start a run, and a button press, a look drag and a
    cancelled press do not.

  Run it for any shell change. ESM `import` ignores `NODE_PATH`, and the
  sandbox's playwright is installed globally as CommonJS, so it arrives under
  `.default`; the script handles both. Without that, the error is a bare
  `ERR_MODULE_NOT_FOUND`.

## The touch dev panel (November 2026)

A phone has no F3. Three taps on the REC mark in the top left, each within
`REC_GAP` (450 ms) of the last, open a list of levels (`#dev` in
web/shell.html); a button there takes the player straight to that level.

- **The jump is `DevKeys::gotoLevel`** (-1 for none), handled with F3's N in
  `Sim::updateDevKeys`, so it lands the same way N does. It is not gated by
  `debugHud`, because touch cannot open the F3 HUD. It is in the trace as
  `devGotoLevel`; older traces omit it and replay with -1.
- **It reaches the game as `TouchFrame::gotoLevel`**, level + 1 with 0 for
  none, drained by `webInputPoll` like `pressed`. It is the struct's last
  field, at `HEAPU32[p + 9]`.
- **The REC zone is measured off the canvas** (`onRecMark`), at the HUD's
  scale of height / 850, and never smaller than 72 x 52 px.
- **`LEVELS` in the shell is in level-number order** (Level 94 is index 6,
  last): the button's index is the level it sends. A new level gets a row
  at its number, or every later button goes to the wrong level.
- **Its buttons act on `pointerup`, not `click`.** The double-tap guard cancels
  the touchend of a tap within 350 ms of the last, which also drops its click.
- `mobile-check` checks that two taps or three slow ones do not open it,
  three quick ones do, it stays inside the stage, and a button sets the level.

# Running headless and taking screenshots

The sandbox has no display, so everything runs under Xvfb. `tools/shot.sh`
starts one if needed:

```bash
tools/shot.sh out.png BACKROOMS_SEED=1337 BACKROOMS_LEVEL=0 \
    BACKROOMS_POS=15,15,0.8 BACKROOMS_SHOTFRAME=80
```

`BACKROOMS_SHOT` runs the game, captures one frame and exits. With
`BACKROOMS_SEED` and `BACKROOMS_POS` the result is repeatable apart from
light flicker, so the same command twice gives comparable images. Frames go to
`shots/` (gitignored), or to `SHOTS_DIR`.

- **`TakeScreenshot` writes relative to the working directory and rejects
  path separators**, so it only takes a bare filename. That is why the script
  `cd`s into the output directory.
- **Measure, do not judge by eye:**

  ```bash
  tools/pixdiff.py crop shot.png zoom.png 850 560 500 290 2.0   # zoom a detail
  tools/pixdiff.py diff before.png after.png                    # what changed, and where
  tools/pixdiff.py luma IMG...                                  # mean luma of each frame
  ```

  `diff` reports which eighth of the screen the differences are in, which
  tells a HUD change from a world change.

## Settings (environment variables, read at startup)

| variable | effect |
|---|---|
| `BACKROOMS_SHOT=out.png` | headless: run, capture one frame, exit |
| `BACKROOMS_SHOTFRAME=n` | which frame to capture (default 600; about 150 for quick sweeps) |
| `BACKROOMS_SEED=n` | fix the world seed |
| `BACKROOMS_NOBLACKOUT=1` | never schedule a blackout (default on under `BACKROOMS_SHOT`; pass `0` to capture one) |
| `BACKROOMS_LEVEL=n` | start on level n (0-6) |
| `BACKROOMS_POS="x,z,yaw[,pitch]"` | start position and heading in metres and radians; pitch (up +) photographs a floor or ceiling |
| `BACKROOMS_EXITS=1` | exit doors everywhere |
| `BACKROOMS_MENU=1` | stay on the title screen |
| `BACKROOMS_FLASH=1` | start with the flashlight on |
| `BACKROOMS_MANILA=1` | put a Manila Room in the chunk east of spawn (centre x 48, z 16) |
| `BACKROOMS_STOREY=n` | start on storey n (Level 0) |
| `BACKROOMS_RECORD=path` | record the sim's inputs, for `./replay` (shared/sim/trace.h) |
| `BACKROOMS_NIGHT=1` | presses F3's B on frame 20: on Level 94, dusk now and night 7 s later |
| `BACKROOMS_SPAWN=1` | presses F3's E on frame 100: the hunter ahead, or the Usher in the theater |
| `BACKROOMS_PEEK=n` | holds a peek from frame 40: -1 left, 1 right |
| `BACKROOMS_CHASE=1` | the hunter spawned on frame 300 chases; with `BACKROOMS_POS=15,15,0.8` and seed 1337 it catches you on frame 410, so the tape plays from there |
| `BACKROOMS_CLEAN=1` | no intro fade or HUD |
| `BACKROOMS_TIME=t` | fix rendering time (not the sim's) |

`BACKROOMS_NOENT` does not exist; old scratch scripts used it and it did
nothing. To remove Clark in a test, use F3 then `H`, or set `ent.nextSpawn`
far ahead.

In game, F3 shows the debug HUD. While it is up:

| key | effect |
|---|---|
| `B` | blackout now; on Level 94, the next dusk or dawn |
| `E` | spawn the level's hunter stalking about 12 m ahead (in the theater, the Usher 9 m ahead) |
| `C` | force a chase (also squeezes, so holding it does both) |
| `H` | remove the hunter |
| `G` | refill flares and ammo |
| `N` | next level |
| PageUp / PageDown | up or down a storey |

# The casino (November 2026)

Level 5 (`CASINO`, core/level_rules.h) is a gaming floor, and the fourth
level you reach: Level 94's exits lead to it and its exits lead to
Level 1. The hunter is a Smiler. The casino is not from the Backrooms wiki,
so CREDITS.md has no row for it.

- **Every chunk's room patch is one gaming floor** (`furnishCasino`,
  core/generate.cpp). The patch is cleared inside its outer wall
  (`clearPatch`, shared with the theater), which keeps the doors the room
  pass cut in it. Banks of `PROP_SLOTS` stand in pairs of rows back to back
  at chunk-local z = `CASINO_BANKS` and z + 1, split by the middle aisle at
  x = `CASINO_AISLE`. In two chunks of three one bank is `PROP_CARD_TABLE`s
  instead, staggered across its two rows. Columns may stand where the
  middle aisle crosses the walkways, and one drink machine stands against
  the north wall. The open plazas are off, as in the theater.
- **A slot cell is two machines with one collision box** (`slotBox`, a
  `turnedBox` from `SLOT_FRONT` to `SLOT_BACK`). Turn 0 faces -z with its
  back on the +z edge, turn 2 the reverse, so the two rows of a bank meet
  back to back. `seatBox` is now `turnedBox` with the seat depths; the
  numbers are unchanged. Both props count as hide spots.
- **A pull is decided in the sim** (`shared/sim/casino.cpp`). E within
  `SLOT_REACH` of a slot cell's centre (`slotInReach`) costs `SLOT_COST` and
  draws the prize from `slotRng` at once: a jackpot (`SLOT_JACKPOT`) one pull
  in 16, two doubloons one in 5, a can one in 12, else nothing. The reels
  then turn for `SLOT_SPIN` and the prize lands at the end. On average a
  pull pays back 0.9 doubloons plus the cans; the regression checks that a
  pull returns less than it costs.
- **The machines are a noise source** (`loudestNoise`): `SLOT_NOISE` (16 m)
  from the machine while the reels turn, and `SLOT_BELLS_NOISE` (40 m) for
  `SLOT_BELLS` after a jackpot. A jackpot also calls `callHunter`, the step
  the Usher's whistle and LEVEL FUN's music stop already took (spawn if
  hidden, chase either way), now one function.
- **`slotRng` is the casino's own stream**, reseeded in `applyLevel`, so a
  pull does not shift `grng` and the golden trace is unchanged.
- **The Sim field is `slotSpin`, not `slot`.** `slot` shadowed a local in
  weapons.cpp, which `-Wshadow` refuses (tools/core-check.sh).
- **The machines are plain boxes, handles included.** A chunk holds up to
  120 machines. With round handles (two 16-sided `roundPart`s, 112 vertices
  each) the worst chunk in the regression's 7x7 sample had 71,472 props
  vertices, past the 16-bit index limit; with box handles it has 49,392.
  The reels, the surround and the sign on top use vertex alpha 240, the
  shader's backlit print, so the machines glow in a dark room.
- **Floor doubloons are one cell in `CASINO_COIN_RATE` (60)**, about one
  per 300 m2 in mapdump's 129-cell sample. At 18 it was one per 86 m2, 20
  times Level 0's, and 12 doubloons buy the way out.
- **New sounds, all synthesized in port/sounds.cpp**: `SlotSpin` (its
  length is `Sim::SLOT_SPIN`), `SlotWin`, `Jackpot` and the distant
  `FarJingle` (3 variants, `Distant::Jingle`). They are the last `Sfx`
  values, so the game loads them with no platform code.
- **New surfaces**: `casinocarpet` (medallions on navy, 0.5 m repeat) and
  `casinowall` (gold flock damask on oxblood, no dado so it tiles at any
  height). The ceiling is the theater's `cinemaceil`. The skirting is gilt.

- **Blackjack at the card tables** (November 2026; `Sim::dealCards`,
  `hitCards`, `standCards`, `updateCards`, casino.cpp; `CARDS_*` and
  `CardHand` in sim.h). The use key within `CARDS_REACH` (1.6 m) of a
  `PROP_CARD_TABLE` cell's centre deals for `CARDS_BET` (1); the use key at
  that table takes a card; `InputFrame::jumpPressed`, moving `CARDS_LEAVE`
  (2.4 m) away, leaving the level or dying stands. The dealer draws to 17
  (an ace counts 11 where that does not bust; soft 17 stands). Win 2, push
  1, two-card 21 pays 3 unless the dealer also has one. An endless shoe:
  13 ranks at equal odds from `cardRng`, reseeded when `levelEntries`
  changes (checked in `updateCards`, so `applyLevel` is untouched), so
  `grng` is not moved. Hitting below 17 returned 0.95 a doubloon over 1,200
  hands in the scratch test. No noise and no new `Sfx` (`Click` per card,
  `SlotWin` on a win). The hand is drawn in `sceneDraws` as 63 x 88 mm cubes
  on the felt, on the player's side and the far side of the table's centre
  (axis-aligned, the long side on the axis nearer the player's line), face
  down in dark red; the HUD prints both hands with totals. The card table
  comes before the slot machines in `useWhatIsNear`; the two never share a
  cell. The casino is not in walk-l0-l2.trace.
- **Three card poker and roulette** (November 2026; `dealPoker`,
  `playPoker`, `foldPoker`, `pokerRank`, `betRoulette`, casino.cpp). Which
  game a card table holds is core's `World::tableGame(ci, ck)` (a hash
  with `sseed()`, a third each), so the sim and the drawing agree; about
  150 of each within 48 cells of spawn at seed 1337. Poker antes
  `POKER_ANTE` (it needs `POKER_PLAY` more in hand) and deals three cards
  each; E again plays and shows, SPACE, leaving or dying folds. Ranks are
  three card poker's: straight flush, trips, straight, flush, pair, high
  card, ace high or in A-2-3. The dealer qualifies with queen high: if not,
  the ante pays 1 to 1 and the play pushes; otherwise both pay 1 to 1 on a
  win. A straight or better pays an ante bonus (1, 4, 5) whatever the
  dealer holds. Roulette is one doubloon on red, or on black with crouch
  held; the European wheel (`ROULETTE_ORDER`, 37 pockets) settles after
  `ROULETTE_SPIN` (7 s) and pays 2. The ball is drawn at the start, so the
  sim knows the pocket the whole spin. A spin is a `ROULETTE_NOISE` (12 m)
  noise and plays `Sfx::RouletteSpin`, appended to the enum. Both draw
  from `cardRng`. Over the scratch test poker returned 0.984 of what was
  staked and roulette 0.971 (the true odds are 0.973); blackjack's 1,200
  hands came out the same as before the change. The wheel is drawn by
  `sceneDraws` on every roulette table within 6 cells: bowl, rotor, 37
  pocket blocks and a brass turret, with the ball falling into its pocket
  over the last 1.8 s. Poker cards are drawn like blackjack's with a pip.
- **A capture cannot stand within reach of a table.** `simPlace` puts the
  start at `findOpenSpot`, a cell's centre, 2 m from the table's, past
  `CARDS_REACH`. The capture hook moved the player 0.8 m in before pressing
  E.

# ATMs (November 2026)

Every level has cash machines set into its walls. Each sells one supply for
doubloons (`Sim::atmStock`, `useAtm`, shared/sim/atm.cpp). Until December
2026 they banked doubloons and the balance outlived a death; slice 3 of
docs/run-structure.md cut the bank (next to last bullet).

- **Where an ATM is, is core's `wallAtm(world, gi, gk, west)`**
  (core/layout.h), as for the phones and breaker panels: one solid edge in
  `atmRate(level)` (`ATM_RATE` in layout.cpp, per level), 0.65 of the way
  along it, `ATM_Y` (1.15 m) over the floor. It refuses the edges a breaker
  refuses, and the phone's and breaker's own edges, so neither of those
  moved. On Level 94 it only faces into a house (`World::indoors`): a
  house's outside walls carry its clapboards. The layout lists it as
  `FixtureKind::Atm` and the sim finds it through the same function.
- **The rates are per level** because the levels have very different
  numbers of walls. At 150 everywhere the Poolrooms had 0.04 a chunk.
  Measured over 64 chunks at seeds 1337, 7 and 99: 0.35 a chunk in the
  theater, 0.43-0.57 elsewhere.
- **The contract golden gained only ATM lines** (`kind 20`) and their
  chunks' fixture counts.
- **The mesher builds it from boxes** (`addAtm`, chunk_mesh.cpp): a dark
  blue surround, a sign lettered "ATM", a steel fascia, a hood, the screen
  with four buttons either side, a keypad with a red cancel key, a card
  slot with a green light, and the cash slot. The sign, the screen and the
  light use vertex alpha 60, the shader's plain emissive path, so an ATM
  shows in a blackout. Each part stands at least 8 mm off the one behind
  it. It is 0.22 m deep at the hood, inside the player's radius off the
  wall, so it needs no collision box.
- **What it sells is a hash in the sim** (`atmStock`), of the edge with
  `pickupSalt` (level, visit, storey), so a new visit restocks differently:
  `(h >> 8) % 10` is almond water 0-2, batteries 3-4 (+`ATM_BATTERY`, 0.6),
  a flare 5-6, a tape 7-8, a key 9. Prices are `ATM_PRICE` (2, 1, 2, 1, 3
  doubloons). Purchases are unlimited. Over 128 x 128 cells at seed 1337
  every level has every stock but the theater's keys.
- **The use key** within `ATM_REACH` (1.4 m) of one, in front of it and
  within a metre of its floor, is third in `useWhatIsNear`, after a ringing
  phone and a breaker panel, so it comes before the door and its crouched
  lock. It buys one (`Sfx::AtmCash`), which is an `ATM_NOISE` (10 m) noise
  for `ATM_NOISE_TIME` (1.2 s) in `loudestNoise`. Too few doubloons, a
  flare with the flares full or batteries with the torch over 0.95 is a low
  `AtmBeep` and a note, and no noise. Crouching changes nothing.
- **The bank is gone** (December 2026): `Sim::bank`, `ATM_FEE` and the
  crouched withdrawal. A run is one descent, so doubloons are for spending
  on the way down; what a death keeps is slice 4's question. The wall notes
  that said the machines keep money after death now say what they sell.
- The HUD line at an ATM says "E · buy <item> · N doubloons", with a
  second line when the purchase would be refused.
- Both sounds are synthesized in port/sounds.cpp and are the last two `Sfx`
  values. No rng, the new fields are not in the trace digest, and
  walk-l0-l2.trace plays back unchanged.
- **The casino's poker and roulette (#235) failed `tools/core-check.sh`**
  on main: a local `deck` shadowed `Sim::deck`, and the roulette loop in
  `sceneDraws` redeclared `pci`, `dx` and `dz`. They are `shoe`, `wci`,
  `ox` and `oz` now. The check was run before the last edits to those
  lines; run it again after any edit to shared/.

# Wall vents (December 2026)

Levels 0 and 1 have duct grilles at the foot of walls. Crouched, the use key
at one crawls through a duct to another grille, out of the hunter's sight
(`Sim::enterVent`, `updateVents`, shared/sim/vents.cpp).

- **Where a grille is, is core's `wallVent(world, gi, gk, west)`**
  (core/layout.h), as for the phones, breakers and ATMs: one solid edge in
  `VENT_RATE` (36), at the edge's middle, `VENT_Y` (0.34 m) over the floor
  of the side bit 4 of the hash picks, with its own salt. The ATM's
  exclusions plus an ATM's edge, and not in a raised or sunken cell. The
  layout lists it as `FixtureKind::Vent` (tone 1 on Level 1); the sim finds
  it through the same function. Over 64 chunks at seeds 1337, 7 and 99:
  1.8-2.2 a chunk on Level 0, 1.5-1.8 on Level 1; 74-88% have another
  within 6-20 m.
- **The contract golden gained only vent lines** (`kind 21`) and their
  chunks' fixture counts.
- **The mesher builds it from boxes** (`addVent`, chunk_mesh.cpp): a black
  plate for the duct, a frame, seven louvres and four screws, at 6, 8-22, 25
  and 33 mm off the face. Its foot is 0.05 m over Level 0's 0.12 m
  skirting. No collision box: it is inside the player's radius.
- **The crawl**: crouched past `VENT_CROUCH` (0.5), the use key within
  `VENT_REACH` (1.2 m) of a grille, in front of it and within a metre of its
  floor, finds the nearest other grille `VENT_MIN`..`VENT_MAX` (6-20 m) in
  a straight line (`findVentDest`; on Level 1 not one with a crate in
  front). It is after the ATM in `useWhatIsNear`: standing, the press
  falls through to the doors; crouched with a grille and a door both in
  reach, it crawls rather than locks the door; at a mantrap it springs the
  trap first. None: "the duct behind this grille is blocked". Otherwise the
  player is held at the grille for `VENT_ENTER` (0.8 s) plus the distance
  at `VENT_CRAWL` (1.8 m/s), with the screen dark (`hudDraws`), then put
  `VENT_OUT` (0.5 m) in front of the other grille, facing out of it.
- **In the duct**: `Sim::step` clears the movement, jump, sprint, fire,
  aim, reload, throw, use, drink and chalk inputs; `updateHiding` sets
  `hidden`; the hunter's find (`FIND_REACH`) is skipped; `loudestNoise`'s
  footstep term is 0. `enterVent` sets `hidden` itself, because
  `updateHiding` has run before the use key that tick, and a hunter 1.5 m
  off lunged on it.
- **Noise**: lifting a grille and pushing one out is `VENT_GRATE_NOISE`
  (10 m) at it for `VENT_GRATE_TIME` (0.5 s). The thumps in the duct
  (`Sfx::VentCrawl` every `VENT_THUMP_GAP`, 0.5 s) are sound only. As a
  noise at their point along the duct (3.5, 6 and 9 m were tried), a hunter
  that heard the first followed the duct and waited at the far grille: with
  him 6 m off at the start, within 2.3 m of it in 5 of 18 crawls. Without,
  1 in 18.
- **Sounds, synthesized in port/sounds.cpp**: `Sfx::VentGrate` (a struck
  steel panel, partials 412-2950 Hz, and a scrape) and `Sfx::VentCrawl` (2
  variants: an 85/92 Hz thump, panel partials and a 9 ms comb). They sit
  after `Squawk` in the enum, not at the end, so they do not touch the
  lines the open PRs insert after `TrapSnap` and `CanSet`. Nothing after
  `Squawk` plays in walk-l0-l2.trace.
- **The parameter of `Sim::step` is `given`**: it copies it to `in` and
  clears the crawl's inputs there, so every update below reads the cleared
  frame.
- State resets when `levelEntries` changes (checked in `updateVents`). No
  rng, and the new fields are not in the trace digest; walk-l0-l2.trace
  plays back unchanged.

# The casino's cigarettes (November 2026)

A gold pack of cigarettes is the casino's find, placed and drawn like the
revolver. They only work in the casino.

- **The pack is a pickup** (`Pickup::Cigarettes`, `Sim::cigsAt`): one empty
  floor cell in `CIGS_ODDS` (607), casino only, about one every three
  chunks (20-25 in 64 chunks at seeds 1337, 7 and 99). It holds
  `CIGS_PER_PACK` (10). Like the revolver it stays placed once found, and
  `collectPickups` and the scene skip it.
- **It is a held item, `WEAPON_CIGS`**, after the deck so no other weapon's
  number changes. Key 6 (`InputFrame::pickCigs`) and the wheel reach it only
  when `weaponAvailable` says so: found, and in the casino. `applyLevel`
  puts out a lit one and drops to hands outside the casino; the pack is kept.
  The wheel loops `weaponAvailable`, which replaced the revolver's one skip.
- **The fire button lights one, then takes drags** (`updateSmoking`,
  casino.cpp). Lit, it burns `SMOKE_TIME` (45 s) and each drag `DRAG_BURN`
  (4 s) more. A drag is `DRAG_TIME` (2.4 s): an inhale of `DRAG_IN`, then a
  breath out or, one drag in `COUGH_ODDS` (4, from `smokeRng`), a cough.
  A drag gives `DRAG_SANITY` (0.03) and cuts fear. A cough is a noise
  (`COUGH_NOISE`, 14 m, for `COUGH_TIME`). Switching away stubs it out.
- **A lit ember means the player is never in shadow** (`inShadow`), so a
  chasing hunter sees them at full range in the dark.
- **`smokeRng` is its own stream**, and the trace digest does not include
  the new fields, so the golden trace is unchanged. `pickCigs` is a new
  input field; old traces omit it and replay with it false.
- **Drawing is shared** (port/draw.cpp): the loose pack is shapes
  (`cigarettePackDraws`) under the revolver's glow (`findGlowDraws`, renamed
  from `revolverGlowDraws`), and the cigarette in hand is `Held::Cigarette`,
  shapes in `heldDraws`: filter, paper shortening as it burns, an ember
  that flares on the inhale, a thread of smoke, and a cloud after each
  breath out. It needs no platform code.
- **Sounds, synthesized in port/sounds.cpp**: `Lighter`, `Drag` (its length
  is `Sim::DRAG_IN`), `Exhale`, `Cough` (3 variants).
- **Ash** (`Smoke::ash`, `growAsh`, `dropAsh`): every second of burning,
  drags included, adds `CIG_PAPER_M * CIG_BURNS / SMOKE_TIME` (1.17 mm) of
  ash, the same length the paper loses in `cigaretteDraws`, so the ash never
  outgrows what burnt. The reload input (R, touch LOAD) while lit and not
  dragging starts a flick of `FLICK_TIME` (0.35 s); at its middle the ash
  drops and `Sfx::AshTap` plays. Past `ASH_MAX` (22 mm, about 19 s) it drops
  silently. A drag cannot start during a flick. The ember sits where the
  paper meets the ash and dims by up to 40% under a long ash; the ash droops
  as it grows. Fallen ash is three flakes for 0.6 s in the view's frame. It
  changes nothing else: `inShadow` still counts any lit cigarette. The
  touch HUD names ITEM, FIRE and LOAD instead of 6, click and R.
- **It burns to the filter** (`CIG_BURNS` 0.97; it was 0.85, which left 9 mm
  of paper when it went out). Burnt down, the butt smoulders for
  `BUTT_TIME` (4 s, `Smoke::buttT`) and the fire button lights the next from
  it (`lightCigarette`), with no lighter. Any ash left drops as it ends.
  `heldItem` keeps the hand up while the butt smoulders, or the last
  cigarette vanished from the hand the moment it burnt down.
- **The lighter can fail**: one strike in `LIGHTER_FAIL_ODDS` (3), never
  more than `LIGHTER_FAILS_MAX` (2) in a row, only sparks
  (`Sfx::LighterSpark`, a spark drawn at the tip for `SPARK_TIME`). Drawn
  from `smokeRng`.
- **Moving faster than `ASH_SHAKE_SPEED` (4 m/s, so a sprint) breaks the ash
  off at `ASH_MAX_SHAKEN` (8 mm).** `growAsh` reads the velocity the movement
  step left.
- **The lucky cigarette.** A found pack sets `luckyLeft`; the last one
  lit from it (`cigs` reaching 0) is the lucky one (`Smoke::lucky`), and
  lighting it sets `charmed`. `hurtPlayer` turns the next hit with damage
  into a miss: grace and push as usual, no damage, `Sfx::Scare` high instead
  of `Hurt`, and a HUD note. `beginDescent` clears both. The inventory line
  says "the lucky one is last" and "lucky".

# Security cameras in the casino (December 2026)

The casino's lights keep the Smiler out, so standing under them was always
safe. Dome cameras now watch the lit floor (`Sim::cameraAt`,
`updateCameras`, `bulletHitsCamera`, shared/sim/cameras.cpp; `CAM_*` and
`SecurityCam` in sim.h). The cameras are the game's own, not the wiki's, so
CREDITS.md has no row for them.

- **Where a camera is, is one hash** of the fitting's grid index with
  `pickupSalt`: one working fitting (no gap, not dead) in `CAM_ODDS` (3), at
  the centre of the cell to its +x +z, `CAM_DROP` (0.14 m) under that
  cell's ceiling, when the cell has floor, no pillar and the fitting's
  ceiling height. Casino only. 276-283 in 64 chunks at seeds 1337, 7 and 99
  (4.3-4.4 a chunk). No core change, so the contract goldens are unchanged.
- **Where it points is `cameraYaw`**: one of eight facings from the hash,
  plus `CAM_SWEEP` (0.9 rad) x sin(TAU x `camClock` / `CAM_PERIOD` (9 s) +
  a hashed phase). `camClock` is sim time from the level entry.
- **What it sees**: the player within `CAM_RANGE` (11 m), or
  `CAM_CROUCH_RANGE` (6.5 m) crouched past `CAM_CROUCH`; within
  `CAM_HALF_COS` (0.85, 32 degrees) of its facing in the horizontal plane
  (anywhere within 0.5 m of under it); within `CAM_FLOOR` (1.5 m) of its
  floor; not `hidden`; in line of sight; and lit: `lightAt` at `CAM_LIT`
  (0.25) or more, or the flashlight or a cigarette lit. With
  `blackoutCur` under 0.5 none sees. Over the lit floor of seeds 1337, 7 and
  99 (every third cell), 21-23% is in some camera's view at a given moment
  and 42-48% at some point of the sweep.
- **The watch**: `camWatch` rises at 1/s while any camera sees the player
  (a `Click` at 1.9 on the first tick) and falls at 0.5/s otherwise; fear
  rises with it. At `CAM_SPOT` (1.6 s) the power is cut for `CAM_CUT` (20 s)
  as a breaker cuts it (`blackoutEnd`, `powerCut`, `nextBlackout` at least
  `BREAKER_AFTER` after it, `Sfx::Breaker` at 0.8), so the use key at a
  panel ends it. `callHunter` runs, and every camera rests `CAM_REST` (45 s,
  `camRestUntil`). Under a camera in light, the cut came 1.8 s after
  arrival in all 60 scratch trials (the list is refreshed every
  `CAM_SCAN_GAP`, 0.25 s), and the hunter was called in all 60.
- **`cams` is the list within `CAM_LIST_R` (26 m)**, rebuilt every
  `CAM_SCAN_GAP`. Bullets and the drawing read it. A shot tests a
  `CAM_BOX` (0.16 m) box round each dome as target 5 (`camHit` is the
  index); `bulletHitsCamera` puts the fitting in `camsBroken` for the visit.
  `updateCameras` clears both when `levelEntries` changes, so `applyLevel`
  is untouched.
- **`updateCameras` runs after `updateMoths` and before `updateEntity`**, so
  a call is acted on in the same tick.
- **Drawn by `sceneDraws`** (port/draw.cpp) from `cams`: a stem, a mounting
  plate, a smoked dome 0.13 m in radius, and a housing and lens along the
  facing, 29 degrees down, lit by `propLum`. Powered, an additive red LED
  blinks at 1 Hz (steady and larger while it sees the player); awake, a red
  cone 3.5 m long and as wide as `CAM_HALF_COS` shows its view, alpha 11
  (24 while it sees), writing no depth. Broken, the housing hangs down and
  neither shows.
- The HUD says "a camera sees you · get out of its view, or shoot it" while
  `camWatch` is over 0, in the moths' line, which it takes over.
- No rng and no new `Sfx`; the new fields are not in the trace digest.
  walk-l0-l2.trace never reaches the casino and plays back unchanged.

# Notes on the walls (December 2026)

Every level has notes pinned to its walls, each stating one of the level's
rules (`Sim::wallNoteAt`, `readNote`, `updateNotes`, shared/sim/notes.cpp).
The game has many rules that nothing on screen explained; the notes are where
a player learns them.

- **Where a note is, is a hash in the sim**, of the edge with `pickupSalt`
  (level, visit, storey), so a new visit has new notes, as for the loose
  items: one solid edge in `noteRate(level)` (120, 100, 14, 160, 36, 55, 11
  for Levels 0-6), only where core's `wallEdgeBare` is true (no wall
  fitting, scrawl, lift, spall, poster, phone, breaker or ATM on the edge,
  the tests `wallAtm` makes), on the side bit 5 of the hash picks, with
  floor and no prop, pillar or pool there, not in an auditorium, and on
  Level 94 only facing into a house. 0.2-0.35 of the way along the edge,
  clear of an ATM at 0.65, `NOTE_Y` (1.45 m) +-0.06 over the floor.
  Over 64 chunks at seeds 1337, 7 and 99: 0.33-0.70 a chunk on every level.
  The Poolrooms have few walls, hence 14.
- **The text is `(h >> 16) % wallNoteCount(level)`** into that level's list
  in notes.cpp (17 on Level 0, 4-11 elsewhere), four lines each, read by
  `wallNoteLine`. Every line states a rule the sim has; a rule that changes
  changes its note.
- **The use key reads one** within `NOTE_REACH` (1.3 m), in front of it,
  within a metre of its floor and facing it within 60 degrees. The facing
  test keeps a note beside a doorway from taking the use key from the door.
  It sits after the Usher and before `useDoor` in `useWhatIsNear`, and the
  HUD line ("E · read the note", "read the note again") before the present's
  in the prompt chain.
- **Reading** sets `reading.t` to `NOTE_SHOW` (12 s) and plays
  `Sfx::NotePaper`. The use key at the same note puts it away (fade 0.4 s),
  as does walking `NOTE_LEAVE` (2.4 m) from it, a level change or a death.
  The first read of each note in a visit (`notesSeen`, keyed by edge and
  storey, cleared when `levelEntries` changes) adds `NOTE_SANITY` (0.04).
- **The open note is a HUD panel** (`hudDraws`): ruled paper with a red
  margin, the lines in blue-black, above the crosshair so it clears the use
  line at `sh / 2 + 46`.
- **The sheet on the wall is drawn by `sceneDraws`** within 9 cells: an A5
  box 3-5 mm off the wall, a 4 mm stroke of ink per word at 2.2 mm a
  character, and a red pin, lit by `propLum`. The strokes run along the
  reader's right (`{ n.z, 0, -n.x }`); along +x or +z they ran right to left on half the
  walls.
- **`Sfx::NotePaper`** (`makeNotePaper`, port/sounds.cpp): five band-passed
  noise grains at 2.2-4.5 kHz over 0.31 s with a 600 Hz body, and 34
  crackles into 5-7.5 kHz resonators. It sits after `HoldBreath` in the
  enum, not at the end, so it does not touch the lines the open PRs insert
  after `TrapSnap`, `Squawk` and `CanSet`. Nothing after `HoldBreath` plays
  in walk-l0-l2.trace.
- No rng, and the new fields are not in the trace digest; walk-l0-l2.trace
  plays back unchanged. `wallEdgeBare` only reads, so the contract goldens
  are unchanged.

# Light switches (December 2026)

Levels 0 and 1, LEVEL FUN, the theater and the casino have light switches
beside their doorways. The use key turns the room's lights off or on, and on
the Smiler's levels the Smiler walks to a switch and turns off a light that
keeps it out (`Sim::switchAt`, `switchRoom`, `flipSwitch`,
`smilerToSwitch`, shared/sim/lights.cpp).

- **Where a switch is, is a hash in the sim**, of the edge with `pickupSalt`:
  a bare solid edge (core's `wallEdgeBare`, from the notes) whose neighbour
  along the same wall line is a doorway (`WALL_DOOR`, `WALL_SHUT` or
  `WALL_LOCKED`), one in `switchOdds(level)` (12, 5, -, 9, 1, 6 for Levels
  0-5), on the side bit 5 picks, `SWITCH_FROM_JAMB` (0.16 m) from the shared
  corner and `SWITCH_Y` (1.2 m) over the floor. The side cell must have floor
  and no prop, pillar or pool, and not be an auditorium. 2.2-3.8 a chunk on
  every level at seeds 1337, 7 and 99 over 64 chunks. A switch whose room has
  no working fitting is not placed.
- **Its room** (`switchRoom`) is a flood from the cell it faces into, through
  `WALL_NONE` edges only, at most `SWITCH_ROOM_CELLS` (64), each cell centre
  within max(`SWITCH_ROOM_M` (8 m), the grid pitch) of the switch. A fitting is
  in it when two of the four cells round its centre are; fittings missing for
  another reason (an opening, the Manila Room, an auditorium) are left out.
  4.4 fittings a switch on Level 0, 1.3-1.9 elsewhere. The list is taken when
  the switch goes off and kept (`SwitchOff`), so a wall that shifts later does
  not change what turns back on.
- **Which fittings are off is core's `World::lightsOff`** (grid index and
  absolute storey), set from every switch that is off by `setLightsOff`, which
  rebakes the chunk of each fitting that changed; the sim sets
  `shadowsStale`. `unloadAll` clears it, so a new level starts with every light
  on. `fittingFor` reports such a fitting as `FittingGap::SwitchedOff`, so:
  - the mesher builds it with its luminous faces as a plain opal diffuser in
    the props slot (vertex alpha 254), which neither the shader's panel path
    lights;
  - the sim's `lightAt` skips it, so `inShadow`, `smilerBarred` and the
    Smiler's burn follow;
  - `buildOccupancy` sets `OCC_NO_FITTING` at its corner on the player's
    storey, and computes bit 6 and the fitting masks whenever one is off, on
    any level. With nothing off on a level without storeys it returns as
    before, so the contract golden's occupancy hashes are unchanged.
- **The shader reads the occupancy byte on every level** (`own` in
  `roomLight`, web/src/shaders.cpp, and `Own` in `BRRoomLight`,
  BackroomsWorld.ush). It was read only when `uStoreyH > 0`, so a switched-off
  fitting on Level 1 still lit the room. It costs one texel fetch per fragment
  on the levels without storeys. `lightAtCPU` checks `OCC_NO_FITTING` on every
  level for the same reason. The specular lobe does not check the masks (as
  for openings), but every level with switches has floor gloss under the
  0.10 cut.
- **The use key** within `SWITCH_REACH` (1.4 m), in front of it, within a
  metre of its floor and aimed within `SWITCH_AIM_COS` (0.9, 26 degrees) of
  it flips it. The aim keeps the doorway beside it from losing the use key: a
  player looking at the door is about 40 degrees off the switch. It is after
  the Usher and before the notes and `useDoor` in `useWhatIsNear`, and the HUD
  line ("E · turn the lights off" or "on") is before the note's. A flip is
  `SWITCH_NOISE` (6 m) for `SWITCH_NOISE_TIME` (0.3 s) in `loudestNoise`.
- **The Smiler and the switches** (`smilerToSwitch`, called from
  `hunterChase` and `hunterStalk`). When its waypoint or the player is barred
  by light it looks, every `SMILER_SWITCH_SCAN` (0.5 s), for the nearest switch
  that is on within `SMILER_SWITCH_R` (16 m) that controls a working fitting
  within `lightAt`'s reach of the barred point, and walks to the point
  `SWITCH_STAND` (0.55 m) out from it. A switch is inside its lit room, so on
  the way it does not stop at the edge of the light, and it is sent away after
  `SMILER_SWITCH_BURN` (2 s) in light instead of `SMILER_BURN` (0.6 s).
  Requiring a dark standing point first, it reached a switch in 10 of 49
  scratch trials; now 37 of 52. Within `SMILER_SWITCH_REACH` (0.9 m) it turns
  the switch off, plays `Sfx::LightSwitch` panned and scaled by distance, and
  the HUD says "a switch clicked · the lights went out" for
  `SWITCH_HEARD_TIME` (3 s). Then `SMILER_SWITCH_GAP` (6 s) before the next,
  and it gives up on one after `SMILER_SWITCH_GIVEUP` (15 s). No rng.
- **Drawn by `sceneDraws` within 9 cells**: a cream plate 80 x 120 mm, a dark
  slot and a rocker shifted up when on and down when off, lit by `propLum`.
  It needs no platform code.
- **`Sfx::LightSwitch`** (`makeLightSwitch`, port/sounds.cpp): two noise
  bursts 18 ms apart into pairs of resonators (3.4/1.6 kHz, then 4.6/2.2 kHz),
  0.12 s. It sits after `NotePaper` in the enum, not at the end; nothing after
  `HoldBreath` plays in walk-l0-l2.trace. **`toPcm` fades the first and last
  4 ms of every clip**, so a transient there is lost: with the press at 0 ms
  the clip peaked at 0.24 of full scale instead of 0.7. The press starts at
  5 ms.
- None of it draws from `grng` and the new fields are not in the trace digest;
  walk-l0-l2.trace presses no use key at a switch and plays back unchanged.
  `lightsOff` is empty unless a switch is off, so the contract goldens are
  unchanged.

# Shooting out lights (December 2026)

A revolver round that reaches a ceiling fitting breaks it
(`Sim::rayHitsFitting`, `bulletHitsFitting`, shared/sim/lights.cpp;
`World::breakLight`, core/world.cpp).

- **The hit test is a box round the lens**, in `updateBullets` as target 6,
  in the same nearest-hit race as the actors: `PANEL_HALF` square from
  `FIT_BOX_BELOW` (3.5 cm) under the lens plane to 2 mm under the ceiling;
  on Level 0 the lens is flush, 1 cm under the ceiling, so the box starts
  there; on Level 1 it is the batten, `BATTEN_HALF_LEN` (0.84 m) by
  `BATTEN_HALF_W` (0.165 m), up to the reflector. It runs before the body
  tests and its bottom face is below the lens quad, so it wins over the
  tracer's ceiling hit. Only fittings with no gap or `SwitchedOff`, on the
  current storey; dead ones break too. Scratch test, seed 1337: every
  fitting aimed at within 6 grid steps of spawn was hit, on six levels, and
  every round fired straight up between fittings missed.
- **Which fittings are broken is core's `World::lightsBroken`**, by grid index
  and absolute storey, like `lightsOff`. `fittingFor` reports one as
  `FittingGap::Broken`, which wins over `SwitchedOff`, so a switch cannot
  turn it back on. Everything that skips a gap skips it: `lightAt` (so
  `inShadow`, `smilerBarred` and the Smiler's burn), moths, and
  `buildOccupancy`, which marks it `OCC_NO_FITTING` in the same loop as the
  switched-off ones. `unloadAll` clears it.
- **`switchRoom` keeps a broken fitting in its room**, and `cameraAt` keeps
  a camera beside a switched-off or broken fitting. Without the first a
  switch whose only working light was shot left the wall; without the
  second a camera vanished from the ceiling when its light went out (this
  was already true of the switches).
- **A centre is never on a chunk edge** ((g + 0.5) x ls is not a multiple of
  32 for ls 4, 8 or 12), so `breakLight` rebakes one chunk, which holds the
  fitting and all four of its glass cells.
- **The glass is `floorGlass`**: true on all four cells round a broken
  fitting's centre that pass the plain-floor test, on any level with
  fittings. So the mesher builds `addFloorGlass` there and the footfall test
  plays `GlassStep` and `GLASS_NOISE`. With nothing broken `floorGlass`
  returns what it did (the `DECOR` test moved after the corner test), so the
  contract goldens are unchanged.
- **The mesher draws it** (`addFitting`, `broken`): the frame or tray
  without its luminous faces, a dark face (30, 29, 27) for the empty tray
  6 mm (Level 0) or 6 cm over the lens plane, and 2-3 pieces of lens a side,
  3 mm thick, each 1 mm higher than the last; Level 1's batten keeps two
  stubs of tube in each end cap. The shapes are an `Rng` of the grid index.
- **`Sim::lightBursts`** (at most `LIGHT_BURSTS`, 8, aged in `updateSwitches`
  and cleared on a level entry): `sceneDraws` drops 18 pieces of lens from
  it under 9.8 m/s2 for `LIGHT_BURST_TIME` (1.1 s), hidden at the floor.
- **A swarm resting under it comes off at the player** (`stirMoths`, the
  stir that walking past it does), since `mothSwarmAt` needs a working
  fitting and the swarm would otherwise vanish.
- **`BulletImpact::body` is set for targets 0-4 only**, so a fitting (and
  a casino camera, which was drawn red before) sparks like a wall instead
  of showing the red of a hit body.
- It plays `Sfx::GlassBreak` at 1.25. The note line says once a visit "the
  light is out. that corner is in shadow." (or, on the Smiler's levels, "it
  can come in there now."). Level 0 and Level 1 have a wall note each.
- **Captures: a rebuild of the shadow grid changes a Level 0 frame by
  about 30% of its pixels** (seed 1337, `BACKROOMS_POS=15,15,0.8,0.35`, frame
  100), whatever caused it: setting `shadowsStale` alone at frame 40 did the
  same. So a before/after of anything that sets `shadowsStale` needs the
  "before" capture to set it at the same frame. Against that, breaking the
  fitting at (18, 18) changed 1.0% of pixels, round it (noise 0.22%).
- No rng (the burst's shapes are a hash), no new `Sfx`, nothing in the trace
  digest. walk-l0-l2.trace fires no round at a fitting and replays
  unchanged.

# Ambient occlusion (December 2026)

The post pass darkens corners and contacts from the scene's depth
(`ambientOcclusion` in `POST_FS`, web/src/shaders.cpp; `loadSceneTarget`,
web/src/game.cpp).

- **The scene target's depth is a texture.** `LoadRenderTexture` gives a
  depth renderbuffer, which no shader can read, so `loadSceneTarget` builds
  the framebuffer itself. On the web it makes the depth texture with raw GL
  as `GL_DEPTH_COMPONENT24`: raylib 5.5's `rlLoadTextureDepth` passes the
  unsized `GL_DEPTH_COMPONENT` on WebGL. If the framebuffer is incomplete it
  falls back to `LoadRenderTexture` with a warning, and `sceneDepth` false
  sets `uAo` to 0. Native builds use `rlLoadTextureDepth`.
- **The depth is bound with `SetShaderValueTexture` after `BeginShaderMode`**,
  for the one `DrawTextureRec`. A batch draw binds it; `DrawMesh` would not.
- **A depth sample is turned back into a view-space point** with the near
  and far planes (`rlGetCullDistanceNear/Far`: 0.01-1000 on raylib 5.5, the
  web; 0.05-4000 on the sandbox's 6.x) and the half-angles of the scene
  camera's FOV (`sceneFovY`, set in `renderScene`). There is one projection
  for the whole scene pass, viewmodels included. A pass drawn with another
  projection would need its own linearisation.
- **The rule**: eight taps on a golden-angle spiral within `AO_R` (0.75 m)
  of the point, turned per pixel by interleaved gradient noise; each tap
  counts by the cosine of its direction above the point's surface, less
  `AO_BIAS` (0.12), fading out by `AO_R`. So a flat surface occludes
  nothing however it is seen. The normal comes from the neighbour on each
  axis nearer in depth, so a silhouette's normal is its own side's. The
  result is averaged over each 2 x 2 quad with `dFdx`/`dFdy`.
- **The normal is taken `AO_NSTEP` (3) pixels out, from the side that
  continues the surface straight** (the depth two steps out extrapolated
  through the first). The contact-shadow strips along walls and floors
  stand a few mm proud and write depth; picking the neighbour nearer in
  depth tilted the normal at each strip's edge, and every strip's outline
  showed as a thin dark line on the floor and wall, plainest walking up to
  a wall. One pixel out, the skirting's top and door thresholds drew lines
  too. A sample also has to stand `AO_RISE` (2 cm) off the surface to
  count, and a pixel farther than both neighbours on an axis (a crack
  between triangles) is not shaded.
- **Viewmodels are left out both ways**: a point nearer than `AO_NEAR`
  (0.36 m; they sit inside 0.34 m) is neither shaded nor counted as a tap,
  or the gun would put a dark halo on the wall behind it.
- **Bright pixels keep their brightness** (`smoothstep(0.80, 0.97)` of the
  largest channel), so tubes, lamps and exit signs are not dimmed at their
  edges. It fades out from 20 to `AO_FAR` (34 m), inside the fog, and the
  sky (depth 1) is skipped.
- **Billboards write depth over their whole quad**, so a sprite within 0.75 m
  of a wall would darken a rectangle of it. At the distances the hunters
  stand it did not show in captures; if it does, draw the sprites after the
  depth the post pass reads, or discard their transparent texels.
- **Strength** is `AO_STRENGTH` (0.85, render.cpp). Twelve taps looked the
  same as eight and cost 13% of a software-rendered frame against 3%.
- Mean luma in captures falls 1-2% on Levels 0, 1, 2 and 94 and about 4.5% on
  LEVEL FUN, whose dark ceilings meet many walls. A LEVEL FUN capture at frame
  80 can land after the Partygoer spawns, and his dark area dims the room by
  15%; compare at frame 40.

# A sharper picture (December 2026)

The post pass smooths edges, puts a glow round lights and blurs less, and
Level 0's carpet has a pile you can see (`smoothEdges`, `lensGlow` in
`POST_FS`, web/src/shaders.cpp; `makeCarpetSurface`).

- **Edges are smoothed in the post pass (FXAA).** The scene target has no
  multisampling (`FLAG_MSAA_4X_HINT` only reaches the window's own
  framebuffer), so every edge stepped in whole pixels. `smoothEdges` leaves a
  pixel alone when its 3 x 3 luma range is under max(0.04, 12% of the
  brightest), so the carpet and paper grain are not blurred.
- **The glow reads the scene's mip chain.** `renderScene` rebuilds it after
  `EndTextureMode` (`rlGenTextureMipmaps`, then `SetTextureFilter`
  trilinear, or `textureLod` reads level 0). `lensGlow` takes levels 3-6
  above `GLOW_FROM` (0.82). It is the fallback's glow: with a scene of light
  (next section) `lightBloom` replaces it. At 0.55 the whole lit ceiling glowed and the
  picture washed out. The camcorder's reel samples the same texture, now
  with mips.
- **The post pass clips to 1 before its contrast curve.** `c*c*(3-2c)` turns
  down past 1; with the glow's overshoot a tube's centre went blue. The
  tone curve's output is in 0..1, so with a scene of light this holds by
  construction.
- **The carpet's tufts, brushing and grime** are wrapped noise in the tile
  (`TUFT`, `BRUSH`, `GRIME`), and `CARPET_LUMA` is 132 (was 147.8), so the
  floor is darker than the paper as in photographs of Level 0. Grime at
  0.22 made camouflage blotches: "ordinary floors have clean albedo" still
  holds, so keep it faint.

# The scene is light (December 2026)

The scene target holds light, not a picture, where the GPU can draw into
half floats: the world shader writes its lighting unbounded and the post
pass exposes, blooms and tone maps it (`loadSceneTarget`, `loadExposure`,
`adaptExposure`, web/src/game.cpp and render.cpp; `EXPO_FS`, `SPRITE_FS`,
`TONE_FS`, `lightBloom` in web/src/shaders.cpp).

- **`uHdr` in both shaders says which.** `loadSceneTarget` tries
  `PIXELFORMAT_UNCOMPRESSED_R16G16B16A16` first and falls back to bytes, in
  which case the world shader tone maps as before (`sceneHdr` false) and
  the post pass takes its old glow and bloom. WebGL 2 draws into half
  floats only with `EXT_color_buffer_float`, which emscripten enables.
- **The eye adapts** (`EXPO_FS`): each frame one pixel is drawn from the
  scene's mip chain at the level about 16 px across (a 5 x 5 log average,
  weighted to the middle) and the other pixel's last value, `EXPO_TAU`
  (1.6 s). It goes `EXPO_STRENGTH` (0.45) of the way, in logs, to
  `EXPO_KEY`, clamped to 0.55-1.7, so a dark level stays dark. At 0.55 and
  2.2 the theater's lobbies were as bright as Level 0. Both pixels are
  cleared to 0, which the shader reads as no value yet and answers with the
  target, so a capture starts adapted.
- **A tube's face is `TUBE_HDR` (3x) brighter as light** and exit signs
  `SIGN_HDR` (1.6x). Past white they look the same; what changes is how
  much they bloom (`BLOOM_FROM` 1.0 to `BLOOM_FULL` 10 of exposed light,
  mip levels 1.5-5.5).
- **raylib-shader draws go through `SPRITE_FS`**, the inverse of the tone
  curve: sprites, particles and shapes are coloured as a picture (lit by
  `lightAtCPU`), and the target holds light. render.cpp wraps every
  `drawScene` loop in it. A new loop of raylib draws into `rt` needs the
  same, or it comes out about a third darker and flatter.
- **The camcorder's reel copies the scene through `TONE_FS`**, which
  exposes and tone maps it, since the reel is a picture.
- **The cleared colour is a picture too**: the post pass leaves a pixel of
  depth 1 (the sky, the Poolrooms' far fog) as it is.
- **No tape at rest**: see "The eye sees a clean picture" in the camcorder
  notes. Without the lifted blacks a dark level's mean luma fell by about
  5/255 (the casino's spot from 6.4 to 5.8 at frame 40).

# Bounced light (December 2026)

Rooms are lit by the light their surfaces bounce back, worked out over the
cell grid, in place of most of the flat ambient (`buildBounce`,
shared/port/bounce.cpp; `bounceAt` in the world shader; `BOUNCE_*` in
port/levels.h).

- **It is built with the occupancy grid** (`Game::updateOccupancy`), over the
  same `OCC_N` cells and origin, for the current storey only: each cell's
  floor gets roomLight's panel term from the fittings it can see (a 2D wall
  march, no pillars), times `BOUNCE_ALBEDO[level]` and the light colour; then
  eight spreading steps through open edges (a wall keeps a room's light in),
  summed with falling weights. Fittings come from core's `fittingAt`, so dead,
  switched-off, shot and masked ones give none. A switch or a shot sets
  `shadowsStale`, which rebuilds it.
- **The shader samples it half a cell into the room a surface faces**
  (`fragN * 0.9`), or a wall would take the mean of its room and the one
  behind it. It is texture3, in the material's roughness slot: `DrawMesh`
  binds it because `worldShader.locs[SHADER_LOC_MAP_ROUGHNESS]` is set, and
  `ModelAsset::draw` copies it like the occupancy grid. A material that
  misses it reads black bounce.
- **Where it is on, a wall lets 2% of a tube's direct light through, not
  18%**: the 18% stood in for light coming round the wall, which the bounce
  now carries. Off-grid, on another storey and on levels whose albedo is zero
  (the Poolrooms, Level 94) everything is as before.
- **`lightAtCPU` reads the same buffer** (`StoreyLightCPU::bounce`) with the
  wall weight `BOUNCE_SIDE`, so sprites match the room.
- Stored as sqrt(value / `BOUNCE_RANGE`) in 8 bits. Blackouts scale it in the
  shader by `uBlackout`.
- **It costs 1.7-3.0 ms a build natively** (64 x 64 cells, seed 1337),
  against 0.09 ms for the occupancy grid; it runs only when that grid is
  rebuilt (six cells walked, or `shadowsStale`).
- **The flat ambient goes only as far as the bounce replaces it**
  (`rep`, the bounce's luma over the ambient's): a room with no working
  fitting near it keeps its authored ambient. Taking `BOUNCE_AMB_KEEP` of it
  everywhere made such rooms darker than they were made to be.
- **Building surfaces reflect it** (vertex alpha 254-255, world detail
  maps): Schlick's Fresnel with a smoothness of `ENV_GLOSS` x gloss mixes in
  the bounce `ENV_REACH` (1.2 m) along the reflection, times `ENV_CEIL`
  (2.4) where it points up at the lit ceiling. Carpet and paper stay matte;
  a wet patch is a mirror at a glance.
- **Suspended ceilings have their grid as geometry** (chunk_mesh.cpp, after
  the ceiling rectangles): a T-bar 24 mm wide, 6 mm under the boards, on
  every `CEIL_BOARD` line of every ceiling rectangle, cut 0.69 m either side
  of each fitting drawn there. A line on a rectangle's far edge is the next
  rectangle's, so none is drawn twice. They are in the ceiling slot,
  sampling the texture's own T-bar line (u 0). Level 0's troffers sit in a
  34 mm frame with the lens 16 mm up inside it and inner faces at vertex
  alpha 240, 3 mm in front of the frame boxes' own.

# District landmarks (December 2026)

Each district on Levels 0, 1 and LEVEL FUN has one machine near its centre,
heard across the district (slice 3 of docs/level-generation.md, which has the
numbers; `ChunkGen::landmark`, shared/core/generate.cpp;
`Sim::updateLandmarks`, shared/sim/landmarks.cpp).

- **Where it stands is core's** `World::landmarkCell` (the chunk that holds
  the district's centre, if the chunk belongs to that district) and the
  landmark pass, which clears a 3 x 3 block of plain floor within 4 cells of
  it. The kind is the district's, in `propRot` bits 4-5 (`landmarkKind`);
  anything that reads `propRot` as a turn already masks it with `& 3`.
- **The pass draws no rng and runs before connectivity**, so only chunks
  with a machine changed in the goldens. Moved after the exit or lock pass,
  it would clear cells those passes had already used (an exit's landing, a
  key).
- **Its collision box is `landmarkBox`**, centred on the cell and turned
  with it; `PROP_SHAPES` has an empty entry for it. A body pushed into a
  quarter-turned machine comes out sideways, not along z: the regression's
  check measures both axes.
- **The layout's `PropPlacement::landmark` is printed only on a landmark's
  line** (` landmark N`), so no other prop line in the golden changed.
- **Sounds** (`LandmarkPrinter`, `LandmarkClock`, `LandmarkFan`,
  `LandmarkEngine`, 2 variants each) are the last `Sfx` values; no PR was
  open to conflict with. Their resonator (`Ring` in port/sounds.cpp) scales
  its input by sin(w), or a 140 Hz thump rings twenty times louder than a
  2 kHz click and swamps the clip.
- **walk-l0-l2.trace was re-recorded** (KEY_HOLD=2; 271 frames on Level 0,
  114 on Level 1, 34 on Level 2): its Level 1 walk is in earshot of a
  machine, and the old recording's `audioHash` failed at frame 285. Its
  positions still matched.
- The HUD's cover line names the machine within `LANDMARK_NEAR` (4 m) and
  says what it covers. No new texture or input.

# Level 94 (November 2026)

Level 94 (`MOTION`, core/level_rules.h, index 6) is "Motion" from the
Backrooms wiki, with its entity, the Animations (CREDITS.md). It is the third
level you reach: the theater's exits lead to it and its exits lead to the
casino. Grass hills under an open sky, houses in towns on the level hilltops,
and the Animation at night.

- **The hills are `World::motionHeight(u, v)`**, a pure function of a point
  in cells (two sine wave trains, `MOTION_WAVE_A` and `_B`, through
  `portableSin`, over the bare `seed`), so chunks agree at seams with no
  neighbour read. Below `MOTION_PLATEAU` of the field is level hilltop at 0;
  the rest falls to -`MOTION_VALLEY` (40 units, 4 m).
  - **They are slopes, not terraces.** `groundAt` and `floorY` read
    `motionHeight` itself on a sky cell (`World::onHill`), and the mesher
    draws each sloped cell as 2 x 2 quads on it (`FloorKind::Hill`); a flat
    cell is one quad. `elev` (`motionElev`, the height at the cell centre,
    rounded) is still stored, for `canStep`, the pathfinder and mapdump.
    `risersOf` draws no risers on Level 94.
  - The slope keeps every step between cell centres under `MAX_STEP_UNITS`;
    the regression checks every edge, and that the ground along a line never
    jumps more than 5 cm in 10 cm (cells with furniture are skipped: a body
    stands on a table's top). All floors are 0 or lower, so no ceiling moves
    up.
- **Houses are `World::motionHouse(cx, cz, q)`**, one per chunk quarter at
  most, placed only where the house and a cell of margin are hilltop. It reads
  the hill field and the bare `seed` (not `sseed()`, which differs per
  storey), never a generated chunk, so the generator, the layout (the
  `FixtureKind::House` fixture) and the sim (`World::indoors`) agree on every
  storey. About one house per two chunks, clustered on the hilltops.
- **A one-storey house has one of four layouts** (`MotionHouse::rooms`, from
  its hash, `MotionRooms` in core/world.h): one open room; a front room two
  rows deep with a bedroom behind it; a front room with two back rooms side
  by side; or an open room with a 2 x 2 room in the back corner away from the
  bed. `furnishMotion` lays the inner walls out as seen from the door
  (`cellAt`, `rowEdge`, `colEdge`: a across the house, b back from the door),
  so one set of numbers serves all four door sides. Inner doorways are
  `WALL_DOOR`, and furniture keeps clear of both cells either side of one
  (`keepClear`). The bed's corner is always the back corner (A - 1, D - 1),
  inside the bedroom. `addHouse` clads only the outer walls, so inner walls
  are plain wall surface. The upper floor of a tall house is a bedroom, a
  sitting room or an attic (`furnishMotionUpstairs`), two beds in each. The
  regression checks each layout appears and keeps its inner doorways; the
  per-chunk flood checks every room is reached.
- **The first house in a chunk may have two storeys** (`MotionHouse::storeys`,
  `MOTION_TALL` 6 cells square, three in five where the site is flat). Level
  94 uses Level 0's storey machinery: `storeyH` is 3.3 (24 risers of 137.5 mm),
  and `pairFeature` returns a `VK_STAIRWELL` inside the house, a cell clear of
  its walls (the stamp's margin clears interior walls only, so the house
  walls on the margin's outer edges survive). Storey 1 is
  `furnishMotionUpstairs`: the upper floor's walls, a window on each side, two
  beds, a cabinet and a shelf in the column beside the stairwell's margin.
  Every other storey-1 cell is `VF_HOLE | VF_OPENUP | VF_NOWALK`, a hole down
  to the ground. About 27 tall houses in 144 chunks at seed 1337.
- **`storeyH` must stay above `wallH` (3.0).** The 0.3 m between is the
  slab. At 3.0 the ground floor's ceiling and the upper floor's floor were in
  one plane and the ceiling flickered green with the grass floor. The lower
  storey's `FixtureKind::House` (tone 1) takes `storeyH` as its top, so its
  clapboards cover the slab from outside.
- **The house's plank floor skips stair and hole cells** (`overFloor` in
  chunk_mesh.cpp, from the floorplan). It was one rectangle over the whole
  house, so upstairs it covered the stairwell's hole and the player climbed
  through it.
- **A house's cells are `FloorKind::Boards`**, so no grass floor is drawn
  under the planks, and the planks are one layer, edge to edge, with no dark
  underlay (`addPlanks`, the Manila Room's too). Grass at 0, underlay at
  2 mm and boards at 5 mm z-fought on a phone, and the 6 mm gaps between
  boards shimmered as the camera turned.
- **A house's stairs are wood** (`Flight::wooden`, `addWoodStep`, and planks
  on the half landing). Steps go in the floor mesh, so they took the level's
  grass.
- **The storey changes only on the stairwell's flights** (`VF_STAIR` or
  `VF_WALKHOLE` under the player). On Level 0 any point above the midpoint
  changes it; here a jump off a cabinet passes 1.6 m. The Animation never
  follows the player up the stairs.
- **Another storey shows everywhere, not through openings.** Level 94 is open
  to the sky, so `streamChunks` streams storey 1 for every chunk in the rings
  with a tall house (from the ground) or storey 0 for every chunk (from
  upstairs), and `visibleChunks` considers the other storey in every chunk
  round the view. Without it, a tall house's upper floor and roof were drawn
  only from inside its stairwell.
- **The sky is `VF_OPENUP` without `VF_KEEP`**, set by the `open sky` pass
  after the storeys pass
  on every cell outside a house. A stairwell's own cells are open above too,
  but the stamp marks them and their margin `VF_KEEP`, so `openSky` and
  `indoors` tell them apart. `ceilY` on a sky cell is its own floor plus
  `wallH` (down in a valley too); on a stairwell cell it is `storeyH`, as on
  Level 0. `World::openSky` and `World::indoors` are false on every other
  level.
- **The house's outside is built from the layout's openings** (`addHouse` in
  chunk_mesh.cpp gets the `ChunkLayout`): clapboards in one of six pastels
  (`HOUSE_PAINT`, the lore's pastel cardboard houses) with gaps cut round each
  window and door, white frames, shutters, flower boxes under ground-floor
  windows, a canopy and step at the door, white corner boards, a band at an
  upper floor's foot, and on the top storey the roof with a ridge cap, painted
  gables and an attic vent. A house is about 5,000 props vertices a storey;
  the regression checks every slot of both storeys stays under 65,536.
- **An almond water truck stands in one chunk in `MOTION_TRUCK_RATE` (2)**
  (`World::motionTruck`): in the chunk's middle, clear of every house's
  margin, on hilltop with a cell of level ground round it. It is two
  `PROP_TRUCK` cells, the cab and the cell behind it (`TRUCK_BACK_STEP[dir]`,
  marked `PROP_TRUCK_BACK` in `propRot`); the cab's cell builds the whole
  1930s van, and the layout lists only the cab. E within `TRUCK_REACH` of
  either cell (`Sim::truckInReach`) takes the can on the counter
  (`takeFromTruck`): one a truck a visit (`trucksServed`, cleared by
  `applyLevel`). About six trucks in 81 chunks at seed 1337: most chunks
  have a house or a slope in the middle.
- **Beds (`PROP_BED`) sleep the player until morning** (`Sim::trySleep`,
  `updateSleep`, motion.cpp): E within `BED_REACH` at night, with nothing
  hunting within 30 m. The screen fades out over `SLEEP_FADE`, then it is the
  start of the day, healed, with `SLEEP_SANITY` back. By day, or with the
  Animation near, a line says why not. A bed's box runs along z, so it only
  turns end for end (`propRot & 2`). Every one-storey house has one in the
  corner across from its door; every tall house has two upstairs.
- **Where nothing is drawn is the sky**: `clearColour` (port/levels.h), which
  render.cpp clears to. It is
  the fog's colour at the horizon (fog colour 0.76, 1.08, 1.75 at density
  0.019, measured against the clear in a capture). Both are dimmed by
  `blackoutCur` the same way, so the horizon stays matched at night.
- **No fittings** (`LevelRules::dead` 1, `FittingGap::Unlit` on all of them,
  `DECOR` all off). Daylight is the ambient. Night is `blackoutCur` following
  `Sim::daylight()` (1 by day, `NIGHT_LIGHT` 0.03 by night), so the shader's
  fog dims as in a blackout. Blackouts are off (`hasBlackouts`).
  `lightAtPlayer` is `blackoutCur`, so at night the player is in shadow (the
  Animation sees 9 m) unless the flashlight is on.
- **The shader keeps 35% of the ambient in a blackout** (`0.35 + 0.65 *
  uBlackout`), which left Level 94's night grey. `FrameLight::ambScale`
  scales `uAmb` each frame (render.cpp) down
  to `NIGHT_AMB` (0.22) at night, and the sprites' CPU lighting by the same.
  Every other level's is 1. The stairwells' landing lamps stay lit at night on
  Level 94 and are warm (`frameLight`), so a tall house glows.
- **The sun and the moon** (`skyDraws`, port/draw.cpp) are particle discs
  160 m from the eye (`skyPos`, `skyDir`): the sun rises at the start of dawn
  at +x, crosses to -x and peaks at 55 degrees; the moon takes the same path
  over the night. The lore has the moon
  replace the sun.
- **The day is sim time** (`Sim::sky`, shared/sim/motion.cpp): `DAY_TIME`
  120 s, `DUSK_TIME` 12, `NIGHT_TIME` 100, `DAWN_TIME` 12, arriving
  `ARRIVE_AT` 50 s into a day. Night is from mid-dusk to mid-dawn. No rng.
- **The hunter sleeps by day** (`hunterAsleep`, as on Level 2): a hunter out
  at dawn goes `Hidden`, and the night's first spawns `NIGHT_SPAWN` s after
  dark. `spawnHunter` refuses spots indoors; its far fallback retries up to
  8 times, which draws the same numbers as before on every other level.
- **Inside a house the player is sheltered**: `updateHiding` sets `hidden`,
  the hunter's find at `FIND_REACH` is skipped, and he stops at a waypoint
  indoors (`chaseSpd = 0`), so he waits at the door, knocking every
  `KNOCK_GAP`..+0.8 s (`Sfx::DoorKnock`, and the HUD says "something is
  knocking"). Noise still brings him to the house.
- **A house is safe for `SIEGE_TIME` (20 s), not all night**
  (`Sim::updateSiege`, motion.cpp). While the Animation chases with its
  waypoint inside the house the player is in (`shutOut`), within
  `SIEGE_NEAR` (14 m), `hunterChase` keeps its `lostT` at 0, so it does not
  give up, and a clock runs. Before this it lost contact after
  `SEARCH_TIME` (10 s) and a house was always safe. From `SIEGE_WARN` (12 s)
  it rattles the windows every `SIEGE_RATTLE_GAP` (1.3 s; `Sfx::DoorKnock`
  at pitch 1.7) and the HUD says "it is trying the windows · get out". At 20
  s it plays `Sfx::GlassBreak`, sets fear to 1, adds the house to
  `brokenHouses` and calls `hunterNotice` at the player, who is no longer
  `sheltered` there; it walks in through the door. Away from it the clock
  runs down at half speed. The houses are whole again at dawn
  (`brokenHouses` is cleared when night ends, and on a level entry).
- **A house's key is its chunk and quarter** (`Sim::houseKey`, from
  `World::motionHouse`, which reads only the bare seed), so both storeys of a
  tall house are one house. `shutOut(x, z)` is `indoors` in a house not
  broken into; `sheltered` and the waiting test in `hunterChase` use it.
- **The glass is drawn by `sceneDraws`**: 24 flat shards 5-12 cm across
  within 0.9 m of where the Animation stood, each on `groundAt` under it (at
  the centre's height, shards on a slope sank into the grass), on the storey
  it broke in on. `Sfx::GlassBreak` is synthesized in port/sounds.cpp (an
  impact, 40 landing shards of inharmonic sines) and sits after `Shutter`
  in the enum, not at the end, so it does not touch the line open PRs
  append to; nothing after it plays in walk-l0-l2.trace.
- **The Animations are plentiful at night** (the lore): one that loses the
  player is back within `NIGHT_RETURN` (10 s). A chase opens with
  `Sfx::Cackle`, a cartoon laugh on warped film; its footsteps are the
  hunter's clips at 1.35 pitch.
- **The Animation is drawn in stop motion** (`Sim::stopPose`): its pose and
  position are copied from the sim `STOP_MOTION_FPS` (6) times a second,
  nudged up to `POSE_JITTER` by a hash of the frame count, and each new pose
  plays `Sfx::Shutter` within `SHUTTER_HEAR` (18 m). `hunterSprite` draws one
  sheet frame with no cross-fade, 2.28 m tall. The sim moves it smoothly. The
  sheet is `makeAnimationTex` (`animation` in
  `SheetNames`): dark clay, a sagging head, mismatched staring eyes with
  pie-cut pupils, a grin of jagged teeth, rubber-hose arms to white gloves
  with long fingers, and an outline re-pressed every frame.
- **Generation order matters**: `furnishMotion` runs after the Poolrooms
  block and replaces walls, pillars, props and elevation; the lock pass skips
  Level 94; the spawn-room clear skips it (it would cut a pit into a valley
  and half a house); the exit pass tries one chunk in 8 and puts the exit in a
  house's back wall, opposite its door.
- **Draw once per statement from an rng.** `walls(..., rng.ri(0, 3),
  rng.f01() < 0.5f)` made gcc and clang build different rooms, because
  argument order is unspecified; the contract built with clang caught it (its
  floorplan golden differed in 7 lines).
- F3's B on Level 94 skips to the next dusk or dawn. `BACKROOMS_NIGHT=1`
  presses it on frame 20; a capture at frame 300 is at night.
- Footsteps are `Sfx::StepGrass` outside (`Footing::Grass`, `makeGrassStep`)
  and `StepWood` indoors (`sheltered`).
- tests/golden gained lines for the new level and lost none;
  walk-l0-l2.trace plays back unchanged. The two-storey houses changed only
  Level 94's lines (every changed line was traced to an L6 section).

# Regression process

Before pushing anything that touches rendering, the shader or world
generation, run all six levels and the menu:

```bash
tools/sweep.sh
```

It exits non-zero on a failed shot, on a shader-error line in any log, and on
any frame whose mean luma is outside the per-level band in its header. A
failed shader compile does not crash: the frame goes black and the frame rate
goes up. A clean exit is necessary, not sufficient; look at the images too.

- The sweep shoots one corridor spot per level. When you touch lighting, also
  take these two by hand:

  ```bash
  tools/shot.sh pool.png BACKROOMS_SEED=1337 BACKROOMS_LEVEL=2 BACKROOMS_POS=95,79,1.2
  tools/shot.sh beam.png BACKROOMS_SEED=1337 BACKROOMS_LEVEL=1 BACKROOMS_FLASH=1
  ```

  The first is an open pool hall: white tile under a full grid of fittings,
  where too much exposure turns everything white. The second is the only way
  to check the flashlight.
- A full sweep takes 10-20 minutes on the software rasteriser. Run it in the
  background. Do not run two at once: they write the same filenames into
  `shots/` and share one slow rasteriser.

## Comparing builds

- **Behaviour-preserving changes** (a rename, a named constant, a comment):
  compile the file both ways and compare the assembly. Identical output means
  behaviour cannot have changed.

  ```bash
  git worktree add /tmp/base HEAD --detach     # link rlshim/ and .rlwheel/ into it
  c++ -std=c++17 -O2 -Irlshim -Ishared -S -o new.s web/src/sfx.cpp
  c++ -std=c++17 -O2 -Irlshim -Ishared -S -o old.s /tmp/base/web/src/sfx.cpp
  diff <(grep -vE '^\s*\.(file|ident)|^\.LF[BE][0-9]+:' old.s) \
       <(grep -vE '^\s*\.(file|ident)|^\.LF[BE][0-9]+:' new.s)
  ```

  Adding an `#include` renumbers internal labels (`.LFB986` to `.LFB995`,
  `.LLSDA...`), which the filter removes; anything left is a real difference.
  Extracting a function does change the assembly, because inlining changes;
  use screenshots for that.
- **Screenshots**: build the previous commit elsewhere and `pixdiff.py diff`
  the two frames. A HUD-only change puts its differences in one corner;
  differences spread through the frame mean the world changed. Several real
  bugs rendered valid-looking frames that were wrong, so a clean exit code
  proves nothing.
- **Screenshots are not byte-identical between runs.** Light flicker and the
  menu camera use `GetTime()`, and the frame rate varies, so the same binary
  captured twice differs in about 0.1% of pixels. Capture the same binary
  twice to find the noise level, then compare the before/after diff with it.
- **Both runs must have the same frame rate.** The flicker is
  `sin(t*31)*sin(t*47.3)` on wall-clock time, so a 3 fps run and a 4 fps run
  are at different phases by frame 80: the same binary at 3 and 4 fps
  differed by 0.044%, concentrated in the upper bands. A changed binary
  against the old one, both at 4 fps, differed by 4 pixels out of 1.22 M.
  `tools/shot.sh` prints `fps=`; check it matches and re-shoot if not.
- **LEVEL FUN has its own noise level, about 0.014%.** Its balloons bob on
  wall-clock time, so they move with any frame-rate change: about 170 pixels
  differ against an unchanged binary. The other levels differ by single-digit
  pixels.
- **Frame cost**: use `tools/bench.sh ./backrooms.old ./backrooms 2` (best of
  3 per binary). Timing in the sandbox varies about 15% between runs, and
  `fps=` is a smoothed integer. For close results use N=5: one level read
  1.07, 1.08 and 1.17 across three runs and settled at 1.04 at N=5. If
  bench.sh misbehaves, run each binary with `BACKROOMS_BENCH=1
  BACKROOMS_TIME=4`, read `mean_ms`, alternate the order and take the best of
  five.

# Measuring the layout

`tools/mapdump.cpp` links `shared/core` and `shared/sim` and calls
`generate()` directly, with no window or GL, in about a second for a 258 m
square:

```bash
tools/sandbox-build.sh mapdump
./mapdump --level 0 --seed 1337 --cells 129 --no-plan
./mapdump --level 0 --cells 33 --plan 0 0 26 12      # ASCII floorplan too
```

It reports enclosure (share of solid edges, and cells by number of solid
sides), sightline percentiles and occlusion at 20 m, reachability (a flood
fill using the pathfinder's `canStep`), and densities in m² per instance for
pillars, props, hide spots, doubloons, soft floor, exits, pools and
elevation. Use it for anything that touches the generator; screenshots
mislead about layout. From screenshots the halls looked hundreds of metres
long, but the median sightline was 7.0 m. The real problem, that 57% of
Level 0 cells had no wall on any side, did not show in any screenshot.

- **Pass `--visit 1` to match a capture.** mapdump defaults to visit 0, and a
  headless capture runs at visit 1 (`applyLevel` does
  `world.visit = visits[lv]++`, twice by the time the frame is taken).
  Aggregate numbers are the same either way, but positions differ. An
  afternoon was lost pointing the camera at a locked door that only existed at
  visit 0.
- **It reports how full the collision buffer gets.** `gatherCellAABBs`
  collects the 3x3 cells around a point into one `MAX_NEARBY_AABBS` buffer and
  silently drops every box past the cap, so an overcrowded cell lets you walk
  through a wall. After the doors and 6 m halls: worst 20-22 of 48, zero cells
  over, on Levels 0, 1 and 3. Check again after anything that adds geometry
  per cell.
- **Enclosure and sightlines are tied.** A sightline's mean free path is about
  one cell divided by the share of solid edges: 13.7% solid gave a 7.0 m
  median, 26.7% gives 3.5 m. Occlusion at 20 m is `(1-p)^20`. Asking for
  25-30% solid edges means asking for a 3.5 m median and about 98% hidden at
  20 m. Long views have to be added back on purpose, as corridors and halls
  (the ring clear and `HALL` in `generate`).
- **A locked door lowers mapdump's reachability on purpose.** About one chunk
  in three has a `WALL_LOCKED` door with its key nearby, placed only where it
  strands nothing or a closet of at most 12 cells. mapdump does not know you
  have the key, so 19 locked doors cost about 0.2 points of "reached from
  centre" in a 129-cell sample. Check that the largest pocket stays within
  `CLOSET_MAX` instead.
- **`hideSpotAt` and `coinAt` are on `Sim`** (shared/sim/items.cpp), and
  mapdump calls them on a `Sim` it holds. It used to keep its own copies, and
  its coin salt lacked the level, visit and storey that the sim's
  `pickupSalt` mixes in, so every coin count away from Level 0, visit 0,
  storey 0 was wrong (fixed October 2026).

Level 0, seed 1337, 16641 cells, before and after the room partition:

| measure | before | after |
|---|---|---|
| solid edges | 13.7% | 26.7% |
| cells with no solid side | 56.6% | 23.1% |
| cells with two or more | 10.3% | 27.0% |
| median sightline | 7.0 m | 3.5 m |
| 90th percentile sightline | 24.5 m | 9.5 m |
| hidden at 20 m | 85.4% | 98.4% |
| reachable from the centre | 91.8% | 94.3% |
| largest cut-off pocket | 41 cells | 3 cells |

After widening the corridors to `HALL_LO + HALL_HI` cells (6 m), at
`--visit 1`:

| measure | 4 m halls | 6 m halls |
|---|---|---|
| solid edges | 26.7% | 22.8% |
| cells with no solid side | 23.1% | 33.5% |
| median sightline | 3.5 m | 4.0 m |
| 90th percentile sightline | 9.5 m | 13.5 m |
| hidden at 20 m | 98.4% | 95.3% |

A third of cells with no solid side is expected: the ring is 87 of a chunk's
256 cells, so 34% of the floor is corridor, and corridors have no walls.

# Known problems

Each of these cost real debugging time.

## Generator

- **Doorways are opened by three passes that cannot see each other.** The
  segment runs, the room partition and the connectivity flood each open edges,
  and they often put two or three doorways in one wall. A 1.3 m opening in a
  2 m cell leaves 0.7 m of wall between each pair, so the wall becomes
  alternating holes and piers. mapdump does not show this; a screenshot did.
  Two fixes, both needed:
  - `World::generate` closes one of each adjacent pair when the floor stays as
    connected as the flood left it. Otherwise (most cases, since a room
    reached only through its own door cannot lose it) it moves the door into
    blank wall on the same line, as near as possible. In a 129-cell sample:
    520 crowded pairs, 200 closed, 104 moved, 216 with no room to move.
  - The mesher drops the jamb between two doorways that must stay adjacent,
    so those become one wide opening under a continuous header.
    `gatherCellAABBs` drops the matching jamb boxes, or you walk into a pier
    that is not drawn.
- **"Does the floor stay connected" is a bridge test.** The first door
  thinning compared the size of one flood before and after closing an edge.
  That is wrong when the chunk's floor is already in two pieces (both
  reachable from outside through different seams): closures inside the piece
  outside the count look free. It stranded 24 cells and took the largest
  cut-off pocket from 2 to 8. Closing one edge splits the graph exactly when
  that edge's two cells end up in different pieces; test that.
- **A flood that stands in for `canStep` must enforce the step rule too.**
  `canStep` refuses a step higher than `MAX_STEP`. A flood that only tests
  walls walks up a terrace face the pathfinder will not, calls a closure safe,
  and strands what is behind it. Pools are exempt on both sides, as in
  `canStep`.
- **Generator passes that share one grid can seal cells.** Segments, the room
  partition, pillars and props are placed by four loops that cannot see each
  other: a segment can cut a room in two, and a desk can block a room's only
  doorway. The fix is the union-find at the end of `World::generate`, which
  floods the finished chunk and opens a doorway across any edge with two
  separate regions either side. A new pass that can block a cell is handled if
  it runs before that flood. One that runs after it brings the bug back.
- **`Rng::ri(lo, hi)` takes a modulo and crashes when `hi < lo`.** A BSP
  splitting a rect `2*MINR - 1` wide computes its cut range as `rw - 2*MINR`,
  which is -1, and the game exits with a bare "Floating point exception". A
  side needs `2*MINR` cells to hold two rooms.
- **Wider corridors moved Clark's arrivals**, and the regression prints this
  rather than failing. `ENT-03 arrivals` within 20 m went from 78% to 36% when
  halls went from 4 m to 6 m, because a spawn must be close and out of sight,
  and there is less out-of-sight space within 20 m. The assert is
  `nearUnseen > total/5`. If it drops under 20% and the change did not touch
  the entity, look at enclosure first.
- **Test a rule even when the generator can no longer trigger it.** The
  elevation relaxation means nothing generated is taller than `MAX_STEP`, so
  the riser blocker never fires in a normal run. `tools/regression.cpp` writes
  a 2.5 m terrace into a chunk by hand and asserts the box appears, a body
  below is pushed back and a body on top is not, and `canStep` refuses both
  ways.

## Walls, doors and collision

- **Read walls through `wallNVal` / `wallWVal`, never the raw arrays.**
  Every overlay that changes what a wall is (`unlockedDoors` for a door you
  unlocked, `shifted` for doorways the building closes behind you, PAC-03)
  goes through those two accessors. Collision, the pathfinder, line of sight,
  the occupancy grid and the mesher all read them. The mesher used to read
  `dd.wallN[i][kk]` directly, so an unlocked door kept drawing its locked leaf
  while you could walk through it, and a shifted doorway stayed open on screen
  while collision had sealed it.
  - Changing an edge must rebake both chunks that touch it (`unlockEdge` and
    `shiftEdge` do) and set `shadowsStale` (which `updateOccupancy` turns into
    `occValid = false`). Otherwise the occupancy grid only rebuilds after you
    walk six cells, and a new wall is lit as if it were not there.
  - The regression checks collision (a `WALL_DOOR` is passable with exactly
    its two jamb boxes; a body in the opening passes and one in a jamb is
    pushed out; two adjacent doors emit only their outer jambs; a
    `WALL_LOCKED` blocks bodies, light and `canStep` until `unlockEdge` makes
    it a `WALL_DOOR`) and geometry (bake, change the overlay, bake again,
    assert the mesh changed). Reverting the mesher to the raw array fails it.
- **Check the right mesh slot.** Locking a door does not change `MESH_WALLS`:
  both branches emit the same three wall boxes (two jambs and a header). The
  leaf, handle and threshold strip are in `MESH_PROPS`. A check on
  `MESH_WALLS` would always pass. Shifting an edge from open to solid does
  change `MESH_WALLS`, so the two halves of that check watch different slots
  on purpose.
- **A passable edge and an edge with no geometry are different.**
  `WALL_DOOR` is passable (`blocksEdge` says no, so pathfinding, sight and
  `buildOccupancy` let it through), but its jambs are solid and
  `gatherCellAABBs` gives them boxes. Skip that and you walk through the door
  frame. `WALL_EXIT` still has no collision at all, so its jambs are phantom;
  that is old behaviour, not a pattern to copy.
- **Vertical faces need three things to agree.** `MAX_STEP` (core/world.h)
  is the rule: `gatherCellAABBs` emits a full-height blocker on any cell more
  than that above a neighbour, `canStep` refuses to route across one, and the
  mover leaves the floor instead of sliding down one.
  - The generator also relaxes its elevations to within `MAX_STEP`. Without
    that, every sunken lounge becomes a pit you cannot climb out of, because
    there are no stair meshes yet (WORLD-06).
  - `lineOfSight` walks the same AABB list, so a riser box would make a raised
    cell opaque. It tests `top >= wallH` to consider only full-height
    blockers.
  - Pools are exempt on both sides: a pool floor is 0.6 m down, and a blocker
    would override the `poolAt` branches that handle getting in and out.
- **Actors' floor heights.** `ent.dispY` is a smoothed floor height used by `collideCircle`, the shot hit tests and the billboard. The
  six actor `collideCircle` calls used to pass `feetY = 0`, so Clark crossed
  a drop as if it were flat and stood inside a loading dock. They are smoothed
  after movement, so collision sees last frame's value. That is safe only
  because `canStep` refuses anything taller than `MAX_STEP` and a spawn sets
  `dispY` exactly.
- **Compare `py` with the floor height, not a constant.** The trapdoor
  trigger was `py > -0.05f`. Dishing the rotten patches 8.5 cm put a player
  standing on one below zero, so the trapdoor stopped working, with no error.

## Mesher and geometry

- **Do not split a usually-uniform surface into one quad per cell.** Making
  the ceiling per-cell (so a raised deck could carry its ceiling up) turned
  1 quad per chunk into 256 and cost 4% of the frame on Level 0, which has no
  raised cells. Greedy-meshing equal-height runs restored the single quad
  (0.986, noise) and pays only where the ceiling steps. `bench.sh` shows this;
  a screenshot does not.
- **A cross-chunk lookup in the mesher generates the neighbouring chunk.**
  `ceilY(gi + 1, gk)` at a chunk edge calls `data()` on the neighbour. That is
  correct, but it moved `chunks=` in the capture banner from 40 to 45. If a
  frame gains distant geometry after a mesher change, check `chunks=` first.
  LEVEL FUN's differing pixels in a regression diff are its balloons, not this.
- **Decal geometry must clear the wall's face, not its centreline.** `WT` is
  the half-thickness (0.11), so a fitting at ±0.028 from `gz` is inside the
  wall. The conduit runs were built that way: hundreds generated, none
  visible. Place decals at `gz ± WT ± clearance`, choosing the face first.
- **Small emissive detail flush on a surface z-fights at range.** The tape
  player's record lamp sat 0.1 mm proud: fine in the viewmodel, invisible on
  the floor 4 m away. Stand small decals about 1.5 mm off the surface and
  check them at the distance they are used. (Large faces are different; see
  the vending machine.)
- **A pattern in a tiling texture needs a period that divides the texture
  size.** Textures are 512 px and repeat. A grid at another pitch (form-tie
  holes every 171 px, brick courses every 42) breaks at the wrap and puts a row
  of half-features along every seam.

## Shaders

- **A failed shader compile does not crash.** raylib falls back to its default
  shader, the frame goes black, and the frame rate goes up. `init()` logs an
  error, but raylib's `TraceLog` writes to stdout, so a script that greps
  stdout for something else hides it. Always let shader errors through.
  - `flat` is a reserved GLSL keyword; a varying named `flat` breaks the
    compile.
  - Swizzles are checked: `shP` is a `vec2`, so `shP.z` fails. The z-like
    component of a 2D world point is `.y`.
- **`tools/shot.sh`'s error filter must stay case-sensitive for `ERROR:`.**
  Every headless run prints `error: XDG_RUNTIME_DIR is invalid or not set`.
  With `grep -i`, shot.sh exited 1 on that line and `set -e` stopped the
  sweep after level 0 with no visible cause. `ERROR:` in capitals is raylib's
  own prefix. This filter is the only thing that catches a failed shader
  compile.
- **`tools/bench.sh`'s filter is narrowed the same way**: the
  case-insensitive match is scoped to `SHADER:` lines, and `ERROR:` must be in
  capitals. It used to stop on ALSA's `snd_func_card_id returned error` and
  GLFW's XDG message after the first binary, printing one `BENCH` line and no
  comparison.
- **Pick thresholds that clear a byte step.** The relief opt-out (vertex alpha
  254) never worked: the shader tested `fragC.a > 0.995`, and 254/255 is
  0.9961. It showed no symptom until the lighting's terminator sharpened, and
  then the whole ceiling was blotched. A rule that has never visibly fired may
  not work. See the alpha table below.
- **Every ambient value is calibrated against the tone curve.** Near black the
  old curve `1 - exp(-1.25x)` returned about 1.25x its input; the filmic curve
  returns about 0.21x. Swapping curves darkens every shadow about six-fold
  while lit surfaces look fine. The compensation must shrink as ambient rises,
  or the Poolrooms (ambient four times any other level's) blow out to white.

## raylib behaviour

- **`TextFormat` returns a slot in a small rotating buffer**; after about four
  calls the first pointer holds a later string. Adding one inventory row made
  the flare line show the tape player's text. Draw each line straight off its
  `TextFormat` call. (The HUD now formats into `std::string`s in port/hud.cpp,
  so this affects only raylib code that still keeps a `TextFormat` pointer.)
- **raylib's default font stops at Latin-1.** `—` (U+2014) draws as `?`; `×`
  (U+00D7) is fine. Use `·` (U+00B7). Window titles are not affected.
- **raylib 6.0 restructured `Model` and made animation frames fractional.**
  `Model.boneCount`/`bones` moved into `Model.skeleton`;
  `ModelAnimation.frameCount`/`framePoses` became
  `keyframeCount`/`keyframePoses`. `UpdateModelAnimation`'s frame is now a
  float and interpolates, so it reads keyframes `f` and `f+1`. A one-keyframe
  clip (how a hand-built pose is pushed) reads past the end and segfaults in
  the library at startup. Two identical keyframes work on both versions.
  `web/src/model_asset.cpp` is the only file allowed to know this; ask
  `ModelAsset` for the skeleton.
- **The interpolation also changes the poses.** The sampled reload reaches
  about 5% further on 6.0 (0.2942 m model-space against the 0.28 the
  regression asserted), which failed the regression on main with nothing
  wrong. The real rule is that the viewmodel stays inside 0.34 m:
  `0.155 + 0.2942 × 0.48` is 0.296. Assert the rule, not a stand-in for it,
  and give any threshold a stated margin.
- **raylib 6.0 changed `SetSoundPan`'s argument without renaming it.** 5.5
  takes 0..1 with 0 = hard right; 6.0 takes -1..1 with -1 = hard left. On 6.0
  a 5.5-era 0.5 "centre" plays 75% right. Go through `panFor(bearing)` in
  `sfx.h` (bearing -1 left, 0 centre, +1 right); never call `SetSoundPan`
  directly. The sandbox links 6.0.1; `brew install raylib` gives 5.5.
  `tools/sandbox-setup.sh` restores `RAYLIB_VERSION_*` in `rlshim/` so the
  version check works.
- **A raylib `Sound` cannot loop.** `PlaySound` is one-shot. To sustain one
  (the tape voice runs 26 s off a 7.5 s clip), restart it when
  `!IsSoundPlaying(snd)` (the sim emits `AudioEvent::VOICE` each tick and
  `GameAudio::play` restarts it). There is a one-frame gap at the seam, so the
  clip must start and end quietly, with a crossfade.
- **`DrawBillboardRec` is `DrawBillboardPro` with `origin = size*0.5`**, so a
  rotated draw must pass that to stay in place; `{0,0}` or `{0, -size.y/2}`
  moves the sprite most of a body height up. Rotation is then about the sprite's
  middle; on a 1.96 m billboard at 7 degrees the feet move about 12 cm. In practice
  `DrawBillboardPro` still did not place a billboard where
  `DrawBillboardRec` did, and no `origin` fixed it. To tilt a billboard,
  shear the sprite instead (the entity sheet's lean rows).

## Timing

- **Blackouts are scheduled on wall-clock time, not frames.** `applyLevel`
  sets `nextBlackout = GetTime() + 30 + rand*60`, and at 2-3 fps frame 80 is
  30-40 s in, inside that window. Two identical captures came out at mean luma
  100 and 15. So headless captures schedule no blackouts: `BACKROOMS_SHOT`
  turns `noBlackout` on, and everything that sets `nextBlackout` goes through
  `Sim::blackoutIn`, which returns `BLACKOUT_NEVER` in that mode. It still
  draws its random number, so a capture's `grng` stays aligned with a normal
  run. Pass `BACKROOMS_NOBLACKOUT=0` to capture one; F3 then `B` forces one
  either way. Level 2 never blacks out.
- **Game time is not wall-clock time.** `dt` is clamped, so each headless
  frame advances the sim about 0.05 s while the clock advances 0.25-0.3 s.
  Anything driven by `dt` (a flare's 9 s burn, reload timers) needs about 20
  frames per simulated second, so frame 80 is only about 4 s into a burn.
  Anything scheduled off `GetTime()` (blackouts, flicker) runs on the clock.
  A test that needs a flare to burn out needs about 180 frames, which also
  crosses the blackout window.

## Sim

- **`beginDescent` clears the per-run tallies, and `dieRun` calls it.** A
  count incremented in `dieRun` before that call is wiped a line later:
  `deathCount` was, and the death card always said it was your first death.
  Counts meant to outlive a descent (deaths, records) must stay out of that
  reset list, with a comment saying why.
- **The head bob and the footstep share one phase that counts footfalls.**
  `bobPhase` gains 1 per stride, so an integer value is a foot landing: the
  step sound plays at the integer crossing, and the bob is
  `-cos(2*PI*bobPhase)`, lowest there. They used to be separate (a 2.32 m
  stride against a 1.21 m bob cycle), and the walk felt floaty. render.cpp's
  viewmodel sway reads `sinf(bobPhase * PI)`, one sideways cycle per two
  footfalls. The wrap at 4096 must stay an even integer, or both the crossing
  test and the sway jump.
- **An actor's gait comes from distance travelled, not intended speed.**
  `Entity::gait` counts footfalls like `bobPhase` and drives both
  the walk-cycle frame and the footstep sound, so the sound matches the frame.
  The old `entStepAcc` added `chaseSpd * dt`, so a Clark stuck against a wall
  still sounded like he was crossing the room, and it only ran during a chase.
- **Hit tests check height along the aim line.** The actor hit tests used to
  measure the miss distance in the horizontal plane, so aiming at the ceiling
  still hit. `shotHitsBody` takes the 3D `fwd`, walks the aim line out to the
  target's horizontal distance and checks that height against the body's
  span. `popBalloonsAlongAim` had no sight test
  and popped balloons through walls; it now checks `lineOfSight` per balloon.

## Sound

- **Each `osc()` index belongs to one signal.** `Ambience::ph[]`
  (shared/port/ambience.h) is one running phase per oscillator. Two signals
  sharing an index advance it at both frequencies and both come out wrong.
  The hum's beat and the blackout ring were first written on slots 9-12, which
  the Level 1 drone and the pool water already used. The header lists the
  owners; add slots instead of reusing one.

## Sprites

- **The sheets' frame counts are defined in two files.** `ENT_FRAMES` and
  `ENT_ROWS` (port/sheets.h) size the atlas in textures.cpp
  and index the source rect when drawing. If they disagree, a sliver of the
  next frame shows down one edge of every sprite. A row is a full stride, not
  half of one mirrored: Clark has a real leg and a peg leg.
- **A walk cycle is not a sine.** `sin(60°)` and `sin(120°)` are equal, so a
  sheet sampled evenly along a sine has the ankle in the same place twice; the
  first six-frame Clark sheet had three distinct poses. A real leg is planted
  for about 60% of the cycle and swings through in the other 40%. `legPose`
  (textures.cpp) does that, and every frame is distinct (worst pair 646 px).
  Measure a sheet by counting silhouette pixels that change between frames.
- **Details stamped on a sprite must use the body's offsets.** The stamps
  (Clark's eyepatch, eye, hat skull, bandolier) only recolour pixels that are
  already opaque, so one stamped at the unsheared position lands on
  background and disappears. On the first lean row his eye went out.
  `bodyOff(y)` is the one function both the scanline loop and the stamps use.

## Tools

- **`pkill -f "pattern"` can kill your own shell** if the pattern appears in
  the shell's command line (typed inline, or in a heredoc). The shell dies
  with no output. Use `pkill -x Xvfb`, or put the command in a script file.
- **Do not run two sweeps at once.** `tools/shot.sh` reuses a running Xvfb
  (older scripts killed it, so concurrent sweeps broke each other's display
  and reported false shader errors). Concurrent runs still write the same
  files into `shots/` and share one slow rasteriser.
- **`vnoise2` returns 0..1, not -1..1** (and it is `vnoise2`, not `vnoise`).
  `noise * 0.5 + 0.5` on it gives a flat, washed-out texture. `fbm2` is the
  same.
- **`tools/pixdiff.py` needs Pillow.** `tools/sandbox-setup.sh` installs it;
  pixdiff prints a one-line instruction if it is missing.
- **A scripted edit that opens a file for writing truncates it before any
  read in the same expression**: `open(p, 'w').write(open(p).read())` in a
  Python edit script emptied world.h. Read first, then write; check `git diff
  --stat` after scripted edits.
- **Remove temporary test hooks by exact string, not by slicing.** Cutting
  from `s.index(start)` to `s.index(end)` is dangerous when the end anchor
  occurs more than once: `if (shotPath && frame == shotFrame)` occurs three
  times, and slicing to the first deleted hundreds of lines. Use a unique
  multi-line anchor, and check `git diff --stat` afterwards.

# Architecture rules

## Chalk

`Sim::chalk` is an array indexed by level. `applyLevel` does not clear it;
`beginDescent` does. Players use their marks to find their way back, so
clearing them at every level change removed their use.

- Two marks per level are not the player's (`ChalkMark::mine` is false; drawn
  duller and yellower). They are laid once per level per descent, on the
  first frame after arrival, not inside `applyLevel`, which runs before the
  player has moved and would place them around the previous level's position.
- The cap is `MAXCHALK` (128) per level. Eviction drops the player's oldest
  mark, not the front of the list, because the two other marks are at the
  front.

## The shader's alpha coding

`shaders.cpp` picks a lighting path from the vertex colour's alpha:

| `fragC.a` | meaning |
|---|---|
| `< 0.1` | light panel: emissive, flickers |
| `< 0.3` | plain emissive (exit glow) |
| `< 0.45` | window glass |
| `< 0.62` | water surface |
| `>= 0.62` | textured; `aOut = fragC.a * texel.a` |
| `0.93..0.955` | backlit print (vending machine, alpha 240): textured plus its own texel, opaque |
| `0.965..0.99` | Level 0 noclip wall (250): textured, torn by the shader |
| `> 0.998` | also gets world-space relief |

Relief suits grimy walls and carpet, not small curved objects, and not
anything that moves (the field is fixed in world space, so a moving object
slides through it). Opaque geometry that should stay smooth uses alpha 254
(0.996): textured, opaque, below the relief threshold. The threshold used to be
0.995, so 254 did not opt out (see Known problems, Shaders); 0.998 sits between
254 and 255 with room either side.

## Chunk mesh slots

`ChunkMeshes::meshes[MESH_COUNT]` is indexed by `enum ChunkMesh`
(port/chunk_mesh.h), and `Game::mats[MAT_COUNT]` by `enum MatSlot` (game.h).
The first four entries of each are the same surfaces in the same order (floor,
ceiling, walls, props), which lets `renderScene` draw them in one loop. Keep
that if you add slots.

Every material carries the occupancy grid in its normal-map slot, because
`DrawMesh` reliably binds that as `texture2` and `SetShaderValueTexture` did
not. A new material must have it, or its shadows are wrong: an unbound sampler
reads white, which the shader treats as walls everywhere, and the object goes
black. The setup loop in `init()` takes its count from `MAT_COUNT`; it used to
have its own number, and a new material got no shader.

## Height

`int8_t ChunkData::elev` is one floor height per cell, in decimetres. The
engine assumes exactly one: `floorY` returns a scalar, `buildOccupancy` stores
a byte per cell with no height, `lightVis` is a 2D DDA and `pathStep` a 2D
BFS. Raised floors and drops fit in that. Walkable floor directly over
walkable floor does not, which is why storeys are separate floorplans with the
current one at y = 0.

The ceiling is `World::ceilY`, not `wallH`. It follows the floor up only:
`max(floorY, 0) + wallH`. A raised deck carries its ceiling up, or its floor
comes through the slab. A sunken cell (a pool basin, a sunken lounge) keeps
the room's ceiling; lowering it with them hung a soffit round every pool
0.6 m below the tile grid. The cell does not store enough to tell a
depression from a lower storey.

- **Anything fixed to the ceiling uses `ceilY` of its own cell**, not `wallH`:
  light trays, diffusers, sprinklers, conduit runs, Level 1 pipework, LEVEL FUN
  streamers and the ceiling crease AO strips. A crease left at `wallH` floats
  under a ceiling that moved.
- **A wall between two cells of different height** starts at the lower floor
  and goes to the higher ceiling, and everything fixed to it (sill, door head,
  architrave, skirting, scrawl) is measured from that base. Basing it on its
  own cell leaves a gap under it on the low side and a slot over it on the
  high side.
- **The shader's light plane does not move within a storey.** `uLY` is one
  constant per level (`wallH - LIGHT_DROP`, core/layout.h), offset by a pitch
  per storey on Level 0, and `lightAtCPU` uses the same constant. A fitting in
  a raised bay is drawn where it is but lights the room from the base ceiling
  height. That is not noticeable on Level 1's 0.6-1.2 m decks. Fixing it needs
  the panel grid to carry a height; if `uLY` moves, `lightAtCPU` moves with
  it.
- Where neighbouring ceilings differ, the lower cell draws a soffit closing the
  gap, so a shared edge is drawn once, including across a chunk seam.

## Lighting

Ceiling panels sit on a grid of `uLS` metres (`LevelRules::ls`: 4 on Level 0,
12 on Level 1, 8 elsewhere). The shader sums only the 3x3 panels around the
shaded point, and each panel fades out before it leaves that window; without
the fade there is a brightness seam along every light-cell boundary.

- **A panel is shaded as a 1.24 m square, not a point.** `PANEL_HALF`
  (core/layout.h) is its half-extent, read by the mesher (`hp` in
  chunk_mesh.cpp), and `lightAtCPU`.
  `worldFragmentShader()` writes it into the GLSL in place of `@PANEL_HALF@`,
  so load that function's output, not the template. The shading point is `P`
  clamped into the rectangle.
- **The terminator softens with the panel's apparent size** (`w`, the sine of
  its half-angle), not a fixed wrap. This matters most on the ceiling, which
  is level with the fittings and lit edge-on: a fixed hard terminator turns
  relief into blotches, and a fixed soft one flattens everything.
- **Specular is evaluated once, outside the panel loop.** A reflection ray hits
  the ceiling plane at one point; look up the fitting there and clamp to its
  rectangle. A lobe per light cost about a fifth of the frame on every level
  and gave a pinprick instead of the panel's shape. It is skipped below
  `uGloss > 0.10`.
- **The tone curve is filmic (an ACES fit) and has a toe.** Near black it
  returns about 0.21x its input (the old `1 - exp(-1.25x)` returned 1.25x), so
  every ambient value arrives about six times darker than authored.
  `roomLight` compensates with a lift that shrinks as ambient rises; a flat
  six-fold lift blew the Poolrooms out to white. If you change the tone curve,
  change the compensation.
- **The flashlight and a burning flare light the air.** No ray marching: the
  eye and the flashlight are the same point, so the cone term is constant
  along a view ray and the in-scatter integral reduces to one `atan`. The
  flare uses the same integral about the ray's closest approach to it. Both
  scale with the level's fog density, so a level with clear air shows no beam.
- **Shadows are a 2D DDA over the occupancy grid** (`World::buildOccupancy`),
  which holds only full-height blockers: bit 0 north wall, bit 1 west wall,
  bit 2 pillar. Doorways, glass and furniture are left out so light passes
  through them. The march stops after 8 cells, and each light's shadow fades
  out by 15 m so the cap never cuts a visible shadow. If you raise the shadow
  range, raise the cap: where the march stops, the shadow stops, and the cutoff
  is a diamond, which shows as diagonal lines on the floor.
- **`lightAtCPU` (levels.cpp) copies this lighting on the CPU** for billboard
  and prop tinting. Change one, change the other, including the panel
  rectangle, the terminator, the ambient compensation and the tone curve.
  Props and billboards use raylib's unlit shader, so their brightness comes
  only from this estimate.
- **There is one flare point light** (`uFlarePos`/`uFlareInt`); the muzzle
  flash uses it when nothing is burning. Up to `MAXFLARES` can burn at once,
  so one is chosen to feed it. The others still burn, keep the hunter away and
  hiss; they just do not light the room.
- **Choose that flare by `Sim::flarePresence`, not by distance.** Presence is
  `burn-fraction / (1 + FLAREFALL·d²)`. `dominantFlare` (the light) and the
  hiss in `updateFlare` both use it, so the flare you hear is the one lighting
  the room. Choosing the nearest is wrong at the end of a burn: a nearly-out
  flare slightly nearer than a fresh one keeps the light while it fades, then
  the light jumps across the room when it dies. In a two-flare test the nearest
  pick held the guttering flare for 13 frames at presence 0.008 against the
  fresh one's 0.248. Two equally fresh flares either side of you still swap
  when you cross the midpoint; that is the one-light limit.
- Each flare's halo is drawn from its own burn, not from the uniform; sharing
  the uniform made distant halos pulse with the near flare's flicker.

## Viewmodels

The drink can and the tape player are 3D geometry drawn in the 3D pass, with
three rules:

- **Keep them within 0.34 m of the eye.** Collision keeps you at least that
  far from anything solid, so a viewmodel inside it is never clipped by a
  wall.
- **Keep depth testing on.** Without it the far side of the can's barrel draws
  over the near side and the label reads mirrored from inside.
- **Exempt them from world shadow and give them a minimum ambient.** Next to a
  wall they otherwise fall into its shadow and go black. Set `uOccN = 0` for
  the draw, and restore it and `uAmb` immediately after.

## Field of view and HUD scale

- **The horizontal field of view is fixed; the vertical one follows the
  window.** `fov` is the camera's vertical angle, and raylib derives the
  horizontal one from it and the aspect, so the authored 70 was only right at
  the 1440x850 window (about 1.69:1) everything was tuned at. On a portrait
  phone (0.46:1) it became a 34 degree horizontal view. `Game::baseFov()`
  locks the horizontal view instead, through `windowFovY()`
  (shared/port/view.h, also used by the harness and the port). It is exact at
  1440x850, so captures are unchanged, and clamped to 58-100 degrees vertical.
  - Sprint, aim and slide add constant vertical offsets to the base; they are
    actions, not viewport.
  - `windowFovY` must invert raylib's own relation,
    `tan(fovy/2) = tan(fovX/2)·h/w` (the one render.cpp's culling uses), or
    the lock drifts from what the camera draws.
  - The harness drives sprint through an `InputFrame` with `sprint` held, so
    the sprint FOV change is tested.
- **HUD sizes scale with window height.** Every text size and edge offset goes
  through `hud(px)`, which scales by `GetScreenHeight() / 850` (the height
  the numbers were tuned at). Fractions of the screen (`sh / 2`, `sw / 3`) are
  already resolution-independent and must not be scaled, or the layout
  drifts off centre.
  - Draw HUD text with `hudText` / `hudTextC` / `hudTextR`, not `DrawText`.
    They draw a scaled dark offset behind the string, which keeps the
    inventory readable over the Poolrooms' white tile.
  - `hudTextC` measures at the scaled size. Measuring at 16 and drawing at 38
    puts the line off centre.
  - **Wrap long menu hints on portrait screens.** raylib's default font
    clamps `DrawText` and `MeasureText` to at least 10 pixels. `fitSize`
    cannot shrink a long line below that width, so the title screen splits
    its controls into two lines on portrait phones. Check text bounds with
    the actual font, not only an estimated character width.
  - The viewmodel's `k = 1.25f` is in gun-local metres, not HUD pixels.

# Conventions

- **Cell codes are enums.** An edge is a `WallKind` (`WALL_SOLID`,
  `WALL_EXIT`, `WALL_WINDOW`, ...), a cell's furniture a `PropKind`
  (`PROP_VENDING`, `PROP_PARTY_TABLE`, ...), and a loose item a `Pickup`.
  `blocksEdge()` is the "can a body pass" test shared by collision,
  pathfinding, line of sight and the mesher. Light does not use it:
  `buildOccupancy` tests `WALL_SOLID` alone, because glass stops you but not
  light. Do not compare with bare integers.
- **An atlas cell and the quad that shows it must have the same shape**, or
  the fitting is squashed. `FIXTURES` (port/atlas.h) holds both the atlas rect
  and the size on the wall. The first version drew each fitting in part of a
  square cell and hung the whole cell, and every outlet came out as a narrow
  vertical sliver.
- **`addSolidBox` samples `PLAIN_UV` (0.375, 0.75)** for every face, so any
  atlas it uses needs plain, opaque material there. The props and fixtures
  atlases both keep a metal swatch at that spot. Move it and the boxes sample
  a transparent area and disappear.
- **The scrawl atlas grid is defined in two places that must agree.**
  `makeScrawlTex` (textures.cpp) lays phrases out 4 across and 8 down;
  `SCRAWL_PHRASES` (core/layout.h) and `addScrawl` (chunk_mesh.cpp) cut the
  UVs to match. Add a phrase without changing both and walls show half of one
  line and half of another. The pen clips every dab to its own cell, because
  one pixel of bleed shows under bilinear filtering.
- **A prop's size is `PROP_SHAPES` (core/world.h)**: its collision box
  (`gatherCellAABBs`), the height `addProp` builds it to (chunk_mesh.cpp) and,
  where `shelf` is set, the height `Sim::bottleShelfY` stands a carton at.
  These were three copies until October 2026; the merge was checked with 2,500
  chunk bakes (byte-identical) and every cell's boxes and shelf over every
  level, visit, exit setting and three storeys (674,527 boxes, same hash).
  Cartons, the vending machine and the Manila Room's table
  (`MANILA_TABLE_REST`) keep their own rules; a carton's height comes from its
  hash.
- **The rotten floor patches.** `World::softDip` is the one source of the
  bowl's shape: the floor mesher builds the cell from it and `groundAt` walks
  the player down the same curve. The camera sags more as `softTimer` builds,
  and the groan restarts faster and higher. The 0.9 s grace window is
  unchanged. `MB::quad` carries one colour and normal per quad, so the bowl
  needs fine subdivision: 8 across the cell shows a chequerboard and 12 still
  shows facets.
- **Update CREDITS.md in the same change.** Every new or changed lore
  reference (an entity, level or object from the Backrooms Wiki), external
  asset, font, sound or dependency gets a row: authors, link, licence, and how
  the game differs. Shipping one without its credit is a licensing problem.
  Update a row when the game's use of the item changes.
- Comments explain why, not what. Keep comments that record a bug a
  reasonable-looking change would bring back.
- Prefer procedural content. Licensed external models and textures are
  allowed by the user; keep provenance next to each asset.
- The game is deterministic for a given seed. Keep it that way; A/B
  screenshot comparison depends on it.
- Prove visual fixes by capturing the same frame before and after and
  comparing, or by measuring pixels.
- **Keep this file current.** When something not obvious from the code costs
  you time (a silent failure, a library surprise, a number that must change in
  two places), add it in the same commit as the work, with the rule, the
  reason and the symptom.

# Gameplay

## Squeezing and drinking

- C (touch SQUEEZE) shrinks the player radius to 0.12 m at 1.1 m/s. On
  release, the narrow radius stays until the normal radius fits; expanding in
  a gap can push the player through a wall. Use the collider's height
  tolerance.
- The drinking sound (`gulpPcm`, port/sounds.h) uses smooth envelopes at the
  same swallow times as `heldCan` (port/held.h). Test it directly for peaks
  and discontinuities; a loud white-noise attack sounds like a click.

## Health, swimming, sprint and the hunters (September 2026)

- **Being caught does not end the run.** `Sim::hurtPlayer` takes
  `ENTITY_HIT` (0.6) for a landed lunge, so one hit is survivable and a second before health regenerates is not. It pushes
  the player away at 6 m/s and grants `HURT_GRACE` of immunity. `dieRun` fires
  only at 0 health. Both catch sites check `hurtT <= 0`, or one lunge
  overlapping the player for several frames takes the whole bar. After a
  landed lunge the Smiler's lunge is spent and it staggers, so it cannot lunge
  again during the grace. `updateHealth` regenerates after `REGEN_DELAY`.
- **There is no health bar.** With one spare hit, the only thing worth showing
  is whether you are wounded, so the screen edges stay red in proportion to
  missing health and clear when a hit is survivable again.
- **Swimming has one input:** `updateSwimming(dt, rise)`. Not holding
  SPACE/JUMP sinks (that is the dive); holding it rises to and holds the
  surface. There is no dive key; CTRL is only crouch, and is disabled in
  water. On touch, `inKeyDown(KEY_SPACE)` must read JUMP's held bit; it used
  to read only presses, so holding JUMP on a phone did nothing and swimmers
  sank.
- **Surface swimming bobs the camera** (`floatT`, and `floatRoll` into the
  render roll), fading with depth. It is visual only; the buoyancy the
  regression checks is unchanged.
- **Double-tap W latches sprint** (`wSprint`) until W is released; the second
  press must come within `W_TAP`. Touch uses the push past the ring.
- **One entity, three looks.** `Sim::hunterName()` and `clarkLevel()` choose
  Pirate Clark on Level 0 (`makeClarkTex`), the Partygoer on LEVEL FUN and a
  Smiler on Level 1 and the theater. Death cards, the "IS DOWN" banner and `deathBy` go
  through `hunterName()`; the tally reads "hunters put down" because it spans
  levels.
- **The Smiler is two sheets on the entity grid.** `makeSmilerTex(false)` is
  the body, lit like any billboard; `makeSmilerTex(true)` is the eyes and
  grin, drawn unlit at full white on top. Tinting the glow sheet by
  `lightAtCPU` would hide the grin in the dark corridors where it is meant to
  show.
- **The Poolrooms ceiling is 7.5 m**, with vaults peaking at 7.0 m;
  `lightMul` 1.25 compensates for panels 2.7 m further from the floor. The
  regression's entity captures search for a clear 7 m sightline, because a
  fixed spot drifted behind a wall and captured an empty corridor.

## Recorded sound and music (September 2026)

- **Water sounds and LEVEL FUN's music are recordings.** Water one-shots and
  loops are in `assets/sounds/water` (Red Eclipse, CC BY-SA); the music is
  `assets/sounds/music/level_fun.ogg`, an original tune rendered by
  `tools/compose-fun.py` (see "LEVEL FUN's play rug and song"). Synthesized water
  (noise, then bubble sines) sounded fake.
- `tools/embed-materials.py sounds` embeds every `.ogg` under `assets/sounds`
  into `web/src/sounds.generated.h`. Load them by path with
  `loadEmbeddedSound` / `loadEmbeddedMusic` (sfx.cpp). The synthesized pool
  water and the music-box tune are gone from audio.cpp; osc slots 11, 12 and
  15 are free.
- **The Poolrooms have no water loop.** A running-water loop was tried and
  removed (it sounded like a tap left on). Only the underwater loop plays, and
  only with your head under.
- **Loops are `Music` streams, not restarted `Sound`s**, so they wrap without
  a gap. `GameAudio::feedLoops` must run every frame, including while paused,
  or a stream runs dry and repeats its last buffer. The sim emits
  `AudioEvent::LOOPS` each step, and the paused tick calls `holdPaused`.
- **A stream loaded from memory keeps pointing at that memory.** The embedded
  arrays are static, so this is safe; do not load music from a temporary
  buffer.
- **The ceiling balloons are drawn from `balloonAt`**, the same function
  bullets test. The renderer used to have its own copy of the placement hash,
  with an old `world.seed` salt, so the balloons you could see could not be
  shot.
- **Regression captures have no HUD.** The harness sets `cleanShot = true` and
  a `captureTime` of 4 s, so `renderUI` returns after the post pass, and even
  with the HUD on the intro card covers the screen. A HUD-only change captures
  identically. Turn `cleanShot` off and move `runStart` back for that capture,
  as `wounded.png` does.

## Poolrooms generation (September 2026)

- About one chunk in four is a grand hall (one basin, a colonnade in the deep
  water). The rest keep the arched cross, with each quarter one of: bath,
  flooded tunnels (braided maze, wading or swimming depth), submerged
  staircase (0.4 m treads down to -2.8 m), window gallery, stepping stones, or
  private tubs.
- Cells 0 and 15 are a dry walkway in every chunk, which is how chunks
  generated independently connect. Keep it in any new room type.
- The mesher draws arches only where the partition is solid on both sides of
  the opening. Grand halls have no partition, and an unconditional arch would
  hang over water.
- Level 2 turns every `WALL_DOOR` into `WALL_NONE` after connectivity and
  thinning, so tiled halls get plain openings, not office door frames.
- **The Poolrooms have no windows** (December 2026). The window gallery
  (room kind 7 in `World::generate`) builds its two rows as `WALL_SOLID`, and
  the mesher no longer has a Level 2 window branch. The windows were emissive
  pale panes (alpha 70) that players saw as white squares on the tile. The
  regression now checks the level has none. Only Level 2's golden lines
  changed (wall codes 3 to 1, and the layout's window openings), and
  walk-l0-l2.trace plays back unchanged.
- The regression finds and captures a staircase and a tunnel, and fails if
  any room type is missing, if any window exists or water covers less than half
  the cells.

## Desktop browser shader control flow

- Keep `lightState` arithmetic-only, including the dead-tube and Manila Room
  masks. Adding a short-circuit condition to its return brought back a desktop
  Chrome/ANGLE bug (horizontal black streaks on wallpaper, holes in the
  revolver) while native rendering stayed correct. A single return statement
  was not enough. `tools/web-render-check.mjs` with `BROWSER_CHANNEL=chrome`
  detects both by isolated pixel discontinuities; absolute gun brightness is
  not stable across lighting changes.

# The Mannequin

- Rules live in shared/sim/mannequin.cpp. Its body and HUD are shared by both
  builds. Sim::step derives observation from the active player's view and
  screen FOV. The continuously recording camera has no handheld toggle.
- MannequinStep has its own sound channel. Reusing another footstep channel
  would leave that clip with the Mannequin's spatial volume and pan.
- Level entries clear the encounter. A storey change ends it on the next tick;
  its position must not be shifted with objects on the player's new floor.
- Run make mannequin-check for observation, movement, flares and reset checks.
