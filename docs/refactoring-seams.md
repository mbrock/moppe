# Refactoring seams

RFC-0001 established these boundaries one at a time. This page preserves the
observable contracts that survived those moves; it is a characterization
baseline, not a second architecture proposal or a current work plan. The
[engine atlas](engine-atlas.md) is the reader-facing map of the resulting
ownership and target shape.

## Surface

`game::GeneratedWorld` owns `map::SurfaceGeometry`,
`map::SurfaceReadings`, and `terrain::WaterSheets` over one
`terrain::TerrainDomain`. Free operations in `map/surface.*` build and
analyze the ground; presentation is the only bridge that turns typed columns
into renderer lanes.

| Contract | Characterization owner |
| --- | --- |
| Continuous elevation and normal reads reconstruct the authoritative geometry bundle, including across the torus boundary. | `surface_reconstruction_matches_authoritative_geometry` and `surface_reconstruction_wraps_the_torus` in `tests/map/surface_test.cc` |
| Mutating the elevation column changes surface reads immediately; rebuilding geometry has no copied refresh barrier. | `surface_geometry_is_authoritative_without_a_refresh_barrier` in `tests/map/surface_test.cc` |
| Trail, home-base, moisture, waterline, geology, and ecology readings remain typed until presentation. | The focused materialization tests in `tests/map/surface_test.cc` |
| Ground and water use the same domain and elevation frame while retaining distinct bundles; ocean setup and texture layout happen only at presentation. | `tests/map/water_surface_test.cc` |

The later harmonization deleted the `Surface`, `SurfaceAtlas`, and
`WaterSurface` wrappers without changing these sampling and ownership
contracts. The numeric presentation bridge remains the named boundary.

## Terrain construction

World construction has one direct order: initialize seeded geology, evolve
the physical surface, then form trails. The deterministic, periodic, progress,
and physical-relief contracts live in
`tests/map/terrain_generation_test.cc`. There is no terrain replay or mutable
program-editing boundary.

## Running-game replay

`game::GameSession` owns mutable running state against one completed world.
Its copyable `game::GameState` checkpoint (`moppe/game/game_state.hh`)
intentionally excludes generated terrain, resident resources, renderer
history, and asynchronous loading. Each system that participates exposes a
plain `state()` / `restore()` pair, and `GameLogicState` carries the
renderer-free logical fields — including vehicle equipment (`FleetEquip` in
`moppe/game/vehicle_equip.hh`), `m_hose_spray_armed`, `m_felled_trees`,
`m_customization`, and `m_garage_door_open` — so checkpoints and multiplayer
sync share one source of truth.

`advance_game_session(world, surface, session, input, seconds_t, trunks)`
is the ordinary fixed-step seam for core movement and play state. Its
arguments name the completed-world values simulation reads without coupling
it to `GeneratedWorld`. Vehicle-mounted and carried equipment (fire hose,
fire truck water cannon, wildfire spread, harvester crane and tree felling,
rally turbo, and helicopter water bucket) steps through the renderer-free
`step_vehicle_equipment(...)` seam in `moppe/game/equipment_step.{hh,cc}`,
returning an `EquipmentStepResult` of newly felled trees and extinguished
outbreaks for the application shell to mirror in the renderer. `MoppeGame`
selects input, advances weather during paused modes, stages `MOPPE_DEMO`
presets via `moppe/game/demo_staging.{hh,cc}`, and realizes platform
effects.

`tests/game/game_state_test.cc` owns the restoration contracts for vehicle,
camera, walker, glider, stars, dust, vehicle equipment (`FleetEquip`, felled
trees, harvester felling/bunk transitions via `step_vehicle_equipment`),
independent `GameState` copying, same-world `GameSession` checkpoint
replacement, and an adapter-recorded input tape replayed through
`advance_game_session`.

## Frame presentation

`game::FrameView` is the immutable presentation reading of a finished world
frame. `MoppeGame` selects the active cinematic, inspection, or chase camera,
then composes camera, lighting, weather, graphics choices,
mode-specific visibility, benchmark coordinates, mover poses, HUD values, and
cinematic overlay readings before encoding renderer parameters. It is not a
scene graph and owns no renderer or platform type.

The view intentionally carries two camera readings: the unshaken body and
culling direction used for terrain and forest selection, plus the shaken view
basis in `FrameEnv` used by billboards. `FrameHud`, `FrameOverlay`,
`garage_door_open`, and `base_alarm_active` freeze every gameplay-HUD,
trail-map, trailhead-station, and cinematic-prompt value alongside those
camera and mover readings.

After application-state selection and capture requests, `MoppeGame::render`
encodes `FrameParams` and delegates the ready-world frame in explicit order:
world, actors, water surfaces, effects, then overlays. Each routine receives
the same `FrameView`. The scene reads stars, emissions and ice scratches
through const references and spans. The renderer owns the shared pickup
meshes. The temporal lens-flare accumulator updates in
`tick()` after the active camera advances; `compose_frame_view` and rendering
are read-only.

`tests/game/frame_view_test.cc` owns the pure-composition contract: no session
mutation, frozen mover poses, shake behavior, cinematic selection,
HUD and overlay snapshots, and flare-sightline readings.

## Build composition

The established ownership direction is expressed by source directories,
namespaces, and includes rather than a matching graph of static libraries.
CMake composes those source groups into one `moppe-engine` static library
that each terminal executable links, compiled in unity batches of a few
sources; all 29 exported Blender models (vehicles, animals, buildings, and
the rigged hiker) live as compressed Arrow IPC bundles under `data/models/`
loaded at runtime rather than compiled C++ arrays:

```mermaid
flowchart LR
  spatial["spatial headers"] --> units["mp-units"]
  terrain["terrain sources"] --> spatial
  world["world sources"] --> terrain
  simulation["simulation sources"] --> world
  simulation --> render["render sources"]
  scene["scene sources"] --> simulation
  scene --> render
  app["application sources"] --> scene
  desktop["moppe (SDL3: macOS / Linux / Windows / WebGPU)"] --> app
  desktop --> nhal["NHAL renderer + device"]
  mobile["moppe-ios / moppe-tvos / moppe-xbox"] --> app
  mobile --> nhal
```

Spatial headers expose mp-units vocabulary and Arrow bundle storage without
owning a translation unit. Terrain owns reusable finite algorithms; world
sources add the authoritative surface bundle, direct construction,
`GeneratedWorld`, and water-capture selection. Simulation owns `GameSession`
and its movers. `Stars`, `Dust` and `IceTrail` depend on no renderer. Their
drawing entry points live in `moppe/game/effects_render.hh`, implemented by
the scene sources `star_render.cc`, `dust_render.cc` and `ice_render.cc`.

Scene sources compose `FrameView`, `step_vehicle_equipment`, `stage_demo`,
and the focused world, actor, water, effect, and overlay presentation without
owning an OS event loop or GPU backend. Application sources hold the
host-service callers `Terrain` and `WorldLoading`; terminal apps add
`main.cc`, the NHAL renderer, and one selected platform device. Terrain-only
command-line tools link `moppe-engine` without any GPU host.

An edit recompiles one unity batch (about nine seconds for a game source on
sixteen cores; five without unity batches) and relinks.

## NHAL frame encoding

`moppe/renderer/` implements the single game-shaped `render::Renderer`
interface over the pure GPU HAL in `moppe/nhal/` (`docs/nhal.md`), shared
across Metal 4 (macOS, iOS, tvOS), Vulkan (Linux, Windows), Direct3D 12
(Xbox), and WebGPU (browser). All shaders are authored once in Luv's Lisp
(`moppe/renderer/shaders/core/*.lisp` and `shaders/world/*.lisp`, loaded by
`shaders/world.lisp`) and lowered by `luv-shaderc` to MSL, SPIR-V, DXIL,
and WGSL (`WorldShaders` in `moppe/renderer/nhal_renderer.hh`).

The renderer is split into two strictly layered halves (`world/` → `core/`
→ `nhal/`):

- **Core (`moppe/renderer/core/`)**: `FrameContext`, `ShadowPass`,
  `ScenePass`, `PostPass`, `CapturePass`, and shared GPU resources, with
  zero dependencies on Moppe's world passes or `moppe/terrain/`.
- **World (`moppe/renderer/world/`)**: `TerrainPass`, `ForestPass`,
  `BouldersPass`, `GrassPass`, `WaterPass`, and `WorldRenderer` composing
  both layers to implement `render::Renderer`.

Terrain, forest, boulders, grass, water, and actor passes encode into the
same reversed-Z scene pass in fixed game order before temporal resolve,
occlusion, shafts, bloom, tonemapping, and the Slug-rendered 2D HUD. No
generic render graph or scheduling framework is introduced.

Frame submission, drawable acquisition, per-pass GPU timings
(`MOPPE_NHAL_TIMINGS=1`), temporal-history reset, and screenshot/capture
hooks stay in the core frame and capture passes (`core/frame_context.cc`,
`core/capture_pass.cc`). `./build/nhal-demo --capture`,
`./build/moppe-testbed`, and `tools/metal-profile` (`docs/metal-shader-profiling.md`)
are the integration checks for this seam; portable unit tests alone do not
exercise the GPU backends.

## Completed-world smoke path

`tools/capture-game OUTPUT` is the deterministic integration smoke
path. It starts the normal loading flow, waits for world generation, terrain
and hydrology analysis, the single main-thread completed-world handoff, and
renderer activation, then writes a screenshot (seed `123` unless overridden by
`MOPPE_SEED`).

Confirming **New world** after pressing `N` in play follows the same path.
While the second candidate builds, the first active world and its session stay
valid. At activation, the old session releases its terrain borrows before the
old world retires, and a fresh session binds to the completed world. Generation
is intentionally single-flight rather than cancellable asynchronous
infrastructure.

The screenshot is deliberately **not a golden**: it proves that loading
reaches a usable generated world, while visual look remains under the
feature-specific water-capture workflow. Do not commit captures from this
command. A future image golden must name its owning test/tool, fixed inputs,
comparison tolerance, and explicit update command before entering the tree.
