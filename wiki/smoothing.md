# A camera on two clocks

Imagine a camera following a target that jumps one metre ahead. On each
frame it closes 5% of the gap. That’s the **gold line**. Why does the camera
on the right catch up so much sooner?

```demo
{
  "name": "smoothing", "title": "Distance travelled in one second using fixed and time-adjusted smoothing",
  "compare": {"30 frames/s": {"y": 30}, "120 frames/s": {"y": 120}},
  "controls": {
    "x": {"label": "Elapsed", "min": 0, "max": 1, "step": 0.01, "value": 0.5, "unit": " s", "play": 4}
  }
}
```

Drag **Elapsed** to zero and press **Play**. Each grid square is a quarter
second across and a quarter metre up. Playback runs at quarter speed.
The dots mark the last completed frame. The **turquoise line** uses
Moppe’s actual smoothing function. Watch how closely the two turquoise
dots track each other.

## Count the updates

Pause at half a second, or press **Reset** to land there exactly. On the
left the camera has taken 15 steps. On the right it has taken 60. Each
step leaves 95% of the previous gap, so the gap after 15 steps is 0.95
raised to the 15th power, about 46 cm. After 60 it’s less than 5 cm.
The same control feels sluggish on one machine and abrupt on another.

## Give the gap a lifetime

The [chase camera](../moppe/game/chase_camera.cc#L160-L172) uses a rate of
3.1 per second to approximate that 5% step at 60 frames/s. The helper
[`smoothing_alpha`](../moppe/gfx/math.hh#L176-L191) gives the fraction
to close in a frame lasting `dt` seconds:

```cpp
alpha = 1 - exp(-3.1 * dt);
```

Why an exponential? Two steps lasting `a` and `b` leave a fraction
`exp(-3.1 * a) * exp(-3.1 * b)` of the gap. That’s exactly
`exp(-3.1 * (a + b))`. At half a second both cameras have about 21 cm
left. This works for a stationary target. A moving target can still appear
at different places between samples.

The [C++ experiment](../moppe/site/wiki/demos/smoothing.cc) applies the
camera’s weight to a single distance so we can see it apart from steering,
orientation and the camera springs. The [shader](../moppe/site/wiki/demos/smoothing.lisp)
joins successive samples with straight lines. It never advances the camera.
For the same argument in terms of a familiar `lerp`, see Rory Driscoll’s
[Frame Rate Independent Damping using Lerp](https://www.rorydriscoll.com/2016/03/07/frame-rate-independent-damping-using-lerp/).
