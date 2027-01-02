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
| 4 | **Searching where you could be.** When he loses you, he works out where you could have got to and checks the likeliest places. | done |
| 5 | **Hunter profiles.** Each hunter's speeds, senses and rules move into one table, replacing level checks scattered through the code. | done |
| 6 | **Memory.** He remembers where he found and lost you on this visit, and checks there first next time. | next |

## What was wrong

- He went from strolling to a full chase in one tick, so there was no tense
  moment in between.
- Sight rules were written out three times, with small differences.
- He could hear only the loudest noise on the level, so a phone ringing across
  the map stopped him hearing a coin land at his feet.
- When he lost you, he checked nearby hiding places and then random spots. He
  never considered which way you were running.
- All four hunters share the same speeds and senses, with special cases spread
  through the code.
- He forgets everything between encounters.

All but the last are fixed.

## Notes for the remaining slices

**Slice 4, what we learned.** Running or walking straight on used to be the
safest way to lose him, and now sneaking off to the side is about as safe as
walking on. Waiting on the corner still nearly always fails, as it did before.
Hiding works if you hold your breath only when he's close. Our first scripted
player held it too early, which made hiding look hopeless.

**Slice 5, what we learned.** Changing speeds and distances alone hardly changed
how a chase should be played. What did was giving each hunter one clear strength
and one weakness: the Smiler hears but barely sees in the dark, the Partygoer
sees but barely hears, and the Animation is slow but keeps following. Clark is
unchanged, because he's the first one you meet. To see the difference, the test
player has to behave like someone who knows the trick. Ours first sprinted
whenever the Smiler came into view, which hid the effect completely.

**Slice 6.** Keep it small: a few remembered places per visit is enough. Hiding
in the same spot twice should get riskier, and the player should be able to work
out why.

If one of these turns out not to make the game better when you try it, change it
or drop it, and record that here.
