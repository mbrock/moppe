# Ways home

An ongoing campaign for ordinary journeys and improbable rides.

You come out of the house at Fukušima. The bike is facing down the drive.
Across the water a patch of sun is moving up the hill. You can see where
the drive joins the road. Which way would you turn?

Later, someone opens § and takes the tractor to the rally start. The
question is exactly the same.

## What makes a place

[The Second Author](../ideas/second-author.md) follows the line from
readings through centers, movers and paths to the player. Follow it back
as well. If a rider has to teleport out of a yard, what did our reading
of the land miss? Which part of the trip did we forget to build?

In [the reading map](../ideas/reading-map.md), Alexander's overlapping
centers give us a way to look at the drive. The mouth of the drive belongs
to the house, to the road and to the walk down to the water. Give it a
shape you can recognize coming back from either direction. A tree can
mark the turn, shade the spot where you wait for a friend and frame the
view from the house. Leave the sight line to oncoming traffic open.

Kohr's reasons to stop matter at the next scale up. A fire station makes
the ride past it interesting even on a day without a fire. Can I hear the
engine from the road? Can I pull in, find the alarm, see what the crew
sees when the doors go up? The answers suggest how to orient the bay,
where to clear trees and where the next path might go.

Keep [RFC-016's network](rfc-016-convivial-route-networks.md) and the
[nested centers work](2026-12-09-placemaking-and-nested-centers.md) in
the loop. The little yard, the settlement and the watershed each put
constraints on the same few metres of ground.

## The next rides, in order

1. **Leave home and find it again.** Walk to the bike without a prompt.
   Ride to the first real choice, take a turn, turn back. Recognize the
   entrance at speed. Park, follow the path to the sauna, return to the
   bike. Keep machinery out of this view. Try the same trip at dusk.
2. **Answer a call.** Drive the engine from its bay onto a country road,
   turn both ways, get to a settlement and bring it back. Check the
   tail swing, the apron lip, the ditch and the width of the gate. Try
   the same trip after the rescue scene has used the forecourt.
3. **Meet someone on the way.** Follow the road from Fukušima to Kalna.
   Where would you wait for a slower rider? Which turn needs a sign?
   Look for a missing connection before moving a house. Give a farm's
   cargo bicycle and tractor different ways out of the same yard.
4. **Follow the dish.** See it across a valley before knowing what it
   is. Find a forest service road, a gate, stairs, then a warm computer
   room. Use the radar to find the next thing to go and see. The workshop
   now looks for a shoulder where someone on the road can see the dish.
   Try it from the ordinary seat, then with binoculars. Would you turn
   off to investigate? Can you find that same bend from the balcony?
5. **Leave a trace.** In the spirit of
   [Tending the world](../ideas/tending-the-world.md), let repeated
   trips teach us where to improve a crossing, put a bench or name
   a shortcut. Start with a human looking at ride traces.

## The agreement between a place and a ride

Keep a place's identity when its geometry changes. A pin answers where
to look. Arrival needs a patch of ground, a direction and room for what
comes next. Survey those together with the approach. Let the road graph
own through routes, the site own its local entrances and the vehicle
supply its turning and clearance needs. Reuse those readings for parking,
directions, rescue, the map and §. A harbour may need a landing for a
walker, a berth and a lay-by, all with the same name.

Start with concrete surveys such as the Fukušima drive and the fire bay.
Extract shared data when a second site needs the same answer. Keep
[the structure of space](../ideas/structure-of-space.md) in mind when
joining the yard to the next stretch of public road.

The wheel gives the player three freedoms. Go to a machine ready for
its usual outing. Change machines here. Take this one somewhere else.
Keep the first action one choice away. Show what will move before the
player commits. Make it possible to recognize destinations by picture,
recover from a bad landing and get home in the dark. A school bus at
the ski jump is a perfectly good reason to travel.

## Evidence to bring back

- Record seed, world size, arrival pose and reason for any fallback.
  Include a small world, a torus seam and a site without a safe approach.
- Check the actual tread under both wheels from threshold to junction.
  Test grade, crossfall, standing water, trees, gates and bridge rails.
  Follow a connected route beyond the turn. A nearby polyline proves
  very little on its own.
- Run the same journey in reverse with physics. Keep one view from
  a child's eye height and one from the seat. Can another player find
  the turn from those pictures?
- Repeat through §. Check the ride, heading, passengers and equipment
  after a swap, and leave the other player's machines alone.
- Record what fell short in the next change. These are playtests to
  grow into. A successful teleport says nothing about the ride home.

## Ride the same road twice

Start a normal game with `MOPPE_STUDIO=1`, mount the bike with **F** and
leave the controls alone. Search in the atlas, or use these commands
from the checkout. The preview places a pin. The ride uses the current
seat, the atlas search and the usual driver. It never relocates the bike.

```sh
tools/moppe-studio ride "Kalna garden" --preview
tools/moppe-studio ride "Kalna garden"
tools/moppe-studio state
```

Look at the metres to each turn and the parking point. Compare it with
the player's position after the driver stops. On the way, `ride` in
the live state gives distance remaining, lateral error and target pace.
Wait at the gate and then try `tools/moppe-studio ride Fukušima`.
The interesting part of the second ride is often its first five metres.

## Follow the material all the way home

Walk out through the gate, turn onto the road and come back on a bike.
Come close enough to see the last tyre pass over the track of an older
one. Look across the lip toward the sun. Stop at a fork and look down
each branch. Which way does the bus go? Which way has a family kept open
with a rake? Where would a child lift a front wheel over a stone?

Use an old road below a working farm, a quiet path, an abandoned track
and a busy junction. Keep three views of each place when changing it.
At a distance, read the destination and who comes here. In the saddle,
read the turn and the safe line. At a hand's breadth, follow one stone
into the ground. Check what holds it there, what moved it and where the
rest of that material went. See [the trail section](../docs/trails.md#from-survey-to-grit).

Try a cut from across the map to a plant on the drive. Move aside a
metre and return. `tools/moppe-studio camera --at X Z --above 0.11`
should find the same height both times. It primes the destination and
rests the camera above what a walker would stand on or the surface of
the water. Use `--eye X Y Z` to hold an absolute height through a cut.

Match the seed, survey, weather, light and camera in a comparison. Ride
the bend in both directions. Check what jumps as the eye moves, the
slowest frames and the resolution actually drawn. Keep an artist's
study separate from the rendered evidence. A beautiful still earns
its keep if the next metre of the ride makes sense too.
