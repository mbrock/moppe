# Current status

Moppe is a Nordic open-world riding, driving, and exploration game in
generated 10 km periodic worlds and the repository's main product. Its engine
grows one periodic landscape from a seed, analyzes water, ecology, roads,
trails, and places over that landscape, runs a mutable session over Box3D
physics, and presents each frame through one NHAL renderer (`docs/nhal.md`)
across Metal 4 (macOS, iOS, tvOS), Vulkan (Linux, Steam Deck, Windows),
Direct3D 12 (Xbox Series), and WebGPU (browser).

The game is working across desktop, mobile, console, and web, and its world
model and simulation seams are explicit. Current work spans living-world
geology, water, and grass fidelity, 10 km large-world memory and streaming
(`docs/world-memory.md`, `docs/large-world.md`), multiplayer synchronization,
and keeping the application shell cleanly separated from renderer-free
simulation seams.

## What exists

- Direct finite terrain construction: lithology, glacial carving, stream-power
  and hillslope evolution, depositional landforms, and trail and road
  formation (with bridges, guardrails, and fingerposts) over one
  `terrain::TerrainDomain`.
- Bit-identical CPU reference world generation across platforms (`moppe::cr::`,
  `-ffp-contract=off`, `docs/determinism.md`) and portable bit-deterministic
  GPU terrain evolution (`moppe/terrain/shaders/orogeny.lisp` lowered by
  `luv-shaderc` over NHAL compute on Metal 4, Vulkan 1.3, and Direct3D 12),
  with published canonical `land-v14` bakes.
- Typed `SurfaceGeometry`, `SurfaceReadings`, and `WaterSheets` bundles backed
  by `spatial::LargeAllocator` and zero-copy streaming Arrow IPC
  (`WorldCacheLoadMode::Play`, compact play grids, cutting 10 km 4096² peak
  and steady-state RAM by ~50–70%; `docs/world-memory.md`).
- Standing-water, lake, drainage, fractional-channel, river, trail, road,
  moisture, geology, and ecology analyses.
- One completed `GeneratedWorld`, one mutable `GameSession` with copyable
  `GameState` checkpoints and renderer-free `step_vehicle_equipment` and
  `stage_demo` seams (`docs/refactoring-seams.md`), and one immutable
  `FrameView` per visible frame.
- One game-shaped renderer (`moppe/renderer/`, layered into reusable
  `core/` and Moppe-specific `world/` passes) over the pure NHAL GPU HAL
  (`moppe/nhal/`), authoring all shaders once in Luv (`shaders/core/*.lisp`
  and `shaders/world/*.lisp`, lowered by `luv-shaderc` to MSL, SPIR-V,
  DXIL, and WGSL): reversed-Z jittered scene rendering, temporal resolve,
  shadow cascades, GPU-culled instanced forest/boulders/grass, optical
  water, bloom, tonemapping, and Slug vector text.
- Full 24-machine vehicle fleet and on-foot play: walking, motorcycle, jeep,
  tractor and trailer, caddy, mountain bike, Long John cargo bike, boat, jet
  ski, snowmobile, hang-glider, parachute, pogo stick, helicopter (vehicle
  sling and firefighting water bucket), fire truck (water cannon, handheld
  fire hose, spreading wildfires), 4x4 pickup (carrying the jeep), 6-wheel
  forest harvester (hydraulic crane, tree felling, log hauling), rally car
  (turbo and light pod), Swedish police car (Volvo 850 with blue lights),
  garbage truck (hydraulic compactor), Swedish timber truck, brick-built
  X-Wing starfighter, bush propeller plane (with asphalt runway), monster
  truck, ice cream truck, flying saucer UFO, survey shuttle (with launchpad),
  NASA Space Shuttle Orbiter (with LC-39A pad and stratospheric sky), and
  scheduled rural bus circuit, staged around a trailhead base with a fire
  station garage, walkable Swedish cottage, helipad, runway, fleet depot, and
  five-act Fire Rescue cutscene.
- Four hiker builds with interchangeable hair, facial hair, glasses and
  neckerchiefs. Individual foot placement, running and jumping, articulated
  grips, and responsive pack and cloth motion work in companion play too.
- On-demand avatar creator and live vehicle customizer, camp/foraging/fishing
  and three-step water-filter canteen, farms/sanctuaries/landings/wayside
  stops with 3-tier-LOD wildlife and livestock, map teleportation, in-game
  smartphone chat, and multiplayer (protocol v33 syncing fleet, all twelve
  special-vehicle equipment states, firefighting effects, convergent wildfire
  CRDT state, felled trees, smartphone chat, and customization).
- All 40 Blender models (vehicles, animals, buildings, wayside stops, and the
  rigged hiker) stored as ZSTD-compressed Arrow IPC bundles under
  `data/models/`, deterministic captures, typed-quantity (`tools/units-report`)
  and memory-footprint (`tools/memory-report`) ratchets, and 780+ focused unit
  tests.

## Current work

Active campaigns build on the consolidated engine:

- **Living world & landforms**
  ([RFC-0003](../planning/rfcs/0003-a-world-that-reads-as-alive.md),
  [RFC-0005](../planning/rfcs/0005-depositional-landforms.md),
  [RFC-0006](../planning/rfcs/0006-a-continuous-grass-medium.md)): relief-
  graded materials, topographic-wetness tree habitat, three-clock wind,
  unified clipped `WaterSheets` with physical Fresnel/GGX and RGB bed
  extinction, close-bed river stones, continuous grass, and ongoing channel
  and road-earthwork polish.
- **Large-world memory and streaming** (`docs/world-memory.md`,
  `docs/large-world.md`): `LargeAllocator` / `LargeVector`, zero-copy mmap
  Arrow reads with `column_mask`, `WorldCacheLoadMode::Play`, tiled GPU forest
  culling, `tools/memory-report` ratcheting, and Experiment 2 constrained tile
  refinement (`moppe/terrain/tile_refinement.{hh,cc}`) toward 40 km worlds.
- **Cross-platform NHAL & multiplayer**: keeping Metal 4, Vulkan, Direct3D 12,
  and WebGPU rendering aligned from one Luv shader source, packaging signed
  macOS, Linux/Steam Deck, Windows, Xbox, and browser builds, and expanding
  co-op synchronization across vehicles, equipment, and world interactions.
- **Simulation seams & asset hygiene**: keeping `GameState` complete across
  new systems, moving game-shell blocks out into renderer-free helpers
  (`equipment_step`, `demo_staging`), and retiring compiled model arrays in
  favor of compressed Arrow bundles.

The corrugation investigation is written up in
[hillslopes and channels](hillslopes-and-channels.md), negative results
included; where the water's GPU cost sits is recorded in
[renderer design](renderer-design.md).

## Completed consolidation

The realized
[engine-consolidation track](../planning/tracks/engine-consolidation/README.md)
records the closure sequence:

1. publish the post-harmonization architecture accurately;
2. make water-sheet presentation borrow typed columns directly;
3. retire the staged numerical-exit helpers;
4. restore Moppe as the ordinary repository workflow; and
5. establish lake identity as the first production graph domain.

The completed
[current-engine-refactoring track](../planning/tracks/current-engine-refactoring/README.md)
remains the history of the ownership work. It is not an active backlog.

## Deliberate gaps

- `GameState` replays a session on one world; it does not capture world
  generation, loading, window state, or renderer history.
- Browser builds run single-threaded from baked land with a lower-cost WebGPU
  presentation. Android remains unimplemented.
- True scene water reflection/refraction, richer plunge-pool spray, and
  persistent water-body identity across regeneration remain open.
- Enduring player traces beyond a session and evolving inhabited places remain
  later design work.

## Workshops

Atelier, Lavoir, and Étalon are proofs beside the engine:

- Atelier explores registered spaces, embeddings, and organisms.
- Lavoir proves page-aligned Arrow ownership lent directly to Metal.
- Étalon tests a smaller compile-time quantity and bundle vocabulary in Zig.

None is a second implementation of Moppe. A workshop result enters the game
only when a current Moppe consumer makes the smaller mechanism worthwhile.

## Verification

The normal local checks are:

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --target moppe moppe-tests
ctest --test-dir build --output-on-failure
./tools/format
./tools/units-report --check
./tools/memory-report --check
```

For browser builds (`make web`) and short real-world or renderer captures:

```sh
./build/nhal-demo --capture /tmp/nhal.png --frames 30
MOPPE_TERRAIN_PROFILE=smoke tools/capture-game /tmp/moppe-smoke.png
```

Feature-targeted captures and `tools/metal-profile` provide the visual and
GPU performance acceptance paths described in `AGENTS.md`.

## History

The dated [project notebook](project.org) records the July 2026 terrain and
water campaign. Its old present-tense subsystem descriptions are historical;
this page, the [engine atlas](engine-atlas.md), and executable planning tracks
describe the current repository.
