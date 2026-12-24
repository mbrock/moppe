# Dārzs and the Moppe engine

The design goal is to take a second property from a rough sketch to a
walkable plan without editing C++, importing the Rīga world or maintaining
a second engine. The clearest test is to start on unfamiliar land. Draw
a boundary, place the permanent buildings, make two layouts, then move a
bed between sun and shade. The walk, water study, schedule and printed
sheets should agree on what moved and what stayed put.

For controls, file formats and worked examples see the
[planner guide](garden.md). The [engine atlas](engine-atlas.md) describes
the main game. This note covers the boundary between the two and the
costs that matter when extending it.

## What owns a change

| Scope | Owner | Lifetime and responsibility |
| --- | --- | --- |
| Session | [Studio](../garden/studio.cc) | One SDL host, renderer, fonts, sound device and recording clock. The library can switch projects without replacing them. |
| Property | [LocalProject and PlotForm](../garden/projects.hh) | The stable ID, boundary, gate, start, geographic reference and ground survive layout changes. A copy receives a fresh ID. |
| Existing features | [Survey](../garden/survey.hh) and [site installation](../garden/existing.cc) | Trees, structures, taps, measured surfaces and obstacles common to every design. |
| Layout | [Plan](../garden/plan.hh) and [Layouts](../garden/layouts.hh) | One set of proposed items and an optional hose override. Each layout has its own undo history for the visit. |
| Gesture | [Arrangement](../garden/arrangement.hh) and [Selection](../garden/selection.hh) | A preview can fail or be cancelled. A successful group edit makes one history entry and leaves the pieces editable. |
| Presentation | [Scene](../garden/scene.hh) and the [panels](../garden/panel.hh) | Meshes, visible labels and controls derive from the open property, layout and view. GPU objects belong to a renderer. |

A plot file owns the project and chooses a slope or a measured revision.
The [survey reader](../garden/survey_source.cc) registers a heightfield
and its optional assets. The original survey format has an adapter for
its meshes and game-specific fittings. All paths produce a `Survey`.
[Site preparation](../garden/yard.hh) establishes the measured fittings
and light geometry before the first frame or a headless export. A frame
can be skipped, or never drawn, without changing the property.

The [browser target](garden-web.md) runs the same Studio on WebGPU.
On foot, [garden actions](../garden/actions.cc) bind each command to its
label and icon. The [wheel](../moppe/shared/action_wheel.hh) handles focus,
placement and picking. Its [face](../moppe/shared/wheel_face.hh) draws
with the host's font and glyphs. Only Moppe knows about `ActionSheet`,
the vehicle pages and the field guide. Dārzs picks a bed, fitting or
patch of ground before it builds the wheel. The gardener's own wheel
controls the avatar, view and carried hose. The two programs share the tap
window, compass cursor, door motion, swing clearance, sound and indoor
camera framing. [Surveyed interiors](../garden/house.cc) provide the
actual thresholds and stair route. The walker and its pose solver
continue to supply the figure, stride and contacts. The plan view keeps
its precise sizing, selection and drafting panels.

The layout and existing features share one [catalogue](../garden/catalog.hh)
and [record reader](../garden/plan_io.cc). A saved group stores relative
placements, so a row can travel to a different property without carrying
its original coordinates or utility settings. A whole design stays bound
to its site. The reader keeps the earlier file editions usable.

**Edit site** opens a draft while the original session stays alive. Saving
checks the other layouts before installing the change. Undo states that
would reintroduce a collision are discarded. **Edit plot** re-reads the
saved designs and checks them against the changed land. Moving an edge
keeps the existing items at their measured positions. The shared
[file output helpers](../moppe/file_output.hh) stage individual files and
new project directories before publishing them. They provide no
multi-writer locking or merge protocol.

## What survives a better survey

The [importer](garden-surveys.md) resamples terrain into local metres.
The grid origin, horizontal projection and height reference belong to
the survey. A layout belongs to a plot ID. Upgrading the ground or
adding a surveyed building leaves the editable site and design files
alone. The plot editor and command line share the same validation before
selecting a revision. A project copy takes only the active revision.

Treat these distinctions independently. `managed()` identifies an
editable property. `planar()` selects a generated grade. Imagery, scans
and custom structures are optional on measured ground. The first
study's named yard pieces and working machinery still have their own
adapter. Other sites use data for collision, shade and roof collection.

The [grid mesh](../moppe/render/grid_mesh.hh) draws a detailed centre
and optional outer rings. A renderer, section and mouse ray use the
same cell diagonals. A deck can raise the walker while soil sections
continue to measure the ground beneath it. The walking level follows
the deck footprint, while planting tests also check the footprint.

## Where the engine is shared

`garden-core` and `moppe-engine` both use `moppe-yard` for buildings,
irrigation and the digger. It uses `moppe-shared` for the wheel, daylight,
site frames, water fittings and indoor rooms, and `moppe-hiker` supplies
the walker and figure. Both link `moppe-car` for the road machines,
their controls and chase camera. Some of that code lives in `moppe/game/`.
The planner does not link `moppe-engine` or run its `GameSession`.

`SurveyFleet` supplies finite ground and obstacles to the same `Car` and
`Vehicle` controllers. It keeps both bodies in one Box3D world between
rides. `Garden` still chooses when to board and how to follow the driver.
Survey meshes do not supply the road network used by Moppe's steering
assist, or its water and soil readings.

| Problem | Common implementation | Planner-specific choice |
| --- | --- | --- |
| Position and picking | [PlanFrame and Footprint](../moppe/spatial/footprint.hh), [SiteFrame](../moppe/shared/site_frame.hh), [map projection](../moppe/shared/map_projection.hh) | A finite parcel, a gap at the gate and a north-up sketch. The game also supports periodic worlds. |
| Shape and appearance | [Building primitives](../moppe/shared/building_render.hh), wayside meshes, turf, tree species, [tubes and cords](../moppe/render/tube.hh) | Dimensions, proposed crops and seasonal growth. A roof supplies the visible faces and the shadow triangles. |
| Walking and routing | The character mover, avatar, [grid steps](../moppe/spatial/grid_steps.hh) and [search queue](../moppe/spatial/search.hh) | A 25 cm walking grid measures trips from gates, pins and taps. The physics simulation still decides actual contact. |
| Water | [Waterworks](../moppe/shared/waterworks.hh), hose, spray and interaction offers | Existing and proposed posts form the active supply. A walking route to a bed edge estimates usable reach. The estimate cannot predict every snag in a moving hose. |
| Light and time | [Civil time and solar direction](../moppe/shared/daylight.hh), NHAL depth-tested data rasters | Calendar, foliage, direct-light study and reporting. A cell texture drapes over the same ground used for picking. |
| Controls and capture | [Panel primitives](../moppe/render/panels.hh), [label layout](../moppe/render/label_layout.hh), font fitting, wheel input and [video](../moppe/shared/video.hh) | Plot tools, selection state and the library. One take can pass through several sessions. |

The same separation matters in the game. [Forest recruitment](../moppe/game/forest_recruitment.hh)
owns site suitability, competition, species and size. The global bake
chooses candidates over a whole torus. Streamed tiles retain their own
IDs, neighbours, road clearances and felled trees. Distant canopy
integration uses the same population functions. The comparison covered
all 81 fingerprint entries at 257 and 1024 samples with seed 123, plus
six stand rasters and 212,622 streamed tree records across three habitats
and 48 seeds. All compared values matched, excluding SIMD padding.

Effects now borrow [sprite batches](../moppe/game/sprites.hh) from the
active renderer. A motion-history ID follows the effect and its owner.
Tests use two renderers to catch resource leakage and multiple riders
to catch aliasing. Firefighting equipment computes its pose and water
delivery in the simulation. The renderer consumes those results.

## What the measurements say

These are paired development measurements on an Apple M5, macOS,
RelWithDebInfo. Each row compares the builds immediately around the
relevant change. The rows cover different workloads and cannot be added
together. The larger planted fixture was a synthetic 72 × 48 m site with
164 proposals. These timings describe this machine and these scenes.

| Workload | Before | After | Interpretation |
| --- | ---: | ---: | --- |
| Change one bed width, median of nine CPU scene updates | 65.76 ms | 0.36 ms | Recording renderer, including seasonal vegetation. Mesh uploads fell from 299 to 3. This excludes saving, lighting and GPU execution. |
| Print both sizes on that site, warm wall time | 0.43 s | 0.11 s | One shadow index can omit the item being measured. Both PDFs matched byte for byte at that checkpoint. |
| Route search from the gate on 200 × 200 m, median of 25 searches | 54.33 ms | 38.43 ms | Caching walkable steps raised grid setup from 6.29 to 7.12 ms. Subsequent origins reuse that grid. |
| Routes layer on the same parcel, peak resident memory | 857 MiB | 400 MiB | Three paired 45-frame runs at 1280 × 800 window points. Colour and gaps are stored per cell without a separate quad per reading. |
| Draw a connected hose after warm-up | 6 allocations, 216,496 bytes | 0 allocations | Reused cord geometry and scratch storage, with the same vertex count. |

Two tradeoffs matter. Caching per item increased first-build mesh uploads
from 299 to 493. On the planted site, three paired 380-frame Plan runs
without the HUD measured 753 to 566 MiB peak resident memory and 6.16 to
6.38 ms median GPU time. Ground-level grass also has a cost. On a
separate fixed garden camera, the richer turf raised median GPU time
from 8.55 to 9.36 ms. Check both first open and repeated edits before
changing batching or increasing the visible turf radius.

## Remaining debt and useful next tests

1. **Field corrections.** Measured sections can change the terrain when
   compiling a survey. Future interactive grading can keep cut and fill
   in a layout, preserving the measured surface for comparison. Check
   picking, contours, walking and sunlight on both sides of a retaining
   wall before adopting an editing scheme.
2. **Climate and clock.** The editor supports Rīga and Stockholm civil
   time and fixed UTC offsets. Plant stages assume temperate seasons shifted by six
   months in the southern hemisphere. A new climate needs local growing
   dates. A region with changing offsets needs a timezone rule.
3. **Editor and reports.** `panel.cc`, `commands.cc`, `scene.cc` and
   `print.cc` still coordinate many features. Extract the next complete
   operation with its data and tests. The shared [schedule](../garden/schedule.hh)
   already keeps bed access and hose estimates aligned across the UI
   and both paper sizes.

## Check a change

```sh
cmake --build build --target moppe-tests moppe-garden
ctest --test-dir build --output-on-failure
tools/units-report --check
tools/garden-smoke
tools/garden-smoke --render
```

With ffmpeg, `tools/garden-smoke --video` also verifies the frame and audio
duration across editor changes. The test uses disposable copies of both
public plots and a synthetic measured site. The private survey and its
photographs still need a separate run where those assets exist.
