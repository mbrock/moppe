# The dark half of the moon

Turn **Moon glow** off and move the sun to 0°. Can you still find the
moon? Slide **Star rotation** slowly. Watch where the stars disappear.

```demo
{
  "name": "moon", "title": "A fixed moon with independently moving sunlight and stars",
  "controls": {
    "x": {"label": "Sun separation", "min": -180, "max": 180, "value": 68, "unit": "°"},
    "y": {"label": "Star rotation", "min": -180, "max": 180, "value": 0, "step": 0.1, "unit": "°"},
    "z": {"label": "Field width", "min": 0.05, "max": 1.5, "step": 0.01, "value": 0.1},
    "w": {"label": "Moon glow", "value": true}
  }
}
```

The [telescope](../moppe/site/wiki/demos/moon.lisp) keeps the moon in
the middle, holds the sky dark and lets you put the sun anywhere, even
above the horizon at midnight. Field width controls how much you see:
smaller numbers zoom in. The moon, stars and Milky Way all come from
[night-sky](../moppe/renderer/shaders/core/sky.lisp#L313-L365).

## A sphere hidden in a fragment shader

Set the sun to **90°**, then **−90°**. The lit half switches sides, yet
the markings stay put. There’s no mesh to turn and no collection of moon
textures. The shader builds a surface normal for each pixel on the disc.

Imagine the moon drawn on graph paper with radius one. At the centre,
the normal points straight back at you. At the right edge it points
right. At a point 0.6 of the way there, how much should point back?
Pythagoras gives `sqrt(1 − 0.6²) = 0.8`. The shader calls the sideways
part `face` and adds that missing depth along the direction to the eye.

Now `dot(normal, sun)` tells us which points face the sun. Moppe softens
the boundary with `smoothstep` and leaves a little light even on the dark
side. **The whole disc hides stars**, including that dim part. At 180°
you see a full moon because the sun is behind you. **Moon glow** also
controls how much moonlight washes out the surrounding stars.

## How many stars fit in a pixel shader?

Widen the field all the way and turn the stars. The [rotation](../moppe/renderer/shaders/core/sky.lisp#L281-L291)
acts on the direction you look up, so the shader never has to move a list
of stars. Imagine that direction as a point on a transparent globe. Lay
a 3D grid over it. Which little cube holds the point?

[Star-layer](../moppe/renderer/shaders/core/sky.lisp#L293-L312) uses the
cube’s integer address as a seed. It gives that cube one possible star,
kept away from the walls so its glow dies out before the next cube. The
shader raises a random brightness to the ninth power. An ordinary 0.5
becomes 1/512, so only a few stars stand out. It repeats the trick with
a finer grid and boosts that layer along the Milky Way.

For more on making repeatable randomness from coordinates, see Jarzynski
and Olano’s [Hash Functions for GPU Rendering](https://jcgt.org/published/0009/03/02/).
Then try [the daytime sky](afterlight.md), where the same dot product
finds the glow around the sun.
