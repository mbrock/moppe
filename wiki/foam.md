# How foam makes lace

Find a pale island on the left. Turn **Source** down to 0.2. On the
right, does foam survive at the bright centre or around the edge?

```demo
{
  "name": "foam", "title": "A three-metre noise field and the foam coverage it produces",
  "compare": {"Pattern": {"w": 0}, "Foam coverage": {"w": 1}},
  "controls": {
    "x": {"label": "Source", "min": 0, "max": 1, "step": 0.01, "value": 0.56},
    "y": {"label": "Age", "min": 0, "max": 1, "step": 0.01, "value": 0},
    "z": {"label": "Streaks", "min": 0, "max": 1, "step": 0.01, "value": 0}
  }
}
```

## Trace a contour, then flood it

Read the left picture as a height map. Imagine drawing the coastline
halfway between black and white. That's the first place bubbles gather.
[`foam-cover`](../moppe/renderer/shaders/world/water.lisp#L416-L426)
folds the scale in half: 0.4 and 0.6 both score 0.8, while 0.5 scores
a perfect 1. A narrow band around the best scores makes the lace.

Raise **Source**. The band widens. Above 0.32 a second test starts
letting the high ground fill in too. Now raise **Age**. Holes open up
again as the effective supply drops by up to 30%. Age belongs to one
[moving copy of the river](rivers.md). The GPU never has to remember
where yesterday's bubbles went.

## Why the holes don’t sit in rows

[`foam-pattern`](../moppe/renderer/shaders/world/water.lisp#L365-L410)
uses the slope of a broad billow to shift where it samples finer detail.
For the smallest pores, three corners of a triangle contribute soft
discs. Compare the triangular neighbourhood in Gustavson's
[Simplex noise demystified](https://github.com/stegu/perlin-noise/blob/master/simplexnoise.pdf).
Moppe weights each disc with a random number rather than a gradient.

Push **Streaks** to 1. Long thin patches replace the pores before the
same coverage test. The [demo](../moppe/site/wiki/demos/foam.lisp) fixes
the heading and lets you supply foam everywhere. In the game, [rapids
and breaking crests](../moppe/renderer/shaders/world/water.lisp#L1083-L1149)
supply it locally. Thick foam hides more water and catches its own light.
Watch the same lace follow a [curved beach](shores.md).
