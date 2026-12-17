# Can the frame make it in time?

Imagine riding towards a hill while the game prepares the map beyond it.
The **gold** blocks are map tiles. **Blue** updates the rider’s pose and
**mint** draws the picture. Can you get all three mint blocks to the left
of the red deadline without dropping a single tile?

```demo
{
  "name": "deck", "title": "One CPU lane shared by map tiles, pose updates and drawing",
  "controls": {
    "x": {"label": "Elapsed", "min": 0, "max": 16, "value": 16, "unit": " ms", "play": 6},
    "y": {"label": "Tiles per turn", "min": 1, "max": 10, "value": 2},
    "z": {"label": "Deadline", "min": 6, "max": 16, "value": 13, "unit": " ms"},
    "w": {"label": "Draw needs tiles", "value": false}
  }
}
```

Press **Play**. Read left to right as the white line moves. Each column
costs one imaginary millisecond. The rows separate kinds of work so you
can see the switches. Only one block runs at a time. The [experiment](../moppe/site/wiki/demos/deck.cc)
uses NXT, the part of Moppe that gives tasks their turns. The jobs and
their costs are invented, so the timing doesn’t depend on your browser.

## Who gives up the processor?

Set **Tiles per turn** to 10. The picture can’t even start until all ten
tiles finish. A task in NXT is a function that can put a bookmark in its
work and give someone else a turn. That’s what *cooperative* means:
the function has to volunteer. Here’s the bookmark in the tile loop:

```cpp
co_await nxtrt::yield ();
```

The [deck](../nxt/src/nxtrt/deck.hpp#L227-L263) keeps a queue of tasks
ready to run. One round gives each task already in the queue a turn.
Yielding puts the task at the back for the next round. The tile job starts
first, so at **1** you get gold, blue, gold, blue. After three blue blocks
the same picture task switches to mint.

The picture now finishes at **12 ms**: six turns for tiles and six for
the picture. Four more tiles still fit by 16 ms. You changed *when* the
picture was ready without making the work any cheaper. A display refreshing
60 times a second gives you about 16.7 ms between refreshes. A game might
reserve some of that for the GPU, hence the earlier CPU deadline here.
Move the deadline and watch what stays put. The deck never sees the line.

## Which work can wait?

Leave the batch at one and check **Draw needs tiles**. Imagine reaching the
crest: the next picture must show the far side. The blue blocks still run
early, but the mint ones all move to the end.

That checkbox adds one arrow to a **dependency graph**. An arrow means
“must finish before.” We already had *pose → draw*. Now we also have
*tiles → draw*. Pose and tiles can take turns in any order, but drawing
needs both results. With one processor, all 16 blocks now have to fit
before the deadline. No choice of batch size can do that in 13 ms.

The extra arrow is an [inbox](../nxt/src/nxtrt/inbox.hpp). The picture
task asks for a message. If it hasn’t arrived, that task leaves the ready
queue until the tile job sends it. Yielding would just put the task back
in line to ask again.

Moppe has a similar constraint [between frames](../moppe/renderer/core/frames.cc#L167-L181):
before reusing a slot for drawing commands, the CPU needs the GPU to finish
with its previous contents. Finishing *another* slot won’t do. Moppe gives
each slot its own rule that can say no. Next, [try making rules disagree](elections.md),
or follow a task through the [NXT runtime tour](../nxt/docs/rt-overview.md).
