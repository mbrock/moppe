# How far away is the next ridge?

Set **Distance haze** to zero and climb to 600 m. Which view still tells
you there are four ridges? Leave the haze off and descend into the mist.

```demo
{
  "name": "valleys", "title": "Distance haze and low mist on four identical-colour ridges",
  "compare": {"Fair weather": {"w": 0}, "Valley mist": {"w": 0.24}},
  "controls": {
    "x": {"label": "Distance haze", "min": 0, "max": 8, "step": 0.1, "value": 2.3},
    "y": {"label": "Eye height", "min": 0, "max": 600, "step": 5, "value": 110, "unit": " m"},
    "z": {"label": "Sun bearing", "min": -180, "max": 180, "value": 25, "unit": "°"}
  }
}
```

Every ridge starts the same dark green. The [experiment](../moppe/site/wiki/demos/valleys.lisp)
puts four cardboard cutouts 500 m, 1 km, 2 km and 4 km ahead. Raising
your eye changes the path through the air but holds the outlines still.
Both views call [hazed](../moppe/renderer/shaders/core/shared.lisp#L469-L512),
including the faint vapour Moppe keeps even in fair weather.

## First, use distance as a paint mixer

Reset. Follow the centre of the left picture from front to back. More
air means less green from the hills and more light scattered into your
eye by the air itself. If you remember OpenGL’s `GL_EXP` and `GL_EXP2`,
Moppe’s [distance-fog](../moppe/renderer/shaders/core/shared.lisp#L126-L137)
lands halfway between their exponents:

```glsl
fog = 1.0 - exp(-pow(distance * scale, 1.5));
```

One slider unit means 0.0001 per metre. At **5**, the 2 km cutout dead
ahead gives `distance * scale` about 1, so fog starts at 63%. That’s an
intermediate value. High ground gets a discount, then `smoothstep` turns
the result into a blend weight, reaching solid fog colour at 0.9.

Swing the sun from 0° to 180°. The distant hills change most because
they’re mostly air colour. [Warmed-fog](../moppe/renderer/shaders/core/shared.lisp#L386-L401)
adds a warm glow looking towards the sun and cools the opposite view,
much like [the two sides of sunset](afterlight.md).

## Then ask where the air is thick

Two hikers can see the same distance, one across a lake and one between
peaks. In the right panel the lake path cuts through much more mist.
Moppe assumes the density falls exponentially as you climb. Here the
bottom is 18 m above sea level. Every 87 m above that leaves about 37%
of the previous density.

You could sample the line from eye to hillside as we did for
[clouds](linings.md). Here we know the curve. Measure both heights above
the bottom in units of 87 m. For a climb from 0 to 2, the average density
is the area under the curve divided by the climb: `(1 − exp(−2)) / 2`,
about 43%. Sampling just the far end would give only 14%.

[Mist-height-integral](../moppe/renderer/shaders/core/shared.lisp#L433-L443)
does that average in either direction. A level gaze would divide by zero,
so for nearly level paths it takes the density halfway along. The shader
then multiplies by distance and samples [drifting banks](../moppe/renderer/shaders/core/shared.lisp#L403-L431)
to break up the blanket. That’s why a single ridge can disappear in patches.

For the derivation, see Iñigo Quílez’s [Better Fog](https://iquilezles.org/articles/fog/).
For a different density profile, [Lengyel’s half-space fog](https://terathon.com/lengyel/Lengyel-UnifiedFog.pdf)
works out how much of a sight line lies below a plane.
