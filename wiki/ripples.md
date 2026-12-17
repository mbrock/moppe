# Where do the little ripples go?

Look down at five metres of water. Bright patches tilt one way, dark
patches the other. Set **Frequency** to 2, then 4, then 6. Why does the
right side go flat just as the gold strip fills up?

```demo
{
  "name": "ripples", "title": "One ripple layer and the share of its slope variance too fine to draw",
  "compare": {"All slopes": {"w": 0}, "Filtered slopes": {"w": 1}},
  "controls": {
    "x": {"label": "Frequency", "min": 0.5, "max": 8, "step": 0.1, "value": 4, "unit": " /m"},
    "y": {"label": "Pixel footprint", "min": 0.01, "max": 0.3, "step": 0.01, "value": 0.1, "unit": " m"}
  }
}
```

## The mirror cares about slope

Imagine shrinking a corrugated roof to half its width **and** half its
height. Each face still points the same way. That's why a tiny ripple
can swing a [reflection](reflections.md) as far as a big one.

[`wave-noise`](../moppe/renderer/shaders/world/water.lisp#L252-L268)
interpolates four random heights and returns the height and both slopes
in one go. A frequency of 4 fits four grid intervals in a metre along
the rotated grid. Moppe takes the slopes straight from that grid. This
amounts to shrinking the height along with the width. The [river](rivers.md)
adds four such layers, each turned a different way to hide the grid.

## A pixel can hold many mirrors

The [experiment](../moppe/site/wiki/demos/ripples.lisp) pretends a pixel
covers 10 cm of water even though the canvas shows much finer detail.
At 2 intervals per metre that's 0.2 intervals per pixel. At 6 it's 0.6.
Picking one tilt there risks a sparkle that jumps as the camera moves.
[`ripple-octave`](../moppe/renderer/shaders/world/water.lisp#L325-L363)
fades the tilt between 0.25 and 0.6 intervals per pixel.

The gold strip shows what gets handed on to lighting. Variance measures
the spread of slopes by squaring their deviations. At half strength a
layer retains only a quarter of its variance. Moppe saves the other
three quarters to [broaden the sun glint](../moppe/renderer/shaders/world/water.lisp#L1058-L1079).
For the bigger idea of trading waves for surface roughness with distance,
see Bruneton, Neyret and Holzschuch, [Real-time Realistic Ocean Lighting
using Seamless Transitions from Geometry to BRDF](https://doi.org/10.1111/j.1467-8659.2009.01618.x).
