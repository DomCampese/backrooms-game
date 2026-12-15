# Run structure (December 2026)

This is the plan for reworking what a run is. It is done in slices, one PR
each. Each slice leaves the game playable.

## What a run was

- A run starts on Level 0 and ends at death or an escape.
- **The escape was unrelated to the levels.** Twelve doubloons carried, plus
  the use key at any exit on any level, won the run. Going deeper counted only
  toward the "deepest" record.
- **The cheapest win skipped most of the game.** Measured with mapdump at seed
  1337 (`--cells 129 --visit 1`), in m² per floor doubloon:

  | level | m² per floor doubloon |
  |---|---|
  | casino | 325 |
  | theater | 731 |
  | LEVEL FUN | 1,664 |
  | Level 1 | 1,902 |
  | Level 0 | 2,560 |
  | Poolrooms | 3,026 |

  The theater is the second level reached, and its backstage tapes and coins
  paid the twelve within three auditoriums. After that, every other level was
  optional.
- **Exits were the rarest thing in the game.** One exit doorway in 66,564 m²
  (a 258 m square) on Levels 0, 1, 2, LEVEL FUN and the casino; five in the
  theater's sample. Level 0 is the first level and the slowest to leave. The
  exit tone carries 64 m, so most of a level was played with no direction at
  all.
- **The levels loop.** `EXIT_NEXT` runs Level 0, theater, Level 94, casino,
  Level 1, Poolrooms, LEVEL FUN and back to Level 0. The order has no end.
- **There are many separate resources**: doubloons, the bank, almond water,
  tapes, keys, flares, ammo, battery, empty cans and cigarettes. Most are only
  used by the feature that added them.

## The new spine

A run is **one descent through the seven levels in `EXIT_NEXT` order**. The
last level's exit is the way out. Death ends the run.

1. **Every level has a way on within reach.** On arrival the sim chooses an
   exit at a set walking distance from where the player stands and makes it
   one (`World::placedExits`, an overlay read by `wallNVal`/`wallWVal`). The
   exit tone hears that exit from across the level. A level is then a
   navigation problem of known size, not a search of unknown size. The
   generator's own exits stay, as shortcuts.
2. **The last level's exit wins the run.** That is LEVEL FUN (depth 6).
   Walking through it is the escape. The twelve-doubloon toll is gone.
3. **Doubloons buy survival.** They buy almond water, snacks, the Usher's
   tip, bets and the ATM. No longer saved toward a win, they are spent.
4. **Pressure grows with depth and time.** The longer the player stays on a
   level, and the deeper it is, the sooner and more often its hunter comes.
   (Slice 2.)
5. **Fewer resources.** Each one has to matter in more than one place, or be
   merged or cut. (Slice 3.)
6. **Between runs.** What carries over, if anything, beyond the records.
   (Slice 4.)

## Slices

| slice | what changes | status |
|---|---|---|
| 1 | The placed exit on every level; the exit tone hears it across the level; the last level's exit wins; the toll removed; the depth on the HUD and the cards; the hunter guards the final exit | done (#254) |
| 2 | A level clock: hunter spawn gaps shrink with time on the level and with depth | done (#255) |
| 3 | Resources: what doubloons buy along the way; tapes, keys, cans and the bank merged or cut | done (#258) |
| 4 | Between runs: what a death keeps (the left pack) | this PR |

## Slice 1 in detail

- **Choosing the exit** (`Sim::updateWayOn`, shared/sim/wayon.cpp).
  - A breadth-first search over cells from the arrival cell, by
    `World::canStep`, on storey 0. It spreads over ticks, `WAYON_CELLS_TICK`
    cells a tick, so the chunks it generates do not stall one frame.
  - It stops at `WAYON_MAX` cells of path. Among the cells reached at a path
    length of `WAYON_MIN`..`WAYON_MAX` it takes the first that has a usable
    edge, in a hashed order (seed, level, visit).
  - A usable edge is solid, not protected, with solid edges either side
    along the wall line. The cells on both sides have floor and no prop,
    pillar, pool, flight or hole, at the same height. These are the
    generator's own tests for its exits.
  - If no cell qualifies, it takes the farthest qualifying cell found.
- **The overlay**: `World::placeExit` puts the edge in `placedExits` and
  rebakes both chunks. `wallNVal`/`wallWVal` return `WALL_EXIT` for it, so
  collision, sight, the mesher, `scanExits` and `updateExits` treat it as an
  exit. `unloadAll` clears it.
- **Hearing it**: `scanExits` checks the placed exit beyond `EXIT_HEAR_M`,
  out to `WAYON_HEAR_M`, at a lower level, when no nearer exit is in range.
- **The end**: `updateExits` calls `winRun` instead of `applyLevel` on the
  last level (`finalLevel()`). `wayOpen()` is `finalLevel()`, so the hunter's
  guard of the way out now happens on the last level.

## Slice 2 in detail

- **Pressure** (`Sim::pressure()`, sim.h): exactly 1 for `PRESSURE_GRACE`
  (45 s) after arriving on a level (`levelT`, reset by `updateWayOn`), then
  1 + (`PRESSURE_RATE` + `PRESSURE_DEPTH` x depth) x minutes past the grace,
  capped at `PRESSURE_MAX` (4). `PRESSURE_RATE` is 0.25, `PRESSURE_DEPTH`
  0.10, so the rate is 0.25 per minute on Level 0 and 0.85 on LEVEL FUN. It
  reaches 4 at 12 min past the grace on Level 0, 4.6 min on Level 1 and
  3.5 min on LEVEL FUN.
- **What it scales**: `Sim::hunterGap(secs)` divides the wait the hunter
  sets when it goes `Hidden` after a stalk times out, a search is lost, a
  flee ends, it dies, it gives up on a braced door, or it does not follow
  the player to another storey. The draws from `grng` are the same; only
  the result is divided, so the random stream is unchanged.
- **What it does not scale**: the arrival timers (`now + 30` and so on on a
  level entry), the special calls that already pull the spawn forward
  (blackouts ending, the guard call, the audience, shots, flares), the
  minimums that push it back (`LIFT_LOSE`), `SMILER_RETURN` and Level 94's
  `NIGHT_RETURN`. The Usher, the Mannequin and the lurker are not hunters
  and are not scaled.
- **Telling the player**: the note line says "it comes back sooner the
  longer you stay. find the way on." when pressure reaches 1.5, and "it is
  hardly ever gone now. find the way on." at 2.5 (`pressureWarned`, once
  each per level). Level 0 has a wall note stating the rule.
- **Measured** (scratch test: the player moved 300 m every 30 s, so the
  hunter loses them; mean seconds it stayed away, seeds 1337, 7 and 99):
  on Level 0 seed 99, 56 s, 67 s, 58 s and 55 s in successive 5-minute
  windows on main, 37 s, 36 s, 24 s and 14 s with the clock. In the casino
  (depth 3), 14-34 s on main, 8-10 s after the first five minutes with the
  clock.
- The golden trace spends under 20 s on each level, inside the grace, so
  it replays unchanged.

## Slice 3 in detail

- **The bank is cut.** The ATMs banked doubloons and the balance outlived a
  death, which was a run-to-run carry-over before slice 4 decides whether
  there should be one. `Sim::bank`, `ATM_FEE` and the crouched withdrawal
  are gone.
- **The ATMs sell supplies instead**, so doubloons buy something on every
  level. Before, outside Level 1, the theater and the casino, a doubloon
  could only be tossed or banked. Each machine sells one thing, hashed from
  its edge and `pickupSalt`: almond water (3 in 10, 2 doubloons), batteries
  (2 in 10, 1, +0.6 charge), a flare (2 in 10, 2), a tape (2 in 10, 1) or a
  key (1 in 10, 3). A purchase is the machine's old 10 m noise.
- **Kept, and why.** Tapes are now bought as well as found, and the deck
  they play lures the hunter and restores sanity. Keys are bought as well as
  found, and open found locks and lock doors against the hunter. Empty cans
  come from drinking, so buying almond water also buys an alarm. Each now
  matters in more than one place, which was the test in point 5.
- **Unchanged**: the vending machines (3 doubloons for almond water), the
  theater's snacks, the Usher's tip and the casino's games.
- No generator or mesh change, so the contract goldens are unchanged. No
  rng; the golden trace never reaches an ATM and replays unchanged.

## Slice 4 in detail

- **What carries over**: the records, as before, and one pack. Nothing that
  makes the next run easier by default: the pack has to be walked to on the
  level of the death, and is lost if the next run dies first. The bank (cut
  in slice 3) carried doubloons over with no cost; the pack replaces it with
  a retrieval.
- **What the pack holds**: the doubloons, almond water, tapes and keys
  carried at death, and the revolver if it had been found. Flares, ammo and
  battery are full at every run start, so keeping them would mean nothing.
- **Where it lies** (`Sim::leavePack`, `considerPackCell`, `placePack`,
  shared/sim/pack.cpp). Each run has a new seed, so the maze of the death
  does not exist on the next run. The pack is put at the same depth into the
  level instead: the straight distance from the arrival cell to the death, in
  cells, clamped to 6..38, is used as a path length in the next run's way-on
  search (slice 1). Among open cells at exactly that path length the lowest
  hash wins; failing that, the farthest open cell short of it. 38 is
  `WAYON_MIN - 2`, so the pack is never past the way on's band. It goes only
  on the run's first arrival on that level.
- **Taking it**: walking within 0.9 m adds everything. A death before that
  replaces the pack (or clears it, if nothing was carried), so a pack on a
  deep level is at risk for the whole of the next run's descent to it.
- **Persisted** in the records file as an appended line, so it survives
  closing the game; old files read as no pack.
- **The HUD** gives its distance and direction from arrival, so going to it
  is a known detour off the way on, which the level clock (slice 2) makes
  costly the longer it takes.
- **Measured** (scratch test): 7 levels x seeds 1337, 7, 99 x path targets
  6, 20, 38. Placed in 63 of 63; 62 at exactly the target path length, one at
  5 of 6. Straight-line distance from arrival 8-12 m at 6 cells, 9-33 m at
  20, 40-68 m at 38. Taken in 63 of 63 with the right contents. A records
  file with the pack round-trips; a file without the line reads as no pack;
  a death with nothing carried clears it.

With slice 4 the plan's spine is done.
