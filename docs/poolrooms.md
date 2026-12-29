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
- **galleries**: dry halls with two rows of tiled wall around a small deep pool;
- **stepping stones**: dry tiled platforms standing in deep water;
- **private baths**: small tiled rooms, each with its own deep tub.

A dry walkway runs round every chunk, so the pieces always connect, and openings are plain gaps in the tile rather than door frames. The arrival landing is dry. No hunter or whispers spawn here, sanity slowly recovers, and there are no blackouts.

In deep water, hold jump to rise and float, and let go to sink, which is how you
dive. Sprint swims faster. You can climb out onto shelves from the surface, but
not through their sides from below. You have 18 seconds of breath, which refills
in 3 at the surface. After that you lose about a quarter of your health a second.
Doubloons and almond water lie on the deepest floors, so diving is worth the
risk.

About one deep cell in 40 has a drain. It runs for 8 of every 18 seconds and
pulls in swimmers within 3.5 m. Inside about 1.5 m you can't stay at the surface.
You hear a clunk as it starts, and see a ring of foam above it. To look at one:

```sh
tools/shot.sh pool-drain.png BACKROOMS_SEED=1337 BACKROOMS_LEVEL=2 \
    BACKROOMS_POS=-51,32.5,1.5708,-0.6 BACKROOMS_SHOTFRAME=60 BACKROOMS_CLEAN=1
```

## Checking changes

`make regression` tests swimming, diving, climbing out and drowning at several
frame rates. It also fails if a room type is missing, a window appears, or the
level stops being mostly water. `tools/sweep.sh` checks for shader errors and bad
exposure. Look at an open hall as well, since that's where too much light shows
first:

```sh
tools/shot.sh pool-hall.png BACKROOMS_SEED=1337 BACKROOMS_LEVEL=2 \
    BACKROOMS_POS=65,69,0.8 BACKROOMS_CLEAN=1 BACKROOMS_TIME=4 BACKROOMS_SHOTFRAME=150
```

## The lurker

Something wakes in deep water once you've been swimming for 5 seconds. It appears
9 to 15 m away, always somewhere connected to you by deep water, and swims at
2.1 m/s. Its rules are in `shared/sim/lurker.cpp`. To see it, stand in a deep pool
and press F3 then E, or use `BACKROOMS_SPAWN=1`:

```sh
tools/shot.sh lurker.png BACKROOMS_SEED=1337 BACKROOMS_LEVEL=2 \
    BACKROOMS_POS=7,39,-0.65,-0.15 BACKROOMS_SPAWN=1 BACKROOMS_SHOTFRAME=240
```
