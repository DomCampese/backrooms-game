# The levels

You visit them in this order, which isn't the order they're numbered in:

| place | level | constant | hunter |
|---|---|---|---|
| 1 | Level 0, Threshold | 0 | Pirate Clark |
| 2 | The Theater | `THEATER` (4) | a Smiler |
| 3 | Level 94, Motion | `MOTION` (6) | the Animation, at night |
| 4 | The Casino | `CASINO` (5) | a Smiler |
| 5 | Level 1, Habitable Zone | 1 | a Smiler |
| 6 | The Poolrooms | `POOLROOMS` (2) | none; the lurker, in deep water |
| 7 | LEVEL FUN | `LEVEL_FUN` (3) | the Partygoer |

`EXIT_NEXT` sets the order and `LEVEL_DEPTH` gives a level's place in it, so
compare depths when you mean "deeper". Saved records store the level number.
Renumbering levels means bumping `RECORDS_NUMBERING` and mapping the old
numbers, or an old save can point past the end of the table.

A level's rules are in `LEVEL_RULES` (`core/level_rules.h`), and its look is in
`LEVELS` (`port/levels.cpp`). If you change a floor's surface, change its
`footing` too, so footsteps still match.

## Level 0

Empty yellow rooms, following the wiki's Threshold article. Keep it nearly
unfurnished: cartons, fallen tiles and one landmark machine per district. The
cartons are most of the level's cover, so check `mapdump`'s hide-spot count
before thinning them out.

- Exits are glowing doors, visible from both sides, so players can recognise
  one from anywhere.
- About one chunk in `MANILA_RATE` has a Manila Room, a safe room with a
  chandelier and a note, never right next to the start. `applyLevel` has to
  clear `inManila` and `manilaNear`, or the room keeps restoring sanity on the
  next level.
- A migraine builds up under working lights and follows you to other levels on
  purpose. A new run clears it.
- Mantraps lie open on the carpet. One hurts you and holds your foot until you
  prise it open, and the noise carries. You can jump over them, set them off by
  crouching and pressing use, or trigger them with a tossed doubloon. Clark can
  be caught in them too. None are armed within 3 m of where you arrive.
- Ceiling tiles fall now and then. One creaks for 1.4 s first, which is enough
  to step aside, and the crash is a noise the hunter will check on.

## Level 1

A concrete garage, dimmer than Level 0, with twin-tube lights on a 12 m grid.
The tighter 8 m grid we tried cost 58% more frame time.

- Supply crates move during a blackout, while nobody can see. They aren't in
  the chunk mesh or the world's collision, so `updateCrates` handles bumping
  into them. The hunter walks through them.
- Lifts can be called. One takes 5 seconds, dings loudly when it arrives, and
  carries you to another lift 40 to 100 m away, which also shakes off the
  hunter.
- The wall texture has a damp line and pour joints at real heights, so it maps
  once from floor to ceiling and doesn't repeat every 3 m like the others.

## The Poolrooms

White tiled halls, mostly water, with no windows, no doors and no hunter. Water
is the danger. About a quarter of chunks are one grand hall, and the rest are
quartered into baths, flooded tunnels, stairs into deep water, galleries and
stepping stones. The outer row of cells is always a dry walkway, which is how
neighbouring chunks connect, so keep it in any new room type.

- **Breath** lasts 18 seconds and refills in 3. After that you drown, losing
  about a quarter of your health each second.
- **Loot on the deep floors** is the reason to dive, and can't be reached from
  the surface.
- **Drains** in deep pools run for 8 of every 18 seconds and pull you down and
  in. `updateDrains` runs before movement so the pull applies on that tick.
- **The lurker** lives in deep water; see [hunters.md](hunters.md).

## LEVEL FUN

A children's party that has gone on too long, and the last level: its exits end
the run.

- The music stops now and then. Stand still until it starts again, because
  moving calls the Partygoer. Even walking crouched counts. While it plays, it
  covers some of the noise of your footsteps.
- Presents beside the party tables hold supplies, except about one in six,
  which is a jack-in-the-box and brings the Partygoer.
- The floor is a play rug and the tune is our own, written as notes in
  `tools/compose-fun.py`.

## The theater

Three chunks in four are a single auditorium. The others are lobbies, with
snack machines, a counter and the exits.

- The floor drops 3 m from back to front, while the ceiling stays level. The
  outer walls are protected, because a door at the front would open 3 m above
  the floor.
- Only the auditorium nearest you is dark and lit by its film, since the shader
  has one lamp and one mask to spare. The others are seen only through doors.
- `filmShot` picks each 3.4 second shot, and both the picture and the rules use
  it. Loud scenes cover your footsteps and quiet ones make them carry.
- In a dark scene the audience turns round. If you're standing up, they shush
  you, and that's loud enough to bring the hunter.
- Backstage always has a tape, and sometimes doubloons.
- Seats are plain boxes. An auditorium has about a hundred rows, and one mesh
  can't hold more than 65,536 vertices.

## The casino

Every chunk is one gaming floor of slot machines and card tables. The bright
lights keep the Smiler away, so ceiling cameras watch the lit floor. If one
sees you for 1.6 seconds, it cuts the power for 20 seconds and calls the
hunter. You can shoot them.

- Slots, blackjack, three card poker and roulette cost a doubloon or two and
  pay back slightly less than they take on average. A jackpot is loud and calls
  the hunter.
- `World::tableGame` decides which game a table has, so the drawing and the
  rules agree.
- Cigarettes are the casino's special find. They steady your sanity, but a lit
  one gives you away in the dark and sometimes makes you cough. The last one in
  the pack lets you survive a hit.
- Slot machines are built from plain boxes to stay within the vertex limit. Up
  to 120 fit in a chunk.

## Level 94

Grass hills under an open sky, with pastel houses on the hilltops. Days are
calm. At night the Animation hunts, and keeps coming back.

- The day is 120 s of light, 12 of dusk, 100 of night and 12 of dawn. You arrive
  50 seconds into a day.
- The hills are a smooth function of position (`motionHeight`), so chunks agree
  at their edges. The rounded height stored per cell is only for pathfinding.
- A house hides you completely, but not for ever. The Animation waits outside,
  rattles the windows after 12 seconds, and breaks in after 20. The house is
  mended at dawn.
- A bed sleeps you through to morning if nothing is hunting nearby. Trucks give
  one free can of almond water each per visit.
- Some houses have an upstairs, built on Level 0's stair system. Keep `storeyH`
  above `wallH`: the 0.3 m between them is the slab, and without it the ceiling
  flickers against the floor above. The floor changes only on the stairs, so
  jumping off a cabinet doesn't move you.
- There are no lights, so darkness comes from `blackoutCur` following the time
  of day.

## Arriving somewhere

After the first level of a run, a level may be in an unusual state when you
arrive: the power is out, something followed you in, night is about to fall, or
the lurker is awake. About 40% of arrivals are normal. It's a hash of the seed,
level and visit (`Sim::rollArrival`), and the HUD tells you what's going on.
