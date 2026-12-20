# Art-Direction Board: From Live Engine to Nordic Solarpunk *Bruk*

*A shared visual storyboard, lighting bible, and engine-gap map bridging Moppe's
actual Metal 4 / Vulkan / WebGPU renderer straight to our twelve north-star
plates — 2026-12-20.*

This board is the operational index for the full ideological constellation:
- [a-small-cosmos.md](a-small-cosmos.md) — Founding mythology, Wales-sized
  wrapped cosmos, timber-framing ontology, Townscaper + Pattern #119 arcades,
  Ten Vows.
- [solarpunk-bruk.md](solarpunk-bruk.md) — The Amalfi–Morrowind Compression
  Principle, six locked material strata (granite, heavy timber, 15 mm Baltic
  birch, forged iron, living mycelium, quiet solarpunk tech), five mythic
  settlement archetypes, and vertical-slice demo slate.
- [road-trip-cinema.md](road-trip-cinema.md) — Episodic spacetime centers,
  elastic Road-Trip Cinema ("beautiful, not realistic"), and the Living
  Affordance Atlas.
- [docs/signed-distance-fields.md](../docs/signed-distance-fields.md) —
  Alexandrian center discovery ($R - b$, $\pi(x)$), continuous path & oversight
  fields ($M(x), W(x)$), deep interlock, and Dual-Contoured cliffs/tunnels.
- [docs/atelier-timber.md](../docs/atelier-timber.md) — LUFT discrete-exterior
  carpentry engine (`0/1/2/3`-cells, chamfer profiles, `:CONTACT` seams) and
  standalone `moppe-timber` workbench.
- [imagery-brief.md](imagery-brief.md) — Full embedded gallery of all twelve
  north-star plates and material invariants.

---

## I. What Moppe's live renderer already nails

A live 90-shot tour (`screenshots/run-20261220-195723/`) confirms that Moppe's
engine is *already* delivering the first half of the Amalfi–Morrowind equation
(the vast, awe-inspiring wilds and intimate cozy interiors):

- **Golden-hour cinema light:** Low Nordic sun blazing through Scots pines onto
  wind-swept grass and specular asphalt already looks like a real indie road-trip
  film.
- **High-contrast seasonal wilds:** Mirror-reflection sapphire black ice with
  white pressure cracks, powder slopes with carved twin ski tracks and long blue
  shadows, active wildfires and haunting charred burn scars, river gravel fords.
- **Dollhouse interior cutaways:** The lakeside sauna roof already lifts cleanly
  to reveal a warm timber interior, stove, bathrobe, ladder, and blue-quilt
  sleeping loft while night passes outside over the lake.
- **Convivial joy & tactile UI:** Fukušima's murals and `PIRTS` DJ bus, Kalna's
  playhouse garden, fishing, pogo-sticking, and the clean circular radial action
  wheel (`Climb up`, `Cast here`) prove the world's soul is already awake.

---

## II. The six visual gaps to close (art-direction strike list)

To bridge from today's engine to the twelve north-star plates, every renderer,
terrain, and carpentry agent should lock onto these six high-leverage upgrades:

| # | Current engine tell | Locked north-star target | Primary owner |
|---|---|---|---|
| **1. Compression** | Settlements feel scattered or isolated on gentle slopes | **Amalfi–Morrowind 4–5 tier vertical compression** on steep headlands and gorges—stepped retaining walls, tight stair canyons, overhead timber galleries, Palumbo horizon releases | Second Author + `moppe-carpentry` |
| **2. Ground contact** | Flat pads, sharp green stream ribbons in snow, clean grass/boulder seams | **Deep interlock & toroidal SDF proximity AO**: corner boulders (*knutstenar*), ferns/thyme/moss laced into stone joints, wind-scoured snow collars, cobble/slush shore margins | SDF Terrain + Shaders (`terrain.lisp`, `boulders.lisp`) |
| **3. Material honesty** | Smooth rock noise and unchamfered box silhouettes | **Six locked material strata + universal chamfer**: fractured PBR granite, 4–6 mm chamfered tarred beams catching rim light, striped 15 mm Riga Ply edges, matte cream mycelium panels, matte slate-blue solar shingles | `moppe-carpentry` (LUFT bevels) + Material shaders |
| **4. Dusk lantern contrast** | Even exterior ambient without deep warm architectural shelter | **Cobalt-blue Baltic twilight vs. glowing honey-amber 15 mm birch arcades**, forge orange, CRT phosphor green, warm sauna steam, and wet flagstone reflections | Lighting / GI + Pattern #119 Arcades |
| **5. Travel & map** | Static corner minimap (`Following road`) + full manual commute | **Elastic Road-Trip Cinema (`Cruise 4×`) + Living Affordance Atlas**: frosted-parchment branching mind-map in native **Slug** vectors surfacing live field-computed opportunities (mushrooms, lit forges, ferries, shelters) | `Navigator` + `TripPlanner` + `CruiseCamera` |
| **6. Subterranean & cutaway depth** | Interiors limited to single-level huts on flat ground | **Carved cliff *pagrabi* & Sanatorium-over-Bunker cutaways**: rock-cut fungal cellars and subterranean concrete-and-birch situation rooms with backlit torus maps | Sparse Dual-Contouring + Cutaway interiors |

---

## III. Complete twelve-plate visual storyboard

Every plate in `ideas/` serves as a concrete lighting, composition, and
material benchmark for one specific slice of the game:

| Plate | File | Time & weather | What it art-directs |
|---|---|---|---|
| **01** | `cosmos-boatyard.jpg` | Bright summer day | Cove persistence ($R - b$), *knutstenar* boathouse linked by curving birch arcade to 15 mm Riga Ply skiff workshop |
| **02** | `cosmos-ferry-arcade.jpg` | Pouring rainy dusk | Pattern #119 dry arcade shelter, tarred post on shims, glowing glulam ribs, CRT cubby, fern-laced wet granite steps, manned cable ferry |
| **03** | `cosmos-bruk-smithy.jpg` | Golden autumn afternoon | Högbo Bruk *smedja* on river boulders beside stone millrace, glowing forge, Long John cargo bike + motocross bike, autumn trailhead |
| **04** | `cosmos-korsika-peninsula.jpg` | Crisp summer afternoon | Break-of-bulk peninsula: gravel cycleway crossing wooden railway planks to red cottage + 15 mm birch kiosk, trailer ramp, weathered *brygga*, 1904 launch |
| **05** | `cosmos-cliff-complex.jpg` | Crisp blue hour | Palumbo cliff terrace + thyme flagstones + glowing birch arcade + carved sandstone *pagrabi* cellars + Kuldīga waterfall & red-brick bridge |
| **06** | `cosmos-roadtrip-atlas.jpg` | Golden hour | Road-Trip Cinema convoy (`Cruise 4×`) + translucent frosted-parchment Living Affordance Atlas branching to ferries, mushrooms, smithy, Meridian arch |
| **07** | `cosmos-mushroom-pullover.jpg` | Late-afternoon dappled sun | Co-op *"Pull Over!"* moment: moped, Long John, and motocross off gravel road beside fallen mossy nurse log, golden chanterelles, unfolded paper map on boulder |
| **08** | `cosmos-solarpunk-cliff-village.jpg` | Low golden Baltic sun | **Master hero plate:** Amalfi–Morrowind 5-tier Nordic Solarpunk *Bruk* headland—birch arcades, slate solar shingles, micro-hydro, rooftop greenhouses, Fukušima murals, sauna pier, Palumbo crown |
| **09** | `cosmos-myco-cellar-workshop.jpg` | Warm sunlit doorway | **Material close-up:** Carved cliff *pagrabs* mushroom & cream mycelium-block farm meeting 15 mm Baltic birch CNC cassette carpentry bench + CRT hygrometer |
| **10** | `cosmos-sanatorium-bunker-cutaway.jpg` | Afternoon above / glow below | **Vertical world-layer proof:** Peaceful birch lodge & pool table above 9 m of granite roots & secret green-phosphor VT100 Torus Situation Room below |
| **11** | `cosmos-solarpunk-arcade-dusk.jpg` | Cobalt Baltic blue hour | **Eye-level immersion:** Steep mossy flagstone stair-canyon wrapped in glowing birch arcades, dry e-bike/moped charging rail, Fukušima mural, sky-bridge, opening onto twilight sauna harbor |
| **12** | `cosmos-havskrog-brukshotell.jpg` | Crisp Baltic golden hour | **Waterfront hospitality (*Furuviks Brygga × Högbo Bruk*):** Rhythmic Falu-red glazed boathouse gables + charcoal standing-seam wing, cantilevered pale-timber *brygga* over granite riprap, circular dry-stone court, steaming cedar hot tubs, glowing trestle greenhouse, Bessemer ironwork monument, Tentipi pine camp |

---

## IV. Reel & video production checklist (for `tools/record`)

When any agent produces a video demonstration (`tools/record`) to check
progress against this board, judge the output against five instant questions:

1. **Would you pause the road trip to walk inside?** (Does a curving arcade,
   glowing doorway, or mossy cellar pull the eye off the road?)
2. **Can you read the joinery and contact from three metres away?** (Boulders,
   shims, chamfered rims, striped birch ply, laced moss/ferns, deep AO.)
3. **Is there compression contrast?** (Vast lonely wilds → sudden dense layered
   human warmth → sudden Palumbo release back out to horizon/water.)
4. **Does the light tell an emotional story?** (Cold Nordic blue outside vs.
   warm honey birch, forge amber, sauna steam, and CRT green inside.)
5. **Does the film feel beautiful, not merely realistic?** (Pacing, calm framing,
   episodic beats, human warmth, and zero visual clutter.)
