# The player, items and a run

## A run

A run is one trip down through all seven levels. Walking through an exit takes
you deeper, and an exit on the last level gets you out.
[run-structure.md](../run-structure.md) has the design.

- **Every level has a way on.** Random exits are rare, so when you arrive, a
  search places one 40 to 60 cells of walking away (`wayon.cpp`), in a
  different district where there are districts. It's spread over a few dozen
  ticks to avoid a hitch.
- **You can hear exits.** A quiet tone, panned towards the nearest one, gets
  louder as you approach. The way on can be heard from up to 200 m.
- **Time on a level raises the pressure.** The hunter comes back sooner the
  longer you stay and the deeper you are.
- **Dying leaves a pack** on that level holding your doubloons, water, tapes,
  keys and revolver. The next run can collect it, and only the latest pack is
  kept.

`beginDescent` resets everything belonging to a run, and `dieRun` calls it.
Anything meant to survive a death, such as the death count, must stay out of
that reset.

## Health, sanity and movement

- Health returns after a while without being hurt. There's no bar; the screen
  edges turn red.
- Below 0.85 health you bleed, and a searching hunter follows the drops. Almond
  water stops it.
- Sprinting has no limit at the moment, because `SPRINT_DRAIN` is zero. The
  stamina code still works, so setting it to 1 divided by a number of seconds
  turns the limit back on. After a long sprint you pant, and the hunter hears.
- Squeezing narrows you to fit through gaps. When you let go, you stay narrow
  until there's room, or you'd be pushed through a wall.
- In water, holding jump rises and floats, and letting go sinks. Crouch does
  nothing there.
- Head bob and footsteps share one counter, `bobPhase`, and each whole number is
  a footfall. It wraps at 4096, which has to stay even or the hands jump.

## Hiding and light

Crouch still beside cover and you're hidden. Holding jump holds your breath for
up to 7 seconds, so a searching hunter can't find you. Run out and you gasp. The
limit has to stay below the 10 seconds he searches for, or one breath would beat
every search.

So timing is the skill, and the HUD has to teach it. It asks you to hold your
breath only once he's within `HOLD_CUE` (4 m). When it asked as soon as a hunter
was out, players who did as they were told ran out of air beside him and were
caught as often as those who never held their breath.

In shadow, a chasing hunter sees you only from close by, unless your flashlight
or a cigarette is lit. The flashlight also cuts out as the hunter gets near, as
a warning.

## Doors

The use key shuts and opens them. Holding it braces a door against the hunter,
at a quarter of your stamina per shove. Crouching with a key locks it, which he
can't get through, and unlocking it gives the key back. Doors block sight and
light, and they make noise.

A door you locked and one you found locked are different things. The second is
part of the maze, and a key opens it for good.

## Fixtures on the walls

| fixture | where | what it does |
|---|---|---|
| phone | Levels 0, 1 | answer it for directions to the exit; after the first call, one in three is the hunter |
| breaker panel | levels with blackouts | cut the power for 30 s, or restore it |
| light switch | Levels 0, 1, LEVEL FUN, theater, casino | turn a room's lights off or on |
| ATM | everywhere | sells one kind of supply for doubloons |
| vent | Levels 0, 1 | crouch and use it to crawl to another one nearby, out of reach |
| note | everywhere | explains one of the level's rules |

A blackout from a breaker is an ordinary blackout, so everything that reacts to
the dark works with it. Afterwards the breaker can't be used to cut the power
for 40 seconds.

Notes are how players learn the rules, so if you change a rule, change its note
in `notes.cpp`.

One key does all of this, and `useWhatIsNear` decides what it means when
several things are in reach. It takes the first match, so where you add a check
matters. Things you have to aim at or crouch for come before doors.

## Items

You start empty-handed. The revolver is a rare find on any floor. Six rounds,
quick to fire, loud enough to bring the hunter. Bullets test one path against
walls, creatures and lights together and hit whatever is nearest, so a round
can't hit two things. Aiming and reloading can't overlap.

- **Doubloons** buy things and, tossed with empty hands, lure whatever hears
  them land.
- **Empty cans** can be stood on the floor as an alarm. You hear it when the
  hunter knocks one over. Walk into your own and it's a noise he hears.
- **Flares** scare off hunters and light the room.
- **The tape deck** plays tapes and can be left running as a lure.
- **Ceiling lights** can be shot out for good, which makes shadow but leaves
  glass on the floor. Glass is loud to walk on unless you crouch.

Placed items come from a hash of the cell, so found ones stay in `pickupAt` and
are skipped when drawn or collected. Removing them would change what else can
appear there, such as a Level 1 crate.

Chalk marks last for the whole run on each level, because people use them to
find their way back. Two marks per level aren't yours, and they're laid on the
first tick after arriving, once the player is in position.

## Adding a rule

- Reset a system's per-level state by noticing that `levelEntries` has changed.
  `applyLevel` runs before the player has been moved, so positions there still
  belong to the previous level.
- Player input reaches the rules only through `InputFrame`, and time only
  through the arguments to `Sim::step`. That's what makes replays work.
- The order of updates in `Sim::step` matters: whatever calls the hunter runs
  before him, and whatever pulls the player runs before movement.
- `shared/sim` can't include anything beyond core and the standard library.
  Colours are stored as an index, and the renderer looks them up.
