# Brighter than white

Look at the grey strips below the lake. Both have nine patches. Raise
**Exposure** to +1 EV, one stop. Both views get twice as much light.
Why do more patches disappear on the left?

```demo
{
  "name": "tonemapping", "title": "Clipping and filmic tone mapping of the same sky and nine grey patches",
  "compare": {"Hard clip": {"y": 0}, "Moppe · AgX": {"y": 1}},
  "controls": {
    "x": {"label": "Exposure", "min": -5, "max": 5, "step": 0.25, "value": 0, "unit": " EV"},
    "z": {"label": "Grey scale", "value": true}
  }
}
```

## The last four patches are different

At zero stops the nine patches carry these linear RGB values, equal in
all three channels:

| 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 |
|---|---|---|---|---|---|---|---|---|
| 1/32 | 1/16 | 1/8 | 1/4 | 1/2 | 1 | 2 | 4 | 8 |

The left shader applies a display gamma of about 2.2. That lifts dark
values, but 2 is still above 1. The canvas stores each channel in a
normalised 8-bit format, so **1, 2, 4 and 8 all become 255**. At +1 stop
the fifth patch joins them. On the right at zero stops those same four
patches read **211, 234, 247 and 255** in an 8-bit capture.
At −3 stops even the last patch fits on the left. Look
at the hills now. What did it cost to save the highlights?

## Spend fewer codes on the brightest light

The right side calls [Moppe’s `aces` function](../moppe/renderer/shaders/core/post.lisp#L1150-L1211).
Despite its name it uses a curve inspired by Troy Sobotka’s
[AgX](https://github.com/sobotka/AgX), with a punchy look. Follow one
grey patch through it:

1. Multiply by 1.45 and mix a little of each channel into the others.
   Grey barely changes hue. A saturated orange sun gets some headroom
   to turn white instead of losing the red channel first.
2. Take `log2` and map −11.25 through +3.25 stops onto 0 through 1.
   Doubling the light now moves a patch by just 1/14.5 of the interval.
   Values outside it still clip.
3. Run each channel through `agx-curve`, a polynomial S-curve. Its flatter
   bright end, the **shoulder**, gives successive stops smaller steps on
   screen. The steeper middle keeps contrast in the hills.
4. Mix the channels back out, deepen the midtones and boost saturation.
   The result is already display-encoded. Applying gamma again would wash
   it out.

Turn off the grey scale and sweep from −3 to +3. Watch the reflection
below the sun. Each ripple samples a slightly different part of the same
[sky](afterlight.md). Clipping erases those differences wherever every
channel hits white. The shoulder delays that loss. It can’t prevent it.

## Where the game draws the line

The [experiment](../moppe/site/wiki/demos/tonemapping.lisp) sets exposure
by hand. The [present pass](../moppe/renderer/shaders/core/post.lisp#L1270-L1328)
uses metered exposure and adds bloom **before** this curve, while values
above 1 still exist. Colour grading and grain come afterwards. For the
photographic reasoning behind compressing a scene’s range, see Reinhard
et al., [Photographic Tone Reproduction for Digital Images](https://doi.org/10.1145/566570.566575).
Their operator is a different curve for the same problem.
