# A river that can start over

Press Play and watch the left panel at 1.15 seconds. Pause and scrub
between 1.14 and 1.16. Both panels reset the same ripples. Can you
catch the right one doing it?

```demo
{
  "name": "rivers", "title": "One drifting ripple pattern compared with two alternating patterns",
  "compare": {"One copy": {"w": 0}, "Two copies": {"w": 1}},
  "controls": {
    "x": {"label": "Time", "min": 0, "max": 3.45, "step": 0.01, "value": 0.28, "unit": " s", "play": 7},
    "y": {"label": "Current", "min": 0, "max": 5, "step": 0.1, "value": 2, "unit": " m/s"},
    "z": {"label": "Descent", "min": 0, "max": 0.5, "step": 0.01, "value": 0.25, "unit": " m/s"}
  }
}
```

## Why reset at all?

To slide a texture right, read it a little farther left each frame.
Now let the middle of a river move faster than the banks. After a minute
a speed difference of 1 m/s pulls neighbouring parts of the picture
60 metres apart. Even a lovely [ripple pattern](ripples.md) turns to strings.

The solution in Vlachos's [Water Flow in Portal 2](https://advances.realtimerendering.com/s2010/index.html)
is flow mapping with two clocks. [Moppe's shader](../moppe/renderer/shaders/world/water.lisp#L620-L643)
drags a pattern for only 1.15 seconds. It fades in during the first
half, fades out during the second and jumps to fresh noise at zero
weight. A second copy runs half a cycle ahead. At 1.15 seconds it
carries the entire picture.

At equal weights two independent slopes sometimes cancel. Their average
has half the original variance. Multiplying by the square root of two
at that instant keeps the river from going smooth twice a cycle.

## Speed and roughness have different jobs

The [demo](../moppe/site/wiki/demos/rivers.lisp) colours the sideways
slope and gives the whole patch one velocity and clock. The game varies
both across the map. Set **Current** to zero and raise **Descent**.
[`rapid`](../moppe/renderer/shaders/world/water.lisp#L468-L480) starts
roughening the water at 6 cm of drop per second. A fast, level reach
can stay smooth while a short, steep one churns up [foam](foam.md).
What if the river goes right over a [waterfall](falls.md)?
