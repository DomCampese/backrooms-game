# Hunters and other creatures

Each level has one hunter, an `Entity`. They share the behaviour in
`shared/sim/hunters.cpp`, and what sets each apart (speed, sight, hearing, how he
searches) is a row in `hunter_profile.h`. The plan for improving it is
[hunter-ai.md](../hunter-ai.md). Getting caught costs 0.6 of your health, so one
hit is survivable and two in a row aren't.

## How a hunt goes

**Stalking.** He follows at a slow walk while you aren't looking and stands
still while you are. You can outpace him, so if you keep moving he may run
round and wait ahead of you (`ambush.cpp`). If he goes unseen for 35 seconds,
he leaves.

**Getting suspicious.** Your stare and your noise fill a meter
(`Entity::sus`). A third of the way up he grunts and the HUD warns you, and when
it's full he chases. Being within 4 m in his view, or 3 m at all, starts the
chase immediately. A noise that isn't yours makes him go and look at it.
Looking is a flag on the stalk, not a separate state, so code that checks the
state didn't have to change.

**Chasing.** He goes where he last saw or heard you. In the dark he sees only
9 m, where normally it's 30. Those are Clark's numbers, here and below.

**Searching.** Once he loses you, he goes to that spot, hurrying if it's far
off. He stops there for two seconds, looking the way you were heading, then runs
that way and slows down to look. He keeps track of the places you could have
walked to and ticks them off as he sees them (`search.cpp`). Blood leads him on,
nearby cover is worth a detour, and he gives up after 10 seconds. He can't see
behind him while he searches. He can find you in hiding from 2.6 m away unless
you're holding your breath.

## Things to know when changing it

- **Ask the profile, not the level.** Anything that depends on which hunter it is
  reads `hunter()`. Give each one a weakness the player can use, and say it in
  `noticed`, the line the HUD shows when he becomes suspicious.
- **Use `sense`.** `senseHunter` works out what he can see and hear once per
  tick, and everything reads that. New rules about being seen go in there, so
  the states can't disagree. If you move him and then read it, call
  `senseNow()`; if you change `hidden`, call `senseHunter()` again.
- **Add a noise in `gatherNoises`.** One line gives its position and how far it
  carries. He reacts to whichever is loudest from where he's standing, so a
  coin landing beside him beats a phone across the room. `loudestNoise` remains
  only for the regression tests.
- **The start of a search decides most of them.** Making him run to the spot
  where he lost you, or skipping the pause there, makes sneaking away much
  harder. Changing how he scores places to look hardly matters. If you tune it,
  play out chases with several kinds of player and compare them, because a
  change that catches runners usually catches careful players too.
- **Every start of a chase calls `hunterNotice`** with a position, or he
  searches wherever the previous chase ended. `callHunter` does this for you,
  spawning him first if necessary, and it's what whistles, jackpots and alarms
  use.
- **When an encounter sends him away, set his return with `hunterGap`.** That
  shortens the wait the longer the player has been on the level, so lingering
  gets more dangerous. It has no effect for the first 45 seconds.
- **His footsteps come from the distance he covers**, so they always match the
  animation and he's silent when stuck. Their variation draws from `grng`,
  which means any change to how he moves can change later events in a trace.
- **He opens doors.** If one is shut in his way he knocks, then opens it after a
  moment. If the player holds it, he shoves and may give up.
- A flare within 6 m drives any hunter off.

On the last level he waits by the way out. A noise will draw him away from it.

## The four hunters

**Pirate Clark** (Level 0) carries a lantern, so you often see its light come
round a corner before he does. Standing in it also means you aren't in shadow.
In a long chase he stops, aims for a second and fires a flintlock. Breaking his
line of sight, or sprinting when he's more than 9 m away, saves you.

**The Smiler** (Level 1, the theater, the casino) hunts by ear. It hears
everything but the quietest noises from 1.4 times as far, and sees only 4 m into
the dark. When it loses you it stands and listens for five seconds, so creep
away. That also makes it the easiest to lure with a noise. It won't step into light. If the
lights come on around him, he leaves. He knows about light switches and will
turn one off to reach you. Blackouts, broken lights and switches all go through
`lightAt`, so anything new that affects light should too. The flashlight doesn't
hold him back. The usual dimming of lights around a hunter is off for him, or
nothing would stay lit.

**The Partygoer** (LEVEL FUN) hunts by eye. It's the fastest, sees 40 m, or 16 m
in the dark, and hears only half as far as Clark. Get round a corner and keep
going: it gives up after six seconds. Creeping is too slow. It comes when you move while the music is stopped, or
open the wrong present.

**The Animation** (Level 94) is slower than your walk, but for 12 seconds after
you leave its sight it still knows where you are, unless you hide or get inside a
house. It sleeps by day. It moves smoothly in the rules but
is drawn at six poses a second, for a stop-motion look.

## Other creatures

**The Usher** (theater) never attacks. He walks the aisles with a torch, and if
the beam holds you he whistles for the Smiler. Hiding beats the beam, crouching
halves its reach, two shots put him down for a while, and a doubloon makes him
look away for a minute.

**Clark's parrot** (Level 0) flies around looking for you. If it watches you for
1.2 seconds it calls Clark and follows you, squawking. Shoot it, get out of its
sight, or distract it with a doubloon.

**The lurker** (Poolrooms) wakes after you've swum for 5 seconds and heads for
you through deep water, which it never leaves. If it grabs you, tap jump to kick
free. It only chases along connected deep water, so it can always reach you
once it's awake.

**Moths** gather under some lights on the Smiler's levels. Move slowly and keep
the flashlight off them. If disturbed they bite a little and make noise, so
outrun them, shut a door, or throw a flare.

**The Mannequin** moves only when you aren't looking at it. It has its own sound
channel, because sharing one would leave another sound with its position.
Changing floors ends the encounter, so its position mustn't be shifted with
everything else in `changeStorey`.

**Phantoms** appear at the edge of your view when your sanity is low and the
hunter is away. They're only pictures; nothing can hear, touch or be caught by
one.

Each creature has its own random stream where it needs one, reseeded on arrival
at a level.
