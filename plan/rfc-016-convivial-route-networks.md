# RFC-016: Convivial centers and multi-tier route networks

- Status: Implemented Stages 1–4 (2026-12-08); Stage 5+ roadmap tracked in
  `plan/2026-12-09-placemaking-and-nested-centers.md`
- Area: inhabitation simulation, network topology, large-world scaling
- Interacts with: `docs/large-world.md` (two-tier streaming at 40–160 km),
  `plan/rfc-015-graphs-as-domains.md` (explicit typed graphs and discovered
  domains), `ideas/second-author.md` (readings -> centers -> movers -> paths ->
  carving -> settlements)
- Research anchors (Sheaf library): Leopold Kohr (*The City as Convivial
  Centre*, `WYH36B`), Christopher Alexander (*Harmony-Seeking Computations*,
  `PXG56P`; *Structure-Preserving Transformations*, `ZU8GZV`; *Generative
  Codes*, `XW22YY`), Bin Jiang (*Wholeness as a Hierarchical Graph*, `BYG3BQ`),
  Helbing et al. (*Active Walker Model*, `B6P8L4`), Hague & Gilks (*Mountain
  Trail Formation and the Active Walker Model*, `GY93FG`), California State
  Parks (*Principles of Trail Layout and Design*, `LXV9AT`), Galin et al.
  (*Procedural Generation of Roads*, `XDEFZS`), Emilien et al. (*Procedural
  Generation of Villages*, `EARFEK`)

## Problem

Moppe's worlds have grown from 10 km to 40, 80, and 160 km per side, with
emergent multi-plate tectonics, 2D SIA glaciation, navigable rivers, and
streamed fine terrain and forests (`docs/large-world.md`).  The road and trail
layer, however, still belongs to the 10 km era:

1. **Two disconnected systems, narrow vocabulary.**
   `TrailNetwork` (`moppe/terrain/trail.{hh,cc}`) plans one 900 m leisure loop
   around the home base.  `RoadNetwork` (`moppe/terrain/roads.{hh,cc}`) adds
   only two `Road::Kind`s (`Road` and `Footpath`), with footnotes only as final
   climbs to `Sanctuary` peaks.  There is no distinction between a wide paved
   arterial highway, a rural gravel road, a forestry double-track, a maintained
   hiking/riding trail, and a faint ridge or shore path.

2. **Too few reasons to stop.**
   `plan_roads` knows only four place kinds (`Trailhead`, `Landing`,
   `LakeOutlet`, `Sanctuary`).  As Leopold Kohr argues in *The City as
   Convivial Centre*, traffic has no meaning without convivial nuclei that
   invite people to pause, gather, rest, or look.  A 160 km continent with
   nothing to arrive at except a handful of lake outlets and distant peaks
   produces long transit spokes rather than an inhabited landscape of villages,
   passes, beaches, waterfalls, meadows, gardens, fountains, campsites, and
   view-benches.

3. **Resolution and representation limits at 80–160 km.**
   - `roads.cc` caps its single global planning lattice at `2048^2` (39 m/node
     at 80 km, 78 m/node at 160 km).  At 78 m/node, passes, benches, and spurs
     disappear and `follow_contours`'s +/-60 m corridor is narrower than one
     lattice step.  Fine trails cannot be planned on a 78 m grid.
   - `RoadNetwork` stores flat polylines with no junction or edge-incidence
     graph, forcing `O(R^2)` proximity snapping (`shift_end`, `road_turnings`)
     and lattice-level all-pairs Dijkstra to estimate traffic.
   - `RoadSurface` and `terrain.lisp` encode a single global `RoadFormation`
     cross-section in one whole-world `2048^2` bucket buffer capped at 64
     segments per bucket, and `form_roads` still stamps `max(tread, 1.01 * dx)`
     (~40 m wide at 160 km) into the coarse heightmap.

4. **Scripted topology instead of structure-preserving unfolding.**
   `plan_roads` executes a rigid sequence (landing -> one torus loop -> outlet
   spurs -> sanctuary climbs -> 3 shortcut rounds).  Routes do not bend toward
   nearby scenic control points, junctions do not precipitate new convivial
   centers, and hierarchy does not emerge from flow and reinvestment.

## Guiding principles

Four ideas govern the redesign:

1. **Kohr's conviviality (pools, not just torrents).**
   A landscape's circulation is a *federation of centers* across scales:
   regional hubs absorb long-distance movement, excursion places draw day trips
   off the roads, and micro-stops (oriented benches, sheltered fire-ring
   campsites, springs, fountains, cairns) reward pausing along the way.

2. **Alexandrian unfolding (co-evolution of centers and ways).**
   Neither "places first, then static roads" nor "roads first, then scatter
   props."  Every step is a structure-preserving transformation that reads
   latent centers in the terrain *and* in the partial network, intensifies them
   with ways, notices the new centers created where ways meet or change mode
   (crossroads, passes, bridgeheads, trailheads), and unfolds the next finer
   scale without destroying what already holds.

3. **Living structure (heavy-tailed hierarchy & multi-mover pluralism).**
   Across both places and ways, there should be far more small things than
   large things (Bin Jiang): a few arterial highways, more country roads, many
   forest tracks, abundant maintained trails, and dense webs of faint spurs and
   desire paths.  Each mover class experiences the same mountain through its
   own grade cap, directional persistence (Hague & Gilks), width, and water
   crossing rule.

4. **Hydrological kinship and scale separation (`docs/large-world.md`, RFC-015).**
   Like rivers, circulation separates **global structure** (macro corridors,
   arterials, regional roads, long-distance trunk trails solved over the whole
   torus) from **regional/local structure** (watershed-scoped trail webs,
   viewpoint loops, and micro-stops solved at ~10–15 m resolution using global
   roads, trailheads, passes, and rivers as boundary conditions).  Like
   RFC-015, topology lives in an explicit graph (`RouteGraph`) with derived
   continuous alignments and analytic near-field surfaces.

## Proposal

### 1. Convivial place taxonomy (`PlaceKind`, `PlaceScale`)

Every place carries a physical position, elevation, scale tier (`Macro`,
`Meso`, `Micro`), an optional **facing direction** (`plan_direction_t`, e.g., a
bench oriented toward its strongest vista ray, or a shelter facing away from
prevailing wind toward a view), an **attraction weight**, a **regard** (viewshed
score), and a historical biography (`founded`, `abandoned`):

| Kind | Scale | Site-selection reading (from terrain + hydrology + ecology + network) | Typical access |
| --- | --- | --- | --- |
| `Harbor` (Landing) | Macro | Sheltered coastal bay/cove with gentle dry shore and low approach cost | Highway / CountryRoad |
| `Village` | Macro | Broad, dry, gentle valley floor near a major river confluence or fertile lowland basin | Highway / CountryRoad |
| `Crossroads` | Macro / Meso | *Emergent:* high-betweenness road junction or valley-pass hub precipitated during flow relaxation | Highway / CountryRoad |
| `LakeOutlet` | Meso | Dry gentle bank where a significant lake spills into its outlet stream | CountryRoad / ForestTrack |
| `Trailhead` | Meso | *Emergent modal seam:* where a vehicle road ends or skirts steep relief near a cluster of upland centers / trunk trails | CountryRoad -> Trail |
| `Sanctuary` | Meso | Intervisible prominent peak or valley-facing shoulder with high regard over low country (Peatfield 1983) | Trail / FaintPath |
| `Waterfall` | Meso | High-drop river nickpoint from `RiverNetwork::waterfalls` with a nearby dry viewing bank | ForestTrack / Trail |
| `Beach` | Meso | Low-slope shoreline along sea or large lake with open exposure and dry backshore | CountryRoad / ForestTrack / Trail |
| `Meadow` | Meso | Gentle, sunlit, dry-to-mesic clearing with low forest closure and pleasant local relief | ForestTrack / Trail |
| `Garden` | Meso / Micro | Sheltered fertile bench or spring-fed hollow near an active `Village`, `Harbor`, or `Crossroads` | CountryRoad / Trail / FaintPath |
| `Fountain` | Micro | Spring line, stream-fed plaza, or village/crossroads pause point where ways converge | Village / Crossroads / Trail |
| `Pass` | Meso | *Topographic control point:* low saddle on a ridge dividing two major watersheds | Highway / CountryRoad / Trail |
| `Campsite` | Micro | Flat, dry, wind-sheltered bench within easy reach of fresh water (stream/tarn) and off major roads; carries a lean-to shelter & fire ring | ForestTrack / Trail / FaintPath |
| `Summit` | Micro / Meso | High-prominence peak beyond the sanctuary set, commanding alpine panoramas | Trail / FaintPath |
| `ViewBench` | Micro | *Emergent along/beside ways:* gentle perch near a trail, ridge, or scenic road turnout with strong directional viewshed; `facing` points along its highest-regard vista ray | Trail / FaintPath / Road turnout |
| `Waypoint` | Micro | *Emergent:* trail junction, ridge saddle cairn, or ford marker where paths split | Trail / FaintPath |

Places retain `founded` and `abandoned` ages so the landscape keeps Moppe's
Nordic sense of time: ancient sanctuaries and overgrown hamlets coexist with
living harbors, busy trailheads, and fresh trailside benches.

### 2. Unified way tier ladder (`WayTier`)

Every edge in `RouteGraph` carries a `WayTier` defining both its **mover
physics** (during planning and refinement) and its **physical formation**
(during analytic surface evaluation, disturbance, and cartography):

| Tier | Half-width | Shoulder | Designed / Max grade | Persistence / Min turn R | Water crossings | Ground formation |
| --- | ---: | ---: | ---: | ---: | --- | --- |
| `Highway` | 4.2 m | 1.25 m | 3% / 6% | High / 35 m | Full bridges (`>= 50k m^2`), large culverts | Crowned asphalt, guardrails, wide clear verge |
| `CountryRoad` | 3.0 m | 0.75 m | 5% / 10% | Med-high / 16 m | Bridges (`>= 175k m^2`), culverts | Crowned gravel or secondary asphalt, turning pads |
| `ForestTrack` | 1.8 m | 0.45 m | 8% / 14% | Medium / 10 m | Timber bridge on rivers, shallow fords on brooks | Light double-track benching on steep slopes, wheel ruts |
| `Trail` | 0.85 m | 0.25 m | 10% / 18% | Moderate / 4 m | Footbridge on rivers, stepping stones on streams | Contour half/full bench only on steep sideslope (> 30%) with outslope |
| `FaintPath` | 0.45 m | 0.15 m | 15% / 35% | Low / 1.5 m | Natural ford / scramble | Unformed; vegetation & grass wear only |

Note on **directional persistence** (Hague & Gilks `GY93FG`): high persistence
yields broad valley curves; moderate persistence with a 10–18% grade limit on a
30–45% mountainside spontaneously generates clean, rhythmic **switchbacks**;
low persistence allows direct steep shortcuts and spur-hugging ridge paths.

### 3. Explicit `RouteGraph` domain model (aligned with RFC-015)

```cpp
struct RoutePlace { ... };  // PlaceId domain
struct RouteNode  { ... };  // NodeId domain (Place / Junction / Pass / Trailhead / Bridgehead)
struct RouteWay   { ... };  // WayId domain (from, to, tier, flux, age, abandoned, loop, alignment)

struct RouteGraph {
  std::vector<RoutePlace> places;
  std::vector<RouteNode>  nodes;
  std::vector<RouteWay>   ways;
  // Adjacency: node -> incident way indices (rebuilt/maintained explicitly).
  std::vector<std::vector<std::uint32_t>> incident;
  std::vector<std::pair<std::uint32_t, std::uint32_t>> sightlines;
};
```

Key invariants:
- Every `RouteWay` connects two explicit `NodeId`s (or wraps cleanly across the
  torus period back to the same `NodeId` for a periodic loop).
- Junctions are *topological*, never guessed by 70 m polyline snapping.
- Graph-level passes (gravity demand, Physarum/reinvestment conductance,
  betweenness centrality, detour-cycle detection, age/abandonment propagation,
  fingerpost arm enumeration, and turning-pad detection) run on `nodes` and
  `ways` in microseconds rather than re-running raster Dijkstra.

### 4. The Alexandrian unfolding algorithm (co-evolution of routing and centers)

The generator runs in **five alternating stages** where centers guide routes
and routes precipitate and intensify centers:

#### Stage A — Terrain & hydrology readings + watershed partition
Reuse `FloodField`, `LakeCensus`, `DrainageGraph`, `RiverNetwork` (including
waterfalls), moisture, and vegetation cover.  Compute a compact regional
**watershed / basin partition** (each dry cell mapped to its coastal/lake
basin) plus a fast **viewshed / regard** and **topographic prominence** scan.

#### Stage B — Macro nuclei, passes, and multi-corridor candidate graph
1. **Elect Macro Nuclei:** Harbors (best sheltered gentle bays spaced across
   the coast), Valley Villages (broad dry confluence/valley basins), primary
   Lake Outlets, primary Sanctuaries, and the starter Trailhead.
2. **Discover Topographic Passes:** Scan ridges separating neighboring major
   basins to find low dry saddles (`Pass` nodes) — the natural hinges of any
   mountain road or trunk trail network.
3. **Build the Candidate Corridor Graph:**
   - Connect each nucleus and pass to its $k$ nearest topological neighbors
     (Delaunay / Gabriel-like neighborhood on the torus, plus a periodic
     torus-wrapping cycle so the world has a true continental highway loop).
   - For each candidate pair, find least-cost terrain corridors using a
     **positive-control-point potential field**: latent meso centers (meadows,
     beaches, waterfalls, gentle valley benches) slightly *discount* nearby
     routing cost so corridors naturally bend to embrace good places instead of
     ignoring them, while mires, cliffs, and steep fall-line drainage penalize
     cost.
   - Where two corridors share a valley or pass, **merge shared lattice runs
     into explicit `Junction` nodes** so the candidate graph is a true planar /
     near-planar topological mesh with redundant alternative paths.

#### Stage C — Adaptive-conductance flow & Alexandrian center precipitation
Run $N$ coupled iterations (typically 8–12, taking milliseconds on the graph):
1. **Convivial Gravity Demand:** Compute trip flow between active places
   weighted by `attraction_a * attraction_b / (travel_cost + d0)^beta`,
   combining:
   - *Regional hub traffic* (Harbor <-> Village <-> Crossroads <-> LakeOutlet)
   - *Excursion traffic* (Hubs <-> Sanctuaries, Waterfalls, Beaches, Meadows)
2. **Conductance Update (Physarum / Levinson–Yerra):**
   - Each edge's conductance $D_e$ evolves toward its carried flux:
     $D_e \leftarrow (1 - \lambda) D_e + \lambda \cdot \Phi_e^\mu$
     (with $\mu \approx 1.15\text{--}1.3$ giving gentle trunk consolidation
     without collapsing every useful loop into a brittle tree).
   - Effective travel cost scales inversely with $D_e$, so busy corridors
     capture nearby traffic and crystallize into continuous **Highways** and
     **CountryRoads**, while weaker parallel links gracefully demote to
     **ForestTracks** or **Trails** (or prune when redundant and below the
     detour threshold).
3. **Alexandrian Precipitation Pass (between iterations):**
   - **Crossroads & Fountains:** High-degree / high-betweenness junctions with
     gentle dry ground precipitate a `Crossroads` nucleus (and nearby `Garden`
     / `Fountain`), raising local attraction so surrounding ways naturally
     re-center and minor loops anchor to them.
   - **Modal-seam Trailheads:** Where a `CountryRoad` or `ForestTrack` meets
     steep mountain flanks or a cluster of upland sanctuaries/waterfalls,
     precipitate a `Trailhead` node.
   - **Bridgeheads & Pass Stops:** Major river crossings and high passes record
     `Pass` / `Waypoint` nodes that later attract ridge trails and benches.

#### Stage D — Multi-tier mountain trail networks (Continental + Regional)
1. **Long-Distance Trunk Trails (`Trail`):**
   - Connect `Trailhead`s, `Pass`es, `Sanctuary` peaks, major `Waterfall`s, and
     high `Summit`s along ridge and valley corridors using a **mountain walker**
     cost functional combining:
     - Hague & Gilks **directional persistence** (heading-aware search on
       8/16 directions so steep ascents form clean switchback legs rather than
       jittering up the fall line),
     - California State Parks **Half-Rule & Water's Veto**: penalize segments
       whose longitudinal grade exceeds `0.5 * sideslope` or aligns closely
       with high-catchment downhill flow,
     - **Positive control-point grazing**: gentle pull toward nearby meadows,
       viewpoints, and tarns,
     - **Stigmergic tread discount**: sequential/iterated trail waves discount
       existing trail cells so separate excursions bundle onto shared trunk
       trails and fork cleanly at Y-junctions.
2. **Regional / Watershed Trail Webs (`ForestTrack`, `Trail`, `FaintPath`):**
   - Partition the world into local regions / watersheds (typically 8–16 km
     windows on 80–160 km worlds, sampled at ~10–20 m local resolution instead
     of the coarse global grid).
   - Within each region, elect the remaining **Meso & Micro Convivial Centers**:
     beaches, waterfalls, sunlit meadows, sheltered campsites (near fresh water
     and off roads), gardens near living villages, and secondary summits.
   - Grow **excursion loops and spurs** from regional road trailheads,
     villages, and trunk trails to those centers:
     - Gentle valley/forest approaches to beaches, meadows, and trailheads
       become `ForestTrack`s;
     - Contoured loop circuits and ridge traverses become `Trail`s;
     - Short spurs to campsites, fishing shores, summits, and occasional
       direct fall-line shortcuts beside switchbacks become `FaintPath`s.

#### Stage E — Micro-stops along the finished ways (Oriented Benches, Cairns, Gardens)
Walk the settled `RouteGraph`:
- **Oriented `ViewBench`es:** Along scenic trails, ridge crests, and quiet
  country-road bends, evaluate directional viewshed rays; where a gentle dry
  perch commands a strong vista (`regard` peak), place a `ViewBench` offset a
  few metres beside the tread with `facing` set to the peak vista ray (and a
  tiny `FaintPath` spur if offset).
- **Sheltered `Campsite`s:** Along long-distance `Trail`s and remote lakes /
  beaches (spaced at hiking-day intervals, ~3–6 km), choose flat, sheltered,
  dry benches within ~80 m of fresh water and link them by a short `FaintPath`.
- **`Garden`s & `Fountain`s:** Place a `Fountain` at active `Village` /
  `Crossroads` centers and a `Garden` in a sunlit sheltered pocket beside
  living settlements, joined by local footpaths.
- **`Waypoint` cairns:** Mark trail junctions, mountain passes, and major
  stream fords.

### 5. Scalability to 80 km and 160 km (and path to Stages 3 & 4)

1. **Multi-resolution planning:**
   - Global macro routing runs on a coarse lattice (`<= 1024^2`–`2048^2`) for
     inter-regional hubs and passes, refined along local corridors on full
     source resolution.
   - Regional trail webs run per-region in bounded local tiles (`<= 1024^2`
     each, ~10–15 m spacing), parallelized across regions or generated lazily
     per region on demand — so memory stays strictly $O(1)$ with world area.
2. **Streamed, tier-aware `RoadSurface` (Stage 3):**
   - Replace the monolithic whole-world `RoadSurface` buffer with a
     camera-centered streaming window (matching `FineTerrainCache` and
     `ForestPass`).
   - Encode per-segment `(half_width, shoulder, tier, bench_ratio)` in the
     segment buffer so `terrain.lisp` and physics evaluate highways, country
     roads, forest tracks, trails, and faint paths analytically at exact width,
     without 40 m coarse heightmap bulldozing on 160 km worlds.
3. **Lazy convivial place props (Stage 4):**
   - Stream benches (rotated to `place.facing`), wind-shelters + fire rings,
     fountains, gardens, cairns, and fingerposts per tile from `RouteGraph`,
     just like `ForestPass` and `BouldersPass`.

## Consequences & acceptance criteria

We evaluate generated networks using both **structural/living-structure metrics**
and **visual hillshade inspection** at 40, 80, and 160 km:

- **Heavy-tailed hierarchy (Bin Jiang):** length and segment counts strictly
  increase down the tier ladder (`Highway < CountryRoad < ForestTrack <= Trail`,
  with abundant `FaintPath` spurs), and place counts follow `Macro < Meso < Micro`.
- **Convivial richness (Kohr):** every macro/meso place is reachable; living
  villages and crossroads accrue nearby gardens/fountains and radiate local
  trail loops; trails link sequences of positive control points and carry
  oriented view-benches and spaced campsites.
- **Mountain & hydrological honesty:** highways hold <= 6% grade, country roads
  <= 10%, trails respect the half-rule and form genuine switchbacks on steep
  climbs instead of straight fall-line gashes.
- **Scalability:** full 80 km and 160 km network simulation (Stage 2 lab) runs
  in seconds on cached 4096^2 terrain with bounded memory and zero whole-world
  fine-grid allocations.
- **Compatibility:** legacy `<= 10 km` worlds and existing `RoadNetwork`
  consumers remain untouched until Stage 3 wires `RouteGraph` into runtime
  rendering and physics.

## Implementation staging

1. **Stage 1 (this RFC):** Specify `PlaceKind`, `WayTier`, `RouteGraph`, and
   the five-stage Alexandrian unfolding model.
2. **Stage 2 (Network Simulation Lab):** Implement `moppe/terrain/route_graph.{hh,cc}`
   and a fast headless lab tool (`route-lab` + `tools/route-lab`) that loads
   any cached 40/80/160 km Moppe land/world, runs the full Alexandrian
   convivial-center + adaptive-conductance + mountain-trail simulation, prints
   structural diagnostics, and renders high-resolution hillshade + color-coded
   multi-tier network & center maps (full continent + zoomed detail panels).
3. **Stage 3 (Streamed Tiered Surface):** Upgrade `RoadSurface`, `terrain.lisp`,
   `disturbance.cc`, and cartography (`map_vectors.cc`, `relief_map.cc`) to
   consume `RouteGraph` directly with per-tier analytic cross-sections and a
   camera-centered streaming window.
4. **Stage 4 (Convivial World Props):** Add procedural meshes/placements for
   oriented view-benches, campsites (lean-to shelter + fire ring), gardens,
   fountains, cairns, and trailhead boards.
