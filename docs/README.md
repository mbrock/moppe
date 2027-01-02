# Documentation

- [Outings](outings/index.html) is the illustrated design journal for three
  small games that share the same country.
- `engine-atlas.md` — current engine map: domains, world/session/frame
  boundaries, presentation, and target dependencies.
- [Dārzs](garden.md) covers starting a garden, drawing the site, comparing
  layouts, walking the results and printing the plans.
- [Dārzs and the Moppe engine](garden-architecture.md) maps the shared
  systems, ownership of edits, benchmark results and remaining debt.
- `status.md` — current product, active consolidation, deliberate gaps, and
  verification entry points.
- `project.org` — archived project notebook and dated progress through
  2026-07-17; its old present-tense subsystem descriptions are historical.
- `generated-world.md` — completed-world construction, ownership, and
  activation lifetime.
- [Market day](market-day.md) follows the food from the pier and the
  garden. Take a ride, meet the keeper or wear a path between neighbours.
- [Across the lake](across-the-lake.md) follows a plank from the yard to a
  distant pier and describes the shoreline experiment behind the crossing.
- `game-state.md` — session checkpoint, frame reading, and replay boundary.
- `renderer-design.md` — Metal/backend implementation detail and retained
  port-design record.
- `surface-storage.md` — current surface bundles, typed readings, and renderer
  presentation bridge.
- `refactoring-seams.md` — characterization contracts for surface,
  replay, completed-world loading, and target ownership.
- `terrain-expressions.md` — direct terrain generation and analysis design.
- `signed-distance-fields.md` — campaign brief for SDFs as the latent structure
  of space (Alexandrian center discovery, component trees, boundary interlock,
  and unfolding) paired with shared boundary/proximity fields, tactile rock PBR
  and relief, crisp 2D surface fields, and sparse Dual-Contoured 3D cliffs,
  earthworks, and tunnels.
- `large-world.md` — roadmap and experiment plan for growing the world from
  10 km to ~40 km via coarse global geology, local tile refinement, and
  streaming.
- `sediment-transport.md` — conservative fluvial detachment, routing,
  deposition, and the remaining hillslope limitation.
- `trails.md` — leisure-circuit planning, grading, materials, and consumers.
- `units.md` — scientific quantities, unit conventions, and simulation scale.
- `ontology.md` — what kinds of things the game world contains: fields and
  fiat objects, substances and qualities, processes, populations, and what
  makes a representation faithful. A vocabulary, not a specification.
- `working-practices.md` — development and verification practices.
- `forest-lod.md` — camera tiers, streaming, stand rings and distant
  canopy, followed by the historical Metal renderer notes.
- `forest-density-and-aggregates.md` — design intent for dense stands, the
  aggregate far field, and the grass handoff.
- `foliage-voxel-lod.md` — 2026-12-09 design note on pop-free forest and
  foliage LOD using opaque 3D assemblies, terrain-sheared 4x4x4 SGGX voxel
  bricks, stand HLOD octaves, and mesh-shader vs. compute+indirect trade-offs.

The [planning directory](../planning/README.md) holds proposals and tracks
accepted work. [RFC-0007: Behavioral scenarios across the engine](../planning/rfcs/0007-behavioral-scenarios.md)
ranks where NXT rules decide what happens today and proposes the next
experiments. Work items record implementation status.
`behavioral-threads.md` surveys how those rules turned out in the code and
ranks where more of them would help. `behavioral-composition.md` argues
for writing more of the game as rules that request and forbid, with what
that costs, what NXT's scheduler lacks, and how a rule could be saved.

The Atelier charters (`atelier-earth.md`, `atelier-tree.md`, and the proposed
`atelier-timber.md`) describe the architectural line that the current engine
may adopt organ by organ. They are proposals and proofs, not a claim that Moppe
has already been rewritten. The [Flight Atelier](flight-atelier.md) exercises the same NXT frame
rules, walker and survey renderer in a small streaming heightfield demo.
See the [engine atlas](engine-atlas.md) for the playable game.

Long-range design writing lives in `../ideas/`.  Those documents explain
possible directions, but do not claim that their proposed systems exist.
