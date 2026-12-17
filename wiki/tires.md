# When the wheel stops and the bike keeps going

A bike rolls at 12 m/s. Half a second later the rider squeezes the rear
brake. Gold shows how fast the bike travels. Mint shows how fast the
tread goes round the axle. Can you bring just one of them to zero?

```demo
{
  "name": "tires", "title": "Forward speed and rear tyre rim speed over two seconds",
  "controls": {
    "x": {"label": "Elapsed", "min": 0, "max": 2, "step": 0.01, "value": 0.8, "play": 5, "unit": " s"},
    "y": {"label": "Rear brake", "min": 0, "max": 1, "step": 0.05, "value": 1}
  }
}
```

Each row is 3 m/s. Set the brake to zero. The two lines should almost
coincide. Now turn it up and look for daylight between them after the
second vertical grid interval.

## A rolling tyre has a stationary spot

Picture a dab of paint on the tread. The axle carries it forward.
At the bottom of the wheel, spin carries it backwards. When those speeds
match, the paint rests on the road for an instant. A locked wheel has
lost the backwards motion, so the paint scrapes along at road speed.
That’s [rolling versus sliding](https://openstax.org/books/university-physics-volume-1/pages/11-1-rolling-motion).

[The test](../moppe/site/wiki/demos/tires.cc) multiplies the rear wheel’s
spin in radians per second by its radius to get mint. Gold measures the
bike’s forward speed. Their gap approximates slip on this straight, flat
run. A pitching frame can move a little differently from its axle.

## The road still pushes back

[The brake](../moppe/mov/rigid_bike.cc#L1015-L1033) resists spin. Friction
at the contact slows the whole machine. Moppe also [eases the tyre’s grip](../moppe/mov/rigid_bike.cc#L629-L648)
from the Trail 90’s rolling setting of 1.45 towards its sliding setting
of 0.65. A stronger brake can lock a wheel sooner without giving the road
any more grip. [The suspension](suspension.md) matters too: an airborne
tyre can stop spinning without braking the bike at all.
