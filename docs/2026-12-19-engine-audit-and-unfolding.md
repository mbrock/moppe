# Engine audit and next unfolding

> **19 December 2026** (at `2942260a`). Captures a codebase-wide tier ranking,
> concrete technical debt, and the structural next steps once the immediate
> Wave 1 fixes land—including how NHAL pass synchronization pairs with
> [behavioral threads](behavioral-threads.md). See also
> [Dārzs and the Moppe engine](garden-architecture.md),
> [game state and replay](game-state.md), and
> [refactoring seams](refactoring-seams.md).

Moppe has quietly outgrown being a single game: it is now a multi-product
platform (Moppe, Dārzs, Flight Atelier, WebGPU apps, macOS/iOS/tvOS/Xbox/Steam
Deck/Windows). Its strongest subsystems (`spatial`, `map`, Slug text,
`shader_units`, `mov`, `nhal` core, `orogeny.lisp`, `frames.cc`) share one
trait: small, algebraically clean boundaries with zero upward dependencies.
Almost every pain point comes from four load-bearing funnels that are still
shaped like a single-game prototype: `render::Renderer`, `world.lisp`,
`MoppeGame`, and `CMakeLists.txt`.

---

## 1. Subsystem tier ranking

| Tier | Subsystem | Assessment |
| --- | --- | --- |
| **S** | `moppe/spatial/`, `moppe/map/` | Concept-constrained typed column stores (`bundle.hh`), Arrow IPC + Zstd + lossless `Fixed16`, zero upward dependencies. Only wart: `bundle_storage.hh` is 1,737 lines in a header. |
| **S** | Slug vector text (`moppe/render/{slug,truetype,text}.*`) | Self-contained TrueType + GPOS kerning + Lengyel Slug Bézier renderer with a CPU coverage mirror for tests, shared across HUD and world signs. |
| **S** | Shader unit bridge (`moppe/nhal/{shader_units,reflection}.hh`) | Zero-overhead compile-time bridge from `mp-units` to `luv-shaderc` packers, keeping `reflection.hh` free of `mp-units` and preventing angles from decaying to `one`. |
| **A** | `moppe/mov/` | Pure simulation with zero includes from `game/`, `render/`, `renderer/`, `platform/`, or `nhal/`. Clean `RigWorld` + double-precision checkpoints. Docked for 566-line `rigid_bike.cc:prepare()` and the Space Shuttle living inside `helicopter.cc`. |
| **A** | `moppe/nhal/` core & `orogeny.lisp` | Tight 591-line HAL interface targeting Metal 4, Vulkan 1.3, D3D12, and WebGPU; 33-line X-macro `#embed` shader tables; dimensional-analysis compute shader under an 8-SSBO budget. |
| **B** | `moppe/nhal/` backends | Impressive 4-API reach, dragged down by 1.7k–2.9k LOC god-files, copy-pasted constants/samplers, coarse unbatched barriers, and backend quirks (Vulkan secondary CB per pass, D3D12 global watchdog atomics, WebGPU no-op `wait_idle`). |
| **B** | `moppe/renderer/` | Strong pipeline design, undermined by monolithic `.lisp` files (`terrain.lisp` is 4,452 LOC with only 3 `:quantity` tags), a 2,014-line `forest_pass.cc` (with `-1.0f` blossom sentinels), and `core::FrameContext` leaking `WorldShaders`. |
| **B** | `garden/` (Dārzs) | Ships measured features fast (36k LOC, strong test coverage), but lacks a clean engine boundary—includes 40+ `moppe/game/` headers. |
| **C** | `moppe/render/renderer.hh` & procedural meshes | 852-line, 70-virtual-method god-interface with modal shadow-caster state and a `void*` cache; `tree_archetypes.cc` (3,517 LOC) and `flower_meshes.cc` (2,396 LOC). |
| **C** | `moppe/terrain/` CPU roads & routes | 12.4k LOC across `route_graph.cc`, `roads.cc`, `trail.cc`, `road_formation.cc` with 3×–4× duplicated ground samplers/lerps and 5 developer CLIs `#include`-ing `moppe/game/` from inside `moppe/terrain/`. |
| **C** | `moppe/platform/` | Runs on 6 platforms, but heavy `#if` sprawl (`sdl/host.cc` has 29, `sdl/services.cc` has 20), duplicated UWP/SDL services, Moppe cache filenames hardcoded in `web/pre.js`, and `Key::Seven` touch hack in `ios/main_ios.mm`. |
| **C** | `moppe/quantities.hh` ergonomics | One 562-line global header holding game-specific specs (`doneness`, `wriggle`, 15 plant species), forcing unity builds, while dimensionless math produces 3,855+ `.numerical_value_in` escapes in `Game logic`. |
| **D** | `moppe/game/` structure & `MoppeGame` | 515 flat files (193k LOC, 0 subdirs), 12+ ad-hoc inner namespaces to survive unity-build collisions, 48-header / 80-field `MoppeGame`, 775-line `finish_loading`, 5.5k-line hardcoded mesh C++ files, split replay state. |
| **D** | Repo hygiene | ~21.5 GB local build/capture debris (15 `build*` dirs), 6 overlapping doc/plan trees (`docs/`, `plan/`, `planning/`, `ideas/`, `wiki/`, `research/`), 131 broken git-annex symlinks in `research/`, tracked multi-MB root PNGs, `.blend1` backups in `models/`. |
| **F** | `CMakeLists.txt` & Moppe↔Dārzs boundary | 2,297-line monolith regex-parsing Lisp shaders at configure time (triggering full CMake reconfigures on shader edits) and `garden::Panel` instantiating `moppe::game::Hud` while stuffing Dārzs icons into `moppe/game/action_wheel.hh`. |

---

## 2. Wave 1 baseline (immediate tactical fixes)

Tracked here as the expected baseline before starting Wave 2:

1. **Fix live `m_customization` desync** between `MoppeGame::m_customization`
   and `GameLogicState::m_customization`, and move remaining split gameplay
   systems (`m_wildfire`, `m_fire_hose`, `m_water_cannon`, `m_heli_bucket`,
   `m_lunar_realm`) behind `GameSession`.
2. **Extract a thin shared UI/site target** (`ActionWheel`, `PointTap`,
   `IndoorRoom`, `Daylight`, `Waterworks`, `SiteFrame`) so `garden/` stops
   linking `moppe/game/` and instantiating `game::Hud`.
3. **Replace CMake's Lisp-regex scraper** (`CMakeLists.txt:1039-1147`) with
   `luv-shaderc` emitting manifests/headers at build time, and split
   `CMakeLists.txt` into `cmake/` modules.
4. **Fix Dārzs web storage & picker footguns**: replace the 350 ms recursive
   MEMFS `FS.lstat` poll and untrusted timer download in `garden/web/storage.js`,
   guard `choose_local_file` in `moppe/platform/sdl/local_file.cc` against leaked
   `Request*`/hung futures, and decouple `moppe/platform/web/pre.js` from
   Moppe-only IDBs and AO cache filenames.
5. **Cut compile/maintenance drag**: add dimensionless `mp-units` combinators
   and a shared `BilinearGround` in `moppe/terrain/`, move non-template
   Arrow/Zstd I/O out of `bundle_storage.hh` into a `.cc`, and start
   subdirectorying `moppe/game/` (extracting `PointPlay` and splitting
   `finish_loading`).

---

## 3. Wave 2: seven structural unfoldings

### 3.1 Split `render::Renderer` into composable capabilities
Break the 70-virtual-method `moppe/render/renderer.hh` into:
- A small **`CoreRenderer`** (resources, frame lifecycle, immediate/mesh/text/raster draws, capture).
- Optional scene extensions (**`TerrainSink`**, **`ForestSink`**, **`WaterSink`**, **`BoulderSink`**).
- Explicit pass/role flags on draw submissions instead of modal `begin_shadow_casters`/`end_shadow_casters` state.

This cleanly decouples `renderer/core/frame_context.*` from `WorldShaders`,
shrinks `tests/recording_renderer.hh`, and lets Dārzs and Atelier compile
without Moppe's world-streaming contracts.

### 3.2 Explicit pass resource declarations in NHAL — paired with behavioral threads
Inside NHAL, the sync tax comes from passes not declaring their read/write
resources before recording:
- Vulkan records *every* render pass into a secondary command buffer, emits
  full-pipeline `ALL_COMMANDS` barriers, and heap-allocates a
  `std::vector<VkImageMemoryBarrier2>` per barrier.
- D3D12 calls `ResourceBarrier(1, &barrier)` one at a time with zero batching.
- Metal inserts blanket `MTLStageDispatch -> MTLStageDispatch` barriers between
  every compute dispatch.

There is a sharp, productive split between **plain declarative mechanics** and
**NXT behavioral threads** here:

- **Intra-frame barrier synthesis (NOT b-threads):** Each scheduled pass hands
  NHAL a plain POD `std::span<const ResourceUse>` (`reads`, `writes`, `targets`)
  at pass begin. Each backend runs a tiny, zero-allocation state-transition
  sweep (`prev_usage[id] -> next_usage[id]`) to emit one batched barrier list
  before opening the pass. This immediately kills Vulkan secondary command
  buffers and D3D12 single-barrier spam without coroutine overhead on the hot
  recording path.
- **Cross-frame safety & pass-graph policy (YES b-threads):** Build directly on
  [frames.cc](../moppe/renderer/core/frames.cc), which already uses
  `nxtrt::bthread` (`pace`, `surface`, `draw`, `protect(slot)`) at S-tier:
  1. **Extend `frame_progress` beyond Metal and Vulkan** to D3D12 and WebGPU so
     all four backends run through `nhal::timeline::Frames`.
  2. **Generalize `protect(slot)` to cross-frame GPU lifetimes**: unify the 4
     copy-pasted `Retirement` queues, arena rings, capture readback drains
     ("halt resize while capture is in flight"), and background pipeline
     compilation gates under the same b-thread timeline. If async compute queues
     are ever added, cross-queue timeline protection is the exact same `halt`
     pattern.
  3. **Move frame-level pass selection & cache invalidation to rules**: replace
     the scattered imperative `m_shadow.invalidate_far_cache()` /
     `m_grass.invalidate_habitat()` / `m_terrain.mark_gi_dirty()` /
     `mark_cache_dirty()` calls in `world_renderer.cc` with independent rules
     that observe world/camera/budget facts (`terrain_edited`, `camera_cut`,
     `checkpoint_restored`, `capture_requested`, `gpu_over_budget`) and
     offer/veto pass-level actions (`refresh_far_shadow`, `rebuild_gi`,
     `reset_temporal_history`, `scale_down`, `run_capture`).
  4. **Test-only protocol observer**: attach an `Observer` b-thread in tests to
     assert pass-graph and lifetime invariants (no write-after-write without
     declaration, no destruction before retirement) without a GPU driver.

### 3.3 Modular, incrementally lowered shaders + finish Luv units
Partition the ~20k-LOC monolithic `world.lisp` into composable shader bundles
(`core`, `terrain`, `foliage`, `water`) with per-program content-hashed
lowering so Dārzs and Atelier don't carry Moppe's full shader suite and edits
don't rebuild 100+ programs. Finish migrating `terrain.lisp` (currently 3
`:quantity` tags across 4,452 lines) and `forest.lisp` onto Luv's semantic
quantity system.

### 3.4 Separate parametric rules from static mesh/path data
`models/` already provides an Arrow IPC Blender asset pipeline, yet thousands of
lines of static geometry and vector paths remain hardcoded in C++
(`trailhead_base_render.cc` 5,559 LOC, `convivial_places.cc` 4,214,
`sauna_model.cc` 3,392, `places.cc` 3,114, `tree_archetypes.cc` 3,517,
`flower_meshes.cc` 2,396, and 978 lines of Bezier outlines in `hud.cc`).
- Move HUD/action-wheel vector icons to SVG/path data compiled into the Slug
  atlas (deletes ~1,000 lines of `hud.cc` and decouples icon authoring from C++
  rebuilds).
- Keep C++ for parametric rules and move static architectural props to data or
  Blender assets.

### 3.5 Percolate NXT behavioral threads where rules genuinely compose over time
Apply the litmus test from [behavioral-threads.md](behavioral-threads.md):
*"Remove one rule; exactly one requirement should disappear, and everything else
should still work."* Use plain functions when a single direct owner is clearer,
and reach for long-lived `nxtrt::game` / `Decision` rules where independent
requirements compete or veto across time:
- **Host shell overlays, input routing, and sheet withdrawal** (replacing the
  call-order ladders in `MoppeGame::handle_key`, `point_play.cc`, and the 12
  manual sheet-withdrawal call sites).
- **Dārzs tool/gesture/mode arbitration** (`garden/controls.cc`, selection vs
  tracing vs drafting vs walk mode).
- **Frame/pass policy and GPU resource timelines** (Section 3.2 above).
- **Keep continuous values out of `CachedDecision` facts** (pass thresholded
  booleans/enums so the cache holds, avoiding per-step re-election).

### 3.6 Back `moppe/parallel.hh` with a persistent worker pool
`parallel_for` (`moppe/parallel.hh:46-55`) currently constructs and joins a
fresh `std::vector<std::jthread>` on every call, while ~25 other files spawn
ad-hoc threads or separate `frame_workers`/`startup_batch` pools. Replace the
per-call thread spawn with one persistent worker pool preserving the exact
deterministic contiguous-range partitioning contract (`docs/determinism.md`),
unified with background tile/world loading.

### 3.7 Complete the deterministic replay & regression loop
Finish the loop sketched in [game-state.md](game-state.md):
- Move remaining mutable gameplay state into `GameSession`.
- Add an explicit `Renderer::reset_temporal_history()` boundary (TAA/MetalFX,
  motion history, far-shadow cache) so restored epochs never bleed state.
- Build a slim headless replay runner over `recording_renderer.hh` and NHAL
  captures to assert state hashes and pass timings from saved input tapes.

---

## 4. Low-urgency repo hygiene backlog

- Consolidate the six overlapping prose/planning trees (`docs/`, `plan/`,
  `planning/`, `ideas/`, `wiki/`, `research/`) and retire the 131 broken
  git-annex symlinks in `research/` (superseded by Sheaf).
- Remove tracked multi-MB root screenshots (`ideal-dream-gfx.png`,
  `xbox-screenshot.png`) and `.blend1` backups under `models/`.
- Prune stale local `build-*` directories (~20 GB) and split `tools/` (107
  scripts) or merge `scripts/` into a clearer layout.
- Move the 5 terrain CLI tools (`land_bake.cc`, `world_fingerprint.cc`,
  `cache_bake.cc`, `river_census.cc`, `route_lab.cc`) out of `moppe/terrain/`
  into `tools/`.
