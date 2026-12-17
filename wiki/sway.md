# How a spruce bends in the wind

Press **Play** and follow the tip against the dotted line. Now look at
the lowest pair of branches. Can they move left while the top goes right?

```demo
{
  "name": "sway", "title": "Horizontal movement of a twelve-metre spruce",
  "compare": {"Bend alone": {"w": 0}, "Bend and flutter": {"w": 1}},
  "controls": {
    "x": {"label": "Time", "min": 0, "max": 10, "step": 0.01, "value": 2.45, "unit": " s", "play": 10},
    "y": {"label": "Distance", "min": 0, "max": 100, "value": 30, "unit": " m"},
    "z": {"label": "Magnify motion", "min": 1, "max": 24, "value": 20, "unit": "×"}
  }
}
```

At **1×**, a twelve-metre tree hardly seems to move. The main gust moves
its tip sideways by only a few centimetres. The [drawing](../moppe/site/wiki/demos/sway.lisp)
magnifies that displacement while keeping the tree itself the same size.
It samples the game’s [wind-offset](../moppe/renderer/shaders/world/forest.lisp#L666-L679)
up the centre line, giving the outer branches more flutter. The game
samples all three coordinates at each vertex and reads flutter from the mesh.

## How do you nail down the roots?

Imagine adding the same sine wave to every vertex’s x coordinate. The
whole tree slides back and forth. Multiply by height above the ground
and the foot stays put, but the trunk still looks like a straight pole
pivoting at its base.

Moppe divides the height up the trunk by the tree’s full height, then
**squares** that fraction. Halfway up, the gust gets a quarter of its
strength. A quarter of the way up, it gets just a sixteenth. The tip
pulls ahead of the middle and the trunk curves.

## Why the tips can disagree

The gust adds two waves. Where each wave starts in its cycle depends on
the vertex’s position across the map. Neighbours feel almost the same
gust. Farther down the road the same wave arrives at a different time.

On the right, a faster wave shakes the boughs. The fastest one also
reads height: move up about 1.65 m and it advances half a cycle. Two
layers can flick in opposite directions even as the whole crown leans.
[Habel’s survey](https://www.cg.tuwien.ac.at/research/publications/2010/Habel_RAV_2010/)
puts this shortcut alongside methods that model how branches flex.

Pause mid-gust and drag **Distance** from 60 to 82 m. Both trees settle.
The [vertex shader](../moppe/renderer/shaders/world/forest.lisp#L752-L770)
works out the bend twice, with the current and previous camera positions
and times. That tells the renderer where the same twig was last frame,
even when riding away changes how much it bends.

Next: [Why finish settling at 82 metres?](treelod.md)
