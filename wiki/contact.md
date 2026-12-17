# Can you stand on that hill?

Imagine a pencil stuck squarely into the ground at your feet. Tilt the
hill. When the pencil tip dips below the gold line, Moppe considers the
ground too steep to stand on. Will a 100% grade do it?

```demo
{
  "name": "contact", "title": "Ground normal and the walkable slope limit",
  "controls": {
    "x": {"label": "Grade", "min": -180, "max": 180, "value": 75, "unit": "%"}
  }
}
```

Try **120%**, then **121%**. The pencil turns from mint to red even
though the ground under its base hasn’t moved. Reverse the slope and
the same rule works. A 100% grade means a metre of rise per metre
across, a 45° hill. A vertical wall would need an infinite grade.

## A heightmap gives you more than height

The old trick of reading the height under your feet tells you where to
put your boots. To find which way the ground faces, Moppe also reads the
height 25 cm on either side. It repeats that measurement front to back.
Together the two differences tell you how to tilt a little flat board
to match the ground. A direction perpendicular to that board is its
**normal**.

[The probe](../moppe/mov/character.cc#L132-L170) checks whether the
surface is within reach. It then uses [those four neighbours](../moppe/mov/character.cc#L69-L87)
to make a normal one unit long. On flat ground its upward part is 1.
On a wall it’s 0. [The cutoff](../moppe/mov/character.hh#L48-L63) is
0.64, about 50° from level. The pencil shows that unit direction at a
fixed scale. Compare the [normal used for lighting](https://learnopengl.com/Lighting/Basic-Lighting):
rounding off a ridge can look lovely, but you want your boots to feel it.

[This ramp](../moppe/site/wiki/demos/contact.cc) always passes through
the feet, so only the angle changes. On a walk the probe can reach up
45 cm and follow the ground down 35 cm. What happens when something
taller gets in the way? [Walk into a tree](mover.md).
