# Level generation (December 2026)

This is the plan for reworking how levels are generated. It is done in
slices, one PR each. Each slice leaves the game playable. With slice 4 the plan
is done. The run-structure
plan (docs/run-structure.md) is finished; this one follows it.

## What generation was

- **Every chunk on Levels 0, 1 and LEVEL FUN used one template**
  (`World::generate`): 12-16 random wall runs (fewer on other levels), a
  1-cell ring corridor on the low sides and a 2-cell one on the high sides,
  a BSP over the 13 x 13 room patch with rooms of 3 cells or more, two
  baffles across the seam corridors, then pillars and props. One chunk in
  sixteen was a plaza (no BSP, 2-3 wall runs).
- **So a level repeated every 32 m.** Measured over 256 chunks at seed 1337,
  visit 1, every chunk had about 22% solid edges and a 4 m median sightline
  (axis rays from every cell centre). Walking further gave the player
  nothing new to read in the layout: no region was more open, more enclosed
  or laid out differently from any other.
- **`World::generate` is one 770-line function** with a branch per level
  in most passes, and passes that undo each other and need fix-up passes
  after: three passes cut doorways blind of each other and door thinning
  closes or moves the extras; the Manila Room is stamped twice so later
  passes cannot move its doors; protected edges are marked after the storeys
  pass because that pass clears them.

## The plan

| slice | what | status |
|---|---|---|
| 1 | **Districts.** Regions of about 3 x 3 chunks that share a room template, so the layout changes as the player walks. | done (#262) |
| 2 | **Passes as a list.** `World::generate` split into named passes per level, run from a table, each documenting what it reads and writes. The fix-up passes (door thinning, the second Manila stamp) become rules of the passes that caused them where they can. Checked byte-identical against the contract goldens. | done (#264) |
| 3 | **District landmarks.** One feature per district that can be seen or heard from inside it (an atrium, a lit hall, a machine room), so a player can tell which district they are in and find their way back. | done (#266) |
| 4 | **Districts and the way on.** The way on (`Sim::updateWayOn`) prefers an exit in a district other than the arrival one, so crossing a district is part of every level. | done (#268) |

## Slice 1: districts

- **Where a district is, is `World::district(cx, cz)`**, a pure function of
  the chunk, `sseed()`, the level and the visit. Districts are drawn on a
  grid of `DISTRICT_PITCH` (3) chunks: each grid square has one centre at a
  hashed point inside it, in sixteenths of a chunk, and a chunk belongs to
  the nearest centre among the 3 x 3 squares round its own. The centre's
  hash picks the kind with `DISTRICT_WEIGHT` (4, 2, 2, 1 of 9). Neighbouring
  chunks agree without reading each other, as the storey features do.
- **Kinds** (Levels 0, 1 and LEVEL FUN; every other level is `Offices`):

  | kind | template | solid edges | median / p90 sightline |
  |---|---|---|---|
  | Offices | unchanged: rooms of 3+ cells, 6% left whole | 20-22% | 4 / 18-20 m |
  | Warren | rooms of 2+ cells, none left whole | 25-27% | 2 / 14-16 m |
  | Corridors | the patch cut along one axis into strips 2-3 cells wide and 13 long, two doorways per strip wall; half the wall runs | 20-22% | 4 / 20-22 m |
  | Hall | no partition, no baffles, 1-2 wall runs, a column on every cell whose world index is a multiple of 4 both ways, 1.5x the props | 2-3% | 10-18 / 40-66 m |

  Measured over 256 chunks at seed 1337, visit 1. The axis of a Corridors
  district comes from its centre's hash, so its strips line up from chunk
  to chunk. A plaza chunk inside another district takes that district's
  template.
- **Offices chunks generate exactly as before**: the district is read after
  every draw the old template made, and Offices adds none.
- **The ring corridor, seam edges and the connectivity flood are
  unchanged** in every kind, so chunks still meet at seams.
- **Measured with mapdump** (`--cells 129 --visit 1`, seed 1337), main
  against this slice: reached from the centre 97.05% / 97.06% on Level 0,
  94.02% / 93.57% on Level 1, 94.70% / 94.67% on LEVEL FUN; largest
  cut-off pocket 4, 10 and 11 cells (`CLOSET_MAX` 12); worst 3 x 3 box
  count 23, 22 and 26 of 48.
- **Hall columns clip a panel's corner on Level 0.** The 4 m light grid
  puts a fitting corner within 0.2 m of every cell's pillar footprint, so
  no column cell is clear of one; any pillar on Level 0 already did this.
- **F3's debug line names the district** under the player.

## Slice 2: passes as a list

- **`World::generate` runs `GEN_PASSES`** (shared/core/generate.cpp), a
  table of a name, a mask of the levels the pass runs on, and a `ChunkGen`
  member. Each pass has a comment saying what it reads and writes. The
  table, in order:

  | pass | levels | what |
  |---|---|---|
  | clear | all | zero every per-cell array |
  | wall runs | all | random runs of wall; picks the plaza and the district |
  | rooms | all | the BSP, the patch's outer wall, the ring corridor |
  | seam baffles | all but 2 | walls across the ring with paired entrances |
  | pillars | all | random pillars; a Hall district's column grid |
  | props | all | loose furniture (a count of 0 off Levels 0, 1 and LEVEL FUN) |
  | poolrooms | 2 | the grand hall or the arched cross |
  | casino | 5 | the gaming floor |
  | hills and houses | 94 | `furnishMotion` |
  | theater | 4 | an auditorium, its walls protected, or a lobby |
  | floor drops | 0, 1 | lounges, docks, atria |
  | storeys | all | stairwells, flights and atria |
  | open sky | 94 | `VF_OPENUP` outside the houses |
  | manila room | 0 | the room, its solid walls protected |
  | connectivity | all | doorways across separate regions; seam doorways |
  | door thinning | all | one of each adjacent pair of doorways closed or moved |
  | locked door | all but 2 and 94 | the lock and its key |
  | exit | all | one chunk in 16 (4 theater, 8 Level 94) |
  | vending turn | all | machines turned against a wall |
  | pool doorways | 2 | doorways to plain gaps |
  | spawn room | all but 2 and 94 | chunk (0, 0) cleared |
  | pool landing | 2 | chunk (0, 0)'s dry landing |
  | step relax | all but 2 and 4 | every step within `MAX_STEP` |

- **The wall runs, rooms, pillars and props still run on the levels that
  clear them** (2, 4, 5, 94). They draw from the chunk's one `Rng`, and the
  connectivity and locked-door passes draw after them; dropping them would
  move every seam doorway and lock on those levels.
- **Fix-up passes.** The second Manila Room stamp is gone: the first stamp
  protects the room's solid walls, so no later pass puts a doorway in them.
  Over 248,172 Manila chunks the second stamp had changed none. The
  auditorium's protection moved into the theater pass, now that `prot` is
  cleared once at the start instead of by the storeys pass. Door thinning
  stays a pass: the three passes that cut doorways cannot see each other's
  cuts until all three have run.
- **Checked byte-identical**: every field of 82,350 chunks (all 7 levels,
  visits 0-2, seeds 1337, 7 and 99, storeys -2 to 2 on Levels 0 and 94, with
  and without `BACKROOMS_EXITS` and `BACKROOMS_MANILA`) hashed the same as on
  #262's branch, apart from the Manila Room's `prot` bits. The contract
  goldens, walk-l0-l2.trace and mapdump's output for Levels 0, 1 and LEVEL FUN
  are unchanged. Generation time is the same within noise (1.9-2.1 s
  for the 82,350 chunks either way).


## Slice 3: district landmarks

- **Each district has one machine**, in the chunk that holds its centre
  (`World::landmarkCell`, a pure function like `district`). The kind is the
  district's: a teleprinter (Offices), a long-case clock (Warren), an air
  handler (Corridors) or a generator (Hall). It is `PROP_LANDMARK`, with the
  kind in `propRot` bits 4-5 (`landmarkKind`), and its box is
  `LANDMARK_SHAPES` (`landmarkBox`).
- **The landmark pass** (generate.cpp, after the Manila Room and before
  connectivity, on Levels 0, 1 and LEVEL FUN) looks for a 3 x 3 block of
  plain floor at one height, with no storey flag, pool or Manila Room, as
  near the centre cell as it can, out to 4 cells. It clears the block's
  inner edges, pillars and props and stands the machine in the middle. It
  draws nothing from the chunk's `Rng`. Clearing only opens the block, and
  the eight cells round the machine stay joined, so it cannot cut anything
  off. It skips the spawn chunk, which the spawn pass clears later.
- **Measured** over 121 districts each at seeds 1337, 7 and 99, visit 1: a
  machine in 96% of districts on Level 0 (stairwells, atria and the Manila
  Room take the rest), 99% on Level 1 and 100% on LEVEL FUN, every one of
  its district's kind, a mean 0.65, 0.14 and 0 cells from the centre cell.
  mapdump (`--cells 129 --visit 1`, seed 1337), slice 2 against this one:
  reached from the centre 97.06% / 97.03% on Level 0, 93.57% / 93.66% on
  Level 1, 94.67% / 94.66% on LEVEL FUN; largest pocket 4, 10 and 11 cells
  and worst box count 23, 22 and 26 of 48, all unchanged.
- **The contract goldens changed only in chunks with a machine**: their
  walls, pillars and props, the layout's prop line (with ` landmark N`, a
  field printed only for this prop) and the fixtures and openings on the
  cleared edges, and the occupancy and path queries that cross them. No
  lock, exit, elevation or storey flag moved.
- **The sim** (`Sim::updateLandmarks`, shared/sim/landmarks.cpp) lists the
  machines in the 5 x 5 chunks round the player every 0.25 s, nearest first,
  and plays the nearest one's sound out to `LANDMARK_HEAR` (56 m) at
  (1 - d / 56)^2, times `LANDMARK_THROUGH` (0.45) with no line of sight. The
  fan's and the generator's two 3 s clips alternate every 2.6 s, so they
  overlap and never stop. Within `LANDMARK_MASK_R` (7 m) `loudestNoise`
  scales the footstep radius by `LANDMARK_MASK` (0.75, 1, 0.6, 0.5 by kind).
  Walking into a district names it on the note line, but not on the first
  tick of a level or storey. A machine is a hide spot.
- **The bodies are the mesher's** (`addProp`), the moving parts
  `sceneDraws`': the print head, the pendulum and the clock's hands (the
  second hand ticks), the fan's blades, the beacon's beam and the exhaust.
  Lamps are vertex alpha 60 and the glows additive, so a machine shows in a
  blackout.

## Slice 4: districts and the way on

- **The way on's pick is ranked by district first** (`Sim::wayOnRank`,
  shared/sim/wayon.cpp). Among the band's usable edges (40-60 cells of path,
  unchanged), a cell in a district of another kind than the arrival chunk's
  ranks 2, another district of the same kind 1, the arrival district 0. The
  highest rank wins; within a rank, the lowest hash, as before. The rank is
  of the cell the search walked to, read on storey 0 with
  `World::districtId` and `World::district`. Levels without districts rank
  every cell 0, so their way on is the edge it was.
- **Measured** (scratch test, 300 arrivals per level at hashed points in a
  600 m square, seeds 1000 + 7n), main against this slice:

  | level | another district | another kind | straight distance |
  |---|---|---|---|
  | 0 | 74% / 100% | 47% / 98% | 66.2 / 70.3 m |
  | 1 | 72% / 100% | 51% / 100% | 64.5 / 68.7 m |
  | LEVEL FUN | 69% / 100% | 43% / 99% | 65.8 / 68.7 m |

  The search takes the same number of ticks (28-32). Two Level 1 arrivals
  in 300 placed no way on, on main as here (walled in).
- **The note line names the district** once the arrival card is gone
  (`escapeT` 0) and `WAYON_NOTE_AFTER` (2 s) into the level: "the way on is
  in the warren. listen for the clock." It names the landmark machine of
  the exit's district (slice 3), so the player has a sound to walk toward.
  It shows only when the exit is in another district.
- No rng, no new `Sfx`, nothing in the trace digest; walk-l0-l2.trace and
  the contract goldens are unchanged. No core change.

