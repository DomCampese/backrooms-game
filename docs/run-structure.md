# Run structure

This rework is finished. It made a run a single descent with an ending, and this
page explains the thinking behind it. [notes/gameplay.md](notes/gameplay.md)
covers how it works in the code.

| slice | what it did | PR |
|---|---|---|
| 1 | One descent through seven levels, a way on in each, and an end | #254 |
| 2 | The level clock: staying longer makes the hunter return sooner | #255 |
| 3 | ATMs sell supplies, and banking doubloons is gone | #258 |
| 4 | Dying leaves a pack for the next run to find | #260 |

## Why it changed

You used to win by collecting twelve doubloons and leaving through any exit.
The second level had enough of them to do that, so the other five were optional.
The levels looped for ever, and exits were so rare that most of a level was spent
walking with nothing to aim for.

## The design

- **Every level has an exit you can reach.** It's 40 to 60 cells of walking from
  where you arrive, and you can hear it. That makes each level a journey of a
  known size.
- **Leaving the last level wins.**
- **Doubloons are for surviving.** They buy supplies, favours and bets.
- **Pressure grows with time and depth**, so exploring is a choice with a cost.
- **Every resource should matter in more than one place.** Merge or cut one that
  doesn't. The bank went for this reason.
- **Little carries over between runs.** A pack holds what you were carrying when
  you died, and you have to walk back to it. Losing the next run too loses the
  pack.

These are still good tests for a new item or mechanic.

## Slice 2: the level clock

For the first 45 seconds on a level nothing changes. After that the hunter's
absences get shorter, faster on deeper levels, down to a quarter of their normal
length. That takes about 12 minutes on Level 0 and 3.5 on LEVEL FUN. The HUD
warns you twice along the way.

## Slice 4: the left pack

Each run has a new maze, so the pack can't lie exactly where you died. It's
placed at a similar distance into the level, never further than the exit.
