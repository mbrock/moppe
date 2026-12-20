# The other end of the crossing

[Viken](shore-centers.md) is a place to sit at the water's edge. If its
last board gives way, who would bring another? The road survey knows
about villages and harbours. It can miss a house above the very same
lake. A family there might have timber and a way to ship it.

Try the original shore plan. Use the same world and settings as the
[walk](shore-centers.md#try-it) with `MOPPE_WALK=shore:home` to start at
the supplier's house or `MOPPE_WALK=shore:yard` for the working pier.
Try `shore:guest` to sit down out of the rain and face the workbench.
`MOPPE_WALK_START_ONLY=1` leaves you in control. The skiff can be boarded
with **F** and driven with **W**, **A**, **S** and **D**.

## How a household gets a landing

1. Start with a proposed pier that needs service and test the berth. Look
   for occupied houses close enough to work that water. An existing mill
   can supply timber. Another house needs a walk into a patch of woodland.
2. Walk out from each front door in all directions. Price the length,
   the total climb and descent and the brush along each route. Reject wet
   crossings, slopes over 24% along the walk and cuts through buildings.
   The same search finds the woodlot and the outgoing track.
3. At the shore, test possible directions for the pier. Look for room to
   carry a board across a dry ledge above a short, buildable pier. Allow
   the cost of each extra metre of timber to favour shorter structures.
4. Sound the approach for the skiff and its long tail. If the straight
   route fails, try going around the obstacle. Each leg has to pass on
   the same water sheet at the centre and to either side. Use the boat's
   beam for the last 18 metres and allow five metres to steer in the
   open. On broad water try to line up 64 metres out. At the working
   pier the propeller has to clear the bed. The inward-pointing bow
   at the other pier draws less water.
5. Compare time on foot, a change of mode and a trip by boat with the
   existing journey over land. A slower connection gets no new stage.
   Recheck the crossing when the receiving pier turns to miss a tree.

Everything here is a local reading of the current world. The search
looks roughly ten minutes from the door, tries up to eight distinct
banks and accepts trips of at most four kilometres on water. The walk
at 1.15 m/s, 45 seconds for handling and 4 m/s by skiff are planning
assumptions. The boat in play has its ordinary engine and hull.

## The first three trials

Two independently proposed landings on one lake in the 80 km seed 126
world chose the same bank. The source was Ekfors, a house about 22 m
above the lake. Its woodlot and dry slip were on different branches of
a path starting at the same door. Reaching Viken took about 950 m by
water. Reaching the western cove took nearly 2.5 km around the headland.
The pier in world 129 found no qualifying local source.

Both clients were surveyed separately in local GPU worlds. On the first
bank, individual trees turned the receiving pier. Sounding the crossing
again gave 952 m with the
longer approaches for unloading. A scripted walk using
ordinary controls took two minutes from the door to the skiff.

## A place to wait

The land survey runs back up the path from the water. Three dry pairs
of posts support two bays. If the shelf continues, the sawyer adds a
third. A wet patch in the passage matters as much as wet ground under a
post. The stone feet follow the visible surface. The lintels clear the
high side. There is no grading pad.

The bend in the approaching path favours one side for the workbench.
The other stays open. If a person cannot stand level enough to plane
the length of a board, try the other side. If neither works the pier
can still stand without a roof. Each worktop spans one 2.5 m bay, under
a pendant light. The next one or two bays hold timber. The same turn
that decides where to work leaves a place on the opposite side to sit,
provided there is enough level ground there for a pair of boots.

The visitor can sit with **E** and look across the work or turn to the
water. Wind still reaches the traveller and the rain no longer wets
their clothes. The skiff is moored in the ordinary world when playing
with this plan. Explicit boat scenarios keep their own staging.

## Carrying the board

Use the original Viken plan and start at `shore:yard`. If a board has
gone missing and the household can supply it, there is one replacement
on the workbench. Stand close to the bench and take it with **E**.
Carry it down the pier. At the skiff turn to face the boat and use
**E** again to lay the board along the gunwale. Board with **F**.

Look for the dashed waterway between Båtvarv and Viken on the chart.
The bends give the skiff room to turn in open water. Come up the
last straight reach slowly. The loaded rail is to starboard.
Keep that side next to the pier and stop before stepping ashore with
**F**. Take the board off with **E**. Walk to the end of the pier and
use **E** again to fit it. On the way you can put it down on the deck
and pick it back up. If you interrupt a lift, look on the last surface
that could hold it. The replacement only supports your boots after it
comes to rest.

Try `MOPPE_WALK=shore:delivery` without `MOPPE_WALK_START_ONLY` to see
the trip, or `shore:return` to bring the boat home too. These walks
use the same buttons and offers as play. The helmsman has the chart
and drives the skiff with throttle, reverse and steering. The time it
takes depends on the water and the turns. On the return the helmsman
backs out before turning the bow. The pilot must bring the boat to
a stop alongside before the next action can start.

Use `MOPPE_WALK_CAMERA=freight` to watch from the shed and the two
piers. The cameras use the actual bench, posts and water level as their
reference. `MOPPE_RIDE_CAMERA=drone` gives a higher view of the intervening
water.

## The next visit

For a personal sequence of trips, set `MOPPE_SHORE_LEDGER` to a directory
of your choice. Keep the same directory on the next launch. A small
`.tread` file records the job when the board meets its bearings. No
record is made while the timber is still on the boat or in your hands.
Leave the variable unset for independent takes.

Try `MOPPE_WALK=shore:visit MOPPE_WALK_CAMERA=mooring` before and after
a delivery. The visitor stops short of an open bay and walks onto a
replacement. The same geometry supports the boots and catches the light.
The film of the earlier `shore:mend` exercise always starts fresh and
leaves this ledger alone. Use a fresh directory to film another trip
from the workbench. The replacement is already at the far end on a
return visit.

The file records the seed, grid, extent and the two ends of the deck,
its section and its board count. A change of supplier alone leaves the
work in place. A partial or mismatched file cannot restore a plank.
Only that one repair is remembered here. The boat, hour, weather and
other session state still follow normal startup.

`MOPPE_MAP=crossing` opens the chart at the scale of the whole trip,
including the walk down to the working pier. Press **M** for the map in
play. The dashed reaches follow the sounded line right round each point.
