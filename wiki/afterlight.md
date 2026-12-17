# Why sunset has two colours

Raise the sun to 20°, then lower it to −2°. Watch the sky above the water
on **both** sides. Why does the far side turn lavender while the side
facing the sun glows red?

```demo
{
  "name": "afterlight", "title": "Opposite views across a lake at sunset",
  "compare": {"Facing the sun": {"y": 1}, "Looking away": {"y": -1}},
  "controls": {
    "x": {"label": "Sun height", "min": -10, "max": 30, "step": 0.5, "value": 5, "unit": "°"},
    "z": {"label": "Sun disc", "value": true}
  }
}
```

Reset and turn off **Sun disc**. The glow stays. The disc and its tight halo
are extra light we added to this experiment. The broad glow comes from
Moppe’s [sky-atmosphere](../moppe/renderer/shaders/core/sky.lisp#L82-L133)
itself. Both views use the same [stand-in hills and mirror](../moppe/site/wiki/lake.lisp)
so you can compare the colours against exactly the same outline.

## A sky from two vectors

Imagine drawing a single triangle large enough to cover the screen. In the
fragment shader, take the direction from the eye through this pixel (`ray`)
and the direction to the sun (`sun`). Both have length one. Three numbers
do most of the work:

* `ray.y` tells us how high we’re looking. The shader blends three colours
  from deep blue overhead through mid-blue to pale blue at the horizon.
* `sun.y` drives the change from night to day. It’s the sine of the sun’s
  elevation. At 5° it’s about 0.087, not 5.
* `dot(ray, sun)` tells us how closely the two directions agree. It’s 1
  looking straight at the sun, 0 at a right angle and −1 directly opposite.

The shader keeps the positive part of that dot product as `toward` and
the positive part of its negative as `away`. A power makes a spotlight:
at 60° from the sun, `toward` is ½. Raise it to the fourth power and you
get 1/16. Raise it to the 32nd and there’s practically nothing left. The
shader adds both, so the glow has a bright centre and wide skirts.

## The lavender band has its own clock

Set the sun to **0°**. On the right, `toward` is zero near the centre.
The shader mixes in rose using this weight:

```glsl
0.26 * twilight * away * pow(1.0 - abs(ray.y), 5.0)
```

Halfway up in `ray.y`, that last factor is already down to 1/32. That’s
why the rose tint hugs the horizon. `twilight` fades in as `sun.y` climbs from
−0.12 to 0.04 and fades out from 0.02 to 0.22. Each fade is a `smoothstep`,
a ramp with flat ends. Try **15°**: the second fade has shut the tint off.

On the left, `afterglow` multiplies `twilight` by **one minus daylight**
and by `toward` squared. The sun can sink below the hills and still leave
a red glow. Turn to face the other way and that term vanishes.

The real [Belt of Venus](https://en.wikipedia.org/wiki/Belt_of_Venus) is
sunlight scattered back from air above Earth’s shadow. Moppe paints the
effect directly. For a different tradeoff, [Bruneton and Neyret](https://doi.org/10.1111/j.1467-8659.2008.01245.x)
precompute how light travels through an atmosphere. Moppe’s clear-sky
function needs no lookup table. The game adds clouds, fog and the solar
disc later in [the sky pass](../moppe/renderer/shaders/core/sky.lisp#L524-L598).

Next: [How does a sun brighter than white fit on a screen?](tonemapping.md)
