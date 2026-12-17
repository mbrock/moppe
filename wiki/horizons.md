# Ambient occlusion: how much sky is missing?

Imagine lying on the ground with your eye at the gold dot. The near wall
is 30 cm tall. Raise the far wall from 40 to 60 cm. It towers over the
first wall, yet the gold line stays put. What happens at 65 cm?

```demo
{
  "name": "horizons", "title": "Two walls compete to set the horizon. Gold on the lower bar measures blocked light.",
  "controls": {
    "x": {"label": "Near wall", "min": 0, "max": 0.7, "step": 0.05, "value": 0.3, "unit": " m"},
    "y": {"label": "Far wall", "min": 0, "max": 0.7, "step": 0.05, "value": 0.4, "unit": " m"}
  }
}
```

## The nearer wall has already hidden that sky

Think of a cloudy day. Light reaches the ground from all over the sky.
If you once gave every vertex the same ambient colour, you gave the
ground beside a wall as much of that light as an open field. **Ambient
occlusion** estimates how much of it the surroundings cut off. You can
see the difference even when there’s no sharp shadow from the sun.

The drawing cuts a thin vertical slice out of the sky. Look to the
right. The near wall rises 30 cm in 60 cm. The far one stands 120 cm
away, so it has to rise twice as high just to touch the same sightline.
The steepest sightline sets the **horizon angle**. Everything below it
counts as blocked, once, however many walls you put there.

## A third of the angle costs a quarter of the light

Lower the far wall to zero. Raise the near one to 0.6 m. The gold line
now splits the quarter circle at 45°. The bar below shows how much
light this direction loses in gold, and keeps in blue. Each division is
a quarter. At 45° it’s half and half. Try 0.35 m, about 30°. Only a
quarter of the bar turns gold. Why less than a third?

Light skimming a floor spreads over more floor than light coming straight
down. And if you sweep this slice around the dot, the slice covers a
wide band of sky near the horizon and narrows to a point overhead.
[Moppe’s `ao-arc`](../moppe/renderer/shaders/core/post.lisp#L431-L442)
adds up the blocked light with both effects included. For this flat
floor seen from above, the result simplifies to the **square of the
sine** of the elevation angle. At 30° that’s 0.5 × 0.5. The shader calls
the sine `horizon`: it’s also the cosine measured from straight up.

The [diagram shader](../moppe/site/wiki/demos/horizons.lisp) supplies
perfect wall positions and calls `ao-arc` for the bar. In the game the
camera can tilt, the ground can slope, and the shader has to find the
walls in a depth buffer. [Try the search on two stones](radius.md).

Bavoil, Sainz and Dimitrov presented [image-space horizons at SIGGRAPH
2008](https://doi.org/10.1145/1401032.1401061). For the step from
horizons to weighted light, see figure 3 and section 4.1 of Jimenez
et al., [Practical Real-Time Strategies for Accurate Indirect Occlusion](https://www.activision.com/cdn/research/Practical_Real_Time_Strategies_for_Accurate_Indirect_Occlusion_NEW%20VERSION_COLOR.pdf).
