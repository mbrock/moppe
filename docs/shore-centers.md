# Viken, a way to the water

The [signed distance field study](signed-distance-fields.md) asks how a
place can grow out of the land around it. Here the generator starts with
a finished world. It looks for a cove with a headland, follows both back
to the same stretch of shore and tries to reach it from an existing way.
The result is a footpath, a sign, a bench facing the cove and, where the
bed allows, a jetty, sometimes with a tied boat. A living tree at the
edge of a glade can give the walk another place to stop. A second plan
tests a small change to the shape of the bank. Both run in the ordinary game.
[Where the wood meets the ground](ground-contacts.md) follows the same
idea down to the scale of a bench foot and a pile in the water.

Read [The light across the water](viken-checkpoint.md) for what the
first nine sites taught us and a proposal for the next visit.

## Which clearing should stay empty?

Run `tools/site-repair WORLD OUTPUT` with a finished fine-scale play cache
(10 km at 4096 samples works). It reads the same survey without changing
the game. Each row in the four plans represents the same commission.
The first two plans establish the brief: build on a scenic outlook, or
preserve it and choose the least wooded nearby lot. Both use a level
Hola-sized rectangle, rounded to whole cells, with a 5 m roof.

* `relocate` revisits the clearing plan before construction. Move a lot
  only if it crosses a surveyed open view or active pasture. Keep the
  original lot if no substitute fits within 300 m of the outlook. Each
  new lot must leave every other project's reserved space intact.
* `reserve` can decline. Protect all the outlooks, surveyed lines to
  water, active pasture and the centres of open spaces where a 30 m
  radius disk fits. Neither cut plus fill nor forest cover displaced
  may exceed the corresponding outlook lot. A `nan` location means
  no site passed. Compare `matched` maps for those commissions alone.

Both prefer signs of prior human use (incomplete stand recovery with
no recorded burn or current grazing). This does not establish damage.
The decisions files distinguish refusals from unresolved conflicts.

`views.csv` follows each test bearing from a trail sample at eye height
to the furthest terrain-visible water within 500 m. The planners see
different trail samples and compass bearings. A 1 means a roof crosses
the line. `forest_m` estimates how far it passes through forest cover
of at least 35% below an assumed 12 m canopy. Compare the open lines
with the whole set: a building behind trees may never enter the view.
These are correlated samples, not individual visitors or rendered frames.

## River lake landings

The 80 km CPU play world (seed 123, 4096 samples, land v14) has **36
river lakes and 36 fitted piers**. Another 20 bodies classified as lakes
carry the river straight through (`channel_like`). The flood census treats
them as channel rather than a separate destination.

The walking survey is selective. Starting `Survey.discover` at the deepest
sample of each lake with three cells of passage and 3.6 cells of smoothing,
35 lacked an attached cove and headland. Lake 202677 gave a 3,199 m walk
to a bench, but the end of that path could not support a jetty.

A boat can choose its bank. At load time `WorldPlaces` walks the connected
sheet from the outlet, using its final water level (backwater can raise it
above the spill). It starts testing banks 60 m from the outlet, fits
Viken's pier across up to 80 m of shallows and checks the
trunks and the ground under the boards. On a flat dry strand the deck can
sit 25 cm above the lake to keep the first step within 28 cm. Nothing is
cut or filled. `tools/record landings.mp4 landings` frames the actual
stages, three seconds each, in census order.

After the places build, `WorldLayout::lake_landings` gives the census ID,
outlet reach, index into `layout.stages` and berth at water level.
`Jetty::out` points from bank to lake. The skiff faces out at the berth,
opposite the tied rowboat. The survey sounds the keel and both gunwales
for 30 cm of water through 20 m beyond the bow. Follow `approach.entry`
to `approach.turn` along a 60 m lane sounded down the centre and 2.5 m
to either side, then 18 m to `berth`. In tight coves the survey retries
with a 30 m lane and quarter-cell steps along the bank. If neither works,
it tries a shallow-craft landing with 20 cm of water. `approach.clearance`
records the depth tested for both lane and berth. Only offer the skiff
30 cm landings. These soundings describe the last stretch only.

Skip `ice_on_approach` for water travel: 217256, 243001 and 244223 have
open berths but ice on the way in. On other worlds a failed fit leaves
no entry. IDs belong to one bake.

Chapel's RX 6600 XT generated different land with the same settings. Of
73 river lakes, 66 had an open 30 cm approach, two had only 20 cm and
four had ice on the approach. Lake 143756 had no fit. Its deepest sample
was 1.94 m, so maximum depth alone cannot pick a landing.

### A drainage line is no guarantee of passage

`river_lake_outlets` follows downstream reaches and intervening lakes to
the sea. Here are the eight sea reaches and the lake IDs they drain:

| Sea reach | Lakes upstream |
| --- | --- |
| 5418 | 229796, 230549, 237550, 243001, 244223 |
| 11312 | 2530, 25479, 64278, 81218, 84294, 85342, 88523, 97979, 105595, 131189, 132555, 132952 |
| 35454 | 78984 |
| 36451 | 151462, 155612, 159429 |
| 49837 | 184799, 194776, 205124 |
| 50893 | 193673, 200812, 200947, 201223, 202059, 202677, 202811, 206170 |
| 56632 | 230836 |
| 61657 | 217256, 230381, 237496 |

Seven chains cross a waterfall by `Parking::moor_on_river`'s criterion.
Even ignoring falls, ice, rocks and hull width, **none** had a continuous
5 cm deep path from the sea on the finished grid. Flood all ocean samples
through eight neighbours, wrapping both edges, where the higher of sea and
water surface minus terrain meets the depth cutoff. At 3 cm this reaches
64278, 81218, 84294, 85342, 97979, 105595 and 155612. An empty jet ski
draws 15 cm at rest. The grid test cannot tell whether momentum carries a
ski over a shoal.

`Navigator` follows roads. The river demo follows part of one downstream
course. `sound_crossing` and `steer_crossing` take a skiff across one level
sheet. An upstream expedition still needs a route through the confluences
and a check of actual passage before promising a player a destination.

## Try it

Build Moppe and run it once to finish a world. This example uses a local
80 km, 4096-sample play world. On macOS, with `uv` installed, run the
following from the checkout. Use a new directory for each study.

```sh
cmake --build build --target moppe
game=./build/moppe.app/Contents/MacOS/moppe
"$game" --seed 126 --terrain-resolution 4096 --world-size 80 \
  --window-size 640x360 --screenshot /tmp/shore-world.png
study=$(mktemp -d)/lake
tools/shore-centers ~/Library/Caches/Moppe/world-default*play-4096-126-* \
  "$study" --shelf
open "$study/index.html"
```

If the glob names multiple worlds, supply the one matching the launch.
On Linux use `./build/moppe` and the finished cache directory in the log.
The input is a directory containing `surface.arrows`, `water.arrows` and
`readings.arrows`. The output is self-contained and works offline.

* **Growing disk** follows the component of open water up to the exact
  exit radius. At the next larger radius the cove is on its own.
* **Sum of centers** takes a section from the headland to the cove. The
  table gives the interval of clearance contributed by each ancestor.
  Orange dots are all the equally near points on the original bank.
* **Fields of centers**, **Signed clearance** and **Shoreline support**
  follow 26 proposals for extending the headland. The orange landing
  disappears when the relationship fails a test.
* **Original approach** follows the path past forest stands and any
  adjoining glade. The arrow shows the view from the seat.
* **Two shallow shelves** compares the original bed with the proposed
  grading at several spacings. If the design has two parts, try each
  alone. The perspective of the seat changes with the resulting shore.

To walk freely, use the same world and one of the emitted plans.

```sh
MOPPE_SHORE_PLAN="$study/shore.plan" MOPPE_WALK=shore:seat \
  MOPPE_WALK_START_ONLY=1 MOPPE_OPENING=none MOPPE_CLOCK=12.4 \
  MOPPE_DAY=0 MOPPE_WEATHER=clear \
  "$game" --seed 126 --terrain-resolution 4096 --world-size 80
```

Press **E** to sit or stand. Substitute `shore:trail` to arrive at the
Viken sign or `shore` for the last bend. Omit `MOPPE_WALK_START_ONLY` to
let the walker follow the path and sit using ordinary controls. Substitute
`shelf.plan` to visit the reshaped bank. Removing `MOPPE_SHORE_PLAN`
removes the entire intervention. The world cache is never rewritten by
the tool and both grading and placement live only in memory.

Try `shore:tree` on this bake of seed 126. Press **E** by the pine, get
up, walk round it a little and sit again. The same seat gives a different
view. With the script running, the walker takes the seat facing the cove.

On a bank with enough depth, `shore:launch` puts the playable
skiff on the free side of the pier. Walk to the end of the boards and
press **F**. **W** opens the throttle and **A** and **D** steer. Only this
start moves the skiff. A tended pier can also have a tied rowboat.
The `shore-launch` scene in `tools/record` takes the walk and boards it.

Try `shore:mend` on a pier missing its last board. For a repeatable
example set `MOPPE_SHORE_CARE=remote` with the original seed 126 plan.
Press **E** to lift the spare, walk out to the gap and press **E** to
fit it. The same key puts it down on the way. Leave the deck and the
plank stays at the last place you could have put it down. For a film
use `tools/record` with the scene `shore-mend` and 16 seconds. Set
`MOPPE_WALK_CAMERA=quarter` to see the hands. With
`MOPPE_WALK_CAMERA=mooring` you can watch the gap close from the water.

```sh
MOPPE_SEED=126 MOPPE_SHORE_PLAN="$study/shore.plan" MOPPE_DAY=0 \
  MOPPE_WEATHER=clear MOPPE_HUD=none MOPPE_VIDEO_HEIGHT=1080 \
  tools/record /tmp/shore-walk.mp4 shore --audio --seconds 15 \
  --clock 12.4 --size 960x540 -- --world-size 80 --terrain-resolution 4096
```

[Six camera positions](../tools/shore-centers.shots) show the lake,
fork, approach and pier on this particular bake. A [second sequence
of shots](../tools/shore-pine.shots) follows the tree bench. The
[rock material study](rock-relief.md) has its own switch and cameras.

## From fork to water

The [journey player](../tools/shore-journey) is a first experiment with
the pace of travel in *Road-Trip Cinema*. Make one continuous
recording, starting at the fork. The time below includes a few seconds
at the seat on this particular walk. Allow more for a longer approach.

```sh
MOPPE_SEED=126 MOPPE_SHORE_PLAN="$study/shore.plan" MOPPE_DAY=0 \
  MOPPE_WALK=shore:trail MOPPE_SHORE_TRACE=1 MOPPE_WEATHER=clear \
  MOPPE_HUD=none MOPPE_VIDEO_HEIGHT=1080 MOPPE_CONTACT=soil \
  MOPPE_ROCK=relief tools/record "$study/trail.mp4" shore --audio \
  --clock 12.4 --size 960x540 --seconds 207 -- --world-size 80 \
  --terrain-resolution 4096 --graphics-disable motion-blur,depth-of-field \
  >"$study/walk.log" 2>&1
tools/shore-journey ~/Library/Caches/Moppe/world-default*play-4096-126-* \
  "$study" "$study/walk.log" "$study/trail.mp4"
open "$study/journey.html"
```

Keep the movies beside the page. Optionally add `--pine pine.mp4`,
`--mend mend.mp4` or `--boat launch.mp4` when generating it, using
separate takes at the same site. The player remembers the point of
departure and whether the walk was playing. Changes to time, side trips
and seeking all happen in the browser. The simulation runs at its usual
pace throughout the recording.

The [analysis](../tools/shore_centers/journey.py) samples the forest
distance along the recorded footsteps. Run the same branch finder on
each sign of this single row to pick out stretches of shade and open
ground. For the view, aim 128 rays from the recorded camera, distributed
according to the mass of the water center. Count targets within 40° of
the view axis. The hillside can hide them and eight metres of estimated
canopy can screen them. This is a rough prediction from the original
terrain. It misses individual tree trunks, small ridges and buildings.

The film slows near the stronger moments and the seats actually found
on this walk. At each point we blend the time taken per recorded second
between one and the reciprocal of the chosen cruising speed. Integrating
that curve gives the estimated running time. The entire walk is still
there at 1×.

### Comparing the live scorer

For a like-for-like check of [the game](../moppe/game/route_moments.cc),
give `woods` the recorded feet and `sightline` the recorded eye, look and
same 128 cove targets as `water_in_view`. Count repeated targets. Compare
`episodes` on both signs of the forest distance and on the water vote up
to four seconds before sitting. Allow one trace sample (0.25 s) at either
edge, 1 cm in forest depth and 0.01 in water vote. On flat tops compare
peak heights: rounding the recorded positions can move the maximum along
the plateau. The live ride has no surveyed cove and uses a forward fan.

On a new `shore:trail` recording on CPU seed 126 (80 km, 4096 samples,
cache v55), the bench at 79275, 42090 gave one glimpse. Both found
10.00–19.02 s, peaking at 15.77 s (Python 0.874, game 0.875). On a
second approach from 31504, 61211 all three wooded and two open intervals
matched to the sample. One flat peak differed by 3.25 s over less than
0.1 mm of depth. These are different banks from the GPU v51 study below.

### Cutting time between photographs

The second film keeps the moving body at recorded speed. On this walk
we kept seven passages, including the last 17.8 seconds in one take.
We shot the same route again at boot height, over the shoulder, in
three-quarter view and in profile. In between, each of forty held
photographs blends five consecutive frames with weights 1, 2, 7, 2, 1.
Hold for 11, 13 or 16 frames. Let the sound run on either side of each
cut, overlapping the two recordings by 0.6 seconds within the stills.
The map suggests moments. A person chose the shots.

To follow an edited film, add `--cut memory.mp4 shots.json` to the
command above, keeping the continuous movie as the positional argument.
Use `-o memory.html` to keep both players. Supply a JSON array with a
row per shot, for example

```json
[[0, 0, 132, "move"], [132, 183, 16, "still"], [148, 240, 40, "move"]]
```

Each row gives the start in the edit, the start in the original, the
duration in the edit and the kind of shot. Counts start at zero at
30 fps. A still consumes one source frame. Its time is the middle of
the exposure. The sequence must run forward from the start to the end
of the same walk. The map and view estimate always describe the original
take. Switch from *Photographs* to *Real time* to pick up the walk at
the place shown. When seeking into a gap the cut shows the nearest
surviving frame. Arrow keys move between stills on the route slider.

## What survives a change?

On the local GPU-grown version 51014 of seed 126, the initial cove has
radius 245.9 m and a 193.8 m exit. Its strength is 52.1 m. The headland
has just 17.3 m of strength, less than one 19.53 m sample. Treat this
as a hypothesis worth checking at other scales.

In the large disk experiment, extending by 174.5 m is the first step
that adds a full sample to both strengths. It would also displace about
805,000 m³ of water. At 233 m the cove is too small, at 291 m the passage
is too narrow and at 426 m the cove is cut off. At maximum extension
both strengths still exceed the original values. Maximizing those two
numbers would let us destroy the reason for the landing.

The playable alternative searches 52 combinations of a shallow crescent
and a lip at the neck. The chosen crescent advances the inscribed disk
26.9 m. The lip is 11.7 m in radius. Here are the changes in the two
strengths at the finest spacing, about 2.44 m.

| Change | Cove | Headland | Estimated fill |
| --- | ---: | ---: | ---: |
| Crescent alone | −1.5 m | +5.7 m | 2,439 m³ |
| Lip alone | +6.9 m | 0.0 m | 561 m³ |
| Together | +5.4 m | +5.7 m | 2,999 m³ |

The exit retains 191.7 m of clearance. The bench moves about 21 m, the
jetty turns, and the path from the same fork
changes from 1,105 to 1,101 m. Even this smaller intervention involves
thousands of cubic metres of fill. Leaving the original bank intact
is a serious alternative.

The finer samples come from bilinear interpolation of the same bed.
They test sensitivity to sampling. They supply no new terrain detail.
Fill is an integral of positive lift at the selected spacing. The lake
level stays fixed. There is no sediment budget or hydraulic simulation.

The last adjustment happens after the forest grows. On the original
bank a 3.4 m pine stands just 12.5 cm from the axis of the proposed 18 m
jetty. The builder can back up along the tread and turn the jetty onto
either tangent to the trunk's clearance circle. Its radius is the trunk
radius plus half the deck width plus room to grow. Check all the other
trees, deck and berth again and keep the least movement of the two ends.
Here the foot moves 2.75 m inland and the pier turns about 15 degrees.
It reaches water in 20 m, with 31 cm of air between bark and boards.
The reshaped bank fits a different 20 m pier on the first attempt.

## Who brings the board?

The [carpenter](../moppe/carpentry/brygga.cc) receives soundings in a
local frame. At each seam, measure both the mesh under the eye and the
ground underfoot at nine points across the deck. Check each support too.
Leave space for a 50 mm tread, a 120 mm beam and at least 22 mm of air.
Stop if the step exceeds 28 cm or the deck rises more than 65 cm above
the lake. On this bank the surface at the entrance swallowed the first
boards at the provisional 32 cm height. The fitted deck stands 57 cm
above the water with a 21 cm step.

The two ends of each cross-section can differ. Where there is little
room on dry ground, set a stone and pack the gap. Elsewhere drive a
pile below the bed. These are placed stones. Finding existing glacial
stones strong enough to build on remains open. [The contact field](
ground-contacts.md) carries the footprints into vegetation and water.

Split the way at the actual fork and look in both directions for the
quickest delivery from an inhabited village or harbour. Ignore abandoned
ways and places. Allow 5 m/s on roads, 3 on tracks, 1.4 on trails and
1 on faint paths, plus a final walk at 1.25 m/s. For a one-way journey
of *t* seconds try *M = 0.1 + 0.8 / (1 + t / 1800)*. A village a few
hundred metres away across a strait may be hours away by road. This
first estimate ignores boats, the stock of timber and the winter ice.

At *M* below 0.45 the piles lean, the plank ends split and moss enters
the seams. Below 0.25 the last tread and its walkable surface are gone.
At 0.45 or above there is a new board, rope and lamp. The comparisons
use `MOPPE_SHORE_CARE=tended` (0.9) and `MOPPE_SHORE_CARE=remote` (0.1)
with [seven matched cameras](../tools/shore-brygga.shots). Set
`MOPPE_OPENING="$PWD/tools/shore-brygga.shots"` and use the `opening`
scene in `tools/record` for 20 seconds. Omit the override to see the
consequence of the roads.

On these nine original sites, only three banks admitted piers. None
of those piers had a route to a supplier, so each got *M = 0.1*. The
three walks that **did** connect took 104–116 minutes each way and
ended on banks without piers. The tended view asks what a regular
visit could change. The route alone does not yet produce it here.

The [one-board visit](../moppe/game/shore_repair.cc) offers a third
possibility. Someone has brought one spare as far as the bank. Taking
it to the end of the pier changes a single tread. The weathering,
leaning piles, chain and estimate of future visits stay as they were.
The floor comes and goes with the plank at the bottom of the stoop.
It lives in the current session. A new start leaves the board loose
again. There is no mill, stock ledger, fastening simulation or saved
repair history yet.

## A bench around a tree

The survey names a glade and a cove. It supplies neither a tree nor a
bench angle. [The builder](../moppe/game/tree_bench.cc) looks for a
living trunk near the rim of the glade and within a short walk of the
path. It needs room under the crown, dry footing and space to stand up.
Of the trees that can carry a seat, choose the one minimizing distance
from the rim plus distance to the path.

For a trunk of radius *r*, let *d* be the plan distance to its root
minus *r*. Lay out radial boards between *d* = 0.30 m and *d* = 0.80 m.
Leave at least 60 degrees open facing the path. At each joint check the
ground, space for legs and neighbours. Keep boards at least 1.7 m from
the centre of the tread. Take the longest remaining arc if it spans at
least 120 degrees. Work in ten-degree increments and leave room for
the traveller's pack on either side. The start picks the direction
nearest the cove. In play, the nearest place on the arc decides.

The forest boundary is a threshold of canopy cover. There can be
scattered trees inside the glade. Use the rim of the inscribed disk
as a search area and check the actual stand before building.

In the original plan a pine grows 2.16 m from the path, about 160 m
before the landing. The tree alone implies a circle. The path takes out
a third of it. The resulting 24 boards stand on two curved stringers.
The rules can also leave a glade with no bench at all.

## From samples to a place

1. [Survey](../tools/shore_centers/survey.py) tries the deepest samples
   of the 24 largest wet components. `--at X Z` instead selects a wet
   sample on one lake. Follow the constant-level sheet across either
   world seam. Reject a wrapping ocean or a component that reaches the
   survey edge. The dry side is relative to this lake. Other water is
   excluded separately when checking access and grading.
2. [Fields](../tools/shore_centers/fields.py) takes the union of wet
   sample squares. The nearest point to a grid centre is an edge midpoint
   or corner. An exact Euclidean transform on a half-step lattice gives
   distance to this common boundary, positive on water. Connectivity
   uses four neighbours. The forest and dry-land transforms expand a
   halo on the torus, with a periodic point index for large gaps.
3. For each sign, reconstruct the largest path minimum from the highest
   peak. Each component above that reconstruction has a constant merge
   level *b*. Repeat inside it. The field of a branch is its reconstructed
   clearance above *b*, with maximum *R − b*. At a nested peak the local
   merge can exceed the exit to the main lake. Keep the two separate.
   The dry exterior continues through the rim. Islands can have their
   own peaks but cannot supply an attached headland.
4. Project each field to the shore, dividing ties equally. Smooth along
   each closed loop with a 3.6-cell Gaussian, normalize each distribution
   by its maximum and take their geometric mean. The search ranks pairs
   by peak overlap times the weaker strength. It requires strengths of
   at least 0.8 cell, overlap above 0.1 and an open passage of three cells
   in radius. `--passage N` specifies that radius in metres. A three-metre
   channel would be below the resolution of this world.
5. [Unfold](../tools/shore_centers/unfold.py) finds the throat on a
   shortest widest path. Each trial unions a disk with the original
   land. Match centers between steps by the integral of the lesser of
   the two fields divided by the integral of the greater. Keep the old
   open-lake witness. Reject losses of identity, connection, support,
   strength or more than 15% of the cove radius.
6. [Shelves](../tools/shore_centers/shelf.py) test fill-only grades
   with 36 cm freeboard and an 8 m transition. Choose the least coarse
   fill that raises the bed at most 2.5 m, preserves 95% of the cove
   radius, adds at least 0.2 original cell to both strengths and still
   permits access. Each other branch at least one original cell strong
   needs a distinct match retaining half its mass and losing at most
   one test sample of strength. Repeat at 1×, 2× and 4×, adding 8× when
   the result stays under 2.5 million samples. Skip overly large lakes.
7. [Approach](../tools/shore_centers/approach.py) searches the same arc
   out to half peak support. It reads both signs of forest cover, keeps
   open ground dry and makes the inside of a glade costly to cross. A
   minimum-cost route from the trail field takes slope and trees into
   account. Check the rounded corners against water, leave space beside
   the turn for the seat, and weight the visible cove field along 171
   rays from seated eye height. Forest cover estimates screening.
8. [Moppe](../moppe/game/shore_plan.cc) checks the world, terrain and
   path, joins the tread to the actual route graph and fits the deck
   and berth to the bed. The survey page ends at the coarse trail cell.
   The in-game path includes the final connection to the road. The
   forest, signs, paths, seat interaction and grading use existing game
   systems. A shallow landing can have a seat without a pier.
   The optional skiff start probes the bed from the propeller past
   the bow, across the beam and 20 m ahead. The plan-view passage
   radius by itself cannot tell us whether a boat will float.

The search may find no pair, no dry walk or no acceptable grade. Across
85 distinct bounded lakes shortlisted on five local 80 km worlds, seeds
123, 124 and 125 had no qualifying pair, 126 had two and 129 had seven.
Terrain versions and GPU evolution can change these results.

## Inspect the numbers

`fields.npz` contains signed metres, ordered boundary samples, one nearest
point per sample, the paired fields, shared support and the full compact
partition. Local coordinates are row and column in lattice steps. Add
`origin_zx`, wrap at world resolution and multiply by `cell_m` for metres.
Follow `label` through `parent` to row 0. Row 1 is the mainland exterior.
At each step subtract `merge_m` from the remaining clearance and pass the
merge level to the parent. The unpruned sum reproduces absolute clearance.

`approach.npz` carries the forest field, closest points, open clearance,
trail and cost. `shelf.json` reports the paired and individual operations.
`survey.json` is the vector atlas behind the standalone page. All generated
files belong outside the checkout.

```sh
tools/test-shore-centers.py
cmake --build build --target moppe-tests
ctest --test-dir build --output-on-failure
```
