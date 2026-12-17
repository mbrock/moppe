# Where a cloud gets its silver lining

Even the cloud on the left has a bright rim.
So what does the right one gain by letting droplets favour one direction?
Slide the sun from 0° to 15°. Which edge brightens most?

```demo
{
  "name": "linings", "title": "Sunlight through a ball of cloud droplets",
  "compare": {"Equal in all directions": {"w": 0}, "Moppe droplets": {"w": 1}},
  "controls": {
    "x": {"label": "Sun angle", "min": 0, "max": 180, "value": 10, "unit": "°"},
    "y": {"label": "Density", "min": 0, "max": 10, "step": 0.1, "value": 4},
    "z": {"label": "Extra scattering", "value": false}
  }
}
```

At 0° the sun hides directly behind the cloud. At 90° it shines from the
right. At 180° it shines over your shoulder. The blue backdrop stays fixed.
Our [test cloud](../moppe/site/wiki/demos/linings.lisp) is a perfectly even
ball so you can rule out any artist painting its edges white.

## Light has to survive two trips

Pick a droplet in the middle of the picture. If it’s near you, you can
see it clearly, but with the sun behind the cloud, hardly any sunlight
reaches it. Pick one near the sunlit back and the problem reverses. At
the rim, **both paths can be short**. Go all the way to the outline and
there are too few droplets left to catch much light.

The shader walks along the eye ray in little steps. Think of each step
as a translucent polygon. If one lets half the light through, two let a
quarter through. This multiplication gives us Beer’s law: the fraction
left is `exp(-density * length)`. Set **Density** to zero. Every step now
passes 100% of the backdrop and contributes 0% of its own colour.

In [Moppe’s march](../moppe/renderer/shaders/core/sky.lisp#L430-L458), RGB
holds the light collected so far. Alpha starts at **one** and tracks how
much you can still see through. When it drops below 0.015 the shader quits.
The ball uses 24 equal steps and calculates the distance to sunlight from
sphere geometry. The game samples [three points towards the sun](../moppe/renderer/shaders/core/sky.lisp#L189-L221)
instead, because a real gap in the cloud bank can let light in.

## Why looking into the sun counts as forward

Imagine riding a photon from the sun to your eye. When you face the sun,
the photon barely has to turn. Water droplets favour this small deflection.
The function describing that preference is called a **phase function**.

Both panels run [Moppe’s Henyey–Greenstein function](../moppe/renderer/shaders/core/sky.lisp#L71-L80).
The left sets its direction knob `g` to zero. The right uses `cloud-phase`:
64% narrow forward peak (`g = 0.78`) plus 36% broad backward peak
(`g = −0.30`). Try 90°. The forward peak misses your eye and the left
can actually look brighter. Moppe caps the boost near the sun before
[fitting the light onto the screen](tonemapping.md).

Reset and toggle **Extra scattering** while watching the centre. Those
droplets can receive light bounced from their neighbours. The demo uses
the game’s two extra, slower-fading exponentials to imitate that detour.
It leaves out the game’s separate darkening of thin edges and its changing
sky light so you can see the contribution alone.

[Henyey and Greenstein](https://doi.org/10.1086/144246) were studying dust
between stars. For the jump to games, see [Schneider and Vos, slides 51–66](https://advances.realtimerendering.com/s2015/The%20Real-time%20Volumetric%20Cloudscapes%20of%20Horizon%20-%20Zero%20Dawn%20-%20ARTR.pdf)
and [Hillaire’s Frostbite talk](https://advances.realtimerendering.com/s2015/)
on adding up light within each step.

Next: [Where does the shadow land?](shadows.md) Or come down to earth:
[Can we skip the steps for fog in a valley?](valleys.md)
