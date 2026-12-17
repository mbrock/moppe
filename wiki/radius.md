# Ambient occlusion: how far should we look?

Look at the sand between the stones. Shrink **Radius** to 0.2 m, then
bring it back to 1.6 m. Which disappears first as you shrink the search:
the shade in the gap or the dark rim touching each stone?

```demo
{
  "name": "radius", "title": "Two stones on sand seen from above, with and without horizon shading on the sand",
  "compare": {"Without AO": {"y": 0}, "With AO": {"y": 1}},
  "controls": {
    "x": {"label": "Radius", "min": 0.2, "max": 3, "step": 0.1, "value": 1.6, "unit": " m"},
    "z": {"label": "Just six directions", "value": false}
  }
}
```

## Read the depth buffer back as a landscape

The gap loses its shade first. A grain of sand beside a stone can still
see the stone rising steeply within a few centimetres. Halfway across
the gap, the same short search finds mostly flat sand.

Imagine keeping the depth buffer after drawing the opaque triangles.
Each pixel tells you where the camera ray first hit something. Undo the
projection at two pixels and subtract their positions. Now you have a
little arrow from the grain of sand to a neighbour, in metres. Its
length tells you how far away the neighbour is. Its direction tells you
whether it raises the [horizon](horizons.md).

Moppe [reconstructs that arrow](../moppe/renderer/shaders/core/post.lisp#L392-L429)
in camera space. It also uses neighbouring arrows to estimate which way
the surface faces. A flat beach shouldn’t cast shade on itself just
because you’re looking along it.

## A radius changes two things at once

1. The [search](../moppe/renderer/shaders/core/post.lisp#L444-L465) takes
   three steps in each direction. Squaring the step fractions crowds
   samples near your feet. A bigger radius spreads those same three
   samples farther apart, so they can miss small details.
2. Distant hits count less. Halfway to the radius, a steep hit keeps
   1 − 0.5² = 75% of its horizon value. At the radius it keeps zero.
   This happens **before** the shader picks the highest horizon and
   converts it to lost light. A distant ridge can’t darken the whole beach.

The [default radius](../moppe/render/renderer.hh#L208-L216) is 1.6 m.
The [game shader](../moppe/renderer/shaders/core/post.lisp#L530-L552)
also limits its projection to 14% of the picture height. Up close, the
search can cover less than 1.6 m.

## Where the speckles go

Select **Just six directions** and look along the rims. Imagine six
spokes radiating from each pixel. The shader takes three samples along
each spoke, finds one horizon per spoke and averages the six estimates
of lost light. If two spokes lose half their light and four see clear
sky, the sand loses one sixth of its light.

Each pixel turns its spokes a little differently. That trades visible
spokes for grain.
Moppe rotates the pattern across frames too. It draws AO at half width
and half height, [favours neighbours at similar depths](../moppe/renderer/shaders/core/post.lisp#L590-L615)
when enlarging it, then combines frames in the temporal resolve.

The [experiment](../moppe/site/wiki/demos/radius.lisp) samples two
mathematical hemispheres in place of a depth texture. It specialises
the search to flat sand viewed from above, calls Moppe’s `interleaved-noise`
and `ao-arc`, and shows the multiplier directly on the sand. The smoother
view spends 48 directions in one frame instead of combining frames.

This approach is called GTAO, for [Ground-Truth Ambient Occlusion](https://www.activision.com/cdn/research/PracticalRealtimeStrategiesTRfinal.pdf).
Even a perfect search can’t read geometry outside the picture. See how
Moppe handles [a wall that runs off the screen](footings.md).
