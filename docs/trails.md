# Trail system

The Motorcycle Association plans a scenic circuit and commissions
motocross loops from its high ground. For the circuit, the system chooses a
plausible home base and a scenic reason for a loop, searches for two
distinct rides around that feature, refines the route into a smooth
alignment and reconciles it with the heightmap using bounded cut and fill.
The [downhill survey](#club-downhills) follows construction of the roads.

The result has four related but separate meanings:

- a discrete plan and directed circuit that records the searched topology;
- a continuous plan-view alignment used by grading and presentation;
- shaped terrain where construction was needed and possible;
- continuous trail and home-base influence fields used by materials and
  surface queries.

This distinction is important: the trail material covers the complete planned
circuit. Trail influence is not created only where earthworks changed the
heightmap.

## Place in world generation

World construction runs trail formation after geological evolution:

```text
geological source
  -> orogeny and erosion
  -> drainage and standing-water readings
  -> trail planning
  -> continuous alignment fitting
  -> bounded trail grading and cross-section stamping
  -> refreshed heightmap and normals
  -> trail/home-base surface fields and renderer texture
  -> roads and final water survey
  -> club bids, downhill profiles and riding surfaces
```

`TrailFormation` is the typed input to the direct `form_terrain_trails`
operation. The main implementation is
in [`trail.cc`](../moppe/terrain/trail.cc), with its public values and result
types in [`trail.hh`](../moppe/terrain/trail.hh).

## Parameters and units

The defaults describe the first leisure path:

| Parameter | Default | Meaning |
| --- | ---: | --- |
| minimum catchment | 5,000 m2 | Lower end of the useful valley-floor range |
| maximum catchment | 100,000 m2 | Upper end of the useful valley-floor range |
| minimum height above sea | 1.5 m | Keeps work off the waterline |
| path width | 12 m | Broad compacted riding core |
| shoulder blend | 8 m | Soft transition from core to natural ground |
| maximum cut | 4 m | Most any sample may be lowered from original terrain |
| maximum fill | 3 m | Most any sample may be raised from original terrain |
| designed grade | 3% | Ordinary leisure-route target and search preference |
| maximum grade | 8% | Formation target for constrained local exceptions |
| crossfall | 1% | Tread drainage toward the naturally lower side |
| grading iterations | 40 | Repeated relaxation passes around the circuit |
| home base to water | 90 m | Preferred water distance during site selection |
| home-base pad radius | 18 m | Compacted clearing around the circuit origin |
| desired circuit radius | 900 m | Scale for the scenic focus and loop |
| highland preference | 180 m above sea | Height where pioneer routes begin avoiding ascent |
| alpine avoidance | 285 m above sea | Height where the quadratic avoidance cost is strong |

Horizontal distances, cut, fill, and circuit size are physical lengths. Grade
is dimensionless rise divided by horizontal run.

## What grade means

Grade is measured **along the path**:

```text
grade = absolute elevation change / horizontal distance along the segment
```

A 5% grade climbs 5 metres over 100 horizontal metres. A path following a
contour line has 0% longitudinal grade even when the hillside under it is
steep from side to side.

Cross-slope is a different concern. The formation stamp pulls the riding
surface toward the centerline elevation, which benches the path across a
sidehill, then gives the compacted tread a 1% crossfall toward the naturally
lower side, using the loop exterior where the ground is effectively level.
That small deliberate fall lets rain cross the trail rather than collecting on
a level bench. Cut and fill limits bound the operation, so a sufficiently
steep sidehill may retain some of its original cross-slope.

The designed and maximum grades are not equivalent:

- `designed_grade` tells route search what an ordinary comfortable segment
  looks like. Exceeding it becomes progressively expensive.
- `maximum_grade` is used when estimating feasibility and when relaxing the
  chosen centerline. It is the desired local ceiling after available
  earthworks, not permission for route search to routinely use 8% slopes.

Because every height sample is limited to 4 m of cut and 3 m of fill, the
finished path can still contain grade exceptions. The report counts these
segments instead of pretending the maximum was achieved.

## 1. Planning grid and terrain readings

Planning accepts any terrain bundle containing `surface_elevation`, plus its
`DrainageGraph` and `FloodField`. A planning lattice samples the authoritative
bundle at approximately 16-metre spacing. It retains physical elevation,
distance, local slope, catchment area, and standing-water occupancy. Its
indexing always wraps.

Every coarse edge is inspected at full source resolution. Its profile records
mean grade, maximum local grade, and the best grade that could remain after
the available combined cut/fill allowance. This prevents a coarse edge from
hiding a severe wave between its endpoints.

## 2. Home-base expeditions

The system does not commit to the single highest-scoring start. It keeps up to
eight separated home-base candidates and attempts a complete expedition from
each one.

A candidate must be dry, above the minimum water clearance, and not
extraordinarily steep. A later expedition succeeds only when the complete
circuit stays on routable land. Control-site reachability uses the same
full-resolution edge profile and post-earthwork grade limit as route search,
so an anchor is never declared reachable by a looser proxy that A* will later
reject. The candidate score prefers:

- a useful distance from water;
- locally flat ground;
- nearby shelter rather than total exposure;
- distant relief that gives the place a view;
- lower elevations over unnecessarily alpine camps.

On a toroidal world, the base also stays away from the arbitrary map seam so
the circuit reads as one loop on the minimap.

Each expedition chooses a scenic focus at roughly the desired circuit radius.
Water and strong local relief make good focuses, but elevation is priced
separately: a mountain may provide the view without requiring the trail to
visit its summit. Four control sites then state the intended topology: home
base, left flank, far side, and right flank. Their placement also prefers the
lower available ground around the feature.

## 3. Route search

The two halves of the circuit are heading-aware A* searches over eight-neighbor
terrain states:

```text
home -> left flank -> far side
home -> right flank -> far side
```

The second half is reversed and joined to the first, producing one directed
cycle. Avoidance masks discourage the second half from reusing the first
except near their shared endpoints. The planner first asks for one coarse cell
of clearance between the arms. If a narrow pass cannot provide that much
space, it retries while excluding the occupied centerline cells themselves;
the two arms remain distinct without pretending that buildable land beside an
existing trail is impassable.

An edge is rejected when it is wet, outside the allowed corridor, or remains
far too steep even after the available earthwork allowance. Edges that remain
feasible are priced by:

- longitudinal grade relative to the 3% design target;
- absolute earthwork required beyond that target;
- any residual excess over the 8% maximum;
- abrupt heading changes;
- unnecessarily large detours;
- departure from the preferred catchment range;
- highland and alpine exposure;
- proximity to the arbitrary torus chart edge.

The elevation policy is deliberately progressive rather than a hard wall.
Below 180 metres above sea it contributes no cost. Above that point it rises
quadratically, reaching a strong avoidance weight at 285 metres and continuing
to increase beyond it. The default world's gently sloped snow begins at about
308 metres above sea, so an ordinary pioneer circuit should turn toward a low
pass before entering persistent snow. A high saddle remains possible when the
geography offers no credible lower connection; generation does not fail merely
because the terrain is mountainous.

Construction capacity and route desirability are deliberately separate.
Maximum cut plus fill determines whether an edge might be buildable, but a
larger construction budget does not discount the cost of choosing a steep
edge. This keeps added engineering capability from making contour-following
routes less attractive.

Completed expeditions are scored as whole loops. The best successful loop is
expanded back to source-grid cells. Expansion must produce a continuous
cycle of neighboring cells. If rasterization revisits a cell, chronological
loop erasure removes the enclosed detour at that cell and preserves an
adjacent simple cycle instead of skipping the repeated cell and splicing a
jump into the route.

The chosen planning loop also becomes a periodic cubic Hermite alignment in
physical world coordinates. Its damped tangents round the eight-way A*
corners without the larger overshoot of an unconstrained interpolating spline.
The curve is sampled at approximately two-metre spacing and kept in an
unwrapped coordinate chart, so the toroidal seam cannot introduce a false
bend. A* therefore chooses the buildable corridor; the alignment defines the
trail that is intentionally built inside it.

## 4. Plan and network

`TrailPlan` retains the decisions:

- `home_base` and `scenic_focus`;
- the four control sites;
- the ordered circuit cells.

`TrailNetwork` retains that one connected ordered circuit directly. Successive
cells, including the final return to the first, are adjacent by construction.
It also owns `TrailAlignment`, the densely sampled continuous loop and its
physical arc length.

The discrete graph remains useful independently of rendering. The alignment
supplies circuit length, spawn heading, the minimap curve, and the opening
cinematic route.

## 5. Grading and earthworks

Formation samples the pre-trail terrain along the continuous alignment. For
40 iterations, neighboring arc-length samples whose elevation difference
exceeds the 8% target move halfway toward compliance. Every sample remains
clamped to its own original elevation plus the fill allowance or minus the cut
allowance.

Each nearby heightmap sample then finds its nearest point on the alignment and
interpolates the relaxed vertical profile there. The formation pass samples
the natural ground on both sides of every alignment segment and lowers the
target by 1 centimetre per metre toward the lower side. This crossfall is
clamped to the authored tread width even when a coarse preview widens the
construction stamp. The shoulder smoothly blends back to the original
surface. Standing-water cells are never shaped. The result retains a physical
`earthwork_delta_m` layer relative to the pre-trail terrain while also
materializing the composed heightmap used by the current renderer and physics.

At coarse preview resolutions, the effective half-width is at least slightly
more than one terrain cell. This preserves a continuous ribbon, but it also
means preview images may show a path wider than the nominal 12 metres.

`TrailFormationReport` records what actually happened:

- centerline and shaped-cell counts;
- connected components and circuit length;
- cut and fill volumes;
- mean and maximum centerline grade;
- number of segments above the maximum-grade target;
- maximum centerline height above sea;
- mean and maximum absolute terrain change.

## 6. Influence fields and materials

Planning samples two continuous scalar fields independently of whether a
cell's height changed:

- `trail_influence` covers the full circuit with a solid core and soft
  shoulders;
- `home_base_influence` is a separate radial field for the origin clearing.

Trail influence is the authored cross-section evaluated from distance to the
continuous alignment, rather than a union of disks around raster circuit
cells. The construction stamp may still widen its geometric core to one
heightmap cell at coarse resolutions for collision continuity; the material
footprint retains the requested physical width.

These fields are stored together as the typed `TrailUseMap` on
`TrailNetwork`. Completed-world analysis joins that bundle into
`map::SurfaceReadings` over the same seam-free torus domain. Presentation
writes them into the R and G channels of one `RG16Float` terrain texture.

On the 80 km map one terrain cell is almost 20 m across. The formation
can clear that much ground. Tyres leave a much narrower mark.
`RoadSurface::add_circuit` follows the complete loop, including the
closing leg across a map seam. It gives the terrain shader a tangent,
distance along the trail and signed distance across a 2.8 m tread.
At this scale the coarse field still describes the clearing. The
inscribed trail supplies the dirt, wear and ragged edge. At a race
crossing the graded bench keeps its height through the full cut and fill.

## Rounding a hillside

The route planner chooses which way round the hill. Before benching a
trail or a faint path, fit a circular arc tangent to each pair of legs.
Keep both ends, meeting places and forks fixed. A switchback needs
enough of the common leg left for the next turn. Try a tighter radius
if the arc cuts too deeply into the hillside or touches standing water.
Where even that fails, keep the survey. Leave structures with surveyed
abutments alone.

At wheel scale the terrain shader and the ground probe bend the short
chords through their shared tangents. The maximum sideways shift on a
path is 37 cm. Check both ends of a chord, including the case where
only one end bends. A bend which ends at a fork should ease into it
without moving the fork.

## From survey to grit

Look at the same margin from down the hill, from the saddle and from
the height of the hub. On the high side, soil collects behind the
roots. Downhill the same path drains. A tread with years of use can
remain clear even after people stop tending it. The two numbers in
`RoadSurface` describe passage and upkeep separately.

- [The section](../moppe/renderer/shaders/world/tread.lisp) measures
  signed distance from the fluctuating edge. A pair of lobes takes
  a bite out of the bank and builds a lip outside it. Stones, the
  roots exposed in the cut and last year's leaves use that margin.
  [The bank](../moppe/renderer/shaders/world/bank-fibres.lisp) can
  catch twigs, needles and folded leaves in the same 125 mm cells.
  A leaf takes three of the eight stems, for the blade, stalk and
  midrib. The contact grid carries one small occluder beneath the
  broad fold. At the road, fit that litter to the crossfall and let
  it collect on both sides of the broken seal.
- The survey also records the passage that made the line. A bike
  leaves one track, a drive or rally stage a pair. A faint desire
  path or the walk from parking to a gate holds alternating heel and
  forefoot impressions. Each presses a rounded rectangle into the
  soil. Spread 40% of its volume over 1.69 times the area and compact
  the rest. The transverse bars shift pressure from front to back.
  Their odd profile leaves both volumes unchanged. The signed height
  and its derivative include those bars. Local moisture and use govern
  which prints survive. On a private drive, wheel impressions fade
  before the survey ends and the distance field turns radial.
  The public and private routes can share widths and keep different
  histories. Check the packed record with `journeys_leave`.
- On a household drive, the two wheel tracks wander together. Between
  them a broken crown of sod protects the roots. Give a surviving
  clump 11–24 mm of height at the centre, falling away as
  *(1 − (x/w)²)²* to meet the hard ground with a level tangent at
  half-width *w*. The same section lifts the loose chips, shoots and
  fallen leaves. A plantain uses the eight stems of one tuft for
  eight broad folded leaves. A fresh tyre sinks the roots with the
  soil and presses the leaves down.
- [The material samples](../moppe/render/ground_detail.cc) cover a
  metre of gravel and a quarter metre of fines. Each chip has an
  exposed and a buried volume. The matrix gives up the volume proud
  of grade. In the turf, stems occupy part of the measured soil
  column. The filtered height, slope and light response come from
  those same columns. Check the integral before and after packing.
- [Near the eye](../moppe/renderer/world/tread_tiles.hh), subdivide
  the survey quads and displace the resulting vertices. Shared edges
  collapse to the same samples. Each quad keeps its parent's diagonal.
  On an ungraded drive the parent is the pasture itself. Groups of
  eight by eight control points share the elevations at its corners.
  Survey the path once there. Use the same triangle to place both
  grain and light. Where the directions disagree at a fork, ease back
  into the surface the material cache saw. The earthwork below the
  road shoulder carries both the drive and the walk. Read those same
  three field controls across the break of slope and keep the road's
  support underneath. Near the edge let the shoulder gravel take over.
  Start with four corners per quad and allow an extra *h*²/32 vertices.
  Here *h* is the scene height before temporal upsampling, clamped to
  384–2,048 rows. Halving both dimensions leaves a quarter as many
  pixels for the fine triangles. One frame admits up to 24,576
  survey controls and 131,072 vertices in all. Increased demand relaxes
  the tolerance across the view. The distant survey remains intact.
- [A ridden bike](../moppe/game/game_session_bike.cc) leaves a fresh
  print from its rear wheel. Joint load, wheel size, slip, wear and the
  bearing material set the section. On a straight pass with half-width
  *w*, depth *D* and berm height *B*, the cross-sectional areas of the
  rut and both lips are 16*wD*/15 and 16*wB*/15. Pore volume accounts
  for the difference. Rubber blocks redistribute fines within a pitch.
  The shape follows the blocks on the model. The deepest blocks tear
  through the grass on a drive and reveal the earth below.
  The rear wheel also pays for that work. Approximate the mean
  pressure during compaction by half the final contact pressure and
  use a quarter of that final pressure to push loose soil aside.
  Multiply each by its area to get work per metre. Apply the result
  against the rolling direction on the ground, scaling with each
  substep's measured rear load. Both the 2.5% load limit and the
  0.15 m/s² deceleration limit are tuning choices. Test the estimate
  against an integrated section with `tyre_ruts` and compare forward,
  reverse, stopped and airborne coasts with `rigid_bike_yielding`.

The visible history of traffic is generated. The fresh contact record
holds up to 64 short segments over roughly 20 m of the current ride.
It ends at a jump, a change of machine or a teleport. The resulting
microrelief casts shadows. Collisions still follow the load-bearing
survey. This is a local surface model. It does not save topsoil edits
to the world or simulate the motion of every grain.

For a matched inspection set `MOPPE_TREAD_TILES=0` to render the
ordinary survey with its surface shading. `MOPPE_TREAD_REPORT=1`
prints the actual control and vertex counts. `MOPPE_NHAL_TIMINGS=1`
with `MOPPE_NHAL_SCENE_BREAKDOWN=1` separates the tread, pasture,
near ground, distant ground and ordinary ribbons. Run again without
pass breaks before quoting frame times. Splitting changes how much
of the hidden ground the GPU must shade.

Ride far enough to cross a fine terrain tile. With
`MOPPE_NHAL_TIMINGS=frames MOPPE_METAL_FRAME_COSTS=1`, watch the
`terrain material cache` pass and the worst whole frame together.
A shift of the fine window changes two strips and the ground that
blends into them. Even if their slots are empty, each strip changes
the fade in its neighbour. Half a tile covers the 42% window fade,
the 35% neighbour taper and the fine normal stencil. The near sheets
should keep their samples under the bike across the boundary.
Check both travel directions with `material_cache_follows`.

## Where the pavement ends

The road grader leaves 65 mm of asphalt over an 80 mm stone course.
To keep that from ending in a kerb, it brings part of the outer
shoulder back against the broken face. The height varies along each
side. There is a shortcut for keeping the accounts straight. A smooth
cubic fall has the same area as a step at its midpoint. Subtract the
borrowed thickness on the long fall, add it and the new fill on the
short one and subtract the fill on the bevel. Balance those three
areas at each station. The shoulder still drains outwards.

[RoadSurface](../moppe/terrain/road_surface.cc) gives this section to
the tyres and to a walker. The [ribbon](../moppe/renderer/shaders/world/terrain.lisp)
uses one interval for the 110 mm bevel, four across the gravel and
three where the bank meets the ground. Up close, the asphalt breaks
within the bevel. The stones along its foot sit on the same section.
Bridge decks span the whole width and stay flush.

Look along the gravel at the foot of the break. Take the thickness
left above the fill as *h*, and the distance out from that broken edge
as *d*. On a level shoulder the visible fraction of diffuse sky is
*(1 + d / √(d² + h²)) / 2*. Check the sun separately. A ray can clear
the face at noon and strike it as the sun drops across the road.
Check both sides, the foot of a rising bridge and the two inner
corners of a junction. The line of shade follows the face as it chips.

The [driving line](../moppe/terrain/pavement.hh) sets where repeated
loads squeeze the bitumen aside. A road narrower than 5.7 m carries
one pair of wheel paths. Wider roads have a pair each way. Both wheels
wander together, 1.52 m apart. For each tyre, subtract a quartic hollow
twice as deep as the same shape spread twice as wide. The area balances
even when the two tyres leave different depths. The ridges fall away
over 29 cm on either side. At close range the triangles replace just
the interpolated wheel displacement. They keep the camber, frost heave
and joins from the surveyed road.

At a paved junction, round the inside of the turn by taking a smooth
minimum of the two signed distances to the sealed edges. Limit the
extra width to the gravel already raised by the apron. Carry the line
round that corner and stop the side road's dashes short of the through
lane. The grader removes the old hollows. On the shared crown the
next wheels polish the stone along arcs tangent to both roads. The
turning traces describe wear in the finish. The height under the tyre
still comes from the common surveyed apron.

Rain can fill the low side of a wheel path. Measure the available head
to the lower ridge, taking out the camber, the fall along the road and
the local stone height. Drop rings live in that film and fade as their
wavelength falls below the pixel footprint. This estimates drainage at
the current rainfall. Water volume is not carried between frames.

The [wearing course](../moppe/render/ground_detail.cc) has a physical
sample of its upper 16 mm. Pack a half-metre square with angular stone.
Rolling a crown down into the mastic changes the exposed volume by the
amount added to its buried heel. Lay a second sample of paint over
those same peaks and hollows. Keep the amount rubbed off separately.
Thickness, grade and film coverage all survive filtering. The
[pavement shader](../moppe/renderer/shaders/world/pavement.lisp)
uses the two samples for both displacement and light. Its dashes and
transverse breaks use a short station within the survey chord so their
edges hold still even after many kilometres.

Check the packed volumes and grades with `wearing_course`, cross sections
with `paved_surface`, wheel paths with `paved_wheel_paths` and near
geometry with `tread_tiles`. When comparing
shots use both a view across the face from the shoulder and a view
along it from the lane. Look for an even drop, repeating islands of
paint or a gravel ridge that carries across a junction.

## From road to doorstep

At Fukušima, Kalna and the sauna, keep the points where people actually
need to arrive. Between them a walker can cut a corner by up to 25 cm
where the survey allows it. Check each chord of the rounded bend before
sampling the ground for the walk. Give the painted path the same line.
The renderer can skip redundant stations on a straight, level stretch.
Keep the stations on either side of a bend and every graded sample.

A road and a footpath make two different choices about the verge. The
road has to hold the ground out to the foot of its earthworks. Grass
and exposed soil meet at the edge of the tread. Carry the dirt right
up to the shoulder, especially at a short pull-in. On an 80 km map one
lookup cell can contain most of a garden. Check every arm in that cell
even if the driveway went in last.

A drive starts on the public way. At the first station, project the
distance to the near shoulder along the exit chord. On an oblique
approach it can take several metres to cross that shoulder. Store
the distance in the top byte of the passage record. Check it across
the map seam with `driveway_turns_begin`.

At a forest track look for two openings in the grass, one left and
one right. The assumed turning radius is 4.2 m and the wheels are
1.6 m apart. Measure from both pairs of arcs. Where they overlap,
the grass gives way and the small stones collect outside the most
travelled lines. On a wider road the opening moves towards the verge.
The surface and vegetation use the first chord of the drive as their
common tangent. The through road still supports the wheels.

## Club downhills

The club uses the scenic circuit for access. Each race has its own descent
and climb joined by two banked 43 m radius turns. On flat or wet land the
club may build nothing. [The planner](../moppe/terrain/downhill.cc) samples
chords from 285 m upwards along up to 650 m of trail. It tries shallow and
wide S bends on each side, rejecting conflicts with public ways, water,
excessive cuts and steep approaches.

The 6.8 m bench carries two shallow ruts. The banks rise at up to 26%,
with a slight reverse camber through the uphill weave. The survey samples
every 2 m and smooths through the starting fork. Rollers and whoops lead
into at least three jumps each way. Downhill the club shapes tabletops,
doubles and triples. It shortens the gaps on the climb and raises the
landing on step-ups. For each jump it tests several heights. A point mass
loses speed on the climb, leaves on the face tangent and must intersect the
back slope at a tolerable impact speed without missing the bend. The deck
is continuous so a slower bike can roll over. This is a feasibility test.
During play both tyres meet the same profile the renderer draws, and the
bike's springs, traction, speed and rider input determine the actual flight.

Use the slope of that same bank and its two ruts for the light on the
racing surface. Ease back to the terrain normals at the edges. Read the
width from the survey so the wider rally stage gets its whole bank.

Where the climb crosses a descent, its dirt track meets the edge of the
racing line. The terrain and both tyres follow the surveyed cross section
all the way to the foot of the bank. This keeps the takeoff intact even
when the climb crosses the lip of a jump.

The two-metre stations set the heights and the race clock. Between them
[RoadSurface](../moppe/terrain/road_surface.cc) and the
[terrain shaders](../moppe/renderer/shaders/world/terrain.lisp) use the
same cubic bend and its normal. The bank takes its tilt from that section
alone. Blending the height of every nearby arm is useful where two steep
walking paths cross. On the inside of a hairpin that would measure a
wheel's distance from several different endpoints and twist the track.

### How the club pays for it

Work is priced in cubic metres of equivalent earthmoving. These are game
design parameters. Dues cover 14,500 m³. The busiest maintained approach
within 600 m of camp contributes 1,000 m³ per unit of road traffic, up to 18.
Traffic counts journeys between places in the existing road simulation.
A disused road contributes nothing. The club makes this decision when the
world is assembled, with no recurring charge to the player.

The crew can scrape up to 25 cm of local soil from the bed. The survey
integrates cut and fill at the centre and each edge. The bill adds cut,
fill, an extra charge for imported fill and 0.35 m³ per metre to clear and
maintain the run. The club ranks bids by drop, adds six metres of value
per jump and deducts a metre per 140 m³ of work.
It accepts positive bids in that order while funds last and keeps competing
lines at least about 35 m apart.

The game derives the runs from the finished terrain, water and roads on
both fresh builds and cache loads. The same RoadSurface supplies ground
heights for Box3D, the near terrain and surface clearance. The runs affect
the multiplayer world tag. They add no through routes to road traffic.
Each rider's stopwatch counts signed progress around the loop. A forward
gate crossing after a full circuit splits the tick between the old and new
laps. The existing landing score supplies the clean jump count.

## Runtime consumers

After generation, the game uses the trail system in several places:

- Each start has a Swedish name, an orange checkered map flag and a
  matching overhead gate. Search accepts the name or `downhill N`.
- The club follows the shorter arc of the formed circuit from a live
  road crossing, or from home where no road meets the trail. Fingerposts
  mark the approach and the fork. The motocross navigator routes via
  this crossing rather than leaving the road nearest the finish.
- A map jump to a start aligns a bike with the descent.
- A flag marks the base clearing.
- The lower-left minimap draws the smooth alignment, home base, player
  position, and heading on sufficiently large displays.
- The opening drone cinematic begins with a high oblique trail reveal, sweeps
  across the first half of the circuit, and then continues to the valley,
  waterfall or lake, saddle, peak, and arrival beats.

The relevant runtime code is in
[`game_world.cc`](../moppe/game/game_world.cc) and
[`heads_up.cc`](../moppe/game/heads_up.cc), while the flyover planner lives in
[`cinematic_flight.cc`](../moppe/game/cinematic_flight.cc). The trail material
is in [`terrain.lisp`](../moppe/renderer/shaders/world/terrain.lisp).

## Inspection and verification

The game logs the number of centerline cells, circuit length, home base, scenic
focus, and cinematic landmark order during startup.

Useful interactive and deterministic checks are:

```sh
cmake --build build --target moppe-tests
./build/moppe-tests downhill
ctest --test-dir build --output-on-failure
MOPPE_DOWNHILL_TRACE=1 tools/record /tmp/run.mp4 downhill --seconds 18
MOPPE_SEED=129 MOPPE_DOWNHILL=1 MOPPE_RIDE_CAMERA=lip MOPPE_WEATHER=fair \
  tools/record /tmp/crossing.mp4 downhill --clock 11 --start 3 --seconds 5
```

The second recording looks across the first jump. Check the landing just
past the orange takeoff flags.

Trail tests cover deterministic bounded earthworks, connected graph and
material footprints, dry-water behavior, control-site reachability, circuit
continuity, and the trail-first cinematic. Downhill tests also take a real
bike over a generated course from rest with throttle alone. In a traced
recording, `MX` rows give station index, x, z, built and original heights
in metres. `RIDE` rows give seconds, nearest station, distance to that
station, speed in m/s, seconds airborne and rider elevation. The game also
logs individual scored impacts and the time across the finish.

## Current boundaries

- There is one planned leisure circuit. Each motocross loop starts and
  finishes near a fork on this circuit.
- Grade is longitudinal. Cross-slope is benched and given a drainage crossfall,
  but the resulting cross-slope is not yet separately constrained or reported.
- Maximum grade can have reported exceptions when cut/fill limits cannot
  reconcile the terrain.
- Alpine avoidance is a strong preference, not an absolute elevation ban.
- The influence mask marks the complete planned path; the separate earthwork
  delta encodes the amount and sign of construction.
- Wet cells are excluded from shaping and influence stamping, so the system
  does not build bridges, causeways, or snow-specific trails.
- The downhill survey predicts jumps before construction. Suspension
  travel, weather and the player's line can change the landing. The
  designer does not optimize the main circuit for stunts.
