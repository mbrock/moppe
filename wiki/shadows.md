# A cloud and its shadow part ways

The sun is on your right. Lower it from 90° to 45°. The cloud stays put,
but its shadow should move **1.35 squares left**. Can you bring it back
without touching the sun?

```demo
{
  "name": "shadows", "title": "Cloud base and ground viewed from overhead on a kilometre grid",
  "compare": {"Cloud base": {"w": 0}, "Ground": {"w": 1}},
  "controls": {
    "x": {"label": "Sun height", "min": 20, "max": 90, "value": 45, "unit": "°"},
    "y": {"label": "Ground height", "min": 0, "max": 1350, "step": 10, "value": 0, "unit": " m"},
    "z": {"label": "Wind time", "min": -60, "max": 60, "value": 0, "unit": " s"}
  }
}
```

Raise the ground to **1,350 m**. Now the two outlines line up, whatever
the sun does. Each square is a kilometre. The [demo](../moppe/site/wiki/demos/shadows.lisp)
uses a flat meadow and one invented patch of cloud. It runs Moppe’s
[cloud-base-entry](../moppe/renderer/shaders/core/shared.lisp#L752-L757)
and [cloud-wind](../moppe/renderer/shaders/core/sky.lisp#L125-L129).

## Start with the blade of grass

Picture a blade just left of the shadow. Can it see the sun? Follow a
line from the blade up towards the sun until you reach the cloud base.
At 45° every metre up takes you one metre right. So a blade 1,350 m
**left** of the cloud’s centre looks straight through the middle of it.

That’s the trick in `cloud-base-entry`. Divide the height still to climb
by the vertical component of the sun direction. That gives the length to
travel along the ray. Multiply by the two horizontal components and add
the result to the blade’s map position. On a hill there’s less climbing
to do, so different parts of a real hillside get different offsets.

## One shadow map for the whole landscape

We still need to know how much sunlight reaches that spot on the cloud
base. Following the ray through [two kilometres of droplets](linings.md)
for every blade, leaf and ripple would repeat a lot of work.

Instead, once a frame, [cloud-shadow-compute](../moppe/renderer/shaders/core/sky.lisp#L661-L716)
does that work on a 256 × 256 grid spanning 32 km. Each sample represents
125 m. A value of one means the sun gets through. The ground shader
[blends the four nearest values](../moppe/renderer/shaders/core/shared.lisp#L761-L793)
so you don’t see square blocks. The experiment substitutes a smooth patch
for those stored values, so you can follow the same outline on both maps.

Reset and advance **Wind time** by 50 seconds. Both shapes move 1.1 km
left and 450 m up. The shader adds the wind offset to the coordinates it
**reads**, so the pattern travels in the opposite direction. If only the
visible clouds did this, you could watch a bank sail away and still be
standing in its shade.

For another way to reuse sunlight calculations, see [Lokovic and Veach’s
Deep Shadow Maps](https://doi.org/10.1145/344779.344958). They
store how transmission changes along a ray. Here one number suffices
because the receiving ground is below the cloud layer.
