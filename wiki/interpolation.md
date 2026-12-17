# Three corners paint a million colours

Imagine a triangular flag with a red tip. Push the tip away while
keeping its outline fixed on screen. Each white line marks another
tenth of red. Will the lines crowd together near the tip or the base?

```demo
{
  "name": "interpolation", "title": "Red, green and blue corner weights with and without perspective correction",
  "compare": {"Screen distance": {"z": 0}, "Perspective": {"z": 1}},
  "controls": {
    "y": {"label": "Tip distance", "min": 1, "max": 6, "step": 0.25, "value": 3, "unit": "×"},
    "x": {"label": "Red contours", "value": true}
  }
}
```

## A recipe for each spot

Turn off the contours and set the distance to 1×. Along the base you
get green at one end, blue at the other and an equal mix halfway along.
No red at all. Walk from that midpoint halfway up to the tip and you
have half red, a quarter green and a quarter blue.

These three shares are called **barycentric coordinates**. Each is zero
on one edge and rises evenly to one at the opposite corner. Together
they add to one. Multiply each corner’s value by its share and add the
results. That’s interpolation. Swap colours for texture addresses and
you can paint a photograph across the flag.

## A distant metre takes up less screen

At 3×, look halfway up again. The left side still says half red. But
equal strips of cloth should look thinner in the distance, like sleepers
on a railway. The halfway mark on the cloth must appear **above** the
middle of the picture.

On the right, divide each share by its corner’s projection divisor
(`w`, proportional to forward distance in a perspective camera). The red
share becomes 1/6. Green and blue stay at 1/4 each. They now total 2/3,
so divide through by that total. Red ends up at **1/4**. Turn on the
contours to see where the missing red went.

## What the hardware actually drew

The [experiment](../moppe/site/wiki/demos/interpolation.lisp) computes
the flag’s weights in the fragment shader so we can change the rule.
The hardware has already done a real interpolation to get us there:
[`fullscreen-corner`](../moppe/renderer/shaders/core/shared.lisp#L951-L954)
and [`present-vertex`](../moppe/renderer/shaders/core/post.lisp#L276-L285)
give the big triangle UVs (0, 1), (2, 1) and (0, −1). Only the unit square
shows. All three `w` values are 1, so both rules agree on every
[fragment address](coordinates.md).

See [WGSL’s interpolation rules](https://www.w3.org/TR/WGSL/#interpolation)
for the hardware choices. Next, [make mist from four corners](noise.md).
