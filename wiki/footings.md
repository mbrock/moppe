# Contact shadows at the foot of a house

Which house feels heavier? Follow the bottom row of stones around the
corner. Turn on **Shade alone** and predict how far up the wall the
darkening goes. Does it stop where the red boards begin?

```demo
{
  "name": "footings", "title": "A farmhouse corner with and without Moppe’s foundation contact shadow",
  "compare": {"Without contact": {"y": 0}, "With contact": {"y": 1}},
  "controls": {
    "x": {"label": "Strength", "min": 0, "max": 1, "step": 0.01, "value": 1},
    "z": {"label": "Shade alone", "value": false}
  }
}
```

## A wall can block sky outside the picture

Imagine standing beside a long farmhouse and looking down at your boots.
The wall can fill half your sky even when the camera sees little more
than soil. A [search through the depth buffer](radius.md) runs out of
pixels at the screen edge. Widening the search won’t bring the wall back.

Moppe knows where it built the house. It can give the shader a rectangle
on the ground, the **footing**, even if the wall itself is out of view.
The [game picks up to eight nearby foundations](../moppe/game/game_draw.cc#L760-L816).
Try **0.58**, the value for a ruined farm before distance fading. The
shade gets paler but its reach stays the same.

## One distance draws two bands

For each visible point, [`footing-shade`](../moppe/renderer/shaders/core/post.lisp#L467-L498)
turns the point into the house’s coordinate system. Beside a straight
wall it measures the shortest walk to that wall. Beyond the corner it
measures the diagonal back to the corner. That’s why the grey bands
round the bend even though the building has a sharp edge.

On level soil the shader adds two soft bands. A tight seam fades out
over **52 cm**. A fainter band reaches **2.45 m**. At the joint they
remove 29% + 16% = 45% at full strength. Up the wall the effect starts
fading at 8 cm and ends at **1.1 m**, past the first red board at 50 cm.
The shader never asks what the wall is made of.

The [demo](../moppe/site/wiki/demos/footings.lisp) draws an invented
six-metre square house corner and applies just this factor. White in
**Shade alone** means unchanged. In the [game](../moppe/renderer/shaders/core/post.lisp#L548-L553),
overlapping footings contribute only the strongest shade, which multiplies
the screen-space result. This extra band is Moppe’s own approximation,
separate from the [GTAO paper’s horizon calculation](https://www.activision.com/cdn/research/PracticalRealtimeStrategiesTRfinal.pdf).
Neither needs the sun’s direction. Both stand in for [missing light from
the surrounding sky](horizons.md).
