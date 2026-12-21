# Wild birds

Wild birds use `moppe::game::sky` in `moppe/game/flocks.hh`. The
[field guide](landscapes/birds.md) covers all nine `Kind`s. `settle`
determines which ones live in the world. Barn poultry still use `hens.hh`.

`tools/record OUT.mp4 wagtail` follows the white wagtail on the cottage
gate. Approach from outside the left post. Stop just inside 7 m and it
waits on the next post. Come closer and it crosses to the stone. On roads
near bus stops and on open shores, watch for short runs and a peck
before the tail pumps. Each bird uses three seats in turn, with `lift`
timing the run-up and flight and `safe` timing the stay since touchdown.

`tools/record OUT.mp4 swallows` follows a barn swallow off a wire.
In worlds without working barns, a colony uses the trailhead cottage.
Listen for the twitter before the walk starts
and a short *vit* as the bird drops. Look under the eaves for mud cups.
Daytime hunting groups also skim open fields and water. `pose` takes
the same `WorldGround` for drawing, sound and the tracking camera so
the flight follows the higher of the water and the land.

`tools/record OUT.mp4 eagle` follows a golden eagle from a mountain lookout
just before 10:00. The planner looks for a windward ridge and a sun-facing
slope at least 2.2 km apart. Each must have room for the drop, the climb
and the approach. Outside the 10:00 to 16:00 soaring window, walking within
140 m can start the same flight. Only a pair gives a contact whistle.

`tools/record OUT.mp4 great-tit` follows a pair from the low feeding twig
into the next crown. Listen for four *tea-cher* phrases between 05:00 and
11:00, then a short rattle when you come within five metres. The game has
no calendar, so snow cover brings up to four pairs together, and mornings
stand in for spring mornings.

`tools/record OUT.mp4 sandpiper` follows one feeding bird as a walker
approaches. Listen for three falling whistles at takeoff. `bird_shore.hh`
finds dry banks from the world seed. Sandpipers take even indices, leaving
odd ones for oystercatchers. A sandpiper has two seats to itself: it
flies through the midpoint over water, then swaps banks on landing.

## Add an encounter

1. In `flocks.cc`, check the species row in `traits`: span, complete beats
   per second, flush radius on foot, cruise speed, height above the site
   and voice. `silent` is the default. Game time supplies hours, not a
   calendar. Don't infer the season from the player's computer.
2. In `settle`, select a site from the world plan. Ordinary flocks take
   one `position_t` foot point per member in `add`.
   Keep them within 30 m of the first, in the same torus image. Use the
   seeded generator in a fixed order, never the local camera or resident
   tiles. `Site::passage` takes one origin and a fourth argument for the
   formation size. `Site::roost` takes one anchor and sets its count at dusk.
3. `step` owns the flock decision, `pose` the member's flight. Ordinary
   perches inherit the daytime outings, NXT danger veto and return. Put a
   different flight path alongside the V and the dusk fold in `pose`.
   It must work at an arbitrary shared bus time without stepping individual
   birds. A `Pose` gives feet, yaw from +Z toward +X, nose-up pitch, bank,
   stroke angle and wing spread. Keep it independent of visibility.
4. For a distinct silhouette, adapt `body` and `wings` in `flock_render.cc`.
   One model metre represents one span. The distant mesh uses 11 triangles
   in flight and three at rest. Keep the same draw state so the entire
   flock shares a run. Use `Voice::whistle` or `Voice::trumpet`, or add a
   call to `game_audio.cc` and `shared/atmosphere.*`. The mixer already
   pans the lead bird and follows wing strokes.

`GameLogicState` checkpoints the flock. Players share the world seed,
day and bus clocks and see each other's presence through the same snapshots
as the herds. A remote approach can start a flush a packet later. Once the
birds climb, their orbit no longer depends on the approach. No bird poses
travel over the network.

Record `oystercatchers` with `tools/record` to approach a feeding pair.
Listen for the lookout at 35 m and the lower answer as the file takes off.
They use odd entries from `bird_shores` and nearby open fields. The
escape heading follows the bank, with open water to the right.

`Site::afloat` seats are still-water positions, with clearance for drift
and escape (see `waterfowl.cc`). The flock paddles away before flushing.
`swim` reconstructs the launch point for the wake, so the diverging arms
keep moving after takeoff. The renderer samples the same waves as the
boats. Mallards gather in pairs or larger rafts on open water year round,
feed at dawn and dusk, and tuck their bills on the bank or pier at noon.

Record `birds`, `cranes`, `mallards` or `murmuration` with `tools/record`. The walk
scripts select real flocks in the plan; a world without the corresponding
habitat won't stage that shot.
