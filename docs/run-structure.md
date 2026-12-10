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
| 1 | The placed exit on every level; the exit tone hears it across the level; the last level's exit wins; the toll removed; the depth on the HUD and the cards; the hunter guards the final exit | this PR |
| 2 | A level clock: hunter spawn gaps shrink with time on the level and with depth | planned |
| 3 | Resources: what doubloons buy along the way; tapes, keys, cans and the bank merged or cut | planned |
| 4 | Between runs: what a death keeps | planned |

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
