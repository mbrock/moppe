# Generated worlds

`game::GeneratedWorld` is the non-copyable, non-movable, renderer-free owner
of one completed landscape. It is assembled from finished values; holding one
means no construction stage remains optional or in progress.

## Finished artifacts

| Artifact | Meaning |
| --- | --- |
| `WorldParams` and `WorldRecipe` | bound extent, resolution, datum, seed, profile, and algorithms |
| `map::SurfaceGeometry` | authoritative elevation, mobile sediment, geological material history, normals, and snow support |
| `game::Hydrology` | flood, lakes, wet drainage, and rivers in derivation order |
| `terrain::WaterSheets` | water elevation, wave amplitude, and velocity |
| `terrain::TrailNetwork` | built route, alignment, grading report, and typed use readings |
| `map::SurfaceReadings` | completed hydrology, geology, ecology, and trail readings over the ground |
| `game::ForestPlan` | stable renderer-free tree sites, forms, and identities across the world |

`Hydrology` is a tuple of distinct stage types. Code that consumes the complete
analysis binds the four values by name; focused application access uses their
types. A normal completed world cannot expose rivers without the flood, lake,
and drainage results from which they were derived.

## Construction

The mutable construction capability lives in `world_loading.cc`, not on
`GeneratedWorld`:

```text
allocate SurfaceGeometry
  -> load typed cache or initialize/evolve/form trails
  -> rebuild geometry readings
  -> analyze hydrology
  -> paint water and derive surface readings
  -> plan the global forest
  -> construct GeneratedWorld from the finished parts
```

The loading screen reads `LoadingStatus`. Its small relief is a copy.
[WorldSurvey](../moppe/game/world_survey.cc) samples an initial coastline
using the requested seed, then accepts periodic reductions of completed
erosion steps. A cache hit supplies the surface as soon as its elevations
have been read. The sketch is labelled separately and the progress line
reports actual work. The last plate comes from the full-size terrain.
Gameplay waits for the single completed world.

Once the builder has the road network it publishes a compact chart
of active roads. The camera settles over the seed's named trailhead.
The stroke and the terrain use the same camera axes. The map projects
its marks onto the two triangles of each visible cell, including the
ocean clamp, height blend and wrapped copies. It then uses the map
sheet's smooth Slug splines at display resolution.

The publisher has four slots of at most 256² elevations (1 MiB total).
Two can be visible, one waiting and one being filled. The viewer selects
its pair under the progress lock. A newer plate can replace a waiting one
without interrupting a dissolve or keeping a history. A sealed NXT loan
retains its storage until the last reader releases it. Sampling, GPU
uploads and drawing all happen outside the progress lock. Missing a
sample never holds up generation.

Every writable host saves that completed renderer-free world as a directory of
typed Arrow fields, compact topology, and the renderer-independent forest
plan. The automatic directory name contains a stable default namespace and the
complete recipe identity. Ordinary executable rebuilds therefore reuse the
same finished world instead of rerunning erosion. Profile, resolution, seed,
extent, and water datum still select separate worlds, and the stored schema and
recipe are validated before reuse. The recipe's uplift duration, channel-initiation area, sediment concentration,
and hillslope parameters are still part of its identity and both cache
identities, so a world made with other values can never reuse another
schedule's terrain; the command-line switches that set them were removed, and
only the defaults are played.

The Apple TV install path additionally runs the same pipeline once in a native
Release baker and bundles the directory for the default Play-profile, seed-123
world. Its
television-specific 1024-square lattice retains the Play erosion age while
bounding asset size. A normal Apple TV launch constructs `GeneratedWorld`
directly from that bundle; only renderer resources, actors, and presentation
meshes initialize on device. The recipe, cache schema, forest seed, and world
extent are checked before loading, while alternate seeds and profiles retain
the ordinary writable-cache path.

[WorldLoading](../moppe/game/world_loading.cc) runs one NXT task per
build. The task owns its intermediate fields and waits on an inbox
between stages. The desktop worker supplies all the turns in succession.
The browser supplies one turn each time it asks for the completed world.
In either case the inbox and the deck stay on the same thread. The job
borrows only its own inputs and shares a small status channel with the
viewer. Only the final stage can publish a `unique_ptr<GeneratedWorld>`.

## Activation and borrowing

The main thread takes a completed owner exactly once. When replacing an active
world, `MoppeGame`:

1. retains the outgoing world and session;
2. installs the completed world;
3. binds a fresh `GameSession` to its geometry;
4. destroys the retired session, releasing its borrows; then
5. destroys the retired world.

[Arrival](../moppe/game/loading/arrival.cc) presents a stage at each handoff
through an NXT coroutine. The host swaps worlds after acknowledging the
first caption and before resuming the coroutine. Retiring a walker, trip
or letter can run its own NXT deck, which cannot happen inside another
deck's turn. The host can redraw the relief, quit or resize between stages.
Native builds compute the village and railway layout in
parallel with the water crossings. The coroutine owns the future and joins
it before releasing the world, even when interrupted. Threadless hosts run
the same plan inline. Each road's bridges, culverts and markers are
recorded by a builder of its own, side by side with other roads'. Those
builders never touch the renderer. The owner uploads and files their
meshes in road order. The chart painter keeps its map and cache key
in the coroutine across rows. The last row or a complete cache hit
releases the sheet to the HUD. Bog boardwalks wait for the layout. Their planks
stop at the edges of clearings and the starting yard, even if a single
trail segment crosses the whole site. The application uploads terrain,
water and surface readings in separate steps. Some individual steps can
still take several display frames.

[Structure shading](../moppe/game/structure_shading.cc) begins once the
halls and sanctuary walls have been recorded. Their geometry and
colliders are already known. While the owner builds the other sites
and places the actors, one worker takes the assemblies in order. The
existing ambient occlusion sampler splits each assembly across cores.
Texture handles remain opaque. The owner takes a completed prefix each
turn, uploads indexed meshes and reports the share installed. Cancelling
joins the current assembly and drops the rest. In a browser the
[page and its workers](web.md#one-thread) exchange a triangle list,
ranges of probes and their darkness bytes. A job may finish out of
order. It can only publish a complete assembly.

Later, if finer ground changes the masonry at a summit, publish its
new geometry with the new colliders and hearth. Trace the refitted
stones on a single worker. A newer fit supersedes any pending light,
and rebuilding the world retires its batch before replacing the sites.

The loader may use its own headless compute device. Only the main thread
touches the display queue and the active game. The map pass draws directly
into the display target with Slug lettering and compass strokes at native
resolution. Its snapshots retire when play begins.

Ordinary gameplay reads the completed artifacts through const accessors.
`GameState` can be restored only against a session prepared for the same
world; terrain and hydrology do not enter the checkpoint.

## Checks

Focused tests cover finished-artifact construction and ownership. The short
runtime acceptance path exercises generation, handoff, renderer activation,
and capture:

```sh
tools/capture-game /tmp/moppe-smoke.png
```

Press `N` in play and confirm **New world** to exercise the same ownership
transition.
