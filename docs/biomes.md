# White cliffs and a sea of sand

This is an opt-in study for the 80 km world. Use the published land for
these camera positions. In a development build, from the repo root:

```sh
tools/fetch-land 4096 play 123 80
cmake --build build --target moppe
tools/record biomes.mp4 biomes --size 1280x720 --sheet
```

For free travel, launch with `MOPPE_BIOMES=1`, `--seed 123 --world-size 80
--terrain-resolution 4096`. Leave the switch unset for the ordinary world.
The study reads the original land but skips the bundled world and route
survey. It keeps a separate finished cache. The new road survey can move
the start and outing sites, even outside the districts. Don't use the
study to stage films that rely on the original coordinates.

## Two changes to the same land

The districts use shortest distances across the torus. The chalk downs
at (19, 8) km cross the z seam. The sand basin at (63.5, 37) km lies east
of the central massif. Both fade over the outer 42% of their radius.
For now these are art-directed locations for seed 123. On another seed
the same coordinates might fall in open water.

After either CPU or GPU erosion, the loader lifts the first strip above
the tide into a wall with a rolling turf cap. The desert raises resistant
beds and deposits windblown ridges beneath them. It fills enclosed dune
hollows with sediment before planning trails, roads and rivers. Both
districts thin canopy, open stands and snags. The spare channels of the
bedrock texture carry the same weights to the grass and ground shaders.
The lake and snowfield shots are controls. No new glacier simulation,
weather, building kit or tree species ships with this experiment.

## The next ride should follow the water

Use one wet wind from the sea, with the peaks casting a rain shadow.
Trace upwind over wrapped cells for a finite distance. Combine exposure,
height, distance to tidal water and shelter with the district weights.
Keep neighbouring species mixed over a few kilometres. Let rock, soil and
canopy change at different rates. Sample the same fields along the view
ray for haze so a distant pass keeps its own weather.

* **Lake country.** Keep today's runoff, soils and seasonal light. Leave
  spruce in moist valleys, pine on thin soil and birch beside hayfields.
  Preserve the working farms, timber villages and mist over still water.
* **Chalk.** Keep marine cutting at the toe, limit creep on intact chalk,
  and let weak joints collapse into fans of shingle. Route streams through
  gaps in the rim. Put the road behind the lip, with tracks to viewpoints.
  Use pale suspended fines in the shallows and sea mist at the base.
* **Orchard coast near (46, 10) km.** Keep steep eroded spurs separated by
  ravines. Grade only sheltered benches after erosion. At 19.53 m per cell
  the retaining walls need local geometry. Stack houses at switchbacks,
  cypress on the road, citrus behind walls, scrub on the dry headlands.
  Leave the water clear and deepen the blue beyond the shelf.
* **Ice near (47, 39) km.** Lower the equilibrium line on shaded faces in
  the existing GPU ice pass. Retain thickness and flow to carve U troughs,
  lay lateral and terminal moraines, and draw fractured blue ice below
  firn. Feed a milky braided river. Carry fell birch up to scree, then
  use cold haze. Put the road on a moraine, the ski run on stable snow.
* **Sand.** Reduce background runoff and reserve sharp incision for flash
  floods. Keep the main river from the mountains, with poplar, wells and
  settlements along it. Cross dry washes on firm gravel. Let the last
  pines give way to scrub, then bare sand and amber dust in the distance.

Before promoting any of this to a recipe, give CPU and GPU the same
periodic inputs. Check sediment and water budgets against the reference,
then check the home driveway, Kalna, the cable span and the summer run
on both worlds. Reserve those sites and their approaches before changing
route costs if they must stay at the same coordinates.
