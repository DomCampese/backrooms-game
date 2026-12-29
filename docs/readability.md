# Writing code and prose here

Write for the next person who opens the file. They're a capable programmer, but
they haven't seen this part of the game and weren't there when you made your
decisions. If they can follow it on the first read, it's good.

## Prose

This covers comments, docs, commit messages, PR descriptions and messages to
Dom.

Write complete, ordinary sentences, the way you'd explain something out loud to
a colleague. Say what happens and why, and connect the ideas, so the reader
doesn't have to work out how one fact leads to the next. Being brief means
leaving out what the reader doesn't need. It doesn't mean dropping words from
the sentences you keep.

Start with the thing they most want to know. In a PR that's what changed for
the player; in a reply it's the answer to the question.

Be specific and plain. "The hunter hears you from 11 m when you walk" is more
useful than "walking is loud". Describe features and sounds as they are, and
save the atmosphere for the game itself.

Use names the reader knows. An identifier like `sus` is fine in a comment next
to the code, but in a message it needs a few words of explanation, or should be
left out. Give the measurements that support a decision and leave out the ones
that only show you were busy.

For example, this is accurate but hard to read:

> At a shut door between him and his waypoint he stops, knocks every
> `DOOR_KNOCK` s and opens it after `DOOR_OPEN_TIME` s. Without the stop, the
> router walked him into the leaf and collision held him there.

This says the same thing:

> When a shut door is in the hunter's way, he stops, knocks, and opens it after
> a few seconds. The stop matters: without it he walks into the door and gets
> stuck against it.

If a sentence sounds clever, or like an advert, or like a form being filled in,
rewrite it the way you'd say it.

## Code

- Choose names that say what a thing is, with units where that helps (`riseM`,
  `px`). Short names are fine where they're the local convention: `gi, gk` for
  a global cell, `i, kk` for a cell within a chunk, `cx, cz` for a chunk.
- Keep functions to one job. If a block needs a comment to say what it does,
  it probably wants to be a function with that name.
- Name the numbers that mean something, and define each one once.
- Prefer a table of per-level values to a chain of `if (level == ...)`.
- Remove code that's no longer used. Git remembers it.
- Leave formatting alone in code you aren't otherwise changing, so the diff
  shows only what matters.

## Comments

Comment when the code can't explain itself: a reason, a constraint, a
workaround, or a value that has to match one somewhere else. Mention what
breaks if that isn't obvious, as in "Must match `PANEL_HALF`, or the highlight
is the wrong size." A line or two is usually plenty, and longer history belongs
in the commit message.

## Commits and pull requests

Give the commit an imperative subject under 72 characters that names the area,
such as `world: split mesher out of the generator`. In the body, explain what
changed, why, and how you checked it.

A PR should let Dom decide whether to merge without reading the diff. Tell him
what a player will notice, why it's worth doing, anything that was removed or
now behaves differently, how you tested it, and what to try by hand.

If a change isn't supposed to alter behaviour, show that it doesn't.
[docs/notes/testing.md](notes/testing.md) lists ways to do that, cheapest
first.
