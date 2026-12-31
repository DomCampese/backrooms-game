# Level generation

This rework is finished. It gave the big levels distinct areas, because every
32 m of Level 0, Level 1 and LEVEL FUN used to look like every other.
[notes/world.md](notes/world.md) has the rules to follow when changing the
generator, and this page explains the design.

| slice | what it did | PR |
|---|---|---|
| 1 | Districts: areas of about 3 x 3 chunks that share a style | #262 |
| 2 | Split the generator into a table of passes | #264 |
| 3 | A noisy landmark machine in each district | #266 |
| 4 | The way on is placed in a different district from where you arrive | #268 |

## Slice 1: districts

`World::district` decides a chunk's district from its position, seed, level and
visit, without reading its neighbours. The centres are scattered over a coarse
grid, and each chunk belongs to the nearest.

| district | what it's like | solid edges | typical / long sightline |
|---|---|---|---|
| Offices | the original rooms | 20-22% | 4 / 18-20 m |
| Warren | many small rooms | 25-27% | 2 / 14-16 m |
| Corridors | long strips in one direction | 20-22% | 4 / 20-22 m |
| Hall | open, with rows of columns | 2-3% | 10-18 / 40-66 m |

All four keep the same corridors round the edge of each chunk, which is how
neighbouring chunks of different kinds still join up.

## Slice 2: passes as a list

`World::generate` runs the passes in `GEN_PASSES`. Later passes used to undo
earlier ones, and repairs were hard to follow. Most of that is gone, but door
thinning is still a separate pass because three others cut doorways without
seeing each other's.

## Slice 3: district landmarks

Offices have a teleprinter, warrens a long-case clock, corridors an air handler
and halls a generator. You can hear one from 56 m, and standing near it covers
some of the noise of your footsteps. Machines have their own lamps, so they can
be found in a blackout. At least 96% of districts have one; stairwells and other
large features take the space in the rest.

## Slice 4: districts and the way on

Among the places a level's exit could go, one in a different kind of district is
preferred, then any other district. The HUD tells you which district it's in and
which machine to listen for, so the landmark becomes something to navigate by.
