# Market day

Where would you wait for your neighbour? At Älgvik there is a good answer.
Stand beside the scale. A gardener arrives with a crate of greens.
A minute later a fisher comes in from the lake. For the last 27 metres
they take the same path. Someone has put a roof over it. On one of its
posts you can see a much older red and white trail mark.

You can ride out with the driver, deliver something to a third person,
and still get back to this same post that afternoon. Or you can sit under
the eaves for a while and go on your way. The other people keep walking.

## Find a walk

The survey runs in ordinary worlds. **M** opens the map. With the atlas
open, press **Enter** and type a word. Use the up and down arrows for
other matches. **Enter** previews a route, **Tab** marks the place.
Try a search without Swedish accents.

| Search for | What you will find if it exists here |
|---|---|
| `market at` | A scale, a protected seat and a sign beside a transport route |
| `pickup to` | The passenger side of a real service, named for its destination |
| `arcade` | A stretch of covered footpath |
| `supper` | The counter where a parcel for a particular fire is collected |
| `flowers`, `bread` | Two ends of a short walk between neighbours |
| `bench near`, `sheltered seat` | Places to sit along a walk that a player has helped form |

A small world may have a garden walk and no motor service. An inaccessible
shore can keep its name without ever acquiring a pier. In the absence of
a particular place the game leaves its search result out.

### Riding with the driver

* At the market seat press **E** to sit. Press **E** again to wait for the
  next person or load. **F** stands up, including when **E** offers a wait.
* Go round to the passenger door. **F** boards a stopped pickup.
  **E** can wait for the driver and, once moving, ride ahead to the last
  bend. Stay in the cab to see the whole drive. **F** asks to get off, or
  steps down at the stop. A return depends on finding room to turn around
  at both ends and getting back within the round.
* The market uses the transport timetable. It repeats every 4,500 seconds
  of play. A wait advances that timetable, including the other orders and
  departures. The sun and the clock on the HUD run separately. Time jumps
  are for solo play.

### Supper

Approach the open side of the counter. **E** takes the parcel and can
put it back. **M** shows the walk to the fire. The little red arrow is the
keeper on the path. It turns with them and disappears when they stop.

* **Meet on the path.** Press **E** within reach. The keeper finishes a
  step, accepts the parcel and turns back with what you brought. Walk
  home with them. A second order still in town stays there.
* **Go all the way.** Leave the parcel by the fire with **E**. If a
  second consignment is due, the keeper can bring the other half. Sit on
  the bench facing the fire. **E** waits for their return. If you got
  there before they start to get up, **T** offers to cook the first
  delivery together now. Compare the wait for the other ingredient
  with the time to the last pickup. Allow time to walk back. The
  driver will leave whether you are in the cab or still at supper.
* **Eat.** Give the keeper six seconds to set the meal out. **E** shares
  it. A two-ingredient meal satisfies more hunger. **F** gets you up. If
  there is still a ride home the local map leads back towards the stop.
* **Come again.** After a shared supper a safe meeting place on the walk
  can acquire a cupboard on a later load. Leave a parcel there before
  the keeper arrives. Watch who picks it up. The walking saved depends
  on where you met.

## Where a seat comes from

A guest can change more on the hundred metres from a garden to a
kitchen than on the sixteen-minute drive out of Älgvik.

1. Find the flowers and the bread. Walk from one basket hook to the
   other, staying on land. Pick a line of your own. Pause for a few
   seconds somewhere agreeable near the middle. Walk back along much
   the same line.
2. On the next load the neighbours try your route against the ground,
   water, buildings and fences. A good line can move their meeting.
   A remembered pause within speaking distance of it can make a seat
   with a footboard, facing the exchange.
3. Sit down and use **E** to wait for the neighbours. They have
   different walking speeds and each goes home with the other's basket.
   If you stay in the rain through their exchange, look again on a later
   visit. A seat with suitable ground behind it and standing room in
   front can gain a little birch vault.
4. Watch where they meet this time. If both approaches fit, the two
   neighbours turn in under the eave. They can trade there in fair
   weather too. Someone in a hurry can still pass straight by. A short
   roof, a steep approach or a long detour leaves just the guest under
   cover.

Near either end of the lane, open **M** while both neighbours are out.
The purple arrow travels with the flowers and the ochre one with the bread.
They disappear during the handover. As the neighbours part, each arrow
carries on towards the other door with its new owner.

As you sit down, the camera comes over one shoulder. The hour moves
to the top of the screen so you can see both baskets pass between
the neighbours. Use the mouse to look around or **Tab** to change
camera. The offer to wait for the following round returns a
few seconds after the neighbours part. For a filmed view use
`MOPPE_WALK_CAMERA=welcome` from across the path, `shelter` from the
side or `passing` to see the fork from above.

At Sörtäppan the path before the roof was 121.93 m long. Sharing the
roof moved the exchange 1.42 m uphill on the map. The neighbours walk
122.53 m between the same two gates and meet 1.67 s later. There is
room for the guest's boots on the boards even though the other two
are standing on ground 44 cm lower. The map follows the walk to the
seat. The old twelve metres of path remain on the ground and appear
in brown beside the green walk when you zoom close enough.

There is a specific limit on this memory. It applies to the walks the
survey found between an available garden and an occupied kitchen.
`Footfall` retains 33 evenly spaced stations of a completed walk. A
matching walk can be in either direction. The largest deviation is
6 m, the root mean square limit 2.85 m. The fitted route has to pass
the same test. A long detour, a swim or a lift in a vehicle breaks
the observation. Rain counts while the guest is actually sitting there
and the neighbours are together. Skipping ahead contributes no extra
exposure.

### What gets saved

In ordinary play the guest book lives under `hearths` in the game
cache. It stores small local records for the two ends of a single route,
with a key for the seed, generation profile, resolution and world extent.
A `.supper` can remember a meeting, a `.lane` a pair of walks, and a
`.rain` the particular seat where someone waited in a shower. The site
is surveyed anew before any structure is fitted. This is local cache
state, separate from the shared terrain bake. Removing the cache
loses it.

Choose a separate directory with `MOPPE_GUESTBOOK=/path/to/book` or
disable with `MOPPE_GUESTBOOK=0`. Scripted walks and demos leave the
ordinary guest book alone unless given an explicit directory. A walk
with `MOPPE_WALK_START_ONLY=1` is ordinary play after spawning. The
[boatyard and repair ledger](across-the-lake.md) are a separate
experiment using a supplied shoreline plan.

## How to reproduce a visit

The following landmarks were observed on local GPU landscapes. The
backend, terrain recipe, resolution and extent matter as much as the
seed. A different bake may have other routes. Use `MOPPE_MARKET_TRACE=1`
to see the survey, transfer times, unmet orders and fitted walks for
the world you actually loaded. A fixed market time is in seconds.
`MOPPE_CLOCK` sets the light.

For a guest holding the controls from the first frame, on macOS, with
the local 80 km landscape available, use

```sh
MOPPE_SILENT=1 MOPPE_OPENING=none MOPPE_WALK_START_ONLY=1 \
MOPPE_MARKET=Ravstad MOPPE_WALK=market:meet MOPPE_MARKET_START=1323.53 \
./build/moppe.app/Contents/MacOS/moppe --seed 126 --world-size 80 \
  --terrain-resolution 4096
```

For a guided visit omit `MOPPE_WALK_START_ONLY`. The guide uses the
same walking, boarding, waiting and sharing actions. No teleportation
between the parts of a round. A guide can get stuck if a layout changes.

| Seed and extent | Start | Try |
|---|---|---|
| 126, 80 km | Älgvik, `market:round` | Follow the fisher, ride out via Ravstad, see Mörkgläntan and return to the pier |
| 126, 80 km | Ravstad, `market:meet`, 1323.53 s | Hand over the herring on the heath. Use `MOPPE_WALK_CAMERA=company` for the close views |
| 126, 80 km | Ravstad, `market:store`, 1323.53 s | Use the same guest book after the shared supper |
| 123, 80 km | Laxviken, `market:early` or `market:parcel`, 1548.7 s | Compare cooking the greens at Svallägret with waiting for the herring |
| 123, 80 km | Kråkbyn, `market:quick` | Go the whole way with the first parcel and try to catch the last ride |
| 124, 80 km | Storhamn, `market:round` | A different route, via Lugnstad to Mosstugan |
| 126, 10 km, 1024 samples | Sörtäppan, `market:linger` | Visit the kitchen and come back. Keep the same explicit guest book for the following visits |
| Same garden | `market:lookout` | Sit facing the exchange. Try `MOPPE_WEATHER=rain`, then load again |

Other starts include `market:gate`, `market:door`, `market:flowers`,
`market:path`, `market:guest`, `market:wait`, `market:greens`,
`market:fish`, `market:road`, `market:lift`, `market:back` and
`market:fire`. For a picture of the map use `MOPPE_MAP=market`,
`supper`, `lane` or `find:flowers`. To compare with the original
landscape use `MOPPE_MARKETS=0`.

## Where the decisions live

* `harbor.cc` surveys a shore from an existing access point. The footing,
  grade of the approach, room to work and depth at the far end all have
  vetoes. A harbour name alone confers no cargo.
* `market_routes.cc` matches demand to suppliers over actual road and
  foot connections with travel times, changes of mode, capacity and a
  time budget. `market_hall.cc` looks for room where loads change hands.
  `market_walk.cc` fits the approaches after the building pads are known.
* `market_arcade.cc` measures common stretches of those approaches.
  A public path can be one of the two. The arcade follows the bend, and
  a waymark that would stand in the passage moves to a post. The same
  intervals govern shelter and [paving](ground-contacts.md).
* `market_company.cc`, `market_freight.cc`, `market_motor.cc` and
  `market_turn.cc` give selected loads a body, a box, a vehicle and a
  possible way back. `provisions.cc`, `keeper.cc` and `hospitality.cc`
  let a player change the last part of the journey. `market_outing.cc`
  is a guided playthrough.
* `neighbours.cc`, `footfall.cc` and `guest_book.cc` take the shorter
  walk from travel cost through attention to a change in the place.

A scheduled load and a person you can see are different things. On
five surveyed 80 km worlds (seeds 123, 124, 125, 126 and 129) the
planner found 259 consignments and left 94 orders unfilled. The
survey produced 39 trading rooms, 21 local carriers, four working
pickups and 18 walks to fires. Three pickups could turn and get home.
Only selected orders have a visible journey at every stage. People
follow a timetable with local responses to the player. There is no
general simulation of a household budget, building labour or years
of settlement growth.

## Four readings of the same rules

The [small cosmos](../ideas/a-small-cosmos.md) asks for distinct places
that depend on each other. In this experiment a useful question is
which parts can disappear. Here are four readings from
`MOPPE_MARKET_TRACE=1` on local GPU bakes. The small landscape has 1024
samples across it, the others 4096. The counts can change with the
terrain recipe and backend.

| Seed | Width | Garden walks | Halls | Arcades | Supper walks | Loads | Unfilled |
|---|---:|---:|---:|---:|---:|---:|---:|
| 126 | 10 km | 1 | 0 | 0 | 0 | 0 | 0 |
| 123 | 80 km | 6 | 9 | 3 | 4 | 55 | 21 |
| 124 | 80 km | 3 | 8 | 1 | 5 | 58 | 15 |
| 126 | 80 km | 2 | 11 | 4 | 5 | 62 | 6 |

The most intimate meeting came from the first row. No port could
supply a market there. A kitchen and a garden were close enough to
make the walk worth taking. The gifts, their handling and the idea of
sharing a shelter are authored. The pairing, route, time of meeting
and fit of the shelter depend on the ground, the other orders and
what someone did on earlier visits.

### A test from the seat

Try the same exchange from the bank and from the seat. The camera
on the bank can make a fine picture even if the guest sees only the
back of their own head. From the seat, check that both faces and the
two handles stay in view. Let them part. Follow the flowers on the
map. Then leave along the water without going under the roof. If the
path has become impassable, the shelter took something away.

For focused checks build `moppe-tests` and run

```sh
./build/moppe-tests harbor_ market_ supper_ shore_ trail_bridge_ \
  rest_camera_ place_rest_ a_bench_clock map_search_
```

For a harder check, follow one whole round with
`MOPPE_MARKET_TRACE=1` and look for the actual return to the water
or garden. A convincing photograph of the pickup does not tell you
whether anyone can board it.
