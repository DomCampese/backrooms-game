# The world: generation, walls, floors and collision

The maze is endless and built in chunks of 16 x 16 cells, each 2 m across. A
chunk is a function of the seed, level, visit and floor, so the same seed always
gives the same maze. Please keep it that way, because every comparison and
replay depends on it. [level-generation.md](../level-generation.md) covers the
design.

## Generator passes

`World::generate` runs the passes listed in `GEN_PASSES`
(`shared/core/generate.cpp`). Each is a `ChunkGen` method, with a comment on
what it reads and writes and a mask for the levels it runs on.

To add a pass, add a row. Put the levels in the mask and any other condition
inside the pass. The passes share one random stream, so drawing from it changes
every pass that follows. Unless you want that, seed your own `Rng` from a hash
of the chunk.

Some passes run on levels that then throw their output away. That looks
wasteful, but the draws they make are what put doorways and locks where they
are, so removing them changes every chunk on those levels.

A few rules follow from how the passes fit together:

- **Rooms must stay reachable.** Several passes place walls and furniture
  without knowing about each other, and between them they can seal a room. The
  connectivity pass near the end repairs that by opening doorways. A pass that
  can block a cell needs to run before it.
- **Some walls must not be opened.** `ChunkData::prot` marks stairwell walls,
  auditorium walls and the Manila Room. Any pass that edits walls should skip
  protected edges.
- **Closing a door is a question about that edge.** Test whether its two cells
  still connect. Comparing the size of one flood fill gives the wrong answer
  when the chunk was already in two parts. Any flood fill should also refuse
  steps higher than `MAX_STEP`, except into pools, as `canStep` does.
- **`Rng::ri(lo, hi)` crashes if `hi < lo`**, with a bare "Floating point
  exception".
- **Draw random numbers one statement at a time.** The order in which function
  arguments are evaluated isn't defined, so two draws in one call gave
  different houses with gcc and clang.

## Districts and landmarks

Levels 0, 1 and LEVEL FUN are split into districts of roughly 3 x 3 chunks, each
with its own style: Offices, Warren, Corridors or Hall. `World::district` works
it out from the chunk's position without looking at its neighbours. Offices is
the original layout, so changing it changes most of those levels.

Each district has one noisy machine near its centre, which helps players find
their way: a teleprinter, a clock, a fan or a generator. The landmark pass
clears a space for it before the connectivity pass. Moving it later would clear
cells that already hold an exit or a key.

## Describing a chunk

Core decides what exists, and the mesher only builds it. There are two
descriptions:

- `chunkFloorplan` covers the structure: floors, walls, ceilings, stairs and
  risers.
- `chunkLayout` covers what's in it: furniture, wall and ceiling fixtures,
  lights and openings.

To add a decoration, add a `FixtureKind`, decide where it goes in core, and
build it in the mesher. If the mesher made its own decision, the rules couldn't
know the object was there. For fixtures the player uses, such as phones,
breakers, ATMs and vents, the rules and the layout call the same core function
(`wallPhone`, `wallBreaker` and so on), so they can't disagree.

Keep both lists in their current order. The mesher builds in that order, and
changing it alters how overlapping transparent surfaces blend. Give every new
field a value for every kind, because the goldens print them all and an unset
one changes from run to run.

`./mapdump --layout CX CZ` and `--floorplan CX CZ` print a chunk.

## Walls and doors

Always read a wall through `wallNVal` or `wallWVal`. They combine the generated
wall with everything that has changed since: doors shut, locked or unlocked,
doorways that moved, and the level's placed exit. After changing an edge, rebake
both chunks beside it (`shutEdge`, `lockEdge` and the others do) and set
`shadowsStale`, or the wall will be lit as though it weren't there.

`blocksEdge` tells you whether a body can pass, and is used by movement and
pathfinding. Light is a separate question: glass and railings stop you but not
light. A normal doorway is passable, but its frame is solid. When two doorways
sit side by side they share one wide opening with no post between them, so
they can't take a door.

The number of boxes around a player is limited, so check `mapdump` after adding
geometry to cells.

## Floor heights

Each cell has one floor height, in tenths of a metre. `MAX_STEP` is the most
anything can step up. Collision, pathfinding and the generator all have to
respect it, or you get a pit nobody can climb out of or a hunter who walks up a
cliff. Pools are exempt, because swimming handles getting in and out.

Compare the player's height with the floor under them, not with a constant.
Rotten floor patches dip slightly, and a check against zero once stopped their
trapdoors from working.

The ceiling (`ceilY`) rises with a raised floor but doesn't drop with a sunken
one. Attach anything that hangs from the ceiling to its own cell's `ceilY`. A
wall between two heights runs from the lower floor to the higher ceiling, and
everything mounted on it is measured from that lower floor.

## Several floors

Level 0 is a stack of whole mazes joined by stairs and open shafts, and Level 94
uses the same system for two-storey houses. The floor you're on is always at
height zero, and the others are drawn above or below it. Walking past the middle
of a staircase swaps which one is current and shifts everything with a position,
so **a new kind of object with a position has to be added to
`Sim::changeStorey`**.

- `World::qs` is the floor being read. Use `StoreyScope` to look at another.
- Use `sseed()`, not `seed`, when hashing, so floors differ. Level 94's houses
  are the exception, since both floors have to agree on where the house is.
- A stairwell is worked out from the chunk and the pair of floors it joins,
  without reading either maze, so both build matching halves. Keep the one-cell
  gap between the two halves of a chunk, or neighbouring stairwells collide.
- Cells carry flags such as `VF_STAIR`, `VF_HOLE` (no floor), `VF_OPENUP` (no
  ceiling) and `VF_KEEP` (leave empty). A hole on one floor must match an
  opening on the floor below.
- Falling through a hole lands you on the floor below, and costs about 0.4 of
  your health per floor.
- On Level 0, other floors are drawn only through an opening you can see. On
  Level 94 they're always considered, since the level is outdoors.
- Chunks are loaded on other floors only where something links to them, up to
  `STOREY_REACH` floors away.

`mapdump --storey n` prints another floor's plan.

## Core has to be exact

Core and sim must give the same answer on every compiler and machine. That's
why every source file there includes `fp_strict.h`, builds use
`-ffp-contract=off`, and trigonometry comes from `portable_math.h`. A
difference in the last digit is enough to change which lights work or to send a
replay off course. `shared/port` can use the normal maths library, because
nothing there affects the rules.

When core drops or changes a chunk, it adds it to `World::staleChunks`, and the
renderer frees the old mesh. New code that invalidates chunks has to do the
same, or the old geometry stays on screen.
