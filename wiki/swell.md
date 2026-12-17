# The waves a boat can feel

Press Play. Follow a peak across the sea, then look at the same stretch
of lake. Lower **Depth** to 2 metres. How much of the sea's motion is
left? Each horizontal line marks half a metre.

```demo
{
  "name": "swell", "title": "Heights sampled along 64 metres of sea and lake at the same instant",
  "compare": {"Sea": {"w": 1}, "Lake": {"w": 0.1}},
  "controls": {
    "x": {"label": "Time", "min": 0, "max": 12, "step": 0.05, "value": 1, "unit": " s", "play": 12},
    "y": {"label": "Depth", "min": 0, "max": 6, "step": 0.1, "value": 4, "unit": " m"}
  }
}
```

## Six waves share one surface

The [plot](../moppe/site/wiki/demos/swell.cc) asks the same question
as a boat, every 25 cm: how high is the water here, right now? It
exaggerates height so that 2.4 metres vertically fills the same space
as 64 metres horizontally.

Moppe adds [six trains of waves](../moppe/terrain/sea_waves.hh#L25-L88),
5.6 to 44 metres from crest to crest. Longer waves travel faster. They
also come from slightly different directions, so peaks pile up and
separate again. In a **Gerstner wave** each point moves sideways as
well as up and down. Points crowd together near the crest, sharpening
it. See the diagrams in Finch's [Effective Water Simulation from Physical Models](https://developer.nvidia.com/gpugems/gpugems/part-i-natural-effects/chapter-1-effective-water-simulation-physical-models).

That sideways motion poses a puzzle. The [vertex shader](../moppe/renderer/shaders/world/water.lisp#L80-L97)
knows where a point started and moves it. The [boat](../moppe/terrain/sea_waves.hh#L98-L153)
knows where the point ended up. It guesses a starting place, subtracts
the predicted sideways travel from the target and repeats six times.

## A calm lake can still glitter

The [lake](lakes.md) gets a wave setting of 0.1. Moppe squares it, leaving just 1%
of the open sea's displacement. A smooth fade from 4 metres of depth to
zero halves both heights at 2 metres. The short [ripples](ripples.md)
that break up a reflection can still tilt the light without lifting the boat.
