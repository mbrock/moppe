# Road-Trip Cinema & the Living Affordance Atlas

*A manifesto for travel, time, and navigation in Moppe: episodic spacetime
centers, elastic indie road-trip cinema, Waze rebuilt as a luminous mind-map of
opportunities, and co-op journeys that never leave a friend behind —
2026-12-20.*

> *"We want our film to be beautiful, not realistic."*
> — Of Montreal, *The Past Is a Grotesque Animal*

---

## I. The open-world scale paradox

Every open-world game eventually collides with the same brutal false choice:

1. **Shrink the world into a theme park.** Put the mountain 400 metres from the
   harbor and the next town 45 seconds down the road. Now the player is never
   bored—and the geography is dead. Nothing ever feels truly far, remote, or
   hard-won.
2. **Keep real geography, and suffer the commute.** Build an honest Wales-sized
   160 km cosmos ([a-small-cosmos.md](a-small-cosmos.md))—and then either force
   the player to hold `W` for forty minutes along empty straightaways, or bolt
   on a dead **fast-travel menu** that clicks you through a black loading screen
   and amputates the journey completely.

Both answers misunderstand how human beings actually experience distance.

When you ride a heavy city bike from Amsterdam to Haarlem, or take an electric
bike 35 km through rolling Gästrikland hills out to Korsika on Storsjön, your
memory does **not** record a flat 60-frames-per-second dashcam file of every
200-metre stretch of asphalt. Your mind is an **authorial editor**. It
compresses the quiet, steady cruising intervals and dilates the luminous beats:
the sudden flash of lake water through pines, the clatter over wooden railway
planks, the smell of damp spruce after rain, the warm glow of a smithy door
opening onto a millrace, the quiet pull-off where you stopped for coffee.

A realistic cosmos does not need a realistic commute. **It needs a beautiful
film.**

---

## II. Centers in spacetime

In [docs/signed-distance-fields.md](../docs/signed-distance-fields.md), we
followed Christopher Alexander's *Harmony-Seeking Computations* to discover
**spatial centers**—coves, headlands, clearings, shared-boundary landings
$\pi(x)$—directly from the geometry of overlapping fields.

Travel is simply the exact same mathematics lifted into **spacetime**.

A 40 km journey from **First Landing** to **Högbo Bruk** or **Korsika** traces a
curve $\gamma(s)$ through the world's spatial, architectural, ecological, and
atmospheric fields. Along $\gamma(s)$, the engine can compute a continuous
**episodic salience field** $S(s)$—the intensity of *spacetime centers* along
the road:

- **Spatial & visibility thresholds:** emerging from a blasted granite headland
  tunnel into blinding lake glare; cresting a high saddle where the visibility
  field suddenly opens across ten kilometres of archipelago; crossing the wooden
  planks of a single-track railway; rolling onto the timber deck of a cable
  ferry.
- **Architectural & civic punctuation:** gliding under a curving 15 mm Baltic
  birch *portlider* arcade; slowing past a broad stepped waterfall and red-brick
  multi-arch bridge; threading beneath a numbered Great Meridian arch; curving
  past a glowing roadside *bruk* smithy.
- **Ecological & animal beats:** passing a moose lifting its head at a meadow
  edge; a wind-thrown giant spruce opening a sunlit mossy hollow; damp forest
  air where chanterelles thrive after morning rain.
- **Circadian & weather beats:** the exact minute blue-hour rain begins stippling
  the road; a cloud deck breaking open over golden autumn birches; twilight
  turning a distant ferry lantern amber; dawn mist lifting off a cove.
- **Personal memory beats:** passing the turn-off to a boatyard you built, a
  pier you repaired, or a clearing where you stopped last week.

Where $S(s)$ is flat—six kilometres of steady pine ridge at cruising speed—time
**compresses**. Where $S(s)$ peaks—a threshold, a crossing, a sudden view, a
change of light—time **dilates back to `1×`** and lingers.

Distance stays completely honest. Geography stays vast and real. Yet the player
experiences the journey the way cinema and human memory experience it: **as a
string of glowing episodic centers spliced together by an authorial hand.**

---

## III. Elastic Road-Trip Cinema (single-player travel mode)

**Road-Trip Mode** is not a pre-rendered cutscene and not a teleport button. It
is a first-class, live, **playable mode of travel** running natively inside the
real simulated world:

1. **Slip into Cruise:** Point down a road—or pick a destination—and ease into
   **Road-Trip Mode**. A smooth rider-director takes gentle stewardship of the
   handlebars while an **authorial camera** edits the journey live into an indie
   road-trip movie:
   - Wide telephoto frames where your tiny blue moped or Long John cargo bike
     threads along a sunlit spruce ridge above the sea.
   - Intimate low tracking shots beside the spoked front wheel throwing fine
     gravel into golden-hour dust.
   - Calm over-the-shoulder drifts as birch trunks strobe softly past in warm
     afternoon light.
   - Elastic time-stretches (`1× → 6× → 30×`) or gentle musical dissolves timed
     to the soundtrack's phrasing—clouds racing, sun advancing fifteen minutes
     across the sky, headlights flickering on as dusk gathers—landing back at
     `1×` cleanly at the next spacetime center.
2. **Calm hands — read the map while moving:** Because you are not
   white-knuckling every steering correction, you can unfold the **atlas** right
   while rolling down the highway—inspecting ridges, checking *M/S Emma*'s dock
   schedule, watching a rain front cross the gulf, or sketching a detour—while
   the pine forest and sunlit water drift gently past behind the edges of the
   chart.
3. **Zero-friction "wait—what was that?":** Spot a hand-carved sandstone cellar
   door in a cliff, a leaning cove *brygga*, or a strange radio mast flashing by
   in the montage? Tap the brake or touch the stick. Time glides smoothly back
   to `1×`, the camera settles behind your shoulders, and you are riding there
   immediately—no menu, no fade-to-black, no lost state.
4. **Truthful world continuity:** Nothing cheats. The sun genuinely advances
   across the real hours of the ride; weather systems genuinely move across the
   torus; fuel or battery ticks honestly; ferry timetables keep running. Leave
   First Landing at 15:30 and you roll into the river crossing just as the
   ferryman lights the dusk lantern.

---

## IV. Waze rebuilt by Disney, Apple, Google, and Blizzard

Now marry Road-Trip Cinema to Moppe's navigation chart
([navigator.hh](../moppe/game/navigator.hh),
[trip_planner.hh](../moppe/game/trip_planner.hh)).

Today, a typical GPS or game minimap is a **Waze noodle**: one shrill blue line
from A to B that ignores the living world around it and scolds you ("recalculating")
the second you follow your curiosity.

Imagine instead rebuilding Waze as if four obsessed craft studios locked
themselves in a coastal birch studio together:

- **Google** brings effortless cartographic clarity—instant topographic contour
  reading, crisp road hierarchy, water, distance, and truthful arrival timing at
  a single glance.
- **Apple** brings calm, quiet poise—translucent frosted parchment and glass,
  silky spring-damped transitions, spacious **Slug** vector typography
  ([render/slug.hh](../moppe/render/slug.hh), `Geomini`), and zero visual
  anxiety. Unfolding it while cruising feels like breathing out.
- **Disney** brings warmth, storytelling, and delight—landmarks are tiny
  expressive storybook emblems (a glowing smithy anvil, a white steam launch
  puffing smoke, a cluster of golden chanterelles under spruce, a lantern-lit
  ferry arcade), turning the chart into a world you *ache* to explore.
- **Blizzard** brings unmistakable silhouette, tactile juiciness, and crystal
  affordance hierarchy—you know in 200 milliseconds what every node *offers*,
  what it connects to, and how choosing it reshapes your journey.

### The route as a living tree of opportunities

In this **Living Affordance Atlas**, a journey is never a dead polyline. It is a
**mind-map / opportunity tree** unfolding continuously ahead of your front
wheel—where every branch is derived directly from the world's real fields,
places, and schedules, never from static quest-marker spam:

```text
                      ┌─ [★ Korsika Ferry · M/S Emma docks in 18 min]
                      │
          ┌───────────┼─ [⑂ Turn right · Högbo Smithy]
          │           │      forge lit · cargo-bike frame · motocross tune
          │           │
  ● YOU ──┼─ [🍄 Pull off · 900 m · Old Spruce Hollow]
          │      damp moss after morning rain · chanterelles · stop here
          │
          └─ [⚓ Fork left · Sheltered Granite Cove]
                 calm water (R−b = 42 m) · natural kayak launch
```

- **Ecological affordances read straight from the land:** *"Old Spruce Hollow —
  damp after morning rain · good mushroom ground · pull off here"* comes
  directly from the canopy-gap, soil-moisture, nurse-log, and recent-rainfall
  fields.
- **Craft & civic affordances read straight from the world's state:** *"Högbo
  Smithy — anvil warm, forge open until dusk"*, *"Korsika Kiosk — coffee &
  boat ramp"*, *"Birch Arcade ahead — rain squall arriving in 7 min, dry
  shelter."*
- **Spatial & scenic affordances read straight from SDF & visibility:** *"Great
  Meridian Arch #14 — clear gulf sunset in 6 min"*, *"Unvisited sandstone cliff
  cellars — radio signal dropping."*

### Directing the film from the mind-map

This is where the atlas and the road-trip cinema fuse into one instrument:

- You are rolling smoothly down the highway inside the indie road-trip film.
- You glance at the opportunity tree blooming quietly beside the road: *"All
  right, we're turning off onto the coastal highway here... oh, wait—let's stop
  in the spruce forest right up ahead for mushrooms first, then swing by the
  smithy."*
- You nudge that branch on the tree (click, thumbstick flick, or tap).
- The mind-map **re-blooms smoothly** around your new intention; your moped's
  turn signal clicks; the **authorial camera re-edits the movie on the fly**—
  compressing the next kilometre and dilating smoothly as you peel off the
  gravel onto damp pine needles, ease down to `1×`, drop the kickstand beneath a
  mossy fallen spruce, and step out into the quiet woods.

You aren't fighting steering wheels through dead miles, and you aren't clicking
soulless teleport buttons. **You are composing a journey the way a musician
plays a chord progression—choosing themes, detours, pauses, and resolutions in
real time.**

![Road-Trip Cinema and the Living Affordance Atlas: pale-blue moped and Long John cargo bike cruising in golden-hour convoy above a lake while a calm translucent opportunity mind-map branches to Korsika Ferry, Spruce Hollow mushrooms, Högbo Smithy, and Meridian Arch #14](cosmos-roadtrip-atlas.jpg)

---

## V. The co-op indie road trip

Every open-world multiplayer game suffers from the **12-kilometre drift**: one
friend stops to inspect a bridge, another rides ahead into a valley, and twenty
minutes vanish into *"wait up, where are you?"*

Road-Trip Cinema + the Living Affordance Atlas turns multiplayer travel into the
best part of playing together:

1. **The Shared Convoy Film:** Two, three, or four friends link up into one
   road-trip convoy—a blue moped, a welded Long John cargo bike, a motocross
   bike, maybe a skiff bouncing on a trailer behind. When the group eases into
   **Road-Trip Mode**, everyone experiences the **same authorial edit** in sync:
   wide twilight shots of three small headlights winding along a coastal ridge,
   side-by-side tracking shots clattering over a red-brick bridge, elastic time
   compressing together across the quiet valley while everyone talks over voice
   and listens to the same soundtrack.
2. **A Shared Living Mind-Map:** Everyone sees the same opportunity tree
   unfolding ahead of the convoy. One friend taps a branch: *"Hey, damp spruce
   hollow 800 m up—let's grab mushrooms!"* Another taps *"Swing past Högbo Bruk
   after?"* Their little portrait pips light up on the branches, the tree
   re-routes smoothly, and the convoy bends together down the forest track.
3. **The Universal "Pull Over!" Principle:** Just like a real road trip in a car
   or on bikes with friends, **anyone in the convoy can call "Pull Over!"**
   Nobody gets dragged past something magical. Time glides cleanly back to `1×`
   for the whole group at the next grassy shoulder, kickstands snap down in
   unison, and everyone is standing together beside the same mossy boulder with
   the paper map spread open.
4. **Spliced Drop-In Arrivals:** When a friend joins your session halfway across
   the 160 km cosmos, they never pop into mid-air behind you. The authorial
   director **cuts them into the movie**—the next montage beat finds them
   leaning against the next ferry arcade with their engine idling, or rolling
   out of a gravel side lane to fall cleanly into formation beside your bike.
5. **The Road-Trip Memory Reel:** Because Moppe's simulation is checkpointable
   ([docs/game-state.md](../docs/game-state.md)) and already thinks in cinema
   reels ([docs/reels.md](../docs/reels.md)), every journey naturally distills
   into a **keepable 45-second indie film**—an episodic postcard of the exact
   centers, detours, rain squalls, mushroom hollows, and ferry landings you and
   your friends actually lived through.

![Co-op Road Trip Pull-Over in the Spruce Hollow: pale-blue moped, Long John cargo bike, and motocross parked off a gravel road beside a fingerpost while friends pick golden chanterelles beneath a mossy fallen nurse log and read an unfolded map on a boulder](cosmos-mushroom-pullover.jpg)

---

## VI. Grounding in Moppe's architecture

None of this requires tearing up the engine—the structural seams are already
waiting inside `moppe/game/`:

- **[navigator.hh](../moppe/game/navigator.hh) (`Navigator`)** already decouples
  its live relief/ink/overlay chart (`MapSheet`, `MapReliefCache`, `CurveList`,
  `TextList`) from the active drive, and already speaks native **Slug** curves
  and `Geomini` typography—the exact medium needed for Apple/Google/Disney/
  Blizzard vector cartography at crisp retina resolution.
- **[trip_planner.hh](../moppe/game/trip_planner.hh) (`TripPlanner`)** already
  models destinations as live *proposals* (`RoutePreview`) evaluated while the
  current ride continues undisturbed—ready to grow from a single proposal into a
  **branching `AffordanceTree`** queried against nearby centers, ecological
  fields, weather fronts, and active schedules.
- **[cruise_camera.hh](../moppe/game/cruise_camera.hh) (`CruiseCamera`)** and
  **[play_director.cc](../moppe/game/play_director.cc)** already arbitrate
  cameras over `RoadRide` and `RoadLead`—the natural home for the **spacetime
  salience evaluator $S(s)$**, the **elastic time-dial**, and the **authorial
  shot grammar** (wide ridge telephoto, low wheel track, shoulder drift, gentle
  dissolve).
- **[docs/signed-distance-fields.md](../docs/signed-distance-fields.md)**
  provides the underlying **center persistence ($R - b$), boundary projections
  ($\pi(x)$), continuous path/oversight fields ($M(x), W(x)$), and ecological
  niches** that feed both $S(s)$ and the opportunity tree automatically—zero
  hand-authored POI spreadsheets required.

---

## VII. Seven vows for travel and navigation

1. **Never shrink the earth to fix a commute.** Keep the 160 km cosmos honestly
   vast; edit time instead of lying about space.
2. **Never amputate a journey with a black loading screen.** Even when twenty
   kilometres pass in twenty seconds, you should *feel* the ridge, the rain,
   the bridge, and the turn of light that carried you there.
3. **Every detour is one gentle nudge away.** A road trip is defined by the
   places you didn't mean to stop—never punish curiosity with menus or nagging
   recalculation.
4. **Surface real affordances from real fields, never icon clutter.** Recommend a
   spruce hollow because rain actually fell on mossy old-growth there this
   morning; recommend a smithy because the forge is actually lit.
5. **Make the map calm enough to read while rolling.** Typography, spring
   motion, breathing room, and storybook warmth—Apple calm, Google clarity,
   Disney charm, Blizzard legibility.
6. **In co-op, travel together or pull over together.** Shared cinema, shared
   mind-map, universal "Pull Over!"—no friend left ten kilometres behind in the
   fog.
7. **Make our film beautiful, not realistic.** Reality gives us honest geology,
   honest weather, and honest physics; cinema gives us pacing, memory, grace,
   and wonder.
