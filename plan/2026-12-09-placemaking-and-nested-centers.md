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

### Stage 7 — Tiered Bridges, Bog Boardwalks (*Spänger*) & Roadside Craft (Done, 2026-12-09)
- [x] **Tiered Bridge Deck Widths & Physics** (`roads.hh`, `road_surface.cc`):
      Unified `bridge_deck_half_width(WayTier, default_deck)` across physics
      and rendering (`4.2 m` `Highway`, `2.9 m` `CountryRoad`, `1.95 m`
      `ForestTrack`, `0.78 m` `Trail`/`FaintPath`), decoded bridge tiers from
      segment half-widths in `RoadSurface::nearest`, and enabled footbridge
      decks on footpaths.
- [x] **Tiered Bridge Architecture** (`bridge_render.{hh,cc}`): Two-lane
      concrete-and-steel `Highway` bridges with asphalt deck, continuous white
      edge stripes, dashed Nordic center line, raised concrete kerbs, galvanized
      double-rail steel parapets, steel I-girders, and twin concrete pier
      columns; classic Nordic timber plank trestles on `CountryRoad`; open-sided
      rugged sleeper-plank log bridges with low wheel-guard kerbs on
      `ForestTrack`; and narrow single-rail hiker footbridges on `Trail`/`FaintPath`.
- [x] **Nordic Bog Boardwalks (*Spänger*)** (`bridge_render.cc`, `game_world.cc`):
      Automatic twin silver-pine duckboard planks (`0.24 m` above wet ground on
      dark cross-sleepers) wherever `Trail`/`FaintPath` crosses dry sphagnum
      mire (`sphagnum_abundance >= 0.28` or `surface_moisture >= 0.78`).
- [x] **Swedish Roadside Craft** (`bridge_render.cc`): Distance-culled
      white/orange snow-marker reflector poles (*snökäppar*) along both verges
      of `Highway`, carved granite kilometer milestones (*milstenar*) every
      `1000 m` along `Highway` and `CountryRoad`, and weathered timber trail
      blaze stakes (*ledmarkeringar*) with orange-red bands along `Trail`.

### Stage 8 — Interactive Conviviality & Dusk Atmosphere (Done, 2026-12-09)
- [x] **Sit on any bench (`E`)** (`camp_state.hh`, `surroundings.{hh,cc}`,
      `affordances.{hh,cc}`, `capture_cameras.cc`, `heads_up.cc`): Sit smoothly
      on any `ViewBench` or `Campsite` fireside bench facing the peak vista
      with calm breathing camera, free gaze pan/pitch, and optional time-pass
      (hold `W` to let sun and clouds drift; press `E`/`F`/`Space` to stand up).
- [x] **Rest inside a *vindskydd* (`E`)** (`surroundings.{hh,cc}`,
      `affordances.{hh,cc}`, `capture_cameras.cc`): Recline on the timber
      sleeping deck looking out over the hearth fire and vista, gliding the
      hours forward to dawn after a quiet moment (hold `S` to pause time).
- [x] **Inspect a `Trailhead` kiosk (`E`)** (`surroundings.{hh,cc}`,
      `affordances.{hh,cc}`, `game.cc`): Press `E` at any noticeboard kiosk to
      unfold the near survey map centered on that trailhead.
- [x] **Warm Nordic dusk lanterns & point lights** (`convivial_places.{hh,cc}`,
      `world_places.cc`, `game_draw.cc`): Flanking timber-and-iron lantern posts
      at every Village & Crossroads fountain square plus hanging dark-iron eave
      lanterns on every Trailhead kiosk, with warm amber twilight halos (active
      in both gameplay and cinematic flyovers) and flickering golden scene point
      lights illuminating squares, fountains, and trailhead maps at dusk.

### Stage 9 — Unifying World-Spread Thematic Homes into `RouteGraph` (Done, 2026-12-09)
- [x] **RouteGraph-Anchored Thematic Homes** (`trailhead_base.{hh,cc}`,
      `world_places.cc`): Passed `terrain::RouteGraph` into
      `plan_trailhead_base` so the remote bush airfield prefers flat valleys
      served by `Village`/`Crossroads`/`Meadow` roads, the logging landing
      anchors along real wooded `WayTier::ForestTrack` ways, the highland bowl
      anchors near `Meadow`/`Pass` sites, the secluded woodland glade anchors
      near `Campsite`/`Trailhead` stops, and the high ridge clearing pairs with
      `Summit`/`Sanctuary` peaks — while keeping every landmark clear of
      `RouteGraph` macro/meso centers.
- [x] **Cohesive Settlement Ownership** (`places.cc`): When `RouteGraph`
      inhabits the world, retired the disjoint roadless grid sweep in
      `plan_homesteads` and capped legacy roadside farmsteads to at most 4
      (keeping `480 m` clear of all `RouteGraph` centers) so villages,
      crossroads, and harbors carry the primary pattern of inhabitation.

### Stage 10 — Nordic Village Craft & Warm Dusk Cottage Windows (Done, 2026-12-09)
- [x] **Warm Candlelit Dusk Cottage Windows** (`places.{hh,cc}`, `game_draw.cc`):
      Every kept (non-ruined) Falu-red cottage across Villages, Crossroads,
      Harbors, and Homesteads softly glows with warm vertical-gradient amber
      window light during dusk and night, positioned cleanly behind the white
      wooden 4-pane *spröjs* glazing bars so the window muntins stay sharp in
      silhouette across both gameplay and opening flyovers.
- [x] **Individually Grounded Granite Flagstone Plazas** (`convivial_places.{hh,cc}`):
      Twelve weathered fieldstone-textured granite flagstones circle every
      Village and Crossroads fountain with four stepping-stone approaches,
      each slab grounded independently so every stone sits flush with local
      square relief.
- [x] **Mossy Dry-Stone Verge Walls (*Stenmur*) & Swedish *Flaggstång***
      (`convivial_places.{hh,cc}`): Flanking staggered-course fieldstone low
      walls with `mov::SolidBox` colliders plus a smoothly tapered octagonal
      white Swedish flagpole with gold *knopp* finial and billowing
      blue-and-yellow *vimpel* pennant.

### Stage 11 — Articulated Seated Hiker Pose & *Vindskydd* Shelter Craft (Done, 2026-12-09)
- [x] **Articulated Seated & Sheltered Hiker Poses** (`camp.{hh,cc}`,
      `player_render.{hh,cc}`, `game_draw.cc`): Implemented `pose_place_rest`
      over the articulated `HoldPose` skeleton so sitting on any `ViewBench`
      or fireside bench poses the hiker comfortably seated with boots planted,
      hands resting on knees, gentle breathing, head tracking gaze, and wicker
      mushroom basket set beside the bench — and resting in a *vindskydd*
      reclines the hiker on the sleeping deck watching the fire ring.
- [x] ***Vindskydd* Birch Firewood Rack & Warm Ridge Storm Lantern**
      (`convivial_places.{hh,cc}`): Added a covered split-birch firewood rack
      (*vedstapel*) with `mov::SolidBox` collider tucked on the left sheltered
      flank (`-X`, clear of the existing right-side log stack) plus a hanging
      dark-iron ridge storm lantern bathing every *vindskydd* interior in warm
      amber light at dusk and night.

### Stage 12 — Waterfront Harbor Craft & Road Culvert Headwalls (Done, 2026-12-09)
- [x] **Harbor & Beach Jetty Craft** (`places.{hh,cc}`, `world_places.cc`):
      Enhanced every kept wooden jetty (`decay < 0.35`, `length > 3.0 m`) with
      a stout tarred mooring bollard with dark-iron cap band and coiled hemp
      rope ring, dark-iron mooring cleats spaced every `5 m` along both deck
      edges, and a tall weathered harbor lantern piling at the outer head with
      a three-layer soft twilight halo and warm flickering golden scene point
      light spilling across the planks and water.
- [x] **Granite Masonry Road Culvert Headwalls** (`bridge_render.{hh,cc}`):
      Built 4-course granite retaining headwalls anchored `2.2 m` back into the
      graded embankment fill, overhanging granite coping, capped granite cheek
      wing-walls, and a 10-sided concrete culvert pipe collar with dark recessed
      bore at every `RoadCulvert` stream crossing on `Highway`, `CountryRoad`,
      and `ForestTrack`, marching outward down the slope to daylight cleanly.

### Stage 13 — Waterfall Overlook Decks, Summit Elevation Plaques & Swedish Village Signs (Done, 2026-12-09)
- [x] **Cantilevered Waterfall Timber Viewing Decks** (`convivial_places.{hh,cc}`):
      Upgraded `Waterfall` overlooks with an 11-plank weathered-timber viewing
      deck grounded above all four slope corners on six deep `-2.2 m` timber
      pier posts, ringed by a rustic two-rail balustrade with side wings and
      `mov::SolidBox` safety colliders. Also added `PlaceGround::current`
      flowing-water detection in `site_dry_and_clear` so no overlook deck or
      convivial site can ever be placed inside a flowing river or cascade sheet.
- [x] **Summit & Pass Elevation Plaques** (`convivial_places.{hh,cc}`):
      Paired every `Summit` and `Pass` granite cairn with a snow-capped timber
      elevation signboard rendered via Slug `WorldText` (`Geomini-SemiBold`) in
      warm white & gold on dark Nordic pine-slate (e.g. `Sörklyftan` /
      `334 m ö.h.`), grounded independently beside the cairn.
- [x] **Swedish Village Entrance Signs (*Ortnamnsskylt*)**
      (`convivial_places.{hh,cc}`): Placed a classic white-and-charcoal
      double-sided Swedish village name sign (`F19` *ortnamnsskylt*) at the
      front-left entrance verge of every named Village and Crossroads square,
      carrying the unified `RouteGraph` Swedish place name (e.g. `Stenbyn`) in
      crisp black Slug `WorldText` lettering, plus smoothed all village/kiosk/
      shelter dusk lantern halos to a three-layer soft amber falloff.

### Stage 14 — Living Nordic Villages, Chimney Woodsmoke & *Gärdesgård* Craft (Done, 2026-12-09)
- [x] **Curling Birch-Woodsmoke Cottage Chimney Plumes** (`places.cc`):
      Rendered deterministic, wind-drifted birch woodsmoke plumes rising from
      every kept Village, Crossroads, Harbor, and farmstead cottage chimney
      (`(0.60, 6.14, -0.30)` local flue) in both daytime and twilight, expanding
      and curling smoothly as poetic village landmarks visible from across
      valleys and ridges.
- [x] **Continuous Wind-Rippling Swedish *Vimpel* Pennant**
      (`convivial_places.cc`): Replaced the static flagpole pennant blocks with
      a smooth 8-segment continuous tapered blue-and-yellow ribbon that ripples
      organically with travelling wave phase in live play.
- [x] **Traditional Swedish Split-Rail *Gärdesgård* Fencing**
      (`convivial_places.{hh,cc}`): Added a weathered diagonal spruce-pole
      *gärdesgård* fence (paired upright *störar* stakes, dark juniper *vidjor*
      bindings, overlapping angled spruce *slanor*, and `mov::SolidBox`
      collider) on the front-right verge of every Village and Crossroads square,
      symmetrically balancing the *ortnamnsskylt* entrance sign.

### Stage 15 — Moored Nordic Clinker Rowboats & Automatic Trail Footbridges (Done, 2026-12-09)
- [x] **Moored Scandinavian Clinker Wooden Rowboats (*Roddbåt*)**
      (`places.{hh,cc}`): Built a double-ended curved lapstrake oiled-larch
      wooden rowboat (`m_rowboat`) with pale spruce floorboards (*trall*), three
      crosswise thwarts, tarred keel/stemposts, and a pair of slender spruce
      oars resting inside, moored beside every kept Harbor & Beach landing
      stage (`plan.stages`) with gentle sinusoidal wave bobbing, roll/pitch,
      sun shadows, and a sagging hemp painter line tied to the pier bollard.
- [x] **Automatic Single-Rail Wooden Trail Footbridges**
      (`bridge_render.{hh,cc}`, `game_world.cc`): Added `StreamWaterQuery`
      sampling `WaterView` elevation & current along `Trail` and `FaintPath`
      ways so stream crossings (`3–95 m`) automatically gain weathered
      silver-pine single-rail wooden footbridges (crosswise deck planks, twin
      sleeper stringers, deep streambed trestle posts, and single natural
      handrail — `41` footbridges on the 20 km seed 42 world).

### Stage 16 — Meadow *Rastplatsbord* Tables, Trailhead Hitching Racks & Visual Polish (Done, 2026-12-09)
- [x] **Meadow Rest Timber Picnic Tables (*Rastplatsbord*)**
      (`convivial_places.{hh,cc}`): Paired every `Meadow` rest stop bench with
      an independently grounded weathered-timber Nordic A-frame picnic table
      (`m_picnic_table`, 4 broad tabletop planks, 2 integrated bench seats,
      deeply grounded trestle legs, and `mov::SolidBox` collider).
- [x] **Trailhead Bicycle/Moped Hitching Racks (*Cykelställ*) & Granite Thresholds**
      (`convivial_places.{hh,cc}`): Placed a timber hitching rack (`m_bike_rack`
      with tie rail, wheel cradles, and `mov::SolidBox` collider) plus two
      granite stepping-stone threshold slabs beside every `Trailhead` kiosk.
- [x] **Crossroads, Culvert & Porch Glow Visual Fixes**
      (`convivial_places.cc`, `bridge_render.cc`, `trailhead_base_render.cc`):
      Scoped standalone *ortnamnsskylt* entrance signs to `Village` squares so
      `Crossroads` kiosks (which carry the Crossroads name on their top rail)
      stay unobstructed; required `>= 0.85 m` embankment cover and clamped
      culvert headwall tops strictly below road deck height so flat at-grade
      roads never sprout above-asphalt culvert boxes; and unified the starting
      `TrailheadBase` house porch lamp to the smooth three-step amber halo.

### Stage 17 — Live `RouteGraph` Bus Service & Lantern-Lit Swedish Bus Shelters (Done, 2026-12-09)
- [x] **`RouteGraph` Paved-Cycle Bus Circuit Synthesis** (`bus.cc`):
      Restored live rural bus service on multi-tier `RouteGraph` worlds by
      stitching a scenic closed `Highway`/`CountryRoad` cycle (with out-and-back
      fallback on tree networks), `WayTier`-aware road-verge offsets so `H`
      signs and shelters stand cleanly off highway shoulders, and automatic
      named stops at nearby Villages, Crossroads, and Harbors (`9.5 km` loop,
      `12` named stops, `2` live buses on the 20 km seed 42 world).
- [x] **Swedish Bus-Shelter Craft, Dusk Lanterns & Slug Timetables**
      (`bus_render.{hh,cc}`, `world_places.cc`, `game_draw.cc`):
      Upgraded every Falu-red *busskur* with a dark-iron & warm-glass ceiling
      lantern emitting a three-step soft amber dusk halo and warm golden scene
      point light across the shelter interior and roadside verge, crisp green
      `Geomini-SemiBold` Slug `WorldText` stop names on the white eaves fascia
      (e.g. `Eksund`), a yellow-headed printed `TIDTABELL` board displaying the
      stop name and real computed headway (`Linje 1 · var 9 min`), and a
      slatted roadside waste bin.

### Stage 18 — Trailhead Gateway Archways, Coastal Net Racks & Bus-Shelter Sitting (Done, 2026-12-09)
- [x] **Interactive Bus-Shelter Bench Sitting** (`surroundings.cc`): Extended
      `bench_at_hand(...)` across `BusLine::stops()` so the player can step
      into any Falu-red roadside bus shelter, press `E` to sit down on the
      interior wooden bench facing the highway under the warm dusk ceiling
      lamp, and drift time forward (`W`) while waiting for the country bus.
- [x] **Nordic Trailhead Gateway Archways (*Vandringsportal*) & Fingerpost Clearance**
      (`convivial_places.{hh,cc}`): Added a rustic weathered-timber trail-entry
      gateway arch (`m_trail_arch`, twin posts with Swedish orange-red
      trail-blaze bands, mortised lintel beam, smooth 45° diagonal knee-braces,
      shingle snow-cap, and `mov::Trunk` post colliders) beside every standalone
      modal-seam `Trailhead` kiosk, stepping kiosks `5.0 m` along the verge so
      junction fingerposts stand cleanly beside the ensemble with zero overlap.
- [x] **Coastal Fishing-Net Drying Racks & Stacked Fish Crates (*Nätställning*)**
      (`convivial_places.{hh,cc}`): Paired Harbor & Beach waterfront benches
      with a weathered-timber coastal net-drying frame (`m_harbor_rack`) draped
      with an open-mesh dark-hemp fishing net, cork headrope floats, stacked
      weathered-pine fish crates underneath, and a `mov::SolidBox` collider.

### Stage 19 — Swedish Village Mailbox Stands & Dusk Bridge Approach Lanterns (Done, 2026-12-09)
- [x] **Warm Dusk Bridge Approach Lanterns** (`bridge_render.{hh,cc}`,
      `game_draw.cc`): Mounted paired dark-iron approach lampposts with warm
      glass housings on the entrance and exit abutments of major `Highway` and
      `CountryRoad` bridges (`span >= 20 m`), emitting smooth three-step amber
      twilight halos (`BridgeSurface::draw_glows`, `1150 m` reach) so river
      crossings glow cleanly across dark valleys at night.
- [x] **Swedish Village Roadside Mailbox Stands (*Postlådeställ*)**
      (`convivial_places.{hh,cc}`): Placed a roofed timber stand holding four
      classic Swedish painted letterboxes (royal blue, Posten yellow, Falu red,
      pine green) with a `mov::SolidBox` collider beside every named Village's
      *ortnamnsskylt* entrance sign.

### Stage 20 — Village Floral Planters & Banked Campsite Hearth Embers (Done, 2026-12-09)
- [x] **Village & Crossroads Floral Planter Boxes (*Blomlådor*)**
      (`convivial_places.{hh,cc}`): Placed two independently grounded
      weathered-timber planter boxes (`m_flower_box`) filled with dark soil,
      leafy greenery, and Swedish red geranium, golden marigold, and white
      blossoms flanking the front plaza corners of every Village and Crossroads
      fountain.
- [x] **Banked Dusk Hearth Embers & Woodsmoke at *Vindskydd* Campsites**
      (`convivial_places.{hh,cc}`): Added a softly pulsing cherry-orange bed
      of banked embers inside every *vindskydd* stone fire ring at dusk/night
      plus faint curling birch woodsmoke wisps rising above the hearth in both
      daytime and twilight so forest shelters feel warmly inhabited on approach.

## Next Craft & Visual Beauty Ideas

- [ ] **Stage 21 — Interactive Seated/Sheltered Camera Showcase & Forest Track Log Rests**
  - Add rustic hewn-log resting benches at quiet `ForestTrack` / `ViewBench`
    lookouts, optional trailhead wooden rubbish bins & dog-leash posts, and
    continued polish across lighting, water edges, and place vignettes.
