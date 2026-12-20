# Atelier Timber: campaign charter

*A proposed campaign charter for a pure carpentry ontology library
(`moppe/carpentry/`), a standalone desktop & WebGPU Timber Frame Atelier
("Timber Frame Tycoon"), and site-grown architecture across Moppe and Dārzs —
2026-12-20.*

> **Status:** Campaign proposal (not yet implemented). Companion to
> [a-small-cosmos.md](../ideas/a-small-cosmos.md) and
> [signed-distance-fields.md](signed-distance-fields.md). Follows the Atelier
> line established by [atelier-earth.md](atelier-earth.md),
> [atelier-tree.md](atelier-tree.md), [flight-atelier.md](flight-atelier.md),
> and [Dārzs](garden.md).

---

## 1. The premise

Moppe already has two halves of a remarkable paradigm:

- **Walkable outside-to-inside spaces** (`garden/house.cc`,
  `moppe/game/sauna_room.cc`, `moppe/game/riga_play.cc`) where you step off a
  rainy road, open a hinged door, climb a loft ladder, run a hose, or sit
  inside a warm stove-lit room while the world stays alive outside the window.
- **Engine-backed standalone tools** (**Dārzs** in `garden/`, **Flight
  Atelier**) that reuse Moppe's NHAL renderer, terrain sampling, Slug
  typography, and `mp-units` simulation without polluting `MoppeGame`.

What is missing is **a real, procedural carpentry-level architecture engine**—so
buildings, jetties (*bryggor*), footbridges, ferryman sheds, saunas, workshops,
and curving Pattern #119 **arcades** are no longer static `.blend` boxes
inserted onto bulldozed flat pads, but **honest assemblies of boulders, sills,
bents, braces, chamfers, 15 mm Baltic birch cassettes, curved glulam ribs, and
log courses grown directly into their sites**.

This campaign builds that engine by developing **two things together**:

1. **`moppe-carpentry`** — a small, pure, zero-upward-dependency C++ library
   implementing a real domain ontology of timber framing, laminated mass
   timber, log construction (*knuttimring*), site footings, and walkable
   interiors.
2. **`moppe-timber` (Timber Frame Atelier / "Timber Frame Tycoon")** — a
   playful, standalone desktop + WebGPU sandbox (sibling to `moppe-garden`)
   where you design, stress-test, weather, cut-list, and walk inside timber
   complexes on real sloping terrain.

Every architectural grammar proven in the Atelier compiles directly into
**Moppe's Second Author** (villages, harbor arcades, coastal saunas, Viken
jetties, cable-ferry crossings, Palumbo cliffside terraces) and into
**Dārzs** (pergolas, sheds, greenhouses, outdoor kitchens, garden complexes).

---

## 2. Architectural lessons from Terrain Lab (what *not* to repeat)

In July 2026, Moppe built an ambitious in-game **Terrain Lab**
(`moppe/game/terrain_lab.{hh,cc}`), refined it around non-destructive viewing
(`73d3bd1b`) and observation (`09057c56`), and then deleted **6,077 lines across
71 files** (`db6bebbe`, `67432b96`). Before building a new interactive atelier,
we lock in the three lessons Terrain Lab paid for:

1. **Separate target over a pure library — never a mode inside `MoppeGame`.**
   Terrain Lab borrowed and mutated the live game world, forcing snapshot/restore
   ceremony, extra map-cache sections, duplicate hydrology state, and special
   renderer paths across `game.cc`, `generated_world.cc`, `terrain.cc`, and
   shader code. **Atelier Timber** follows **Dārzs** instead: a standalone
   target (`timber/`) consuming shared pure engine libraries. `MoppeGame` links
   `moppe-carpentry` as a plain library with **zero editor state, zero special
   cache sections, and zero runtime mode branches**.
2. **Direct carpentry types — never a generic runtime DAG/editor schema.**
   Terrain Lab forced a generic `TerrainProgram` / `TerrainEvaluator` /
   `ParameterDomain` reflection layer onto a fixed geology sequence
   (`67432b96`). `moppe-carpentry` will never build a generic node-graph
   property system. It defines concrete, typed C++ carpentry structures
   (`CornerBoulders`, `BentKind::KingPost`, `BentKind::QueenPost`,
   `ArcadeAisle`, `BirchCassette`, `GlulamRib`, `LogCourse`) and plain direct
   builder functions.
3. **Physical spectacles and embodied walkability over 40-slider inspectors.**
   Terrain Lab's best moments were spectacles with physical truth inside them
   ([terrain-lab-spectacles.md](../ideas/terrain-lab-spectacles.md))—dropping a
   raindrop on a ridge and watching where it goes—and its worst moments were
   parameter lists (`09057c56`). Atelier Timber is built around **tactile
   structural decisions and physical truth**: seat boulders on a real slope,
   flip King Post ↔ Queen Post ↔ Curved Birch Rib, turn on **Snow Load** or
   **Sideways Rain**, and press one key to walk inside the doorway.

---

## 3. Three storeys of the carpentry ontology

Following [atelier-tree.md](atelier-tree.md) and
[the-machine.md](../ideas/the-machine.md), every structure separates cleanly
into three storeys so topology, physical truth, and site embedding never tangle:

### Storey 1 — Structural topology (combinatorial, LUFT-inspired cell complex)

Borrowing directly from **LUFT** (`luv/luft/luft.lisp`, `wiki/luft-sites.org`)
and Moppe's own [atelier-earth.md](atelier-earth.md) /
[structure-of-space.md](../ideas/structure-of-space.md), a building complex is
modeled as an oriented **discrete exterior cell complex** where every rank
$k \in \{0, 1, 2, 3\}$ is a first-class addressable `site` with explicit
boundary ($\partial$) and coface relations:

- **3-cells (volumes / spatial niches):** Rooms (`SaunaHotRoom`, `Workshop`,
  `Loft`), class-2 **covered arcades**, dark boulder **crawlspaces**,
  **courtyard gardens**, solid **stone plinths**, and open air. Extending a
  complex (#95) is simply editing the immutable 3-chain of spaces.
- **2-cells (oriented boundary faces between two 3-cells):** Derived directly
  by $\partial$ (internal shared faces between like rooms cancel; boundaries
  between distinct 3-cells declare their own role!). `Indoor | Outdoor` becomes
  an exterior **15 mm Riga Ply cassette** or board wall; `Indoor | Arcade`
  becomes a sheltered doorway or warm glowing window; `Arcade | Outdoor` stays
  an open structural bay; `Floor | Crawlspace` carries joists; `Ceiling | Air`
  becomes a roof plane; `Plinth | Ground` triggers stone footing contact.
- **1-cells (edges where faces meet):** **The timber frame itself**—vertical
  1-cells are posts (*stolpar*, `AislePost`), horizontal floor 1-cells are
  sills (*syllar*) and girts, eave 1-cells are wall plates and tie beams, roof
  1-cells are rafters, purlins, and ridge beams. Structural loads flow along
  1-cells as signed **1-cochains**, and each 1-cell owns its own chamfer/bevel
  band width $m$ (exact integer/profile chamfering as in LUFT: $m = 0$ for a
  genuinely sharp edge, $m = 1$ for crisp architectural chamfers, larger
  profiles for dressed masonry or contact collars).
- **0-cells (vertices where edges meet):** **The joinery stars and footings**—
  resolved directly from each 0-cell's incident edge/cell star (just as LUFT
  resolves vertex stars into exact turn-don't-die junction tiles and `:CONTACT`
  material closures): mortise-and-tenon + knee-brace clusters at post-plate
  stars, birdsmouth/king-post/queen-post junctions at roof stars, and
  **corner boulders (*knutstenar*)** seated into the ground SDF wherever a
  lowest-story 0-cell meets the earth.

Because every piece belongs to a ranked `site` in an immutable chain:
- Adding a 3-cell of `Arcade` beside a `Workshop` automatically resolves the
  shared 2-cell into a sheltered threshold wall, opens the outer 2-cell into
  arcade bays, spawns the 1-cell aisle posts and curved birch ribs, and seats
  new 0-cell boulders downhill—*Townscaper*-style contextual emergence as pure
  homological algebra ($\partial^2 = 0$), with zero ad-hoc special cases.
- Seam-crossing contacts (stone meeting timber, plinth meeting soil, birch
  meeting zinc) are first-class `:CONTACT` resolutions owned by the incident
  1-cell and 0-cell sites.

### Storey 2 — Intrinsic materials, chamfers, and mechanics (`mp-units`)

All magnitudes stay typed in `mp-units` (`meters_t`, `kilograms_t`,
`pascals_t`, `radians_t`) right up to mesh/collider emission:

- **Real lumber & sheet stock:**
  - Heavy timber members (e.g. `150 × 150 mm` posts, `150 × 200 mm` sills and
    tie beams, `100 × 150 mm` rafters, `30 mm` drawbored oak/birch pegs),
    carrying species, grain direction, and weather state (fresh golden, tarred,
    silvered, damp mossy, decayed).
  - **15 mm Baltic birch plywood** (Latvijas Finieris Riga Ply convention from
    [boat.py](../tools/figure/boat.py)): real `2.5 m × 1.25 m` sheet module,
    striped multi-ply exposed edges, CNC slot-and-tab ribs, and deliberate
    `2.5 mm` router kerfs.
  - **Engineered mass timber:** curved laminated glulam ribs and solid CLT wall
    slabs (inspired by Finnish & Estonian coastal saunas).
  - **Nordic log courses (*knuttimring*):** scribed horizontal spruce/pine logs,
    notched corner projections, moss chinking, and explicit settling allowance
    above door/window bucks.
- **The chamfer as an explicit intrinsic quality:** Every timber edge, birch
  sheet arris, stair tread, and granite coping carries a typed `chamfer` width
  (`meters_t`). A `2–6 mm` chamfer catches crisp specular sun and dusk lantern
  light; `0 mm` is a meaningful declaration that an edge is genuinely sharp
  (sheared tin flashing, cleaved quartz, a fresh router kerf).
- **Real structural evaluation (the "Tycoon" mechanics):**
  - Tributary roof & floor areas accumulate down rafters → purlins → bents →
    posts → footings (just like `accumulate_along_tree` in
    [atelier-tree.md](atelier-tree.md)!).
  - Evaluates dead load, configurable **Nordic snow load** ($\text{kN/m}^2$),
    wind racking against knee braces, and span deflection—producing real
    utilization ratios (`proportion_t`) per member and real bills of materials
    / sheet cut-lists.

### Storey 3 — Site embedding, adaptation, and presentation (extrinsic)

Given any terrain/water/SDF query interface (`ground(xz)`, `water(xz)`,
`path_sdf(xz)`, `shore_sdf(xz)`, `boulder_sdf(xz)`):

- **Boulder & stone footing solver:** Never demands a bulldozed pancake. Places
  glacial corner boulders (*knutstenar*) seated into the slope under each
  bearing point, shims sill beams level with flat stones, or steps a dry-stone
  *stenmur* plinth down bedrock—preserving the real dark crawlspace underneath.
- **Site asymmetry & adaptation (solving the "Viken *brygga* test"):**
  - Individual pilings sound down to their exact lakebed elevation (or bear
    directly onto a half-submerged shoreline boulder).
  - Approach steps, threshold ramps, and dry-stone cribs adapt asymmetrically
    to the left and right bank slope.
  - Arcade bays curve or step along the shoreline or lane SDF; eaves drop
    driplines honestly onto the ground outside.
- **Maintenance & life-stage embedding ($M(x)$):** Driven by the world's
  interconnectedness / maintenance field $M(x)$:
  - *Under construction:* bare pegged timber bents raised on boulders against
    the sky.
  - *Tended / interconnected:* crisp chamfers, fresh tar, stacked spare lumber
    or firewood under the dry eave, lantern lit, maintenance shed beside a
    ferry or harbor quay.
  - *Remote / neglected:* frost-heaved sill tilt, silvered weathered grain,
    missing or cracked planks, thick moss creeping up the damp footing stones.
- **Unified engine outputs:** One compilation produces:
  1. Chamfered, grain-UV'd indexed meshes (with LOD tiers) shaded through
     `material-light`,
  2. Exact `mov::SolidBox` / triangle `Box3D` colliders (posts, beams, floors,
     stairs, hinged door leaves, boulders),
  3. Contact-SDF stamps (footing boulders, pilings, walls, dry-eave footprints)
     feeding [signed-distance-fields.md](signed-distance-fields.md)'s boundary
     field so grass, snow, water foam, and ambient occlusion interlock cleanly,
  4. Walkable `IndoorRoom` volumes, cutaway roofs, and interaction anchors
     (doors, benches, stoves, workbenches, loft ladders).

---

## 4. The construction grammars (phased catalog)

| Track | Construction method | Signature forms in Moppe & Dārzs |
| --- | --- | --- |
| **A. Timber Framing** | **King-post**, **Queen-post** (open habitable loft), **Scissor / Hammer-beam**, **Aisle / Arcade** (#119), **Lean-to** extensions | Cottages on *knutstenar*, harbor **Building Complexes** (#95) with continuous curving arcades, boat workshops, ferryman sheds, *Dārzs* pergolas & garden sheds |
| **B. Engineered Birch & Glulam** | **Curved glulam ribs**, **15 mm Riga Ply** sheet cassettes (`2.5 m` module, `2.5 mm` kerfs), **CNC waffle-sliced SDF shells**, **CLT slabs** | Aerodynamic coastal saunas, vaulted birch arcade ceilings, glider hangars, acoustic wind-shelters, Great Meridian arches, site-integrated craned pods & containers |
| **C. Log House (*Knuttimring*)** | Horizontal scribed logs, **saddle-notched** and **dovetail-notched** corners, moss chinking, settling slots over openings, purlin roofs | Backcountry *bastu* saunas, upland trailhead cabins, forest rangers' huts, old farmstead cores extended later with birch-ply wings |
| **D. Bridges, *Bryggor* & Ferries** | Asymmetric stone cribs, individually sounded pilings, cross-braced bents, chamfered deck planks, cable-guided wooden river ferries | Adapted Viken cove jetties (ranging from half-rotted remote planks to tended harbor quays), stream footbridges, manned Latvian-style cable ferries |
| **E. Walkable Interiors** | Framed doors & casement windows, stairs & loft ladders, sauna *lauteet* & stoves, birch pegboard workbenches, hanging twilight lamps | Full outside-to-inside play: step under a dry arcade, swing the door open, climb into a queen-post loft, look out the framed window at the real cove |

---

## 5. Inside the Atelier ("Timber Frame Tycoon")

The standalone **`moppe-timber`** app (native macOS/Linux + WebGPU browser
build, sharing the `garden/` host & UI shell architecture) keeps controls
minimal, playful, and physical:

1. **Pick a site:** Sloping granite headland, sheltered cove bank, birch
   meadow, cliffside Palumbo shoulder, or an imported **Dārzs** yard survey.
2. **Build by structural acts (not vertex editing):**
   - Place footprint & bay rhythm → corner boulders or stepped stone plinth
     seat automatically onto the terrain.
   - Cycle bent archetypes (**King Post**, **Queen Post**, **Scissor Hall**,
     **Curved Birch Rib**, **Log *Knuttimring***) and watch mortises, braces,
     pegs, and roof rafters re-join live.
   - Pull an **Arcade** along any public face; click a gable or side plate to
     **extend a wing** and grow a connected complex with a courtyard or
     overhead passage.
   - Click individual bays to toggle **open arcade**, **15 mm birch cassette**,
     **tarred boards**, **panoramic glass**, **hinged door**, or **loft
     window**.
3. **Physical spectacles (one-click overlays):**
   - **Snow & Wind Load:** Live member stress coloring (tension, compression,
     deflection) under configurable Nordic winter snowpack; watch knee braces
     and queen posts immediately relieve a sagging beam.
   - **Rain & Dry Shelter:** Live sideways rain particles showing exact roof
     runoff, eave drip-lines, and bone-dry arcade and crawlspace zones.
   - **Daylight & Dusk Glow:** Scrub sun angle to watch chamfered timber edges
     and honey-blonde birch vaults catch twilight lantern light.
   - **Age & Maintenance ($M$):** Scrub from *freshly raised bare frame* →
     *new finished complex* → *lived-in working yard* → *remote weathered ruin*.
   - **Cut List & Sheet Nesting:** Live timber tally and `2.5 m × 1.25 m`
     15 mm Riga Ply panel layout (printable like Dārzs's site plans).
4. **Walk it immediately:** Press one key to drop into third- or first-person
   on the wet ground outside, climb the granite steps, duck under your arcade,
   open the hinged door, climb into the queen-post loft, and judge the space
   with your own eyes.
5. **Portable export:** Save a compact JSON/value recipe of the carpentry
   activity journal—loadable straight into **Dārzs** or placed into a **Moppe**
   world.

---

## 6. Clean engine boundary (protecting Moppe and Dārzs)

Directly honoring the decoupling plan in
[2026-12-19-engine-audit-and-unfolding.md](2026-12-19-engine-audit-and-unfolding.md):

```text
moppe-spatial / moppe-units
         │
         ▼
  moppe-carpentry   (pure C++: ontology, footings, bents, joinery, chamfers,
         │           loads, log courses, mesh + Box3D + IndoorRoom builders)
    ┌────┴────────────┬─────────────────┐
    ▼                 ▼                 ▼
moppe-timber      moppe-garden        moppe
(Atelier app)       (Dārzs)        (main game)
```

- `moppe-carpentry` has **zero includes** from `moppe/game/`, `moppe/renderer/`,
  or `garden/`.
- It depends only on typed units, math/geometry (`Vec3`, `SiteFrame`),
  `mov::SolidBox` / collision primitives, and a minimal pure terrain-query
  interface.
- `moppe-timber` reuses the thin shared UI/site shell (`ActionWheel`,
  `IndoorRoom`, `Daylight`, `SiteFrame`) extracted for Dārzs—never linking
  `moppe/game/game.cc` or `MoppeGame`.

---

## 7. Staged campaign roadmap

Each slice is small, testable, and immediately visible:

| Stage | Deliverable | Proof / Acceptance |
| --- | --- | --- |
| **0. Pure core & chamfered beams** | `moppe/carpentry/` target with typed `TimberMember`, explicit `chamfer` (`meters_t`), `CornerBoulders` footing solver on a sloping heightfield, and chamfered-prism + peg mesh/collider emitter. | Unit tests for footing seating on slopes & member dimensions; deterministic still showing a heavy sill beam resting on glacial boulders with real crawlspace shadow. |
| **1. Timber bents & structural loads** | **King-post** and **Queen-post** bents, wall plates, purlins, birdsmouth rafters, knee braces, and `mp-units` snow/wind load accumulation along the structural tree. | Standalone `moppe-timber` binary opens on a sloping site; flipping King Post ↔ Queen Post re-solves joinery live; Snow Load overlay highlights under-braced spans accurately. |
| **2. 15 mm Baltic birch, glulam & arcades** | `2.5 m` Riga Ply cassette infill (with striped ply edges & `2.5 mm` kerfs), **Arcade** aisle extensions (#119), curved glulam ribs, and multi-wing **Building Complexes** (#95). | Rain spectacle proves bone-dry arcade walkways with crisp eave drip-lines; cut-list reports exact timber lengths and Riga Ply sheet counts. |
| **3. Walkable interiors & doors** | Hinged door leaves, framed windows, roof/ceiling cutaway, queen-post loft floors & ladders, and basic interior fittings (sauna benches, stove, birch workbench). | One keypress enters walk mode: walk off wet slope under arcade, swing door open, climb into loft, look through framed window at real horizon; `Box3D` matches every post and step. |
| **4. First live Moppe & Dārzs grafts** | Replace the Viken cove *brygga* (`shore_plan.hh`) and one village complex / ferryman shed in Moppe with `moppe-carpentry` assemblies; expose timber pergola/shed in Dārzs. | **Viken *Brygga* test:** jetty adapts asymmetrically to real bank boulders & lakebed depth; maintenance level $M(x)$ visibly shifts intact harbor pier vs. isolated leaning cove jetty. |
| **5. Log house (*knuttimring*) & craned prefabs** | Scribed horizontal log courses, dovetail/saddle corner notches, settling gaps, plus site-integration wrappers (shims, stairs, decks) for craned CLT sauna pods and steel containers. | Log sauna and craned CLT pod both seat honestly onto steep rocky headlands without flat bulldozed pancakes. |
| **6. WebGPU Atelier & portable recipes** | Emscripten/WebGPU build of `moppe-timber` (matching `make garden-web`), serializable carpentry journals exportable into Dārzs and Moppe. | Browser build runs smoothly; saved complex loads identically on desktop and web. |

---

## 8. The acceptance test

Open **`moppe-timber`** on a steep coastal granite headland in dusk rain. Drop
four corner boulders onto the rock, raise a three-bay **queen-post timber
frame**, pull a **curved 15 mm Baltic birch arcade** along the seaward flank,
and bolt a lean-to boat workshop onto the leeward gable. Toggle **Snow Load**
to check the knee braces, glance at the Riga Ply cut list, then press one key
to drop to boot height.

Walk up the hand-fitted granite threshold steps, step out of the rain under the
glowing honey-birch vault of your arcade, inspect the dark crawlspace and ferns
between the corner boulders, swing open the hinged workshop door, climb the
ladder into the queen-post loft, and look out the framed window at the wet cove
below. Then drop that exact same carpentry library into **Moppe**—with zero
editor bloat inside `MoppeGame`—and watch entire coastal complexes, manned
ferry crossings, and weathered remote jetties grow organically across the whole
Wales-sized cosmos.
