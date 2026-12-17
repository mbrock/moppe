# Why a red bike can flash white

Raise **Roughness** to 0.7, then switch on **Clear coat**. Look for a
small bright spot inside the wide one. Which surface is reflecting the sun?

```demo
{
  "name": "glints", "title": "A copper-red finish on a painted sphere and a metal sphere",
  "compare": {"Paint": {"w": 0}, "Metal": {"w": 1}},
  "controls": {
    "x": {"label": "Roughness", "min": 0.03, "max": 1, "step": 0.01, "value": 0.32},
    "y": {"label": "Sun bearing", "min": -160, "max": 160, "value": -45, "unit": "°"},
    "z": {"label": "Clear coat", "value": false}
  }
}
```

Both surfaces are. The [demo](../moppe/site/wiki/demos/glints.lisp) gives
two spheres the same copper-red colour, the same sky and a clear view of
the sun. Moppe’s [material-light](../moppe/renderer/shaders/core/sky.lisp#L758-L817)
decides what that colour means.

## Where the red goes

Reset. On the left, light can enter the paint, scatter and come back red.
Some light reflects straight off the surface without ever reaching the
pigment. That glint keeps the colour of the sun. At a head-on angle the
shader assigns about 4% reflection to each colour channel.

On the right, the metal itself tints the reflection. The shader replaces
those three 4% values with the copper-red colour and drops the scattered
body light. Move the sun behind the spheres. The metal still reflects
[the sky](../moppe/renderer/shaders/core/sky.lisp#L719-L735), even where
direct sun can’t reach it.

## Which tiny mirrors point at us?

Imagine a patch of paint covered with tiny flat mirrors. To send sunlight
to your eye, a mirror’s normal has to split the angle between the sun and
your eye. In shader terms that’s `normalize(sun + eye)`, the **half vector**.
Sweep the sun across the top. The glint follows the place where the sphere’s
normal points that way.

[GGX](../moppe/renderer/shaders/core/sky.lisp#L737-L746) estimates how many
mirrors have the right tilt. A polished surface packs them into a narrow
range. A rough one offers some over a larger area, so the highlight spreads
and its peak dims. The neighbouring `smith` function accounts for mirrors
that block each other, especially at shallow angles.

Try **0.20**, then **0.03**. The sun spot stops shrinking: Moppe gives
the sun a minimum apparent size. The sky reflection can still sharpen.
The coat adds a separate set of mirrors with roughness fixed here at 0.18.
They reflect untinted light even over metal, leaving less for the base.

See [Walter and colleagues, section 5](https://www.cs.cornell.edu/~srm/publications/EGSR07-btdf.pdf)
for the GGX distribution and [Schlick](https://doi.org/10.1111/1467-8659.1330233)
for the approximation that increases reflection towards the rim. For what
happens when the glint outshines the display, try [Brighter than white](tonemapping.md).
