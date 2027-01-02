# Five journeys around one world

The desktop game's 80 km world contains all five regions. Press **M**,
**Enter**, **Enter** to search the atlas. Try `Chalk cliffs`, `Lemon coast`,
`River terraces`, `Ochre desert` or `Blåisen glacier`. Press **Tab** to pin
the destination or **Enter** to see it on the map. Right-click the map
to go there. The atlas only names sites that fit the land on your seed.

For these particular camera positions, use the published land:

```sh
tools/fetch-land 4096 play 123 80
cmake --build build --target moppe
tools/record biomes.mp4 biomes --size 1920x1080 --sheet
```

The road survey now runs on the uplifted coastline. The original land
still works, but old routes, starting points and outing coordinates can
move. Smaller maps keep their climate and can grow local rock ledges too.
The recording presets
use cinematic lighting at full scale. On Chapel look for `traced ...
lighting rays against ... triangles` in the log. A terrain fallback is
not a hardware trace.

## Film the journeys

These are separate takes of play, cut with the game's own cameras. The
chalk and sand edits use [the reel tools](reels.md) with game sound.
The [lemon bend](orchard.md) has a free-walk option. The lakeland ride
keeps the bike on the bridge, then cuts to a second lake at sunset.

```sh
tools/reel film/biomes.toml --layout wide --cut chalk --sheet
tools/reel film/biomes.toml --layout wide --cut sand --sheet
tools/record orchard.mp4 orchard --size 1920x1080 --sound full --sheet
film/orchard orchard.mp4 lemon.mp4
tools/glacier-film ice.mp4 1920x1080
tools/lakeland build/lakeland
```

The garden and ice are local studies, smaller than the two districts.
At (45.83, 9.43) km a low shore supports three raised beds. The lane,
walls and citrus trees follow offsets from a single curve. The plot
must clear roads, other sites and water, and stay within a metre of its
starting elevation. The steeper river bank at (51.035, 4.805) km carries
the hillside houses. Follow the gaps between them up the slope. The
houses have solid walls, with no interiors.

Blåisen starts near (49.41, 38.42) km. Trace the trough west, stopping at
a rise or the foot of the mountain. Unite signed distances to successive
cross sections and clip against the valley walls, streams, homes and
paths. The same field opens the canopy, folds the fine surface and
separates blue ice from a stone apron and high snow. The two disjoint
material channels carry ice in their common part. No extra water, new
friction law or change to the erosion budget follows from this mask.

## The district sets the climate. The shore decides the shape.

The districts use shortest distances across the torus. The chalk downs
at (19, 8) km cross the z seam. The sand basin at (63.5, 37) km lies east
of the central massif. Both fade over the outer 42% of their radius.
For now these are art-directed locations for seed 123. On another seed
the same coordinates might fall in open water.

The first study made two mistakes. It treated elevation above the tide
as distance from the sea. It also raised an entire sandstone layer by
115 m, laid dunes across channels and filled the resulting ponds with
sediment from nowhere. The first dune trial put 28% of the desert core
under water. Filling it reduced that to 9%, but broke the sediment
account in [the accepted landforms plan](../planning/rfcs/0005-depositional-landforms.md).
Neither the raised layer nor the fill remains.

* **Before roads:** take the [flood and drainage survey](../research/terrain/README.md)
  of the original CPU or GPU land. Keep only ocean-connected contours.
  Measure distance to their segments across the torus. Leave the wet
  side alone. Set the foot of the chalk back 5–25 m along the dry side,
  roll the cap back into the land by 320 m and leave a gap wherever the
  catchment feeds a visible river or the survey found standing water.
  Keep 30 m clear and recover full relief at 105 m. This is an explicit
  uplift trial after erosion. Its shape belongs to the coarse surface
  so the road survey, water, distant skyline and physics can all see it.
* **After river carving:** measure again, this time to every finished
  waterline. Keep 120 m of reach in the regional readings. Positive inland
  distance is the negative of the water-positive convention in
  [Viken](shore-centers.md). Dry sand begins 12 m back from the bank
  and reaches full strength at 100 m. The same query drives tree and
  snag recruitment, material upload and fine relief. Grass reads the
  sand lane. Exposed rock, deposition and fractures decide which beds
  show through. The normal signed 8 m contact texture keeps its scale.
* **Near the rider:** the fine erosion solver reduces incision by up to
  85% in small desert washes. At 20 hectares of drainage the full rate
  returns. Chalk keeps 28% of ordinary creep across each shared edge.
  These are local changes, not changes to the CPU or GPU land bake.
  [Geometry from fields](../ideas/geometry-from-fields.md)
  and [RFC-008](../plan/rfc-008-geology-conditioned-tessellation.md) put
  small relief on the shared surface. Wind ribs compete with exposed
  shelves in `RockShelves`. The fine tile pins its border and projects
  each 4 × 4 block back to its original mean. The game and renderer get
  the same heights. This loses the first study's giant dune silhouettes;
  these are local folds, not a simulation of long-distance sand transport.

## Where the height map stops

[Terrain as structure](../ideas/terrain-as-structure.md) distinguishes
the sample lattice, the landscape's connected features and its mesh.
The [distance-field plan](signed-distance-fields.md) makes two distinct
uses of that distinction. On the large map, 2D contour offsets
drive generation. It does not yet discover persistent headlands or test
edits against a cove's escape clearance. Compare both signs of the
original and proposed shore with [the shore survey](shore-centers.md)
before promoting any edit. Reject a lost mouth or navigable passage.

The second use is solid geometry. Look inland from (19.262, 9.569) km
at water level. The sea has eaten into the foot of a projecting chalk
bed. The top of the notch can stand above open water. The old colliders
approximated the face with thousands of small boxes. Now the walker,
vehicle ground patch, scene and shadow passes share the triangles.

[Cliff tiles](../moppe/game/cliff_tiles.cc) follow the rider and the
camera separately. On the published land each spans eight fine cells,
39.0625 m. Steep banks expose rock, the tidal band cuts a recess, and
shallow water near the chalk shore can hold a detached stack. A road
below the face can set the direction of successive blasted benches.
Workers sample a signed field only where needed. [Dual Contouring](../moppe/terrain/dual_contour.hh)
fits the local tangent planes in each crossing cell. The outside ring
returns to the fine height samples. The underlying heightfield stays in
place under the ledges, so this can undercut a projection but cannot
bore through the original bank. Existing tunnel portals use their own
heightfield cutouts. See also [rock relief](rock-relief.md).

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
* **Ice near (49, 38) km.** Lower the equilibrium line on shaded faces in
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
