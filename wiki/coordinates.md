# A fragment finds its address

Start in the middle. Move **U** to the right without touching **V**.
The crosshair travels through redder colours. Which way should you move
to pick up more green?

```demo
{
  "name": "coordinates", "title": "A crosshair on a map of red U and green V coordinates",
  "controls": {
    "x": {"label": "U", "min": 0, "max": 1, "step": 0.01, "value": 0.5},
    "y": {"label": "V", "min": 0, "max": 1, "step": 0.01, "value": 0.5},
    "z": {"label": "16 × 8 cells", "value": false}
  }
}
```

## The little program that paints one spot

If you remember drawing a triangle in OpenGL, imagine stopping just
after the GPU works out which pixels it covers. Each covered spot gives
the GPU a **fragment**, a candidate contribution to a pixel. Two triangles
can offer different colours for the same pixel. A depth test can decide
which one you see.

The pixel shader, also called a fragment shader, gets to answer a local
question: what colour should I offer *here*? This one takes its address
as two numbers called **UV**. U runs from 0 at the left edge to 1 at the
right. V grows **downwards**. Away from the crosshair the answer is
`(U, V, 0.18, 1)` for red, green, blue and opacity. You just looked at
the coordinates themselves. There’s no picture stored behind them.

## Edges have whole numbers, centres have halves

Turn on the cells. Now the [fragment shader](../moppe/site/wiki/demos/coordinates.lisp)
pretends the picture is only 16 pixels wide and 8 high. At U = 0.25,
V = 0.75 the crosshair lands on a junction: 4 cells across, 6 down.
The cell just below and to the right starts at 4 and ends at 5 on the
horizontal axis. Its centre is at 4.5, so it gets **4.5 / 16** red.
Move a little within that cell. The crosshair still uses the original UV.

This distinction matters when a shader reads a previous image. Ask for
the centre of a texel (one stored pixel) with linear filtering and you get
its value. Ask at that interior junction and you get four equal shares.
See [WebGPU’s coordinate systems](https://www.w3.org/TR/webgpu/#coordinate-systems).

## Where did UV come from?

[Moppe’s presentation vertex shader](../moppe/renderer/shaders/core/post.lisp#L276-L285)
runs only three times here. It draws one oversized triangle and calls
[`ndc-uv`](../moppe/renderer/shaders/core/shared.lisp#L83-L84) to give
each corner an address. How do three addresses fill a million spots?
Continue to [interpolation](interpolation.md), then [noise](noise.md),
[typed quantities](quantities.md) and [Luv](luv.md). For the whole
renderer at a glance, jump to [a frame](frame.md).
