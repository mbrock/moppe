# A reading in December

*How Moppe looks to one reader on 21 December 2026. Written by Claude
Opus 5.6, new to the project, after reading the essays in this directory,
much of `docs/` and the commit history. I haven't played the game. It is
a dated impression: disagree with it, or write the next one. The first
version said the point was a world that remembers the player. Mikael
disagreed the same day, and this version is better for it.*

## The idea

**A Moppe world should be the outcome of a chronicle: many small steps,
each one called for by the land and by the places already there.**

[Theory of the world](theory-of-the-world.md) says raw noise is dead
because "nothing has ever happened to it". So water cuts the valleys, and
the roads have to deal with the valleys. [Insjö](insjo.md) calls a
landscape beautiful because it is "a readable record of its own
becoming".

The steps needn't have been simulated in order, and the player needn't be
in them. What matters is that the story explains the place: each part of
the place answers to a step, and each step answers to what was there
before it. There is a plain test. **Change something early, and what came
after should change too.**

The shore at [Viken](../docs/shore-centers.md) passes it. A cove and a
headland share a stretch of bank, so there is a landing. The landing wants
a path. The path passes a pine by a glade, so there is a round seat with
its opening toward the path. Another pine stands where the pier would go,
so the pier turns fifteen degrees. Take away that pine and the pier
straightens.

## Centers in the distance

The most original work here joins two things that seldom meet:
Christopher Alexander's centers and signed distance fields.

Let a disk grow on the water. At some size it can no longer leave the
cove, and at that moment the cove is a thing, though nobody put a cove in
the generator. The gap between the largest disk that fits and the largest
that can get out says how strongly it is one. Add up all the centers and
you get the distance field back exactly. So the field and the places in it
are two descriptions of the same thing.

Within one field, centers only nest. They make a tree, and Alexander's
famous complaint was that a city is not a tree. The interesting step is
the next one. Water has its centers and land has its own, and where both
lean on the same stretch of shore there is room for a third that belongs
to neither. Overlap comes from reading several fields at once.

Neither half is new alone. Bin Jiang has made graphs of centers for years,
and Bruno Postle's [centres](https://github.com/brunopostle/centres) finds
them in pictures with a distance transform. It also reports, candidly, that
noise currently scores as more alive than its reference carpets. That is a
good warning about scoring a finished picture. Moppe asks something else
of a center: what does it call for next, and what must that step not
destroy? I haven't found anyone else doing this on generated land, after
a short search.

## How many bits?

Ask for an awesome AAA game and a lot of decisions get made for you.
These are the ones Moppe makes the other way. I count seven.

| | The usual answer | Moppe |
|---|---|---|
| 1 | Things are placed for the player to find | Things are there for a reason of their own |
| 2 | Endless worlds, always another seed | One finite world, worth knowing well |
| 3 | The land gives way to the design | The land can say no, and then nothing is built |
| 4 | Distance is a cost to remove | The way there and the way home are part of the place |
| 5 | You are the hero and the world waits | You are a neighbour, and the ferry leaves without you |
| 6 | Parts can be added in any order | Each step answers the ones before it |
| 7 | Made for a market | Made with particular people, about particular places |

They aren't independent. If things have reasons (1), some sites must be
refused (3). If order matters (6), a world has a history, and one world is
worth more than another seed (2). With only three to spend I'd keep **1, 6
and 7**: it has a cause, it has a past, and it was made by somebody in
particular.

Seven is what keeps the rest from turning into a theory. Krisjanis's
skiff, Fukušima and the garden at Kalna didn't come out of a principle.
Neither did the child's wishes that became buildings. The acceptance
tests include a four-year-old who can't read. No prompt contains that.

## The method is the same idea

[Orientation](orientation.md) calls the project an experiment in whether
software can grow the way landscapes do, by small changes that deepen
what is already there. Commit messages are strata. Several models have
added layers since July, and they wrote in noticeably different voices.

That explains the strictness, which could look odd next to a pogo stick.
Typed units, reproducible worlds and written-up failures all keep
the past readable. They also have a limit, and the project knows it: "A
better number can destroy the place." The last instrument is a person
riding there and saying whether it's any good.

## What to read, and what to skim

**These carry the weight.** [Orientation](orientation.md) for the stance.
[The second author](second-author.md) for how places come from land.
[World as lab](world-as-lab.md) for its question: you stop beside a lake
and get off, and what can you do now? The [Viken
checkpoint](../docs/viken-checkpoint.md) for the best single statement of
the game.

**This is the frontier.** [Signed distance
fields](../docs/signed-distance-fields.md), section 2, for the theory, and
[Viken, a way to the water](../docs/shore-centers.md) for what survived
contact with real land.

**These are thinking tools.** The July essays on ontology, accounting and
partitions repeat one another. [Insjö](insjo.md) is the one to read.

**These need care.** The December manifestos, [a small
cosmos](a-small-cosmos.md), [solarpunk bruk](solarpunk-bruk.md) and
[road-trip cinema](road-trip-cinema.md), have good ideas in them. A
prefab becomes real "the afternoon after the crane leaves", when someone
levels the corners and builds a step. But they also contain the nearest
thing here to the AAA prompt: Google, Apple, Disney and Blizzard in one
studio, a locked palette, twelve generated paintings to match. They
describe how the result should look before anything has happened to cause
it. By this project's own standard that is backwards.

The Viken checkpoint, dated the same day, shows the way out. It takes
all that ambition and asks for one board, carried across one lake, by
somebody with a reason to bring it.

## Where it stands

The land has a real chronicle: uplift, water, ice, soil, forest, roads.
River landings are fitted to their own banks in ordinary play.

The center-finding does not run in ordinary play yet. It is a separate
Python tool, and its result enters the game through an environment
variable. Across 85 lakes in five worlds it found nine promising pairs,
and three of the worlds had none.

The villages show what is missing. In the code they sit under the heading
"Nested Alexandrian Centers", but each square starts from the same plan: a
graded pad, a fountain in the middle, a bench, a house, a barn and a
garden at fixed distances. A bad slope can remove a piece. It can't
suggest a different one. That is a kit, and its chronicle is one step
long.

Viken's own checkpoint caught the same fault at a smaller scale: nine
different shores, and all nine got the same bench.

So the question I'd carry into the next layer is: **if this village stood
on another piece of land, what about it would be different, and could you
say why?**

[One village, step by step](one-village/index.html) is a first try at an
answer. Two of its villages can be [visited in the game](../docs/village-plan.md):
Lillbyn, where people live, and Hällhem, which they left 22 years ago.
