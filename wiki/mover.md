# Walking into a tree

Look straight down. The gold ring walks through an empty clearing. The
mint walker gets the same instructions, but there’s a tree in the way.
Can you make the walker slide past it without steering?

```demo
{
  "name": "mover", "title": "Overhead view of two walkers with and without a trunk collider",
  "controls": {
    "x": {"label": "Elapsed", "min": 0, "max": 2, "step": 0.01, "value": 1.1, "play": 5, "unit": " s"},
    "y": {"label": "Offset", "min": -1, "max": 1, "step": 0.05, "value": 0.3, "unit": " m"}
  }
}
```

Set **Offset** to zero and play from the start. Then try 0.3 m and
−0.3 m. The thin circle around the trunk marks where the walker’s centre
can just fit: 40 cm of tree plus 30 cm of person.

## A pill shape stands in for the walker

Imagine wrapping the walker in a vertical tube with round ends. This
**capsule** looks like a disc from above. Arms can swing without catching
on every branch. The bottom floats 45 cm above the feet so small obstacles
can pass underneath. A separate [ground probe](contact.md) sets the feet.

## Keep the part of a step that fits

At first contact, hold a sheet of glass flat against the trunk. Split
your next step into motion through the glass and motion along it. Lose
the first part and keep the second. Head on, there’s nothing left.
Off centre, even a little sideways motion takes you to a new spot where
the glass faces a slightly different way.

[Character::slide](../moppe/mov/character.cc#L174-L271) gathers these
planes, asks [Box3D](../third_party/box3d/src/mover.c) for a step that
fits, and sweeps the capsule along it to catch obstacles in between.
It can repeat four times in a single tick. [The clearing](../moppe/site/wiki/demos/mover.cc)
uses one real trunk collider and level ground. Unlike a pair of
[free bodies](sharedworld.md), the walker chooses a step and asks what’s
allowed. The tree never receives a push.
