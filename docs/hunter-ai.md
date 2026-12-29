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
| 3 | **Suspicion.** A level that sight and noise raise and time lowers, and an Investigate state between Stalk and Chase: a glimpse or a noise sends him to look; the chase starts when the level is full or he sees the player close. The player hears and sees the difference (his pace, a sound cue). | done |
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

## Slice 3: suspicion

- **`Entity::sus`** (0..1) is the stalk's suspicion, filled by
  `Sim::stalkSuspicion` from `sense` each tick. Per second it rises by
  `SUS_STARE` (1/1.6) while the player looks at him in the stare's cone,
  `SUS_NEAR` (2.5) when that is within `SUS_NEAR_M` (8 m), `SUS_SEE` (0.8)
  while a guard sees the player, and `SUS_NOISE` (0.5) x loudness for the
  player's own noise (`sense.heard.own`). With none of these it falls by
  `SUS_DECAY` (0.15). A shot adds `SUS_SHOT` (0.5) at once. At 1 the chase
  starts. In view within `SUS_CLOSE_M` (4 m), within 3 m at all, and an
  ambush's spring still start it at once.
- **What it replaced.** `ent.gaze > 1.6` is `SUS_STARE`'s 1.6 s, so a stare
  from far off works as before. "In view within 8 m" and "the guard sees
  the player" and "the guard hears the player's own noise" each started the
  chase on the tick; now they fill the meter in 0.4 s, 1.25 s and 2 s or
  more. A shot added 0.8 s of stare. An ordinary stalker ignored noise
  altogether; now the player's own noise fills the meter and any other
  noise sends him to look.
- **Looking** (`Entity::looking`, `Sim::hunterLook`) is the Investigate
  state. It is a flag on `EState::Stalk`, not a new state, so every place
  that tests the state (flares, the Smiler's light, traps, the HUD, the
  digest) is unchanged. A noise he hears that is not the player's own sets
  `lookX/lookZ` to it and suspicion to at least `SUS_ALERT`, ends a guard
  and an ambush (`AMBUSH_REST`), and he walks there at `LOOK_SPEED`
  (2.6 m/s, the search's speed) by `hunterWaypoint`. He stands `LOOK_STAND`
  (4 s) within `LOOK_REACH` (1.2 m) of it, then stalks again. He gives up
  after `LOOK_GIVEUP` (15 s), or when the next waypoint is indoors on
  Level 94 or barred by light on the Smiler's levels. `STALK_TIME` does
  not send him away while he looks. A guard lured this way used to start a
  full chase at the noise; now it looks.
- **The cue.** At `SUS_ALERT` (0.35), once per stalk (`alerted`), he plays
  `Sfx::HunterAlert`: two 70 ms sniffs through a 1.8 kHz resonator and a
  0.38 s grunt, an 82 or 88 Hz pulse train falling 15% through 420 Hz and
  1.1 kHz resonators, in `roomTail`. Panned by bearing, level
  (1 - d / 40)^2 from 0.15, halved out of sight. The HUD says "it has
  noticed you · look away, get out of its sight" while `sus` is at or over
  `SUS_ALERT`, and "it heard something · it is going to look" while he
  looks.
- **Measured** (scratch test, Levels 0, 1 and LEVEL FUN, seeds 1-60, main
  against this branch):

  | case | main | slice 3 |
  |---|---|---|
  | doubloon lands 6 m from a stalker 14 m off | 9 of 180 reach it, 92 chases | 132 reach it (2.8 s), 0 chases |
  | stare from 12 m / 20 m | chase in 1.60 s | 1.58 s |
  | stare from 6 m | chase on the tick (0.08 s) | 0.45 s |
  | sprinting back and forth facing away, from 14 m | 77 of 120 chases in 20 s, at 3.0 m | 91 of 120, at 8.0 m |
  | walking the same | 53 of 120, at 3.0 m | 57 of 120, at 3.2 m |

- No rng. `Sfx::HunterAlert` is the last value. walk-l0-l2.trace has a
  stalk in view at frame 140 and plays the alert there, so it was
  re-recorded. No core change, so the contract goldens are unchanged.
