# Why hazel grows in patches

Read this map from open pasture on the left into dense shade on the
right. **Juniper is turquoise, dog rose pink and hazel gold.** Turn
soil moisture down to zero. Which colour survives?

```demo
{
  "name": "thickets", "title": "Shrub habitat and individual plants from pasture to woodland",
  "controls": {
    "x": {"label": "Soil moisture", "min": 0, "max": 0.8, "step": 0.01, "value": 0.25},
    "y": {"label": "Heather", "min": 0, "max": 1, "step": 0.01, "value": 0.24},
    "z": {"label": "Elevation", "min": 0, "max": 0.8, "step": 0.01, "value": 0.1},
    "w": {"label": "Show individual shrubs", "value": true}
  }
}
```

Reset, then hide the dots. The washes of colour show where each shrub
could grow. Even on this [flat, invented field](../moppe/site/wiki/demos/thickets.lisp),
the map has islands. If every sunny spot offered the same odds, a walk
along the left edge would take you through an even sprinkling of roses.
How do we get a hedge and then a long gap?

## Give neighbours something in common

[shrub-beds](../moppe/renderer/shaders/world/shrub-beds.lisp) multiplies
the things a plant needs. Hazel likes fresh soil. It gets little help
from very dry or sodden ground. It also wants some overhead cover, but
loses out again in deep shade. That leaves a broad strip through the middle.

One more factor breaks the strip into patches. Picture a grid with a
random number at each corner. Blend between the four corners as you walk
across a square. Nearby places now have similar values. Keep only the
high parts of this rolling surface and you have islands. Each species
samples this *value noise* at a different scale. Juniper’s grid spans
about nine metres per square, rose’s about four and a half.

Raise **Heather** to one. The same ground now favours juniper and rules
out rose and hazel. Raise **Elevation** past 0.70 and even juniper goes.

## A good site can still be empty

Reset and look for a gold patch with no dots. The [planting pass](../moppe/renderer/shaders/world/shrubs.lisp#L66-L83)
gives each cell a single repeatable number from zero to one. Juniper
gets the first slice of that interval, hazel the next and rose the next.
At perfect suitability hazel gets just 0.065, leaving room for its many
stems. A number outside all three slices leaves the cell empty. Change
the moisture and put it back: the same shrubs return.

This experiment assumes good soil clear of roads and water. On the
[Baltic strand](../moppe/renderer/shaders/world/sea-buckthorn.lisp), sea
buckthorn gets its own test and takes priority. Trees use a separate
[forest planner](../moppe/game/forest.cc): on suitable lowland broadleaf
sites, [apple](../moppe/game/apple_placement.hh) gets a chance before
[oak](../moppe/game/oak_placement.hh). See the [field guide](../docs/landscapes/vegetation.md)
for the habitats and [Deussen and colleagues](https://graphics.stanford.edu/papers/ecosys/ecosys.pdf)
for a model that also lets plants compete as they grow.

Next: [What colour will that oak turn?](ruska.md)
