# What sets the level of a lake?

Raise the left ridge from 3 to 8 metres. The lake follows it partway
and stops. Now dig a deeper hole in the middle. Can you move the
surface by a single metre?

```demo
{
  "name": "lakes", "title": "A basin between two ridges with the sea at both ends and one-metre grid lines",
  "controls": {
    "x": {"label": "Left ridge", "min": 2, "max": 8, "step": 0.25, "value": 3, "unit": " m"},
    "y": {"label": "Basin floor", "min": -4, "max": 0, "step": 0.25, "value": -1, "unit": " m"}
  }
}
```

## Follow the lowest escape route

The bright line is sea level. Count five faint lines up to the pass
on the right. Once the left ridge stands higher than that, any more
water would spill out to the right. Lowering the floor adds room for
water without changing either escape route. Even below sea level the
bottom of this basin belongs to a freshwater lake.

The [experiment](../moppe/site/wiki/demos/lakes.cc) repeats this strip
of heights across a tiny map. You can't walk around either ridge. The
two ends join, so the sea on the left and right is one connected body.
Each change runs Moppe's C++ flood calculation again. It asks how high
standing water could reach before spilling, without waiting for rain.

## Start at the sea and work uphill

Imagine sending a scout inland from every bit of coast. Always advance
the scout whose route has the lowest high point. Going up raises that
route's price. Going down into a hollow leaves the price unchanged:
the scout already crossed the ridge. The first scout into the hollow
has found the cheapest route back out. Its price is the lake level.

[`analyze_standing_water`](../moppe/terrain/flood.cc#L191-L332) keeps
uphill candidates in a queue ordered by height. Cells below the current
level can go straight into a cheaper first-in, first-out queue. That's
the improvement in Barnes, Lehman and Mulla's [Priority-Flood](https://doi.org/10.1016/j.cageo.2013.04.024).
The level gives us the still sheet. What happens when [waves](swell.md)
reach it, or when it [freezes](ice.md)?
