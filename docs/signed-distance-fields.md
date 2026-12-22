# Signed distance fields for a lived-in world

*A campaign brief: signed distance fields as the latent structure of space,
Alexander's theory of centers as its generative semantics, and solid earth,
tactile rock, seamless boundaries, and human habitation as its physical body —
2026-12-20.*

> **Note to sibling agents working in this tree (2026-12-20):** We're
> continuously evolving the philosophy and campaign brief in parallel while
> implementation is underway (`stone.lisp`, `shore_centers`, `shore_plan.hh`,
> etc.). Latest additions are in **Section 2** (Alexandrian centers, component
> trees, boundary projection $\pi(x)$, and the unfolding loop), **Section 2.7**
> (paths as a continuous spectrum of built SDF + municipal oversight $M(x)$ +
> emergent wear $W(x)$ rather than discrete `WayTier` classes, including small
> boat landings and braided footpaths), **Section 2.8** (living ecological
> succession: broken old trees opening canopy-gap centers, nurse-log habitats,
> clearings, meadows, and deflected paths), **Section 2.9** (deep interlock:
> lacing fingers by height/SDF competition instead of blurry crossfades, and
> ambient occlusion as its physical optical signature), and the updated
> **Pillar 4**. Take these into account however you wish—treat them as live
> thinking, not a block on whatever slice you're shipping right now.

---

## 1. The thesis and the intention

There is a deeper unity available here than a rendering technique:

> **Use signed distance fields as a representation of the latent structure of
> space, and use Christopher Alexander's theory of centers as a generative
> semantics for manipulating that structure.**

This is not a metaphor. It bridges the two halves of Moppe that have so far
lived in separate conversations:

1. **The mind of the Second Author** ([second-author.md](../ideas/second-author.md)):
   how a raw geological world acquires places, landings, paths, clearings,
   benches, shelters, and villages with unmistakable specificity and
   intentionality—places where you come around a bend on your bike and think,
   *of course there's a path down there; of course that's where you'd leave the
   canoe*.
2. **The body of the terrain renderer and physics**
   ([terrain.lisp](../moppe/renderer/shaders/world/terrain.lisp),
   [material_cache.hh](../moppe/renderer/world/material_cache.hh),
   [fine_terrain_cache.hh](../moppe/terrain/fine_terrain_cache.hh),
   [boulders.lisp](../moppe/renderer/shaders/world/boulders.lisp)): fixing the
   five concrete flaws that currently break the spell up close—pasted-on
   boundaries between trees/boulders/rocks/rivers/buildings and earth, flat
   blurry rock, stretched 2.5D cliff triangles, crude road earthworks, and the
   complete absence of tunnels, vaulted culverts, and enclosed niches.

Crucially, these two halves reinforce each other without locking each other
together. The generative center-discovery and unfolding passes can begin
immediately as world-generation steps baking into Moppe's *existing* terrain,
vegetation, and `RouteGraph`, while the boundary fields, tactile PBR rock, and
sparse Dual-Contoured 3D geometry bring the physical world up to meet them.

### What this is *not*

Before going further, it is worth naming the classic SDF failure mode so we
never walk into it:

- **Not blobby metaballs.** People associate SDFs with rubbery spheres and
  gooey smooth-min blends because that is how toy raymarchers model characters.
  An SDF is simply an implicit representation of any surface $f(p) = 0$ whose
  value is signed distance and whose gradient $\nabla f(p)$ is the outward
  normal. Cleaved granite planes, stratified limestone steps, Voronoi blocks,
  cylindrical tunnel bores, crisp road kerbs, dry-stone walls, **crisp
  chamfered joins** ($\min(a, b, (a + b - r)/\sqrt{2})$), and deliberate
  unchamfered sharp boolean cuts are all exact SDFs—with edges as beveled or as
  razor-sharp as their material meaning demands.
- **Not a weird screen-space overlay.** Bolting a separate low-resolution
  fragment raymarcher onto an existing raster renderer produces objects that
  disagree with depth, shadows, lighting, haze, and temporal upscaling. Every
  SDF system in this campaign obeys one rule: it either **(a) drives
  world-generation geometry and placement**, **(b) extracts real
  sharp-featured triangles** that render and collide through the exact same
  engine as everything else, or **(c) publishes a shared distance/relief field**
  sampled directly by Moppe's existing PBR, shadow, GI, water, snow, and grass
  shaders.

---

## 2. The mathematical core: latent space and centers

### 2.1 Alexander almost describes an SDF himself

In *Harmony-Seeking Computations*, Alexander gives the example of someone
building a circular bench around a willow tree. He argues—literally, not
metaphorically, calling it the mathematical kernel of his argument—that the
circular structure of the bench was *already present in the space surrounding
the tree* before anybody built anything.

Consider the signed distance field $d(x)$ of the tree trunk:

- $d = 0$ is the surface of the trunk.
- $d = 0.3\text{ m}$ is a possible inner edge of the bench.
- $d = 0.8\text{ m}$ is a possible outer edge.
- $0.3 < d < 0.8$ is the footprint of the bench itself.

Every symmetry of the original geometry is automatically inherited by its
distance field. The tree is already generating an infinite family of possible
benches. The surrounding centers—the path, the slope, the view, the other
trees—determine which of these possibilities should be actualized, where the
bench should have an opening, where it should widen, and where its symmetry
should yield to something more important.

That is a direct computational interpretation of **differentiation**.

### 2.2 Discovering centers that nobody put there

Take a procedurally generated Moppe landscape, extract the shoreline, and
compute its signed distance field $d(x)$: positive on water, negative on land.

Now progressively increase the radius $r$ of a disk allowed to move on the
water—inspecting the superlevel set $\{x : D(x) \ge r\}$ where $D = \max(0, d)$.
At small $r$ you can go almost everywhere. As $r$ grows, narrow passages pinch
shut. Eventually the interior of a **cove** disconnects from the open lake.

You have just discovered the cove as an entity. There was never a `Cove` object
in the world generator—only a coastline.

Every such discovered center is characterized by two exact quantities:

- $R$ — the radius of the largest disk that fits inside the center (its peak
  clearance).
- $b$ — the radius of the largest disk that can escape from its center into
  the larger parent region (the bottleneck / saddle clearance).

Their difference,

$$P = R - b,$$

measures the range of scales over which the cove exists as a distinct spatial
entity.

Run the exact same computation on the opposite sign of the SDF ($D = \max(0, -d)$),
and you discover **headlands, islands, peninsulas, promontories, and spits**.
Run it on a forest canopy mask, and you discover **clearings, glades, and
groves**. Run it on steepness or shelter, and you discover **benches, bowls,
and alcoves**.

This is well-founded mathematics: **component trees** (merge trees),
**persistent homology**, and **morphological reconstruction**—closely related
to room-discovery methods in robotics, and directly homologous to Moppe's own
[RFC-014 merge-tree hydrology](../plan/rfc-014-merge-tree-hydrology.md). The
same merge-tree machinery that discovers lakes, basins, and spill saddles from
elevation discovers spatial centers and bottleneck passages from signed
distance fields.

### 2.3 A center is itself a field (and the SDF decomposes into centers)

We can go further than naming a center's peak location and radius. Let $D$ be
the positive clearance field on whichever sign we are examining. Given a center
peaking at $p$ with escape bottleneck $b$, define the minimax path clearance
from $p$ to any point $x$:

$$B_p(x) = \max_{\gamma:\, p \leadsto x} \min_{y \in \gamma} D(y)$$

This is the largest disk that can travel continuously from $p$ to $x$. Now
define the center's **spatial field**:

$$C_p(x) = \max\bigl(0,\; B_p(x) - b\bigr)$$

$C_p(x)$ has an immediate, exact geometric meaning: it measures how many scales
of the geometry agree that $x$ belongs to this particular center. It fades
smoothly toward the periphery, conforms organically to irregular surroundings,
and depends on the global configuration of neighboring geometry.

Better still, because

$$D(x) = \int_0^\infty \mathbf{1}[D(x) \ge r]\,dr,$$

partitioning that integral across the connected components at each radius $r$
and grouping them into branches of the component tree yields an **exact
additive decomposition** of the original distance field into contributions from
individual centers (retaining all branches, including ancestors):

> **The distance field is literally a superposition of fields of centers.**

In the vocabulary of [ontology.md](ontology.md), this resolves Smith & Mark's
duality (*"simulate in fields, experience in objects"*) with mathematical
precision: a fiat object such as a cove, headland, or glade is neither an
arbitrary bounding box nor an ad-hoc tag—it is an exact component field whose
sum reconstructs the continuous geometry.

### 2.4 Deep interlock: two centers generating a third

Suppose we have discovered a cove and the rocky headland that partially
encloses it. Which parts of the shoreline are responsible for holding each of
those centers in being?

An SDF gives a canonical projection onto the $d = 0$ boundary. Away from the
medial axis, the nearest boundary footpoint is

$$\pi(x) = x - d(x)\,\nabla d(x)$$

(and on a discrete torus lattice, an exact Euclidean Distance Transform or Jump
Flooding pass computes both $d(x)$ and the exact closest boundary pixel
$\pi(x)$ directly, without finite-difference artifacts near singularities).

Project every sample of the cove's center field $C_{\text{cove}}(x)$ onto the
shoreline via $\pi$, accumulating support along the boundary. Do the same for
the headland's center field $C_{\text{headland}}(x)$. Smooth both accumulated
distributions along the shore.

Where **both distributions are simultaneously strong**, we have discovered a
stretch of shoreline that is structurally vital to *both* centers at once.
That overlap is a candidate for a **third center**:

- a natural landing,
- a sheltered pocket beach,
- a shelf of exposed granite where you leave your bicycle and launch a canoe.

Extending a headland illustrates why these quantities must be treated as
**structural diagnostics rather than a blind scalar score to maximize**: adding
rock to a weak headland can strengthen *both* the land center and the water
center simultaneously—up to a threshold. Push it past the minimum passage width
(say, a 3 m canoe entrance), and the cove snaps shut into a closed pond,
destroying the relationship altogether. The quantities tell us what a
transformation preserves, enhances, or destroys.

### 2.5 The generative unfolding loop

Alexander allows centers to overlap, nest, and exist disjointly, and requires
that each successful transformation strengthen the structure of some larger
whole. That yields a recursive world-generation loop:

```lisp
(loop
  (let* ((centers (discover-centers world))
         (latent  (discover-relations centers))
         (edits   (propose-differentiations latent)))
    (apply-edit world
      (choose-structure-preserving-edit
        world centers edits))))
```

Every one of Alexander's core properties receives a direct computational
interpretation inside this loop:

| Alexander's property | Computational interpretation |
| --- | --- |
| **Levels of scale** | Persistent components across distance thresholds ($R, b, P = R - b$) |
| **Strong centers** | Spatially coherent regions supported by surrounding geometry ($C_p(x)$) |
| **Boundaries** | Bands of the distance field ($d_0 < d < d_1$) that acquire internal structure |
| **Positive space** | Discovering centers on *both* signs of every signed distance field |
| **Deep interlock** | Shared boundary regions supporting multiple centers via $\pi(x)$ |
| **Local symmetries** | Symmetries automatically inherited by offset level sets |
| **Gradients** | Differentiation along distance-field normals $\nabla d$ |
| **Roughness** | Local deviations where a symmetry yields to accommodate other centers |
| **Echoes** | Reuse of the same geometric relationships across scales |
| **The void** | A valuable open center whose interior is deliberately protected |

The decisive move—straight out of Alexander's Brookings plan—is to define a
**latent center** by its capacity to improve the surrounding whole through a
small transformation. Computationally: propose small, reversible edits and
measure how the surrounding center fields respond before committing one.

And crucially, the loop runs **recursively across many coupled fields**:
shoreline distance, forest-edge distance, road distance, slope/cliff distance,
visibility, hiking cost, and exposure to prevailing wind. Centers from
different fields overlap freely: a single patch of ground can simultaneously
belong to a sheltered bay, a forest clearing, a valley route, and the visual
composition of a distant peak.

### 2.6 A concrete unfolding in Moppe

Imagine this nine-step sequence unfolding automatically from nothing but
geology and relationships:

1. Erosion creates a valley.
2. Water fills part of it, creating a lake.
3. The lake's distance field reveals a weak cove.
4. A small adjustment to a rocky headland strengthens both the cove and the
   headland while preserving open passage.
5. Boundary projection $\pi(x)$ of both center fields reveals a natural landing
   on their shared shore.
6. The landing and the existing road induce a path.
7. The path and the forest edge induce a clearing.
8. The clearing and a large boulder induce a sheltered place to sit.
9. That place and the view across the lake determine the orientation of a
   campfire.

Nobody placed a "CanoeLandingCamp" prefab. At every step, the existing geometry
contained the latent information that called the next center into being.

### 2.7 Paths as a continuum, not discrete classes

Civil engineering divides roads into discrete classes, and Moppe currently
follows suit with five fixed `WayTier` enums (`Highway`, `CountryRoad`,
`ForestTrack`, `Trail`, `FaintPath`) and explicit segment priority rules
([terrain.lisp](../moppe/renderer/shaders/world/terrain.lisp#L414-L437)).

A real lived-in countryside does not behave like an enum. The whole landscape
is crisscrossed with a **continuum of ways**:

- A paved road with ditches and culverts gives way to a municipal gravel road
  whose maintenance fades as you leave the village.
- The gravel narrows into a two-rut forestry track with a grassy crown down
  the middle, then into a dirt path with just enough municipal oversight to
  earn a bog plank (*spång*) or a cleared ditch.
- Off that dirt path branch countless unauthored footpaths, animal runs,
  shortcuts between bends, and faint approaches down to little rocks where
  someone docks a boat—braiding around wet hollows, narrowing over tree roots,
  vanishing across bare granite slabs where only worn lichen marks the line,
  and fanning out into trampled aprons at landings and viewpoints.

Treating paths as **coupled continuous fields** rather than rigid segment
classes makes all of this natural:

- **Built geometry SDF** $d_{\text{built}}(x)$ captures actual civil
  engineering where it exists (carriageways, kerbs, ditches, stone quays,
  boardwalks).
- **Oversight / maintenance intensity** $M(x) \in [0, 1]$ decays continuously
  with distance from settlements and trunk corridors—determining where verges
  are mown, where gravel is graded, where ditches are kept open, and where
  nature quietly reclaims the margin.
- **Emergent wear / passage flux** $W(x)$ and its local **corridor distance
  field** $d_{\text{path}}(x)$ let random footpaths arise, merge, reinforce
  themselves in the local terrain/wetness/boulder fields, braid around mud,
  and dissolve smoothly back into heather where traffic dissipates.

Junctions stop being special-case apron geometry: three desire paths meeting a
granite boat landing, or a mossy track joining a municipal gravel road, are
simply smooth compositions of distance and wear fields (`smin` + additive
flux). The worn apron at a dock, the splayed mouth of a trailhead, and the
narrowing of a lane over a rocky pinch all fall out of the fields themselves.

### 2.8 Living succession: broken trees, micro-habitats, clearings, and meadows

The exact same SDF-and-center calculus governs **ecological time**, not just
human engineering. The living middle between First Author geology and Second
Author habitation unfolds by the same rules:

- Imagine a **big old pine or spruce** snapped by wind or lightning. It is not
  a static prop dropped onto a coordinate—it is an event that rewrites several
  coupled fields at once:
  1. **A canopy-gap center** opens in the forest closure SDF, letting direct
     sun reach the forest floor.
  2. **The fallen trunk and upturned root plate** stamp a new local 3D SDF
     ($d_{\text{log}}$): a dark, sheltered class-2 niche beneath the log and
     root wall where moss, bracket fungi, ferns, and insects thrive, beside a
     shallow pit where rainwater collects into a miniature wetness center.
  3. **Succession differentiates the gap:** sunlit soil inside the canopy
     opening awakens wild raspberries, fireweed, birch saplings, and grasses—a
     small clearing that, if grazed or kept open by dry soil or foot traffic,
     matures into a **meadow** with its own center field $C_{\text{meadow}}(x)$
     and warm sunlit edge.
  4. **Paths respond immediately:** a footpath SDF meeting the fallen trunk
     curves cleanly around the root plate or wears a smooth step-over notch on
     the bark, leaving the old abandoned trace to regrow with moss.

Geology, deadwood habitats, clearings, meadows, wild footpaths, municipal
oversight, and civil engineering cease to be separate silos. Every one of them
is a **field perturbation that creates new latent centers**, which neighboring
systems read and differentiate around.

### 2.9 Deep interlock: laced fingers and ambient occlusion

Of all of Alexander's properties, **deep interlock** may be the single most
important for making a generated world look real rather than pasted together—and
it has both a **geometric** face and an **optical** face:

- **Geometric interlock ("laced fingers", never fuzzy crossfades):** You cannot
  simply alpha-blend a rock texture into a grass texture. A 50/50 crossfade
  produces a blurry grey-green soup that exists nowhere in nature. Real
  materials *lace their fingers together* by competing in height and signed
  distance:
  - Soil, moss, and grass roots settle into the concave joints, troughs, and
    fissures of granite while clean, hard rock ribs and rounded knobs jut
    sharply out through the turf.
  - Snow packs into ledges, couloirs, and leeward pockets while dark sheared
    cliff faces slice cleanly through.
  - Forest peninsulas push into meadows while sunlit grassy bays reach deep
    back between the trunks.
  - Flagstones, dry-stone walls, and road kerbs remain hard stone while grass,
    moss, and wild thyme lace tightly through the chinks between them.
  Computationally, wherever two substances or regions meet, the transition
  should be **SDF/height-competitive** (comparing $d_A$ or micro-height $h_A$
  against $d_B$ / $h_B$ with a tight contact margin, warped by fractures and
  micro-topography) rather than a wide smoothstep opacity blend.
- **Optical interlock (ambient occlusion):** Whenever two surfaces genuinely
  interlock—fingers of rock in turf, roots in humus, boulders in soil, stones
  in a wall—they form narrow concavities where hemisphere sky visibility
  collapses. Under true ray tracing, **ambient occlusion is not a trick at
  all**: it is simply the local minima of ambient light inside every
  interlocking crease. Distance-based occlusion (DFAO from the shared SDF, and
  crevice occlusion from rock fracture depth) is the exact geometric dual of
  that physics: it drops ambient light right where surfaces lace together,
  anchoring both sides of the boundary into one solid reality.

Deep interlock therefore echoes across every scale in this campaign—from
kilometre-scale coves and headlands projecting onto a shared shore, to
metre-scale boulders, roots, and flagstones seated in soil, down to
centimetre-scale moss lacing through granite fissures with dark ambient minima
inside every joint.

---

## 3. From latent centers to solid earth: why both authors need SDFs

Connecting this mathematical core back to Moppe's broader architecture
([second-author.md](../ideas/second-author.md),
[surrounded.md](../ideas/surrounded.md),
[tending-the-world.md](../ideas/tending-the-world.md),
[2026-12-09 placemaking note](../plan/2026-12-09-placemaking-and-nested-centers.md))
shows why SDFs unify both **placemaking** and **physical form**:

- **Breaking out of class-3 niches ([surrounded.md](../ideas/surrounded.md)):**
  A single-valued heightfield can only build class-3 niches (a floor beneath,
  open sky above). Real habitation and real geology depend on **class-1 and
  class-2 retainers** carved into solid earth: road tunnels bored through
  headlands, vaulted stone culverts where streams truly pass beneath
  embankments, overhanging cliff shelters, wave-cut sea caves, and Nordic
  hillside root cellars (*jordkällare*).
- **Non-destructive, structure-preserving edits ([by-derivation.md](../ideas/by-derivation.md)):**
  Heightfield stamping destroys the underlying slope. An SDF edit stack keeps
  the First Author's geology untouched underneath while layering Second Author
  carving, Dārzs garden earthworks, and live player tending as a reversible,
  serializable journal of typed SDF operations.
- **Mutual awareness at every boundary:** When natural solids (cliffs,
  boulders, tree trunks, shores) and human works (roads, *stenmurar*,
  foundations, bridges, jetties, flagstones, tracks) share one distance
  representation, nature reacts to human craft (moss in foundation creases,
  leeward snowdrifts against walls and cottages, dry strips under eaves, grass
  parting at flagstones, water foaming around bridge piers) and human craft
  seats itself cleanly into geology (foundations extending to bedrock, tunnel
  portals collaring the exact cliff contour).

---

## 4. The six pillars of the campaign

The work organizes into six interlocking pillars—starting with the generative
center engine (which needs no renderer rewrite) and the five physical/visual
pillars that eliminate Moppe's current terrain flaws.

### Pillar 1 — Latent center discovery & structure-preserving unfolding

**Goal:** Give the Second Author ([second-author.md](../ideas/second-author.md))
an inspectable, deterministic SDF center-discovery and unfolding engine.

- **Exact torus EDT + component tree:** Compute signed distance $d(x)$ and
  exact boundary footpoint $\pi(x)$ on any binary/graded field (shoreline,
  forest edge, road corridor, slope mask, wind shelter) on the periodic torus,
  then build the superlevel component tree on both signs (`+d` and `-d`) using
  the same merge-tree foundation as
  [RFC-014](../plan/rfc-014-merge-tree-hydrology.md).
- **Center fields & boundary interlock:** Extract persistent centers
  $(p, R, b, P = R - b)$, their spatial fields $C_p(x) = \max(0, B_p(x) - b)$,
  and pairwise shared-boundary projections $\pi_*(C_a) \cdot \pi_*(C_b)$ to
  discover landings, coves, headlands, clearings, spurs, and natural
  thresholds.
- **Reversible differentiation trials:** Implement small, reversible local
  proposals (strengthening a headland, clearing a pocket, placing a landing or
  bench arc in $d_0 < d < d_1$, orienting a hearth toward a viewshed) evaluated
  by how they enhance surrounding center fields without collapsing passages or
  destroying neighboring centers.
- **Lab overlays first:** Every derived field—$d(x)$, component tree
  persistence, $C_p(x)$, boundary projection density, and proposed edits—is a
  first-class value viewable as a toggleable overlay in the survey/lab view,
  one keypress from riding the bike there to judge it in person.
- **Immediate payoff:** Feeds directly into Moppe's *existing* `RouteGraph`,
  `ConvivialPlacesPlan`, forest clearings, boulders, and campsites without
  waiting on 3D SDF rendering.

---

### Pillar 2 — The shared boundary & proximity field (fixing the seams)

**Field note from [the ground across the road](temple-ground-study.md).**
At the saved eye in 006 a five-metre block missed the entire 24 m
contact window. Keep two resolutions of its local shape and let the
large blocks reach across the road. In 019 the missing information
was which shrubs survived planting. The GPU can publish each root as
it makes that choice. In 013 the field was innocent. The meadow and
the road disagreed about the height of the cut. Check the supporting
triangle before adjusting the gap.

**Goal:** End the "object poked into a plane" seam between trees, soil,
boulders, bedrock, rivers, shores, roads, and buildings.

**Core idea:** Maintain a camera-centered **toroidal proximity / SDF field**,
scrolling incrementally in whole texels just like
[material_cache.hh](../moppe/renderer/world/material_cache.hh).

- **Phase A (2D ground-contact SDF):** Nested camera-local rings (~40 m at
  ~8 cm/texel, ~160 m at ~32 cm/texel) stamped by compute passes with signed
  distances to nearby boulders (actual cleaved footprints), tree trunks and
  root flares, built foundations, *stenmurar*, bridge piers, jetties,
  flagstones, roads, and shorelines.
- **Phase B (3D local SDF clipmap):** A sparse scrolling 3D distance volume
  around the camera (native `texture_3d` in NHAL) combining terrain, carved 3D
  patches, boulders, trunks, bridges, and structures.

**What every pass reads from this one field:**

| Consumer | Effect driven by the shared SDF |
| --- | --- |
| **Terrain (`terrain.lisp`)** | Dark contact crevice AO under boulders, trunks, walls, and foundations; soil/moss/needle collars (0–40 cm); normal and material blending where boulders emerge from bedrock; snow drifts banking against obstacles and staying dry under eaves/overhangs. |
| **Boulders (`boulders.lisp`)** | Bedrock-to-boulder material welding; grounded moss and wet collars matching the exact soil and water boundary; unified `material-light` PBR shading. |
| **Trees (`forest.lisp`)** | Root-flare transition into earth mound and humus collar instead of a cylinder intersecting a flat plane. |
| **Water (`water.lisp`)** | Wrap-around foam collars, ripple damping, and wet-band darkening fitted tightly to stream boulders, banks, bridge piers, and harbor pilings. |
| **Grass & Shrubs (`grass.lisp`)** | Single-tap obstacle avoidance so blades bend away from rocks, trunks, flagstones, and tires and grow taller in the sheltered lee of stones and walls. |
| **Indirect Light (`indirect.lisp`, `gi.lisp`)** | Distance-Field Ambient Occlusion (DFAO) in 4–6 cone taps—world-space crevice darkening with zero screen-space halos—plus conservative sphere-traced secondary rays replacing the 9 blind fixed steps in `ground-crossing`. |

---

### Pillar 3 — Tactile rock: fractured SDF relief, self-shadowing, and real PBR

**Goal:** Eliminate blurry, paper-flat rock across cliffs, bedrock slabs, road
cuts, and boulders.

**Why rock reads flat today:**
1. `wall-rock-plane` ([terrain.lisp](../moppe/renderer/shaders/world/terrain.lisp#L2686-L2747))
   uses smooth scalar `value-noise` and soft `smooth-ridge` rather than
   fractured planar geometry.
2. `lambert-base` ([terrain.lisp](../moppe/renderer/shaders/world/terrain.lisp#L3333-L3337))
   damps normal-perturbation lighting contrast, `dry-rough-cliff` stays locked
   in `0.68–0.93`, and cliffs receive zero micro-self-shadowing.
3. Flat triangles with bump maps show zero parallax as you walk or ride past.
4. [boulders.lisp](../moppe/renderer/shaders/world/boulders.lisp#L604-L627)
   bypasses `material-light` with hand-rolled Blinn-Phong (`ndoth^54`), so
   boulders and bedrock look like different materials under the same sky.

**The upgrade:**
- **Fractured geological SDF basis:** Author rock surfaces from **angular
  distance-to-plane and 3D Voronoi block fields**—stepped bedding ledges for
  limestone escarpments, sheared foliated fracture planes and quartz veins for
  Nordic granite-gneiss, and sharp angular facets for blasted road cuts.
- **Close-range Parallax / SDF Relief Marching:** Within ~25–40 m of the camera
  (fading smoothly into analytic normals farther out), march 6–10 view steps
  through the 3D rock relief field plus 2–4 shadow steps toward the sun so
  recessed joints and stepped ledges carry real depth and crisp cast
  micro-shadows.
- **True PBR material contrast:** Unify boulders and cliffs onto
  `material-light` ([sky.lisp](../moppe/renderer/shaders/core/sky.lisp#L758-L817)),
  lift the artificial normal-contrast clamp on stone, and open up roughness
  from wet seep streaks (`0.12–0.25`) and sheared quartz cleavage
  (`0.38–0.55`) to weathered granite (`0.68–0.78`) and matte lichen/dust
  (`0.90–0.98`).
- **Sharp boulder forms:** Keep `boulders.lisp`'s 5-plane cleavage formula
  (already an implicit SDF) and upgrade close boulders to sharp-edged
  Dual-Contoured meshes or fragment-evaluated cleavage relief so rock edges
  stay crisp at boot height.

---

### Pillar 4 — Continuous path fields & crisp 2D surface SDFs in `MaterialCache`

**Goal:** Move paths from rigid discrete classes toward a continuous
civil-to-emergent spectrum, and give every painted, worn, and ecological
boundary on the ground the same resolution-independent sharpness that Slug
gives Moppe's typography.

- **Civil SDF + oversight + emergent wear:** Pair crisp baked 2D signed
  distances for engineered corridors ($d_{\text{built}}$: carriageways, kerbs,
  boat docks, flagstones, *Dārzs* beds) with a continuous municipal oversight
  field $M(x)$ and a self-reinforcing emergent passage/wear field $W(x)$ (for
  random footpaths, braided wet-ground detours, boat-landing aprons, and
  desire lines). Hardware bilinear filtering reconstructs sharp edges across
  cache rings, retiring the expensive per-pixel `road-search` fallback in
  `resolve-road`
  ([terrain.lisp](../moppe/renderer/shaders/world/terrain.lisp#L3605-L3648))
  while letting paths grade continuously from engineered asphalt to faint
  heather traces without hard tier seams or special-case junction hacks.
- **Ecological micro-habitat fields:** Stamp canopy gaps, nurse-log/root-plate
  habitats, clearing/meadow edges, and shore margins into the same 2D surface
  and proximity fields so moss, ferns, fireweed, grass height, and footpath
  detours all respond to fallen trees and sunlit clearings automatically.
- **Signed-profile dynamic wear & snow (`m_snow`):** Upgrade snow tracks and
  live player desire-path wear buffers from scalar depth to a signed profile
  (track distance + displaced rim height) so boot prints, ski grooves, and
  motorcycle ruts form crisp walls and raised berms instead of blurry troughs.

**Field note from Ways home.** At the outside of a bend, measure the
distance to the live edge again after the survey narrows with neglect.
That one reading now places the cut, the exposed roots, the ridge of
compacted gravel and the first standing grass. At hub height a change
in material must also survive a change of viewpoint. Integrate the
chip volumes, turn the sun across the bank, roll one loaded tyre over
it and compare the profile behind the wheel. See
[From survey to grit](trails.md#from-survey-to-grit). The visible track
is still a short memory. A durable desire line will also need rules
for recovery, drainage and who comes back to tend it.

---

### Pillar 5 — Hybrid 3D SDF terrain patches: cliffs, earthworks, and tunnels

**Goal:** Keep the vertex-pulled heightfield across the 95%+ of the torus where
rolling land belongs, and seamlessly switch to true 3D solid terrain wherever
geometry goes vertical, overhangs, or bores through the mountain.

Extend the camera-local tile streaming model in
[fine_terrain_cache.hh](../moppe/terrain/fine_terrain_cache.hh):

1. **Sparse tile activation:** A tile builds a local **3D SDF patch** only when
   it contains a cliff steeper than ~45°, a coastal sea-stack/notch, a Second
   Author carved feature (road rock-cut, retaining wall, vaulted culvert,
   mountain tunnel, quarry, stair flight, harbor quay, or hillside cellar), or
   a player / *Dārzs* 3D earthwork edit.
2. **Composable 3D field evaluation:**
   - **Base earth:** signed distance to the authoritative fine heightfield
     $d_{\text{ground}}(p)$.
   - **3D rock form:** stratified ledges, fractured buttresses, and wave-cut
     notches modulating steep faces into real overhangs and craggy silhouettes.
   - **Second Author CSG stack:**
     - *Road cuts & fills:* exact analytic cross-sections with blasted uphill
       rock benches, drainage ditches, and stone-faced downhill retaining walls.
     - *Tunnels & vaulted culverts:* boolean subtraction
       $\max(d, -d_{\text{bore}})$ along the route spline, lined with rock
       arches and portal wing-walls collared to the exact slope. Streams
       literally flow through embankments.
     - *Stairs, terraces & quays:* fall-line pedestrian stone staircases
       (`second-author.md`), village retaining walls, harbor stone quays, and
       hillside *jordkällare* niches.
   - **Material tagging:** Each SDF operator carries material identity (natural
     bedrock, blasted fresh gneiss, dressed masonry, packed earth, tunnel
     lining) so newly carved faces look genuinely cut rather than weathered.
3. **Sharp-feature surface extraction (Dual Contouring):**
   - Extract indexed triangle meshes with **Dual Contouring (QEF vertex
     placement)** so cliff strata, stair treads, retaining walls, and tunnel
     rims stay crisp and angular—never blobby.
   - Pin tile-border vertices exactly to the neighboring heightfield lattice so
     heightfield chunks and 3D SDF patches stitch with zero cracks.
   - Render through the standard scene pass (reversed-Z, shadow cascades,
     `material-light`, MetalFX motion vectors) and pass the exact extracted
     triangles to **Box3D** for 100% visual/physics parity.

---

### Pillar 6 — Live tending & shared Dārzs earthworks

**Goal:** Make riding, placemaking, and gardening manipulate the same living
earth non-destructively ([tending-the-world.md](../ideas/tending-the-world.md),
[garden-architecture.md](garden-architecture.md)).

- **Passive memory:** Sustained riding and walking writes 2D SDF wear stamps
  (compacted desire paths, braking ruts, takeoff/landing beta) that flatten
  grass, darken loam, and feed back into tire grip.
- **Active tending:** Digging a ditch, shaping a natural crest, laying a
  *stenmur*, building a willow-tree bench along $0.3 < d < 0.8$, or terracing a
  **Dārzs** garden bed appends a compact, reversible SDF stamp to the world's
  edit journal—shared cleanly between Moppe and Dārzs and serializable beside
  the seed.

---

## 5. Architectural guardrails

1. **One PBR and lighting contract.** Every surface—heightfield, Dual-Contoured
   tunnel wall, boulder, building—shades through `material-light`, the same
   shadow cascades, the same GI/bounce lighting, and the same atmospheric haze.
2. **One depth and temporal contract.** Dual-Contoured meshes emit ordinary
   reversed-Z depth and motion vectors; close-range rock relief marching keeps
   accurate `prev_clip - curr_clip` vectors so MetalFX stays sharp and
   ghost-free.
3. **Physics parity is non-negotiable.** Every navigable SDF edit (tunnel,
   overhang, rock cut, stair, boulder) feeds `Box3D` and `mov::Character` from
   the exact same authoritative surface.
4. **Keep the 10–80 km torus fast and light.** 3D SDF storage is strictly
   sparse and camera-local (toroidal clipmaps and flagged fine tiles),
   preserving [world-memory.md](world-memory.md).
5. **NHAL portability.** Metal 4, Vulkan, D3D12 (Xbox), and WebGPU all support
   compute shaders and native 3D textures (`texture_3d`). Extending
   `nhal::TextureDesc` cleanly—with 2D slice-atlas prototypes where helpful—keeps
   every platform on one renderer.
6. **Typed quantities and visible judgment.** Distances stay `meters_t`,
   persistence and center fields are inspectable values, and every field has a
   lab overlay so the Second Author's choices can be audited visually.

---

## 6. Staged campaign roadmap

Stages **0** (generative center lab) and **1–2** (rock PBR + boundary fields)
are independent and can run in parallel:

| Stage | Focus | Core deliverable | Immediate payoff |
| --- | --- | --- | --- |
| **0** | **SDF Center Lab & Unfolding Prototype** | Torus EDT + $\pi(x)$ footpoints + component tree on both signs of shoreline & forest SDFs; compute $(R, b, P)$, center fields $C_p(x)$, and boundary interlock projections; visualize overlays and run the cove → headland → landing → path → clearing → seat unfolding loop into existing Moppe placement. | Proves the Alexandrian generative engine immediately on real Moppe worlds with zero renderer rewrite. |
| **1** | **Tactile rock & PBR unification** | Fractured Voronoi/strata 3D rock field, close-range POM + sun self-shadowing on cliffs/outcrops, unlocked rock roughness/lighting contrast, and `boulders.lisp` migrated onto `material-light`. | Ends blurry, flat rock; cliffs and boulders read as one crisp, solid Nordic stone family. |
| **2** | **Toroidal boundary & proximity field** | Camera-local 2D ground-contact SDF stamping boulders, tree trunks/roots, foundations, walls, piers, and shores; sampled by terrain, grass, snow, and water. | Fixes the seams: contact AO, soil/moss/snow collars, boulder-aware river foam, and grass parting cleanly around obstacles. |
| **3** | **Crisp 2D surface fields & wear** | Road/trail/clearing/garden-bed signed distance lanes in `MaterialCache`; signed-profile `m_snow` and persistent desire-path wear stamps with displaced rims. | Razor-sharp road edges and markings across rings (retiring live `resolve-road` loops), crisp tracks and live riding memory. |
| **4** | **3D SDF clipmap & distance-field GI** | Add 3D texture support to NHAL; scrolling camera-local 3D SDF clipmap feeding DFAO, soft mid-range shadows, and exact sphere-traced bounce/reflection rays (`indirect.lisp`). | World-space soft occlusion under bridges, boulders, cottages, and overhangs; accurate secondary bounce without fixed-step tunneling. |
| **5** | **Sparse 3D SDF tiles & Dual Contouring** | Extend `FineTerrainCache` with sparse 3D SDF patches + QEF Dual Contouring + heightfield border stitching + `Box3D` mesh handoff. First targets: steep cliff overhangs and blasted road rock-cuts. | True 3D cliff silhouettes, overhangs, and sharp road cuts with exact physics parity and zero blobbiness. |
| **6** | **Tunnels, vaulted culverts & Second Author carving** | Boolean-bored tunnels, real flow-through road culverts, fall-line stone stairs, harbor quays, and hillside *jordkällare* integrated into `RouteGraph`, `SiteEarthworks`, and the Stage 0 unfolding loop. | Class-1/2 enclosed niches enter the world; infrastructure reads as real stone and earth engineering rather than draped strips. |
| **7** | **Non-destructive tending & Dārzs earthworks** | Serializable journal of SDF stamps (including offset-band constructions like the willow-tree bench) shared by Moppe and Dārzs. | Riding, designing, and tending manipulate the same living earth non-destructively. |

---

## 7. Open technical questions to settle with small prototypes

1. **Evaluating reversible edits quickly in Stage 0:** How fast can we run
   local incremental EDT + component-tree updates on a tile around a candidate
   edit (like extending a headland or clearing a glade) so the Brookings-plan
   unfolding loop can test dozens of small differentiations per site in
   milliseconds?
2. **Multi-field coupling rules:** When shoreline, forest, road, slope,
   visibility, and wind-exposure center fields overlap, what minimal set of
   interlock and constraint rules (such as the 3 m canoe passage floor) keeps
   differentiation rich and specific without overfitting to hand-authored
   recipes?
3. **CPU vs. GPU Dual Contouring (Stage 5):** Running QEF Dual Contouring on
   `FineTerrainCache`'s background CPU/Web Worker threads makes `Box3D`
   collision sharing and cross-platform determinism trivial; GPU compute enables
   instant interactive sculpting in Stage 7. A hybrid split—CPU for streamed
   world tiles, GPU for live tending—is the leading candidate.
4. **Heightfield-to-SDF border stitching:** Pinning Dual-Contoured tile
   boundaries to the exact heightfield lattice and matching normals so chunks
   and 3D patches meet without cracks or shading seams across LOD geomorphing.
5. **Relief-to-geometry handoff:** Calibrating how far Stage 1's close-range
   POM/SDF relief carries centimetre-to-decimetre stone depth before Stage 5's
   Dual-Contoured geometry takes over at metre scale.

---

## 8. The acceptance test

Combine `second-author.md`'s Palumbo test with the physical craft of the world:

You ride a country road in dusk rain out of a **blasted granite tunnel** bored
straight through a headland, feel the darkness open onto a **sheer wet cliff
face** with real stepped ledges and crystalline specular sheen, cross a
**vaulted stone culvert** where a mountain stream genuinely passes beneath the
embankment with foam wrapping tightly around every river boulder, and come
around a bend to glimpse a **little pocket bay** where a subtle rocky headland
shelters the water. A faint path drops off the road through a natural clearing
to a flat shelf of granite at the shore; beside a mossy boulder and a pine tree
sits a low bench and a stone fire ring angled cleanly toward the view across
the lake.

Nobody hand-placed a single piece of it—the relationships among the valley,
water, rock, trees, and road called each center into being—and when you
dismount and look down at your boots, there are **zero seams**: no object poked
through a carpet, no blurry flat rock, no rubbery overlay, just one continuous,
legible, inhabited world.
