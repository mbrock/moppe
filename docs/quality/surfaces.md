# Landscape surfaces and the renderer

**Packed detail now stays linear.** The rider, structure, sand and digger
sheets use the same linear encoding as the ground, foliage and clouds. For
motion quality, start with the roadside spruce cutout and the grazing road
at reduced scene scale, not a blanket increase in texture resolution.

**A** means routine play or close inspection, **B** recurring or local,
**C** rare or low impact. Priority describes exposure, not proof of a
visible defect. Treat risks as source observations unless a capture is cited.
Unless marked **measured** or **reported**, visual failure modes below
are things to test, not observations. Paths without a prefix start in
[moppe](../../moppe/). The inventory covers renderer inputs and consumers,
not individual imported meshes, disk images, props or HUD screens.

## What reaches the shader

* **A — Mesh detail.** [Swatch packing](../../moppe/render/surface_detail.cc#L192-L223)
  writes linear bytes: tint divided by 1.5 and a roughness offset above;
  two signed slopes, relative height and cavity visibility below. The
  2048² atlas carries skin, hair, linen, twill, leather, canvas, metal and
  wood. A 1024² sheet carries concrete and zinc. Each tile has 480² useful
  texels plus 16 wrapped texels per edge. [Scene sampling](../../moppe/renderer/shaders/core/scene.lisp#L393-L460)
  derives LOD before wrapping, clamps to 0–5, offsets the UV near the eye
  and perturbs a derivative-built tangent frame. This is parallax, not
  silhouette displacement. Detail fades at a degenerate UV chart. Water
  beads, hair clumping and film wear are shader effects.
* **Corrected upload.** [Resources](../../moppe/renderer/core/resources.cc)
  uses `rgba8_unorm` for explicit linear data. The old sRGB conversion took
  flat slope byte 128 from 0.502 to 0.216, giving **−0.572 instead of zero**
  after decoding. The [mip builder](../../moppe/render/texture_mips.cc) now
  averages these channels independently, so cavity cannot weight height.
  Ordinary images and pre-encoded building tiles still use sRGB. The tile
  cache distinguishes both encodings. Test flat and sloped swatches at 0 and
  5, varying only alpha. Check neutral tint and the direction of the lit
  slope under a rotating light. `MOPPE_SURFACE_DETAIL=0` is a useful
  control, not a fix. Check legacy relief images' actual encoding separately.
* **A — Sampling contract.** `TextureFilter::Mipmap` requests a full chain
  on this path; otherwise there is one level. Supplied levels override
  generation. `TextureDesc::wrap` and `max_anisotropy` are not forwarded
  here. The shader selects a standard sampler: linear repeat for ordinary
  meshes and sprites, linear clamp for HUD pictures, nearest clamp at level
  zero for `raster`, comparison for shadows. See [Vulkan samplers](../../moppe/nhal/vulkan/vulkan_device.cc#L2008-L2027).
  A request for 8× is not evidence of anisotropic filtering. Check an
  oblique printed map and deck for blur and wrap seams before adding a
  dedicated sampler. The ground's explicit four taps are independent.

### Runtime images outside the main landscape passes

| Priority and producer | Actual surface and sampling | Risk to check |
|---|---|---|
| B · `game/bridge_render.cc`, `shared/tiled_texture.cc` | Timber deck triangles, face normals, dielectric roughness 0.86 in `start_deck`. Relief mode reads R as brightness, GB as slopes, not RGB colour or a full normal map. Structural concrete/zinc use the swatches above. | Repeated grain at grazing angles; compare the deck and the road ribbon independently. |
| B · `game/map_sheet.cc`, `kiosk_map.cc`, `field_guide.cc` | CPU map ink, local map with supplied levels, kiosk map and software-projected specimen sheet. Mipmapped colour/alpha, no intrinsic normal, AO or relief. Mount lighting depends on the draw path. | Thin lines, atlas bleed and visible opposite edge on a repeat sampler. Check the smallest displayed scale. |
| B · `game/sprites.cc`, `wildfire.cc`, `sauna_fx.cc` | Generated soft discs, flakes, flame masks (128² and 64²), 96² vapour: single-level linear filtering, tint/alpha, no PBR maps. Sauna charcoal is a mipmapped 192×48 colour image. | Fast shrinking or overlapping quads can pulse or leave trails. Check transparent borders before adding mips to soft gradients. |
| C · `game/lunar_realm.cc` | Separate chunk mesh, terrain normals, vertex tint, dielectric roughness 0.94 and a repeating mipmapped 256² RGB regolith tile. Microcraters are colour, not additional height or AO. | Repetition and loss of grain at low angles. |

## Ground and ways

The [map surface](../../moppe/map/surface.cc) feeds three different scales.
Do not infer a missing height map from a flat-looking colour tile.

1. **A — Shape.** [Terrain upload](../../moppe/game/terrain.cc) →
   [TerrainPass](../../moppe/renderer/world/terrain_pass.cc) → `terrain.lisp`.
   Vertex-pulled strips use R32F elevations and RG16Snorm normal XZ
   (rebuild Y), plus streamed R32F refined heights. `terrain/fine_terrain_cache.cc`
   and `tile_refinement.hh` supply local shape. Five mesh levels morph to
   parent triangles over [48–72, 224–304, 480–640 and 1024–1408 source
   cells](../../moppe/render/terrain_lod.hh), not metres. Road cuts and snow
   lifting are distinct from the base grid. Check silhouettes and lighting
   separately at patch edges and after a cut outruns tile uploads.
2. **A — Distribution.** [Surface presentation](../../moppe/game/surface_presentation.cc)
   writes six linear RGBA8 fields, not colour maps. Landscape = moisture,
   erosion, deposition or river-bed fineness, forest. Ground = signed shore,
   snow support, trail, home. Plants = lichen, heather, bilberry, sphagnum;
   more plants = dwarf birch, sedge, alvar, limestone. Scars = fireweed,
   grazing, recent burn, recovery. Bedrock = exposure and spring fen in RG.
   Ground keeps its native grid; others are reduced to at most 2048 per
   axis. These have one level. A thin biome boundary can be lost at upload;
   more fine noise cannot restore it.
3. **A — Dry cache and live finish.** [MaterialCache](../../moppe/renderer/world/material_cache.hh)
   scrolls eight bordered 512² rings around a global 1024² tile in four
   1024×3072 RGBA8 targets. [Bake outputs](../../moppe/renderer/shaders/world/terrain.lisp#L4772-L4794):
   RGB/roughness; slope pair/powder/signed substrate; normal XZ/compaction/
   signed puddle versus limestone; grain strength/closure/canopy density/
   warmth. Ring blends and coarse B-spline sampling replace ordinary mips.
   `shade-ground-dynamic` restores close detail, rain, pools, surf, tracks,
   shadow and haze. It broadens roughness with normal derivatives and uses
   dielectric `material-light`, not metallic rock. Compare the same view
   with `MOPPE_TERRAIN_CACHE=0` to isolate baked transitions from live detail.

[GroundAtlas](../../moppe/render/ground_detail.hh) is generated by
`render/ground_detail.cc`: eight 512² tiles in linear 2304×1152 RGBA8,
32-texel periodic borders, seven levels. `ground-detail.lisp` wraps taps
within a tile. `ground-width` measures surface area with a grazing bound;
`project-ground` uses the minor axis for LOD and up to four taps along
the major axis for deposits. Not every noise term uses this filter. A
further mip would mix tiles. The following are distinct uses of this data.

| Priority and surface | Production, lighting and relief | LOD and residual risk |
|---|---|---|
| A · turf, peat, forest litter, ash, heath, fen | `terrain.lisp` mixes the field readings with multiscale grain/slope/mosaic, soil height/grades/root mat and leaf/straw/chip/shade masks. Colour, roughness, slope normals, contact darkening and bounded litter parallax; not displaced leaves in the terrain mesh. `contact.lisp` adds local root, shrub, stone and scree occlusion from nearby records. | Footprint fades and rotated periods help. Inspect the crossover to actual litter geometry, oblique root edges, and whether contact plus screen AO doubles the dark rim. |
| A · sealed roads, paint, shoulders and aprons | `terrain/road_alignment.cc`, `road_formation.cc` and `road_surface.cc` feed the segment search, grade, crossfall, cuts and ribbons in `terrain.lisp`. `pavement.lisp` derives binder, polish, cracks, patches, basins and markings. Matching half-metre aggregate and paint tiles encode height, slopes and mineral tone or film coverage; fresh paint changes roughness too. Pool reflections are separate. | Along/across pixel widths, filtered aggregate and paint. Four finest cache rings carry road colour, coarser terrain gets a live overlay. Check line width, wet highlights and a colour step at the transition, especially at bridge ends. |
| A · gravel, ruts, footways and worn turf | `terrain/roadbed.cc` and `roadbed.lisp` mirror the surveyed bed: traffic, wetness, stone, roots and maintenance shape real ruts and heaps. `tread.lisp` handles worn margins, sole/lug marks, broken turf and close grit. One-metre chip and quarter-metre fine beds carry height, grades and mineral/shade. `tread-tiles.lisp` computes control vertices and draws near field/tread and shadows. Fragment grit is not wheel geometry. | [TreadTiles](../../moppe/renderer/world/tread_tiles.hh) uses 1–64 intervals per edge and joins unlike neighbours; ordinary ribbons remain, including decks. Compare `MOPPE_TREAD_TILES=0` for cracks, moving tread imprints or a specular seam. |
| B · granite, limestone and shingle | `stone.lisp` shares 16 m periodic 3D mineral noise and derivatives, fissure intersections, blockers and glints with blocks. Steep land uses triplanar detail; granite/lichen has its own atlas tile. `shingle.lisp` intersects pebble profiles, shades their shadows and mixes wet sand and grains. Real shelves come from land refinement, not these fragment hits. | Footprint-based bevel/pebble fades and camera-relative phases. Check mica flashes, sand ripples and grazing parallax against a silhouette. |
| B · erratics, scree, stepping stones | `game/boulders.cc`, `river_stones.cc` → `renderer/world/boulder_field.cc`, `boulder_hull.cc`, `boulders_pass.cc`. `boulders.lisp` culls and splits shaped hulls, scatters small chips, morphs vertices/normals and adds snow caps. Mineral colour, moss and crevice AO, wet-collar roughness, normal variance and specular mica. | Projected-size levels and separate shadow LOD. Check a split edge against snow and the near scree window against ground contact. |
| B · snow and tracks | `terrain-snow.lisp`: climatic support, thaw, wind drifts, crust, crystals, sky and transmitted sunlight. A moving single-level R8 pack modifies relief and self-shadow. The mantle lifts geometry; fine grids can take track displacement, coarse ones use a bounded view-ray correction. | Crystal sizes blend by footprint. Check moving glints, a groove crossing grid levels and the pack boundary. Neither the fragment hit nor the sparkle changes collision. |
| B · covered street and tunnel | `flagstone.lisp` derives stable bay coordinates, slab joints, bevels, cover and reflected soffits; `terrain.lisp` cuts portals. `core/enclosed.lisp` uses mesh normals or tile slopes, tint, metal and roughness, repurposes coat for damp polish and AO for sky aperture, and broadens local lamp highlights. | Inspect oblique joints, portal depth edges and moving highlights across lamps. Bevel shading alone cannot resolve a subpixel gap. |

## Vegetation

[Forest planning](../../moppe/game/forest_plan.cc), recruitment and
`game/forest.cc` supply stands and streamed trees. [SceneLod](../../moppe/render/scene_lod.hh)
smooths the internal focal scale for plant selection, not the actual pixel
footprint. Plant lighting uses custom direct, sky, transmission and accent
terms. **The roughness numbers below are outputs for optional guides, not
evidence of GGX shading or authored roughness textures.** Metal is zero.

| Priority and producer | Material and geometry | Filtering and risk |
|---|---|---|
| A · trunks, snags, branches, roots | `render/tree_archetypes.cc` → `renderer/world/forest_pass.cc` → `forest.lisp`. Species/variant geometry, bark relief, birch grain, moss, crevice and root contact, slope-sheared flare. Wood guide 0.85. | Projected-size tiers, thin-stem widening/thinning, complementary masks, simpler shadow shapes. Check bark sliding and root skirts when refined ground arrives. |
| A · sprays, needles and falling leaves | [Foliage baker](../../moppe/render/foliage_atlas.hh) generates two 1536² atlas pairs: 6×6 sprays and 3×3 spruce shoots. Linear RGBA8 = blade shade, colour shift, twig, coverage; second = tangent XY, cluster AO, transmission. Crown normal plus synthetic local basis, wind deformation, seasonal colour and frost. Spray guide 0.79. Falling leaves have their own flight and silhouette shader in `forest.lisp`. | Dilated edges, alpha-weighted mips with per-tile coverage matching at 0.42. [RMS LOD](../../moppe/renderer/shaders/world/forest.lisp#L1319-L1394) clamps to 0–5 with −0.30 bias, up to −0.55 more for nearby spruce. Hard alpha test plus temporal fades can pulse in motion even with matched mip coverage. |
| B · stand and distant canopy | `stand_bricks.lisp` builds representative 16/32/64 m cells with occupancy shade. `render/crown_atlas.cc` projects folded boughs into 256² RGBA side/top coverage and premultiplied exposure, four levels. `far_canopy.lisp` lifts a terrain-following shell with species and closure fields plus repeated crown normal/AO/height. Both guides 0.80. | Five individual tiers (finest spruce only) → stand → shell. Density-weighted species, max peak height, mipped closure and relief, complementary masks. A representative crown need not match a streamed tree. Check skyline coverage and hue after a cut or zoom. [Transitions](../forest-lod.md). |
| A · grass, heather, ferns, heads and flowers | [GrassPass](../../moppe/renderer/world/grass_pass.cc) binds land, stand and water fields. `grass.lisp` generates tiles and instances, bends blades, shades normals, transmission, sheen, root shade and petals. Blade guide 0.82, botanical 0.68. Distant sward integrates extinction through patches rather than drawing every blade. | Pixel budgets, coverage and wind history, analytic leaflet edges, blended sward without depth writes. Check blade-to-sward brightness and depth/motion ownership against a moving wheel. |
| B · shrubs, buckthorn, reeds, pads and bank litter | `shrub-beds.lisp` and `sea-buckthorn.lisp` define habitat masks; `shrubs.lisp` seeds, culls, publishes contact and casts shadows. `water-plants.lisp` chooses sites by water grade/current; both use botanical draws in `grass.lisp`. `bank-fibres.lisp` places curled litter, twigs and rosettes with geometric normals, backlight and guide 0.89. | Shared sites across detail levels, reduced crowns and stems, separate shoreline reach. Check berry bunches, silver leaf undersides, reed silhouettes and pads at the water edge. No independent ORM or height textures. |

## Water and sky

* **B — Sea, lakes and streams.** [Water presentation](../../moppe/game/water_presentation.cc)
  packs `WaterSheets` into RG32F level/amplitude and RGBA16F velocity plus
  ice-current scalar. `game/shore_surf.cc` supplies a separate up-to-512²
  RGBA16F travel time/distance/direction field. [WaterPass](../../moppe/renderer/world/water_pass.cc)
  uses direct, sparse bordered-block or area-reduced flow, not mipmapped
  colour. `water.lisp` draws terrain-LOD patches with actual wave displacement
  (`terrain/sea_waves.hh`); shore wetting is shading. Two-phase flowing or
  sheltered ripples perturb normals. Unresolved slope variance broadens the
  sun. Fresnel, depth-dependent RGB extinction, scattered light, foam
  coverage/thickness and shadowing replace a generic metal/roughness stack.
  The mirrored ray uses copied opaque depth and colour, local proxy hits
  and sky fallback. Current motion is not motion of a reflected trunk.
  Test broken reflections at screen edges, thin foam and the transition
  from river to pool. A dense flow fallback can erase narrow currents.
* **B — Ice, falls and immersion.** The same module synthesizes ice stress,
  cracks, bubbles, frost, refractive colour and ice highlights. `game/waterfall_surface.cc`
  provides actual curtains; streaks follow fall time. Underwater filtering
  uses the near-plane water test, submerged path and approximate exit,
  including total internal reflection, before temporal reconstruction.
  Check cracks at distance, vertical streaks, waterline history and missing
  offscreen refracted objects. No second complete underwater scene exists.
* **A — Daylight and clouds.** `game/sky_clock.cc` drives the sky.
  [ScenePass](../../moppe/renderer/core/scene_pass.cc#L249-L403) bakes a
  periodic 46×46×48 billow volume into padded 384×288 linear RGBA8 and
  a 256² weather/type/cirrus/storm sheet. `core/sky.lisp` interpolates two
  bilinear slice reads at level zero, attenuates remote detail, jitters the
  cloud march and computes a 256² shadow buffer. Atmosphere, sun, mist and
  cloud scattering are radiance, not surface PBR. Sky motion approximates
  cloud parallax. Check crawling rims and shadow lag with wind and a turn.
* **B/C — Weather and night.** `sky.lisp` also draws moving rain/flurries
  with roof tests and motion, flight clouds against scene depth, procedural
  stars, illuminated moon and aurora. Check narrow streaks and stars at
  reduced scale; separate intentional twinkle from sampling by freezing time.

## Shared lighting, reconstruction and overlays

| Priority and core module | What it does and what to check |
|---|---|
| A · `quantities.lisp`, `shared.lisp`, `sky.lisp`, `scene.lisp` | Units, transforms, wind, jitter, fog, sky visibility, local lights and shadow filters. `material-light` uses GGX/Smith, dielectric F0 0.04 mixed toward base by metalness, sky reflection, sheen and coat. Material vertices carry finish, coat roughness, AO and coverage; skin repurposes metal for transmission. Plain tint/texture draws do not acquire all these channels. Mesh and draw-list motion needs corresponding previous transforms/vertices. Check disocclusion and changing topology. |
| A · `world/gi.lisp`, `shared.lisp`, `hzb.lisp` | Terrain horizon and bent-sky bake into three 1024² RGBA8 fields, local foliage updates sky visibility, optional ground light is HDR. Sun depth atlas has near/far and fine inset, different caster LOD and receiver filters. HZB reduces reversed depth conservatively for visibility, not AO. Check shadow seams, dapple noise and delayed occlusion after a turn, not just albedo. |
| B · `material_guides.lisp`, `ground_rays.lisp`, `indirect.lisp` | Forward shading can also emit base/metal RGBA8 and normal/roughness RGBA16F. The splitter reconstructs diffuse, specular, roughness and history change for a denoising scaler. Ground-cell bounds and crossings support rays; diffuse bounce gathers screen/terrain/mesh light, filters history and applies it. Not every overlay writes guides. Check leakage at thin silhouettes and trails behind moving lamps with these paths enabled. |
| A · `post.lisp` | Scene copy, exposure, GTAO and application, shafts, puddle reflections, temporal neighbourhood/resolve, bloom, motion blur, depth of field and present (heat haze, detail restoration, tone/gamut and output transfer). GTAO is screen contact, not material AO. Test halos at depth breaks, SSR loss and sharpening of isolated glints with effects isolated. |
| A/B · `scene.lisp`, `text.lisp`, `dial.lisp` | Tinted sprites, nearest raster, HUD pictures and mesh shadows are separate variants. Slug integrates quadratic outlines from bands/curves, not a font texture. World lettering has depth, jitter and motion; HUD text, Bézier/ellipse strokes and analytic dial ink use display-space coverage, not scene TAA. Check distant signs separately from tiny HUD ticks and intentional nearest pixels. |
| C · `site/shaders/genesis.lisp` | Separate site-preview grid and sky: lattice elevation, procedural land, relief, map and survey lines. Not the main material cache or cloud renderer. Inspect contour spacing when zoomed out. |

**AA boundary.** [FrameContext](../../moppe/renderer/core/frame_context.cc)
allocates single-sample RGBA16F scene colour, RG16F motion and reversed
D32F depth. Scene and drawable size can differ. The portable path selects
the nearest velocity from a depth cross, gathers 3×3 YCoCg bounds, weights
current samples by jitter distance and reprojects five-tap history. Motion,
HDR outliers and bounds limit accumulation; a reset loses history. MetalFX
is a separate device option. A single motion vector cannot represent both
background and moving partial coverage. A first-frame screenshot cannot
establish shimmer or settled sharpness.

## Evidence and next checks

* **Measured previously:** [Metal replay](../metal-shader-profiling.md#L461-L499),
  648×389 → 1440×864. Still-road frame change fell from 0.400 to 0.273
  levels with the revised portable resolve (MetalFX 0.282). Passing-trunk
  edge error was 12.90 versus 13.67 for MetalFX, yet contrast was 71%
  versus 83% of the full-resolution TAA reference. More contrast alone
  does not prove better AA. These are historical whole-view measurements,
  not isolated material scores or a new backend comparison.
* **Reported previously:** [close ground aliasing](../hillslopes-and-channels.md#L128-L129).
  That note does not identify the current atlas/filter path. Reproduce it
  before attributing it to today's terrain, especially before changing the
  simulation grid.
* **After the linear-data fix**, replay identical warmed camera poses at
  native and 0.45 scale. On [road-detail](../../tools/road-detail.shots),
  vary cache and tread independently, dry then wet. Track stripe width,
  high-percentile luminance changes and the frame where a seam appears.
  If only grazing glints fail, compare a broader roughness floor or
  footprint filter on that term, not a global blur.
* On [forest](../../tools/forest.shots) and [crowns](../../tools/crowns.shots),
  check the transition into the stand through a pan and a stop.
  Preserve the 0.42 baker/test contract. Follow with [field](../../tools/field.shots),
  [stone-lod](../../tools/stone-lod.shots) and [shoals](../../tools/shoals.shots)
  for grass, snow and reflection handoffs.

### Near spruce keeps its detail

Keep the extra −0.55 mip bias. In the [local Vulkan comparison](https://ampcode.com/threads/T-01a2d6d8-98fd-704a-86bb-352e2839bd0a),
removing it cut motion-compensated luma error by 0.85% but lost 2.24%
of fine contrast. Error per unit of contrast rose 1.42% and was worse in
all 34 settled comparisons. This tests one nearby crown, not distant stands.
The Chapel drive reported no road and showed birches. Repeat with this
lateral shot before drawing a GPU conclusion:

```text
world seed 123 resolution 4096 profile play km 80
shot spruce eye 47754.02 259.4 68554.95 heading -30 pitch 21 fov 64 hold 2 truck 1.25 above 1.7 sway 0 fade 0
```

Use clear summer noon, day 0, HUD off, 42 lossless frames at 1280×720
and 30 fps. Crop x=400:840, y=40:560. Compare each frame with the mean
of its motion-aligned neighbours using shared DIS medium flow and a 1.5 px
consistency threshold. Skip six warm-up comparisons. Fine contrast is the
mean absolute difference from a 5×5 Gaussian blur (σ=1 px).

**Coverage check.** [world.lisp](../../moppe/renderer/shaders/world.lisp)
assembles 12 `core/` and 23 `world/` modules plus the external Genesis
module. All are named above, including helper-only modules. Guided, live,
overlay, shadow and compute variants share those sources; inclusion is not
proof that a quality preset executes them. The separate terrain-generation
`orogeny.lisp` and NHAL demo `scene.lisp` are not game renderer modules.

## Keep both shader paths in step

For native x86-64 Linux and Apple Silicon macOS, edit the [FTLC C++
shaders](../../moppe/renderer/shaders/ftlc) first. They supply the desktop
game's [132 programs and 236 stages](../../tools/ftlc/README.md#live-shaders-on-vulkan-and-metal)
and host layouts. Mirror surface math in Luv for other targets in the same
change, including guided and live variants. Both paths share the linear upload.

After building `moppe`, `bash tools/ftlc/bootstrap build --shaders --check`
checks the interfaces. The desktop game and watcher both use FTLC, so use
[paired captures](../../tools/ftlc/README.md#keep-coverage-as-the-renderer-changes)
to compare FTLC and Luv at the same simulation frame. For roads, repeat
with `MOPPE_TERRAIN_CACHE=0`. Check a known texture too: both paths can
agree on the same bad input.
