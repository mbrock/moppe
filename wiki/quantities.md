# Four metres, four pixels, four what?

The orange line traces how high a wave can reach. Set the depth at
the right edge to **4 m**, then halve the wave setting. Do the crests
shrink by half? Watch where the orange line meets the tips.

```demo
{
  "name": "quantities", "title": "A hundred metres of sloping seabed with a wave and its upper envelope",
  "controls": {
    "x": {"label": "Depth at right", "min": 0, "max": 6, "step": 0.25, "value": 6, "unit": " m"},
    "y": {"label": "Wave setting", "min": 0, "max": 1, "step": 0.05, "value": 1}
  }
}
```

## Two numbers do different jobs

The [water shader’s `sea-share`](../moppe/renderer/shaders/world/water.lisp#L67-L85)
asks how much of the open sea’s motion belongs here. It squares the
wave setting. Half gives **a quarter**. A lake setting of 0.1 gives one
hundredth. This number is a ratio. You could write it as a percentage.

Depth has a unit. Across the last four metres of depth towards shore,
`smoothstep` eases the motion down to zero. At two metres it gives half.
With both controls at 2 m and 0.5, the right edge gets half of a quarter:
one eighth of the full amplitude. The [cross-section](../moppe/site/wiki/demos/quantities.lisp)
uses that real factor on one invented sine wave, with vertical distances
exaggerated. The game combines several waves.

## A mistake the compiler can catch

Suppose we feed the width of the window to that same fade. A bare
floating-point `4.0` looks perfectly reasonable to the GPU. But now
resizing the window could change the sea. Luv’s [quantity declarations](../moppe/renderer/shaders/core/quantities.lisp)
give pixels their own dimension. A length in pixels can’t be compared
to the shader’s thresholds in metres.

Follow one crest. The diagram spans 100 m and repeats every 10 m. The
**wave number** is one turn, about 6.28 radians, per 10 m. Multiply
0.628 per metre by 2.5 m and the metres cancel. That gives 1.57, a
quarter turn. `radians-from-unitless` checks that cancellation before
letting `sin` take the angle. Divide by distance instead and you’d have
inverse square metres. The shader would fail to compile.

The check stops at a boundary: `assume-quantity` takes our word that
the slider supplies metres. Once checked, the GPU still multiplies
ordinary numbers. Moppe uses [mp-units](https://mpusz.github.io/mp-units/)
for [the same discipline in C++](../docs/typed-quantities.md). Next,
follow [a Luv expression into the browser](luv.md).
