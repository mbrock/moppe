# How high is the middle of a square?

Two opposite corners stand a metre high. The other two sit at sea level.
Stand in the white circle. Are your boots dry? Both maps use exactly the
same four heights. Turn on **Show diagonal** to see why they disagree.

```demo
{
  "name": "saddle", "title": "Height contours in one cell as the near grid settles onto two coarse triangles",
  "compare": {"Near grid · morphing": {"w": 0}, "Coarse triangles": {"w": 1}},
  "controls": {
    "x": {"label": "Top left", "min": 0, "max": 1, "step": 0.05, "value": 1, "unit": " m"},
    "y": {"label": "Distance", "min": 40, "max": 80, "value": 48, "unit": " cells"},
    "z": {"label": "Show diagonal", "value": false}
  }
}
```

## A heightmap leaves a choice open

Read blue as zero, green as half a metre and gold as one metre. Each
thin contour marks another ten centimetres. On the left at reset, walk
halfway along the top edge. You’ve descended from 1 to 0.5. Walk halfway
along the bottom edge and you’ve climbed from 0 to 0.5. Every point on
the straight line joining those two midpoints is therefore at 0.5 too.
That’s **bilinear interpolation**: two blends across, one blend down.

Now draw the square as a triangle strip. The triangles share an edge
from bottom left to top right. Both ends are at zero, so the entire
edge, including the centre, sits at zero. Lower the top left corner.
On the right, the whole lower triangle stays put. It doesn’t even have
that corner. On the left, all four corners help decide every interior
height.

## Make the extra vertices redundant before removing them

Move **Distance** to 60 cells with both peaks at one metre. The middle
has sunk halfway to the diagonal, to 25 cm. At 72 the two maps agree
everywhere. Now the renderer can drop the extra vertices without a jump.
This gradual change of shape is called **geomorphing**.

The [experiment](../moppe/site/wiki/demos/saddle.lisp) substitutes four
numbers for the texture reads in [`height-between`](../moppe/renderer/shaders/world/terrain.lisp#L47-L71)
and calls the game’s `on-lattice` for the triangle height. It shows the
continuous height rules at one distance. The [vertex shader](../moppe/renderer/shaders/world/terrain.lisp#L870-L914)
evaluates them at discrete vertices, each with its own distance, and
the GPU draws little flat triangles between those vertices.

See [where the 72 comes from](rings.md). For a related way to make
vertices disappear, compare the moving grid points in Filip Strugar’s
[CDLOD paper](https://raw.githubusercontent.com/fstrugar/CDLOD/master/cdlod_paper_latest.pdf)
with Moppe’s choice to keep each point fixed on the map and change its height.
