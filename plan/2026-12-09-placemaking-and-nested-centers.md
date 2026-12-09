# Note (2026-12-09): RouteGraph as the Placemaking Spine & Nested Convivial Centers

- **Date:** 2026-12-09
- **Context:** Follows [RFC-016](rfc-016-convivial-route-networks.md) Stages 1–4
  (`c812d3c2`, `3cd605ba`, `7c35d575`, `9925acec`), the Blender wayside models
  and kiosk maps (`ee7c32f5`, `5fa28cfc`), and the graded 5-bay trailhead garage
  + `terrain::SiteEarthworks` + `mov::SolidBox` + world-spread vehicle homes
  (`c56507c5`).

## Core Principle: One Coherent Placemaking & Waymaking Logic

Nothing placed into the world should be disjoint from the logic of placemaking
and trailmaking. `terrain::RouteGraph` is the unifying spine of inhabitation:

- **Centers create routes, and routes create centers** (Christopher Alexander's
  nested centers; Leopold Kohr's federation of reasons to stop).
- **Places compose across scales** rather than scattering isolated props:
  a `Village` is a graded roadside square with a fountain heart, inward-facing
  Nordic houses and barns, a companion garden, and shade benches; a `Harbor` or
  `Beach` pairs a graded shoreline apron with a weathered timber jetty, a
  beach fire ring, and waterfront seating; a `Waterfall` carries a level
  overlook bench facing the cascade; a `Campsite` sits on a graded mountain
  terrace where shelter, hearth, and fireside bench meet level earth.
- **Engineered ground is shared across all places:** `WorldPlaces::earthworks`
  merges `terrain::GradingPad`s from both the trailhead station (`TrailheadBasePlan`)
  and every convivial center (`ConvivialPlacesPlan`) into one `SiteEarthworks`
  applied once to coarse `SurfaceGeometry`, `FineTerrainCache`, and Box3D
  physics before forest/boulder streaming and prop placement.

## Progress Snapshot (as of 2026-12-09)

### Done
- [x] **RFC-016 Stage 1** (`c812d3c2`): `PlaceKind` (16), `WayTier` (5),
      `RouteGraph`, Alexandrian 5-stage unfolding specification.
- [x] **RFC-016 Stage 2** (`3cd605ba`): `moppe/terrain/route_graph.{hh,cc}`,
      `route-lab` visualizer, deterministic 80/160 km lab maps & tests.
- [x] **RFC-016 Stage 3** (`7c35d575`): Per-tier `Road` / `RoadSurface`
      (zero GPU stride increase), tiered `terrain.lisp` highway markings &
      forest tracks, world cache `v47` (`route-graph.bin`), tiered disturbance,
      and 5-tier survey map cartography + legend.
- [x] **RFC-016 Stage 4 + Wayside Models** (`9925acec`, `ee7c32f5`, `5fa28cfc`):
      Exported Blender wayside assemblies (`models/wayside.blend`,
      `weathered-timber.tga`, `fieldstone.tga`), animated fountain ripples,
      per-kiosk local route map textures (`kiosk_map.{hh,cc}`), campsite
      hearths wired into `PlacesPlan::hearths`, clearings, and fine-terrain
      settling.
- [x] **Site Earthworks & SolidBox Colliders** (`c56507c5`):
      `terrain::SiteEarthworks` cut-and-fill grading pads synced across coarse
      terrain, `FineTerrainCache`, and Box3D physics; `mov::SolidBox` oriented
      colliders; 5-bay trailhead garage and world-spread vehicle homes.

### Stage 5 — Nested Convivial Centers, Shared Terracing & Solid Colliders (Done, 2026-12-09)
- [x] **Unified `WorldPlaces::earthworks`**: Combine `TrailheadBasePlan` pads
      and `ConvivialPlacesPlan` center/terrace pads into one `SiteEarthworks`
      applied in `game_world.cc` before terrain upload, forest streaming, and
      building/prop placement.
- [x] **Nested `Village` & `Crossroads` Centers**: Grade a level roadside
      square (`GradingPad` with approach apron), anchor a granite `Fountain`
      at the heart, nest inward-facing Nordic cottages and barns
      (`PlacesPlan::farms` → real textured interiors, rooms, barn lanterns,
      nest boxes, livestock), frame with inward-facing `ViewBench`es, a
      village `Garden`, and a crossroads `Trailhead` kiosk.
- [x] **Nested `Harbor` & `Beach` Centers**: Grade a dry shoreline apron just
      above high water, project a shoreline-anchored timber `Jetty`
      (`PlacesPlan::stages`) into deep water, place a shoreline fire ring
      (`PlacesPlan::hearths`) + waterfront bench, and add a coastal cottage
      at `Harbor`s.
- [x] **Nested `Waterfall` Overlooks & `Meadow` Rests**: Grade a snug level
      terrace facing the waterfall or sunlit meadow with an oriented bench.
- [x] **Graded Wayside Terraces**: Give `Campsite`s (`5.2 m`), `Garden`s
      (`4.8 m`), `Fountain`s (`3.4 m`), `Trailhead` kiosks (`3.4 m` with road
      approach apron), and `ViewBench`es (`2.4 m`) balanced cut-and-fill pads
      so every shelter, bed, and bench sits flush on hillsides.
- [x] **True `mov::SolidBox` Colliders**: Emit oriented `SolidBox` colliders
      in `ConvivialPlacesLandscape` for *vindskydd* shelter walls/roof/walkable
      sleeping deck, benches, fountains, kiosks, and garden fence rails, wired
      into `TrunkField`.
- [x] **Cohesive Anti-Overlap**: Keep legacy `plan_homesteads` clear of
      `RouteGraph` centers and keep centers clear of `TrailheadBasePlan` pads
      and built road carriageways.

### Stage 6 — Unified Swedish Place Naming, Tiered Wayfinding & Live Kiosk Typography (Done, 2026-12-09)
- [x] **Unified Swedish Place Naming** (`place_names.{hh,cc}`): Named all
      `RouteGraph` Villages (`-by`/`-byn`/`-torp`/`-böle`/`-hem`/`-stad`),
      Crossroads (`-skäl`/`-korset`/`-krog`/`-backen`/`-vägen`), Harbors,
      Beaches, Waterfalls, Passes, Summits, Campsites, Meadows, Gardens,
      Fountains, Overlooks, and Trailheads, inheriting coinciding `RoadPlace`
      names so maps, fingerposts, and kiosks always agree.
- [x] **Zoom-Tiered Survey Map Labels** (`map_sheet.{hh,cc}`, `heads_up.{hh,cc}`):
      Progressive `Mark::Kind::RoutePlace` labels by zoom span (Villages &
      Harbors up to 60 km, Crossroads up to 24 km, Waterfalls/Beaches/Passes/
      Summits up to 16 km, Campsites/Meadows/Gardens/Trailheads up to 5.5 km)
      with collision avoidance and hover tooltips.
- [x] **Tier-Aware RouteGraph Fingerposts** (`fingerposts.{hh,cc}`): Blue/white
      Swedish highway boards on `Highway`, yellow/black *enskild väg* on
      `CountryRoad`, warm birch-cream on `ForestTrack`, hiking brown/white on
      `Trail`/`FaintPath`, signposting named `RouteGraph` destinations along
      the road/trail graph.
- [x] **Live Kiosk Slug World-Text & 5-Tier Local Map** (`convivial_places.{hh,cc}`,
      `kiosk_map.cc`): Placed each kiosk's Swedish name on its upper timber
      frame rail and nearest destination distances on its lower timber rail via
      Slug `WorldText`, paired with 5-tier route colors and landmark dots on
      the live local map panel.

## Future Backlog (Not Yet Done — Remember for Next Passes)

- [ ] **Stage 7 — Tiered Bridges, Bog Boardwalks (*Spänger*) & Roadside Craft**
  - Differentiate `bridge_render.cc` by `WayTier`: stone-abutment concrete/steel
    bridges for `Highway`, classic timber bridges for `CountryRoad`, twin-log
    culverts for `ForestTrack`, and narrow timber plank footbridges for `Trail`.
  - Lay weathered Nordic duckboard boardwalks (*spänger*) automatically wherever
    `Trail` or `FaintPath` crosses sphagnum mire / wet bog cells.
  - Add subtle roadside craft: Swedish snow-marker poles with reflectors along
    Highways, carved stone kilometer posts, and dry-stone/split-rail verge walls
    entering Villages.

- [ ] **Stage 8 — Interactive Conviviality & Dusk Atmosphere**
  - **Sit on any bench (`E`)**: sit smoothly on `ViewBench`es and campsite
    benches facing the vista with calm breathing camera and optional time-pass.
  - **Rest inside a *vindskydd* (`E`)**: lie down on the sleeping deck looking
    out over the hearth fire (sheltered from rain/wind) to pass time to dawn.
  - **Inspect a `Trailhead` kiosk (`E`)**: unfold the local survey map centered
    on that trailhead.
  - **Warm village dusk lanterns**: gentle warm glow at village squares,
    fountains, and trailhead kiosks in the dark hours.

- [ ] **Stage 9 — Unifying World-Spread Thematic Homes into `RouteGraph`**
  - Feed the world-spread thematic homes from `c56507c5` (bush airfield,
    logging landing, lookout, alpine snowfield, coastal mooring, launch
    complexes) directly into `RouteGraph` as first-class `RoutePlace`s with
    appropriate spur tiers (`CountryRoad` → airfield, `ForestTrack` → logging
    landing, `Trail` → lookout), retiring disjoint ad-hoc `plan_homesteads`
    in favor of `RouteGraph`-authored villages, hamlets, and homesteads.
