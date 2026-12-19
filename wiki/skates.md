# Why a fast skater turns wide

Both skaters hold the same steering input for one second without pushing.
Gold starts at 5 m/s, mint at 10 m/s. Which one can turn through a right
angle before the second runs out?

```demo
{
  "name": "skates", "title": "Change in direction of travel for a slow and a fast skater",
  "controls": {
    "x": {"label": "Elapsed", "min": 0, "max": 1, "step": 0.01, "value": 0.85, "play": 4, "unit": " s"},
    "y": {"label": "Steering", "min": 0, "max": 1, "step": 0.05, "value": 1}
  }
}
```

Read the graph as a compass unwinding. The bottom means straight ahead,
halfway up means **90°** and the top means a complete about-face. Try
half steering. The graph measures where the blades carry you, even if
you’ve already turned your head to look further round the bend.

## The edge only gets so much grip

Imagine trying to turn a moving shopping trolley with a shove from the
side. If it’s crawling, you can send it down the next aisle. If it’s
racing along, the same shove barely changes its direction. An ice skate
gets its sideways shove by digging an edge into the ice.

[The skate code](../moppe/shared/walker.cc#L466-L515) allows 10.4 m/s² of
sideways acceleration. Divide that by speed to get the fastest change
of direction in radians per second. Double the speed and you get half
the turn rate while covering twice the distance. At steady speed that
takes **four times the radius**. See [centripetal acceleration](https://openstax.org/books/university-physics-volume-1/pages/4-4-uniform-circular-motion).

[The rink](../moppe/site/wiki/demos/skates.cc) is perfectly flat, but the
skaters slow down as they carve. The edge also takes time to load. Look
at the slight bend near the start. [Skis](skis.md) use the same idea
with a different grip limit and a hill to supply speed.
