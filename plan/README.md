# Plan: RFCs for the landscape, the simulation, and the semantics

Design RFCs distilled from a full-codebase review and design
conversation (July 2026).  Each file states a problem, the current
situation with code references, a proposal, consequences, risks, and an
implementation sketch.  Most remain drafts; an RFC records an implementation
date when its acceptance path lands.  Current architecture stays documented in
`docs/`; speculative essays stay in `ideas/` -- this directory is the
bridge between them: concrete enough to start, honest about cost.

## Active campaign

[Ways home](ways-home.md) follows the ride from a household to the road
network and back, and the freedoms of the § wheel. Use its trips to
review changes to placement, roads, parking and travel.

## Landscape process (simulation)

- [RFC-001](done/rfc-001-uplift-stream-power.md) — Uplift fields + implicit
  stream power run to quasi-equilibrium: mountains as the residue of
  uplift under erosion. Implemented and selected for ordinary world
  generation on 2026-07-13.
- [RFC-002](done/rfc-002-hillslope-diffusion.md) — Hillslope diffusion (soil
  creep): smooth convex crests against sharp valley cuts.  Small,
  standalone, also RFC-001's D term.
- [RFC-003](done/rfc-003-sediment-ledger-rasters.md) — Keep the per-cell
  sediment ledger as eroded/deposited rasters; feed materials, detail,
  and Lab overlays.  Cheapest coherence win available.
- [RFC-004](done/rfc-004-erosion-performance.md) — Superseded when ordinary
  world generation moved to orogeny and the droplet model was retired.

## Geometry and shading (rendering)

- [RFC-005](done/rfc-005-fragment-rate-normals.md) — Fragment-rate normals
  for distant terrain: decouple lighting detail from geometric LOD.
  Highest look-per-effort in the renderer.
- [RFC-006](rfc-006-analytic-channels.md) — Continuous river alignments and
  cross-section ribbons, not raster carves. Implemented for rendering on
  2026-07-16; analytic collision beds remain future work.
- [RFC-007](done/rfc-007-waterline-conforming-geometry.md) — Extract the
  waterline curve and make water and terrain conform to it.  Kills the
  shoreline sawtooth class permanently.
- [RFC-008](rfc-008-geology-conditioned-tessellation.md) — Near-field
  tessellation displaced by the simulation's own history (ledger,
  flow direction, moisture), inside a bounded envelope.
- [RFC-009](rfc-009-relief-readings.md) — Cavity ambient occlusion and
  a fixed-azimuth horizon-angle map: soft exact terrain shadows at any
  sun height; candidate retirement of the 4096^2 shadow pass.
- [RFC-010](rfc-010-diagonal-bias.md) — Union-jack triangulation to
  remove the global diagonal grain from ridges and silhouettes.

## Semantic foundations

- [RFC-011](rfc-011-field-domain-remap.md) — Fields as functions over
  an explicit domain: `remap`/precomposition as the one warp operator,
  periodicity as a quotient domain, fBm as a derived combinator.
- [RFC-012](rfc-012-elevation-datums-normalization.md) — Elevation as a
  datum-anchored point with an explicit raster calibration.
- [RFC-013](rfc-013-discretization-reconstruction.md) — A
  discretization is a lattice *plus a reconstruction*: name the four
  existing continuizations and make their invariants explicit.
- [RFC-014](rfc-014-merge-tree-hydrology.md) — The merge tree of the
  heightfield as the one hydrological structure: floods, lakes, spills,
  and sea-level queries as views of a single precomputation.
- [RFC-015](rfc-015-graphs-as-domains.md) — Graphs as domains: typed
  maps between domains, receiver forests carrying their topological
  order, and discovered domains (bodies, reaches) as first-class
  index sets with bundles over them.
- [RFC-016](rfc-016-convivial-route-networks.md) — Convivial centers and
  multi-tier route networks: Kohr's federation of reasons to stop,
  Alexandrian co-evolution of centers and ways, adaptive-conductance road
  hierarchies, and mountain active-walker trail webs scaled to 80–160 km.
  Stages 1–4 landed on 2026-12-08; see
  [2026-12-09 placemaking & nested centers note](2026-12-09-placemaking-and-nested-centers.md)
  for Stage 5+ work and open backlog.

## Suggested sequencing

Compounding order, small-and-visible first:

1. **RFC-003 → RFC-005 → RFC-007**: three contained changes attacking
   three different visibility classes (material coherence, distant
   lighting, shorelines).
2. **RFC-001 + RFC-002**: the simulation rebuild that changes what the
   world *is*; RFC-014 supports it and independently unlocks the Lab's
   sea-level interactions.
3. **RFC-006 and RFC-008**: consume what 1-3 produce (ledger, waterline,
   equilibrium valleys).
4. **RFC-011/012/013** run in parallel as foundations: each is
   incremental, none blocks the visual track, and RFC-006 is the
   natural first client of RFC-013's vocabulary.

RFC-009 and RFC-010 are independent and can fill gaps between larger
efforts.
