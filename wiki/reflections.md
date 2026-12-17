# When the river turns into a mirror

Set **Ripple strength** to zero. Look straight down at 90°, then lower
your eye to 5°. At what angle does the brown bed give way to sky? Turn
on **Reflection weight** to see which pixels actually reflect most.

```demo
{
  "name": "reflections", "title": "A rippled patch reflecting low sun over a mottled brown bed",
  "controls": {
    "x": {"label": "Eye above water", "min": 1, "max": 90, "value": 12, "unit": "°"},
    "y": {"label": "Ripple strength", "min": 0, "max": 0.35, "step": 0.01, "value": 0.14},
    "z": {"label": "Reflection weight", "value": false}
  }
}
```

## A mirror with a dimmer

Imagine drawing a line straight out of a tiny patch of water. That's
its normal. The dot product of the normal and the direction to your eye
is 1 looking straight down and 0 looking along a flat sheet. Moppe
subtracts that number from 1 and raises the result to the fifth power.
This keeps reflection weak until the view gets close to grazing.

With [Schlick's approximation](https://doi.org/10.1111/1467-8659.1330233)
and [Moppe's choice of 2%](../moppe/renderer/shaders/world/water.lisp#L830-L847)
straight down, a flat patch reflects about 5% at 30° and 64% at 5°.
The weight view shows that fraction directly, black to white. In colour,
even a small fraction of a bright sky can overwhelm a dark bed.

Turn [ripples](ripples.md) back up. Each little mirror now changes both
the fraction and **which part of the sky** reaches your eye. The
[experiment](../moppe/site/wiki/demos/reflections.lisp) holds the eye
direction constant across a test patch, uses a noise pattern for the
bed and calls the game's [water sky](../moppe/renderer/shaders/core/sky.lisp#L721-L735).
Try the same trick with the circular ripples in a [fountain](fountains.md).

## Where are the trees?

In the game the renderer saves the opaque picture and its depth before
drawing water. It [steps along the reflected ray](../moppe/renderer/shaders/world/water.lisp#L921-L1016),
checking where it slips behind something in that picture, then halves
the step to narrow down the hit. A tree outside the frame leaves no
depth to find. That's when a sky and distant landscape estimate earns
its keep. Compare McGuire and Mara's [screen-space ray tracing](https://jcgt.org/published/0003/04/04/)
for a different way to choose the steps. The remaining light comes
[through the water](underwaterview.md).
