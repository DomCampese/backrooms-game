# Making the hunter smarter

This is the plan for reworking how each level's hunter senses the player and
decides what to do. The aim is a hunter who seems to be thinking: one you can
mislead, hide from and learn to predict, and who does more than walk at you.
[notes/hunters.md](notes/hunters.md) describes how he behaves today.

It's split into slices, one PR each, and the game should be playable after every
one.

| slice | what it does | status |
|---|---|---|
| 1 | **Hearing.** He reacts to whichever noise is loudest from where he's standing. | done (#275) |
| 2 | **One set of senses.** What he can see and hear is worked out once a tick, and every state reads it. | done (#281) |
| 3 | **Suspicion.** Glimpses and noises build up before a chase, and a noise sends him to look. | done (#283) |
| 4 | **Searching where you could be.** When he loses you, he works out where you could have got to and checks the likeliest places. | next |
| 5 | **Hunter profiles.** Each hunter's speeds, senses and rules move into one table, replacing level checks scattered through the code. | |
| 6 | **Memory.** He remembers where he found and lost you on this visit, and checks there first next time. | |

## What was wrong

- He went from strolling to a full chase in one tick, so there was no tense
  moment in between.
- Sight rules were written out three times, with small differences.
- He could hear only the loudest noise on the level, so a phone ringing across
  the map stopped him hearing a coin land at his feet.
- When he loses you, he checks nearby hiding places and then random spots. He
  never considers which way you were running.
- All four hunters share the same speeds and senses, with special cases spread
  through the code.
- He forgets everything between encounters.

The first three are fixed.

## Notes for the remaining slices

**Slice 4.** When contact is lost, search outward from the last place he saw or
heard you, at the player's speed, to find the cells you could have reached. He
should check the ones he can't already see, starting with those in the direction
you were heading. For the player, running straight on should become a bad idea,
and doubling back a good one. Test it by playing out many escapes on `main` and
on the branch, and comparing how often he finds a player who keeps going with
one who turns back. He still has to be escapable, so watch how long searches
last and how often they end in a catch.

**Slice 5.** This is mostly tidying, but it should end with hunters who feel
different to play against. Give them different speeds or senses once the table
exists, and don't stop at moving the numbers.

**Slice 6.** Keep it small: a few remembered places per visit is enough. Hiding
in the same spot twice should get riskier, and the player should be able to work
out why.

If one of these turns out not to make the game better when you try it, change it
or drop it, and record that here.
