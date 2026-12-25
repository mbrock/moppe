# Moppe engine atlas

Start in [game_step.cc](../moppe/game/game_step.cc) for a playable tick.
[Flight](flight-atelier.md) is a small desktop test bench. A rule that
applies to the hiker, a frame or a survey in both programs belongs in
the shared implementation. The adventure and the application lifecycle
live in Moppe.

## One world, one frame

```mermaid
flowchart LR
  recipe["terrain::WorldRecipe"] --> loading["game::WorldLoading"]
  loading --> build["direct world construction"]
  build --> world["game::GeneratedWorld"]
  world --> session["game::GameSession"]
  world --> view["game::FrameView"]
  host["input and world facts"] --> rules["NXT play director"]
  rules --> session
  rules --> view
  session --> view
  view --> scene["focused game presenters"]
  scene --> renderer["render::Renderer"]
  renderer --> queue["NHAL frame queue"]
  queue --> device["Metal 4 / Vulkan / D3D12 / WebGPU"]
```

`WorldLoading` publishes one completed owner. `GeneratedWorld` holds
the finished landscape. A `GameSession` owns the mutable state played
on it. A `FrameView` freezes one reading for presentation.

## Who gets the next turn?

[PlayDirector](../moppe/game/play_director.cc) runs two elections. The
first selects the scene that will advance and supply the shot. The second
selects who may drive. A menu requests a pause and offers to coast. An
online clock vetoes the pause. The menu takes local input while the rest
of the simulation advances. Opening a letter can borrow the lens without
taking the controls. The camera, pointer and HUD read the same selection.
Only a change of facts needs a new election.

[Decision](../moppe/runtime/decision.hh) runs an
[NXT game](../nxt/docs/rt-game.md) for a synchronous choice. Broadcast
one snapshot and elect one action. Each offer and veto expires when the
winner is selected. Rules run on the deck. Apply the action afterwards,
on the host, where it can safely drive another system. In the
[walker](../moppe/shared/walker.cc) the same pattern decides how a jump
interacts with ice, skis, a tether and water.

A story, a menu and a GPU submission can span many turns. They use
[Process](../moppe/runtime/process.hh) directly. A host pump runs an NXT
root to quiescence. Waiting for input suspends the borrower. A completed
`exec` is a request that another rule can still veto. A root joins its
borrowers on teardown. Keep all members it borrows alive until then.
Games that need to veto one another share an event type and a roster.
Independent clocks can exchange settled values between turns.

For a signpost, follow [the question](../moppe/game/interaction.cc) through
[its host](../moppe/game/point/point_play.cc). The caller must name the sheet
it saw. The subject can disappear between a draw and a click. A driver
can also take the bars while the question is open. Two rules can each
withdraw it. The host then closes the wheel, cancels guidance and
updates pointer capture. A late observation addressed to an earlier
sheet cannot cancel a new one, even if they have the same words.

An [inbox](../nxt/docs/rt-game.md#a-turn) can supply an input to a rule
directly. The game borrows one reader until delivery or cancellation.
Once delivered, the post can wait behind a veto while the next message
occupies the inbox. Use `exec` for work that has to run and join.
[PostcardStep](../moppe/game/letters.hh) shows how to listen to an
election without testing rules a second time. Selection and writing the
postcard are separate observations.

## Domains and storage

`terrain::TerrainDomain` is the one finite lattice for ground, water, and
cell-valued analyses. It owns width, height, periodic topology, physical
spacing, site indexing, and continuous reconstruction. A 2048-sample torus
stores 2048 by 2048 values; wrapping belongs to domain sampling rather than a
duplicated seam row or column.

`spatial::Bundle<Domain, Quantities...>` is eager typed structure-of-arrays
storage over a finite domain. Columns are selected by quantity specification,
not by a positional float-lane convention. Narrow analysis bundles compose
into wider stores with `spatial::join`; persistence uses Arrow IPC with domain,
quantity, unit, dimension, and representation metadata.

The current surface values are:

| Value | Owner | Typed contents |
| --- | --- | --- |
| `map::SurfaceGeometry` | `GeneratedWorld` | elevation, mobile sediment thickness, normal, geological detachment and deposition history, snow support |
| `map::SurfaceReadings` | `GeneratedWorld` | moisture, waterline distance, geology/ecology signals, trail and home-base influence |
| `terrain::WaterSheets` | `GeneratedWorld` | water elevation, wave amplitude, planar velocity |

`SurfaceGeometry` is the ground surface; no `map::Surface` wrapper remains.
Ground and water share `TerrainDomain` and the same affine elevation
specification, so subtracting their elevation points yields physical depth.
They remain separate bundles because they are separate things.

## Direct world construction

`WorldRecipe` binds physical extent, resolution, water datum, seed, generation
profile, stream-power evolution, and trail formation. `WorldLoading` spells
the one real construction order literally:

```text
whole-world cache hit, or:
SurfaceGeometry(TerrainDomain)
  -> initialize_terrain
  -> evolve_terrain
  -> form_terrain_trails
  -> rebuild_geometry
  -> analyze_hydrology
  -> analyze_surface
  -> plan_global_forest
  -> GeneratedWorld
```

The completed world is cached automatically under a stable default namespace
and recipe identity. A named CLI cache namespace keeps an additional world,
while the recipe and cache schemas are validated on every load. Executable
rebuilds alone do not rerun terrain evolution.
On a whole-world miss, the expensive geometry bundle may still come from its
older typed Arrow cache. Whether loaded or generated, normals and broad snow
support are rebuilt before water analysis. Hydrology derives, in order, a
`FloodField`, `LakeCensus`,
`DrainageGraph`, `FractionalDrainage`, and `RiverNetwork`. Surface analysis
then paints `WaterSheets` and joins the completed ground readings. The census
owns a finite `WaterBodyDomain`, checked cell membership, and physical body
rows; consumers that only need identity borrow the membership relation.

There is no terrain expression DAG, generic evaluator, transform variant,
program editor, checkpoint ledger, or second mutable Terrain Lab execution
path.

## Completed-world ownership and activation

`GeneratedWorld` owns:

- bound `WorldParams` and its `WorldRecipe`;
- `SurfaceGeometry`;
- the complete hydrology result;
- `WaterSheets`;
- `TrailNetwork`; and
- `SurfaceReadings`; and
- the global renderer-free `ForestPlan`.

Holding a `GeneratedWorld` therefore means construction is complete.
`WorldLoading` accepts one build at a time. The worker shares loader
state and publishes progress, immutable survey samples and a road
overlay. The main thread takes the completed `unique_ptr` exactly once.

During replacement, `MoppeGame` keeps the outgoing session and world alive,
activates the new owner, binds a new session to its geometry, then destroys the
old session before the old world. No terrain borrower survives its owner, and
the visible world is never a half-built candidate.

## Mutable session and replay

`GameSession` owns `GameLogicState`, the bike, the glider, walker, chase
camera, stars, and dust. It borrows the active world's geometry for physical
readings but does not own loading or a replacement world.

`advance_game_session(world, surface, session, input, dt, trunks)` is the
ordinary fixed-step operation. Its small result reports application effects
that portable simulation cannot realize itself.

`GameState` is the copyable snapshot of mutable session systems. It is valid
for replay against the same completed world. Generated artifacts, renderer
history, loading state, platform state, and the window are outside it. The
graphics benchmark restores this snapshot, replays an input tape, resets
renderer temporal history, and measures matched logical frames under different
feature masks.

## Frame and presentation

`FrameView` freezes the camera, lighting, weather, graphics choices, mover
poses, HUD, overlays, and visibility selected for one frame. Its `at` is the
play instant. The hulls, swimmer, lens and sea read the same wave clock.
At one horizontal place a [water column](../moppe/shared/water_column.hh)
samples the bed and sheet. The fleet lends the hulls a sampler for
that instant. A panel gets the level and velocity in [one
reading](../moppe/mov/hull_water.hh) for buoyancy and drag.
Subtract instants or reduce phase before narrowing for the GPU. Use
`environment.time` for animations that tolerate a single-precision clock.

| Input | Presentation |
| --- | --- |
| geometry and ground readings | terrain setup and typed texture descriptions |
| water sheets and datum | ocean setup, water level/amplitude, and flow textures |
| river network | horizontal water painting plus vertical waterfall curtains |
| world and frame readings | terrain, forest, actors, water, effects, HUD |

The presentation bridges translate typed quantities into texture lanes
and API storage. A span in a frame is valid through that presentation.
Copy a value or arrange a separate lifetime before retaining it.

### Who owns the working storage?

| Reader | Owner and point of reuse |
| --- | --- |
| Steering, dismount, physics | [TrafficSample](../moppe/game/traffic.hh) borrows one of two NXT farm slots. Visiting machines and buses come first. The solver already knows about our parked machines. A dismount can take the second sample while steering still reads the first. |
| Lamps, smoke, waymarks and map | [Frame composition](../moppe/game/game_render.cc) publishes the scene's lights and burning stands once. The next frame can overwrite both surveys. |
| Map lenses and sign preview | [MapPen](../moppe/game/map_vectors.hh) lends the next projected path to the curve recorder. The notebook keeps the typeset page for the current question and focus. Refit the targets on each draw. |
| Vapour, lights and fire | A [SpriteBatch](../moppe/game/sprites.hh) borrows the renderer's recorder until draw or scope exit. A second renderer can draw independently. |
| Motion vectors | [MotionHistory](../moppe/renderer/core/motion_history.hh) holds two samples per active ID. All draws this frame see the same previous sample. A missed frame breaks continuity. |
| Felling a tree | The queued tile owns [blocks of IDs](../moppe/renderer/world/forest_slots.hh). They move with it on upload. A cut patches a queued row or schedules a removal at the corresponding GPU slot. Retire the GPU block only after the in-flight frames. |

Use a bound from the world or model where one exists. A prepared buffer
can grow when a new timetable or map demands it. A synchronous callback
can borrow its captures with `nxt::function_ref`. A suspended process
needs an owner whose lifetime covers the join. The [December frame
study](2026-12-18-frame-study.md) gives examples and the allocation probe.

## Renderer and platform

`render::Renderer` names the game's resources and passes. The
[renderer](../moppe/renderer/) implements them over [NHAL](nhal.md).
The [frame rules](../moppe/renderer/core/frames.cc) control pacing,
acquisition, submission and retirement on devices with a physical
completion timeline. A GPU slot stays protected until retirement,
including through a resize. Other devices pace inside NHAL.

## Build composition

[CMake](../CMakeLists.txt) builds shared components once per configuration.

| Target | Responsibility |
| --- | --- |
| `moppe-formation`, `moppe-evolution` | CPU formation and local evolution |
| `moppe-surface`, `moppe-world` | Terrain, completed world and caches |
| `moppe-hiker`, `moppe-draw`, `moppe-render` | Capsule, pose, drawing and presentation |
| `moppe-nxt`, `moppe-frames` | Coroutine support and frame rules |
| `moppe-genesis` | Survey renderer used by the game, Flight and the site |
| `moppe-models`, `moppe-engine` | Generated models and gameplay systems |
| `moppe-game` | Application shared by the platform hosts and core probe |
| `garden-core`, `moppe-garden` | Property model, studies and walkable desktop planner |

[Dārzs](garden.md) is a second desktop application over `moppe-engine`.
Its [project and session boundaries](garden-architecture.md) let it
reuse the walker, buildings, water simulation, atmosphere, rendering
and input on a finite parcel. Opening a garden needs no generated world.

Build `moppe-runtime-tests` to exercise the turn and frame protocols
without an engine build. Build `moppe-tests` before running CTest. The
Flight targets keep their generated shaders and streaming experiment
separate so a frame change can be checked without building the fleet.

## Completed consolidation and deliberate gaps

The [current status](status.md) and
[engine-consolidation track](../planning/tracks/engine-consolidation/README.md)
record the completed closure. Typed ground and water texture descriptions
share direct backend staging, the numerical-exit helper family is gone, and
Moppe is again the ordinary build.

Lake identity is the first relational world slice: a typed body domain,
checked membership, and physical measurement rows are current. Inlet, spill,
outlet, and downstream consumers ground the next relation-specific tables
described in [Lake identity and relations](lake-domain.md). Persistent places,
roads, settlements, complete process history, and a generic ontology runtime
are not current subsystems.

## Detailed maps

- [Current status](status.md)
- [Surface storage and presentation](surface-storage.md)
- [Terrain generation and analysis](terrain-expressions.md)
- [Lake identity and relations](lake-domain.md)
- [Generated worlds](generated-world.md)
- [Game state and replay](game-state.md)
- [WISP in a running Moppe](wisp.md) (experiments and proposals)
- [Refactoring seams](refactoring-seams.md)
- [Renderer and platform architecture](renderer-design.md)
