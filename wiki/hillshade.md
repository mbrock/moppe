# A hillside in two numbers

Swing the light from 0° to 180°. The red slopes go dark. The map
on the left never changes. Turn on **Show up component** and try the
same move. Why has the light stopped working?

```demo
{
  "name": "hillshade", "title": "Horizontal components of surface normals beside the reconstructed hillside",
  "compare": {"Stored directions · X and Z": {"w": 0}, "Reconstructed normal": {"w": 1}},
  "controls": {
    "x": {"label": "Steepness", "min": 0, "max": 3, "step": 0.1, "value": 1, "unit": "×"},
    "y": {"label": "Light direction", "min": 0, "max": 360, "value": 0, "unit": "°", "play": 8},
    "z": {"label": "Show up component", "value": false}
  }
}
```

## What would a fence post tell you?

Plant a short post at right angles to the hillside. Make it exactly a
metre long. That’s a **unit normal**. Look straight down. The tip lies
some distance east or west of the foot (X, shown in red) and some
distance along the other map axis (Z, blue). Brighter means more
positive. The green channel here is just a constant.

If the tip lies 60 cm east and zero north, how high is it? A right
triangle with a metre-long hypotenuse leaves 80 cm upright. In general
the vertical part is `sqrt(1 − X² − Z²)`. There are two possible signs.
A heightmap has one surface height at each point and we want the side
facing up. This trick would give the wrong answer under a bridge.

The [renderer](../moppe/renderer/world/terrain_pass.cc#L176-L197) stores
two signed 16-bit components per sample. [`unpack-normal`](../moppe/renderer/shaders/world/terrain.lisp#L36-L45)
recovers Y, clamping the square root’s input to zero in case rounding
pushes the horizontal length past one.

## A light measures agreement between directions

The [demo](../moppe/site/wiki/demos/hillshade.lisp) makes a hill with
two sets of ripples and passes its horizontal normal components straight
to `unpack-normal`, skipping texture quantisation. The right panel takes
the dot product with a unit arrow towards the light. Parallel arrows
give 1, perpendicular arrows give 0. We paint negative results dark too.
There are no cast shadows in this experiment.

The checkbox replaces that dot product with Y alone. White means flat,
even on a summit. Set steepness to zero: the whole map turns white.
Moving the light can’t change the slope.

On [streamed ground](tiles.md), Moppe also [estimates slopes](../moppe/renderer/shaders/world/terrain.lisp#L235-L288)
from heights either side of a point, then blends the fine and coarse
directions and restores unit length. For surfaces that can face down too,
see Cigolle et al., [A Survey of Efficient Representations for Independent Unit Vectors](https://jcgt.org/published/0003/02/01/).
