# Pop-free forest and foliage LOD: assemblies and voxel bricks

Design note from 2026-12-09. See
[forest detail and shadows](nhal.md#forest-detail-and-shadows) for
the implementation and its remaining limitations. The design below
predates folded boughs, individual voxel trees and the nested stands.

This note records our current thinking on taking Moppe's forest and foliage
rendering to the ambition level of Nanite Foliage — with a particular focus on
a genuinely beautiful, pop-free far field from ground level through high-speed
aircraft and glider flight across a 10--40 km world.

## Context and current structural ceilings

As of December 2026, the NHAL forest renderer (`forest_pass.cc`,
`shaders/world/forest.lisp`, `shaders/world/far_canopy.lisp`,
`render/tree_archetypes.cc`) uses GPU frustum+HZB compute culling, tile
streaming, split opaque-wood / alpha-card hero draws, opaque mid-range tiers,
and a two-tier far-canopy shell. Viewed from a fast-moving aircraft or gliding
smoothly from 1.5 km down to the treetops, four discrete transitions remain
visible:

1. **92 m hero-card to solid-blob snap (`forest.lisp`):** `tier 3` (alpha-tested
   botanical spray cards with backlit sky gaps) hard-swaps in one frame to
   `tier 2` (closed opaque puffs/prisms) at `distance < 92 m` or
   `measure >= 92 px`, with no cross-fade and no stagger on the distance floor.
   Close-up cards also pay `discard` (disabling Apple TBDR HSR / early-Z),
   overdraw, and TAA shimmer.
2. **32 px tier 2 to tier 1 snap (`forest.lisp`):** A 1-frame jump from 26
   fronds / 15 puffs to 11 fronds / 6 puffs with 1.72x width inflation.
3. **~700--1,000 m real-trees to synthetic-atlas dissolve (`far_canopy.lisp`):**
   Real `ForestInstance` trees dither out while `far_canopy` dithers in a
   repeating 128 m synthetic Matern-II heightfield atlas (`m_crown_tile_a/b`).
   Synthetic crowns do not sit at real tree coordinates or carry real individual
   species/autumn identities; under aircraft motion, temporal dithering between
   mismatched depths reads as fizzy static, and clearings/ridges shift.
4. **~2.5 km ray-march to flat-macro wave (`far_canopy.lisp`):** Between
   `px-m` 2.1 and 3.0 m, the vertex shell relaxes from `peak-h` to `mean-h` and
   stops ray-marching, producing a visible horizon ring from altitude.

Additionally, only 3 static whole-tree variants exist per species, per-vertex
trig wind stops at 96 m (and is absent in `far_canopy`), scalar vertex normals
fail to conserve sub-pixel foliage lighting moments, and binary shadow depth
cannot represent partial optical transmittance through porous crowns.

## Two laws that eliminate LOD popping

1. **Sub-pixel octave transitions (~1--1.5 px error bound):** No cross-fade or
   dither can hide two shapes that disagree by 5--15 pixels. Each coarser level
   in the hierarchy should double feature size by ~2x and take over strictly
   when the child feature projects to ~1--1.5 scene pixels.
2. **One authoritative tree population at every scale:** Every far-field level
   must be downsampled from the actual deterministic `ForestInstance`
   population (true positions, heights, species, autumn ruska, clearings),
   never an unrelated repeating tile.

This directly realizes `docs/ensemble-continuity.md` in 3D: the medium is the
authority, and each rung reproduces the conserved optical moments of the rung
below it.

## Core ideas from Nanite Foliage and the literature

- **Compositional assemblies (UE 5.7 Nanite Assemblies):** Trees are not stored
  as monolithic meshes, but as compact transform lists placing reusable 3D
  botanical sub-assemblies (boughs, needle shoots, birch sprays, twigs) onto
  woody trunk/limb skeletons. A few megabytes of procedural organs can compose
  effectively infinite unique trees and enable per-bough culling and LOD.
- **Opaque 3D micro-geometry up close:** Real opaque 3D leaves, twigs, and
  clustered needle shoots replace alpha-tested cutout cards. Zero `discard`
  restores full early-Z / Apple Silicon TBDR HSR, crisp silhouettes, interior
  parallax, and clean motion vectors.
- **4x4x4 voxel bricks for sub-pixel porous structure (Loubet & Neyret 2017;
  Karis; UE 5.7 Nanite Voxels):** Below ~1.5 px per triangle, meshes suffer 2x2
  quad overdraw and area collapse. Switching from opaque 3D micro-triangles to
  4x4x4 voxel bricks (64-bit occupancy mask + pre-filtered optical attributes)
  keeps feature size ~1 px across the handoff and merges naturally up to
  whole-tree and whole-stand HLODs.
- **SGGX microflake NDF (Heitz et al. 2015):** Each voxel/brick carries a
  compact symmetric ellipsoid normal distribution rather than one averaged
  normal, unifying directional projected opacity (flat leaves vs. omnidirectional
  needles) with pre-filtered diffuse, specular sheen, and translucent lighting.
- **GPU hierarchical wind:** A small compute pass evaluates per-tree trunk and
  primary-bough bone transforms once per frame. Both triangle clusters and voxel
  bricks inherit the same transforms so wind never pops at LOD boundaries.

Compared with octahedral impostors (flat aerial parallax, poor overlap/relighting)
and 3D Gaussian splats (expensive per-frame depth sorting, soft alpha conflicting
with crisp reversed-Z depth, GTAO, HZB, and MetalFX motion vectors), opaque
micro-triangles transitioning into opaque/stochastic 4x4x4 SGGX voxel bricks
require zero sorting, write crisp depth and exact motion vectors, relight
dynamically across time-of-day and seasons, and work from every view angle.

## Unified octave tower (0 m to 45 km)

Assuming `focal_scale` ~ 1800 px (e.g. 1440p at ~70 deg FOV):

| Octave | Feature / voxel size | Spatial owner | Distance (~1.5 px) | Source & memory |
|---|---|---|---|---|
| 0. Opaque 3D clusters | ~1--4 cm leaves/shoots | Reusable 3D branch assemblies + trunks | 0 -- 60 m | ~10 MB shared procedural library |
| 1. Fine bough bricks | ~12--25 cm voxels | Assembly 4x4x4 SGGX bricks (mip 0--1) | 30 -- 250 m | ~4 MB baked from assemblies |
| 2. Whole-tree brick | ~1.0 m voxels | 1 coarse 4x4x4 (or 4x6x4) brick per tree | 200 m -- 1.2 km | Shared per archetype; ~20k trees ~ 120k tris |
| 3. Stand HLOD L1 | 2.0 m voxels | 8 m x 8 m real-tree patch | 1.0 -- 2.4 km | Downsampled from real trees (~3.6 MB ring) |
| 4. Stand HLOD L2 | 4.0 m voxels | 16 m x 16 m real-tree patch | 2.0 -- 4.8 km | Downsampled from L1 (~3.6 MB ring) |
| 5. Stand HLOD L3 | 8.0 m voxels | 32 m x 32 m real-tree patch | 4.0 -- 9.6 km | Always resident (~15--18 MB for 40 km world) |
| 6. Stand HLOD L4 + macro | 16 m voxels -> analytic shell | 64 m x 64 m bricks -> 45 km slopes | 8 -- 45 km | Always resident (~4.7 MB L4 + global field) |

### Key structural tricks

- **Terrain-sheared Stand HLOD bricks:** Storing stand brick vertical space in
  terrain-relative height `h = y - g(x, z)` in `[0, H_max]`, where
  `g(x, z) = g0 + gx*x + gz*z` is the brick's local terrain plane, avoids
  wasting vertical voxels on steep mountain slopes and anchors canopies flush to
  the ground. Because subtracting a linear plane from a ray `p(t) = o + t*d`
  remains affine in `t`, standard 3D DDA works with zero extra cost inside the
  sheared brick.
- **Portable 64-bit occupancy + mixed-species color fidelity:** Represent each
  4x4x4 occupancy mask as `uvec2` (two 32-bit words, portable across Metal 4,
  Vulkan, D3D12 SM 6.4, and WebGPU). To keep mixed Nordic stands (dark Norway
  spruce beside golden autumn birch) from averaging to muddy olive inside 8--32 m
  bricks, store compact per-voxel attributes via either a BC1-style 4-color
  palette + 2-bit/voxel index (fixed size, zero indirection) or a sparse pool
  indexed by `popcount(uvec2)`.
- **Zero streaming pop for aircraft:** Keeping L3 (8 m) and L4 (16 m) permanently
  resident in ~20 MB of VRAM for the whole 40 km world guarantees the real 3D
  forest is already in place even during a 120 m/s dive; L1/L2 and individual
  tree tiles stream ahead of the aircraft inside `docs/large-world.md`'s Tier 2
  window.
- **Hardware-rasterized 6-triangle brick prisms:** Render each surviving brick
  as only the 3 camera-facing faces of its tight oriented/sheared bounding prism
  (7 vertices, 6 triangles computed in the vertex shader from camera octant).
  Because bricks are emitted when each voxel is ~1--2 px, each prism covers
  ~4x4 to 8x8 px (avoiding 2x2 quad overdraw from 1-px splats) and runs at most
  a 10-step branchless 3D DDA in the fragment shader. In reversed-Z, pushing hit
  depth farther than the front prism faces is conservatively `depth_less`,
  keeping early-Z occlusion intact on Metal/Vulkan/D3D12.
- **Porous shadows & woody undergrowth:** Tracing a short 3--5 step shadow ray
  through nearby tree/stand bricks along `sun_direction` yields true volumetric
  canopy optical transmittance (internal self-shadowing, dappled forest floor
  sunflecks, opposition hotspot, velvet canopy crevices). Woody undergrowth
  (juniper, bilberry, dwarf birch, ferns) can share the exact same Assembly ->
  4x4x4 Voxel Brick -> Substrate pipeline.

## Mesh shaders vs. compute + indirect draw

A natural question is whether to open up Metal mesh shaders (since primary play
is on macOS / Apple Silicon) while keeping a compute+indirect fallback for WebGPU
and older targets.

- **What mesh shaders genuinely buy on Apple Silicon:**
  1. Eliminating global-memory write/read round-trips for amplified or
     variable-topology procedural geometry (object threadgroups cull and hand
     payloads on-chip to mesh threadgroups without fixed-size staging buffers or
     3-pass prefix-sum compaction).
  2. Per-triangle backface and sub-pixel culling inside the mesh stage for dense
     64--128-triangle opaque foliage clusters, plus evaluating bone skinning /
     wind once per cluster in threadgroup memory and emitting `[[primitive_data]]`
     without duplicating per-brick data across vertices.
- **Where compute + indirect vertex pulling is already optimal (and portable):**
  1. For fixed-topology 4x4x4 voxel bricks (every brick is the same 7-vertex,
     6-triangle front-3-face prism), a surviving brick list is just 4 bytes per
     brick (~200 KB for 50k bricks — L2/SLC-resident on Apple Silicon).
  2. Compute culling trivially supports HZB culling and front-to-back depth
     binning (which object shaders cannot do globally across the frustum),
     avoids Metal's silent 16 KB mesh-output ceiling (`docs/forest-lod.md`), and
     gives Metal 4, Vulkan, D3D12, and WebGPU the exact same rendering algorithm
     with zero "legacy path" drift.
- **Decision / posture:** Design the **data formats** (fixed 64--128-tri opaque
  clusters and 4x4x4 `uvec2` SGGX voxel bricks) to be **meshlet-native from day
  one**, execute them first on NHAL's portable compute + `draw_indexed_indirect`
  vertex-pulling path, and treat an optional Metal 4 mesh-shader backend as a
  profile-guided optimization (verified with `tools/metal-profile` on M5) if
  close-up opaque triangle clusters or procedural amplification ever become
  vertex/compaction bound.

## Verification discipline and phased exploration

Still frames cannot certify pop-free motion. Any prototype should be judged with
a deterministic **aerial dive and cruise trajectory** (e.g. 1.2 km altitude down
to 20 m treetop skimming over mixed spruce/birch hills, ridges, and clearings,
with glare disabled), measuring motion-compensated frame-to-frame residual binned
by depth across every octave boundary.

Plausible prototyping order:

1. **Brick + SGGX proof:** A standalone 4x4x4 `uvec2` terrain-sheared SGGX voxel
   brick rasterizer (6-tri front-3-face prism + 10-step DDA) tested across
   several octaves to validate appearance, depth/motion-vector behavior, and M5
   per-pixel cost.
2. **Real-population far-field Stand HLOD (L1--L4) + Whole-Tree Brick:** Replace
   `far_canopy`'s synthetic 128 m atlas and coarse `tier 0`/`tier 1` blobs so
   200 m -- 45 km becomes continuous and pop-free for aircraft and vistas.
3. **Compositional opaque 3D assemblies + GPU skeletal wind:** Replace hero
   alpha-tested spray cards (`tier 3`) with opaque 3D leaf/needle assemblies
   transitioning per-bough into fine 4x4x4 SGGX bricks, eliminating the 92 m
   cliff.
4. **Volumetric brick transmittance shadows & woody undergrowth assemblies.**
