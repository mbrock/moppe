# A Small Cosmos in Birch, Timber, and Stone

*A generative manifesto for Moppe: beyond the nature-reserve simulation — toward
a Wales-sized wrapped world of living complexes, timber-framing ontologies,
15 mm Baltic birch craft, Townscaper-like emergence, arcades, and architecture
as activity — 2026-12-20.*

---

## I. Refusing the nature-reserve simulation

There is a trap waiting at the end of every realistic landscape engine, and we
are already close enough to smell it: *the accurate simulation of Sweden.*

Make the spruce needles sharp enough, get the gravel windrows right, calibrate
the Baltic dusk light, line the highways with authentic *snökäppar* and
*ortnamnsskyltar*—and if you stop there, what you have built is not quite a
game and not quite a world. You have built a very handsome GIS postcard with a
moped attached. Once the novelty of "wow, that really looks like Dalarna" wears
off, the imagination hits a wall, because reality-as-museum leaves no room for
creative boldness, strangeness, or wonder.

Yet the antidote has been hiding in plain sight inside our own repository all
along:

- Look at **Krisjanis's skiff** ([tools/figure/boat.py](../tools/figure/boat.py)):
  a Vietnamese-inspired long-tail canal boat built from **9 mm and 15 mm
  Latvijas Finieris Riga Ply**, authored down to the 2.5 m sheet length,
  serpentine CNC puzzle joints, and the 2.5 mm router kerf left open as a dark
  structural line.
- Look at **Fukušima** ([docs/riga.md](../docs/riga.md),
  [moppe/game/riga_sites.cc](../moppe/game/riga_sites.cc)): a sprawling,
  slightly surreal Baltic riverside complex—a west-facing bathhouse and
  brickwork stove, a floating raft pier, a shipping container with a timber
  awning, a muralled boundary wall bending along the bank, a parked DJ bus, an
  outdoor furnace, a bar, a fire pit, and a lookout treehouse perched on
  stacked pallets.
- Look at **Kalna (K5) garden** ([tools/figure/riga_yard.py](../tools/figure/riga_yard.py),
  [garden/yard.cc](../garden/yard.cc)): a 20 ft container workshop with plywood
  shelves and hanging tools, a greenhouse tunnel, a red playhouse and sandbox,
  a working wash tub and 25 m hose, a fallen maple, and plum trees.
- Look at the rest of the game's unruly cast: a Motorcycle Association funding
  banked downhill runs, gliders, fire trucks, kayaks, a Space Shuttle parked
  out in the country, and the "magic mirror" launch in
  [second-author.md](second-author.md).

Taken together, these are not random props dropped into a Swedish national
park. They are **fragments of an unnamed civilization**—warm, handmade,
anachronistic, Baltic-Nordic-Celtic, technically literate, slightly eccentric,
and fiercely alive.

This manifesto is about naming that civilization, giving it an honest material
and structural language, and replacing the old habit of stamping static `.blend`
assets onto flattened ground with a **generative art of habitation**.

![Cove boatyard complex: older silvered timber boathouse on corner boulders linked by a curving birch arcade to a new 15 mm Baltic birch workshop](cosmos-boatyard.jpg)

---

## II. Founding mythology and the Wales-sized cosmos

At 160 km on a side (~25,600 km²), Moppe's flat periodic torus is roughly the
size of **Wales**. And unlike a 160 km square cut out of Sweden or Britain, it
has **no border, no off-map metropolis, no vast dark factories overseas, no
distant capital or sheriff-state beyond the fog**.

This torus *is* the entire Earth.

### 0. First Landing, the Association, and the living *bruk*

Human structure does not drop out of the sky; it unfolds in an honest causal
sequence:

1. **Geology & water** carve the valleys, waterfalls, coves, and boulders.
2. **Vegetation & animals** arrive first—ancient wind-thrown trees opening
   sunlit clearings and meadows, beaver channels, and **moose and deer wearing
   the first contour trails** along dry spurs and down to the water.
3. **First Landing (arrival by boat):** A small, warm, self-reliant Nordic-Baltic
   **Association**—leisure riders, boatbuilders, carpenters, blacksmiths,
   gardeners, and tinkerers (*föreningsliv* meets Moominvalley meets Ghibli)—
   touches shore at the finest sheltered harbor on the torus. They build a
   rough wooden pier, roll corner boulders under a boathouse, set up a
   water-powered sawmill and 15 mm birch press, and unload a handful of mopeds,
   tools, and radio terminals. (A quiet bit of gentle economic magic—a morning
   Supply Boat out of the mist, or the Association's own cooperative storehouse—
   supplies bolts, zinc sheets, coffee, and spark plugs without pretending we
   need to simulate global supply chains.)
4. **The outward unfolding & the living *bruk*:** Civilization radiates
   historically outward from **First Landing**—so maintenance $M(x)$, road
   quality, and architectural age naturally grade from warm, busy craft hubs
   out to lonely weathered coves near the **Antipode**. Its signature civic
   organ is the Swedish ***bruk*** (modeled directly on **Högbo Bruk**): a
   river-powered craft estate where a **live blacksmith (*smedja*)** forges
   iron gusset plates, hinges, custom **Long John cargo bikes**, and
   **motocross boosts** right beside timber mills, pottery/glass workshops,
   signed mountain-bike trails, kayak waterways, and warm lodges.
5. **Break-of-bulk settlements ([second-author.md](second-author.md)):** Every
   outpost condenses where movement modes fail to compose—where car + boat
   trailer meets a launch ramp, where a dedicated cycleway crosses a railway
   onto a lakeside peninsula, where a road pauses for a cable ferry, or where
   river navigation meets a broad waterfall.

![Rainy dusk ferry arcade: tarred timber post on shims and granite plinth, curved laminated birch ribs, glowing CRT terminal, parked blue moped, cable winch, and wooden cable ferry crossing the river](cosmos-ferry-arcade.jpg)

Take that founding mythology seriously, and an extraordinary culture precipitates
on its own:

### 1. A federation of singular places, not generic villages

A Wales-sized world does not have room for forty interchangeable procedural
"Village #12" squares. Every settlement has a job, a geological reason, and a
proper name you learn by heart:

- **The Plywood Press & Timber Port** at the mouth of the largest river, where
  spruce and birch logs raft down from the interior and leave as bundled 2.5 m
  sheets of Baltic birch and curved glulam ribs.
- **The Quarry-and-Tunnel Valley**, where granite escarpments are cut into
  stone steps, culverts, and headland road bores.
- **The Glider & Rocketry Cooperative** out on the broad glacial outwash plain,
  where thin-skinned plywood hangars shelter experimental aircraft and one
  implausible, lovingly maintained launch pad.
- **The High-Pass Weather & Wind-Harp Station**, humming softly on a windswept
  saddle above the treeline.
- **The Ferry Archipelago**, where coves, headlands, and narrow channels weave
  boats, wooden piers, and coastal arcades into one amphibious town.
- And scattered everywhere between them: tiny half-wild cottages on boulders,
  lakeside saunas, boat-building sheds, backyard gardens like Kalna, and
  improvised riverside haunts like Fukušima.

### 2. Torus consciousness

A civilization living on a 160 km wrapped world *knows* its geometry. You can
ride a moped around the entire planet in a single long summer day and arrive
home from the opposite horizon. A people like that would build quiet, slightly
obsessive civic monuments to their own topology:

- A surveyed **Great Meridian** running uninterrupted around the entire torus—a
  straight sightline cut through spruce ridges, marked every few kilometres by
  numbered granite-and-laminated-birch meridian arches, with a modest brass
  plaque and tea bench at the exact antipode of the oldest harbor.
- **Orientation cairns and acoustic beacons** on high shoulders that celebrate
  the fact that "far away" eventually curves back into "behind you."

### 3. Warm, handmade anachronism

Think of Simon Stålenhag's rural Nordic sci-fi—minus the corporate dystopia and
plus the warmth of Alvar Aalto, rural carpentry cooperatives, and Baltic DIY
culture. Because a small cosmos cannot afford planned obsolescence, eras never
replace each other cleanly; they **pile up and get repaired together**:

- A centuries-old heavy timber barn seated on glacial boulders with a freshly
  CNC-milled 15 mm Baltic birch workshop wing bolted straight onto its south
  gable.
- A split-rail *gärdesgård* fence running up to a moss-stained micro-hydro
  transformer plinth or a weathered galvanized weather-balloon gantry.
- A 1960s two-stroke moped parked beneath a curved glulam sauna canopy beside a
  laser-cut birch skiff and a hand-laid dry-stone culvert.

Nothing feels like theme-park fantasy, and nothing feels like bureaucratic
realism. Every oddity looks like a **specific local committee, carpenter,
boatbuilder, or amateur physicist built it here for a concrete reason** you can
half-deduce just by standing next to it.

### 4. Modern-world *Lord of the Rings*: thresholds, ferries, and the law of maintenance

At heart, this is a **fantasy world set in a modern world**—fantasy in
Tolkien's deepest sense of a self-contained secondary world with real
thresholds, ancient weathered remnants, sudden havens of warmth, and journeys
whose geography actually matters.

Think of the historic wooden river ferries of Latvia (like Līgatne on the
Gauja)—a timber deck guided by a steel cable across a dark current, big enough
for one car, two mopeds, and a handful of walkers, operated by a real ferryman
on posted daytime hours—and think of **Bucklebury Ferry across the Brandywine**
in *The Fellowship of the Ring*:

- A wide river is not trivially erased by a concrete highway overpass every two
  kilometres. Sometimes the road winds down through birch trees to a **manned
  cable ferry or hand-cranked drawbridge** whose operator keeps a warm timber
  and 15 mm birch shed right on the bank—with a smoking stove, spare coils of
  wire, tar buckets, a hanging lantern, and a painted timetable. Arrive after
  hours, and the raft is chained across the water: you wait for dawn, find a
  leaky skiff down the reeds, or take the long mountain detour through the pass.
- **The law of maintenance and interconnectedness:** Nothing stays crisp by
  magic. *Things are maintained to the exact degree that they are
  interconnected.*
  - A jetty tucked in an isolated cove far from any road (low graph centrality,
    low oversight field $M(x)$) is a lonely, half-forgotten thing—leaning on a
    frost-heaved piling, two silver-grey planks broken or missing, moss thick
    in the chamfered joints, sometimes unusable at high water.
  - A well-maintained pier, ferry crossing, tunnel, or harbor arcade never
    stands alone in empty wilderness: **it brings the visible architecture of
    its own care with it**—a maintenance shed, stacked replacement planks,
    coiled cable, tools, an access lane, a neighbor, a schedule, and a lamp
    kept lit in the rain.

That one law gives the entire 160 km cosmos instant mythic depth: living,
tended havens connected by real work and real people, fading outward into
weathered, half-reclaimed margins where you are genuinely out in the wild.

### 5. Machines, terminals, play, and quiet magic

Equally important is what kind of fantasy this is *not*. We do not want a
purist medieval nostalgia where engines, wires, and computers are exiled as
"immersion-breaking" and the only permitted wonder is ethereal spellcraft.

**Machines are part of reality.** Moppe already has a **Programming House**
with a coding workstation and radar console
([trailhead_base_render.cc](../moppe/game/trailhead_base_render.cc),
[camp_state.hh](../moppe/game/camp_state.hh)) born straight out of a child's
joyful demand, alongside fire trucks, mopeds, gliders, micro-hydro plumbing,
and a Space Shuttle. And in the real Baltic world, a quiet woodland sanatorium
with a pool table in the lobby can sit nine metres directly above a dead-signal
concrete command bunker full of **VT100 terminals, giant wall-mounted territory
maps, clicking radio racks, and Raspberry Pi displays wired up with remote
controls and sound effects** by a friend who works down there as the IT guy.

That is the true temperament of this world—**Ghibli meets Stålenhag meets
Baltic DIY**:

- **Tinkering machinery belongs beside timber and stone.** Glowing
  green-phosphor programming terminals, radar consoles, cable-ferry winches,
  woodworking benches, weather telemetry, radio masts, and wood-fired sauna
  stoves all share the same dusk rain and warm amber light.
- **Quiet magic still has a seat at the table.** A world grounded in real
  geology, real carpentry, and real machines can *afford* an occasional
  inexplicable miracle—a magic mirror on a high committing face, a wind-harp
  tower singing on the Great Meridian, a door under a quiet lodge leading down
  into an impossible situation room mapping the entire wrapped torus—precisely
  because the everyday fabric around it is so solid and honest.
- **Real places as field studies, never museum cages.** Obsessively studying
  real places like Fukušima, Kalna (K5), Līgatne, Kuldīga, and Palumbo is how
  we learn the living grammar of human patterns—how a container awning meets a
  sauna, how a cellar door seats into sandstone, how a workshop shelf holds
  paint cans—so the game can recombine them into locally adapted, emergent
  places that belong solely to this cosmos.

---

## III. A bold material culture: granite, heavy timber, glulam, and 15 mm Baltic birch

Architecture becomes unforgettable when it commits to a real, legible material
system—materials whose physics and joinery dictate their form. Our civilization
builds from four interlocking strata:

1. **Glacial stone and blasted bedrock (the anchor).**
   Rough fieldstone *knutstenar* (corner boulders), dry-stone *stenmurar*,
   granite quay blocks, and quarried steps. Stone is what negotiates directly
   with the wet, sloping, frost-heaving earth.
2. **Traditional Nordic & American timber framing (the bones).**
   Heavy squared spruce, pine, and oak—tarred dark brown-black where exposed to
   salt spray and rain, or weathered silver-grey on dry walls. Honest post-and-beam
   bents, diagonal knee braces, tie beams, collar ties, birdsmouth rafters,
   drawbored wooden pegs, and galvanized steel tie-plates where heavy spans
   demand them.
3. **Engineered mass timber: Glulam, CLT, and 15 mm Baltic birch plywood (the
   signature).**
   Drawing straight from the contemporary Finnish and Estonian mass-timber
   frontier—Atelier Sotamaa's aerodynamic milled-CLT *Kivi Sauna*, Avanto's
   sculptural wooden cloak at *Löyly*, Iglucraft's curved steam-rolling arches,
   Norkke's raw exposed CLT slabs, Arcwood's CNC glulam spans—and marrying it
   to `boat.py`'s **Latvijas Finieris Riga Ply** craft:
   - **15 mm Baltic birch plywood** as a first-class architectural skin and
     structural rib material: pale honey-blonde faces, unmistakable striped
     multi-ply edges, honest 2.5 m × 1.25 m sheet seams, interlocking CNC
     tab-and-slot ribs, serpentine puzzle joints, and open 2.5 mm router kerfs.
   - **Curved laminated ribs & waffle shells**—literally physical contour
     slices of signed distance fields bolted together over stone pins—forming
     aerodynamic coastal saunas, vaulted boat sheds, acoustic wind shelters,
     glider hangars, and glowing warm interior arcade ceilings.
4. **Weather armor and light.**
   Corrugated galvanized zinc, folded standing-seam metal roofs, tarred pine
   shingles, cast-iron hardware, and tall timber-mullioned or panoramic panes
   of glass that turn pale birch interiors into warm amber lanterns against the
   cold blue Baltic dusk.

Walk up to a building in this world and you should never see a generic textured
box. You should see **the granite boulder under the sill, the pegged tenon in
the post, the striped 15 mm edge of the birch cassette, the galvanized bolt
head, and the folded zinc flashing shedding rain off the eave**.

### The ontology and ethics of the chamfer

Standing quietly above all four materials is one fundamental element of the
ontology of existence: **the chamfer**.

A mathematical 90° edge almost never exists in physical craft—and when it does,
it splinters, chips, sheds light badly, and cuts the hand that touches it. Drawing
a plane cleanly down the arris of a heavy timber post, breaking the 45° bevel on
a 15 mm Baltic birch edge so two crisp stripes of ply catch the sun, dressing
the top edge of a granite quay coping stone or stair tread—a chamfer is an
**act of care**. Optically, it is also what turns dead computer-graphics boxes
into real solid matter: a zero-width 90° corner can never catch a specular rim,
whereas a 2–6 mm chamfer catches a luminous thread of twilight lantern glow or
low Baltic sun along every post, beam, bench, and stone.

And there is a deeper ontological consequence—the same principle proven in the
**Luv** chamfering voxel paradigm:

> **In a world where crafted, weathered, and touched edges are chamfered, the
> *absence* of a chamfer becomes a legitimate, meaningful element—it means:
> *this is a sharp edge*.**

When every box in a game is an unchamfered 90° primitive by laziness, sharpness
means nothing because everything is sharp by default. Once chamfering is the
native grain of timber framing, stonework, plywood joinery, and SDF booleans,
an unchamfered edge immediately announces itself: *freshly cleaved quartz,
blasted quarry granite, sheared galvanized sheet metal, an open 2.5 mm router
kerf, a knife blade*. Chamfering restores meaning to sharpness.

---

## IV. Reality does not insert a Blender file

Look honestly at what our own [riga_sites.cc](../moppe/game/riga_sites.cc) has
to endure to place Fukušima on a generated map:

- Because Fukušima arrived as a surveyed kit of static meshes
  (`models/riga.blend`), the planner has to scour 80 km of riverbanks for a
  stretch that tolerates its fixed footprint, bulldoze **six separate flat
  `SiteEarthworks` pads**, run a `walk_cost` check specifically worrying that
  *"two individually flat pads on a hillside can leave a steep lip where their
  batters meet, or bury a wall at one end and hang in the air at the other"*,
  and bend the whole place around a single hard-coded hinge (`Basis::bend`).

Real Fukušima did not fall from orbit onto six graded rectangles. It **accreted
on that bank**, one practical human decision at a time.

And notice the subtle truth here—reality actually has **two** legitimate modes
of building, and honoring the difference between them makes *both* look real:

### 1. Prefabs and transportable artifacts (honest, and site-integrated)

Prefabs *do* exist in reality, and they are wonderful when they behave like
prefabs: a CNC-cut Riga Ply skiff, a 20 ft steel freight container (like
Kalna's workshop), a factory-built Estonian CLT sauna pod craned onto a rocky
point, a flat-pack birch trail kiosk, a parked bus, a moped.

What makes a real prefab look *real*—instead of like an asset pasted into a
level—is what happens **the afternoon after the crane leaves**:
- Someone levels the downhill corners on stacked granite slabs or steel screw
  piles.
- Someone nails together a **site-carpentered timber stair and narrow deck**
  connecting the factory door sill down to the exact contour of the gravel
  path.
- Someone tucks birch firewood under the dry overhang, sets a rain barrel under
  the downspout, lays a duckboard plank over the soggy hollow, and lets grass
  and moss lace tightly around the foundation stones.

### 2. Site-grown architecture (never an archive file)

A cottage, a barn, a harbor arcade, a boat workshop, a dry-stone wall, a
village, or a town does **not** come from an asset archive. It is grown
directly in conversation with its ground:

- Its stone footing steps down the bedrock contour—half-buried uphill into a
  cool stone cellar wall, opening downhill into a tall timber boatshed or
  covered walkway.
- Its bays, eaves, and walls curve or step to match the cove, the lane, the
  neighbor's gable, the prevailing gale, and the afternoon sun.
- Its windows belong to real interior rooms looking out at the actual view
  outside.

Even a prefab suddenly looks *delightfully, honestly prefab* the moment
everything built around it clearly grew out of the earth it stands on.

---

## V. Architecture as activity — and timber framing as an ontology

One of the most moving sights in rural Sweden or Finland is an old timber
farmhouse standing on **random glacial boulders** (*knutstenar*). You can read
the builder's exact thought process two hundred years later: *"There are big
boulders right here. Dig a shallow seat for each one, roll them under the
corners, shim the tops level with flat stone, drop the heavy sill beams
straight across them, and build the house."*

Nobody flattened the meadow into a tabletop. Between the boulders remains a
dark, cool crawlspace where ferns, grass, and shadow lace cleanly underneath
the timber sills.

That is the leap we need in Moppe: **model architecture not as a static mesh,
but as an activity—a sequence of real carpentry and masonry acts operating on
the site.**

In the ontological vocabulary of [docs/ontology.md](../docs/ontology.md) and
[ideas/the-machine.md](the-machine.md), a building is a **continuant produced
by a process**, just as a valley is produced by erosion and a path is produced
by walking. And **timber framing** already hands us one of the oldest, clearest,
most rigorous domain ontologies in human history:

### The carpentry ontology

Every structural member has a proper kind, physical dimensions (`meters_t`),
timber species and finish, grain direction, structural role, and joinery
attachment:

- **Footing & earth contact:** `CornerBoulder` (*knutsten*), `DryStonePlinth`
  (*stenmur*), `GraniteStep`, `PierPost`, `ShimStone`, `DrainageApron`.
- **Primary transverse bents:** `SillBeam` (*syll*), `Post` (*stolpe*),
  `TieBeam` (*bindbjälke*), `KneeBrace` (*snedsträva*), `PrincipalRafter`
  (*högben*), `CollarTie` (*hanbjälke*), `KingPost` / `QueenPost`.
- **Longitudinal ties:** `WallPlate` (*hammarband*), `Girt` (*regel*),
  `Purlin` (*ås*), `RidgeBeam` (*nockås*), `WindBrace`.
- **Arcade & engineered extensions:** `AislePost`, `ArcadePlate`,
  `CurvedGlulamRib`, `WaffleBirchArch`, `CantileverBracket`.
- **Sheet & envelope infill:** `BirchPlyCassette` (15 mm Riga Ply on the 2.5 m
  module with honest 2.5 mm router kerfs), `CltWallSlab`, `VerticalBoardSiding`,
  `GlazedMullionFrame`, `StandingSeamRoof`, `TimberShingleShell`.
- **Joinery (local geometric interlock):** `MortiseTenon` (with drawbored
  protruding pegs), `Birdsmouth`, `HalfLap`, `DovetailTie`, `ScarfJoint`,
  `CncPuzzleJoint`, `BoltPlate`.

### Construction as an extendable journal

Build a structure by running a sequence of site-responsive acts:

```text
scout_site(sdf_fields)
  -> seat_boulders_or_plinth(ground_sdf, load_points)
  -> lay_sills(stones)
  -> raise_bents(sills, span, pitch, snow_load)
  -> tie_longitudinal(bents)
  -> open_or_extend_arcade(facing_path_or_shore)
  -> infill_bays(sun, wind, program)
  -> roof_and_flash(prevailing_rain)
  -> build_threshold_and_steps(door, path_sdf)
  -> accrete_next_wing(existing_wall_plate, new_program)
```

Look at what falls out **for free** the moment you model buildings as this
extendable activity:

1. **Organic growth over time:** To add a boat workshop, a woodshed, a covered
   walkway, or a birch-vaulted sauna to an old cottage, you literally **extend
   the same activity**—roll three more boulders out downhill, lay a sill beam
   into the existing corner, tie a lean-to or curved laminated-birch roof into
   the old wall plate, and keep going. You can read decades of human history in
   the joints.
2. **Every stage of life exists natively:** A village can contain a freshly
   raised **open timber frame** standing bare and golden against the sky—just
   pegged bents and braces waiting for its 15 mm birch cassettes—alongside a
   finished tarred-and-birch boathouse and an ancient silvered barn whose
   siding has partly weathered away to reveal the honest mortise-and-tenon frame
   underneath.
3. **Real physics, real interiors, real deep interlock:** Every post, beam,
   boulder, and stair is real `Box3D` geometry. You can walk between arcade
   posts, park your moped under a dry lean-to, crouch to inspect the ferns
   growing in the dark ambient occlusion beneath a boulder-mounted sill, and
   look out a real framed window onto the actual cove.
4. **Dārzs and Moppe speak one carpentry language:** A timber pergola, tool
   shed, greenhouse bent, outdoor wash-station roof, or courtyard bench in
   **Dārzs** ([docs/garden.md](../docs/garden.md)) is compiled by the exact
   same carpentry engine as a coastal harbor complex in Moppe.

![Högbo Bruk smithy on river corner boulders with timber-and-birch arcade, glowing forge, custom Long John cargo bike, motocross bike, timber footbridge, and autumn forest trailhead](cosmos-bruk-smithy.jpg)

---

## VI. Townscaper meets Christopher Alexander: *Building Complexes* and *Arcades*

If timber framing + 15 mm Baltic birch is the **material grammar**, and SDF
center unfolding ([docs/signed-distance-fields.md](../docs/signed-distance-fields.md))
is the **spatial reading of the land**, then our **settlement grammar** has two
great north stars: **Oskar Stålberg's *Townscaper*** and **Christopher
Alexander's *A Pattern Language***.

### 1. Never a solitary house — always a *Building Complex* (#95)

In Pattern **#95 (*Building Complex*)**, **#37 (*House Cluster*)**, **#106
(*Positive Outdoor Space*)**, and **#108 (*Connected Buildings*)**, Alexander
insists that human life is never well served by isolated monolithic boxes
marooned in setback lawns. Instead, a place breaks into a cluster of smaller
structures—dwelling, workshop, sauna, barn, woodshed, boathouse, smoking shed,
garden greenhouse—**connected together** so that the yards, lanes, landings,
and courts *between* them become sheltered, positive outdoor rooms.

This is also the ancient Scandinavian ***kringbyggd gård*** (the enclosed
courtyard farmstead with its covered *portlider* drive-through passage) and it
is literally what makes **Fukušima** and **Kalna** feel so magnetic.

### 2. Pattern #119 (*Arcades*) as the architectural soul of the world

Alexander singled out **Arcades** as one of the most essential patterns in all
of architecture—and in a rainy, snowy, twilight-rich Nordic-Baltic world, an
arcade is pure spatial bliss:

- **The quintessential class-2 niche ([surrounded.md](surrounded.md)):**
  Neither a sealed room (class 1) nor exposed open ground (class 3). Roof
  overhead, glowing 15 mm Baltic birch barrel-vaults or laminated ribs above,
  heavy tarred timber posts on rough granite plinths along the outer edge, warm
  workshop doors and benches behind, cold Baltic rain pouring off the tin eaves
  half a metre outside.
- **Deep Interlock built at human scale:** The building does not slam a flat
  facade against the lane. It reaches its covered walkway out into public
  space, and public space reaches deep inside the building's shelter.
- **Unbeatable light and shadow:** Walking or riding past a curving coastal
  arcade at dusk gives you Alexander's *Alternating Repetition* in real PBR
  light—a rhythm of cold blue rainlit columns alternating with deep, warm,
  amber-lit ambient occlusion pockets where mopeds, oars, woodpiles, and
  benches stay bone-dry.

### 3. *Townscaper*-style contextual emergence over SDF fields

What makes *Townscaper* feel miraculous is not cute paint—it is **local
contextual rules** operating on an irregular cellular tissue (precisely the
direction sketched in [structure-of-space.md](structure-of-space.md)), where
every act of placement immediately triggers connective tissue from its
neighbors and site:

- **A building fronting a public path, square, or harbor quay** (detected
  straight from the path/shore SDF) *automatically extends an aisle bay into a
  covered timber-and-birch **arcade***, linking smoothly into its neighbor's
  arcade along the curve of the cove.
- **Two buildings facing across a narrow footpath or lane** *spontaneously span
  an overhead timber gallery, birch-ribbed arch, or covered *portlider*
  passage* you can ride or walk right through.
- **Buildings curling around a sunny sheltered pocket** *precipitate a
  courtyard garden* (a live *Dārzs* parcel)—with granite flagstones, thyme and
  grass lacing through the chinks, a plum or birch tree, a bench, a rain
  barrel, and a gate onto the lane.
- **A wall or complex meeting water or a steep rock shelf** *grows dry-stone
  seawalls, carved granite stairs down to a boat mooring, battered timber
  buttresses, and floating piers* anchored to the exact cove landing discovered
  by SDF boundary projection $\pi(x)$.
- **A complex meeting an old tree or erratic boulder** *does not cut it down*—it
  differentiates a circular bench inside the trunk's $0.3 < d < 0.8$ offset
  band, bends the arcade eaves around the crown, seats a sill straight onto the
  boulder, or builds a pallet lookout into its forks.

Picture the result: **Baltic-Birch Townscaper grown on real Nordic geology.**
Not medieval theme-park castles, not sterile suburban boxes—curving stone
quays, tarred timber frames, glowing 15 mm birch-ply vaulted arcades, craned
CLT coastal saunas, overhead wooden passages, dry-stone stairways, and hidden
courtyard gardens stepping organically up a mossy granite headland.

---

## VII. One vertical stack: from deep time to the 2.5 mm router kerf

What makes this vision feel inevitable rather than grandiose is that **every
scale of Moppe now obeys the exact same principle**—fields disclosing latent
structure, processes differentiating it, boundaries deeply interlocking:

1. **Deep Time (The First Author):** Uplift, bedrock, glacial carving, and
   hydrology over the 160 km Wales-sized wrapped torus.
2. **Latent Space & Living Ecology ([docs/signed-distance-fields.md](../docs/signed-distance-fields.md)):**
   Signed distance fields and component trees discovering coves, headlands,
   shared-boundary landings ($\pi(x)$), clearings, wind-shelters, and
   ecological events—a big old broken pine opening a sunlit canopy gap,
   creating a damp nurse-log habitat beneath its root plate, growing a meadow,
   and bending local footpaths around it.
3. **Continuous Ways:** No hard wall between civil engineering and wilderness—a
   continuous spectrum from built road SDFs through fading municipal oversight
   $M(x)$ down to self-reinforcing footpaths $W(x)$, braided mud detours,
   granite boat landings, and desire paths.
4. **Solid Earth & Deep Interlock:** Tactile fractured PBR rock, toroidal
   boundary/proximity SDFs so grass, moss, snow, water foam, and ambient
   occlusion lace seamlessly around boulders, roots, piers, and walls, plus
   sparse Dual-Contoured 3D cliffs, road rock-cuts, vaulted culverts, and
   headland tunnels.
5. **Architecture as Activity ([docs/atelier-timber.md](../docs/atelier-timber.md)):**
   A pure LUFT-inspired discrete-exterior cell complex (`0/1/2/3`-cells,
   $\partial^2 = 0$, per-material chamfer profiles, `:CONTACT` seams) rolling
   corner boulders into slopes, raising honest king- and queen-post timber
   bents, milling 15 mm Baltic birch cassettes and curved glulam ribs, seating
   craned CLT saunas and container workshops on shims, and growing
   interconnected *Building Complexes* bound together by curving *Arcades*,
   manned cable ferries, and *Townscaper*-style contextual passages—developed
   in a standalone **Timber Frame Atelier** and compiled straight into Moppe
   and Dārzs.
6. **The Player (The Last Droplet):** Riding a moped out of a blasted granite
   tunnel into dusk rain, crossing a vaulted stream culvert, following a
   curving birch-lit harbor arcade past stacked kayaks and a humming municipal
   weather tower, parking under the dry eaves, stepping inside a real
   timber-framed boat workshop or lakeside sauna—and tomorrow, tending a
   garden, rolling a stone, cutting a path, or adding a lean-to of your own.

---

## VIII. Ten vows for the work ahead

When deciding whether a new feature, shader, tool, or structure belongs in this
world, test it against these vows:

1. **Build a cosmos, not a nature reserve.** Remember that 160 km is the whole
   Earth; let its civilization be inventive, self-reliant, warm, and a little
   bit uncanny.
2. **Never flatten a slope you can meet with boulders and steps.** Let
   buildings read the land through *knutstenar*, stepped stone plinths, and
   carved rock—not bulldozed pancakes.
3. **Never alpha-blend a boundary you can interlock.** Lace fingers of moss
   into granite cracks, grass between flagstones, coves into headlands, and
   arcades into streets; let ambient occlusion anchor every crease.
4. **Never drop an isolated box where a complex wants to grow.** Think in
   clusters, yards, lean-tos, bridges, and covered walkways—the spaces between
   buildings matter as much as the buildings themselves.
5. **Pull an arcade wherever building meets public life.** Give the rider and
   walker real class-2 shelter from rain, wind, and snow—and give the dusk
   world glowing ribs of Baltic birch to navigate by.
6. **Honor both the craned prefab and the site-carpentered stair.** Celebrate
   factory-cut plywood skiffs, CLT saunas, and steel containers—and always
   welcome them into the earth with site-built shims, steps, decks, and wear.
7. **Model carpentry as an ontology and an activity, not an asset dump.**
   Sills, posts, braces, rafters, pegs, 2.5 m birch sheets, and 2.5 mm kerfs—so
   every beam carries a real load and every complex carries a readable history.
8. **Chamfer what is cared for, so sharpness means something.** Give beams,
   birch edges, stone steps, and SDF joints real light-catching chamfers—so
   when an unchamfered edge appears, you *feel* that it is genuinely sharp.
9. **Welcome machines, terminals, and quiet magic into the same room.** A
   glowing programming workstation, a radar console, a cable-ferry winch, a
   subterranean situation room, a sauna stove, and an occasional miracle all
   belong to the same living, tinkered-with reality.
10. **Keep one hand in the dirt and one in the sky.** From the damp moss under
    a fallen pine's root plate to the wind-harp tower on the Great Meridian,
    let everything feel made by the same loving, slightly eccentric hands.

---

## IX. The Palumbo nesting

At the end of [second-author.md](second-author.md), there is an acceptance
test named after **Hotel Palumbo** above the Amalfi Coast—its terrace, its
garden, and its dining room overlooking the sea. What makes a place like that
piercingly beautiful is never any single clever detail in isolation. It is
**the nesting**:

1. **The sea and coastline** (kilometres): a steep headland-and-bay coast
   falling sheer into open water, giving the high shoulder above it an
   unmistakable visual allegiance to one gulf.
2. **The cliff and stone retaining terrace** (tens of metres): solid masonry
   built directly out of the rock face, turning an unwalkable drop into a calm,
   positive shelf suspended between mountain and sky.
3. **The building complex and its arcades** (metres): rooms, arches, stairs,
   and covered walkways wrapping the back of the terrace—a deep class-2 shelter
   at your spine so the abyss in front of you feels exhilarating rather than
   exposed.
4. **The terraced garden** (metres to decimetres): trees, herbs, low stone
   parapets, flagstones with green lacing between them, and dappled overhead
   shade holding the terrace's microclimate together.
5. **The table, the bench, and the threshold** (centimetres): a human-scaled
   resting place tucked right into the boundary between warm shelter behind
   and boundless sea light ahead.

Remove any single ring of that nesting—flatten the cliff, strip away the
arcade at your back, replace the garden and stone parapet with a bare deck
floating over a slope—and the spell vanishes instantly.

That is the real goal of everything in this manifesto and in
[docs/signed-distance-fields.md](../docs/signed-distance-fields.md). Not a
pretty hill, and not a clever building, and not a neat garden—but **nested
centers holding one another in tension across six orders of magnitude**, from
the Wales-sized coastal geology down to the granite parapet, the glowing 15 mm
Baltic birch arcade behind your shoulders, the thyme growing between the
terrace stones, and the view out across the water to the far side of our small
cosmos.

And if Amalfi's Palumbo is the Mediterranean pole of this nesting, **Latvia
already holds its exact Baltic counterparts**—real places where geology,
water, SDF-like carving, timber craft, and human oddity interlock completely:

- **Līgatne** in the Gauja valley: a 19th-century wooden paper-mill town tucked
  tight against towering golden-red Devonian sandstone cliffs (*Lustūzis*,
  *Ānfabrika*) honeycombed with **over 300 hand-carved cliff cellars
  (*pagrabi*) and branching corridors (*gaņģi*)** bored straight into the rock
  behind residential yards—fitted with weathered timber doors and iron
  hinges—paired with a **hand-pulled cable ferry** across the Gauja and even a
  hidden Cold War bunker buried nine metres beneath the hill.
- **Kuldīga** in Kurzeme: a UNESCO wooden old town grown directly around a
  **240-metre-wide stepped dolomite waterfall (*Ventas Rumba*)** and its
  monumental **1874 red-brick arched bridge**, while the **Alekšupīte** mill
  stream rushes literally flush against stone house foundations, wooden gables,
  tiny footbridges, and backyards—the purest real-world deep interlock of
  river, masonry, and timber architecture on earth.
- **Högbo Bruk & Korsika on Storsjön** (Gästrikland, Sweden): a living 1630s
  ironworks ***bruk*** where a glowing **blacksmith's forge** (ready to build
  you a cargo bike or boost your motocross) sits right beside watermills, red
  smith cottages, signed forest bike trails, and kayak rivers—paired across the
  rolling bike routes with **Korsika**, where crossing a railway track onto a
  wooded lake peninsula brings you to a trailer launch ramp, a family cottage
  and old kiosk closest to the water, and the pier where the 1904 steam launch
  **M/S Emma** glides in across the lake.

![Korsika peninsula break-of-bulk: gravel cycleway crossing a single-track railway to a red cottage with a 15 mm birch kiosk, boat trailer ramp, weathered brygga, and 1904 passenger launch](cosmos-korsika-peninsula.jpg)

![Nested cliffside complex: thyme-laced Palumbo terrace, chamfered granite parapet, glowing birch vaulted arcade with CRT terminal, carved sandstone cliff cellars, stepped waterfall, and red-brick multi-arch bridge](cosmos-cliff-complex.jpg)

Every single thing in this manifesto—carved cliff cellars, manned cable
ferries, working *bruk* smithies, dedicated cycleways crossing railways onto
peninsulas, 1904 lake launches, broad stepped waterfalls, brick-arch crossings,
water rushing past timber foundations, and hidden terminal bunkers under quiet
lodges—already exists in the real Nordic-Baltic world. Our job is to build the
grammar that lets a small wrapped cosmos grow places worthy of standing beside
them.

### The Amalfi–Morrowind Compression Principle & Nordic Solarpunk

To keep Moppe from ever collapsing into polite suburban sprawl or a quiet
wildlife-park postcard, we pair this founding manifesto with one sharp spatial
law—elaborated in full in [solarpunk-bruk.md](solarpunk-bruk.md) and indexed
visually in [art-direction-board.md](art-direction-board.md):

> **98% vast, silent, unhurried Nordic wilds. 2% fiercely compressed,
> mythologically singular Nordic-Baltic Solarpunk *Bruk* centers.**

Like *Morrowind*'s stark ashlands breaking suddenly into Balmora or Vivec—and
like the Amalfi Coast's steep vertical terracing translated wholly into Baltic
granite, heavy timber, 15 mm birch plywood, forged iron, grown **mycelium**
panels, matte slate-blue solar shingles, micro-hydro millraces, e-bikes, Long
John cargo bikes, skiffs, saunas, and Fukušima murals—our civilization lives in
dense, glowing, compressed condensations that make the surrounding 160 km of
wilderness feel twice as vast.

See [solarpunk-bruk.md](solarpunk-bruk.md) for the locked six-stratum material
palette and six settlement archetypes, [road-trip-cinema.md](road-trip-cinema.md)
for episodic montage travel and the Living Affordance Atlas, and
[art-direction-board.md](art-direction-board.md) /
[imagery-brief.md](imagery-brief.md) for the twelve north-star visual plates.
