# How long is one jump?

Two walkers jump together. Gold takes one big physics step per picture.
Mint uses Moppe’s fixed clock. At 20 pictures a second, which walker
gets higher? And what goes wrong at 10?

```demo
{
  "name": "integration", "title": "Foot height over one second, with and without physics substeps",
  "controls": {
    "x": {"label": "Elapsed", "min": 0, "max": 1, "step": 0.01, "value": 0.5, "play": 4, "unit": " s"},
    "y": {"label": "Pictures per second", "min": 10, "max": 120, "value": 20}
  }
}
```

Read **height** upwards, 30 cm per row. The dots show the last completed
picture. The lines join those pictures, so a peak between them can hide.
Raise the rate to 120 and the two paths coincide.

## Gravity gets a turn between steps

Moppe [starts a jump](../moppe/mov/character.cc#L354-L396) at 5.4 m/s.
For the whole first step the feet travel at that speed. At 20 pictures
per second that’s already 27 cm. On the next step gravity takes 0.75 m/s
off the speed, then the walker travels at that new speed. Gold spends a
long time at each speed before gravity gets another turn.

That repeated conversion of acceleration into speed and speed into
distance is **integration**. Smaller steps let the speed change sooner.
The mint walker gets six steps in that first picture. Its first step
takes it just 4.5 cm up.

## Why is mint still airborne at 10?

At 60 pictures per second [the game](../moppe/game/game_step.cc#L107-L115)
takes two ticks of 1/120 s per picture. At 50 it needs 2.4 ticks.
[The clock](../moppe/game/simulation_clock.hh#L10-L35) rounds to a whole
number and carries the difference forward. Over five pictures it takes
twelve ticks. The length of a tick never changes.

At 10 it would need twelve ticks **per picture**. Moppe caps the work at
six so a slow frame can’t bury the next one in catch-up work. In one
second the mint walker now lives through only half a second. Compare
[the experiment](../moppe/site/wiki/demos/integration.cc) with the
“spiral of death” in Glenn Fiedler’s [Fix Your Timestep!](https://gafferongames.com/post/fix_your_timestep/).

For [the bike](suspension.md) there’s a second precaution. A video capture
can ask for 1/60 s at once. [The machine stepper](../moppe/mov/box3d_vec.hh#L282-L302)
splits that into two equal pieces so the springs still get both ticks.
