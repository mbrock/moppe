# NHAL: the next renderer's hardware layer

NHAL is a small C++ hardware layer for moppe's renderer, in the spirit
of Luv's WebGPU-shaped HAL but shaped by what the targets actually offer. It
has four backends: Metal 4 on Apple platforms, Direct3D 12 for Xbox Series
consoles in Developer Mode (UWP, feature level 11_0, shader model 6.4),
Vulkan 1.3 on Linux, and WebGPU in the browser (docs/web.md). It lives in
`moppe/nhal/`, and its renderer is the game's only one: the Metal and
WebGPU renderers it grew beside are retired.

Native x86-64 Linux and Apple Silicon macOS builds compile the game's
[C++ world shaders](../moppe/renderer/shaders/ftlc) with FTLC. Vulkan uses
the SPIR-V directly. SPIRV-Cross translates it to Metal source on macOS.
Other hosts, cross builds, the valley demo and terrain generation use Luv.
Both compilers generate the layouts NHAL needs to build pipelines. You can
[live-edit C++ shaders with FTLC](../tools/ftlc/README.md#live-shaders-on-vulkan-and-metal)
in the valley demo and game on both native desktop hosts.

## The renderer

`moppe/renderer/` implements the game's `render::Renderer` over the pure
GPU HAL in `moppe/nhal/` on every platform. It is split into two strictly
layered halves (`world/` → `core/` → `nhal/`):

- **Core (`moppe/renderer/core/`, `shaders/core/`)**: reusable 3D engine
  core with zero dependency on Moppe's terrain or world features —
  `FrameContext` (dynamic resolution, scene/history targets, HZB pyramid,
  temporal resolve, exposure, present), `ShadowPass` (two-cascade shadow
  atlas and mesh casters), `ScenePass` (sky, rain, uber draw-list/mesh
  rendering, deferred glass, Slug world & HUD text), `PostPass` (GTAO,
  puddle reflections, light shafts, bloom, motion blur), and `CapturePass` (PNG screenshots
  and video frame readback).
- **World (`moppe/renderer/world/`, `shaders/world/`)**: Moppe's Nordic
  landscape passes (`TerrainPass`, `ForestPass`, `GrassPass`,
  `BouldersPass`, `WaterPass`) composed by `WorldRenderer` to implement
  `render::Renderer`.

`cmake/Shaders.cmake` puts the active compiler's output in `build/nhal-world/`.
FTLC compiles one program per `shaders/ftlc/*.cc`. The corresponding Luv
implementations live in `shaders/core/*.lisp` and `shaders/world/*.lisp`.
Keep the calculations in sync and [compare the same scene](../tools/ftlc/README.md#keep-coverage-as-the-renderer-changes).
Each backend embeds its own form (`world_shaders_metal.cc`,
`world_shaders_vulkan.cc`, `world_shaders_webgpu.cc`, by `#embed`;
`world_shaders_d3d12.cc`, from DXC's headers).

`world.lisp` loads the entire renderer when compiled directly. During a
build each `modules` row names the batch that owns its programs, the other
batches that need its definitions, and the files to load. `cmake/manifest.lisp`
runs inside `luv-shaderc` and records those files in a depfile. A change to
`dial.lisp`, for example, rebuilds only the HUD batch. Add a new module to
its batch in `world.lisp`; no CMake edit is needed.

The compiler's program registry supplies `WorldShaders` (`world_programs.def`),
the material pairs, and a stage manifest. `cmake/Embed.cmake` uses that
manifest at build time to collect the reflection headers (`world_reflection.hh`)
and the code each backend embeds. Orogeny uses the same path. FTLC shares
`shaders/ftlc/layouts/` with the host. Luv generates equivalent headers
from `*streamed-vertex*` and `*tree-steps*`. `core/resources.cc` checks
the word offsets against `render::Vertex`. `ForestPass` reads the detail steps.

The jittered scene writes RGBA16F colour, RG16F motion and reversed-Z
depth. Its resolution follows the display scale and frame budget. Each
frame resolves into drawable-size history before tonemapping and the HUD.
On supported Metal devices the game normally uses MetalFX temporal
upscaling. Automatic mode can trade its cost for scene pixels. Two
consecutive eight-frame averages must exceed the GPU budget. Each
must either be at minimum size or spend at least one eighth of the
budget on the device scaler. Metal marks that counter pair in the
completed frame. At 60 Hz the threshold is 1.875 ms out of 15 ms.
On the second such window, switch to the portable resolve at the
current size and let in-flight frames drain before adjusting it again.
Eight quiet averages at full scene size (below 80% of the GPU budget) let
MetalFX resume with a fresh history. Setting `MOPPE_TEMPORAL_RESOLVE`
to `metalfx`, `denoise` or `shader` pins the method on supported devices.
Inside the quiet band, four consecutive eight-frame averages can earn
one more step if each would still fit the budget with all GPU time
scaling as the new pixel count. If a costlier detail tier pushes that
step over budget, the controller waits for a lighter workload or a
camera reset before trying it again. Fixed-scale captures disable the
frame controller.

The portable shader path gathers the 3×3 YCoCg bounds once per scene
texel into two RGBA16F targets. It compares reversed depth at the centre
and its four axial neighbours, then fetches just the nearest velocity.
This keeps foreground motion on a silhouette without pulling that motion
into the diagonally adjacent background.

The resolve uses the actual distance from the jittered scene samples
to the output pixel centre. On each axis, if the nearest sample is
`t` texels away, the two weights are `(1-t)³` and `t³`. Divide the
second by their sum to position one bilinear fetch. The product of
the two axis sums determines how much the sample contributes over
time. A close sample can carry more detail than one halfway between
pixels. A cut or a point outside the previous frame starts with the
ordinary linear sample.

Five history taps apply the horizontal and vertical Catmull–Rom
corrections to one shared centre sample. History alpha stores the
effective sample count. It follows the positive centre tap only.
Motion limits that count and reduces the influence of jitter phase.
The resolve bounds history in YCoCg and gives less weight to isolated
HDR highlights. When switching from MetalFX it uses the last image as
one sample, ignoring device alpha. No additional history surface is
needed. After building the Mac game, run
`xcrun swift tools/metal-temporal-test.swift` for an offscreen check
of both passes against known colours, depths, velocities and jitter.
The check also follows a stationary edge for eight jitter cycles, measures
its contrast and flicker in the last cycle, then verifies that a flat
surface replacing the edge clears it in a single frame.

A still view must stay still, so everything that reads or writes the
jittered scene keeps to its jitter. The sky's rays are the jittered
camera's, as the geometry's are; the occlusion and the sun shafts, worked
out from the scene's depth, darken and light its colour before the resolve
rather than the resolved picture after it; the water's reflections and
the motion blur look the scene up where the jitter drew it. Streamed draw
lists with a motion id carry the previous frame's vertices alongside
the current ones when the counts match. Rigid meshes carry their last
model matrix. For articulated parts, `Renderer::draw_mesh_at` takes the
parent's map position and a local matrix. Each frame subtracts its own
camera from that position before adding the local translation. This keeps
the helmet with the rider and the wheels with the chassis even on an
80 km map. The same transform serves culling, glass and shadow casters.
`Renderer::draw_deformed` streams the hiker's skinned
vertices once per player, sharing a retained index buffer across players
and frames. Visible ranges skip absent wardrobe pieces. Changing the set
of pieces invalidates the previous pose. Each stream carries its recording
origin so small facial features survive far from world zero and camera
motion remains correct across frames.

For lettering on a surface, `TextList::place_at` accepts a map anchor
and a local offset. The two unused axis components in each glyph carry
the X and Z rounding error. The vertex shader subtracts the current and
previous eyes before adding this error and the glyph corners. Standing
labels still use those same components for screen offsets. Fingerposts
place the paint 2 mm beyond the outermost rounded corner of each face.
On the 80 km map the mesh grid can be nearly 8 mm across, enough for a
letter placed on the ideal surface to disappear inside the board.

A pixel that has moved less than a quarter of an output pixel takes half
the new sample a moving one does (a twentieth), since at a still edge
the share given to each frame's jittered sample is how far the picture
steps. A cut (`reset_temporal_state`, and the first frame of play after
the loading screen) restarts the eight-position jitter sequence with the
history, so a pinned capture does not hang on how many frames came first.

Terrain uses vertex-pulled chunk strips morphing onto their parent
levels. The game's draw lists and meshes normally share the material
shader with a pipeline per draw state. For a map of discrete values,
`DrawState::raster` uses that same geometry and motion history with an
unlit, nearest-sampled texture. Alpha below 0.5 leaves the depth, colour
and motion underneath intact. Triangle-only consumers skip those runs
when baking occlusion, recording shadows or making ray proxies.

A ground overlay in Dārzs stores one texel per reading. Even a 200 m
square with 640,000 quarter-metre cells needs only four vertices on a
plane. On measured land, `render::grid_mesh` shares vertices between
cells and uses the same triangle diagonal as the height probe.

The HUD draws its lists, then its Slug text and vector shapes. Their
band walk is Luv's own (`luv/slug-shader`, called as
`luv.slug::slug-horizontal-band-step` and friends).

### Terrain and road surfaces

`ground-surface` in `world/terrain.lisp` reads the world's fields one
fragment at a time. It paints turf whose hue follows soil water,
heath above the meadows and frost-shattered fell above that, needle litter
and fallen leaves under the stands, soil where erosion strips a slope,
cobbles in the channels, sand or cobbles along the water and silt on its
bed, bedded rock on faces too steep for soil, the trail's packed dirt, and
the autumn's first snow on the highest level ground. The shore lane of the
ground sheet is signed (`render::terrain_shore_lane`: negative under
water), so the bed is never turf and the sward stands back from the strand.
Where the heath begins, which plant holds a place, and its autumn colour
are three functions (`heath-reach`, `heath-plant`, `heath-colour`) that the
ground and the grass medium both call, so blades turn with the ground under
them.

The terrain and road ribbon share the same snow material in
`shaders/world/terrain-snow.lisp`. It owns climatic coverage, wind-carved
drifts, packed tracks, crystal glints and lighting. Much of the look was
learned from the snow in [wobble-fx](https://github.com/dxu/wobble-fx).
The wind bed adds two sizes of gradient-noise drift and worn steps, each
faded before it falls below a pixel, and returns height and slope
together so the drifts and their shadows agree. Grain and glints sit on
lattices whose cells are powers of two of a metre. A cell keeps about
the same width in pixels at any distance, and two sizes cross-fade as
the camera moves. They ride on `grain-phase`, which repeats every eight
metres, so the far side of the 80 km map is as crisp as the origin.
`snow-light` returns separate gains for sky and sun. Red dies out first
as sunlight soaks through a crest, and light bouncing in a hollow
deepens its blue. Boulder caps call the same functions. Trees share the
snow's colour under the sky. `crown-frost` loads each bough by which way
its own face points, taken from the clip position's derivatives, since
crown normals bulge like a ball and would whiten only the upper half. The
ground still applies cliff, shore and tread masks in the usual order.
The snow mantle lifts the mesh. Only a grid fine enough to resolve a
groove receives its full vertex displacement. At ordinary world scales
the fragment stage intersects the view ray with the signed snow pack
using a bounded secant step. Only displaced texels need the two extra
samples. The cut walls shade the trough and occlude the sky at the
displaced position. This avoids an isolated ski track pulling down a
whole coarse triangle. The pack remains one moving R8 texture.
The snow-free pipeline experiment and its M5 measurements are recorded in
[Metal shader profiling](metal-shader-profiling.md#snow-free-terrain-experiment).

Both the terrain and the near road ribbons read their static dry surface
(biomes, geology, road surfacing, earthwork batters, macro normals, snow
coverage, wetness darkening, puddle potential, fine-grain slope strength
and the share of exposed ash or granite) from a shared world-space material
cache (`terrain-bake` in `world/terrain.lisp`). Four 1024×3072 RGBA8
attachments (48 MiB) pack eight scrolling 512×512 toroidal rings around
one periodic 1024×1024 global world tile. Each tile has a one-texel wrap
border. On a 10 km world the rings span 20, 40, 80, 160, 320, 640, 1500
and 3600 m. Only the last two stretch on larger maps. The pitch grows by
at most a factor of two per step through the first 300 m of view. Even
on the smallest map each blend ends before the next begins. A cubic
B-spline smooths coarse albedo texels that span several pixels.

The four finest rings bake the road colour along with the ground. Around
52–77 m from the camera the shader blends into coarser rings that carry
the earthwork under the road. It looks up the road or trail in the same
segment index as the wheels, then lays its colour over just the unpainted
share of the blend. The road and bridge shaders both measure the pixel
along and across the road separately, so a foreshortened view along a
track can still show two wheel ruts. `tools/road-detail.shots` revisits
the downhill bend and three bridge approaches on the 80 km Metal world.

Moving rings repaint only newly exposed edge strips in one instanced pass
each time the camera crosses an eight-texel step, while the screen shader
evaluates fine micro-detail slope at the live pixel footprint. It restores
the difference between the ground detail visible to the camera and the
coarser material sample, resolves exposed ash, then applies
rain, coastal swash, vehicle snow tracks, shadows, lighting and haze. Set
`MOPPE_TERRAIN_CACHE=0` to run the full live material shader for
comparisons. Both paths use the fine height atlas on texture slot 2,
including on the road ribbon, so changing material evaluation leaves
the ground under the grass in place. In the live path the forest
packs closure, litter, density and warmth into one RGBA8 sheet. The
ground has no use for crown height and this leaves slot 10 for sky
visibility within the 16 sampled textures. Only the live path needs
this copy (4 MiB at 1024²). The renderer creates only the selected
terrain and road pipelines at startup. Test both settings after
changing either family.

The close surface shares one generated material atlas with the grass
(`render/ground_detail.hh` and `shaders/world/ground-detail.lisp`). A
2304 × 1152 linear RGBA8 texture holds eight 512-square tiles, each with
32 texels of wrapping border. The last of seven mip levels puts the seam
exactly on texel centres. One more level would blend adjacent materials.
The atlas takes 13.5 MiB including mips. Its tiles hold

- grain, its slope and a mosaic of stones, read at four scales from 2.7
  to 700 metres a tile, each turned by a different integer lattice step
- soil height, the two differences of that height and a mat of short leaves
- folded mineral bands, their slopes and colonies of lichen
- separate masks for fallen birch leaves, straw, chips and contact shade
- beds of loose chips and fine grains, each with relief and slope
- a rolled asphalt wearing course and its matching weathered paint film.

The coarse fields decide which material wins. At boot height the remaining
layers resolve at the pixel footprint. Interpolating eye-relative positions
before adding the phase keeps millimetre detail stable on the 80 km map.
A single bounded parallax step seats the litter in the soil. The ash and
granite shares occupy the negative and positive halves of the fourth byte
of the slope attachment. Wind grooves are reconstructed on visible snow.
Granite joints use the same coordinates for broad staining in the cache
and narrow bevels on screen. None of this changes the collision surface.
Both meshes use the same filtered patches when the camera pulls back.

The transition between layers uses the area of a pixel on the surface.
For sampling the fine materials, `project-ground` also measures the long
and short axes in the plane of the tile. Four trilinear taps span the long
axis. The short axis selects the mip, limited to 4× anisotropy. Each tap
wraps inside its own tile. All channels see the same patch, including the
asphalt, its polished crowns and their registered paint. This preserves
detail across a road seen at a shallow angle while reducing shimmer along
it. Both the cache and live paths do this in the final fragment pass.

`draw_ocean` copies the opaque scene's colour and depth out (`scene-copy`).
During that same break in the scene pass, `prepare_opaque_depth` builds
the reversed-Z depth pyramid once. Water can query it immediately. Forest
and boulder visibility use it on the next frame as before.

On upload, `sheet_ranges` bounds each 32-cell patch including shared
corners, dry ground and the coarse shore clamp across adjacent patches.
The draw adds room for wave displacement and dry-corner sinking. The
`water-cull` workgroup projects up to 64 of these boxes in the current
jittered view. It keeps near-plane crossings and rejects a patch only if
even its closest possible point is behind **every** covered depth cell.
The group compacts instances in traversal order for blending, emitting
one indexed indirect draw per run of the same mesh. Missing bounds,
`MOPPE_NO_HZB=1`, or exceeding the working set of 32,768 instances or
4,096 runs selects direct drawing for the whole view. Both paths use
identical meshes at the terrain's LOD.

The `water` program lifts each vertex to
the water sheet (RG32F on the terrain grid: the surface and the swell's
amplitude) and dry vertices sunk below the ground so the depth test drops
them. The current (`set_water_flow`, RGBA16F metres a second along x, z,
and up) carries the rivers' ripples and foam by flow mapping. It is the
water's own pace (`terrain/watercourse.hh`), slow through a pool and quick
over a sill, and its vertical lane is how fast the water descends: where
that is fast the water roughens and whitens, and the foam drifts on
downstream, drawn out into streaks along the current. On a sheltered
lake two independent sets of crests rise and fall in place. Sine and
cosine weights keep their expected slope variance constant. A smaller
travelling component follows the wind. This breaks up the apparent
downstream movement of the entire reflection even at zero current.

The ripples bend the image of the bed. The path length under water
determines the absorption in each colour channel. The reflection marches
the mirrored ray across the copied depth to find banks, trees and hills,
falling back on the sky. A nearby lake mirror uses up to eight extra
probes, half an octave apart, with less screen-space jitter. This helps
neighbouring pixels find the same narrow trunk. It preserves the first
probes at the bank and the reach of the last one. The fragment's
motion is the current's. Blending is premultiplied (`Blend::premultiplied`)
so the waterline fades out. Cascades shade the sheet's own slope; the
nickpoints' vertical curtains (`game/waterfall_surface.cc`) are drawn by
the `waterfall` program, streaks laid out by fall time so they lengthen as
gravity speeds them. The shader's `only-where` runs costly parts (river or
lake ripples, foam noise, cascade slope) only where they show, using
the shader language's conditional.

The surface, underwater light and aquatic plants share one current
lookup. On a large sheet, averaging the velocities together with dry
ground can turn white water into a pool. [The uploader](../moppe/renderer/world/water_flow.hh)
packs the moving cells of a sheet up to 4096² into the original 32 MiB
budget. A 4×4 block holds 3×3 cells and the positive edges for bilinear
filtering. A directory texel per eight blocks holds their first address
and occupancy mask. Still water costs one directory read. A river costs
one additional filtered read. Small sheets are direct. A dense sheet
that cannot fit takes the original area filter over the whole world.

Filtered ripples keep their unresolved slope variance, which broadens the
sun's normalized highlight rather than making distant water optically
flat. Foam has separate coverage and optical thickness: thin, tinted lace
lets the water through; dense foam has a small lit billow and shaded
creases. The two flow copies erode with their phase and reset at zero
weight, not through a persistent foam simulation.

The coast has a separate presentation field (`game/shore_surf.*`), inspired
by [Ultra-Water](https://github.com/Humpalumps/Ultra-Water). At activation,
a periodic fast-marching solve times travel to every coast at
`sqrt(9.81 * max(depth, 0.25))` metres a second. The bounded 512-by-512
RGBA16F texture holds signed travel seconds, coast distance, and shoreward
direction times a coherence mask. Surface ripples and foam follow those
fronts, and the low shore darkens and dries just after them. The original
water sheet and ground height gate the coarse field so it cannot put surf
on a lake or wet a cliff. This is material wetting, not geometric run-up:
the shared CPU/GPU Gerstner waves, buoyancy, and world cache are unchanged.

At the [jetty](../tools/shoals.shots) one travel sample spans 156 m.
Two periodic variations in the arrival time at about 18 and 5 m scales
bend the fronts between those samples. They extend across the waterline
so a delayed crest leaves its wet print later too. The offset is bounded
by 0.875 seconds. The actual Gerstner crest decides how much of a front
breaks into foam. A trough opens a gap for the reflected sky. This
approximates small variations in the shoals. It does not measure fetch
or the shelter of a breakwater.

Wrap through the middle of a cell before looking up its random delay.
On the 80 km map the finer grid has 15,385 cells along each axis.
With approximate division, the final column could choose its own
random value instead of the first column's. The resulting time jump
reached 376 ms. In a Metal check over 10 and 80 km periods, 262,144
pairs on each axis agreed at the seam after centring the lookup.

Underwater is a scene-resolution HDR pass before temporal resolve. The
final camera samples its local water sheet and the shared waves; a dry
cell never falls back to the world's sea level. Near the interface, each
pixel tests the water at the near plane, then attenuates red, green, and
blue over its submerged path and adds light scattered in the water. The
upward exit uses an approximate local-sheet intersection. The water's
underside shows a refracted sky window and total internal reflection,
using the copied opaque scene where screen-space rays find it, not a
second scene render. Terrain culling bounds include local wet sheets and
their wave envelope, so looking up does not cull the surface with its bed.

### Forest detail and shadows

See [forest LOD](forest-lod.md) for the four camera tiers, stand
rings, continuous canopy and camera routes that cross their boundaries.

The sun has two 2048-texel cascades and a 1024 × 2048 camera inset in a
5120 × 2048 depth atlas. A device running without shadows binds a single
texel instead. The near map refreshes every frame and covers 160 m around the
rider. It draws the folded tree silhouettes at 80% of their crown
radius, boulders and the terrain. When samples are over 3 m apart the
near map subdivides the terrain and uses the same `terrain-road-height`
as the visible ground. A raw hillside can otherwise shade an excavated
road even in full sun. The cut follows the camera, including in the
inset, while the near shadow projection looks 48 m ahead.

Projecting the camera frustum along
the light rays gives two planes that can reject casters whose shadows
miss the view, while keeping trees behind the camera that shade visible
ground. Only the near cascade uses those planes because the camera can
turn before the next far update. The far map covers 1600 m centred
700 m ahead. It uses the native grid on large worlds, every other
sample on finer ground and a six-sided double cone for each tree with
a crown radius over 1.2 m. The renderer reuses
that map and matrix for up to three frames, refreshing early after a
large focus or sunlight change. The `distant-shadows` feature controls
this cascade. `sun-lit` and `sun-lit-once` sample the atlas with biases
in metres, stipple the seam and fade the outer edge.

The inset crops the near projection about the eye, snapping to its texel
lattice. It keeps the same light depth and reuses the near cull. For
each tree mesh the classifier packs casters that reach the inset first,
using a light-space bound with room for wind. The inset draws that
prefix. The ordinary near map draws both runs in one command.
A 26 mm texel resolves a boot, a tyre or the trim round a window. An opaque
mesh whose whole projected box lies inside the inset with room for filtering
can skip the coarser draw. On large worlds both near views clip terrain in
32-cell patches against the full light volume, including slopes between the
camera and a low sun.

On terrain within the inset, two close comparisons measure how much light is blocked
between the surface and a point a few metres toward the sun. Beyond that
point four taps cover a wider disk. Varying this split over eight jittered
frames keeps contact shadows tight and casts softer branch shadows on the
ground. On terrain and road surfaces the direction and split vary by
scene pixel. Close to the ground, dozens of pixels can share a shadow
texel. Giving all of them the same direction leaves a diagonal weave
in dappled light. Distant and fine foliage still use a single tap.

For models inside the inset a stationary filter follows both sides of
a shadow edge. Four bilinear lookups per depth give a quadratic spline
with constant width as the projected point crosses a texel. The receiver
moves along the geometric normal by at most 20 mm at grazing angles.
A long lens also tightens the projection about the subject. By default
the raster pass uses the dressed silhouette within 6 m of the eye. When
the lens supplies a subject distance, both the fine caster and the crop
follow that focus. A dolly can then pass through 6 m without the pelvis
and face changing detail on separate frames. See
[model materials](model-materials.md) for the portrait move.

Depth of field runs after the temporal resolve. A single jittered depth
test can still change which side of a trunk a pixel sees. When the two
surfaces are both behind the focus plane and sufficiently blurred, let
them contribute to one another without the sharp depth cutoff used for
in-focus silhouettes. See the [period test](reels.md#checking-for-camera-shake)
for separating this pattern from a moving shadow.

### Ground cover and falling leaves

The undergrowth shares habitat fields across scales. See
[`tools/undergrowth.shots`](../tools/undergrowth.shots) for six moving
checks through woodland and meadow, and
[`tools/shrubs.shots`](../tools/shrubs.shots) for a pullback and long zoom
on a riverbank in the 10 km world.

One pressure field moves through the crowns and meadow at 3 m/s.
The trunk samples it at the root and the boughs take up the motion
with height. In the grass, small eddies turn the tips as gusts pass.
The two wind samples packed in each plant drive both the bend and
the flutter. The sun sees the same pose as the eye, and the previous
sample drives the motion vectors. In a lull the flowers settle.

* **Shoots.** `grass-tiles` culls a world lattice of 44 cm tiles. Each
  surviving tile caches habitat and wind once. Projected width and a
  stable rank thin its blades into seven indexed indirect draws, one to
  64 shoots in powers of two. The two cutout draws keep complete fern
  rosettes at their own scale and resolve individual flowering shoots,
  including heather, fireweed and seed heads. Each tile reconstructs the
  slope and height of the actual ground triangle once, including roads
  and fine detail. All of its shoots share that plane.
* **Flowers.** Daisies, buttercups, harebells, campion and wood anemones
  use a separate 65 cm lattice. Each species has two index ranges over
  the same stems and petals. A per-plant threshold reduces the mesh as
  the head shrinks, preserving the outline and colour through the change.
  Root height uses the same triangle fit per plant. Wind, scale and
  orientation stay fixed across levels. Each draw
  has a bounded reservation counter separate from its instance count.
* **Shrubs.** Bilberry and lingonberry share the meadow window. The
  taller shrubs have their own [rolling window](../moppe/render/shrub_window.hh)
  of 1024 × 1024 cells on the same 65 cm lattice. The
  [seed pass](../moppe/renderer/shaders/world/shrubs.lisp) stores the
  species and size from the parent habitat in 4 MiB. Pitch, zoom and
  resident fine tiles never choose a new plant. After a step of eight
  cells, only the entering strips need seeding. A jump beyond the
  window or replacement of the habitat rebuilds it. The cull checks
  roads, water and clearings each frame and fits the root to the
  current ground triangle. A woody root takes the first meadow slot
  in that cell.

  [Canopy visibility](../moppe/render/canopy_visibility.hh) projects
  the specimen's triangles into a 24³ grid from five sky directions.
  Accumulated leaf area towards each light gives the optical depth
  above a vertex. Bake that visibility into the existing vertex
  channel before reducing the sprays, so a change of mesh keeps
  the same light in the crown. Juniper needles carry a local
  coordinate along the spray. Their pale bands follow the bending
  shoot and fade as they become too fine for a pixel.

  All seven species have a third index range over the original
  vertices. The [same fitting code](../moppe/render/spray_lod.hh) as
  the trees matches the projected areas of nearby sprays on three
  axes. Two adjacent meshes share a complementary pixel mask. The
  last one fades in coverage at its projected limit or the edge of
  its window. The five tall species use that same crown once each
  in the near sun map, including a margin of offscreen casters.
* **Sward.** `sward-cells` and `sward-patches` keep visible patches in
  window order so the blending order is repeatable. Their pitch is a
  power of two times the terrain spacing, from 15.625 m up to 31.25 m
  exclusive. Each corner of the 4×4 grid follows the same road grading
  as the blade roots through the first terrain transition. The lifted
  surface bounds the integration of four samples down through the
  canopy, taking over as blades and fern fans retire by pixel size
  or at the end of their distance budget. The same tussocks, fern patches
  and heather cushions shape the undergrowth at neighbouring scales.
  Two filtered views of the terrain's turf tile give the meadow grain
  in metres independent of map size. Each fades to its channel mean
  before the atlas gutters run out. The last visible patches retire at
  180 to 1200 m, depending on projected height.

Falling leaves drift and tumble through a window of 64 × 64 cells,
each 1.2 m wide. The litter field places the leaves beneath autumn
crowns. They measure 7 to 12.4 cm along the midrib at full size.
The `leaves` program derives each flight from its cell and the clock
so crossing a cell boundary leaves the other trajectories intact.

### Other scene and post passes

Bloom is post.metal's: a bright pass at a quarter of the drawable, a
separable nine-tap Gaussian, added before the tonemap.

[Boulders](../moppe/renderer/shaders/world/boulders.lisp) use the
same cleavage planes on two icospheres. The eye switches from 20 to
320 faces at 14 pixels of radius. The sun chooses the fine mesh wherever
a stone can cast into the inset, even from behind the camera. The near
map draws both classes and the inset draws only that fine run, so the two
shadows agree in their overlap. Both also draw the eye's compacted
scree list. These small fragments use the same intermediate, 80-face
mesh in all three views. Rock positions are rebased before adding the
sculpted offset. Use the actual face normal for the receiver offset at
low sun, keeping it smaller than the chip. Moss and snow on top remain
surface details.

Ambient occlusion integrates the visible horizon around each surface.
Three rotating diameters through each half-resolution pixel sample three
distances on either side. Measurements stay in camera space so the boots
and the buckles still have millimetre detail far from the origin. A
surface crossing several taps blocks that direction once. The normal
comes from one-sided depth differences at exact scene texel centres.
A 3×3 joint bilateral upsample compares the full-resolution depth against
the linear depth stored with each sample. Strands without a match stay
lit. This darkens the scene before translucents. Shafts use a similar
2×2 upsample and add light before temporal resolve, which accumulates
both effects together with the jittered geometry.

The stand's rasters of canopy closure and fallen leaves shade
the forest floor and thin and dry the grass beneath them. Trunks root into
the soil with flared buttresses. The streamer uses the same triangle as
the foot probe, shearing the root flare to its slope and keeping the
trunk upright. A dark inner fold shades the join.

Around buildings, the nearest eight footprints block a portion of the
sky even where the wall is outside the camera view. This supplements
the screen-space horizon at the foundation.

The work bay, market and arcade record their pendants at the bulb
as the timber goes up. The same positions feed the halo sprites and
the light grid. Each shade casts a broad pool below its lip and lets
a little warm fill reach the timber overhead. The lamp sampler and
the forward pass use the same profile. Keep these out of the search
for the nearest jetty lantern. Otherwise one bulb lights the vault
twice and that second light jumps between bays as the eye moves.
Only an open fire distorts the air above it.

Weather (`MOPPE_WEATHER`, `game/weather.hh`) is authored: mist and drizzle
grey and lower the sky, dim the sun, and raise the sky's light; the
renderer lays a valley mist into its haze (below about two fifths of the
land's relief, thickening with distance) and draws a drizzle of
world-anchored streaks around the camera.

Motion blur (`motion-blur`) smears the resolved image along the scene's
own motion vectors into a target of its own, which the present pass then
shows, so the history stays sharp: up to twelve taps over a streak capped
at 3.5% of the frame's height, none where the scene barely moves (the
followed machine and rider stay sharp), and a nearer tap counts only where
its own streak reaches back over the pixel. The game asks for it per way of
getting about (`motion_blur_for` in game/frame_view.cc): the boat from 15
km/h as it comes up onto the plane, the jet ski from 35 km/h, the Trail 90
only past 110 km/h on a boost, the cars and the mountainbike at their own
fast speeds, and never on foot, in the glider, or in the helicopter; the
cinematic sets its own. It
costs some 0.12 ms at 1080p on an RX 6600 XT, and nothing while unasked.

Dust and the old scene-blur pass are not drawn yet.

## The game on Xbox

`nix build .#moppe-xbox` builds the whole game for the console with the NHAL
renderer on Direct3D 12 (`moppe/platform/uwp/game.nix`, CMake's
`MOPPE_XBOX_GAME`): luv-shaderc lowers `world.lisp` to HLSL, DXC compiles each
stage to a DXIL header, and `world_shaders_d3d12.cc` gathers them.
The host is the desktop's SDL host, on nixbox's SDL3 with its C++/WinRT
UWP backend (`xbox.pkgsXbox.SDL3`): SDL's entry point runs the
CoreApplication and calls `moppe/platform/uwp/main_uwp.cc`'s main, the
console's prelude, which calls `main.cc`'s main (compiled as `moppe_main`).
`device_d3d12.cc` takes the window's CoreWindow and makes a 3840x2160
swapchain, two pixels per HUD point; `platform_uwp.cc` supplies the
package's assets, LocalCache, and background work.
`nix run .#deploy-moppe-xbox` installs and launches it under the console
lease. `LocalState/log.txt` holds everything the game logs, and
`environment.txt` there (or in the package) sets `moppe::environment`
variables, `MOPPE_ARGS` being the command line. The prelude turns on the
pass timings and the frame-rate report (`MOPPE_FPS_REPORT`), points the
remote-control file at `LocalState/control.txt`, and watches for stalled
frames.

The Xbox driver compiles the DXIL into pipeline states at startup.
The renderer lets this work overlap world loading. Up to three workers
take jobs in order. The loading screen can claim any job it needs on the
render thread, or wait for a worker that already claimed it. The workers
borrow immutable shader bytes, the device and root signatures. The render
thread owns the handles. A failed job surfaces at its first bind or when
the device collects the batch at the start of a frame.

Set `MOPPE_HITCH_MS=10` to see `startup.renderer` and the individual
`startup.pipeline_wait` intervals. Compare the time from launch to the
first finished world frame, including setup and the loading screen.
`MOPPE_THREADS=1` makes compilation synchronous and also affects CPU work.

`tools/deploy-xbox [DEPLOY ARGS]` (or `make xbox`) bakes the 2048-sample
Play world, seed 123, on the Mac. It ships at `world/default`, where
`bundled_world_cache` in `world_loading.cc` finds it. Generating this
world on Series X took about five minutes and every reinstall threw
it away with LocalCache.

`tools/bake-world [RESOLUTION [PROFILE [SEED]]]` builds the native
`terrain-cache-bake` in `build-bake/`. The Mac keeps the result in
`~/Library/Caches/Moppe/baked/` under the baker's hash. Fixed-width
little-endian scalars and Arrow bundles with matching schema names
let the console load it directly.

The Xbox helper also sets `MOPPE_BAKE_RASTERS=1`. The native
`world-raster-bake` runs the game's site planner and grading on that
world, then prepares the relief map and global forest textures. These
can change independently of the geology. The game checks the inputs,
format version and pixel checksums of each map in the writable cache
and then in the package. On a miss it repaints and caches locally.
Keep structure shading local as well. Its key includes the actual
mesh, which can differ between hosts.

The two maps added about 41 MiB to a 508 MiB test package. Measure
transfer time separately from launch time. `MOPPE_BAKE_RASTERS=0`
skips the map refresh and leaves existing files in a reused bake intact.

The bake reaches the sandboxed Nix build through `MOPPE_XBOX_BAKED_WORLD`,
which `flake.nix` reads only under `--impure`: the script runs
`MOPPE_XBOX_BAKED_WORLD=<dir> nix run --impure .#deploy-moppe-xbox`, and
setting the variable yourself ships another bake. A plain, pure
`nix run .#deploy-moppe-xbox` ships no world, and the console generates a
1024-sample one (seed 123) at first launch, about a minute, cached in
LocalCache until the next reinstall.

`tools/xbox-control` drives the running game from the Mac, with the lease
the last deploy took: `send 'tap Space' 'wait 1' 'tap F' 'stick 0 1 1'`
uploads `LocalState/control.txt`, whose commands the host plays as a
timeline (`tap`, `hold`, `down`, `up` with Mac key names, `stick STEER
DRIVE BOOST` or `stick off`, `look DX DY`, `wait SECONDS`) and logs as they
run; `shot` saves the console's screen and `log` tails its log. Space skips
the opening cinematic, F mounts the bike.

The log reports the frame rate every ten seconds and, since the host turns
`MOPPE_NHAL_TIMINGS` on, each pass's GPU time. On the Series X at 3840x2160
(the scene at 1920x1080) a frame in the valley costs about 4 ms: scene 2.0,
sun shadow 0.6, temporal resolve 0.7, present 0.3, both tree culls 0.17, at
a steady 60 fps. The same view on an M5 MacBook at 2498x1600 costs 12-13 ms.

An M2 Pro filling a 7680x2160 display (the scene at 3840x1080) spends 17 to
19 ms: on the autopilot's ride the scene 8.0 (the sward's canopy 2.0, the
sky 1.4, the trees 1.4, the blades 1.2, the ground and the rest 2.2), the
occlusion and its blur 2.2, the shafts 2.1, the sun's shadow 1.8 (nearly
all of it the far cascade's trees), the present 1.6, the resolve 1.3 after
0.8 gathering its neighbourhoods, and the water's copy and pass 1.0. What
scales with the drawable is about 4 ms of that and the rest follows the
scene: at `--render-scale 0.35` the ride holds 60 fps there.

So the scene's size follows the frame rate (`render::DynamicResolution`,
`moppe/render/dynamic_resolution.hh`). Each frame the renderer sums the
device's pass timings for the last finished frame and tells the controller,
with how often frames are due: the game's 60 fps target or the
display's refresh, whichever is slower. An unknown refresh leaves the
target alone: the cadence of rendered frames is not the display's refresh,
and missed frames must not loosen the next frame's budget.
Every eight frames the controller compares the mean with nine tenths of
that period; over it, or under a quiet band below it, it scales the scene's
pixel count by the ratio, sharply down and gently up, and yields the scene's
share of its ordinary width and height in thirty-seconds, from three
eighths to the whole. The ordinary scale is bounded before that share is
applied: a quarter-drawable floor after it would prevent the controller
from meeting its budget on a large display. Changing share adjusts the
active rectangle in the existing scene allocations. History stays at
drawable size across these changes. That M2 Pro
then holds 60 fps on the ride with the scene near 2640x743, a GPU time of 13
to 14.7 ms, and no frame slower for the resizing. A device that times no
passes (WebGPU, unless asked) keeps the whole size, as do captures,
recordings, benchmarks, and an explicit render scale.

## The desktop host

macOS and Linux run the same host, `moppe/platform/sdl/`: an SDL3 window,
sized in points. The keyboard, pointer and first gamepad drive the game in
`host.cc`. Platform services live in `services.cc`. On macOS,
`device_metal.mm` makes a Metal 4 device on the layer of an SDL Metal view
in extended linear sRGB for EDR. On Linux, `device_vulkan.cc` creates a
Vulkan device on the window's surface.

A display move can change the number of drawable pixels under a point.
The host reads the current window size and backing size together and
reapplies any `MOPPE_PIXELDENSITY` ceiling. It keeps the device's own
multiplier separate. The renderer updates its point grid even when the
swapchain dimensions happen to stay the same. Slug snaps new baselines
to that grid with the original outlines. The scene can still run at a
fraction of the drawable, independently of UI resolution.

Desktop fullscreen limits the play area to 16:9, centred with black side
bars on a wider display. The scene, temporal history, and postprocessing
targets follow that area's dimensions, so the unused sides cost no scene
pixels and the frame budget can buy a sharper centre. Projection, HUD,
and pointer coordinates use the same area; only presentation adds its
offset in the full drawable. Resizing and entering or leaving fullscreen
recompute it. Narrower displays, windowed play, and the browser keep the
whole surface. An explicit render scale is a share of the play area, not
of the black bars; screenshots still capture the full drawable.

Assets come from `MOPPE_ASSETS`, then the
app bundle's resources or the executable's folder, then `share/moppe` beside
it, then the source tree; caches live in `~/Library/Caches/Moppe` on the Mac
and `$XDG_CACHE_HOME/moppe` on Linux. Where SDL3 is not installed, CMake
builds its release. The Xbox runs the same host (below).

The gamepad's mapping onto the game and the remote-control file are shared
by every host (`moppe/platform/input.hh`): `MOPPE_CONTROL_FILE` names a file
whose `seq N` header and timeline of `tap`, `hold`, `stick`, `look`, `wait`,
and `env` commands drive the game, as `tools/xbox-control` does the
console's.

## Frame pacing

The host steps the simulation by when frames appear, not by when its loop
comes round: before each frame it asks the device for
`next_frame_timing ()`, the predicted display time of the frame about to be
built on the steady clock, and ticks by its advance past the time already
spent. Each device records
when its presents actually appeared and `PresentationClock`
(`moppe/nhal/presentation.hh`) predicts from them: one frame period after
the latest observed, the period being the frames' own cadence in whole
refreshes, and no sooner than a period from now when the loop falls behind.
Luv's Vulkan canvas measures presentation the same way.

The consumed display time never moves backward. A corrected prediction that
repeats or retreats supplies zero elapsed time until it catches up, rather
than spending wall time and later counting the same interval again. Wall
time bridges startup and unavailable predictions. The existing 50 ms cap
still discards excess time after a long stall instead of queuing catch-up.

- Vulkan: `VK_EXT_present_timing` with `VK_KHR_present_id2`; each present
  carries its frame's serial and asks when its first pixel became visible
  (or went out), in the swapchain's time domain, calibrated against
  `CLOCK_MONOTONIC` with `VK_KHR_calibrated_timestamps`. The swapchain
  states its refresh period.
- Metal: each drawable's presented handler reports its `presentedTime` on
  Core Animation's media clock. Drawables that are never shown (a locked
  screen) report zero, and the host keeps its own time. The SDL host supplies
  the display mode's refresh period, updating it when the window moves to
  another display or its mode changes.
- Direct3D 12: DXGI's frame statistics name the latest present shown and
  its vsync's QPC time; consecutive vsyncs give the refresh period.

`MOPPE_FPS_REPORT=1` logs the range of steps and how many came from the
display. On Linux (RADV, Wayland, 60 Hz) the loop's own time varied from 10
to 41 ms a frame at 59.5 fps; stepped by display time every frame takes one
refresh, 16.68 ms, or two, 33.36 ms, where one was missed. On the Xbox every
step is 16.68 ms.

### Who grants an image?

The Metal and Vulkan world renderer shares the [flight atelier's frame
rules](flight-atelier.md#in-the-full-game). On each successful acquisition
the drawing thread suspends while the host records the game. Only the
matching return can request presentation. Slot protection lasts until
the corresponding queue serial completes, even after a capture, a resize
or the last turn. Send SDL pixel-size changes through `SurfaceRenderer`
to keep them outside an image lease. A raw NHAL client can still submit
its own frames on its own device.

### Tracking a slow frame

In an ordinary SDL build, set `MOPPE_HITCH_MS=20` to print elapsed host
times for scopes taking at least 20 ms. On Xbox use the same setting in
`LocalState/environment.txt`. A line such as
`moppe: slow 450 frame.actors 28.2555 ms` names the host turn, scope and
wall time. Nested scopes overlap. Turn zero covers renderer startup.
The host counts loading polls too. `frame.begin` can include waiting for
the display or earlier GPU work. `frame.wait` covers the wait for a queue
slot. On Metal, `metal.wait_for_frame` covers the device's own check and
`metal.acquire_drawable` measures the layer handing over the next drawable. A steady 60 Hz loop
can spend most of a turn waiting here. Use `MOPPE_NHAL_TIMINGS=1` for GPU
costs.
Worker threads do not report to this log. Tracy builds keep Tracy zones.

For comparisons, set `MOPPE_HITCH_MS=5` before launch. On desktop set
`MOPPE_BAKED_WORLD` to the same baked directory and `MOPPE_CONTROL_FILE`
to a fresh path. Keep a complete log per launch. Compare a fresh install
and a relaunch separately. Once the hiker has been visible for six
seconds, send the rescue route. It enters the rescue, skips after one
second, drives for 20 seconds with steering and boost, then dismounts
and runs for 15 seconds. Wait for `remote up Shift` before collecting
the log. With the Xbox lease held, run these in order.

```sh
tools/frame-hitches rescue --xbox
# After the route finishes
tools/xbox-control log 1000000 > /tmp/rescue.log
tools/frame-hitches rescue /tmp/rescue.log
```

On desktop, substitute `--control "$MOPPE_CONTROL_FILE"` for `--xbox`.
Try entering after just one second to catch work left from startup.
The `opening` route sends only `5`. Let the rescue finish on its own.

For flight, start with `MOPPE_OPENING=none MOPPE_DEMO=nasa_shuttle`.
Send `shuttle` four seconds after the first world frame for a 43-second
flight with two banks, or `long-shuttle` for another 101 seconds at
full throttle. Both routes end with `remote stick off`. For the
autopilot, launch with `MOPPE_DEMO=plane` and
leave the controls alone for 55 seconds. Analyze either with
`tools/frame-hitches plane BEFORE.log AFTER.log`. It sets aside the
first 480 turns after loading for takeoff.

The report counts logged host turns above 20, 30 and 50 ms. Short turns
can be absent from the log. The turn range makes gaps visible. Compare
`host.events` and `host.remote` with `host.tick` for input-driven work,
and `mesh.pack` with `mesh.upload` for first-use geometry. Take screenshots
after the measured run to keep capture costs out of the comparison.
For a regression check, `tools/frame-hitches shuttle RUN.log --limit-ms 30`
exits with an error if any logged flight turn exceeds 30 ms. The limit
applies to the chosen route, excluding loading, the first frame and
the menu or takeoff warmup.

When adding a streaming system, use `FineTerrainSnapshot::height_revision`
over the area actually sampled, including any slope or placement margin.
Use the same snapshot to build the result. A new global revision is a
reason to check that area. Keep collision updates synchronous near the
player, and give deferred visual work a per-frame budget with the nearest
objects first. Add a `MOPPE_PROFILE_ZONE` around new expensive work and a
test that an unrelated update leaves the retained result alone.
For work that borrows the world during a frame, submit private results
to the shared `FrameWorkers::Batch`. It joins before the next simulation
step, even if the host misses a drawable. Recheck the local revision
and residency before publishing work retained across frames.

## The game on Linux

`nix develop` gives a shell with Clang, CMake, Ninja, SDL3, the Vulkan
loader, headers, and validation layers, and `luv-shaderc`
(`moppe/platform/sdl/shell.nix`). The usual configure and
`cmake --build build --target moppe` then build `build/moppe`: the whole
game, drawn by the NHAL renderer through `moppe/nhal/vulkan/`, with
luv-shaderc's SPIR-V embedded, in the desktop host above.

`cmake --build build --target nhal-demo` builds the demo for Vulkan;
`./build/nhal-demo --capture /tmp/nhal.tga --frames 30` renders without a
window and writes the last frame. `MOPPE_VULKAN_VALIDATION=1` turns on the
Khronos validation layer including synchronization checks,
`MOPPE_VULKAN_DEVICE=N` picks a physical device,
and `MOPPE_VULKAN_PRESENT=mailbox|immediate` replaces FIFO presentation.

The Vulkan device needs 1.3's dynamic rendering and synchronization2,
timeline semaphores, push descriptors, and robustness2's null descriptors.
Each program's resources form one push-descriptor set (luv-shaderc folds
the families into set 0, below), its samplers immutable, and every draw
pushes its bindings; unbound slots are null. Image layouts are tracked per
texture, and a full memory barrier precedes every render pass, dispatch,
and copy, carrying the layout changes the command needs. A pass's sampled
textures are known only as its draws arrive, so each render pass records
into a secondary command buffer that the frame's primary executes after
the pass's barriers. A timeline semaphore counts submitted frames. An
abandoned recording never signals it, so `wait_idle` waits only for the
last successful submission.

`write_texture` and `create_buffer` submit their copy on its own command
buffer and return at once. The staging memory and the command buffer are
free again when the next frame completes, which the queue finishes after
the copy. Waiting there instead would drain the GPU, and the snow a rider
packs down is a texture rewritten every frame. An upload does wait when
more than 32 MiB of staging is outstanding, and so does a readback.

A small Vulkan buffer leases an aligned range from one memory type and
placement. Device pages are 8 MiB and coherent upload pages are 2 MiB.
Images, readbacks, buffers requiring dedicated memory and buffers with a
memory requirement above 1 MiB have their own allocations. The lease
stays with the native buffer to [retirement](buffer-ownership.md).
Collection drops empty pages except one hot upload page.
If an upload exhausts the CPU-visible part of video memory, Vulkan retries
that buffer on a different host-visible, coherent heap when one is available.
`MOPPE_VULKAN_MEMORY_REPORT=1` prints live and peak allocation counts,
the driver limit, cumulative allocation calls, current pages and total
leases at an idle drain. Use this with `MOPPE_VULKAN_VALIDATION=1` when
checking a new scene.

Vulkan rejects oversized dispatches and storage bindings before recording
them. For example, 4096² terrain evolution needs 131072 groups along X and
256 MiB storage bindings. On devices limited to 65535 groups or 128 MiB,
the world loader falls back to CPU evolution. A baked land skips this work.

### Profile a Linux play frame

With `build/moppe` built, run from the checkout on an idle GPU:

```sh
tools/vulkan-profile /tmp/ride ride --size 1920x1080 --seconds 5
tools/vulkan-profile /tmp/detail ride --breakdown
```

Read `profile.json` for the ranked mean, median and p95 in milliseconds.
Open `trace.json` in [Perfetto](https://ui.perfetto.dev/) for individual
passes on the GPU clock. `capture.png` shows the last measured frame.
The command uses Python 3 and SDL offscreen. It needs neither a display nor
a profiler daemon. It rejects llvmpipe. `play`, `ride`, `forest`, `boat`
and `walk` use seed 123, fair weather at 11, the default world and half
the drawable width and height. Like `tools/metal-scene`, it steps at 60 Hz
without encoding video. It discards loading and two seconds of warmup.

The span runs from the first pass's start through the end of `present`
(the draw, not the swap). It includes gaps between passes but excludes
the screenshot copy, display wait and CPU work. It is neither FPS nor a
shader occupancy measurement. Repeated labels add within a frame; absent
passes count as zero. Use the first run for the budget. `--breakdown`
uses `MOPPE_NHAL_SCENE_BREAKDOWN` to split the scene at subsystem boundaries,
which adds barriers and can change costs.

On chapel's RX 6600 XT (RADV, Mesa 26.2.0), the 300-frame ride above at
`0d208d5e` averaged 5.77 ms, median 5.69 ms, p95 7.11 ms. `scene` and
`scene, resumed` together took 4.04 ms, sun shadows 0.49 ms, depth of field
0.26 ms and motion blur 0.17 ms. In the separate breakdown, forest and far
canopy took 1.04 ms, terrain 1.00 ms, undergrowth 0.91 ms and water
(`scene: ocean`) 0.84 ms. Compare like routes on the same land and driver.

For a custom SDL run, set `MOPPE_VULKAN_PROFILE=/tmp/ticks.tsv`. The first
row gives valid bits and milliseconds per tick; subsequent rows give frame
serial, start tick, end tick and label. NHAL writes each completed query
set once, in slot retirement order, without another GPU wait. Unlike the
rolling `MOPPE_NHAL_TIMINGS=1` log this retains every sample and allows
128 passes instead of 32. Chapel reports 64 valid bits and 10 ns per tick.
RADV also exposes `VK_KHR_performance_query`, but counters need a profiling
lock and may require replay. Avoid changing card-wide clock settings for
RGP on the shared worker. Use RenderDoc for draw inspection or Tracy for
CPU correlation; neither is required for the pass budget.

### Time a Luv expression on RADV

Start with a pass budget. On an FTLC build `--shader` measures the **Luv
reference stage** in the desktop renderer. It checks the bindings and the
adjacent stage's interface first. Ordinary pass timings still measure the
embedded FTLC code. For example, to time `coarse-shore-level` in `water.lisp`:

```sh
nix develop -c tools/vulkan-profile /tmp/shore ride --breakdown \
  --shader water.vertex --lines 397
```

`luv-shaderc --spirv-lines` maps SPIR-V results to Lisp forms. Generated
expressions inherit the abstraction call site. The tool checks that the
module matches the build without debug records, brackets the first through
last result for each selected line, validates the temporary module and
substitutes it for this run only. Pick up to 63 disjoint spans. A span
can include nested expressions and other lines. Try a narrower expression
if a line spans branches without a common start or has no mapped result.

Read `shader.regions` in `profile.json`. Line 0 measures an empty pair of
device clock reads at entry. One active lane per wave (Vulkan subgroup)
records elapsed ticks, wave count and active lane count at the end of each
span. Counts are totals over measured frames. The terminal shows counts per
frame and mean ticks per wave. This needs `VK_KHR_shader_clock`, subgroup
arithmetic and storage atomics in the chosen stage.

For example, on chapel 407,122 of 1,262,143 water vertex invocations per
ride frame reached `coarse-shore-level`. Probing that call alone measured
501 ticks per wave at `ed7ed519` and 87 after moving the minimum outside
the wet-neighbor test. Its `OpImageFetch` count fell from 510 to 16.
`static_ops` counts instructions across alternative paths in the module,
not fetches executed by a vertex.

Use this to choose experiments. The clock includes stalls and scheduling,
waves overlap, and the driver can move work across clock reads. Probes can
change optimization and pass times. Never add ticks to estimate frame time
or treat them as instruction samples. Verify any saving without probes.

## The WebGPU device

`moppe/nhal/webgpu/` is NHAL on WebGPU, through Dawn's `webgpu.h` as
Emscripten binds it to the page's `GPUDevice` (docs/web.md has the build
and the page). It differs from the other devices where WebGPU does:

- Bindings are bind groups, which are immutable. luv-shaderc lowers each
  program's WGSL with its buffers in group 0, its textures in group 1, and
  its samplers in group 2 (the table below), and the device builds those
  three layouts from the program's reflection. It keeps every group it has
  made, keyed by what it binds, and releases those unused for 240 frames:
  the samplers' group is made once per program, a textures' group once per
  set of textures, and a buffers' group once per set of buffers. Uniform
  blocks bind at dynamic offsets, and so do read-only storage buffers as
  far as `maxDynamicStorageBuffersPerPipelineLayout` allows, so every slice
  of the frame arena shares a group: a slice binds a power of two of the
  arena from its start, whatever its place. After the first frames a frame
  makes no bind groups.
- Buffers bind only from multiples of 256 bytes. The renderer draws part of
  a vertex buffer by the draw's first vertex wherever the shader's index
  counts from it (`DeviceInfo::indices_count_from_first`: Metal, Vulkan,
  and WebGPU; Direct3D 12 binds the buffer from that vertex instead).
- The frame arena is ordinary memory, written to its GPU buffer when the
  frame is submitted; `Memory::upload` buffers are a CPU copy written whole
  each frame. WebGPU has no memory the CPU and GPU share.
- Slots a draw leaves unbound bind a zeroed buffer or a one-texel texture,
  as Vulkan's null descriptors read; a texture the pass renders into reads
  the same way.
- A triangle strip's pipeline names the index type whose all-ones value
  restarts it, so a strip has a pipeline per index type, made on first use.
- Depth textures and other unfilterable formats read through the nearest
  sampler (binding 2) or a comparison, never a filtering one. The terrain's
  32-bit float textures are filtered, which needs the `float32-filterable`
  feature. WebGPU's RG16Snorm is optional and, in Dawn, unfiltered, so the
  device keeps such textures as RG16Float.
- Nothing may wait for the GPU on the page's thread: `wait_idle` returns at
  once, and captures and pass timings (the `timestamp-query` feature, read
  back one frame at a time when `MOPPE_NHAL_TIMINGS` asks) arrive in a
  later frame. The browser presents the canvas when the animation frame's
  callback returns, and `next_frame_timing` is that frame's time on the
  document's timeline.
- Storage textures, texture arrays, cubes, and volumes are not bound yet:
  the reflection does not carry a storage texture's format, and no world
  program uses them.

## What the Xbox allows

Measured by nixbox's `probes/d3d12-caps` and `probes/swapchain`:

- Shader model 6.4, compiled by DXC on the build host (it signs DXIL). No 6.5
  or 6.6, so no `ResourceDescriptorHeap` indexing and no buffer pointers in
  shaders. No mesh shaders, ray tracing, enhanced barriers, or 16-bit math.
- Resource binding tier 3: root descriptors by GPU address, unbounded SRV
  tables, a 1,000,000-descriptor shader-visible heap, `ExecuteIndirect` with
  root constants. Waves are 64 lanes.
- Every scene format renders, blends, multisamples, and resolves.
- A 3840x2160 swapchain for the 1080p CoreWindow reaches the TV natively;
  HDR10 and scRGB swapchains are accepted.

## Sharing the Xbox

The console is shared with other agents. Deploying through nixbox takes the
console lease that its Device Portal proxy grants (`tools/xbox-proxy` in
nixbox): `nix run .#deploy-nhal-xbox` waits its turn, installs, and holds the
console for `--hold` seconds (default 300) so the demo can be watched;
`nix run github:mbrock/nixbox#xbox-lease -- release` gives it back sooner and
`-- status` shows who has it.

## The API

`moppe/nhal/nhal.hh` is the whole surface. Resources are handles into the
device's tables; destroying one retires it once the frames that might use
it have completed. Between `begin_frame` and `end_frame` the device records
one command stream:

- render passes (colour attachments with load, store, clear, and MSAA
  resolve; a depth attachment) and compute passes, each labelled;
- pipelines made from a program's reflection plus each backend's code (MSL
  source compiled at pipeline creation, DXIL compiled ahead of time);
- bindings by binding number, in the families below: buffers by GPU
  address (device buffers or slices of the frame's upload arena), textures,
  and storage textures;
- draws and indexed draws, direct or indirect, and dispatches, direct or
  indirect, with arguments a compute pass may have written;
- `copy_to_buffer` from the arena, `capture_frame` for readback, and
  `pass_timings`, the GPU time of each labelled pass of the last completed
  frame.

Render passes, dispatches (even within one compute pass), and buffer copies
see earlier writes in command order. The renderer cannot narrow that order
with stage masks: a missing dependency would race on Metal while stronger
barriers elsewhere hid it. This is GPU ordering, not a CPU wait. A draw
still cannot sample its own attachment. Buffer copies use whole four-byte
words at aligned offsets so WebGPU never has to round up a write.

Metal 4 orders passes with queue-stage barriers and successive dispatches
and blits with encoder barriers. WebGPU orders usage scopes itself. Vulkan
uses the full barriers described above. Direct3D 12 tracks texture states
and each buffer's state within the frame (buffers decay to COMMON between
command lists), transitioning where a binding, an index buffer, or an
indirect argument needs it, with UAV barriers between writes.

During a frame Direct3D 12 records initial buffer and texture uploads on
the frame's command list and retires staging resources at its fence.
Each of the three slots reserves 2 MiB after its 16 MiB draw arena for
small uploads. Setup and drawing use one cursor until the slot changes.
Texture copies use aligned offsets within that buffer. Larger uploads
or bursts that run out of room still get dedicated staging buffers.
Between frames, uploads share a setup list for the upcoming frame slot.
Submit it on the same queue ahead of the frame and keep both source and
destination alive until the frame fence, including when a newer tile
replaces a handle before the draw. Readback, an explicit idle wait or a
full batch (16 MiB or 128 copies) drains setup synchronously. An ordinary
streaming update can now replace a mesh or text while older frames run.

Consecutive draws can
reuse the last copy of an identical texture descriptor table after checking
transitions and attachment hazards. Metal caches argument table entries
for the frame and pipeline state for each command encoder.

The demo (`moppe/nhal/demo`) exercises all of it: a compute pass sways
9000 spruces, culls their bounding spheres to the view frustum, and appends
the visible ones through an atomic into the camera's indirect draw (the
host zeroes its instance count first); a depth-only pass casts every tree's
sun shadow from a second record; the scene draws terrain, trees, and sky in
RGBA16F with reversed-Z; and the tonemap writes the drawable.

The scene has two modes (U on the Mac, X on a controller):

- **Temporal upscaling**, the default: the scene renders at half the
  drawable's size per axis with a 16-step Halton jitter, single-sampled, and
  writes each pixel's screen motion (RG16F, unjittered, last frame's place
  minus this frame's, in texture coordinates): the terrain by the camera's
  movement, the trees by the camera's and the wind's (the wind pass keeps
  last frame's sway too), the sky by the camera's turning. A resolve pass at
  the drawable's size follows the motion of the nearest surface in each
  pixel's 3x3 neighbourhood back into the history, fetches it through a
  five-tap Catmull-Rom filter, clamps it to the neighbourhood in YCoCg, and
  blends in a tenth of the new sample, more as the pixel moves faster (as
  Luft's resolve does). It is portable Luv code, so the Xbox, which has no
  MetalFX, gets it too. It is softer than 4x MSAA.
- **Native**: the scene at the drawable's size with 4x MSAA, resolved.

GPU time per pass, measured by NHAL:

| Pass | Xbox Series X, 3840x2160 | Apple M5, 2560x1440 |
| --- | --- | --- |
| wind and culling (compute) | 0.01 ms | 0.03 ms |
| sun shadow, 4096x4096 | 0.60 ms | 1.9-3.7 ms |
| scene, temporal (half size, with motion) | 0.75 ms | 1.0-2.4 ms |
| temporal resolve | 0.70 ms | 0.9-3.8 ms |
| scene, native 4x MSAA | 6.8 ms | 3.1-3.4 ms |
| tonemap | 0.30 ms | 0.3-0.5 ms |

At 4K with 4x MSAA the Xbox's scene is bound by fill, which culling barely
helps and upscaling cuts from 6.8 ms to about 1.5 ms with its resolve; the
M5's timings vary with its clocks.

## Cinematic lighting

Desktop play starts with cinematic lighting at its usual render scale.
It adds diffuse reflection, local shadows and [rock relief](rock-relief.md)
to High's [ground contacts](ground-contacts.md) and stone shading.
Select `--graphics-quality high` to skip these additions, or
`--graphics-quality cinematic` for the full cinematic preset.
Compare lighting with `MOPPE_GI=off`, `screen`, `terrain` or `trace`.
This keeps the material at the hit. To compare light on ordinary stone,
set `MOPPE_ROCK=off MOPPE_CONTACT=off` in both runs. The console reports
which path started. A machine without ray queries can still see the
ground beyond the edge of the screen.

The standard renderer keeps its colour and motion targets. Cinematic
materials add two guides at the same winning depth. One holds linear
base colour and metallic fraction in RGBA8. The other holds a signed
world normal and roughness in RGBA16F. The manifest pairs the shader variants
from each material's own definition. Transparent passes leave the
guides untouched.

The [light pass](../moppe/renderer/core/indirect_pass.cc) runs on the
opaque scene after ambient occlusion, before water and glass. It works
at half the scene width and height. The three sources add detail in
order.

1. **Screen.** For each receiver, both sides of a rotating line
   gather colours from nearby surfaces facing it. Four depth samples
   on each side contribute only when they cover a new part of the
   horizon. The line turns over eight frames. A soft limit on
   highlights keeps a chrome reflection from becoming a second lamp.
2. **Terrain.** A 128 m square of cached ground, centred on the camera
   and snapped to half-metre cells, records height and outgoing light.
   Sun, cloud, moon and the local lights all affect the field.
   [The ray walk](../moppe/renderer/shaders/core/ground_rays.lisp)
   tests the first entry into that same bilinear height surface. It
   travels up to 19 m for a bounce or 48 m for a lamp, stopping earlier
   at a mesh. The screen path still works without the material cache.
3. **Mesh.** When supported, the same ray also queries nearby opaque
   surfaces. The [local geometry](../moppe/renderer/core/ray_geometry.cc)
   comes from retained shadow casters, the spatial index of trunks
   and the resident boulder tiles.
   For a camera outside the player's collision window the forest stream
   also retains the stems of the camera tile and its eight neighbours.
   These share the visual tile plan and never enter the physics world.
   The renderer budgets 10,240 triangles including up to 128 trunks.
   Within that budget, [loose stone](../moppe/renderer/world/boulder_hull.cc)
   gets at most 1,920 faces. Up to three close blocks use all 320 faces
   each. Smaller stones above 28 cm radius use closed 80-face meshes.
   The CPU reuses the draw's icosphere and reconstructs its five cuts
   from the seed, radius and ground normal. Snow and moss caps, chips,
   leaf cards, glass and small details can be missing. The GPU compares
   distances so a bank can hide a mesh and a wall can hide the ground.

A ridge can stand between two samples of a long ray. The ground pass
writes a small index each frame, one float4 per half-metre cell and one
per four-metre block (1,040 KiB in total). Two tilted planes enclose
each block. Fit the average slope of opposite edges, then move both
planes out to include the 81 heights. The difference between a bilinear
patch and a plane has its extrema at the corners. The ray only needs to
visit cells in the part of its path between those planes.

Within a cell the height along the ray is quadratic. Take the root at
which the ray enters the soil, even when it leaves the soil within
that same cell. The 3 cm height bias stays the same throughout. The
result follows the half-metre lighting grid. Finer relief and the
terrain triangles between samples can still differ from this surface.
At a grazing touch, floating-point rounding can change which side wins.

Each half-resolution sample spends one ray. In strong local light it
tests the dominant lamp and attenuates an estimate of that lamp's share
of the light. Elsewhere it estimates a diffuse bounce. Nearby lights
share the forward renderer's cell index. This is a local approximation
and can miss a second lamp casting a different shadow.

A diffuse ray also measures the sky hidden by the nearest solid. A
stone behind the camera can shelter one side of a root. The full
effect reaches half a metre and fades to the horizon lighting at four
metres. Downward directions carry less sky. Estimate the ambient share
of the light from the sky, the normal and a sun shadow test. As with
the lamp, this attenuates a fraction of the existing opaque colour.
It does not separate out every specular highlight or emissive patch.

Start the diffuse ray 11 mm along the normal. The lamp keeps its
larger clearance. At the foot of a stone the visible gravel can be a
few centimetres below the lighting grid. A ray pointing into the bed
from there has no entering root. Test the sign and slope of the gap
at its origin for ambient visibility alone. A ray heading out of
the soil still sees the sky. The distances used to light the terrain
and shadow the lamps stay the same.

For diffuse rays the angular samples advance on the half-resolution
grid over 256 frames. The two directions through the sample square
spread the rays within the 5×5 filter. A small fixed offset per cell
breaks up the remaining patterns. Two transposed noise ramps on even
full-resolution pixels used to leave diagonal bars across snow.

The [filter](../moppe/renderer/shaders/core/indirect.lisp) measures
variation across the receiver's tangent plane. Motion maps it to the
previous frame, accounting for both frames' jitter and scene sizes.
History from other surfaces is rejected. The current light distribution
limits how far the stored value can pull the result. A patch of snow
can reflect light even when all 25 rays miss it for a frame. Allow
roughly one daylight sample of leeway in the diffuse estimate, less
in motion. The sign of alpha distinguishes lamp loss from sky loss.
Average their magnitudes to keep both shadows at the edge of a beam.
Lamp visibility keeps a separate, tight clamp so a moving
headlamp can leave stationary ground behind. A cut, skipped pass or
reallocation discards history. Full-resolution reconstruction uses the winning
surface's own colour and metallic fraction.

`MOPPE_GI_VIEW=albedo|normal|roughness|bounce|visibility|sky` inspects
the guides and lighting. The bounce view shows reflected light at six
times its linear intensity. The visibility view is white where no lamp
is obscured. The sky view shows the unweighted fraction open to the
local sky, cubed for contrast. Pixels spent on lamps contribute no
sky shadow. Water and transparent surfaces are drawn later.
`MOPPE_NHAL_TIMINGS=1` splits out ground radiance, ground cells, ray
generation, ray queries, diffuse gather, filter and reconstruction.
Try a night ride through roadside birches on the default desktop extent.

```sh
MOPPE_CLOCK=21.5 MOPPE_WEATHER=fair MOPPE_DAY=0 MOPPE_HUD=none \
MOPPE_CRUISE_MACHINE=bike MOPPE_DEMO_ROAD=83274 \
tools/record /tmp/birches.mp4 cruise --size 800x450 --start .65 \
  --seconds 2 --fps 30 --control 'wait .18' 'scroll 400 225 2' \
  'hold Right .29' -- --seed 129 --graphics-quality cinematic
```

On a compatible Mac, `MOPPE_TEMPORAL_RESOLVE=denoise` additionally
uses MetalFX denoising on the whole image. The local light filter runs
with either reconstruction path.

## Optional lighting hardware

Build the device tests in a developer build with testing enabled. They
run without opening a game window. Unsupported features print a skip.

```sh
cmake --build build --target nhal-light-tests
MTL_DEBUG_LAYER=1 ./build/nhal-light-tests                 # Apple silicon
MOPPE_VULKAN_VALIDATION=1 ./build/nhal-light-tests        # Linux
```

The [terrain tests](../tests/nhal/ground.cc) run the same shader on a
one-cell ridge, both directions across a saddle, a buried origin and
rays parallel to the grid. They also check the lamp range and a nearer
mesh cutoff, including on devices without hardware ray queries.

`Device::trace_rays` records one local triangle build and a batch of
closest-hit queries between passes. Positions live in the current
upload arena. Rays and results stay in GPU buffers. A miss has negative
distance, and a rejected batch returns false before a consumer can read
a previous frame's hits. The hard limits are 32,768 triangles and
2,359,296 rays. Each frame in flight owns its build resources until the
frame retires. The tests move the geometry while earlier frames are
still in flight and check closest hits, misses and barycentrics.

Metal uses a Metal 4 compute encoder and the device's ray tracing support.
Vulkan needs buffer device addresses, acceleration structures and ray
queries. The build looks for `glslangValidator` to compile the small
[query kernel](../moppe/nhal/vulkan/closest_hit.comp). A build without
it, or with `-DMOPPE_VULKAN_RAY_QUERY=OFF`, works without this feature.
See [Metal feature tables](https://developer.apple.com/metal/Metal-Feature-Set-Tables.pdf)
and [Vulkan ray queries](https://docs.vulkan.org/samples/latest/samples/extensions/ray_queries/README.html).

`Device::temporal_denoise` combines reconstruction and noise removal.
Keep this path opt-in for noisy lighting. It needs a fixed scene size,
costs more than the ordinary scaler and can soften fine ground detail.
`supports_temporal_denoise(size)` checks both axes before the renderer
fixes the input size or allocates separate albedo, roughness and mask
targets. During resize, ordinary temporal upscaling or the portable
resolve can take over while the new effect is built. A cut or a gap
resets the denoiser's history.

The MetalFX input is scene-linear HDR with neutral exposure. The game
meters the reconstructed result. Guides provide linear diffuse and
specular albedos, signed world normals and roughness. Motion runs from
current to previous unjittered UV and the device scales it to input
pixels. Camera matrices share a fixed origin for the life of a history
so they retain small eye movements far from the world origin.

A taillight moves across the road independently of the asphalt's motion.
The [guide pass](../moppe/renderer/shaders/core/material_guides.lisp)
compares the new colour to reprojected HDR history. It rejects isolated
differences in coverage and writes coherent lighting changes to one
optional R8 texture. MetalFX uses this texture for both reactive and
denoising strength masks. A value of one favours the current frame.
The device test moves a noisy edge, changes exposure and resizes with
frames in flight. See
[Apple's denoising guidance](https://developer.apple.com/videos/play/wwdc2025/211/).

## The binding contract

A program is a set of stages (vertex + fragment, or compute) whose resources
are linked by name. Every resource has a kind and a binding number. Binding
numbers are per kind family, and the families map onto each backend like this:

| Luv resource | Family | Metal 4 | Direct3D 12 HLSL | D3D12 root signature | Vulkan (set 0) |
| --- | --- | --- | --- | --- | --- |
| `:uniform-block` | buffer | `constant B& n [[buffer(i)]]` | `cbuffer n : register(b i)` | root CBV | uniform buffer at `i` |
| `:storage-buffer` (read) | buffer | `device const T* n [[buffer(i)]]` | `StructuredBuffer<T> n : register(t i, space0)` | root SRV | storage buffer at `i` |
| `:storage-buffer :access :read-write` | buffer | `device T* n [[buffer(i)]]` | `RWStructuredBuffer<T> n : register(u i)` | root UAV | storage buffer at `i` |
| `:texture-2d`, `:depth-texture-2d`, `:uint-texture-2d` | texture | `texture2d<…> n [[texture(i)]]` | `Texture2D<…> n : register(t i, space1)` | one descriptor table, t0–t15 space1 | sampled image at `16 + i` |
| `:texture-2d-array`, `:depth-texture-2d-array`, `:texture-cube`, `:texture-3d` | texture | `texture2d_array<…>`, `depth2d_array<float>`, `texturecube<…>`, `texture3d<…>` at `[[texture(i)]]` | `Texture2DArray`, `TextureCube`, `Texture3D` at `register(t i, space1)` | same table | sampled image at `16 + i` |
| `:read-write-texture-2d` | storage texture | `texture2d<…, access::read_write> n [[texture(16 + i)]]` | `RWTexture2D<…> n : register(u i, space1)` | a UAV table, u0–u15 space1 | storage image at `32 + i` |
| `:sampler` | sampler | `sampler n [[sampler(i)]]` | `SamplerState` or `SamplerComparisonState n : register(s i)` | static samplers | immutable sampler at `48 + i` |

WGSL puts each family in a bind group of its own, at its binding number:

| Family | WebGPU WGSL |
| --- | --- |
| buffer | `var<uniform> n: B`, `var<storage, read> n: array<T>`, or `var<storage, read_write> n: array<T>` at `@group(0) @binding(i)` |
| texture | `texture_2d<f32>`, `texture_depth_2d`, `texture_2d<u32>`, and the arrays, cubes, and volumes at `@group(1) @binding(i)` |
| storage texture | `texture_storage_2d<format, access>` at `@group(1) @binding(16 + i)` |
| sampler | `sampler` or `sampler_comparison` at `@group(2) @binding(i)` |

- Buffer binding numbers are unique across uniform blocks and storage buffers
  (Metal shares one buffer index space); 0–15.
- Texture binding numbers are 0–15, and so are storage texture binding
  numbers, which are a separate family. NHAL copies each draw's textures into a
  contiguous range of the shader-visible heap; true bindless (an unbounded
  table indexed by the shader) is a later, separate resource kind.
- Samplers are a fixed standard set, chosen by binding number. A sampler used
  with `sample-compare` is a comparison sampler in HLSL.

  | Binding | Sampler |
  | --- | --- |
  | 0 | linear filtering, clamp to edge |
  | 1 | linear filtering, repeat |
  | 2 | nearest, clamp to edge |
  | 3 | linear comparison (`less-equal`), clamp to edge |

- The descriptor `:set` is 0 or absent.
- Uniform blocks hold `vec4` lanes at 16-byte offsets and `mat4` members as
  four consecutive column lanes (`std::array<float, 16>` in the header,
  element `[4c + r]`; HLSL declares them `row_major` and multiplies with the
  operands swapped, so the meaning is column-major everywhere). The C++ struct,
  MSL `constant`, and HLSL `cbuffer` layouts agree without packing rules.
- Storage buffer elements are 1-, 2-, or 4-component scalars or vectors,
  `mat4`, or a structure declared with `define-shader-struct` whose fields
  follow the same rule and start aligned (32-bit scalars at 4, 2-vectors at 8,
  4-vectors and `mat4` at 16) with a size that is a multiple of its alignment.
  No padding is implied, so SPIR-V std430, MSL device memory, HLSL
  `StructuredBuffer`, and C++ agree; the header emits each such structure with
  `static_assert`s on its size and every field's offset.
- There are no vertex buffers or input layouts: vertex stages pull from
  storage buffers with the `:vertex-index` and `:instance-index` built-ins.
  Index buffers are allowed.


Inter-stage values: a vertex output or fragment input at `:location n` is HLSL
semantic `LOCATIONn` and MSL `[[user(locnN)]]`; the `:position` built-in is
`SV_Position`; fragment output `:location n` is `SV_Target n`. The HLSL
fragment input signature is always `SV_Position` followed by every vertex
output, since Direct3D matches stages by layout.

Clip space: shaders write `:position` in the language's convention, y down
(Vulkan's), and the MSL, HLSL, and WGSL lowerings negate y, so what reaches
Metal, Direct3D, and WebGPU is their y up with depth 0..1; SPIR-V keeps it as
written, under an ordinary viewport. Renderers use reversed-Z.

In fragment stages `:frag-coord` is pixels from the top-left at pixel
centres, depth in z, and 1/clip-w in w on every backend (HLSL rebuilds w from
`SV_Position`). Which winding is front, for `:front-facing` and culling, is
pipeline state (`front_counter_clockwise`).

Storage textures declare a format (rgba32f, rgba16f, rgba8, r32f, r32ui),
which the JSON records. Reading rgba16f or rgba8 storage textures needs typed
UAV loads beyond the base formats on Direct3D 12: the Xbox reports the
additional-formats option, though its per-format query lists typed loads
only for R32F and R32 uint, so prefer r32f/r32ui for read-modify-write. The
storage texture table is visible to every stage.

## What `luv-shaderc` produces

`nix run .#luv-shaderc -- --out DIR [--target msl|hlsl|spirv|wgsl]... FILE.lisp`
(this repository's flake pins the Luv version). Source files are plain
`define-shader`, `define-shader-function`, and
`(define-shader-program NAME :vertex V :fragment F)` (or `:compute C`) forms
in the `luv.shader-user` package. Entry points are `NAME_STAGE`; file names
and namespaces are the program name in snake_case. For each program, into the
output directory:

- `NAME.STAGE.metal`, one MSL document per stage.
- `NAME.STAGE.hlsl`, one HLSL document per stage, compiled by DXC with
  `-T vs_6_0` / `ps_6_0` / `cs_6_0` (or higher, up to 6.4) and the entry point
  named in the manifest.
- `NAME.STAGE.spv`, one SPIR-V module per stage, from Luv's Vulkan lowering,
  its entry point named as in the other languages and every resource in
  set 0 at its family's base plus its binding (the table above).
- `NAME.STAGE.wgsl`, one WGSL module per stage, each family in its bind
  group (the table above).
- `NAME.json`, the reflection manifest: stages and entry points, every
  resource (name, kind, binding, stages, byte size, uniform members and
  offsets, storage element type), and the fragment outputs.
- `NAME.hh`, the same reflection as C++ for NHAL, and one struct per uniform
  block whose members are `std::array<float, 4>` lanes named after the
  shader's members, with a `static_assert` on its size:

```cpp
// Generated by luv-shaderc from terrain.lisp; do not edit.
#pragma once
#include <moppe/nhal/reflection.hh>
#include <array>

namespace moppe::nhal::shaders::terrain {
  struct FrameState {
    std::array<float, 4> camera;
    std::array<float, 4> sun_direction;
  };
  static_assert(sizeof(FrameState) == 32);

  inline constexpr Resource resources[] = {
    {"frame_state", ResourceKind::uniform_block, 0,
     stage_vertex | stage_fragment, sizeof(FrameState)},
    {"heights", ResourceKind::storage_buffer, 1, stage_vertex, 0},
    {"albedo", ResourceKind::texture_2d, 0, stage_fragment, 0},
    {"linear_clamp", ResourceKind::sampler, 0, stage_fragment, 0},
  };
  inline constexpr Program program {
    .name = "terrain",
    .vertex_entry = "terrain_vertex",
    .fragment_entry = "terrain_fragment",
    .compute_entry = nullptr,
    .resources = resources,
    .color_outputs = 1,
  };
}
```

`moppe/nhal/reflection.hh` defines `Resource`, `ResourceKind`, the stage bits,
and `Program`; it is the C++ half of this contract.
