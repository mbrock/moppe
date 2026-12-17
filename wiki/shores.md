# Why breakers bend into a bay

Watch the two points of sand that stick out into the water. Press Play.
Which panel wets the points and the sheltered beach at the same instant?

```demo
{
  "name": "shores", "title": "Wave fronts moving up the screen on a straight clock and a coast-relative clock",
  "compare": {"Straight fronts": {"w": 0}, "Timed to shore": {"w": 1}},
  "controls": {
    "x": {"label": "Time", "min": 0, "max": 10.4, "step": 0.02, "value": 1.2, "unit": " s", "play": 10.4},
    "y": {"label": "Wave speed", "min": 1, "max": 4, "step": 0.1, "value": 2.4, "unit": " m/s"}
  }
}
```

## Give each pixel a clock

Suppose a crest is due at the beach in two seconds. Where should it be
now? Find all the places two seconds of travel from the beach. Draw
[foam](foam.md) there. A second later, draw it on the one-second line.

[`shore-cycle`](../moppe/renderer/shaders/world/terrain.lisp#L2215-L2217)
adds travel time to the game clock and takes a cosine. A crest returns
every 5.2 seconds. The [demo](../moppe/site/wiki/demos/shores.lisp)
uses a made-up beach and constant speed. On the left the clock counts
from the top edge. On the right it counts from the sand in each column.
Double the speed and the crests spread twice as far apart, yet they
still arrive every 5.2 seconds. Try stopping at 5.2.

## The coast in the game has no preferred direction

Counting up the screen would fail on the sides of an island. Instead
[Moppe starts at the whole coastline](../moppe/game/shore_surf.cc#L180-L291)
and works outward across the sea. Shallow cells take longer to cross:
speed grows with the square root of depth. The solver combines arrival
times from neighbouring directions so the grid doesn't stamp octagons
onto the sea. See Sethian's [fast marching method](https://doi.org/10.1073/pnas.93.4.1591).

The [water](../moppe/renderer/shaders/world/water.lisp#L764-L773) and
[wet ground](../moppe/renderer/shaders/world/terrain.lisp#L2818-L2840)
read the same clock. This little tilt and wash can follow the bay
without adding another [wave that lifts the boat](swell.md).
