# Road-trip navigation campaign brief

Dec 20, 2026 · @Mikael Brockman

## Intention

A trip in Moppe should feel like a road movie you can interrupt. You choose somewhere to go, the rider takes you there, and along the way the game tells you what is coming, offers places to stop, and marks the moment you arrive.

The campaign joins four things that exist separately today: road following, fingerpost routes, the cruise camera, and the moment-finder written for the Viken shore walk. It adds the conversation between them: the next turn, the choice at a junction, the offer to pull over, and an arrival.

Three players set the bar. A four-year-old who cannot read should be able to follow a glowing mark to a place and know he has got there. A seven-year-old should be able to navigate a jet ski from the sea to a lake and feel it was an expedition. An adult should be able to set a distant town, sit back, and still be asked the occasional interesting question.

### What this is not

- **Not a quest system.** There is one invitation at a time and no log of obligations.
- **Not fast travel.** The first stages never skip ground. Time compression is a late, optional stage.
- **Not a new HUD layer.** Prompts reuse the existing ground ring, gold route dots, corner map and action wheel.
- **Not new placemaking.** Places come from the route graph and the shore survey as they are. This campaign makes them reachable and felt.

## What already exists

Most of the machinery is in the repository at `85d616f8`. The gaps are in how the pieces talk to the player and to each other.

| Piece | Where | What it does today | Gap |
| --- | --- | --- | --- |
| Road following | `moppe/game/navigator.{hh,cc}`, `docs/features.md` | Click a road to merge and follow it through bends and junctions. Double-click for a faster pace. Keeps right, slows for bends, yields to buses and animals. | The rider picks at junctions silently. Pace has two steps and feels timid. |
| Trips to a place | `moppe/game/trip_planner.{hh,cc}`, `fingerposts.{hh,cc}` | A fingerpost lists places. Hover previews the route on the map. **Ride to** sets off. | No word on the next turn. No way to change your mind mid-route except a new click. |
| Places | `moppe/terrain/route_graph.hh` (`PlaceKind`, 16 kinds), `moppe/game/convivial_places.cc`, `world_places.cc` | Villages, harbors, lake outlets, campsites, view benches and more, sited on the route graph and named. | A place is not announced as you approach or as you arrive. |
| Shore places | `tools/shore_centers/`, `docs/shore-centers.md` | Finds a cove, builds a path, sign, bench and pier with a berth. Emitted as a plan the game loads. | One site on one bake of seed 126. Not yet run across the world’s lakes. |
| Moments on a route | `tools/shore_centers/journey.py` | Scores a recorded walk for shade, open ground and water in view. Predicts from terrain, forest cover and water, not from the film. | Runs offline in Python on a recording. Not available to a live trip. |
| Camera direction | `moppe/game/cruise_camera.{hh,cc}`, `adventure_camera.{hh,cc}` | Cruise view offsets on the chase rig. The adventure camera chooses between holding, travelling, following and riding. | Does not know about moments or upcoming places. |
| Decisions as rules | `planning/rfcs/0007-behavioral-scenarios.md`, `nxt/` | The fingerpost question already runs as behavioral scenarios on the NXT scheduler. | Junction and pull-over prompts do not exist yet, so there is nothing to migrate. |
| Corner map and HUD | `moppe/game/point/point_hud.cc`, `hud.cc` | Shows **Following road**, **Finding a way**, **No clear route**, **Turning around**. Brass pin, gold dots. | No distance to the next manoeuvre, no place names on approach. |

I read the headers and the feature notes, not the full implementations. An agent should confirm each row against the code before building on it.

## The target experience

One ride, as it should play once the campaign is done.

1. **Setting off.** At the trailhead, a single gold mark pulses on the corner map with a place name. Click it, or click a fingerpost and choose **Ride to**. The rider pulls out.
2. **The next turn.** A small card beside the map reads “400 m, left toward Grustorp”. The wording follows the signs, so the player learns the names on the boards.
3. **A junction.** Each exit shows a chevron on the road with the name it leads to. The planned exit is lit. Click another and the route changes. Do nothing and the rider carries on.
4. **A place to stop.** Before a view bench, a campsite or a lake landing, a chip appears: the place’s icon, its name and the distance. Click it and the rider turns off and parks. Ignore it and it fades as you pass.
5. **A strong stretch.** Where the route scores well, such as water coming into view or the road leaving the forest, the camera widens and the rider eases off a little. Nothing is skipped.
6. **Arrival.** Crossing the threshold of the destination, its name comes up on screen once, with a short sound. The rider parks at the place’s landing spot, and the next invitation appears only after the player gets off.

The same sequence holds on water. A jet ski or skiff following a river gets the same turn card at confluences, the same pull-over chips at piers, and an arrival where the river opens into its lake.

## Workstreams

Six workstreams, each small enough for one agent and each shippable alone.

### A. Guidance card

**Goal:** the player always knows the next manoeuvre.

- Derive an ordered list of manoeuvres from the active route: junction, direction, distance, and the place name the exit is signed for.
- Show the next one beside the corner map. Word it by the signs: “left toward Grustorp”, not “turn 40° left”.
- Add an icon-only form: an arrow and the place’s map symbol, for players who do not read.
- **Done when:** a recorded ride from the trailhead to a town three junctions away shows a correct card before every turn.

### B. Junction choice

**Goal:** autopilot becomes a slow choose-your-path.

- On approach, mark each exit with a chevron and its signed name. Light the planned one.
- A click on another exit replans from that exit. No click means no change.
- Express the prompt’s lifetime as behavioral scenarios, following RFC-0007: appears at a distance, expires at the junction, cancelled by manual steering.
- **Done when:** a test replays a ride, answers the second junction differently, and reaches a different named place.

### C. Pull-over offers

**Goal:** the world’s places interrupt the trip politely.

- For each place within reach of the route, offer a chip ahead of its turnoff: icon, name, distance.
- Accepting it turns off, parks at the place’s landing spot and pauses the trip. Resuming is one click on the road.
- Cap offers so they stay rare. Start with one live offer at a time and a minimum gap between offers.
- **Done when:** on a ride past a view bench and a campsite, both are offered once, one is accepted, and the trip resumes to the original destination.

### D. Arrivals

**Goal:** getting there is an event.

- Define a threshold for each place kind. For a lake reached by river, use the point where clearance jumps from channel width to open water, which the shore survey already computes.
- On crossing it: the name on screen once, a short sound, and the rider or pilot guided to a landing spot.
- Run the shore survey across the world’s navigable lakes so each river-reached lake has at least one landing with a pier.
- **Done when:** a jet ski ride from the sea up a river ends with the lake’s name on screen and the craft tied up at a pier.

### E. Route scoring and camera

**Goal:** the camera knows what is coming.

- Port the moment-finder from `journey.py` to run on a planned route in the game, using the same terrain, forest and water fields.
- Feed the score to the cruise camera: widen and ease off on strong stretches, stay plain elsewhere.
- Keep the Python tool as the reference. The port must agree with it on the recorded Viken walk.
- **Done when:** the in-game score for the Viken approach matches the tool’s episodes within a stated tolerance, and a recording shows the camera opening where water comes into view.

### F. Pace

**Goal:** the rider is unhurried, not timid.

- Replace click and double-click with three named paces, for example amble, cruise and brisk, held until changed.
- Tune bend and junction slowing per pace. Measure how far below the pace target the rider actually travels on a reference road.
- **Done when:** on the reference road the rider holds at least a stated fraction of each pace’s target speed, and it no longer reads as hesitant in a recording.

## Order and dependencies

A and F start at once and touch different code. B and C both need A’s manoeuvre list. D and E are independent of the prompts and can run alongside.

1. **Wave 1, in parallel:** A (guidance card), F (pace), and the survey half of D (landings on river-reached lakes). None depends on another.
2. **Wave 2, in parallel:** B (junction choice) and C (pull-over offers), both built on A’s manoeuvre list and sharing one prompt component. Assign them to one agent or agree the prompt’s shape first.
3. **Wave 3:** the arrival half of D (threshold, name, landing), which uses C’s park-at-a-landing behaviour.
4. **Wave 4:** E (route scoring and camera). It is last because it is the least certain and the trip is already complete without it.
5. **Later, only if wanted:** time compression on dull stretches. See the open questions.

The shared prompt component is the one real coordination point. A turn card, a junction chevron, a pull-over chip and an arrival title are four faces of the same thing: a short-lived offer tied to a point on the route. Build it once in wave 1 as part of A.

## Guardrails for agents

- **Manual control always wins.** WASD, a wheelie or a steering input cancels any prompt and any camera move at once, as it does today.
- **Prompts are offers.** No prompt ever blocks the ride or needs dismissing. Unanswered means carry on.
- **One invitation at a time.** At most one destination mark, one turn card and one pull-over chip are live together.
- **Readable without reading.** Every prompt has an icon, a colour and a ground mark that carry its meaning alone. Text is a second layer.
- **World generation is untouched.** Nothing here changes a bake. Route scores, landings and thresholds are readings over the finished world, and the shore plans stay in memory as they do now.
- **Both players agree.** In a shared session, a route change or a pull-over by one player must not move the other. Each rider owns their own trip.
- **Stage it and film it.** Each workstream adds a `tools/record` scene and a line in `docs/features.md`, as the repository’s working practices ask. Look at the recording before trusting a metric.
- **Rules as scenarios.** New contested decisions, such as which prompt wins when a junction and a pull-over coincide, are written as behavioral scenarios with a test each.

## Open questions

- [ ] **Do the junctions have signed names everywhere?** The guidance card assumes each exit maps to a place name. Count how many junctions in the reference world have a fingerpost or a derivable name for every exit.
- [ ] **How many places sit near a typical route?** If a 20 km ride passes two, offers are a treat. If it passes forty, they need ranking. Measure before designing the cap.
- [ ] **Do water routes exist as routes?** Road following runs on the road network. Check whether rivers have an equivalent the navigator can follow, or whether the jet ski trip needs its own path through the channel data.
- [ ] **Which lakes are reachable by river from the sea?** Arrivals for the expedition case need this list, and the trip that prompted this brief got stuck partway.
- [ ] **Does the Viken site finder hold up elsewhere?** It is proven on one cove. Run it on a few dozen lakes and look at where it puts the pier.
- [x] **Is the route score worth the camera’s attention?** Yes, on the turn into Fagersjön. Compare `tools/record` scenes `reveal` and `reveal-plain`. The first ten seconds look much the same. At 14–18 s the wider shot holds more of the wake and the far shore together as the ski swings left. The pilot comes out of the turn at 36 rather than 38 km/h. Keep the move brief and the view ahead.
- [ ] **Can time be compressed in a live world?** A cut is a teleport. The clock, weather, bus timetable and a second player must all agree on the skipped minutes. Decide whether this is wanted at all once waves 1 to 4 are playable.

## Acceptance tests

The campaign succeeds when three sessions go well with nobody explaining anything.

1. **The four-year-old.** He starts at the trailhead, follows the glowing mark to a place, and knows he has arrived without being told. He can then find a second place the same way.
2. **The expedition.** Two players take jet skis from the sea up a river. They are warned of the confluences, offered a pier on the way, and see the lake’s name come up as the channel opens. They tie up at a landing.
3. **The evening drive.** One player picks a town on the far side of the map and takes their hands off the keys. Over the ride they are told each turn, change their mind at one junction, pull over once, and arrive. At no point do they need to open the full map.

Each session should also exist as a `tools/record` film, so the next change can be checked against it.
