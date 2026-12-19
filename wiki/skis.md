# Why tuck on a downhill?

Two skiers let go at the top of a snowy hill. Neither uses poles. Gold
stays upright and mint tucks as soon as speed allows. Why do the lines
lie on top of each other for so long?

```demo
{
  "name": "skis", "title": "Horizontal speed of two coasting skiers over eight seconds",
  "controls": {
    "x": {"label": "Elapsed", "min": 0, "max": 8, "step": 0.05, "value": 6, "play": 8, "unit": " s"},
    "y": {"label": "Downhill grade", "min": 0, "max": 50, "value": 40, "unit": "%"}
  }
}
```

Each column is a second. Each row adds 5 m/s of horizontal speed.
Try a **10%** slope and then **50%**. On which hill would you bother
crouching?

## Gravity points straight down

Lay a book on a table and raise one end of the table. Part of the book’s
weight still presses into the table. The rest pulls it along the surface.
Skis can aim straight down that slope or across it. If you traverse at
one height, gravity has no pull along your chosen line.

[Moppe uses the ground normal](contact.md) to find the downhill pull,
then takes the part along the skis. [The two walkers here](../moppe/site/wiki/demos/skis.cc)
always face downhill on a plane of constant grade. They start at rest.
On a gentle enough grade even the small resistance of the snow wins.

## Air gets expensive at speed

In [the ski calculation](../moppe/shared/walker.cc#L517-L578), doubling
speed quadruples the drag. A tuck roughly halves the multiplier on that
drag. The skier has to get moving before the tuck starts, and at low
speed there’s little drag to save anyway. Once the lines flatten, the
hill supplies just enough acceleration to pay for the losses.

Compare [NASA’s drag equation](https://www1.grc.nasa.gov/beginners-guide-to-aeronautics/drag-equation/)
with the game’s single multiplier. Then take the slope away and
[turn on ice](skates.md).
