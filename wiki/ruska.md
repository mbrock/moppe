# Why a birch turns gold from the top

Start **Autumn** at zero and slide it up. Stop when the birch has a
yellow cap. What colour is the oak at the same height?

```demo
{
  "name": "ruska", "title": "Birch and oak leaf colours before lighting",
  "compare": {"Birch": {"w": 0}, "Oak": {"w": 1}},
  "controls": {
    "x": {"label": "Autumn", "min": 0, "max": 1, "step": 0.01, "value": 0.46},
    "y": {"label": "Elevation", "min": 0, "max": 1, "step": 0.01, "value": 0.3},
    "z": {"label": "Vary clumps", "value": true}
  }
}
```

Turn off **Vary clumps**. The top still turns first. The [drawing](../moppe/site/wiki/demos/ruska.lisp)
uses the same round crown for both species, with squares standing in for
sprays of leaves. You’re seeing the game’s **albedo**, the colour it hands
to the lighting calculation. No sunlight falls on this scene.

## Two different ways to be high up

The first is to grow on a mountain. *Ruska* is Finnish for autumn colour.
In Moppe you can ride into it. [Forest generation](../moppe/game/forest.cc#L827-L846)
works out how far autumn has advanced from elevation, a patch of noise
shared by a grove and a smaller variation per tree. There’s no calendar.
The slider lets you set the resulting tree’s starting value directly.

Reset and lift both trees uphill. The [extra upland tint](../moppe/renderer/shaders/world/forest.lisp#L108-L114)
starts at 44% of the landscape’s vertical range and adds up to 0.18 by
68%. We’ve isolated that boost here. A real oak would have trouble
[finding a site](thickets.md) that high.

The second is to be a leaf near the top of the tree. The shader adds
0.30 times the clump’s height fraction minus 0.135. So a clump at 95%
gets a head start of 0.15 over one at 45%. Switch the squares back on:
each gets its own adjustment of up to 0.17 either way. A low branch can
overtake a higher one. That adjustment stays with the clump as it sways.

## Why the oak misses lemon yellow

[tree-archetype-albedo](../moppe/renderer/shaders/world/forest.lisp#L598-L665)
limits the turning value to 0 through 1, then multiplies by how far this
clump can go. That multiplier can exceed one. It lets a few birch clumps
reach the russet end of a palette that runs past 1.02. Try **Autumn** at
one and look for the darkest orange squares.

The oak keeps its green until that product passes 0.21, then blends into
bronze. These colours are [art direction](../docs/landscapes/vegetation.md).
For what happens after light hits a leaf, compare [Wang and colleagues’
work on leaf lighting](https://graphics.cs.yale.edu/publications/real-time-rendering-plant-leaves).
