# The straight cracks in lake ice

Pick a corner where blue meets amber. Find the same corner in the ice.
Widen the seam. Which parts of the blue and amber map change?

```demo
{
  "name": "ice", "title": "Opposite signs of a triangular stress field and the ice seams along its zero contour",
  "compare": {"Stress sign": {"w": 0}, "Lake ice": {"w": 1}},
  "controls": {
    "x": {"label": "View width", "min": 2, "max": 24, "step": 0.5, "value": 8, "unit": " m"},
    "y": {"label": "Seam radius", "min": 2, "max": 60, "value": 24, "unit": " mm"},
    "z": {"label": "Trapped air", "value": true}
  }
}
```

## Cut a triangle with a plane

Give three vertices random numbers, some negative and some positive.
Interpolate across the triangle just as you would a vertex colour.
If you could lift each vertex by its number, the triangle would still
be flat. Cut it at height zero and you get a straight line. The next
triangle shares the edge, so the cut continues, but it can turn sharply.

[`ice-stress`](../moppe/renderer/shaders/world/water.lisp#L270-L287)
builds those triangles in the pixel shader. The colours show the two
signs of an invented stress, with a soft transition around zero. The
pattern suggests fractures without simulating forces on a [lake](lakes.md).

## How wide is zero?

On a gentle slope a wide strip lies close to zero. On a steep slope
that strip narrows. [`ice-joint`](../moppe/renderer/shaders/world/water.lisp#L289-L303)
divides the value by the slope and grid frequency to estimate metres
to the cut. It suppresses nearly flat cases. `ice-seam` can now draw
a line of a chosen radius independent of those colours.

Zoom out. A pixel straddling a hairline gets a little light instead of
flipping between white and dark. Compare Green's [distance field edges](https://steamcdn-a.akamaihd.net/apps/valve/2007/SIGGRAPH2007_AlphaTestedMagnification.pdf).
Here the distance comes from arithmetic rather than a stored texture.
The [demo](../moppe/site/wiki/demos/ice.lisp) enlarges one family of
cracks. Try 5 mm for the game's finer seams. [On the lake](../moppe/renderer/shaders/world/water.lisp#L1271-L1296)
a second family crosses them and a deeper copy shifts as you move your head.
