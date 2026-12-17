# Two bodies need one world

Two balls fall side by side, each moving towards the other at 4 m/s.
The graph tracks their **horizontal positions** over one second. Turn
off the shared world. Where do the lines cross?

```demo
{
  "name": "sharedworld", "title": "Horizontal positions of two falling balls, together or in separate Box3D worlds",
  "controls": {
    "x": {"label": "Elapsed", "min": 0, "max": 1, "step": 0.01, "value": 0.5, "play": 4, "unit": " s"},
    "y": {"label": "Share one Box3D world", "value": true}
  }
}
```

Gold starts at the 1 m mark, mint at 5 m. The scale runs from 0 to 6 m.
In separate worlds both centres reach 3 m at half a second. Even if you
draw them in the same picture, neither world knows about the other ball.

## Contact happens before the centres meet

Each ball has a radius of half a metre. That leaves just 3 m of air
between them. Together they close 8 m every second. So look at the third
vertical interval, **0.375 seconds**. In a shared world the lines bend
there, a metre apart. Both bodies keep falling. Only their motion towards
each other has to stop.

[This experiment](../moppe/site/wiki/demos/sharedworld.cc) puts simple
spheres in the game’s [PhysicsWorld](../moppe/mov/rig_world.hh#L10-L35).
Box3D finds contacts and works out the kicks, called **impulses**, that
keep the bodies apart. The [vendored solver](../third_party/box3d/src/solver.c)
also handles joints such as [the bike’s suspension](suspension.md).

## Who advances the clock?

If each vehicle stepped the shared world, adding a second vehicle would
double the rate of time. Instead [the fleet](../moppe/game/game_session_vehicles.cc#L580-L607)
prepares every machine, advances the world once, then lets each machine
read the result. [Collision groups](../moppe/mov/rig_world.hh#L72-L92)
keep a wheel from hitting its own frame while still letting it hit
another vehicle. Sharing a clock makes the encounter possible. The
filters decide which encounters count.
