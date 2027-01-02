# Adventure view

The adventure view runs [NXT’s behavioral game](../nxt/docs/rt-game.md)
inside Moppe, so the existing renderer, simulation, controls,
equipment and multiplayer all participate. The [flight atelier](flight-atelier.md)
still has a much smaller link for experiments with the GPU and scheduler.

## A clearing that stays still

At the garage, click the ground beside the bike. Your hiker walks
through the picture, leaving the cottage and fence where they were.
Tap outside a wheel or notebook to put it away without moving. Tap
again to walk. **Back** inside a submenu goes up one level.
Click farther up the track and the camera opens out to show the way.
It eases back into a settled view when you stop.

Right drag or use the arrow keys to look around. Scroll to change the
height. On foot, hold **Shift** and right drag to slide the view over
the ground. A middle drag also works. The camera keeps you in sight.
You can frame a mushroom, a door or two trees, then walk over without
having to chase the target with the pointer.

[AdventureCamera](../moppe/game/adventure_camera.cc) lets NXT choose
between holding the shot, travelling towards a destination, following
the hiker and riding. A manual adjustment has priority over a scenic
move. At the edge of the frame the camera can follow again. The same
boom still handles walls, looking around and entering buildings.

Once you leave the still frame, the camera comes closer in the woods.
Five sight lines across the direction of travel read the trunks, canopy
and rising ground. As the shoulders clear, the boom eases up and back
and the view tilts toward the horizon. A lake or a drop beyond the
clearing gives it a little more room. Holding a course shifts the focus
along that course without turning the hiker toward the pointer.

For a trailer, `MOPPE_CINEMATIC=1 MOPPE_HUD=none tools/record ride.mp4 cruise`
adds a slow arc to that same adventure view. The arc narrows under cover
and yields to the cruise camera's own side glances. For a walk, use
`MOPPE_POINT=1` with `play` and `--control` inputs. A scene supplying its
own camera keeps its authored shots.

## Wave, sit and dress up

Hold **Q** to wave with the left hand, **E** with the right, or both
to wave with both hands. Add a left click to point out to that side
with the other arm overhead. Quick taps still scan (**Q**) or use (**E**).
Press **Z** to sit. Press it again or start walking to stand up.

**X** opens Dress. On the Hiker, pick **Face** and the eye to try a
new eye colour, or **Clothes** and the boots for leather colours.
**K** switches the flashlight on the shoulder strap on or off. You can
also pick the flashlight in the top row of the backpack.

## Carry something on foot

Stand close to the red pail, log or stone at the start, or the blue
coffee pot at the sauna grill. Hold **left and right mouse buttons**
together over it, in either order. Drag to walk, or use the movement
keys. Release either button to let go. On a touchscreen, hold still
until you lift the object, then drag. With the gamepad cursor, hold A.

To keep the object, drag it onto the backpack in the upper right and
release, or press **I** while holding it. Open the backpack with **I**,
choose the object and select **Put down**. The original object drops in
front of you. Loose objects stay in this play session.

You can also scoop up a nearby companion. Move or jump to wriggle free.
Both players see the lift. Each player simulates their own loose objects:
companions see what you hold, but drops stay in your world. Mushrooms
still go in the basket and boats keep their boarding controls.

Record the three starting pickups with `tools/record grab.mp4 grab --seconds 9`.

## An object can offer a conversation

Double-click to run. While you're running, click a bike and choose
**Ride**. The hiker runs the rest of the way to the bike. Other actions
such as **Pick** keep your pace too. Choose **Walk** or single-click
the ground to slow down. Once you arrive, the next trip starts at a walk.

Aim at a mushroom or click its name after a scan. Both paths give
`MoppeGame` a `Subject` (in this case a `Specimen` with a site index and
species) and an approach point. At display time Q keeps the actual object
alongside its painted bounds, including the diamond and name. The first
unpicked member of a group answers for it. Looking at a label does not
require passing another ray through the tree behind the letters.

The scanner and pointer use the same unjittered lens and logical display
points. Q lays out the nearest titles first. Leaders can turn or steepen
to clear earlier titles, the walker, the chart and the current action.
The diamond stays on the object. Hover to light the active choice. A
crowded mark can still be clicked even if only its diamond fits. On
short windows the extra pointer tolerance shrinks, so a nearby cap
leaves room to click the ground. Narrow windows put the phone and map
keys below the glass and place the current action beside it.

* `Interaction::Play::consult` presents an immutable sheet for the lifetime
  of one sync point. It knows the legal choices and what they mean. Its
  local variables remember the page, the specimen and which item in the
  basket we're looking at. The renderer knows the object and the icons,
  and answers **that sheet** with a row or sector index. An answer to a
  previous page cannot be applied, even to a visually identical one.
* In the same game, `watch` subscribes to the subject going away. If a
  companion picks the specimen during inspection the question closes.
  On normal completion the decision retires the watcher. Neither requires
  a worker thread or a polling loop in the widget.
* Accepting **Pick** arranges a walk. On arrival, the simulation consults
  the current affordances and matches the exact site again. Opening the
  menu confers no right to take someone else's mushroom.
* The backpack uses the same protocol. The basket and creel contain
  actual species and the actions page comes from what is possible here.
  The existing action dispatcher remains responsible for effects.

## Two trees for the night

Point at the bare trunk of a birch or pine and choose **Hang hammock**.
The first band is gold. Pale bands mark all the trunks that could take
the other end. Hover a marked tree to see where the straps and fabric
will hang. Click to send the hiker over, or press Escape or right-click
to put the hammock away. You can still orbit to see around the trees.

The dial hands the next question to the clearing. The same NXT thread
owns both. A click can answer only the particular set of trees on offer.
Q marks just one pair per tree to avoid crowding its labels. Here the
player can try every clear span from the first trunk, up to 6 m between
the bark. The preview samples the same sag and gathers as the real bed.
On arrival the ordinary camp action checks the terrain and both trees
again. If someone has cut one down, the hiker keeps the hammock in the
pack even when another pair happens to be closer.

## A place to stand and a place to cast

Click a patch of open water, then **Cast**. The pick ray meets
the still water surface. The float belongs at that point, while the
walker's destination is the nearest suitable patch of bank along the
approach. If already in range, turn and cast from here. If there is no
dry place in range, there is no fishing offer. The ice and bridge deck
are still solid ground. The casting check runs again at the bank.

With an empty bottle, **Fill canteen** follows the near bank instead.
Even water too shallow for the float may be deep enough to scoop from.
Both offers require water within 55 m of the camera and the hiker.
Pointing at a distant lake no longer selects its bank.
The hiker stops on the bank, turns to the chosen patch and checks depth,
ice and reach again. Open the pack to filter the water before drinking.

When the float dips, click it or the **Strike!** prompt. The pan and
hammock also have direct actions. Click the pan to turn the food
when the time comes, then again to eat. At the hammock click the cloth
to lie down or get up, even if a mushroom is within reach.
Clicking the prompt uses the exact Slug bounds drawn for it,
with the same display insets as the rest of the HUD. A prompt carries
the action that was painted. The game checks it again on click. An old
**Strike!** cannot turn into a fresh cast or reel in the next line.

The gold mountain in the upper right opens the adventure wheel. Choose
the steering wheel for rides, the folded map for places, or the backpack
for things you carry and things you can do here. While driving, footprints
replace the backpack so you can get off. **Menu** opens the pause wheel.

Press **I** or click the hiker, then choose the matches, canteen or
hammock. The pack checks what you can use at your original spot before
opening the 3D preview and again when you act. Keyboard and pad shortcuts stay live
during play. Choose a companion's fire or a burning beacon to cook there.
If you walk away while the food fries, click the pan to check what is in
it and walk back. If the time to turn it passes on the way, the hiker
waits beside the pan for you to choose whether to eat.

For a capture with the real input path, `MOPPE_WALK_START_ONLY=1`
uses a walk's starting position and equipment and leaves the controls
to you. For example, on the default land at 30 fps

```sh
MOPPE_WALK_START_ONLY=1 MOPPE_POINT=1 MOPPE_WALK_CAMERA=chase \
  MOPPE_WEATHER=clear tools/record /tmp/perch.mp4 fish \
  --clock 15.5 --seconds 23 --size 960x540 --control \
  'wait .32' 'point 505 185' 'wait .48' 'click 505 185' \
  'wait .92' 'click 601 161' 'wait .3' 'point 505 185' \
  'wait 13.92' 'click 505 185'
```

## Road pace

Use 1, 2 or 3 on a land vehicle, or tap the gold chevrons on the
corner map while riding. The rider remembers the pace when you take
the bars and start another trip. The road sets a ceiling: the rider
brakes for the radius of the turn they take, not for every side road.
Amble starts braking earlier. Brisk carries more speed into the turn
and opens the throttle sooner on the way out. All three yield to traffic.

The rider leaves about 1.35 seconds plus 2.5 metres behind moving
traffic. On a wide, straight paved road the rider can pass on the left
if the selected pace gives at least 3 m/s of speed advantage and there's
room to get back in before a bend or oncoming traffic. When towing,
the rider stays in line.

The reference is the first sweeping bend after the merge in `pace`
(CPU, seed 129, 30 km, 1024 samples, bus loop at 1015 m). The goal is
at least 85% of the open-road target **on average through that bend**.
These are bike speeds, sampled at 4 Hz, not the speed limits sent to
the controller.

| Pace | Target | Mean | Share |
| --- | ---: | ---: | ---: |
| Amble | 8 m/s | 8.02 m/s | 100% |
| Cruise | 13 m/s | 12.58 m/s | 97% |
| Brisk | 17 m/s | 14.48 m/s | 85% |

To repeat, run `tools/record ride.mp4 pace --seconds 24 --control 'wait 2'
'tap 1'` once per key, changing the last digit. Read the `cruise` lines
on stderr. Average the fourth field (m/s) for road edges `0:85` through
`0:92` inclusive. The last three fields give pace, target in m/s and
road:edge. Using the same stretch rather than the same time keeps the
approach over grass out of all three runs.

## One gesture, one steering owner

A tap in the grass is a finite destination. After 190 ms, or seven
display points of motion, a held pointer asks for a direction. Pull
farther to run or accelerate, closer to walk or slow down. Release to
pin a destination. To keep going, lift and immediately double-click
or double-tap in the same spot (on Deck, release A and tap A twice).
The padlock means you can look around without changing course. Tap
the ground once to stop or take over with manual movement. A double
tap from rest still asks the hiker to run. A click on a road acquires
the actual segment chosen by the road surface and stays attached even
if the button remains down. Drag to leave, tap off the road or take
over with a stick or WASD. On foot the same hold and sweep steers
the hiker. Drag with the right or middle button to orbit without
giving up the route. A tap on the road beside the vehicle asks it
to brake and pull right if the shoulder is clear. Click the machine
once stopped to get out on a clear side.

* `RoadSurface::link` recovers the original road and edge from the
  winning rendered segment. `RoadRide` moves a local cursor on that
  polyline through crossings, wrapped coordinates and bridge decks.
  It keeps right on wide paved roads and estimates the safe speed
  from chords ahead. A dead end is a stop. A loop continues.
  The amber line under the pointer previews the selected lane. Once
  riding, it traces the same 4 m samples used to look ahead for bends.
  The chevrons slide farther up the road in a low view to stay clear
  of the vehicle. The line dims when the camera turns to the scenery.
* A rail can stand between the rider and the chosen lane. On each
  approach, `RideBarriers` gathers nearby spans and bridge parapets
  once into the rider's image of the world. The rider looks for a gap
  wide enough to turn through. A longer rail takes several short legs
  along the verge. The normal terrain and obstacle tests still apply.
  Once inside, projection onto the road takes over.
* On foot or on the motocross bike, `LocalRoute` compares a route to
  a fixed pin with broad bends on either side for legs of at least 10 m.
  It favours trail and road treads, ridges and hollows. A line that
  climbs and tilts sideways costs more than following a contour or
  heading straight up or down.
* A hold shows a short, fixed-length bearing. It turns with the hand,
  independent of the distance to the cursor and the planner's detours.
  The ray meets a plane through the rider so a passing ridge doesn't
  cut the throttle. The planner looks up to 9 m ahead on foot or 30 m
  on wheels, at most 20 times a second. Off the lane it takes the
  direct line when clear. A driver facing an obstacle first tries
  nearby bearings, favouring the same side on successive checks.
  Clicks and releases still pick the actual cursor location all the
  way to the far plane.
* Each chord must pass a sweep against ground, water and resident
  collision shapes. If neither the preferred bend nor the direct line
  passes, `LocalRoute` can spend 16 expansions or six shortcut
  checks per tick. New input can retire this work. A result is a short
  stack of chords with the next bend on top. Ground picks reach the
  camera's far plane. Beyond 56 m, the hiker or rider plans 40 m of
  progress at a time, refreshing nearby obstacles and rails before
  reaching the end of each leg. A detour too wide for the local search
  may need an intermediate click. A fixed pin's ribbon dims during a search.
  Pull controls pace even through a series of short bends.
* On water, a hold checks depth and ice ahead and to either side,
  keeping the longer sightline needed to coast up to a bank.
  A tap or release still surveys a route across the lake.
* `RideSteering` writes one ordinary input frame. `following_path`
  keeps the manual lane assist from adding another steering command.
  At walking speed the bike's reverse and brake share a control, so
  arrival uses its separate rear brake. Cars hold their brake instead.
  For a tight turn the rider sheds speed before committing the bars.
  Braking and turning towards a pin count as progress while distance
  is increasing. Rocking in place against a trunk still times out.
  Positions, slips, skids and collisions still come from simulation.
* On joining a road, `ThreePointTurn` checks whether a parked car
  facing across the lane can turn in the available space. It estimates
  the sideways travel of a full-lock turn from the wheelbase and
  heading. When the car needs to reverse it leaves room behind first
  and waits for the wheels to stop at each change of direction.
  `ParkAtPin` recognises close targets inside the turning circle and
  judges the reverse approach by wheelbase. It can back to the pin
  or make room to come in nose first. A car facing away from a nearby
  entry can also back up to line up with the road. Steering takes over
  when the car has stopped, even if its tail reached the road earlier.
  This only happens once the button is up. Both moves check for barriers,
  traffic and terrain, even when the pin is in the other direction.
  A blocked sweep stops the car. A stick or WASD overrides every phase.

On a planned ride, the camera keeps looking along the road or channel.
[`RouteMoments`](../moppe/game/route_moments.cc) reads the finished world
every 8 m, up to 160 m either side of the rider. It measures distance to
the forest edge and how much water a rider will see. As in the
[Viken walk](shore-centers.md#from-fork-to-water), terrain blocks a ray
and canopy weakens it. Instead of aiming at a single surveyed cove, the
rider looks at 128 points spread across the next 112 m of the view.

The camera starts pulling back before a strong stretch reaches half its
prominence. The rider eases off by up to 12% and returns to the selected
pace even if the lake stays in sight. Steering or lifting the front wheel
cancels both effects immediately. Orbit or zoom takes the view back
without giving up the route. Compare `tools/record lake.mp4 reveal` with
`tools/record plain.mp4 reveal-plain`.

On a road tap without a destination, after three seconds of steady cruising,
[`CruiseCamera`](../moppe/game/cruise_camera.cc) looks down the lane
four times a second. It samples both sides for
visible water and changes in elevation, testing the space behind the
rider for the camera and the view ahead for trees. The NXT rules
prefer a river crossing to a more distant view, keep the chosen side
through brief gaps and allow a stretch of ordinary riding between
views. The chase camera eases round and back on the same rig. A bend,
traffic or the end of the route calls it back to the road. Orbit or
zoom to take the view back at once. The rider keeps following the lane.

The raised camera parts trunks and foliage between the lens and the
rider. A tree passing behind the rider leaves the camera at the same
distance, so a held pointer keeps its ground position. The lens still
pulls in for terrain, buildings, posts and boulders. Wheels, feet,
navigation and light still encounter the whole tree.

Map travel, joining a friend and the cruise recording all request the
arrival tiles before placing anyone. The first tyre contact uses the
same refined terrain and built floors as the picture. Beside a road,
the collision patch seats the shoulder on the same triangles that
hold up the near terrain, including the cut or fill on a coarse world.
The tyre samples in a patch share four recent corners. On a bridge,
`RoadSurface::deck` puts the steering walls outside the road's shoulders.
Clicking the deck picks the same lane as clicking the approach.
Over open water the rider steps out and swims.

Two routes may use the same bridge, possibly in opposite directions.
Keep their original road and point indices for navigation. Build one
set of planks, rails and colliders if the whole crossing fits on the
other road and follows its line. Where a second deck joins partway
across a span, `RoadSurface::parapets` gives the remaining lengths
of each rail. The rider and the collision step see the same opening
as the timber builder. An overpass keeps both rails.

Use `MOPPE_DEMO_SEGMENT=road:point` with `cruise` to begin on a
particular edge in network order. These rides exercise the bridge
joins on the 80 km, 4096 world, on a highway, a forest track and a
country road. Segment numbers depend on the land and the planner.

```sh
export MOPPE_CRUISE_INTRO=0.01
MOPPE_DEMO_SEGMENT=0:3796 tools/record /tmp/deck.mp4 cruise --start 4 --seconds 5
MOPPE_DEMO_SEGMENT=196:26 tools/record /tmp/track.mp4 cruise --clock 21.5 --start 6.5 --seconds 7
MOPPE_DEMO_SEGMENT=152:24 tools/record /tmp/arm.mp4 cruise --start 4 --seconds 5
```

Use `tools/record /tmp/sweep.mp4 sweep` to try the transfer from tarmac
to heath, or `MOPPE_CRUISE_MACHINE=jeep tools/record /tmp/bend.mp4 cruise`.
Both accept `MOPPE_DEMO_ROAD` in metres along the bus loop. The heath
sequence uses seed 129 unless the caller supplies `-- --seed N`. To
repeat the three-point turn from the heath road, use the same screen
coordinates and replay a single click behind the driver.

```sh
MOPPE_CRUISE_MACHINE=jeep MOPPE_DEMO_ROAD=850 \
  tools/record /tmp/turn.mp4 sweep --size 960x540 --seconds 15 \
  --control 'wait 5.2' 'click 478 427'
```

Stills and staged videos leave the player's remembered world alone. Try
`MOPPE_DEMO_ROAD=800 tools/record /tmp/rail.mp4 cruise --seconds 32 -- --seed 123`
to watch a merge around a long guardrail in an 80 km, 4096 world. The
`cruise` trace reports seconds, mode, m/s, signed offset from the road
in metres (99 beyond sampling range), steering, remaining waypoints
and the pointer coordinates. `MOPPE_HITCH_MS=1` also reports any
slow `point.route`, `point.detour` and `point.ride` work.

## At the crossroads

Every wooden fingerpost remembers how it got its distances. The sign
planner already searched the graph of ways, cut at junctions and named
places. Keep the final edge of each shortest path while searching, walk
those links back for the boards that made the cut, then discard the
search. The saved directions take one vertex range per leg, plus the
exact points where it starts and ends. A click on a board, its tip or a
Q label expands just that post into the player's notebook.

The list follows the order on the timber. On a bike or in a car, the
post initially highlights the first ride that gets all the way there.
If every ride ends in a walk, it favours the shortest walk. Hover,
scroll, or move the stick to compare destinations. The map eases out
from the player and frames the selected route. Click its **Ride to**
button to leave directly, or open the board for details. Returning from
the detail page restores the selection. Changing the board or leaving
the machine withdraws the old offer.

* **Ride near** shows how far the destination lies from a reachable road
  when a footpath, gap or abandoned stretch breaks the connection. The
  remaining distance on foot is measured as the crow flies. Check the
  ground before setting off, especially across a river.
* **Show on map** frames the player, line and destination together,
  even across the seam. The route stays on the small chart. Solid gold
  follows roads, dashes follow paths, and short dots cross abandoned
  or missing links. A new pin replaces the old line.
* **Ride to** is available on land machines for continuous roads.
  A junction in the sign planner may bridge a gap of nearly 40 m.
  The driver only accepts links within 5 m of each other and leaves
  walking trails and old roads to the map. Joining the first road
  still uses the local planner. At each change of road the driver
  takes the actual width and paving into account. It stops at the last
  cut even if the underlying road goes on round the world.
* Looking up directions holds the brake. The stick, wheel and arrows
  move between boards. WASD dismisses the page and takes over.
  On the road or on a detour, the rider checks the same bus and peer
  bumpers as the collision step, slowing behind another driver and
  waiting for crossing traffic. The stall timer gives way too. It is
  a local estimate, so a sharp bend or a sudden turn by another player
  can still require the player's intervention.

`tools/record /tmp/sign.mp4 post` starts by a paved junction
on the 80 km, 4096 world with seed 129. The second board leads south
to Aspkrog. The recording clicks
the projected post and sends ordinary key events. Try
`MOPPE_CRUISE_MACHINE=foot` or `MOPPE_CRUISE_MACHINE=jeep`.
`MOPPE_DEMO_POST` chooses a different post by planning order, and
`--control` overrides the selection sequence.

## A destination from the map

Click the corner chart or press `M`. Scroll over the enlarged chart to
zoom and drag to pan. A single tap on a printed town name or symbol
uses the place the cartographer labelled. A tap on open ground captures
the world point under the pointer at press time. The camera can keep
moving during the click. A tap within the width of the road ink can
snap to a surveyed driving edge. The gold button accepts that journey.
A red notch on the rim points towards a destination outside the chart.
Click it on the enlarged map to centre the actual pin. The arrow below
`−` returns to the rider.

In this view `Enter` unfolds the atlas. Press `Enter` again to search.
Type part of a name, step between results with the arrows and press
`Enter` to frame the route. Use `Tab` to place the pin without recentering.
Press `M` or `Escape` to fold the atlas back into the corner. A right
click on the atlas is the developer shortcut to travel there instantly.

[TripPlanner](../moppe/game/trip_planner.cc) publishes one NXT question
to both views. The world can withdraw it when the pin changes or the
rider gets off. Getting on a bike can turn a pin made on foot into a
drive. A reply is valid only for the offer the player saw. When the bike
has moved more than three metres during the preview, the game resolves
a new route from its current position before taking the controls.
[PlayDirector](../moppe/game/play_director.cc) lets the driver continue
while the player reads the map. A stop request or manual steering still
takes priority.

The folded chart faces along the vehicle. On a planned drive it shows
the road distance remaining. Near a fork it indicates the next turn.
The surveyed route stores cumulative lengths and turns at drivable
junctions. The driver looks up the next one from the current segment
and offset. An ordinary bend gets the stripe on the road alone.

### Route prompts

`PostedRoute::junctions` lists drivable forks in travel order. Each
`Junction` gives the unwrapped point `at`, metres `distance` from the
start, `turn` (including straight), and the directed `exit` and `back`.
For a graph exit, look up `PostGraph::edges[exit.edge]`. The junction
is `edge.b` when `exit.reverse`, otherwise `edge.a`. Use `touching` at
that node for alternatives. `from_a` and `from_b` give the nearest
board leaving each end. `exit.place` uses that same index into
`m_sign_names` (road places first, then RouteGraph places). A club trail
can have a turn without a graph exit.

Read the rider's active `RoadRide::readout()` each tick. `fork` is the
next decision in the current direction, still in route metres. `next`
skips straight exits and reports metres from the rider instead. Pass
`fork.at` and `fork.distance` or another route point and station to
`readout.offer(at, along, reach, tail)`. It returns a `RoutePrompt`
with the point and signed metres ahead from `reach` up to the crossing.
The optional tail extends that window past the point. Draw only while
the offer exists. Never cache it across frames: steering clears the ride
and replanning replaces it. The card uses 500 m. At 64 m the ground
chevrons light up. `exits` excludes the incoming arm and walking trails.
`take_exit` preserves the line up to the fork, takes the chosen arm and
routes from its far end to the road nearest the signed place. Unsigned
arms read “Road” and end at the next graph node.

On a jet ski or boat, tap the water or choose a pin in the atlas.
`plan_water` checks depth and ice between samples and prefers deep water.
A shore pin can end up to 60 m offshore. `water_path` takes an already
sounded line, starting with the hull. Both feed `ride_to` a water
`PostedRoute`. The same card announces confluences, including straight
ones, without offering road exits. The helm slows on approach and gives
back control at the end. Run `tools/record out.mp4 upstream` for the
80 km world's sea-to-lake trip at 30×.

On the published 80 km play world (seed 123, 4096 samples), **112 of
130 drivable forks** have a board name or a derivable name for every
drivable exit. Counting both directions of a loop, 375 of 393 exits
lead along a shortest path to a sign destination at least 80 m away.
This includes forks too close to other posts or landmarks for timber.
The remaining exits get a direction and pin without a guessed name.

Across the 20 reachable trailhead-to-village drives on that bake, we
counted **2.7 places per 20 km** within 35 m of the road, excluding the
first and last 100 m. The median trip passed 15.5 places (range 7 to 25).
That includes clusters such as a fountain and a crossroads. `survey_stops`
keeps the first safe pull-off and leaves at least 600 m before the next.
It checks the verge for room, rails, water and slope. Benches and shelters
use their actual position after placement, since the map pin can sit on
the opposite verge. A place gets one turnoff, even when the line passes
it twice. No campsite fell within
reach on those drives, so the bench and campsite replay uses a test road.

`PlayDirector::invite` gives a junction priority over a stop in the same
window. A stop up to 100 m ahead waits if it lies beyond the next fork.
The rider can ignore either question. Taking the bars withdraws both.

For a land vehicle, call `MoppeGame::park_at_landing(plan_position_t)`
on the final approach with a clear spot, not the place's map pin. It saves
the rider's `RoadRide` in `PointPlay::paused` and gives the last metres to
the normal local planner. `resume_trip` rejoins from that cursor. Manual
control clears the saved trip too. This does not steer a boat or freeze
the world clock.

## Project at the end of the frame

`close_up` rotates the lens and changes focal length around the same eye.
It solves for a subject beside the dial or, on a tall screen, below it.
A fire or hammock hidden behind the hiker can also draw the eye over
one shoulder. A short sweep checks trees and ground along the way.
When already within reach, the pan or hammock takes the shot from
that exact eye and focal length. Otherwise the view widens for the walk.

Scene blur follows that subject. The glow of a scan belongs in scene
lighting. The name, menu and cursor belong in the HUD after the temporal
resolve and tonemap. They follow projected world points without inheriting
scene jitter, exposure, depth of field or internal render resolution.

The SDL host gives the game a hotspot in display points and hides the
system pointer inside the active viewport. The compass needle comes
last, after the screen insets. It disappears for mouse look, touch and
direct controller play. With the SDL **View** button, the left stick
owns a separate hotspot in the same display points. The right stick keeps
the orbit, and an open wheel takes the left stick until it closes. Holding
A forwards a press and a release, so a sweep and a double tap use the same
route planner as a mouse.

To stage a controller gesture in a control file, give `pad` the two left
stick axes, the two right stick axes (positive Y up), then any held buttons
from `view a b x y lb rb`. Each line replaces the whole reading. For example,
after loading, switch to the cursor, aim up and right, click and release:

```
seq 1
pad 0 0 0 0 view
wait 0.1
pad 0.6 0.56 0 0
wait 0.45
pad 0 0 0 0 a
wait 0.1
pad off
```

The ring takes four ground readings across the hit point. On water its
plane stays level. [Project the circle](../moppe/game/ground_marks.cc)
through the unjittered camera and send its ellipse to the HUD curve
pass. The core, soft falloff and moving highlight all use the same
nearest point on the rim. The road stripe uses quadratic arcs along the
lane with a shared end plane at each join so translucent light cannot
pile up at the knots.

Opening an action menu clears the hover name. The display pass draws
a translucent field and one short stroke along the chosen edge. The
projected rim, Slug glyphs, controller angles and inverse mouse hit test
share `render::Dial`. A pair of choices shares two rounded ends. Each
half shows its own verb, and the same left and right inputs select it.
A confirmation keeps the question in the centre of a full wheel.
In the sauna the camera holds the room. The menu tries both sides of
the clicked fixture and the spaces above and below it, keeping the
fixture and hiker clear. It stays put while the pointer moves.

NXT lays out the notes in `notebook.cc`,
using the actual Slug metrics. Its painted rows define the pointer hit
regions. Use display points for layout and physical pixels for coverage.
A useful regression check on a 2× display is

```sh
MOPPE_VIDEO_HEIGHT=1080 tools/record /tmp/point.mp4 point \
  --size 960x540 --seconds 14 -- --render-scale 0.33
```

Look at the selection stroke, the small focus leader and the stems of
the lettering. Then try `Q` in the clearing and open a named find.
The labels should stay inside the frame and go away behind other menus.
Keep a dial open while moving the window between 1× and 2× displays.
At a fixed window size in points the bike, the lettering and the hit
regions should hold their positions. Try a fractional browser zoom too.

Remote controls `point X Y`, `click X Y`, `press X Y` and `release X Y`
use absolute display points. For example, on the default desktop start

```sh
tools/record /tmp/scan.mp4 play --size 960x540 --seconds 8 \
  --control 'wait .6' 'tap Q' 'wait 2.9' 'click 436 41' \
            'wait 1.4' 'click 668 223'
```

This checks input, layout and the actual camera. For a world-independent
test of interruption and stale choices see
[interaction_test.cc](../tests/game/interaction_test.cc).

## Letters from Signe

Open the backpack with **I** or click the hiker. Choose **Letters**
and tap the float, pan, hammock or signpost. A little pack marks the
letter you carry and a check marks a reply. Back returns to the four
pictures. Choose whether to carry the letter with brief close-ups. The
first line under the letter tells you where to begin. Carrying a
different letter or putting one back ends the current reading. Look,
move or tap to leave a close-up. The tap belongs to the picture and
cannot send the hiker walking. A reply stays with the pack for this
visit to the world. The letters have no effect on a companion's camera.

* **The red float.** At an open bank, face the water and cast with
  **E**. Take the first bite with **E**, or leave the line out and
  wait for another one. The reply records the fish that actually
  reached your creel.
* **The black pan.** Gather food. Light a fire on level ground with
  **T** and cook over it with **E**. Turn the food when prompted or
  leave the cook to it. Then eat with **E**. A burnt supper gets its
  own ending.
* **Between two trees.** Look for hammock sites with **Q**, hang
  the hammock with **R** and lie down with **E**. The letter
  notices sunrise while you are in the hammock. Get up with **E**
  whenever you like.
* **A name on a sign.** Read a wooden fingerpost. Choose **Show on
  map** or, in a land vehicle, **Ride to**. A named route you already
  pinned works too. You can stop at an unnamed pin along the way without
  changing the address. Follow the route, take the controls or walk.
  Come to rest at the end of the road or the landmark itself. The
  postcard remembers the name, local time, the line printed on the
  map and the traffic and bridges you encountered. Pick another name
  before arriving to change the address. Only the arrival gets a
  close-up in live play. The line you wrote appears on arrival, and
  the full card stays in the pack.

### How to film the four stories

```sh
tools/record /tmp/float.mp4 cork
tools/record /tmp/supper.mp4 pan
tools/record /tmp/trees.mp4 dawn
tools/record /tmp/sign.mp4 postcard
MOPPE_STORY_TAKE=alternate tools/record /tmp/first-bite.mp4 cork
```

Use `MOPPE_HUD=none` to keep the acting and camera moves while hiding
the titles, matte and subtitles. The [adventure reel](reels.md) cuts
between these shots and the corresponding decisions in play.

The same alternate switch leaves the toss to the cook or wakes the
hiker early. The lengths suit the default start. A different world
can have a different walk to the first mushroom, pair of trees or
bank. The postcard uses the same fingerpost and controls as
`tools/record /tmp/ride.mp4 post` in world 129. The sign reading
precedes the film. Adjust `--seconds` to suit. For full resolution at 2×, set
`MOPPE_VIDEO_HEIGHT=1080` and use `--size 960x540`.

### Where to put a new beat

The [correspondence](../moppe/game/letters.cc) runs on its own NXT
deck. A witness offers one pending observation at a time. Only changes
in the relevant facts of the simulation advance it. The letter can
wait indefinitely while the player goes elsewhere. The backpack
takes a snapshot, so the page you opened remains readable if the
world advances while you read.

The staged actor is optional. For instance, the angler requests a
strike at a bite. Another b-thread can veto it until the first fish
escapes. Losing that fish also interrupts the strike request, so the
actor cannot pull up an empty line when the veto lifts. Omit just
that rule for the other take. Only a staged performance can generate
a button press. In normal play even the impatient angler can finish
the letter.

On the road, one thread asks for the postmark on entering the
destination. Another withholds the stamp until the traveller stops
for half a second on the ground, clear of the queue. Leaving again
or choosing a different board withdraws the request. A third
thread composes the reply and directs the shots. Even during
filming, the steering, braking and decision to wait at the junction
belong to the same driver as in play.

[Camera tracks](../moppe/game/letter_camera.cc) follow the real
subjects. The rod and lens share a hook position. The pan and lens
share the toss. Cuts reset temporal history without re-priming terrain
streaming. Normal actor rendering keeps spray, shadows, grass
movement, smoke and fire. The [postmarks](../moppe/game/letter_hud.cc)
on paper and in the titles use the same curves in display points.
See [letters_test.cc](../tests/game/letters_test.cc) for alternate
outcomes and cancellation while the strike is blocked.
