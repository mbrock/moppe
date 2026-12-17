# Rings around a fountain jet

Press Play and follow a ring out from the white splash. Lower the eye
to 30°. Why do little flashes appear on just part of a ring?

```demo
{
  "name": "fountains", "title": "A two-metre strip of fountain pool shaded relative to the nearest splash",
  "controls": {
    "x": {"label": "Time", "min": 0, "max": 4, "step": 0.01, "value": 0.3, "unit": " s", "play": 8},
    "y": {"label": "Jet spacing", "min": 0.6, "max": 2, "step": 0.05, "value": 1, "unit": " m"},
    "z": {"label": "Eye elevation", "min": 5, "max": 90, "value": 42, "unit": "°"}
  }
}
```

## A wave with no preferred heading

Take a point on the water and measure its distance to the splash.
All the points at that distance form a circle. Feed distance into a
cosine and out come concentric rings. [`fountain-pool`](../moppe/renderer/shaders/world/water.lisp#L1480-L1499)
advances the angle by 44 radians per metre and winds it back by 13
radians each second. To stay on one crest, move outward by 13/44 of a
metre each second. A little moving noise breaks up the perfect circles.

The slope points along the radius, so opposite sides of the same ring
tilt in opposite directions. Only a few patches [reflect](reflections.md)
the sun straight at you. Raising alignment to the power 150 makes a
tight highlight, a relative of [Phong's specular term](https://doi.org/10.1145/360825.360839).

## Where two splashes meet

The [demo](../moppe/site/wiki/demos/fountains.lisp) supplies a row of
jets, fixed lighting and a map view. The eye slider changes shading
without moving the map. Each pixel asks only about the nearest jet.
The rings fade away by 49 cm, just before the halfway mark for jets
a metre apart. Push the spacing down to 60 cm to expose the shortcut:
the rings get cut off where the nearest jet changes. Real waves would
pass through one another, like the trains in the [sea](swell.md).
