# The wheel lands first

Drop the Trail 90 onto a flat road. Mint follows the rear axle. Gold
follows the centre of mass of the frame and rider. Watch the **gap**
between them just after the tyre meets the road.

```demo
{
  "name": "suspension", "title": "Axle and chassis heights during a one-second drop test",
  "controls": {
    "x": {"label": "Elapsed", "min": 0, "max": 1, "step": 0.01, "value": 0.28, "play": 5, "unit": " s"},
    "y": {"label": "Damping ratio", "min": 0.02, "max": 1.2, "step": 0.01, "value": 0.72},
    "z": {"label": "Drop", "min": 0, "max": 45, "value": 25, "unit": " cm"}
  }
}
```

Each row is 25 cm above the previous one. At rest the axle sits 29 cm
above the road, one tyre radius. Turn damping down to **0.05** and play
again. How many times does the rider bob after the first impact?

## A wheel can move two ways

Think of a drawer slide with a spinning wheel bolted to it. The wheel
can roll along the road and its axle can slide up towards the rider.
Moppe gives [each wheel its own body and joint](../moppe/mov/rigid_bike.cc#L298-L421).
For an instant the road can stop the wheel’s fall while the heavier
frame keeps falling. That’s the shrinking gap.

The spring pushes harder the further it compresses. It stores energy
and can give it back on the rebound. The damper resists **motion** in
either direction, taking energy out on each stroke. That’s why a weak
damper makes a bouncy ride even when the spring stays the same.

## Start with the bike standing still

Under its usual load the [rear spring](../moppe/mov/rigid_bike.hh#L238-L256)
compresses 6 cm. This is called **sag**. [Moppe divides load by sag](../moppe/mov/rigid_bike.cc#L262-L279)
to find the spring stiffness. A ratio of 1 describes critical damping
for an isolated spring, the quickest return without overshoot. The
[drop test](../moppe/site/wiki/demos/suspension.cc) runs the whole bike,
so both springs, travel limits and road impacts matter too.

See [Damped Oscillations](https://openstax.org/books/university-physics-volume-1/pages/15-5-damped-oscillations)
for the single spring. Or [lock the rear wheel](tires.md) and see which
part of its motion stops.
