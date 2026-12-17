# Which colour disappears underwater first?

Start at zero metres and move the checkerboard away. Watch the white
tiles change colour. Then turn off **Scattered light**. What happens
to the dark tiles at the far end?

```demo
{
  "name": "underwaterview", "title": "The same underwater test card seen across still and flowing water",
  "compare": {"Lake": {"w": 0}, "River": {"w": 1}},
  "controls": {
    "x": {"label": "Path through water", "min": 0, "max": 20, "step": 0.1, "value": 4, "unit": " m"},
    "y": {"label": "River descent", "min": 0, "max": 0.5, "step": 0.01, "value": 0.17, "unit": " m/s"},
    "z": {"label": "Scattered light", "value": true}
  }
}
```

## Every metre takes a fraction

In still water each metre leaves about 66% of the red light and 84% of
the green. After four metres only 19% of the original red survives,
but half the green gets through. Blue falls in between. Repeated
multiplication gives the exponential falloff called the Beer–Lambert law.

[`water-extinction`](../moppe/renderer/shaders/world/water.lisp#L470-L480)
sets three loss rates. In a river it multiplies them by 1.7 to suggest
silt. Increase **River descent** to add the effect of entrained air in
[rapids](rivers.md). At 0.5 m/s the multiplier reaches 4.7. One metre
of those rapids costs as much visibility as 4.7 metres of lake.

## Green light comes back in

With scattering off, distant tiles tend toward black. Switch it back
on. Light from other directions scatters toward your eye, so both tiles
approach the colour of the water. The [test card](../moppe/site/wiki/demos/underwaterview.lisp)
keeps that colour fixed and uses a single path length. The game's
[underwater pass](../moppe/renderer/shaders/world/water.lisp#L1675-L1722)
stops the path at the first solid surface or where the ray leaves
the water. It brightens the haze looking toward the sun using a
[Henyey–Greenstein phase function](https://pbr-book.org/4ed/Volume_Scattering/Phase_Functions).
Looking in from [above](reflections.md), the renderer also accounts
for sunlight travelling **down** to the bed before bouncing back up.
