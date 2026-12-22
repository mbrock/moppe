# Forest LOD: continuous organisms into a continuous stand

The GPU chooses between individual trees, groups of crowns and a
continuous canopy. [The forest route](../tools/forest.shots) exercises
the transitions on a pullback, a dive, a cut to another valley and a
flight across the treeline. The geometry lives in
`render/tree_archetypes.cc`. The [crown route](../tools/crowns.shots)
looks across the autumn forest from just above the trees. The first
descent reveals changes in the outlines against the distant canopy.
[ForestPass](../moppe/renderer/world/forest_pass.cc) runs one sequence
of camera draws. The individual voxel experiment and the intermediate
ray-marched canopy are retired. The occupancy masks in the stand still
describe how groups of crowns shade one another.

## One lens across the forest

[`SceneLod`](../moppe/render/scene_lod.hh) smooths changes in the internal
render height over several frames. A zoom changes the projection immediately
and a camera cut resets the filter. The grass, shrubs, individual trees,
stand bricks and far canopy read the same result. This matters when dynamic
resolution drops a step during a ride. If the next tier uses the raw height,
it can stop drawing before its partner has arrived.

The frame's `view-right.w` carries twice the filtered focal length in pixels,
the same convention as the forest cull's lens times height. Keep the actual
scene dimensions for sampling and antialiasing. The shrub silhouettes can
use up to the last few pixels recovered by temporal reconstruction, with a
floor of 70% of the output height. The finer leaves use the scene budget.
See [ground cover](nhal.md#ground-cover-and-falling-leaves) for the other
plants.

## Individual trees share geometry

`forest-cull` groups visible trees into indirect draws by species (7),
variant (3) and camera tier (5). The projected size of the tree and a
stable variation from its ID stagger the transitions. Two adjacent
tiers can draw the same tree with complementary pixel coverage. The
first instance always fits. Extra instances reserve space in the
remaining capacity of the visible buffer. If that space runs out,
each remaining tree draws once at its nearer match.

* Tier 4 is a spruce within some 13 to 30 m, by lens. Each bough is a
  limb with side twigs and hanging combs of its own, cut from
  the finer needles of `build_shoot_atlas`. Other species have no tier 4.
* Tier 3 draws trunks and branches followed by cutout leaf and needle
  sprays. The wind settles before the handoff so the shapes line up.
* Tier 2 folds the same sprays into two-sided triangles, reusing their
  vertices with a simpler stem. The core of each spray's texture
  breaks up the outline while the crown is large enough on screen.
* Tiers 1 and 0 share one reduced index list. For each bough the
  mesh builder chooses one or two triangles from that bough's tips
  to approximate its projected area along all three axes. This keeps
  the view from overhead as well as both side views. Tier 0 dissolves
  into the stand. A typical 4.2 m crown transfers between 10.2 and
  6.15 scene pixels across. [The shader](../moppe/renderer/shaders/world/forest.lisp)
  clamps the start to 338–660 m and the end to 550–1020 m to keep
  the transition inside the streaming radius across display sizes.

Nearby trees also draw a ground-hugging root contact skirt. Their
centres sample the same refined terrain triangle as the walker's feet.
Only the root flare shears to its slope. The sun uses folded boughs
nearby and double cones farther out. These are
[shadow casters](nhal.md#forest-detail-and-shadows), separate from the
camera's choice of detail.

## Stand rings cover missing tiles and distant trees

The [stand culler](../moppe/renderer/shaders/world/stand_bricks.lisp)
samples the world's vegetation and height fields on nested
16, 32 and 64 m grids. Each 64-byte record describes 16 columns of
overlapping crowns. Each column keeps a species, a top height in
sixteenths of the local height range and four occupancy bits for
self-shadowing. The height is relative to the fitted slope. Water
rejection uses the ground at the sample. The coarser grids retain a
subset of the finer sample positions, and adjacent grids compute the
same transition at their shared parent. A continuous canopy takes over
at the outer edge. These are representative groups. An individual
streamed tree has no guaranteed counterpart in the stand.

Each column draws two triangles. At startup `render/crown_atlas.cc`
projects the folded boughs from the side and above. Four views of
each stand species share a 256 × 256 texture. Each view records the
silhouette and the exposure of the outer sprays, premultiplied by
coverage so the colour holds at small sizes. Four levels down to
8 × 8 per view cost 340 KiB in total. The stand blends between side
and overhead views as the camera climbs. The inner ring extends the
same geometry down to the ground for visible trunks.

The two cullers read the same 32 × 32 table of tile availability.
It indexes unwrapped coordinates around the eye, even across a map
seam. Unloaded tiles keep their stand. Resident clearings can retire
it. A camera jump outside the resident window primes the foreground
out to 288 m while the other arrivals fade in over 18 frames. Normal
motion retains the regular streaming budget. A terrain refinement that
replaces an existing tile does not restart this fade.

## The outer ring dissolves into a continuous canopy

The outer radius is 5.3 times the scene focal scale, clamped to
1870–7600 m. Across the last 16% of that radius, the stand and
[macro canopy](../moppe/renderer/shaders/world/far_canopy.lisp) use
complementary pixel masks. The canopy follows the same triangles and
morph as the terrain beneath it so the ground cannot cut through it
as detail changes. A repeating 128 m tile supplies crown normals,
ambient occlusion and smoothed height. The stand rasters supply local
density, height and species mix.

## Historical Metal renderer (September 2026)

The Metal bough forest described below was removed in October.
For the population argument see
[forest density and aggregates](forest-density-and-aggregates.md).

### The bet

No individual tree mesh exists in CPU or GPU memory. Every frame, the object
stage chooses each organism's detail from its projected size and the mesh
stage grows boughs, tufts, and blades from a seed (Kuth et al. 2025,
"Real-Time GPU Tree Generation", HPG; Sheaf `#EDURTK`, notes `#6S29CJ`). The
memory saving is the headline but not the point: because nothing is retained,
detail can be exactly right for the current frame and vary continuously.

Individual identity is not continuous below a few crown pixels, however. A
retained RGBA moment texture therefore records the closure, height interval,
and moisture of the actual forest population. A second texture partitions the
same conserved optical depth into four crown-height strata. A separate mesh
stage evaluates those strata as a finite population volume. The two paths
overlap in projected crown space; this is one population changing
representation, not a second forest behind the first.

The costs are structural: individual generation is paid every frame even when
the camera is still, stability of every generation input becomes a discipline
instead of a given, and ray tracing would need per-frame
acceleration-structure rebuilds.

### Principles, each learned the hard way

1. **Transitions finish while the tree is small in the frame.** The bough
   ramp saturates by ninety projected scene pixels -- about a tenth of the
   frame's height at the game lens. Perception sets this point, not
   geometry: the rider's eye is exquisitely sensitive to elements appearing
   on a tree large enough to watch. When the ramp saturated at three
   hundred scene pixels, crowns were still assembling while filling a third
   of the screen, and the forest read as morphing. Beware the unit trap
   that hid this: LOD thresholds are computed in *scene* pixels, which at
   the default half render scale understate perceived size by 2x.

2. **Completion distance must be size-invariant.** A pixel ramp alone makes
   completion distance proportional to tree height, so saplings finish
   growing only when the walker stands beside them. A short tree's measure
   is boosted (`forest_bough_measure`, factor `clamp(22.5/h, 1, 4.5)`) so
   every tree completes near the same distance.

3. **Conservation of foliage.** A crown must never thin with distance;
   distance changes representation, never mass. Removed boughs move a bounded
   share of their area into survivors (`min(sqrt(63/count), 1.22)` widening);
   the twenty-one-bough floor carries the rest. Stations within a bough
   subdivide continuous ribbons, so their number changes curvature rather
   than optical area and needs no width boost. The floor complement stands at
   full growth (a permanently half-grown bough leaks mass).

4. **Fill evenly; the silhouette is sacred.** The first nine ranks sketch
   the whole silhouette, one bough per whorl bottom-to-top. Later ranks add
   one spoke per whorl per round, top whorl first, with consecutive
   arrivals in a whorl landing on opposite azimuths. Bottom-up fill read as
   the tree growing taller against the sky; consecutive spokes read as a
   lopsided branch; region-by-region completion reads as construction.

5. **Growth is imperceptible per frame.** Boughs grow in from nothing over
   a count window scaled by their size (large low boughs over many ranks,
   small high ones over few), and a per-individual threshold
   (`forest_lod_threshold`) staggers every boundary so a stand never
   crosses one on the same frame.

### Mechanisms

- Projected size comes from the centre's clamped view depth, not endpoint
  projection (endpoints collapse discontinuously when root or tip crosses
  the camera plane). The frustum bound must contain the whole organism
  (`0.55h + 1.4 crown`), or passing trees vanish while filling the screen.
- Conifer tiers form one nested error hierarchy. Below sixteen threshold
  *crown* pixels, coarse tetrahedral envelopes carry the first twenty-one
  stable bough axes. From sixteen to twenty-eight crown pixels their cross
  sections contract by the square root of their remaining area while nested
  bough ribbons receive the complement; the stem grows over the same
  interval. Rank, azimuth, length, and droop are identical on both sides. The
  boughs themselves use one stable thirty-two-sample sequence: the far tier
  uses stations `{0,8,16,31}`, the middle tier every fourth station plus
  endpoint 31, and the hero tier twenty-four distributed stations. Four
  vertices at each station form two crossed continuous ribbons along the
  bough: they have finite support above, below, and across the axis, but
  never become disconnected triangular particles. Finer stations begin as
  exact subdivisions of the coarser curve and bend toward their final stable
  positions over the tier interval. New stations begin on their coarser
  segment and existing stations never move; hero station 28, which the
  middle tier lacks, also grows from the 24-to-31 segment. Thus proxy,
  bough, and branchlet are refinements of one organism rather than three
  meshes exchanged at thresholds.
- Station tier is a per-bough projected-error decision, not a whole-tree
  one. Refinement moves a station by a few percent of its bough's length, so
  it becomes visible at the same projected *bough* length everywhere: the
  middle tier arrives over 21--28.5 threshold pixels of bough length and the
  hero over 34--45.5, exactly where the former whole-tree schedule (55--75
  and 90--120 tree pixels) refined the longest skirt bough. Short leader
  boughs keep coarse stations until they are equally large; the former
  schedule spent twenty-four stations on four-pixel leaders. One object SIMD
  group classifies an organism's ranks and compacts them by tier with prefix
  sums, so a meshlet packs eight far, four middle, or one hero bough (128,
  128, and 96 vertices). One SIMD group then builds the meshlet's organism
  frame and at most thirty-two stations -- axis point, ribbon half-widths,
  normals, and the wind now and one frame ago -- in threadgroup memory; all
  threads only expand ribbon edges and project them. Wind is evaluated at the
  station axis, so a ribbon cross-section moves rigidly. Two hero boughs per
  meshlet would still cross the silent 16 KB mesh-output ceiling.
- Individual retirement is based on projected *crown width*, not full tree
  height. Stand response and identity transfer share one broad
  eight-to-thirty-two-pixel interval, but identity transfers only where a
  24-metre filtered closure says the organisms actually form a stand. The old
  later retirement left solid cone proxies in front of an already complete
  population field. Foliage contracts toward the crown top and wood
  toward the root as that transfer proceeds; open woodland keeps its real
  silhouettes through their final seed-staggered four-to-5.2-pixel fade.
  Thus sparse trees never dissolve into a false sheet and a closed stand does
  not retain a forest of unrepeatable spikes. A retiring organism's detail
  follows its contracted image, so a crown carrying a third of its identity
  receives a third of a tree's bough resolution rather than a hero assembly
  scaled into the canopy roof. An organism whose identity has fully
  transferred has no extent: the object stage emits nothing for it, and the
  candidate filter skips it using the same shared transfer constants.
- The stand object stage samples actual terrain height before projecting a
  patch. Its LOD distance is three-dimensional, so a glider above a stand and
  a walker beside it do not receive different rules disguised as the same
  distance. Horizontal distance only bounds the finite work window.
- Aggregate geometry is a world-stable nested population lattice inside
  24-metre dispatch patches. Each tree contributes separately normalized
  Gaussian footprints to four height strata: broad lower boughs, two middle
  bands, and a narrow leader. Their areas sum to the same projected crown area
  that produced closure. A four-metre child partition is authoritative while
  its cells exceed 3.5 scene pixels; between 3.5 and 2 pixels, all thirty-six
  children and all nine eight-metre parents coexist; below 2 pixels, only the
  parent partition remains. The handoff allocates retained optical depth
  before Beer--Lambert extinction rather than alpha-fading two independently
  complete forests. Parent and child sample explicit texture mip levels at
  their own footprint.
- Each cell renders as one soft camera-facing ellipsoid section (two
  triangles), with previous-frame camera orientation carried into its motion
  vector. Stratum depth, stand support, and optical-depth share are constant
  over a cell, so with the most grazing admitted incidence they bound every
  fragment's opacity; a cell whose bound is below the fragment's discard
  threshold collapses in the mesh stage instead of being rasterized. This is
  not a connected roof: grazing views receive finite crown mass and parallax
  instead of a horizontal shelf, while top-down gaps remain real. World-cell
  jitter breaks the visible sampling lattice without making the result
  camera-relative. Both complete partitions fit in one bounded meshlet per
  crown stratum. Within each 64-patch object group, the object stage preserves
  input-grid order and submits all surviving patches in one stratum before the
  next; local translucent blend order therefore does not change merely because
  another patch enters the frustum. The 24-metre stand-support question
  remains independent of dispatch topology. The same retained population field
  also drives terrain and undergrowth closure.
- Before dispatch, the renderer conservatively filters the retained periodic
  population against the actual three-dimensional frustum and the earliest
  four-crown-pixel retirement bound. It sends compact projected-error records
  in eight front-to-back depth bins. The GPU retains the seeded retirement and
  exact organ schedule; CPU filtering only removes object groups that must
  produce no geometry. This is camera-orientation and altitude independent,
  not a ground-radius LOD. Individuals are indexed by 64-metre world tile,
  each bounding its members' culling spheres, largest crown, and weakest
  stand closure, so whole tiles are rejected before any organism is tested.
  Tile tests use the triangle bound on side-plane normals and the nearest
  point any member can occupy, so they can only reject what every member's
  own test would; a tile straddling the half-period line is kept if either
  periodic copy can contribute.
- `forest_bough_slot` is total over any rank: bundling rounds the
  scheduled range past the sixty-three real slots, and an out-of-range
  read there once rasterized as screen-sized garbage triangles.
- Shadow representation follows the map's resolvable scale. The whole-world
  map still draws one sealed crown envelope per tree because a bough is below
  one of its texels. In the camera-local map, a conifer instead casts one
  broad, stable sample bough per whorl plus its trunk prism. Those nine boughs
  are the first nine ranks of the visible organism, not an unrelated cutout.
  Shadow organs are built as resolved organisms, never through the scene's
  detail schedule: once the nested bough hierarchy arrived, the local map's
  zero-pixel schedule read the stem part as the unresolved parent and sealed
  every conifer into a crown-wide cone again until September 2026.
  A sealed local cone made a dense but visibly porous spruce stand an opaque
  wall to the sun and blacked out its navigable interior. Broadleafs retain
  their crown envelope until they have a resolved lobe shadow construction.
  Reception in the forest fragment shader still uses a depth margin of
  several metres so the tree's own coarse proxy does not black out its crown.
- A binary local shadow map cannot represent diffuse light scattered through
  a porous canopy after the direct ray is blocked. Terrain, resolved
  undergrowth, and the sward medium therefore receive the same bounded
  green-yellow canopy-scattered term, proportional to retained closure and
  blocked sunlight. It contributes nothing on open ground or in an actual sun
  gap and does not erase attributed trunk and bough shadows. This is a
  receiver-side approximation, not a claim that the depth map stores canopy
  optical depth.

### Constraints discovered

- **Metal's 16 KB mesh-output ceiling faults silently.** Two hero boughs
  per meshlet (234 vertices at 80-byte varyings) corrupted the pass with
  no error. Packing varyings to half precision *also* produced garbage
  triangles in motion -- plausibly an interpolant-layout disagreement on
  three-component half vectors -- and still frames never showed it. Hero
  coalescing and varyings packing return only under the Metal debugger,
  not by struct arithmetic.
- Xcode's GPU capture layer crashes the MetalFX temporal scaler under
  Metal 4; the generated scheme disables capture injection, and real GPU
  captures should run with `--upscaling linear` (the exact non-MetalFX
  fallback). `MOPPE_METAL_CAPTURE(_START,_FRAMES)` captures a trace from a
  chosen gameplay frame. Shader sources and line tables are embedded in
  the metallib for source-level attribution.

### Instruments, and what each can and cannot verify

- The tree studio, `tools/tree-lod-atlas`, and the `MOPPE_GLIDE` gazetteer
  glide that were instruments here have been removed from the tree (see git
  history before the dead-code removal); `moppe-testbed` is not vegetation
  evidence.
- In-game: `F` walks, `P` captures to `screenshots/run-<timestamp>/`.
- **Epistemics: still frames cannot verify temporal behaviour.** Settled
  captures kept "confirming" fixes the rider immediately refuted; the
  half-precision garbage was invisible in every still. Arithmetic in
  perceived units (fractions of frame height) plus video or a human ride
  are the only valid judges of motion. The atlas catches structural
  regressions in one glance; an FPS counter happily measures corruption.

### Performance state (August 2026, M2 Pro)

Keep two output paths distinct. The earlier implementation sequence was
measured at 1280x720, native linear output and 4x MSAA: the forest fell from
5.8932 ms to 4.6528 ms and then 3.9211 ms median as crown retirement and the
first aggregate arrived. Its 14.807 ms all-features median remains historical
evidence for those changes, not a current baseline.

The following historical full standard 32-case partition is the ordinary
temporal path: a
2560x1600 drawable reconstructed from a 1280x800, single-sample scene. On the
v9 fast-profile seed-123 world (102,047 retained individuals), the first full
run exposed a 20.3002 ms median forest block and 34.753 ms all-features case.
That regression was not accepted. Moving field slopes from fragment to shared
aggregate vertices, making far structure crown-relative, filtering conservative
3D
candidate records before dispatch, and drawing eight front-to-back bins gives
the final full run:

- forest block: 9.7954 ms median, 10.0582 ms mean, 12.8311 ms p95;
- all features: 24.642 ms median, 25.495 ms p95; and
- 16 of 32 configurations still miss 60 Hz by median.

This was a 52-percent reduction from the rejected run while keeping the denser
population and first continuous optical stand. The four-stratum population
volume was then measured, not assumed. Its first closed-octahedron prototype
regressed the forest block to 14.5577 ms median. Replacing that eight-triangle,
front-and-back raster domain with one two-triangle ellipsoid section per cell
recovered the cost:

- forest block: 11.0599 ms median, 11.4177 ms mean, 14.3039 ms p95;
- all features: 25.624 ms median, 27.009 ms p95; and
- 16 of 32 configurations still miss 60 Hz by median.

The volume therefore costs 1.2645 ms median over the one-layer stand while
removing its horizontal-shelf failure. It is not a solved frame budget.
The first spatial-hierarchy experiment then tried 4-, 8-, and 16-metre cells.
It was rejected: at the renderer's current 2.4 km reach an eight-metre carrier
is still about 2.4 scene pixels wide, so the last rung added work and temporal
change before projected error justified it. A 4-to-8-metre hierarchy is the
accepted current tree. The parent and complete child partitions are
coalesced into one meshlet during transition rather than launching a second
mesh workgroup per stratum. The final full run measured:

- forest block: 11.1703 ms median, 11.7140 ms mean, 14.6704 ms p95;
- all features: 26.059 ms median, 27.077 ms p95; and
- 16 of 32 configurations still miss 60 Hz by median.

The continuous conifer hierarchy was remeasured with the same short standard
partition (60-frame ride prelude, 4 settle, 12 measured frames) against commit
`92c39cb`; these numbers are attribution, not a replacement for a full run.
The crossed-ribbon hero is 96 vertices and 92 primitives instead of the old
120/48 two-spray carrier. Its final short run measured the forest block at
16.1089 ms median versus 14.7428 ms for the checkpoint, a 1.3661 ms
regression. That cost is not hidden or accepted as a speedup.
The current construction buys continuous connected support and removes the
old shard/confetti failure, but further work must recover the frame time,
probably by reducing surviving individual bough work before weakening the
retained stand. Twenty-two of 32 short configurations miss 60 Hz by median.

Against the fixed four-metre volume this is a 0.1104 ms median and 0.3665 ms
p95 forest-block increase, not a speedup claim. It bounds distant work while
preserving the image and leaves the real frame-budget problem visible.
Remaining performance work starts with a real trace of the surviving
individual pass: register pressure/occupancy, half-precision *arithmetic*
inside fragment shaders (not interfaces), hero-bough coalescing once the
varyings question is settled under the debugger, and per-bough back-side
culling. The host currently builds that conservative set by scanning every
retained individual; replace that scan with world-space bins or a hierarchy if
CPU sampling shows it matters, without weakening the camera-independent
visibility rule. The interaction with undergrowth also needs direct
attribution. A rate-limited auto-LOD governor is useful only after
the representation is visually coherent; it cannot repair a bad handoff.

The camera-local conifer shadow correction was separately attributed with
Metal 4 pass counters at the 1600x900 forest site, with bloom, auto exposure,
lens flare, light shafts, and motion blur disabled. Over the forest-on
configurations of the short 32-case attribution run, the accepted nine-bough
form measured 0.104 ms median / 0.106 ms p95 in the shadow pass. The old
sealed crowns measured 0.127 / 0.130 ms. An eighteen-bough experiment measured
0.184 / 0.329 ms and was rejected despite looking similar. These short runs
attribute the shadow construction; they do not replace the standard frame
benchmark above.

The ordinary temporal 32-case benchmark was then repeated in full. The forest
block measured 11.344 ms median / 14.6927 ms p95 and the all-features case
26.1484 / 26.9706 ms. Relative to the preceding nested-population checkpoint,
that is +0.1737 ms forest median, +0.0223 ms forest p95, +0.0894 ms
all-features median, and -0.1064 ms all-features p95: effectively the same
frame-budget problem, not a performance win. Sixteen of thirty-two
configurations still miss 60 Hz by median.

The next conifer pass removed the discrete sealed-cone-to-bough exchange and
the integer-pixel schedule that drove it. The size-normalized atlas now keeps
the same whorls through proxy, bundled bough, and hero refinement; a
bloom-free 120-frame ride from the forest-floor site and a 90-frame, 42 m/s
aerial translation showed no camera-centred ring or wholesale crown swap.
A short pass-timed 32-case attribution run at 1600x900 measured a 3.8441 ms
scene-pass delta with forest enabled versus 4.9572 ms in the preceding
nine-bough checkpoint's short run. The runs used different sample counts and
are attribution evidence, not a frame-budget speedup claim. Production stills
also exposed the honest remaining defects: close stations still read as a
stylized comb of triangles, and closed forest interiors remain too dark.

### Performance state (September 2026, M5)

Measured on a 10-core M5 at a 1200x740 scene (2400x1480 temporal drawable).
On a laptop sharing its GPU with other applications, the ordinary 32-case
benchmark moved its no-feature configuration between 7.3 and 12 ms across
identical runs, so attribution used fixed gazetteer cameras with the forest
toggled on and off in alternating four-frame blocks inside one run; drift
cancels between neighbouring blocks. That toggle was a temporary instrument,
not a committed one.

The checkpoint before this pass (`3000786`) spent its forest time in the
mesh stage, not in rasterization or shading. On the forest-floor view the
individual pass emitted 3.6 million triangles and 3.9 million vertices in
47,700 mesh threadgroups from 1,813 candidates; 415 trees past the ninety-
pixel hero boundary cost 5,820 triangles each. Collapsing every vertex to a
degenerate triangle still cost about 1 ms, a trivial fragment saved only
0.4--0.5 ms, and removing six varying components only 0.1--0.25 ms. The
changes recorded above therefore attack meshlet count and per-vertex work:
per-bough station tiers with eight/four/one packing, SIMD-group object
stages (the old eight-thread object groups left three quarters of every SIMD
group idle), 128-thread mesh groups, stations shared through threadgroup
memory, detail from the contracted image of retiring organisms, and no work
for fully transferred ones. The same view now emits 1.6 million triangles in
17,900 mesh threadgroups; hero boughs are 12 percent of boughs but 43
percent of triangles.

Whole-forest cost, forest on minus forest off at fixed views, before and
after the pass (the later measurement includes the restored porous local
shadow):

| view              | before (ms) | after (ms) |
|-------------------|------------:|-----------:|
| forest-floor      |        4.11 |       1.75 |
| forest-interior   |        5.27 |       2.23 |
| forest-sunward    |        2.73 |       1.25 |
| forest-shadowplay |        2.94 |       1.67 |
| highland-vista    |        0.35 |       0.26 |
| aerial-basin      |   1.21--1.46 |       1.08 |

The short standard partition on the forest ride (60-frame prelude, 4 settle,
24 measured frames, two alternated runs per build) moved the forest block
from 2.98 / 3.12 ms median to 0.59 / 0.96 ms and the all-features case from
17.22 / 17.23 ms to 13.96 / 14.66 ms; no configuration misses 60 Hz by
median, against three or four before. Collapsing stand cells that cannot
reach the fragment's discard threshold took the canopy over the aerial basin
from 1.21 to 0.79 ms, most of the remainder being blended overdraw of
overlapping soft cells. The world-tile index took the CPU candidate filter
from 0.69--0.74 ms to 0.05--0.11 ms per frame.

The image and its motion were checked, not assumed. Six forest stills differ
from the checkpoint by 0.06--0.33 mean levels out of 255 before the shadow
fix, and the size-normalized atlas is unchanged. Shadow-free glides match
the checkpoint's motion-compensated residual through 140 m on the forest
floor at 12 m/s and through 2.3 km at 42 m/s over the basin; only the two
sparsely populated forest-floor bins at 172 and 214 m (about 0.1 percent of
the frame) rise by 6 and 13 percent. With shadows, the restored porous local
map brightens the forest floor (mean level 52 to 64) and raises absolute
residual with the added sun-fleck contrast.

Remaining forest work, in measured order: blended overdraw of the stand
volume in aerial views; hero boughs, which cannot pair in one meshlet under
the 16 KB output ceiling; forest fragment shading, about 0.4 ms on the
forest floor; and unresolved parents, stems, and broadleaf lobes, which
still build every vertex independently.
