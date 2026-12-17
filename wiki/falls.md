# Why a waterfall stretches

Imagine dipping a brush of orange dye into a stream every half second.
Follow two marks over the lip. On which side do they get farther apart
as they fall?

```demo
{
  "name": "falls", "title": "Twelve metres of falling water with dye marks released half a second apart",
  "compare": {"Constant speed": {"w": 0}, "Gravity": {"w": 1}},
  "controls": {
    "x": {"label": "Time", "min": 0, "max": 3, "step": 0.01, "value": 0.12, "unit": " s", "play": 9},
    "y": {"label": "Lip speed", "min": 1, "max": 6, "step": 0.1, "value": 2, "unit": " m/s"},
    "z": {"label": "Dye marks", "value": true}
  }
}
```

## Ask when the water left

At 2 m/s a mark on the left moves one metre every half second. On the
right, gravity adds about 4.9 m/s of speed in that time. The older mark
has been accelerating longer, so it pulls ahead. Pause at 0.5 seconds:
the first drop on the right has already travelled about 2.23 metres.

The pixel shader knows the distance down the curtain. It needs the
drop's age. [`fall-time`](../moppe/renderer/shaders/world/water.lisp#L1468-L1479)
solves the familiar [constant-acceleration equation](https://openstax.org/books/university-physics-volume-1/pages/3-4-motion-with-constant-acceleration)
backwards: subtract the starting speed from the speed reached after
that drop, then divide by gravity. Every pixel can do this independently.

Turn off the dye. The [demo](../moppe/site/wiki/demos/falls.lisp)
uses that time as one texture coordinate and distance across the fall
as the other. Subtracting the clock keeps a streak attached to water
that left together. [Moppe](../moppe/renderer/shaders/world/water.lisp#L1524-L1543)
uses 2 m/s at the lip and thins older streaks into spray. Compare the
[river above the lip](rivers.md), where a single speed per pixel would
stretch the pattern long after it ought to have broken up.
