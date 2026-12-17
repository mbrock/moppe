# When two trees share one silhouette

Drag **Distance** slowly from 115 to 125 m. Watch the lowest branch on
the left jump. On the right, can you find a single instant when the
whole tree changes?

```demo
{
  "name": "treelod", "title": "The first change of tree detail, enlarged",
  "compare": {"Hard switch": {"w": 0}, "Shared pixels": {"w": 1}},
  "controls": {
    "x": {"label": "Distance", "min": 75, "max": 180, "value": 120, "unit": " m"},
    "y": {"label": "Lens scale", "min": 760, "max": 1200, "step": 10, "value": 960, "unit": " px"},
    "z": {"label": "Mark simpler tree in orange", "value": true}
  }
}
```

Turn off the orange and try again. Even two trees of exactly the same
colour can give the switch away: a gap full of sky becomes a branch.
The [experiment](../moppe/site/wiki/demos/treelod.lisp) holds two invented
outlines at a fixed size and enlarges one frame’s pixels. The decision
about **which tree gets each pixel** comes from Moppe’s forest shaders.

## How many pixels is a branch worth?

Up close, Moppe cuts needle shapes out of textured triangles. At a
distance a whole spray of needles might fit in a pixel. The renderer
can fold the spray into a simpler shape and spend fewer triangles on
it. Each version is a *level of detail*, or LOD.

Double the distance and a tree takes up half as many pixels vertically.
Double the lens scale as well and you get the original size back.
Reset, then raise **Lens scale**. The detailed tree comes back, even
though you haven’t moved.

[tree-transitions](../moppe/renderer/shaders/world/forest.lisp#L269-L282)
starts with half the tree height times the lens scale divided by distance.
For this 22.5 m tree at 120 m that’s 90 pixels. A small adjustment tied
to tree identity nudges it to about 93, halfway through the 104 to 82
pixel transition. This keeps a row of trees from switching in unison.
A separate distance rule prevents the switch starting before 82 **metres**,
where [wind motion](sway.md) has settled.

## Why one coin toss beats two

Imagine drawing both versions at the halfway point and flipping an
independent coin for each. Where both cover a pixel, one time in four
both lose. You’d see sky through the trunk.

Instead, both draws ask [temporal-ign](../moppe/renderer/shaders/core/shared.lisp)
for the same number between zero and one at that screen pixel. The
[outgoing tree](../moppe/renderer/shaders/world/forest.lisp#L1115-L1126)
keeps numbers below a threshold. The [incoming tree](../moppe/renderer/shaders/world/forest.lisp#L1515-L1532)
keeps the rest. Where their shapes overlap, exactly one wins. Where only
one has a branch, you see the sky more or less often as the threshold moves.
The game shifts the pattern each frame so several frames can average out
the speckles.

[Wyman and McGuire](https://research.nvidia.com/labs/rtr/publication/wyman2019improved/)
explore varying the threshold to preserve coverage on fine geometry.
Moppe uses screen-space noise here. Follow the [remaining levels](../docs/forest-lod.md)
to see how individual trees eventually give way to a continuous canopy.
