# Mist from four numbers

Look down on a valley. The left map gives each square one number.
Tick **Blend corners**. Can you still find the brightest squares on the
right, where Moppe has added finer wisps?

```demo
{
  "name": "noise", "title": "A lattice of hashed values alongside Moppe’s drifting mist banks",
  "compare": {"Broad pools": {"w": 0}, "Mist banks": {"w": 1}},
  "controls": {
    "x": {"label": "Map width", "min": 500, "max": 8000, "step": 250, "value": 4000, "unit": " m"},
    "y": {"label": "Wind time", "min": 0, "max": 600, "value": 0, "unit": " s", "play": 12},
    "z": {"label": "Blend corners", "value": false}
  }
}
```

## Random enough, and always there

Scrub the wind forwards and back. At the same time you get the same
shapes. The shader never has to remember where it left a puff of mist.
It asks for a value at a place. A **hash** scrambles the two integer
coordinates of a grid point into a number between zero and one. Here
dark blue means low, cream means high.

With blending off, each square shows the value of its top left corner.
With blending on, pick a spot inside a square. Mix the two top values
according to how far across you are. Repeat along the bottom, then mix
those results according to how far down you are. Neighbours agree all
along their shared edge. This is **value noise**.

There’s a wrinkle in [`mist-noise2`](../moppe/renderer/shaders/core/shared.lisp#L403-L432).
On each axis the fraction `t` becomes `t² × (3 − 2t)` before the mix.
A quarter becomes about 0.16; halfway stays halfway. The blend starts
and ends with zero slope so the join doesn’t leave a crease. Compare
[linear interpolation](interpolation.md) and the animated examples in
[The Book of Shaders](https://thebookofshaders.com/11/).

## The broad shape bends the fine one

Set the width to 1,000 m and press Play. On the left you cross about
two cells. On the right you also see a second grid with about seven.
The coarse value shifts **where** the shader reads the finer grid. This
is domain warping: the large pools tug the wisps out of square before
the two layers mix in a 60:40 ratio. The layers drift at different speeds
and directions, so the banks change shape as they travel.

The [map](../moppe/site/wiki/demos/noise.lisp) colours the result of
`mist-banks` directly. The game uses it to vary haze. Why do we specify
the width in metres when the canvas only knows pixels? Next:
[typed quantities](quantities.md).
