# Poolrooms: Sublimity and swimming

The visual reference is [Wikidot's Level 37, “Sublimity”](https://backrooms-wiki.wikidot.com/level-37), by egglord: white ceramic tile, blue-green water and large bathing halls. Reference images are credited there to AnarkyMusic under CC BY-SA 4.0; they were used for research, not bundled as game assets. The geometry, tile textures and water effects here remain procedural.

## In-game views

![Broad tiled arches and flooded halls](poolrooms/hall.jpg)

![Surface swimming and submerged terraces](poolrooms/swimming.jpg)

![Diving beneath the surface](poolrooms/underwater.jpg)

These are native game captures, not concept images.

## Design and controls

The level is built from the lore's own vocabulary rather than one repeated room. About one chunk in four is a single oversized hall: one basin under a colonnade, pillars standing in the deep water. The rest keep a cross of seven-metre tiled arches, and each quarter behind them is one of:

- **baths**: wading shelves stepping down to 2.8-metre-deep floors, some with a column grove or a tiled island;
- **flooded tunnels**: a braided maze of one-cell tiled corridors, either wading depth or fully submerged passages you swim;
- **submerged staircases**: a stairwell of real 0.4-metre treads descending into deep water;
- **galleries**: dry halls with two rows of tiled wall (they had windows until December 2026), around a small deep pool;
- **stepping stones**: dry tiled platforms standing in deep water;
- **private baths**: small tiled rooms, each with its own deep tub.

A dry walkway runs round every chunk, so the pieces always connect, and openings are plain gaps in the tile rather than door frames. The arrival landing is dry. No hunter or whispers spawn here, sanity slowly recovers, and there are no blackouts.

Deep water uses damped buoyancy and water drag. Hold SPACE/JUMP to rise and float at the surface; release it to sink, which is the dive. SHIFT swims faster. Surface swimmers climb onto shelves with eased camera motion; submerged swimmers are stopped by risers. Breath lasts 18 s under water and refills in 3 s at the surface; empty, the player loses about a quarter of their health a second (AGENTS.md, "Breath and sunken loot in the Poolrooms"). Doubloons and almond water lie on floors 2.4 m deep or more, in reach only after a dive. Underwater tint and subtle distortion distinguish diving, and slow stroke sounds replace footsteps while afloat.

Drains (AGENTS.md, "Drains in the Poolrooms"): about one deep cell in 40, none beside another or under a column, has a steel grate in its floor. Each runs 8 s of every 18 s. While it runs it pulls a body in the water within 3.5 m toward the grate and down, so a swimmer within about 1.5 m cannot hold the surface. It is heard within 16 m: a valve clunk when it starts, then rushing water. Bubbles spiral up from the grate to a ring of foam on the surface. A drain view, seed 1337 (the drain at cell -26,18 runs for the first 5.6 s after arrival):

```sh
tools/shot.sh pool-drain.png BACKROOMS_SEED=1337 BACKROOMS_LEVEL=2 \
    BACKROOMS_POS=-51,32.5,1.5708,-0.6 BACKROOMS_SHOTFRAME=60 BACKROOMS_CLEAN=1
```

## Verification

`make regression` checks stable floating at 30, 60 and 144 updates per second, diving, resurfacing, bottom bounds, leaving water, submerged risers, assisted climbs, full-height wall collision, entity suppression and sanity recovery. It also captures surface and underwater views, and finds and captures a submerged staircase and a flooded tunnel (`pool-stairs.png`, `pool-tunnel.png`), failing if any room type is missing, any window exists, or the level stops being mostly water.

`tools/sweep.sh` checks all six levels and the menu for shader errors and exposure. Inspect its images plus a separate pool-hall capture and flashlight capture.

Generator sample: Level 2, seeds 1337, 7 and 99, visit 1, 129 × 129 cells each: 100% reachable, no disconnected pockets, no collision-buffer overflows (worst 12 of 48 boxes), about 64% of cells water.

```sh
tools/shot.sh pool-hall.png BACKROOMS_SEED=1337 BACKROOMS_LEVEL=2 \
    BACKROOMS_POS=65,69,0.8 BACKROOMS_CLEAN=1 BACKROOMS_TIME=4 BACKROOMS_SHOTFRAME=150
```

## The lurker

`Sim::updateLurker` (shared/sim/lurker.cpp) runs the thing in the deep water;
port/draw.cpp draws it and port/hud.cpp prints its lines, so both builds have
it. Deep is a pool cell whose floor is at `LURK_DEEP` (-1.5 m) or lower. It
wakes after `LURK_WAKE` (5 s) of swimming, in a deep cell 9-15 m off that a
flood through deep water from the player's cell reaches, and moves along that
flood (`LURK_ROUTE`, 16 cells either side) at `LURK_SPEED` (2.1 m/s). To see
it, stand in a deep pool and press F3 then E (or `BACKROOMS_SPAWN=1`):

```sh
tools/shot.sh lurker.png BACKROOMS_SEED=1337 BACKROOMS_LEVEL=2 \
    BACKROOMS_POS=7,39,-0.65,-0.15 BACKROOMS_SPAWN=1 BACKROOMS_SHOTFRAME=240
```
