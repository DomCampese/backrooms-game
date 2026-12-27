# Hunter AI (December 2026)

This is the plan for reworking how the level's hunter (Clark, a Smiler, the
Partygoer, the Animation) senses and decides. It is done in slices, one PR
each. Each slice leaves the game playable. It follows the level-generation
plan (docs/level-generation.md), which is done.

## What the hunter was

- **Five states** (`EState`: Hidden, Stalk, Chase, Flee, Die) in
  `Sim::updateEntity`, with the stalk, guard, ambush and chase as functions
  it calls (shared/sim/hunters.cpp, ambush.cpp). A hunter goes from Stalk
  straight to Chase: a 1.6 s stare, 8 m in view, 3 m, a guard's sighting or
  an ambush spring each start a full chase at once.
- **Sight is decided in three places with three copies of its rules.** The
  stalk's `entVisible` and `watched` (the player's view of him), the guard's
  `guardSees` and the chase's `sees` each repeat the hidden test and the
  "crouched more than 7 m away" test, with different ranges.
- **Hearing was one noise for the whole level.** `loudestNoise` returned the
  noise with the largest radius anywhere, and the chase and the guard tested
  only that one against their own distance. With a phone ringing (18 m) and
  a doubloon landing 1-10 m from him (16 m), the chase went to the doubloon
  in none of 200,000 random cases (slice 1 below).
- **The search does not reason about where the player went.** Without
  contact he walks to the last-known spot, checks hide spots within 8 m of
  it nearest first, then random open spots 3-7 m round it, and gives up
  after 10 s.
- **The four hunters differ by branches in the shared code**: 13
  `level ==`, `smilerLevel()` or `clarkLevel()` tests in hunters.cpp, 6 in
  lights.cpp, 1 in ambush.cpp. Speeds, sight ranges and timings are the
  same constants for all four.
- **He remembers nothing between encounters.** Each spawn starts with no
  knowledge of where the player hid or was found before on the level.

## Slices

| slice | what | status |
|---|---|---|
| 1 | **Hearing as a list.** Every noise of the tick is listed with its position and radius; the hunter hears the one loudest where he stands (loudness 1 - d / r). | done |
| 2 | **One perception step.** Sight and hearing computed once a tick into one record (what he sees, at what range, what he hears and whether it is the player's own), read by the stalk, the guard, the ambush and the chase. The hidden, crouch and shadow rules in one function. | done |
| 3 | **Suspicion.** A level that sight and noise raise and time lowers, and an Investigate state between Stalk and Chase: a glimpse or a noise sends him to look; the chase starts when the level is full or he sees the player close. The player hears and sees the difference (his pace, a sound cue). | next |
| 4 | **Search by prediction.** On losing contact, a flood from the last-seen cell at the player's speed gives the cells the player can have reached; he searches those he cannot see, nearest the player's heading first, instead of random spots. | |
| 5 | **Hunter profiles.** Each hunter's speeds, sight and hearing ranges, timings and rules (the Smiler's light, the Animation's houses, Clark's pistol and lantern) in one table, replacing the level tests in the state code. | |
| 6 | **Memory.** Per level visit, where he found the player and where he lost them; a later search checks those first. | |

## Slice 1: hearing as a list

- **`Sim::gatherNoises`** fills a `NoiseList` (at most 40) with every noise
  of the tick in a fixed order: the footsteps first (radius 0 when silent),
  then the deck, gasp, door, lift, tile, reels, wheel, parrot, cough,
  switch, can, bells, shush, doubloon, present, phone, glass, breaker, ATM,
  grille, shot, flare strike, moths and mantrap. Each has a radius in
  metres, `own` (at the player's position) and `force` (the shot and the
  strike).
- **`Sim::heardNoise(x, z)`** returns the noise with the largest
  1 - d / r among those with d < r: the one loudest at the listener.
  `hunterChase` and the guard in `updateEntity` call it at the hunter.
- **`loudestNoise` is the same list reduced by the old rule** (a later
  noise replaces an earlier one only if it carries further, unless forced),
  so its answers did not change: 0 of 400,000 random states differ from a
  copy of the old function. The game no longer calls it; the regression's
  noise checks do.
- **What changed for the player**, measured in a scratch test with the
  player silent, a doubloon landing 1-10 m from the hunter and a phone
  ringing 0-30 m from him, 200,000 cases:

  | rule | to the doubloon | to the phone | nothing |
  |---|---|---|---|
  | `loudestNoise` | 0.0% | 60.1% | 39.9% |
  | `heardNoise` | 79.3% | 20.7% | 0.0% |

  The same applies to every pair of noises: a set-down deck playing across
  the room no longer hides the player's own footsteps next to him, and a
  lure (a doubloon, a can, a breaker) works whatever else is sounding.
- No rng, no new `Sfx`, nothing in the trace digest. walk-l0-l2.trace has
  no chase and plays back unchanged. No core change, so the contract
  goldens are unchanged.

## Slice 2: one perception step

- **`Sim::senseHunter`** (hunters.cpp) fills `Sim::sense`, a
  `HunterSense`, for where the hunter stands: `dist`, `facing` (the
  player's forward against the direction to him), `los`, `visible`,
  `dark` (`inShadow`), and `hears` with the `heard` noise. `updateEntity`
  takes it once a tick while he is out, and clears it while he is `Hidden`.
- **Seen is decided once.** `visible` is line of sight, not `hidden`, and
  not crouched past `CROUCH_UNSEEN` (0.7) more than `CROUCH_UNSEEN_M` (7 m)
  away. `sees(range)` adds the range, or `DARK_SIGHT` in shadow: the chase
  asks for `HUNTER_SIGHT`, the guard for `GUARD_SIGHT`. The player's view
  of him is `inView(cos)`: line of sight within `VIEW_M` (36 m) and inside
  `cos` of their forward; the stare uses `STARE_COS` (0.86), the stalk's
  hold `STALK_WATCH_COS`. The chase, the guard and the stalk had three
  copies of these tests with the numbers written in.
- **`senseNow`** retakes the record if he has moved since it was taken: a
  tick where a stalk becomes a chase moves him in `hunterStalk` before
  `hunterChase` reads it. The chase's find of a hidden player retakes it
  too, since `hidden` changed. Clark's pistol reads `senseNow().los`.
- **One line of sight a tick instead of up to three.** The chase and the
  pistol each cast their own; `World::lineOfSight` samples the same points
  from either end, so the player's line to him serves for all of them.
  The guard and the chase share one `heardNoise`.
- **Checked against the old code**: a scratch harness ran the old and new
  sim through the same 60 forced chases (900 ticks each, Levels 0, 1 and
  LEVEL FUN, the player walking, sprinting and crouching with random
  turns). Every tick's hunter position, state, `hidden` and health matched
  over all 54,000 ticks. They included 7 finds of a hidden player and a
  stalk that became a chase. The sim's step took 14% less time
  (2.55 s against 2.97 s, best of two).
- Nothing a player can see or hear changed. No rng, nothing in the trace
  digest; walk-l0-l2.trace plays back unchanged. No core change, so the
  contract goldens are unchanged.
