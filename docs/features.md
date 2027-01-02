# Features and how to see them

The tour of what the game does, with the switches that stage each feature
for captures and recordings. AGENTS.md carries only what an agent needs to
build, test, and change the code; read this when working on a feature.

- **Outings.** Choose Outings on the welcome screen (`4`, or `Y` on a
  controller). In play, press `4` or use Menu then Outings. Pick a picture
  with the pointer, arrows or left stick. Play (`Enter` or `A`) takes you
  to the start. For two devices, use the same world and Wi-Fi. One player
  chooses Invite (`J` or `Y`); the other chooses Find friends (`Tab` or
  `X`), then Join on the highlighted outing. An existing room works too.
  Both games need the invitation extension. In Sun Clocks the first three
  bells the inviter rings become the other player's tune. On worlds with
  only a rally loop, Two Echoes uses two roadside gates and the finish.
- In the SDL game, the listener stays with the traveller as the camera
  pulls back. Turn the view to place a river or a passing bus in stereo.
  Walk downwind of a barn (`MOPPE_WALK=barn`) or into the conifers
  (`MOPPE_DEMO=forest`) to hear the high rush fall away. The forest
  quiets for the ferry's departure horn, a bus revving through a tight
  bend, and food frying in a nearby pan, then swells back over a second.
  The game synthesizes these sounds live. Try
  `tools/record camp.mp4 camp --audio` to capture that mix in stereo.
  Recordings remain silent by default. Set `MOPPE_SILENT=1` to skip
  opening the playback device and to silence speech for an SDL session.
  A recording with `--audio` still receives the mix directly.
- Open the vehicle menu with `` ` `` and press `T` to walk out into
  Sundköping (`MOPPE_DEMO=train`). The red line on the map runs once round
  the world via Björkheden, Ålstad Central and Lindås. The rails sit on
  a 1 m bed on level ground and rise for roads and water. The survey tries
  to keep spans within 12 m of the ground or water, taking a detour where
  possible. Deep valleys can require taller spans to keep grades within 4%.
  Switchback stairs connect the platforms to the street.
  Walk through an open shopfront to explore its ground floor. The camera
  moves to eye level at the threshold. `MOPPE_HOME=city MOPPE_OPENING=none`
  starts outside a KAFÉ when available. Walk inside and press `E` to order
  a Margherita. Carrying an edible mushroom unlocks a more filling pizza
  funghi with `Shift+E`. You keep your mushroom. After four seconds,
  press `E` to eat the pizza.
  Outside, tap `E` beside a pedestrian to say hello, then again for a tip.
  To high-five a multiplayer friend, stand face to face about 80 cm apart
  with your right hands free and both hold `Q`.
  Take a taxi to **Hotel** or start with `MOPPE_HOME=hotel MOPPE_OPENING=none`.
  In the lobby, press `E` to check in for the session. Upstairs, use either
  side door or hold `Ctrl+W` to crawl through the central vent. Press `E`
  in the suite to sleep eight hours or on the landing to return downstairs.
  To sneak upstairs without checking in, press `Shift+E` in the lobby.
  You have eight seconds to hide before Liv searches for sixteen seconds.
  Stay out of sight or hide in the vent. Press `E` after the round to return.
  Take a taxi to **Sports centre** or start with `MOPPE_HOME=sports
  MOPPE_OPENING=none`. On the indoor pitch, walk up to the ball and aim
  the yellow dots with the mouse. Click or press `E` to shoot at the teal
  goal. Alex guards the lane and attacks the orange goal. You have four
  seconds at each restart before Alex moves, or shoot to start play early.
  For **Last Leaves** online, join the same multiplayer room with `J` and
  walk onto the pitch together. Alex steps aside. Each friend moves with
  `WASD` and presses `E` to kick. Either can make the pass. The other can
  let the ball settle at their feet or shoot first time. Leave the pitch
  to return to solo play. Both games need the pitch extension (wire 44).
  For two players on one keyboard, press `Enter` on the pitch. Now Alex
  is on your side. Move with `WASD` and the arrows. Whoever reaches the
  ball first passes (`E` for the walker, `Enter` for Alex). The other
  player can meet the pass first time or trap it and shoot with their
  own key. Score together to bring the maple leaves down. `Backspace`
  gives Alex back to the computer. Record with `tools/record OUT.mp4 soccer`.
  Walk past the goal on the right into the skatepark. Press `E` to
  mount or step off, `W` to push, `A/D` to carve, `S` to brake and
  `Space` to jump. The hall needs two adjacent dry plots on the same street.
  The survey checks each terrace out to the street corners, leaving room
  for existing roads, trails and water. Facing shops on similar ground
  share a graded street bed. Look for zebra crossings between shopfronts.
  Cars follow the paved blocks, yield to the player across both lanes at
  crossings, brake for the vehicle ahead and take wet roads more slowly.
  More pedestrians walk at commuting hours and fewer come out in the rain.
  Press `M` to expand the map, `Enter` for the atlas, then `Enter` again
  and type `alstad` to find the other city.
  `Tab` sets a waypoint there. `Enter` centres the station on the map.
  Right-click the station on the atlas to jump there.
  Stand under the platform canopy and press `F` to skip to the last five
  seconds of the wait in solo play. `F` boards during the 12-second stop.
  Press `Tab` twice for the window seat in the first coach. Look around
  to see the cabin or watch the country go by at up to 144 km/h. `F` steps off
  at a station or requests the next stop in transit. Press again to stay on.
  Where there's room for a ferry, `MOPPE_DEMO=lift_bridge` frames the
  water crossing 16 seconds before the boat passes under the raised span.
- Where the lift has two dry landings, the passenger ferry shuttles between
  Sundvik and Björkön. Press `` ` `` then `B` for Sundvik (`MOPPE_DEMO=ferry`)
  or search the map for `ferry`. Stand at the shore end of the jetty and
  press `F` to skip the wait in solo play, then `F` to board. `Tab` switches
  between the bow and outside views. Press `F` underway to request the far
  shore, again to stay aboard, or alongside to step off immediately.
  Sundvik opens at 06:00. Its board marks the last departure that can
  leave by 18:00. Björkön takes passengers home all night. The crew keeps
  the same sailing slots under the railway lift even after boarding closes.
  Try `MOPPE_DEMO=ferry MOPPE_CLOCK=19` with `--world-size 10 --seed 123`.
  She is *Björkö*, a fifties double-ended canal ferry
  (`tools/figure/ferry.py`, `models/ferry.blend`): a white riveted hull
  over a black boot-top, a varnished saloon, a wheelhouse looking both
  ways, and a mast the game stretches until the closed span must lift for
  it. Riders sit mid-bench at the end she was heading for when they
  boarded and step off over her gate onto the end of the jetty. A skipper
  and a local ride with her within 160 m. When you stay ashore, the local
  waves back towards the jetty after the horn. Nearby, the wind and river
  stay softer until the local lowers their hand. `MOPPE_DEMO=farewell`
  frames the bench half a second before the wave on the same seed.
  She rides the swell, squats
  under way, and trails a wake. Beyond 450 m she is a dozen boxes.
- [Ways home](../plan/ways-home.md) tracks the trips behind these choices.
  Look across the valley from a public road for the radar dishes.
  The workshop seeks a dry hillside with a view from another bend and
  a clear drive to a forest track or country road. Where none fits,
  it stays by the old trailhead. Its five bays house the pickup and take
  overflow when the tractor cannot find a farmyard, the jeep a pull-out,
  the Caddy a camping spot by the mooring or the rally car a grid.
  The Falu-red fire station looks for a clear run onto a country road
  and falls back to the old yard. The rest of the fleet
  is distributed across thematic places in the world (and always reachable
  instantly from the `` ` `` vehicle menu): boat and jet ski moored at the
  landing jetty, snowmobile on the broadest high snowfield, mountain bike at
  the top of the trail climb, Long John outside a lived-in farmhouse, police
  car on roadside patrol along the bus loop, ice cream and garbage trucks by
  hamlets and roads (service vehicles without a safe stop share a row
  outside the trailhead), harvester and crane truck at a forest landing,
  bush plane and helicopter at a remote graded valley **airfield** (runway +
  helipad), survey
  shuttle at its remote **launch site**, and a **NASA Space Shuttle
  Orbiter**, Discovery at 0.45 scale (`tools/figure/nasa_shuttle.py`,
  lofted like the police car; its doors, arm, rudder, elevons, and gear
  are assemblies of their own about the hinges the model marks), standing at
  its own remote **NASA LC-39A** launch complex
  (level concrete flame-trench apron over cut-and-fill earthworks,
  orange-and-grey Fixed Service Structure gantry, White Room crew-access arm,
  and four lightning masts). Hold `E` for full RS-25 main engine burn with
  Mach-diamond exhaust plumes and launchpad deluge steam, climb through the
  3D clouds into the darkening stratosphere with `Space`, toggle the
  clam-shell payload bay doors and Canadarm with `R`, and descend with
  `Shift` (landing gear deploys automatically near the ground).
  `MOPPE_DEMO=spaceship` and `MOPPE_DEMO=nasa_shuttle` start on their pads.
- The Programming House above the garage shares the sauna's indoor view.
  In adventure mode, cross the threshold to lift the roof and dim the
  surroundings. Orbit and zoom as outdoors. The balcony and rooftop deck
  stay outdoors. Start inside with `MOPPE_DEMO=programming_house_inside
  MOPPE_OPENING=none MOPPE_POINT=1`.
  The radar house has five computer views. Stage one with
  `MOPPE_TERMINAL=radar|ops|shell|snake|games`. In **Ops** (`2`), click a fire or
  companion or use Up/Down to track it. Range and bearing are from the
  station. When tracking a fire, the crew list also shows each player's
  distance to it. The local map pin follows the lock until you replace it,
  arrive, lose the signal or clear the lock (`Backspace`).
  In **Shell**, choose `jobs` to see field missions. Run `job bus` to
  intercept a bus, `job grove` to find edible mushrooms, `job flight` to
  reach a flight base or `job census` to visit two herds. Follow the pin,
  then run the census command again for your second herd. Discoveries
  count for this world, and `NO SIGNAL` means there is no target in range.
  **Send pin** (`Enter`, or `dispatch` in the shell) sends the current
  position of any locked radar contact to the crew's phones. Open the phone
  (`C`) and choose **Respond** (`Tab`) to set a waypoint at the latest pin
  and radio back your vehicle. Only the recipient can change their route.
  **Report** sends station conditions; `message <text>` sends a custom
  bulletin. With no crew these go to your own phone. The dish controls,
  bay door and alarm are local. Recall moves your own bike.
  The clock and six-hour forecast (`time` and `forecast` in the shell) are
  read-only. The furthest-ahead clock leads, including when a player rests.
- A Swedish police saloon (polisbil, a 1990s Volvo 850,
  `tools/figure/police_car.py`, lofted like the Caddy from the shared
  `tools/figure/bodywork.py`) patrols along the main paved bus loop road: white, with
  blue wings and rear quarters, POLIS across the bonnet and front doors,
  and Stockholm's arms on the rear doors. `Space` switches the blue lights
  on and off (the two domes on the red roof bar turn half a turn apart)
  and `R` the headlights. `MOPPE_DEMO=police_car` starts at its wheel with
  the blue lights on.
- The glassbil, an ice cream van on the pickup chassis, serves from
  a hatch under a striped awning. Space spins the cone faster and
  pops confetti. Use MOPPE_DEMO=ice_cream_truck to try it.
- `MOPPE_DEMO=plane` starts at the controls of the bush plane. It flies as
  `mov::Helicopter`. Its Blender model (`tools/figure/plane.py`) has a
  lofted fuselage and a separate propeller.
- Rain leaves the ground wet for hours. Puddles gather in the wheel
  ruts of gravel roads, halve every two hours once the rain is over
  (`WeatherTimeline`), and lie on misty mornings too. They mirror
  the trees and sky on screen (`PostPass::mirror_puddles`).
  `MOPPE_WETNESS=1` keeps the road wet under any sky, as does `tools/moppe-studio sky --wetness 1`:
  `MOPPE_WETNESS=1 MOPPE_WEATHER=clear` with
  [the forest road's shots](../tools/forest-road.shots).
- Bay stripes are cut into the 5-bay trailhead garage's level concrete slab
  and apron. Both trailhead garages have recessed glazed windows, folded sheet
  roofing, gutters, and solid wall/lintel/roof colliders. Their siding
  and the farms' timber, slate, shingles and stone use repeating albedo and
  slope tiles. Both filter with distance. The tiles are authored in
  `tools/figure/building_textures.py`. Farm walls, floors and eaves carry
  baked ambient visibility, with a separate bake for roofless ruins. The
  trailhead structures and launch complexes trace their static geometry once
  on load.
  Overcast light (`MOPPE_WEATHER=overcast`) makes the falloff from a
  doorway into the building especially easy to see.
- On Steam Deck and other SDL gamepads, press **View** (Back) on foot
  or in a land vehicle to toggle the
  [adventure cursor](steam-deck.md#playing-and-graphics).
  Aim with the left stick, look with the right, and zoom with the bumpers.
  A selects, B backs out. On foot X scans and Y opens the pack.
- Game controller: left stick drives and steers; right stick looks around
  (on foot it turns the hiker, riding, driving, or gliding it swings the
  view about the way ahead, which it comes back round to once let be and
  under way; the mouse does the same); right trigger boosts; `A`
  deploys the glider or restarts; `B` mounts/dismounts; `X` cycles the camera;
  and `Y` boosts, flares, or skips the opening. On foot the left shoulder
  hangs the hammock and the right lights the fire. Click the left stick for
  equipment, or the right stick for vehicles. Aim with the left stick or
  step with the D-pad. The bumpers change groups, `A` confirms and `B`
  backs out. The D-pad also navigates Terrain Lab. Xbox, PlayStation,
  and compatible MFi controllers use this layout.
- Press `X` or `Y` in play to open **Dress**. Select a portrait or press
  `G` to cycle through Hiker, Gardener,
  Santa Claus and Elf. Press Enter to play as the selected character.
  With Santa selected, press `C` to watch him summon a snowstorm
  with tumbling presents and carrot-nosed snowmen.
  Any key or click skips the eight-second scene. For captures use
  `MOPPE_CUSTOMIZER=santa`, or play directly with `MOPPE_AVATAR=santa`
  or `MOPPE_AVATAR=elf`.
  The local date at launch sets the starting season. Override it with
  `MOPPE_SEASON=spring|summer|autumn|winter`. From March to May the Hiker
  wears a flower on a cream cap and a green shirt. June to August brings
  a teal cap, sunglasses and a gold shirt. September to November brings
  rust and a pine cloak. December to February brings a navy cap, blue
  jacket, saffron cloak and red scarf. The default outfit follows the
  season until you change it in Dress.
  Birch and oak drop their leaves in winter. The leaf clusters grow
  daily through spring (the spring override starts on March 1). Spruce
  and pine keep their needles. Compare the same lowland stand with
  `MOPPE_SEASON=winter MOPPE_WEATHER=overcast` and `MOPPE_WEATHER=storm`:
  low branches shed snow between storms, while the upper slopes hold it.
  Under trees, uneven snow reveals the brown forest floor.
  Sheltered terrain has a dusting of snow
  with more at the edges of the roof.
  All four Hiker looks are available year-round under **Outfits**.
  The last tile, **Hiking**, pairs a pine jacket and sand trousers with
  a terracotta cap, honey scarf, rust cloak and olive pack.
  On foot near alpine snow, the hiker reaches for the straps and pulls
  on this outfit as the pack settles. The previous look returns below
  the mountains. Choosing clothes in Dress overrides the automatic change
  for the rest of that climb. Winter snow in town does not trigger it.
  Switching characters keeps the hiker's wardrobe and skin tone.
  Under **Who**, **Size** steps through Tiny (1/8), Small (1/2),
  Normal, Big (2x), Giant (5x) and Giant (10x). All four can use it. The
  camera, figure and personal fleet change together. Shared transport,
  the school bus and the crane truck stay full size. Steps, jumps, stride
  and collision shapes follow the character. Cars and bikes resize their
  tyres, axles, springs and steering. Oversized machines need room
  outside the garage. For captures set `MOPPE_AVATAR_SIZE` to `tiny`,
  `giant` or `10x`.
  Gardener wears a wide felt hat, round blue shades, a belted black dress
  and a waist bag. For Gardener, Santa and Elf, the **View** row and
  `R` cycle between full length, portrait and back. Drag to orbit. Press Enter
  to finish or Tab to change vehicles. A character change keeps your position
  and the hiker's clothing choices. For captures set
  `MOPPE_AVATAR=gardener` or `MOPPE_AVATAR=hiker`.
  The separate [Dārzs garden planner](garden.md) opens with Gardener.
- In **Dress**, choose the hiker, then **Clothes** or **Face**.
  Tap a garment or drag it onto
  the figure. Drag the figure to turn, tap the die to shuffle, or use
  the curved arrow to undo. The heart keeps up to eight favourites in
  **Saved** for this session. **Ride** opens the vehicle and paint choices.
  For the hiker, use up and down to pick a row, left and right to
  change it and `R` for a random look. Skin, hair, cap, facial hair and
  eyewear bring the camera close. The backpack turns the hiker round.
  Choose Long hair or a Pine, Rust or Saffron cloak to see the wind
  catch the outfit. Rain and swimming wet the fabric. It dries as
  you travel. See the [animation studies](animation.md) for staging.
  Under **Hair & Hats**, step left from Trail cap for the Yule hat.
  Its pompom bobs as you run and it fits over the motocross helmet.
  Choose another style to take it off. For captures use `MOPPE_HAIR=yule`.
  Choosing a cap colour puts the cap on. The eight outfit palettes leave
  the build, hairstyle, facial hair, neckerchief and glasses alone.
  `MOPPE_CUSTOMIZER=1` forces the screen even on a capture run,
  `MOPPE_CUSTOMIZER=vehicle` opens the other tab and
  `MOPPE_CUSTOMIZER=off` skips it. `MOPPE_CUSTOMIZER_DEMO=1` stages a
  broad hiker with swept copper hair, sunglasses and a honey-coloured
  neckerchief beside a red pickup.
- Desktop play opens in the raised point-and-click view. Aim with the
  tip of the compass needle. Its centre turns gold over actions and
  red when an action is blocked. A pale ring follows the slope under
  the mouse. Click to walk or drive. Double-click on foot to run.
  The destination glows gold. Moving a gamepad or switching to mouse
  look hides the needle.
  Click a vehicle, mushroom or nest with eggs. The camera turns and
  zooms in. The hover name clears when the action wheel opens. A pair
  of choices shows both names. Larger wheels name the highlighted action
  in the centre. Arrows or the D-pad select by direction. On a wheel with
  more than four actions, press again to move one step farther around
  the rim. Choose the top icon to walk over and act, the glasses for field
  notes or the footprints to walk there without acting. On foot, click
  any vehicle and choose **Tow** (loop and arrow) to walk up
  and pull it, even if it still floats. Press `F` to let go.
  A poisonous mushroom only offers inspection and a
  walk. Right-click backs out. WASD takes over on the move.
  Click the hiker or press `I` on foot to open the pack. Tap an item or
  use arrows to preview it. The gold action (`E`) uses it where you were
  standing. A snowy hill or frozen lake shows where other gear works.
  A gold triangle marks gear you can use here, a green check what you
  wear. The bottom row opens Letters, Basket and Market. A nearby seat
  adds **Sit** there. Basket appears after your first find. Pick a picture
  to see the species and count, then **Market** for its buyer. Only
  **Sell 1** trades anything. Back retraces your steps.
  The top-right × goes back to play without equipping a preview.
  A controller, a line in the water or a load in hand keeps the dial.
  Click open water for **Cast** or **Fill canteen**. The hiker
  walks to a bank if needed. Shallows can still fill an empty bottle.
  Click the float when it dives or click **Strike!** at the bottom.
  Choose the matches in the pack to light a fire. Bring fish, eggs or
  mushrooms and click a fire or lit beacon for **Cook**. Click the pan
  to turn the food, then to eat. From farther away, inspect the meal
  or walk back to the pan. Click a bare trunk and choose **Hang hammock**.
  The first tree wears a gold band. Hover another marked trunk to
  preview the cloth and its span. Click it to walk over and hang the
  bed, or right-click to cancel. Click a hung hammock to lie down.
  Click again to get up. The on-screen prompts are buttons too.
  [Try the cast](adventure.md#a-place-to-stand-and-a-place-to-cast)
  with the staged bank and manual controls.
  **Letters from Signe** offers four little stories to carry with
  or without close-ups. Your actions write the reply. Try
  `tools/record OUT.mp4 cork`, `pan`, `dawn` or `postcard` for the films.
  See [Letters from Signe](adventure.md#letters-from-signe).
  Drag with the right button or use the arrow keys to orbit. On foot,
  Shift + right drag or a middle drag pans across the clearing. Walk
  a few steps and the view stays put. Click farther away and the
  camera pulls back and leads the hiker. A manual composition holds
  through changes of pace until the hiker reaches the outer margin.
  Scroll for a closer or higher
  view. Hold the left button on the ground and sweep to guide the
  hiker. Reach farther ahead to run, bring the pointer close to walk,
  or hold Ctrl to crouch along a route. Release the mouse to finish at
  the last spot.
  Foreground branches part over the hiker. Tab cycles through cameras,
  and L switches between point controls and mouse look. `MOPPE_POINT=0`
  starts with mouse look. Staged walks and rides keep their scripted
  cameras unless explicitly launched with `MOPPE_POINT=1`.
  On a land vehicle, aim at a road for **Follow road** and a pair of
  chevrons. Click to merge and follow through bends and junctions.
  Click farther up or down the road to choose a direction. The rider
  keeps right on wide paved roads and slows for bends. Outside a
  guardrail, the rider can follow the verge to an opening. At the end
  of a road the rider brakes. Press **1** for **Amble**, **2** for
  **Cruise** (the default) or **3** for **Brisk**. During a ride, tap
  the gold chevrons at the bottom of the corner map to cycle through
  the same paces. Each rider keeps their choice across stops, new road
  clicks and trips from a fingerpost or the atlas.
  Hold full throttle with the steering centred above 10 km/h to use
  the same road guidance without a click. Release the throttle, steer,
  brake or boost to take over. The gold line and chevrons move into
  the passing lane and back with the rider. Watch the corner map for
  **Following traffic**, **Passing** and **Merging back**.
  Click away from the road for a finite destination. Hold and sweep
  over the ground to keep riding toward a moving target. Pull farther
  away to accelerate. Drag ahead along the road you're on to follow
  its bends and pass slower traffic. Sweep off the road to steer freely
  again. A brass pin marks the target. Gold dots show
  the checked route and pale dots trace a turn still being tested.
  The local rider looks for slopes the machine can climb without jets.
  The corner map reports **Finding a way**, **No clear route** or
  **Turning around**. A bike sent back across a bridge brakes straight
  and paddles round. At low speed you can do the same with Shift and
  the handlebars.
  Release to stop at the last target, even on a road. Click the road
  beside the vehicle for **Stop here**. The rider brakes and moves
  right where there is room. Click the stopped vehicle to step off.
  Looking around keeps the route. WASD or pulling a wheelie takes over
  immediately. Starting another sweep cancels the old route even if the
  new gesture begins above the horizon.
  Smaller cars can make a three-point turn. Once you let go of the
  pin they can also reverse to park. They brake for obstacles behind.
  Click a **fingerpost** or select its Q caption on foot. Hover over
  each place to see the route on the map. The gold **Ride to** button
  sets off straight away on a land vehicle. **Ride near** gives the
  distance left on foot from the last reachable road. You can also
  open a name for details or choose **Show on map** to keep the route
  and pin. Use the arrow keys, scroll wheel or stick to browse. WASD
  takes over. The rider gives way to buses, other players and animals
  crossing the trail. When the lane clears, the rider resumes the route.
  Click visible ground all the way to the horizon. The hiker or rider
  plans each leg as the ground comes into range. A wide bog, a tight
  turn or a steep slope may still need an intermediate click.
  See [Adventure view](adventure.md).
  `tools/record OUT.mp4 scan` starts in `MOPPE_POINT=1`, taps Q, sweeps
  across the bike, corrects the aim and clicks to walk. `--control`
  replaces that gesture. See [WebGPU capture](web.md#matching-native-captures)
  for matching Vulkan, Metal and browser takes.
  `tools/record OUT.mp4 point` stages the hiker and motocross near
  a mushroom patch. `tools/record OUT.mp4 cruise` clicks from the
  verge onto the bus loop. `tools/record OUT.mp4 pace` rides the bends
  on the reference loop, switching from Cruise to Brisk at 9 s and Amble
  at 14 s. See [measured speeds](adventure.md#road-pace).
  Set `MOPPE_CRUISE_MACHINE` to the name of
  any land vehicle in `machines.inc`, such as `jeep`, `mountain_bike`
  or `caddy`. `tools/record OUT.mp4 sweep` takes the bike off
  the road again, steers between trees, stops and hands back to WASD.
  `tools/record OUT.mp4 post` reads the boards and follows the paved
  road to Aspkrog. Use
  `MOPPE_CRUISE_MACHINE=foot` for the walking and map version.
  `tools/record OUT.mp4 guidance` rides the first turn from the trailhead
  toward Altorp (seed 123, 80 km). Set `MOPPE_DEMO_GUIDANCE=2` or `3`
  for the later turns, or `0` to start at the trailhead. The gold card
  reads the nearest board on the chosen exit. `MOPPE_GUIDANCE_ICONS=1`
  leaves just the arrow and [map symbol](adventure.md#route-prompts).
  `tools/record OUT.mp4 junction` clicks the other board at the second
  turn. Click a chevron or its name to change course, or leave the
  gold route alone to continue.
  `tools/record OUT.mp4 pull-over` takes the mint bench offer. Once
  parked, click the road or the gold **Resume** chip to rejoin the trip.
  `tools/record OUT.mp4 arrival` follows the last bend into the village.
  Two notes and a gold tick announce the name. Follow the widening rings
  to the parking spot. Step off to see the next nearby place on the map.
  `tools/record OUT.mp4 lake-arrival` rides the last reach upriver. As the
  banks open out, the lake gets its name and the pilot ties up at the pier.
  `tools/record OUT.mp4 reveal` starts farther upstream. Compare `reveal-plain`
  to see the same pilot without the wider view and gentler throttle.
  Carry **A name on a sign** and stop at a place you chose on a
  fingerpost to write a postcard. The `postcard` film follows the
  same journey as `post` with a travelling camera.
  `pace`, `post`, `postcard` and `sweep` use seed 129. Use `-- --seed N` to
  try them elsewhere. The boards and available roads vary by seed.
  Stills and planned recordings leave the remembered seed unchanged.
  [Editing a gameplay reel](reels.md) shows how to film the sign,
  take over the steering and pull over in one shot, with separate
  recordings for landscape and portrait.
- **Rally.** Pick the rally car in the vehicle menu to start under the
  checkers on a 9.6 m wide gravel loop. Hold `W` for automatic steering
  and braking. Steer or use turbo to take over. Follow the blue posts
  and watch for orange pennants at tight bends. Cross the gate again
  for a lap time. Search the map for `Rally` to return to the start.
  Worlds without a suitable site keep the car at the garage.
  Launch directly at the grid with `MOPPE_DEMO=rally-start`.
  `tools/record OUT.mp4 rally` drives with the same throttle assist.
- **Motocross circuits.** The Motorcycle Association builds race loops
  off its old trail wherever the survey and local dues allow.
  Look for orange checkered flags on the map. On the motocross bike,
  click a flag or its name and choose **Ride to**. Follow the road to
  the named fingerpost, then the dashed circuit to the turnoff. The
  solid orange loop is the timed course. On foot, click the post to
  walk the same trail. You can also search by name or `downhill 1`.
  To launch at a gate instead:

  ```sh
  MOPPE_DEMO=downhill-start ./build/moppe.app/Contents/MacOS/moppe --seed 123
  ```

  Hold `W` to follow the racing line at about 60 km/h. Steer to take
  over. The jets are optional. Cross the checkers to start the clock,
  take off between the orange pennants and aim for the short blue posts.
  Roll the tabletop, doubles and triples or carry speed to clear them.
  Follow the banked turn into the whoops and shorter uphill jumps.
  Crossing the same gate finishes the lap and starts the next one.
  Leaving the course cancels the attempt. Each rider has a separate
  lap counter and personal best for each track in this world session.

  **Two echoes.** In autumn, on a bike circuit with at least two jumps,
  match your first lap within two seconds at each of three places: the
  first and last blue landing posts and the finish. A copper leaf joins
  each gold one you match. Release the throttle and jets within six
  seconds of matching all three to let the leaves go. Keep riding for
  ordinary lap times. Try `MOPPE_SEASON=autumn MOPPE_DEMO=downhill-start`
  with `--seed 123 --world-size 80 --terrain-resolution 4096` on desktop.
  Join the same room with `J` and ride the same circuit. On lap two,
  **Friend** means you are matching another rider's first lap. The first
  set of times received before the first blue landing stays fixed, even
  if they leave. Otherwise you answer your own lap. Riders can pass through
  each other during the timed ride. Each rider sends only
  their own splits (wire 46). Record with `tools/record OUT.mp4 two-echoes`.

  ```sh
  tools/record /tmp/approach.mp4 downhill-approach --seconds 12
  tools/record /tmp/lap.mp4 downhill --seconds 115 --sound full
  MOPPE_RIDE_CAMERA=lip tools/record /tmp/air.mp4 downhill --start 4 --seconds 3
  MOPPE_DOWNHILL=2 tools/record /tmp/long.mp4 downhill --seconds 28
  ```

  `MOPPE_DOWNHILL` numbers the lines from 1. `MOPPE_RIDE_CAMERA=ridge`
  tracks the hillside from above. The available runs, lengths and jump
  positions vary by world. See [the club survey](trails.md#club-downhills).
- On the Motocross, hold `Space` for unlimited jump jets. Tilt the thrust
  with `W` or `S` and release `Space` to cut power. The trigger on a pad
  still gives proportional thrust.
- Wheel spray, leaves, landing dust and hot jet embers follow their own
  arcs. `tools/record OUT.mp4 ride --seconds 6` shows the trail and the
  jet. `snowmobile` shows the lit powder kicked up by the track. Use the
  default graphics preset for both. The low preset skips vehicle effects.
- The controls guide opens once after the intro. Choose **Okay** or press
  Enter to play. Reopen it through Esc → Controls. Scripted captures skip
  the guide unless `MOPPE_SHOW_CONTROLS=1` is set.
- Play begins behind the hiker, on foot beside the bike and facing the
  yard at Fukušima when a driveway fits. The bike points toward the road.
  The 4 m drive turns from the lane to face the yard where the banks
  allow. The atlas can start or finish a ride along a private drive at
  Fukušima, Kalna garden, **Radar** or the fire station. Each joins
  the public network at its own turnoff. Search
  for **Kalna garden**, ride to the gate, then search for **Fukušima**
  to come back. A walker can follow the path beyond the parking spot.
  Worlds without a suitable drive and explicit `MOPPE_HOME=trailhead`
  starts use the old yard.
  In direct control, look around
  with the mouse or hold
  the arrow keys to turn and tilt the view. The arrows also work while
  riding and when `L` releases the mouse. `W`/`S` walk, `A`/`D` strafe,
  `Ctrl` crouches, `Shift+W` sprints and `Space` jumps.
  `Tab` (or `F5` when not using multiplayer voice) cycles through chase,
  front and first person. `F` near a vehicle gets in or out. Walking
  and riding each remember their last camera.
  Hold `O` on foot to look through the spyglass. Use the arrows to aim.
  Stand within 1.6 m of an old fire ring or a campfire you put out.
  Look down and centre the tinder until the gold bar fills. Full sunlight
  takes 5½ seconds. Low sun, cloud and damp ground slow ignition. Rain,
  shade or looking away resets the bar. Staring at the sun instead warns
  you, then costs health and leaves a fading blind spot. The spyglass
  makes injury faster. Never look at the real sun through a spyglass.
  The gaze and walking direction turn together
  (`Walker::heading`). The head leads the chest round, and beyond
  about seventy degrees the feet step round too. During a fast spin
  the feet keep turning the same way. Under way the body turns at a
  bounded rate and banks into the turn (`Walker::facing`).
  `gait_timing` shares a distance-based stride between simulation and
  animation. Each boot finds its own support on the near terrain triangle,
  a floor, ice or a step. The pose is solved around the player so even
  small breathing movements survive far from the map origin.
  At a walk the sole rolls from heel to toe. At a run both feet leave
  the ground between contacts, the heel folds up early and the arms
  pump opposite the knees. Jumping keeps the lead leg, opens out on
  descent and compresses the stance on landing. The pack rides on
  the shoulders and the neckerchief swings on starting and braking.
  Stand still for about six seconds (three in the creator) to see the
  hiker reach for a shoulder strap and pull the pack up. A soft contact
  shadow follows each boot. With terrain shadows enabled the joints
  also cast a moving silhouette.
- Walk into chest-deep water and the hiker starts swimming. Move as on
  foot for a front crawl, or stop to tread water. Hold `Shift` to dive;
  release it to swim level underwater. Hold `Space` to rise (on a
  controller, left trigger dives and right trigger rises). At the
  surface the swimmer follows the waves; in a river the current carries
  them. Swim into the shallows to stand again. `tools/record OUT.mp4 swim`
  follows the swimmer from beside the bank, down and back up;
  `MOPPE_WALK_CAMERA=eyes` records the same swim in first person.
- The following camera (`game/chase_camera.*`, placed for each way of
  getting about by `GameSession::camera_rig`) is a boom swung about a
  point on the subject. Looking up lowers it below the subject and in
  close over the ground (the ground shortens the boom rather than lifting
  the camera), looking down lifts it nearly overhead. Riding, driving, or
  gliding, the look swings it all the way round and it stays where it is
  put, beside the machine at any speed; once the look is let be (sooner
  after a glance than a long look aside) and while the machine is under
  way, it eases back behind (`settle_look` in game_session.cc).
  `W`/`A`/`S`/`D`, `E`, and `F` are QWERTY key positions on every layout
  (on Dvorak, `,` `A` `O` `E`, `.`, and `U`); the other letters go by
  what they type.
- [River lake landings](shore-centers.md#river-lake-landings): `tools/record
  landings.mp4 landings` visits three piers. Add `--start 9` for the next three.
- **Viken**, a [walk to a discovered cove](shore-centers.md). With
  `MOPPE_SHORE_PLAN` set to the survey's plan, use `MOPPE_WALK=shore:trail`
  for the fork or `shore:seat` for the waterside bench. Where the ground
  allows, `shore:tree` starts by a curved seat beside the path and
  `shore:launch` at a pier with a skiff. Add `MOPPE_WALK_START_ONLY=1`
  to take control. Press `E` to sit or `F` to board. The pier wears
  according to the time it takes to bring a board by road and path.
  Compare `MOPPE_SHORE_CARE=tended` with `MOPPE_SHORE_CARE=remote`.
  On the latter, `shore:mend` leaves a spare at the foot of the pier.
  Press `E` to pick it up and `E` at the far end to fit the last board.
  Try `MOPPE_WALK_CAMERA=mooring` for the view from the water.
  If a household can supply the pier by water, `shore:home` starts
  at its door and `shore:yard` by its skiff. Try `shore:guest` for
  the seat facing the workbench under the eave. Follow the [crossing
  survey](across-the-lake.md) from the woodlot to the working pier.
  On a worn landing with a supplier, `shore:delivery` takes the board
  from the bench by skiff. `shore:return` brings the boat home again.
  Use `MOPPE_WALK_CAMERA=freight` for views from both banks.
  Set `MOPPE_SHORE_LEDGER` to a directory to remember a finished repair
  on a later `shore:visit`. Use `MOPPE_MAP=crossing` for the whole chart.
  Add `MOPPE_SHORE_TRACE=1` to a recording of `shore:trail` for the
  [journey player](shore-centers.md#from-fork-to-water).
  Try the [rock material study](rock-relief.md) with `MOPPE_ROCK=relief`.
- [Market day](market-day.md) follows herring and greens from water
  and garden to a scale, a pickup and a fire. **M**, then **Enter**
  on the atlas, finds `supper`, `flowers`, `bread`, `arcade` or
  `pickup to` if a place offers them. **E** takes or hands over a
  parcel, sits, waits or shares a meal. **F** rises or boards a pickup.
  **T** can ask a keeper still at home to cook the first delivery now.
  Try walking the same garden path twice, pausing near the middle.
  The neighbours may follow your line when you come back.
  `MOPPE_MARKET_TRACE=1` prints the survey. `MOPPE_WALK=market:round`
  follows a complete visit on a route with a ride home.
- Wood-fired sauna (`moppe/game/sauna*.cc`). Look for the wooden **Bastu**
  sign beside the bike at camp. Click it and choose **Walk to Sauna**.
  You can also press `M` near camp or along the path and select **Sauna**
  to see the route. The trail leads to the open end of the porch. Walk it
  yourself or take over with WASD.
  The planner looks for a reachable shore within 140 m of camp, allowing
  a walk of up to 165 m around the water. In a dry valley look for a
  woodland cabin. The travel wheel (`§` then `H`) still takes you there.
  At the lake, a level strip runs two metres beyond the porch and an
  eight-metre jetty leads to the swimming ladder. The adventure camera
  stays under your control on the approach and inside, even on the bench.
  On the porch, press `E` or click the door. Click the chopping block to
  split birch before going in.
  In the changing room the hiker hangs the pack on a free hook. Click
  the round-windowed door to enter the hot room. The stove takes a
  match and logs. Select the bench and hold forward to pass time.
  Get up and click the bucket to throw water onto the stones. A cold
  stove swallows water without much steam. Visitors share fire, wood,
  water and heat. On a controller, use the action button to choose from
  the whole room, then point the stick at an icon and confirm.
  As the roof opens, branches between the camera and the room fade with
  it. Trees beyond the room keep their silhouettes.
  Follow the ladder from the changing room to the loft,
  click a quilt to sleep, and use the ladder again to come down. Going
  outside retrieves the pack. Either porch seat looks over the water.

  `tools/record OUT.mp4 sauna-play --audio` walks that whole route with
  the game cursor and menus. The take projects each target through the
  current camera and clicks its option, waiting for movement and gestures.
  A missing action stops the take. For manual play on the same jetty use
  `MOPPE_WALK=sauna MOPPE_WALK_START_ONLY=1 MOPPE_POINT=1`.

  To start in the meadow, set `MOPPE_SAUNA_RIDE=36,-9,7.1,1.95` on
  `sauna-play`. The two pairs give the bike and parking spot in cabin
  metres, with positive X to the right as seen from the water and positive
  Z towards the jetty. Scout a clear approach on the chosen land first.
  These marks work on Yawl with `MOPPE_OROGENY=gpu MOPPE_ROUTE_GRAPH=1`
  and `-- --seed 316 --world-size 10 --terrain-resolution 1024`.
  The take uses the Ride menu, clicks the grass, waits for the bike to
  stop, steps off and walks onto the deck. It runs for 150 seconds by
  default. The ordinary `sauna-play` take still starts on the jetty.

  `tools/record OUT.mp4 sauna --audio` starts with a hot stove at dusk
  and hides the UI. Use `MOPPE_SAUNA_COLD=1` for the whole heating sequence,
  `MOPPE_SAUNA_PROFILE=1` for a side view, `MOPPE_SAUNA_LOFT=1` to stay
  the night (`only` skips the bath), or `MOPPE_SAUNA_COOL=1` to linger on
  the porch afterwards. With `MOPPE_SAUNA_COOL=only` the hiker walks
  straight to a chair. Use `left` or `right` instead of `only` to choose
  the chair for each player in a shared take. For a dolly shot set `MOPPE_SAUNA_DOLLY` to two
  comma-separated marks. Each gives seconds since the start of the visit,
  eye XYZ, target XYZ (metres from the cabin origin) and vertical lens angle
  in degrees. For example, try
  `MOPPE_SAUNA_DOLLY=2,-1.2,1.22,7.38,-2.62,1.03,2.7,30,15,-2.42,1.12,5.08,-3.39,.94,2.89,29`.
  The camera holds before and after the marks.

  For close-ups in `sauna-play`, set `MOPPE_SAUNA_INSERTS` to a quoted
  list of such pairs separated by semicolons. Use successive intervals
  on the visit clock. The player keeps picking through the ordinary
  game camera. Only the recorded view cuts to the second camera, with
  the HUD hidden, for the exact interval between each pair of marks.
  Gaps return to gameplay. See [Sommarkväll](../film/README.md).
- **Indoor water park.** At Hola Sauna walk through reception to the two
  sets of pool steps. Press E on the landing for Coral Comet or Blue
  Lagoon. T takes the shorter Rocket Rush or Lime Lightning route.
  Both routes share the final plunge. E gets you back onto the deck.
  Stage the left landing with MOPPE_WALK=flume and MOPPE_WALK_START_ONLY=1.
- **[Hola Sauna](https://holasauna.com)**. Open the travel wheel with
  `§` or backtick and press `L`, search the map for `Hola Sauna`, or
  follow the driveway sign where a road fits. Press `E` by either stove
  to throw water on the stones. `tools/record OUT.mp4 hola` walks from
  reception past the plunges into Sauna 01. See the [Blender kit](riga.md#edit-hola-sauna).
  - Hola keeps the best outlook open as a common. Within a 320 m walk
    the survey favours former clearings and the edges of stands, weighs
    the cut and canopy at each footing, and looks for a swimming pier.
    If none of the sites fit, the common stays unbuilt. `tools/record
    OUT.mp4 hola-common` shows the common and the garden. For the same
    opening views, set `MOPPE_HOLA=terraces` to build on the common or
    `MOPPE_HOLA=original` for the level prototype. `hola-bank` follows
    the settlement instead.
  - Set `MOPPE_WALK_CAMERA=arrival` for the [film](../film/README.md#hola-sauna)
    entrance, walking from the parked Caddy instead of opening overhead.
  - The garden is a playground (`moppe/game/hola_play.cc`). Click a
    fixture to walk over and use it. When it does more than one thing,
    a dial asks which. On foot, `E` and `T` do the same two things.
  - Climb the steps of either cold plunge and slide in, or jump in with
    a cannonball. Press `T` in the water to splash. The prompt counts
    your seconds in the cold. Three can sit in each plunge.
  - Each of the four showers runs warm and steaming or ice-cold. It
    turns itself off after a while.
  - Press `E` at the clock between the plunges to start its red hand,
    and again to stop it and time a dare. `T` resets it.
  - On the round stage, spin the arrow to pick someone on the sofa. The
    chosen seat glows. You can also spin from your seat, or throw
    confetti from the stage.
  - Light the stone lantern, pour tea or iced lemonade at the tea bar,
    and roll a pair of dice at the long table.
  - Lie in a hanging lounger or on a daybed, or sit on a bench in any
    yurt. A seat a companion is using isn't offered.
  - `tools/record OUT.mp4 hola-play` stops at each game in turn.
    `MOPPE_HOLA_STOP` selects the first stop (0–10). To click a shower
    and choose the icy setting on its dial, run with
    `MOPPE_HOLA_STOP=1 MOPPE_WALK_START_ONLY=1 MOPPE_POINT=reel`.
  - `tools/record OUT.mp4 hola-cove` films the protected shore, the
    walk from the Caddy and the baths for [The Common](../film/README.md#hola-sauna).
    Run `tools/fetch-land` first for the 10 km lake.
- **Fukušima and Kalna on foot** (`moppe/game/riga_play.cc`). Open the
  travel wheel with `§` or the backtick key, then press `J` for Fukušima
  or `G` for Kalna garden. Both have map pins. Search for `Fukusima`,
  `Fukushima` or `Kalna` to navigate there yourself. Hover over
  a fixture in point mode to see what it does. Click it to walk over and
  use it, or walk up yourself and follow the prompt.
  - At Fukušima, enter from the river side. Press `E` at the iron hatch
    in the lounge to light the sauna. Press again to add a log. This
    stove has its own wood, heat and water supply, independent of Bastu.
    Go through the inner doorway and press `E` to sit. Hold `W` to
    speed up the fire and watch the bench temperature rise. Press `T`
    to throw water on the stones once seated. Cold stones give little
    steam. Refill the bucket with the same button when empty.
    In point mode, click the stones or the bucket to pour. Hold the
    clock to pass time, then release it to return to normal speed.
    Your basket waits by the door while you are in the hot room.
  - Press `E` at the DJ bus mixer to start or stop the music. Press
    `T` at the fire pit to light it or put it out. Use `E` to cook
    once the fire is hot and you have food. You can also click the pit
    to light it and click again once hot to fry your catch, eggs or
    mushrooms. Click the pan to turn the food and eat. Fill a canteen at
    the bar with `E` and drink with `R`.
  - Both sites have a hammock ready for use. Press `E` to lie down,
    rock with `A` and `D`, or hold `S` to slow the clock. Your own
    hammock stays where you hung it. At Fukušima you can also climb the
    treehouse steps and press `E` beside the upstairs mattress. Press
    `E`, `F` or `Space` to get up from a bed or bench.
  - At Kalna, press `E` at either tomato bed to water the vines.
    Heavy rain waters them too. Nap in the hammock or sit on the
    garden bench and hold `W` to pass time. Press `E` at a ripe plant
    to pick and eat a tomato. Water the vines for the next crop.
  - At Kalna's street gate, press `E` to lift the round cover and `E`
    again to turn the main valve. Close the lid with `R`. Fetch the 25 m
    hose from the freight container. Use `E` to connect at the beds or
    the playhouse workbench and `F` to turn the tap. Hold the left mouse
    button and aim at the soil, or hold `E` to spray ahead. Use `T` to
    put the nozzle down or return to the fitting and use `R` to
    disconnect. At the kitchen use `E` to fill the tub, `R` to wash the
    plate and `T` to drain. `tools/record water.mp4 kalna-water --audio`
    visits both hose taps and the outdoor kitchen. See
    [Run the water](riga.md#run-the-water) for the controls.
  - Click the sandbox at the playhouse. Drag the spoon through the sand
    and pause to lift it. Move the pointer over the bucket and release
    when the rim turns mint green. Drag the bucket to carry it. Hold the
    right mouse button to tip either tool and scroll to adjust its height.
    Click **Leave** or press `Esc` to step away.
  - Click the yellow digger or press `F` beside the sandbox to ride it.
    Point the gold ring at sand. Press and drag to a new spot, then
    release to tip the scoop over the mint ring. A quick click lifts
    a load and another click drops it. The on-screen buttons work too.
    Use the arrow keys or `WASD` to swing and lift the arm, `Space` to
    dig or tip. To build the castle alone, press `Space` to dig, `R`
    to fill the blue pail and `R` again to turn it over. Three towers
    raise the red flag. If you swing away after digging, `R` drops sand
    where you aim instead. The wheel adjusts lift. Click **Hand
    tools** or press `Tab` to switch to the spoon and pail on the same
    patch. The holes and piles stay put when you leave with `F` or
    `Esc`. Record a ride with `tools/record digger.mp4 kalna-digger --audio`.
    To start on foot beside it, use `MOPPE_WALK=kalna-digger` and
    `MOPPE_WALK_START_ONLY=1`.
  - Join the same room with `J` and both enter the sandbox. The operator
    digs with `Space`. The catcher slides the pail with `A` and `D`,
    drags it or presses `Space` to put it under the ring. When the rim
    turns mint, the operator taps `Space` to pour. The catcher presses
    `Space` to build. The operator can pass the seat with `Tab` between
    scoops. Either player can leave with `F` or `Esc`.
  - **The Little Country**: at Kalna, press `E` at the red pennant under
    the playhouse, left of the steps. Share one keyboard or have everyone
    in a companion session enter the same opening. One friend gets the
    digger and up to three ride. The operator can pass the seat with `Tab`.
    Ride with `←` and `→`. Tap `↑` to skim a bump or hold it to spring
    higher. In the air `←` dips the nose and `→` lifts it. Flag a lift with `↓`.
    `R` puts you back on the bank. Use `C` to see the whole sandbox.
    Swing with `A` and `D`, dig or tip with `Space`. The two ends have
    spare sand. Fill the cuts, grade the mountain, clear the castle arch,
    then ferry sticks from the stack to the mint line. The ninth plank
    makes a ramp. Hold `↑` as you climb it to jump the last gap, or set
    the tenth plank down for a level ride across. At the last drop,
    flag the bucket, lift with `Space` and set down on the far bank.
    The hose (`H`) comes on when everyone arrives. Keep building, press
    `Enter` for another round or `Esc` to return to the garden. To start
    on the bike use `MOPPE_WALK=little-country MOPPE_WALK_START_ONLY=1`.
    Film the crossings with `tools/record ride.mp4 little-country --audio`.
  - Press `E` at the slide's upper landing, a seat, a door or the
    wheelbarrow handles. Walk into the container or greenhouse.
    Roll the wheelbarrow with `W` and `S`, steer with `A` and `D` and
    press `E` to park. `tools/record yard.mp4 kalna-yard --audio`
    films the yard. `tools/record sand.mp4 kalna-sand --audio` shows
    two scoops followed by tipping the bucket out.
  - `tools/record sauna.mp4 fukusima-play --audio` films a 32-second
    visit. The camera moves from the hatch to the hot room at 3.5 s,
    the mixer at 11.5 s, the fire pit at 16.5 s and the hammock at 22 s.
    `tools/record garden.mp4 kalna-play --audio` films watering a bed,
    a nap and the harvest in 20 seconds. Both scripts cut between
    fixtures and use normal game controls at each stop. A missed action
    stops the recording and reports its time. See [Fukušima and Kalna](riga.md)
    to launch at either entrance, adapt the camera tour to your seed,
    or edit the models.
- Camp (`moppe/game/camp.hh`). On nearly level ground, find two trees
  with 2.6 to 6 m between their trunks and bare bark above head height.
  Birches are a good bet. Spruces tend to keep their low branches.
  Press `R` between the trees to hang the hammock and `R` beside it
  to take it down. `E` beside it lies down and
  `E` (or `F`, or `Space`) gets up; lying there the view looks up through
  the crowns, the mouse looks about, `A`/`D` rock it, and after a few
  seconds the hours run forty times as fast (one every three seconds; the
  clock shows over the prompt) until you get up -- holding `S` keeps them
  at their ordinary pace. `Tab` gives a view from outside that the mouse
  walks round. The hiker slips off the pack, sits, swings the boots over
  the hem and lies back. Getting up reverses this, even midway through
  settling in. The fabric, pillow and hiker share the same swing.
  `T` lights a fire a step ahead on dry, fairly level
  ground, and `T` near it puts it out. Sparks and woodsmoke follow the
  breeze. Stepping into your campfire or a burning tree sets your clothes
  alight. Wet fabric burns for less time. Swimming puts the flames out.
  Each nearby fire lights the ground and mist through the same
  grid as vehicle lights. Heat ripples above the nearest fire.
  Snow melts slowly from the embers outward, reaching a radius of
  1.5 metres after a full minute of play. After you put the fire out,
  snow gradually covers the ground again over nine seconds.
  For a close view try
  `MOPPE_WALK_CAMERA=eyes MOPPE_WEATHER=mist tools/record
  OUT.mp4 --clock 22 --start 2.6 --seconds 3 --control 'wait .2' 'tap T'
  'look 0 192' 'wait 9' -- --world-size 10`.
  The camp is `GameLogicState::m_camp`.
  Seated by a campsite's hot fire, press `T` with a canteen of raw
  water and the pan off the fire to pour it on the stones. Wait for
  the sitter to settle and the fire to burn strongly. Steam, sound
  and the change in breathing begin when water reaches the stones.
  The canteen empties. Allow nine seconds between pours. Film the
  whole sequence with `tools/record /tmp/steam.mp4 steam --sound full`.
- On foot, press `Enter` to open the market, or choose **Market** in the
  backpack (`I`). You start each trip with zero coins. In the pack,
  choose a picture to see the buyer and price. **Sell 1** trades one
  item. Liv pays 2 coins for an egg, Otto 3 for a mushroom,
  Finn 5 for a fish, Alva 4 for blueberries and Nils 3 for an apple.
  Open the pack within five metres of an apple tree to pick an apple, or a
  pine or spruce to gather blueberries. Each spot yields once per trip.
  With the map enlarged, `Enter` still opens the atlas.
- Picking a mushroom bends the hiker down and carries the cap into
  the basket. Edible caps in reach take priority over fly agarics. A
  warning never blocks a hammock or other nearby action. Picking a cap
  or landing a fish briefly shows its field-guide illustration. Tap the
  basket count to see the haul, including eggs, fruit and fish. The
  twelve plates in `game/field_guide.cc` come from the in-game models.
- Supper: on foot within a couple of steps of a burning fire (one's
  own or the other player's) with mushrooms in the basket, `E` sets a
  pan of up to four on the hearth's stones (`Camp::pan`); they fry in
  nine seconds, keep for half a minute, and then burn. `E` by the pan
  eats them, which mends the walker (less so burnt). The fried ones
  leave the basket (`Basket::used`) but stay picked. `MOPPE_WALK=supper`
  (`tools/record OUT.mp4 supper`) forages three, lights a fire, fries,
  and eats. Eggs from a barn's nest boxes (`Basket::eggs`) fry too,
  after a fish and before the mushrooms (`Pan::eggs`), and mend as much
  as a mushroom each. The camera pushes in as the cook sets down the
  pan. The pan button shows cooking progress and turns gold when it's
  time to **Flip**, **Toss** or **Shake**. Between 2.8 and 5.35 seconds,
  tap it or press `E` (pad `A`) to turn the fish,
  toss the mushrooms or shake the eggs. Leave it and the cook does it
  automatically. Move, look about or use `Tab` to leave the shot early.
  The food keeps cooking, so you can return later. In multiplayer
  companions see the actual turn, including a manual one, and follow
  the cook's grip on the moving pan.
- Outside the sauna, look for the blue coffee pot on the worktop west of
  the porch. Click the grate and choose **Light grill**. Once the fire
  catches, click again to cook. A companion can use the same heat. `T`
  beside the grill lights it or puts out your fire. The grill uses your
  usual fire slot, so lighting it moves your fire from any previous camp.
  `tools/record OUT.mp4 grill` uses the radial menu for both actions at dusk.
- Fishing (`moppe/shared/fishing.*`): on foot facing open water at least
  a third of a metre deep within eleven metres, **Cast** (`E`, pad `A`)
  casts a float (`Line`, in `GameLogicState::m_fishing`). It rides the
  water, drifting with a river's current, until a fish nibbles and then
  takes it under: **Reel in** turns gold and shows **Strike!** for
  1.4 seconds. Tap it or press `E` and the fish is fought in, lifted
  out, and goes in the creel; wait a moment too long and it gets away.
  At drinking water, the canteen beside **Cast** offers **Fill**,
  **Filter** and **Drink** in turn.
  `E` while waiting winds the line in, as does walking off. What bites
  follows the water: perch, roach, and pike in lakes, arctic char in
  the high ones, brown trout and grayling in running water, herring and
  cod in the sea. A fish fries in the pan before the mushrooms (two of
  them beside it) and mends more. `MOPPE_WALK=fish` (`tools/record
  OUT.mp4 fish`) starts on the nearest bank, lands two, and fries one.
  Use `MOPPE_WALK_CAMERA=cast` to look over the shoulder and follow the
  first cast from hand to water. The release is about two seconds in.
  From the boat too: at the helm of one that only floats (no throttle,
  hardly moving through the water), `E` casts the way the view looks,
  over the bow or a side but not back over the long-tail; the seated
  helmsman holds the rod, the float drifts with the boat on a river's
  current, and opening the throttle or getting under way winds the
  line in (`Line::from_boat`, `angler` and `boat_drifting` in
  game_camp.cc).
  `MOPPE_WALK=boat-fish` (`tools/record OUT.mp4 boat-fish`) takes the
  boat out, drifts, lands two, and drives off.
- The day turns (`moppe/shared/daylight.hh`): the world lies near 60 degrees
  north with north along -Z. Each month has 30 days (the 31st starts on
  the 30th). At midnight the calendar advances, with a new season every
  90 days. The sun follows its lowest, shortest arc on December 24 and
  its highest, longest arc on June 24. A full moon climbs high on winter
  nights and skims the horizon in summer. Its lit face sets the strength
  of moonlight on the ground. The stars turn about the pole, and the
  Milky Way shows in the dark hours. In winter, green and violet
  aurora curtains move behind the clouds from 19:00 until 20:00.
  Try `MOPPE_SEASON=winter MOPPE_CLOCK=19.5 MOPPE_WEATHER=clear`.
  Snow settles lower on tree boughs. In open meadows, larger drifts
  of buttercups, daisies, harebells and red campion catch the sun.
  Start at 09:00 on wet spring ground, 07:00 in summer haze or 11:30
  in winter sun. Autumn follows the later sunrise from 07:00 in early
  September to nearly 11:30 in late November. The spring wetness and
  summer haze fade by noon.
  `MOPPE_DAY=<minutes>` is how long a day takes (48; `0` holds the sun still) and `MOPPE_CLOCK=<hours>` the
  hour it starts at (`MOPPE_CLOCK=21.5` for night).
- **Riga sunlight**. Set `MOPPE_RIGA_DATE=2026-06-21` to use Riga local
  time for the whole map. The date advances at midnight. Without a clock
  setting the first day starts at 12:00. For a fixed view of the garden,
  launch with `MOPPE_WALK=kalna MOPPE_WALK_START_ONLY=1 MOPPE_OPENING=none
  MOPPE_RIGA_DATE=2026-06-21 MOPPE_CLOCK=13.42 MOPPE_DAY=0 MOPPE_WEATHER=clear`.
  The house, fence, container and orchard cast shadows in the game's
  north-up frame. The garden opens to the south and the sauna looks west
  across the water. Buildings and tree crowns are estimates, the terrain
  follows the game world and the foliage keeps its usual season.
  The sun uses [NOAA's approximate solar position equations](https://gml.noaa.gov/grad/solcalc/solareqns.PDF)
  for 56.95° N, 24.11° E and
  [Latvia's current summer time rule](https://www.em.gov.lv/en/article/night-sunday-clocks-must-be-turned-back-one-hour).
  Every game day has 24 clock hours, even on a clock change weekend.
  Seasonal game lighting returns when the Riga date is unset.
- Scripted walks for captures:
  `MOPPE_WALK=walk|run|jump|tour|turn|gait|forage|camp|haul|bump`
  starts on foot (even with `MOPPE_DEMO=forest`) and drives a deterministic
  script (`forage` starts beside the mushrooms nearest the spawn and picks
  its way from one to the next; `camp` starts by the nearest pair of
  hammock trees under open sky, hangs the hammock, lights a fire, lies
  down, and after a look from outside watches the sky through the
  sleeper's eyes. `camp-wake` keeps the outside view and gets back
  up after a short rest. `haul` hauls the tractor, marked stuck, away on a rope;
  `bump` drives the jeep into the tractor's side twice; `trailer` aims
  at the trailer axle instead; `turn`, also
  `tools/record OUT.mp4 turn`, looks round standing, steps round, spins
  twice round, and swings sharply walking and running);
  `MOPPE_WALK_CAMERA=chase|front|side|eyes` picks the view (`side` locks a
  camera beside the figure to judge the gait). For a closer look use
  `profile` for foot contact, `quarter` for weight transfer or `face` for
  expression. These follow the walker's base so you can see the head
  and pelvis rise and fall. In water they fall back to the wider side
  view. Pair with `MOPPE_RIDE_CAPTURE_DIR` for consecutive frames.
  For instance, `MOPPE_WALK_CAMERA=profile tools/record /tmp/stride.mp4
  gait --seconds 6 -- --seed 123 --world-size 80`.
  `tools/record /tmp/gait.mp4 gait --fps 60` films a 13-second side
  view on open ground with a walk, run, running jump, stop, pivot,
  standing jump and backstep. Start a second client with
  `MOPPE_WALK=gait:pair` on the same world to use the next lane.
  Use the [body studies](animation.md) for standing, sprint and recovery,
  a seat or a passenger-side entry. For the [material studies](model-materials.md),
  `materials` moves from eyes to backpack and `tailoring` follows a strap
  from the buckle to the shoulder. Both are `tools/record` scenes.
  `MOPPE_DEMO=f5_pickup` looks down at the wheel from the driver's seat.
  `MOPPE_DEMO=water_filter` shows the hands filtering and drinking.
- Names and fingerposts (`moppe/game/place_names.*`,
  `moppe/game/fingerposts.*`): each place of the road network
  (`terrain::RoadNetwork`) has a Swedish name rolled from the seed and
  its kind and index (the trailhead a -säter, the landing a -vik, an
  outlet a -kvarn or -fors, a sanctuary a -berget or -varden), computed
  game-side so the cache does not change. At each junction of the
  network, and where a footpath leaves a road, a fingerpost planned at
  activation from the network (`plan_fingerposts`) carries a board per
  way for the nearest places it leads to, with their distances along
  the network, after Sweden's vägvisare: an arrow board as long as its
  lettering, yellow with black letters for cart roads (an enskild
  väg's), brown with white for footpaths, weathered grey for ways no
  longer used, with a border inset along its edge. The lettering, in
  Geomini SemiBold, is Slug text in the world (`Renderer::
  draw_world_text`), exact at any distance.
  Look for the red cap over a cream rim when the boards face away.
  The cap, timber and boards all open the same directions. On maintained
  trails, orange and white blazes stand on the higher verge about forty
  seconds apart at walking pace. A crest can bring the next one closer;
  bridges interrupt the line. Abandoned trails have bare stakes. At a
  longer distance, look above the birches for smoke from a kept farmhouse.
  The map names the landing (an anchor), the outlets (a mill wheel), and
  the sanctuaries, and draws abandoned ways dashed in grey-violet; the
  chart pins them, and a waymark names the nearest place within 1.2 km.
- Wayside stops use the Blender assemblies in `models/wayside.blend`
  (`tools/figure/wayside.py`, exported with the vehicles). The overlook
  bench faces its vista. At a campsite the sleeping platform, fireside
  seat, and cooking grate stand on separate footings around a lightable
  hearth. In winter one campsite hides an ice bunker. Look for the
  glowing snowflake above the entrance. Walk inside and use E to rest.
  Start by the fire with `MOPPE_SEASON=winter MOPPE_WALK=bunker
  MOPPE_WALK_START_ONLY=1`.
  Garden beds and their flagstones settle individually on the meadow.
  Village and city fountains use the waterfall pass for their jets and
  translucent pools. Look down over the stone rim to see the ripples
  spreading from each splash and the sky reflected in the water.
  Each trailhead kiosk carries a north-up survey of its surroundings with
  10 m contours, water, roads, trails, and a red dot at the kiosk.
  For a close-up, the startup log gives each kind's first position and
  facing (`moppe: convivial: a ... at X Y Z facing FX FZ`). Use a posed
  still as described below, with the shot list's `world km` set to the
  size used to generate the land.
- On large maps the [route planner](../moppe/terrain/route_graph.cc)
  surveys each stretch in both directions for one construction price.
  It samples the ground between sites, prices the turns and shares
  approaches. Trips pay for distance, road quality and bends. Before
  assigning road classes it closes little-used shortcuts where the
  remaining network still serves the places, then routes traffic again.
  The [alignment](../moppe/terrain/road_alignment.cc) fits bends through
  the wrap and brings the branches to the same rounded junction.
- The cart roads (`moppe/terrain/roads.hh`) follow a target 10% grade.
  Where feasible cuts and fills run out, the grade relaxes locally.
  `form_roads` checks where the actual channel crosses the road to
  position bridges and culverts. A road planned
  out into water is cut back to its bank, the tread keeps half a metre
  over standing water beside it, and each end that joins no other road
  is a level turning place (`RoadTurning`, a ring of tread lying back
  from the end). `RoadSurface` is the exact tread the near ground, the
  road ribbon, and every wheel read: its height is continuous round a
  bend (measured between the mitres of each segment) and it ends
  rounded at a road's end. Where two roads meet at the same elevation,
  one crowned apron carries all approaches through the junction. The
  tyre and the shader read the same fit from the road index. The joining
  lane's gravel reaches the asphalt across the mown verge.
  Paved ribbons carry 6.5 cm of asphalt over an 8 cm stone base.
  The base slopes out through the shoulder. In the last four metres
  before a bridge, the road crown and wheel ruts ease into the flat
  cross-section of the deck. A shorter approach uses its full length.
  The road ribbon continues across the span with the same surface,
  shoulders and paint spacing. The deck supports both shoulders, with
  the rails outside them. Only footbridges expose the planks underfoot.
  The verge turns into the abutment over the final two metres. Look
  under a highway span for the steel webs between the flanges and the
  bearing pads above the concrete caps. The piers, abutments and
  culvert headwalls share their [footprints](ground-contacts.md#foundations)
  with the soil, plants and water. The verge posts have sloping caps
  and a bright insert in each face of the collar.
  The near terrain makes room for the ribbon according to its mesh
  spacing. The ribbon's outer rows
  follow the field under the guardrail feet. Up close, the asphalt grain,
  patches and highway paint resolve in road coordinates.
  Unsealed ways, from a gravel road to a footpath, are one surface.
  Its shape follows the width of the way and the land it crosses, with
  no switch between types. As a way narrows, the two ruts draw together
  into the one hollow of a walk (`by_width` in `roadbed.hh`). Every
  segment records the soil's water, how stony it is, any limestone,
  bedrock at the surface, the trees around, and how well the traffic
  pays for its upkeep (`RoadSurface::read_ground`). Wet ground gives
  deep ruts that hold water after the rain, and a footpath there breaks
  up into black pools and tussocks. Stony ground gives a shallow bed
  with little turf. Bedrock breaks through a thin bed, and a path over
  it is only a line where the lichen has worn thin. Roots cross under
  trees, dry sand is pale and dug out, and limestone gravel is white. A
  busy road is graded smooth, and a quiet one grows a grassy middle.
  Slow noise along the way varies each of these within a few dozen
  metres. Walks, drives and race courses that nobody surveyed keep
  their own surface (`tread.lisp`).
  `roadbed.lisp` draws the relief and `roadbed.cc` repeats it for the
  wheels and feet, so change the two together. `MOPPE_ROAD_GROUND=1`
  prints the record for every segment. At a bridge, the nearest road and the deck
  over each triangle can differ. The mesh checks both in one bucket
  lookup, keeping the bank below the planks without filling the river.
  Overlapping routes can share one bridge or meet through gaps in
  the parapets.
  To check [road detail at a distance](nhal.md#terrain-and-road-surfaces),
  follow the bend past the orange gates, then watch the lane markings
  and wheel tracks where the bridges meet the ground. These views use
  seed 123 on the local 80 km Metal world.

  ```sh
  MOPPE_DOWNHILL=2 MOPPE_RIDE_CAMERA=ridge MOPPE_HUD=none \
    MOPPE_WEATHER=clear tools/record /tmp/bend.mp4 downhill --clock 14 \
    --size 960x540 --start 6 --seconds 4.5
  MOPPE_OPENING="$PWD/tools/road-detail.shots" MOPPE_HUD=none \
    MOPPE_WEATHER=clear tools/record /tmp/roads.mp4 opening --clock 14 \
    --size 960x540 --seconds 16
  ```

  [Adventure view](adventure.md#one-gesture-one-steering-owner) has
  recording commands for sample roads.
- The loop and the bus (`moppe/game/bus.*`): the planner searches two
  copies of the lattice joined at the seam for the cheaper way round
  the world. A doubled approach from the landing or trailhead becomes
  a spur. Junctions split the circuit into graph edges in travel order;
  the road builder grades them together as one paved `Road::loop`.
  Where no road winds round the world, `plan_bus_line` looks for a
  local circuit of highways and country roads instead. The planner
  stands a stop at the terminus, one just past each branch named for
  the place it leads toward ("Örnforsen vägskäl" when that is over
  600 m off), one by each farm near the loop, and more with names of
  their own (`name_bus_stop`: a -by, -backen, -kurvan, or a farm's
  -gården) wherever stops would lie over 1.4 km apart; each on the
  right-hand verge, off bridges, with a yellow hållplats sign and,
  where the verge is level, a falu-red shelter. The buses drive on the
  right, 0.9 m right of the road's line on its 6 m carriageway (all
  one way round, so they never meet), on a
  timetable from play's clock alone (gathering pace to 45 km/h,
  braking for each stop, standing 6 s, and 20 s at the terminus),
  with a target headway of eight minutes. Nothing of them is
  in `GameState` but how far their clock runs ahead of play's
  (`m_bus_lead`), which keeps two players' buses together. Near a stop,
  a label on its sign shows the name and “Bus in 4 min” or “Bus here,
  leaves in 12 s”. The timetable fades as you ride past and returns
  as you slow down (`HeadsUp::add_bus_board`). The map draws each bus as a
  red oblong along its way and the stops as yellow plates (named in
  the near view), the chart pins them while they are on it, and the
  buses knock the players' machines aside (`bus_body`, through the
  bumpers). The bus is a fifties country bus in post-coach yellow
  (`models/bus.blend` from `tools/figure/bus.py`, drawn through
  `render_car` with its twin rear wheels, a driver at the wheel, the
  wheels rolling and the front pair steering with the road, and its
  door's two leaves folding open at each stop). Riding it
  (`Doing::on_the_bus`): on foot by the door of a bus standing at a
  stop, the mount key boards (`board_bus`) and the rider sits in the
  front seat by the door (`bus_model::seat_01`), seen from behind the
  bus or, through their eyes, out of the windscreen; the prompt names
  the next stop, and the mount key asks to get off there (again, to
  stay on) or, while it stands at a stop, gets off at once, stepping
  down by the door (`leave_bus`, `ride_bus`). Two players see the same
  buses: each snapshot carries the sender's buses' clock (`bus_time`),
  the game behind by more than a second jumps ahead to the other's,
  and then the player with the smaller number follows the other's
  closely (`keep_bus_time`); so both can ride one bus, the second to
  board taking the seat beside the first (`bus_model::seat_02`), each
  seen in their seat by the other (companion wire version 18).
  When several players pick the same seat, the lowest player ID keeps it.
  The others take vacant seats in player ID order, from front to back.
  `MOPPE_WALK=bus-stop[:N]` stands on the verge behind the Nth stop
  (the first, where the first bus stands as play begins),
  `MOPPE_WALK=bus-ride` boards that bus and rides it, and
  `MOPPE_MAP=whole|near` starts with the map unfolded; `moppe: bus:`
  lists the stops.
- The way back (`moppe/game/way_back.*`): `G`, at any time in play,
  takes whoever is lost or stuck to the road by the nearest bus stop
  (`roadside_near`), in the copy of the world nearest them. A land
  machine being driven (or the bike under the glider) comes along and
  stands on the road's left half a bus's length short of the stop,
  which the buses, all driving on the right, leave free; on foot, or
  from the boat or the jet ski, which stay afloat where they were, one
  stands on the verge behind the sign, where its board says when the
  next bus comes. When the view settles, the timetable advances until the
  next bus is five seconds away. On foot within 12 m of a sign, G skips
  the wait in place. A bus already at the stop or closer than five seconds
  keeps its schedule. A rope or a slung load is let go first. The view does
  not cut: it rises up and back out of play's view, flies over at a
  height clear of the ground between, and comes down into play's view
  at the stop, which it hands back as it ends (`WayBack`, five and a
  half to eleven seconds by the distance); the player is set down as it
  passes over the top (`set_down`), and play's controls rest meanwhile.
  Not on the bus, along in the other player's machine, or in the
  hammock. `tools/record OUT.mp4 --control 'wait 1' 'tap G'` films it;
  `moppe: way back to` names the stop.
- Look toward a parked vehicle to see a small silhouette. At most one
  shows at a time. It fades away by 120 m and up close where the
  boarding prompt takes over. On foot, `Q` briefly points out up to
  three nearby vehicles, including ones behind you. Use the map (`M`)
  to find a vehicle farther away. Bus, train and ferry windows stay
  clear of vehicle icons.
- Companion arrows keep their jacket colour, name and distance even
  far away. The nearest forest fire gets one bearing within 450 m, or
  2.5 km with the fire truck or hose and 3.5 km when flying with the
  water bucket lowered. A target chosen at the radar terminal keeps
  its own bearing. Nearby arrows group and separate as the view turns
  (`HeadsUp::add_waymarks` in heads_up.cc and `group_waymarks` in
  hud.cc).
- The chart and compass: a round chart in the lower left (upper right
  with the diagnostics on, or on a touch screen) shows the map sheet
  round the subject, turned so the way the camera looks is up, in a
  smoked bezel whose ticks and N/E/S/W keep to the world's quarters,
  with the heading over it. Local vehicle and fire dots fade at the
  rim. Only companions, camp, the trailhead and a chosen waypoint
  keep their bearings beyond it.
  It shows some 220 m round a walker, widening with speed and from the
  air, and dims with the light (`Hud::draw_chart`, filled by
  `add_chart` in heads_up.cc). The sheet is painted while the world
  loads.
- Press `Esc` in play or the controller's Menu button for the main wheel.
  Point up to resume, right for Controls, left for My world or down to
  quit. Click a wedge or use the arrow keys, WASD, D-pad or left stick
  and confirm with Enter, Space or controller A. Esc, right-click or
  controller B goes back one level. J or controller X on the main wheel
  opens Multiplayer. The wheel pauses a solo game. In a
  multiplayer session it says **Online** and the world keeps running.
  - Controls opens on Basics or Controller according to the last input.
    Click a tab, scroll, or use A/D, the arrows or bumpers to turn pages.
    The Outdoors page covers the camp and vehicle shortcuts.
  - In solo play, **My world** shows the date and changes the sky while
    you watch. Select **Season** to start the next season at the same hour.
    Trees, snow and lake ice change without starting a new trip. Select
    Weather repeatedly to cycle through clear, fair, overcast, mist,
    drizzle, rain, storm and back to changing weather. Next hour moves
    to the next full hour. Freeze time holds the light while you play;
    Run time starts the clock again. These choices last for this session.
    Down opens New world. Online, left goes straight to New world instead.
  - In the solo creator, choose mountains, forest density, snow, lake depth
    and coastline. Click repeatedly to cycle each setting. Pick **Places**,
    select a town, grove, peak, lake or crater lake, then tap the atlas or
    use arrows and Enter. Place up to 32 pins. Undo removes the last pin;
    Reset clears the pins. Placement selects the current seed so the map
    matches. Switch Layout to Fresh to carry your design to new land.
    Choose Back, then Create to review before ending the current trip.
  - New world and Quit both ask first and start on Back. `N` goes
    straight to the new world question. To exercise the menu in a capture,
    use `tools/record /tmp/keys.mp4 play --seconds 4 --control 'tap Escape'
    'wait 1' 'tap Right' 'wait .4' 'tap Enter'`.
- Press `M` or click the little chart to expand it in the corner.
  The road stays in view. Click a place name or a spot on the map for
  directions. Drag to pan, scroll over the map to zoom and click the
  arrow to follow the rider again. The corner button or `Enter` opens
  the atlas. Press `M` or `Esc` to fold it back one step at a time.
  Viewing the map and previewing a new route let the current ride
  continue. Choose the gold button to change destination. A pin set on
  foot gets driving directions when you mount a land vehicle.
  - Close views tilt into the landscape. Roads, rivers, railways and
    buildings follow the relief. On a planned ride the chart shows the
    remaining distance by road and the next turn near a junction.
    A red notch points to a destination beyond the map. Click it on
    the expanded chart to see the pin, then the arrow to follow again.
  - In the atlas, press `Enter` and type part of a name such as
    `airfield` or `fire truck`. Browse with up and down. `Enter` previews
    the route or centres the result. `Tab` sets the pin without moving the
    map. `Esc` cancels the search. Use `a` for å or ä and `o` for ö.
    Right-clicking the atlas still teleports the player. On the desktop
    starting map search for [Chalk cliffs, Lemon coast, River terraces,
    Ochre desert or Blåisen glacier](biomes.md).
- **Clock.** Press Shift+X to pin the time on the HUD. Press Shift+X again
  to unpin it. The clock still appears automatically when resting.
- **Garage missions.** A new player has the motocross. Open the phone
  with C and move right to view badges. Existing badges carry over.
  The first badge unlocks the mountain bike, Long John, Jeep, Caddy
  and tractor. Two open the pickup, boat, jet ski, snowmobile and ice
  cream truck. Three open the rally and police cars, fire
  truck, school bus and crane truck. Four open every aircraft and
  spacecraft.
  The vehicle wheel shows required badge counts. At Radar the garage
  displays scale models with amber pips and a teal light for unlocked
  machines.
- **Water trailers.** The pickup collects unused watercraft on its
  first drive. Stop within 25 m of a clear, unfrozen shoreline. Press
  U for the boat in the bed or Z for the jet ski on the trailer.
  Launch both if you like, then pick one on the vehicle wheel to ride.
  To recover it, return to the pickup within 30 m and press the same key.
  A failed launch leaves the cargo secured.
- **School.** A spare barn becomes a school with a bus stop where
  available. Stage the entrance with MOPPE_WALK=school.
- **Moon patrol.** Step off the NASA shuttle on the Moon. Face the
  scouts and hold the left mouse button or tap R to fire. Two pulses
  clear a scout. Three contacts restart the wave after three seconds.
- **The Summer Toboggan Run.** In the vehicle wheel below, choose Places →
  Summer toboggan on a world with a suitable bank above open water. Ride
  without braking first. After the berries, press Space or use the corner
  adventure button, choose Build → Bank, then Send another! Watch from the
  bend or switch to Lake. Hold S to brake. Try a ramp and a raft, then raise
  the ramp again. The ring shows the last splash. Each build icon cycles
  through its variants and removal. Undo restores the previous build.
  Run → Open calls the shuttle. The kiosk adds a stop for ice cream and
  the fenced queue doubles capacity. Hold gate leaves dispatch to you.
  In Bus, hold W to bring the shuttle to the stop. In Rescue, use W/S
  to meet a swimmer. Player changes the local rider for up to six taking
  turns on one device. To play online, join the same room with J and
  both choose Places → Summer toboggan. One friend chooses Take seat.
  The other can change the bank and choose Send friend. Hold S to brake
  as the rider. Press Space to reopen the wheel and swap after the return.
  Walk returns to ordinary play; the run keeps going
  in this world session. `MOPPE_OPENING=none MOPPE_TOBOGGAN=1` starts on
  the wheel. `MOPPE_TOBOGGAN=public` starts on the first busload with the
  gate held. Record a built run with `tools/record outing.mp4 toboggan`.
  For the three runs and the first bus, use `tools/record hill.mp4
  toboggan-trailer --size 1920x1080`. The 27-second take uses the same
  simulation, skipping the waits between runs and slowing the last jump.
- Press `§` or `` ` `` (the key under Esc) for the vehicle wheel on foot, on a
  pogo stick or in a vehicle. `A` and `D` switch between Road & trail,
  Work, Air & sea and Places. Use `W` and `S` or the arrow keys to pick a silhouette.
  `Space`, `Enter`, `E` or `F` takes you to the highlighted machine.
  Click a wedge to go straight there, or scroll to change groups.
  Press `Q`, gamepad X or click the hub for **Bring here** to change
  vehicle near your current spot. On **Places**, use **Keep ride** while
  driving to take your machine along. Try a tractor at Rally or a bus at
  the airfield. Visit Radar for the workshop computers or Fire station
  for the engine bay. The hub resets when you reopen the wheel.
  At a roadside Kalna, press § then Q then G while driving. Arrive in
  the parking bay facing out. With § then G alone, arrive on foot at
  the fork outside the gate. The short curve goes to the car door,
  the straight path to the road.
  `T` goes to the station and `B` to the ferry where available.
  `Esc`, right-click or the wheel key cancels. The same control handles
  equipment (`ActionWheel` and `Hud::draw_action_wheel`). A pair of
  equipment choices appears above the hiker. Select the icon or the
  name, or press left or right and confirm. On a controller
  a held steering input must first return to centre to select a wedge.
  The controls stop driving the machine until the stick centres again.
- `make run` builds and launches the desktop game fullscreen. The default
  world is 80 km by 80 km with 4096 samples per side, giving 19.53 m
  spacing. `--world-size <KM>` accepts 2.5 to 160 and
  `--terrain-resolution` sets the sample count independently. Geology keeps
  its physical wavelengths as the world widens. On macOS local generation
  uses Metal. The CPU baker supplies shared landscapes.
  [Orogeny performance](orogeny-performance.md) measures both paths.
- The loading screen draws the new seed as a moving relief map. A cached
  world goes straight from the labelled coast sketch to its saved terrain.
  On a fresh build the mountains rise as the solver advances. The compass
  points north in the current view. The camera finds the named trailhead
  as the roads appear. Only measured stages show percentages. Setting
  out the finished world works in 16 ms stretches between its frames.
  Set `MOPPE_SURVEY=0` for the low-rate sky. `MOPPE_SURVEY_CAPTURE` is a
  file prefix for individual loading frames with elapsed milliseconds.
  For example, from a macOS build with a fresh temporary cache, run

  ```sh
  dir=$(mktemp -d)
  MOPPE_CACHE_DIR="$dir/store" MOPPE_SURVEY_CAPTURE="$dir/load" \
    ./build/moppe.app/Contents/MacOS/moppe --windowed --inactive \
    --window-size 768x432 --seed 853 --world-size 30 \
    --terrain-resolution 1024 --screenshot "$dir/arrival.png"
  ```
- The HUD is deliberately one quiet speedometer, the chart, and fading
  prompts. `H`
  toggles the diagnostic overlay (frame rate, stunt and score readings,
  trail map); `MOPPE_HUD=debug` starts with it on, and `MOPPE_HUD=none`
  draws nothing over the picture (film/record's footage).
- `P` captures the current frame to `screenshots/run-<timestamp>/shot-NNN.png`
  and saves `shot-NNN.json` beside it (gitignored, one directory per run).
  The PNG also carries the same JSON as an uncompressed `Moppe` iTXt chunk,
  so the original image can travel alone. The metadata includes the build,
  seed, generation profile, world dimensions and tag, in-game clock, elapsed
  time, weather, player and camera positions, view directions, vertical field
  of view, clipping distances and viewport. The render section gives the
  active scene size before temporal resolve in `scene_width_px` and
  `scene_height_px`. Compare these with the viewport's `width_px` and
  `height_px` when reproducing a particular pixel footprint. It records
  `contact_view` and `rock_view` using the spellings accepted by
  `MOPPE_CONTACT` and `MOPPE_ROCK`. The [Temple ground
  study](temple-ground-study.md) replays twenty such views, including
  a road cut that looked fine at full scene resolution. When driving,
  the report also records the vehicle's position and orientation
  independently of the camera,
  so a glance sideways or a rollover can be reconstructed. Positions are in
  metres in X, Y, Z order with Y up.
  Add the camera's eye residual for the sub-millimetre render offset.
  Use `Shift+P` to capture a glitch and add a short note. The frame and its
  metadata are saved before the prompt opens. Type or paste a line and
  press Enter to store it as `message` in the PNG and JSON. Escape keeps
  the screenshot without the note. Solo play pauses while you type.
  Reports stay on your machine.
  Start the game, walk around, press `P` at each view worth
  discussing, then point at the latest run directory. Each press also
  logs the camera as a pasteable `shot` line for the opening (`moppe:
  pose: shot shot-NNN eye X Y Z heading H pitch P fov F clock T sun S`),
  gathered in the run directory's `shots.txt`; on the Xbox,
  `tools/xbox-control send 'tap P'` then `log` reads it back.
- For [edited films and spoken feedback](reels.md), `tools/reel` makes
  paired landscape and portrait edits from recorded play. Use
  `tools/reel-titles` for opening credits and `tools/reel-feedback`
  to talk over the film while watching it. The player can slow and
  hold the picture through a long comment and saves the original audio.
- Videos: `tools/record OUTPUT.mp4 [SCENE] [OPTIONS]` records the game
  to an H.264 MP4 -- `tools/record /tmp/camp.mp4 camp` is the camp at dusk
  through to morning. Scenes are `play` (the default: on foot at the
  trailhead, no opening), `ride`, `forest`, `glide`, `walk`, `gait`, `forage`,
  `camp`, `camp-wake`, `haul`, `bump`, `eggs`, `barn`, `opening`, `flight` (a
  canopy-cleared drone tour through the trailhead, peak sanctuary, saddle,
  lake, summit, waterfall, river valley, and arrival, paced to `--seconds`
  or 120 s by default and ending when the drone lands), and `river` (a
  drone's flight down the greatest
  watercourse, from the top of its catchment to the sea: seven minutes,
  or fitted into `--seconds`; with `MOPPE_FLYOVER_SECONDS=440` set,
  `--start` and `--seconds` cut a stretch out of the whole); `--seconds`, `--start`, `--speed N` (a
  time-lapse), `--fps 30|60`, `--size WxH`, and `--clock HOURS` shape it,
  `--sheet` adds a contact sheet beside it, and `--control 'hold W 2'
  'tap T' 'wait 4' 'look 300 0'` drives the game with remote-control
  commands (`moppe/platform/input.hh`) on the video's own clock, so a
  feature can be shown without writing a script in C++. The environment
  passes through (`MOPPE_WEATHER=mist tools/record ...`). The game
  records itself (`MOPPE_VIDEO=<file>`, with `MOPPE_VIDEO_SECONDS`,
  `_START`, `_FPS`, `_SPEED`, `_HEIGHT`; `moppe/shared/video.hh`): the
  world advances in steps of a sixtieth of a second and the frames go down
  a pipe to ffmpeg, so the video is even however fast the machine is. Only
  the frames the video keeps are drawn: a 30 fps take has the motion blur
  of a game running at 30 fps and costs about half as much as a 60 fps
  one. A take driven by `--control` draws every step, because its taps
  are timed by drawn frames. Add `--audio` for the game's own mix at 48 kHz. The
  recorder leaves the playback device closed, advances the mixer by
  800 stereo samples per simulation frame, and includes the sound
  between images even at 30 fps. It mixes the whole pre-roll at 60 Hz
  so a cut into a horn keeps its echo, but draws only one frame in
  twenty of it until two seconds before the take. Time-lapse speeds up
  the audio too, raising its pitch. The final MP4 carries AAC over the
  original H.264 video. No microphone or system sound is involved.

  The GPU, the game and the encoder work at once: a frame reaches the
  recorder when the GPU completes it, and a thread of its own feeds
  ffmpeg. The game waits only when the encoder is eight frames behind.
  A slow take is therefore short of GPU, of the game's own thread, or of
  the encoder. `MOPPE_NHAL_TIMINGS=1` gives the GPU's share and
  `MOPPE_HITCH_MS=2` the zones of the game's thread, loading included.

  On an M5 it records some forty frames a second at 1080p
  (frames leave the HDR drawable through a lookup table, and the time
  `--start` lets pass can skip twenty steps per draw on silent takes); the `flight`
  and `river` videos end when the drone lands. A window cannot be larger
  than the screen, so on a 2x laptop `MOPPE_VIDEO_HEIGHT=1080` with
  `--size 1232x693` gives 1080p, and `MOPPE_VIDEO_HEIGHT=1920` with
  `--size 486x864` a vertical 1080x1920. On Linux it runs with no window
  at all, in a headless gamescope of the size asked for (`--window` uses
  the game's own);
  ffmpeg and gamescope come from `nix develop`, which the tool enters by
  itself when ffmpeg is not on PATH (`MOPPE_FFMPEG` names another).
  With `--record-key` (or `MOPPE_RECORD_KEY=1`), `V` in play starts a
  video of what is on screen and `V` again ends it: `clip-NNN.mp4` in
  the run's screenshot directory.
- The trailer: `tools/trailer OUTPUT.mp4` records a dozen clips with
  `tools/record` (views of the default world from an opening shot list,
  the scripted walks and rides, and the jeep with a second game riding
  along) and cuts them into a vertical 1080x1920 film of under a minute
  with captions in the bundled face. The clips are kept in
  `build/trailer`, so a change to the cut (`FILM` in the script) takes a
  few minutes; `--fresh` records them again, `--url ""` drops the
  address from the end card, and `--draft` encodes quickly.
- The vista: `tools/vista OUTPUT.mp4` records and cuts a calm vertical
  1080x1920 film of about a minute and a half through the land's kinds
  of country (coast, rivers, forest, heath and rock, high country,
  evening), held drone views of the default world in one reel per hour
  with the sun still, and a few autopilots, under a quiet HUD drawn as
  SVG in Geomini (chapter cards, and each view's name, note, latitude,
  longitude, height, and hour). Needs `rsvg-convert`; clips are kept in
  `build/vista`, so recutting `FILM` takes a couple of minutes.
- The film (`film/`, film/README.md): "one day at the trailhead", a
  vertical 40 s film made with fframes (Rust and SVG over the GPU).
  `nix develop -c film/record` has the game record its shots at the
  hours of the day they show; `film/` (in `nix develop .#film`) cuts
  them together under an arc of the sky carrying the sun and the moon
  by the hour: `cargo run --release -- render -o moppe-day.mp4`.
- Set `MOPPE_OPENING=default` or record the `opening` scene to play
  the optional reel. `data/opening.txt` lists a few held shots of the
  original 5 km world (seed 123, 2048 samples, play), each drifting gently
  (`push`/`truck`/`rise` metres, `pan`/`tilt`/`zoom` degrees, a breathing
  `sway`), joined by cuts or a dip through black (`fade`), with the title
  and a credit set in Slug fading over them (`caption`), ending with an
  `arrival` into the view play begins with, behind the hiker beside the
  parked bike.
  The grammar is in `moppe/game/opening.hh`. Author by framing a view in
  play and pressing `P`; try a list without
  rebuilding with `MOPPE_OPENING=path/to/list.txt` (or
  `MOPPE_ASSETS=<repo>`). Another world plays one generated still of the
  trailhead (`MOPPE_OPENING=generated` forces it); `MOPPE_OPENING=flight`
  flies the canopy-cleared scenic drone tour (`plan_cinematic_flight` in
  `game/cinematic_flight.*`, paced with `MOPPE_FLYOVER_SECONDS` when set)
  through the world's planned landmarks (trail, river valley, waterfall,
  lake, saddle, peak sanctuary, summit, arrival),
  `MOPPE_OPENING=river` flies down the greatest river from its divide to
  the sea (`plan_river_flight` in `game/cinematic_flight.*`, low over
  open water and clear of the crowns where trees stand by it), and
  `MOPPE_OPENING=none` begins in play. `Space` skips.
- Press `5` during play to start Fire Rescue. For a capture, set
  `MOPPE_CUTSCENE=fire`. Space skips the scene.
- Air Mail (`moppe/game/air_mail.*`): press `6` during play on Earth for a
  twelve-second cutscene. A helicopter drops its cargo and dives to catch it.
  The heading and cargo (ice cream truck or police car)
  vary on each run. Space, Enter or Esc returns to play immediately.
  Capture a repeatable flight with `MOPPE_CUTSCENE=airmail
  MOPPE_AIR_MAIL_SEED=1084 tools/record /tmp/mail.mp4 play --seconds 12`.
- Posed stills: `--screenshot` skips the opening unless `MOPPE_OPENING`
  names a shot list, which it then plays, so a list of one long `shot`
  (`hold 60 sway 0`) is a still from any exact pose without walking or
  flying there: `MOPPE_OPENING=/tmp/close.txt MOPPE_HUD=none
  MOPPE_SCREENSHOT_FRAMES=12 ./build/moppe --windowed --window-size
  1280x720 --render-scale 1 --screenshot /tmp/close.png`. The log's
  `moppe: ... at` lines say where
  things stand to aim at, and `moppe: waterfalls:` lists the eight
  tallest falls by their lips and feet.
- Hang glider: boost the bike into the air and press `E` once the deploy
  prompt appears. `A`/`D` bank, `W`/`S` select airspeed, and `Space` flares;
  the motorbike stays tethered beneath the wing. Press `E` again to drop it
  and reduce wing loading; otherwise touching down folds the wing and
  continues on the bike. On iOS, the mount/dismount corner deploys the wing
  while airborne and drops the attached bike while gliding.
  The wing (`moppe/mov/glider.*`) is lift and drag on a point mass in a
  moving air mass, so a dive buys speed and a pull-up spends it on height;
  a held flare rounds the path out level and brakes until the wing stalls.
  Under it the rigid bike stays a live Box3D assemblage that the wing's
  pull flies (`Vehicle::hang`), so it lands on its wheels with the glide's
  speed and meets trunks on the way; a pilot alone lands running.
- Winter freezes still lakes at all elevations, leaving the sea and
  flowing inlets open. Snow covers the lowlands and hides the grass.
  In other seasons only high lakes freeze.
  Boots slide on ice. Let go to glide, steer to drift into a turn or
  push against the slide to brake. The shore restores normal grip.
  Solid ice boosts walking and running speeds by 5%. Skating also gets
  5% more push and a 5% higher target speed. Coasting still slows you down.
  To skate, stand on a frozen lake, press `B` and select the ice skate.
  In a world with a large enough lake, choose the skate icon under
  Places on the vehicle wheel to arrive on foot. Alternatively, press
  `M`, then `Enter` twice. Type `skating`, press `Enter` and
  right-click the spot on the atlas. `MOPPE_WALK=ice` starts there with
  normal player controls. `tools/record OUT.mp4 skate` films
  the wheel, a sprint, a carve, a stop and a jump. Set
  `MOPPE_WALK_CAMERA=side` to follow in profile or `MOPPE_WALK_CAMERA=blades`
  for a low shot of the skate edges.
  - Push with `W`, hold `Shift` for a faster stride and release `W` to
    coast. Steer with `A` and `D` or turn the look. Pull back with `S`
    to brake across the direction of travel. `Space` jumps. The left
    stick pushes, turns and brakes, and the triggers sprint and jump.
  - Press `B` again to choose hiking boots or the pogo stick. Stepping
    off the ice or getting into a vehicle stows the skates. The mover
    and the equipment prompt check the same ice sheet and foot height.
  - `Walker::skate_velocity` limits the turn by the grip of the edge.
    The two pushes drive the same phase that transfers the hips between
    runners in `avatar.cc`. Each player draws both local and remote cuts
    and spray from these blade contacts. `IceTrail` keeps up to six
    seconds of scratches per player. The network reuses the idle pack
    gesture byte for skating effort and braking. A flag preserves the
    leading foot as the skater turns sideways to stop.
  - Look down along the blades for trapped air, pressure cracks with a
    deeper refracted edge and frost collecting downwind. Clear ice mirrors
    the hills and skater. The frozen sheet stays still as the water flows
    underneath. Compare the chase view with `MOPPE_WALK_CAMERA=blades`
    and `MOPPE_WALK_CAMERA=side` on the `skate` recording.
- To ski, open the vehicle wheel (`§` or the backtick) and select **Ski
  run** on the Places tab. This finds a natural downhill line in the
  snowfield near the snowmobile, if the world has one. On any snowfield,
  press `B` (left stick click on a controller) and choose Touring skis.
  Open the same wheel to step back into boots or take out the pogo stick.
  - Push with `W`, turn with `A` and `D` or the look direction, tuck with
    `Shift` and jump with `Space`. Pull back with `S` to spread the tails and
    brake. The left stick steers, pushes and brakes. Use the same triggers
    as for sprinting and jumping. The skis carry their slope speed off
    a sharp crest. Jump up to 120 ms late or 140 ms before landing.
    Glide over short gaps in the snow.
    A longer bare patch or arrival on a frozen lake puts the skis away.
  - The downhill component of gravity, air resistance, edge grip and
    pole strokes act in `Walker::ski_velocity`. Each player solves a pair
    of edged skis and plants poles from the shared motion. `SkiTrail`
    presses the two grooves and throws powder from the loaded ski.
    The edges roll a higher bank on the outside of a turn. In a stop
    or a landing the ski presses under the binding as well. A braking
    plume travels with the skier before the air slows the fine powder
    and the heavier chips fall back to the slope.
  - `MOPPE_WALK=ski` starts on foot at the head of the run with live
    controls. `tools/record OUT.mp4 ski` records the gear wheel, a tuck,
    linked turns, a jump and a braking wedge. Set `MOPPE_WALK_CAMERA=side`
    for a profile view.
- The Last Cable Car (`moppe/game/game_cable.cc`). In the same multiplayer
  world, invite a friend through Outings to start at the hut and generator.
  The guest can start the motor while the host meets Oskars. For the ski
  approach, each friend chooses Places → Cable car beside Ski run and follows
  the red flags to the hut. Use `E` or tap the action in Adventure. Meet Oskars
  and wind the drum. One skier follows red to the generator, starts it and
  catches the needle in the green. Another follows yellow to the cradle.
  With two, use Tow up at the generator to reach the cradle.
  - At each of three stops the rider brakes in the green. Wind and tension
    again after each catch. Oskars covers an unattended control after 15 s.
    Board from any station. Step out to wait for a friend, or stay aboard
    together for four seconds to leave. The crossing lasts three minutes.
    Choose Supper at the far end, then Stand up to explore the village.
  - Gusts push the cabin and pull its span sideways. The two axles kick
    the suspension in succession at the tower. The game samples the damped
    motion on the shared crossing clock so late riders see the same swing.
  - Edit the near and `_far` assemblies together in `models/cable_*.blend`.
    The cabin and cradle stand at floor level with their suspension pivots
    3.4 m up. The tower repeats a 3 m bay below the head. Keep the wire
    section one metre long along game +Z and the sheave axle along X.
    Oskars and the pot use separate origins so he can set it down at supper.
    To export one kit with its surface tags and baked occlusion, for example:
    `nix run .#blender -- -b models/cable_cabin.blend -P tools/figure/export_model.py -- cable_cabin_model`,
    then `clang-format -i moppe/game/cable_cabin_model.hh`.
  - `MOPPE_WALK=cable` starts on skis. For captures use `cablehut`,
    `cablemotor`, `cablehaul`, `cablepylon`, `cablegondola`, `cableride`,
    `cabletower` or `cablesupper` on seed 123 with `--world-size 10`.
    These start mid-scene with live controls.
- Pogo stick (`moppe/mov/pogo.*`, `moppe/game/pogo_render.*`). On foot
  outside water and camp, press `B` to hop on, then `B` or `F` to put it
  away (`Doing::pogoing ()`). On snow or ice, choose it on the equipment wheel.
  Touching down compresses its exposed 3D coil spring before launching back
  into the air; moving with `W`/`A`/`S`/`D` bounds faster than running, and
  holding `Space` pumps consecutive bounces into comically high super-boings
  (with spring rebound from big drops and a parachute deploy with `E` at
  height).
- Parachute (`moppe/mov/parachute.*`, `moppe/game/parachute_render.*`):
  carried equipment, always on you. Jump off a cliff, launch high on the
  pogo stick, or jump out mid-air with `F` from any vehicle or the
  helicopter, then press `E` (or `Space` while falling on foot) to bloom
  the 12-gore coral-and-cream dome canopy (`Doing::parachuting ()`).
  `A`/`D` steer with pendulum sway, `W`/`S` adjust forward glide, `Space`
  flares for a soft landing, and `F` or `E` cuts away into freefall again.
- Command line: `--fullscreen` (the default, except for captures and the
  browser), `--windowed`, `--graphics-quality low|balanced|high|cinematic`,
  `--render-scale <0.25..1>` (the 3D scene as a fraction of the drawable;
  half by default, temporally upscaled), `--window-size WIDTHxHEIGHT`,
  `--inactive` (keep a hand-started run behind the active app), `--seed`,
  `--world-size <KM>`, `--terrain-resolution`, and `--screenshot`. `moppe --help` lists them.
  - Finished worlds load from and save to a stable cache keyed by the
  complete world recipe. Beneath it, the land (the geology's output,
  docs/land.md) comes from the package's `worlds/`, the cache, or is
  generated and saved. `tools/fetch-land 4096 play 123 80` downloads the
  published desktop land (`lands.json`), and `tools/publish-land` shares one.
  - [Cinematic lighting](nhal.md#cinematic-lighting) adds reflected
    colour, local shadows, [stone relief](rock-relief.md) and
    [ground contacts](ground-contacts.md). Try a bike headlamp on a forest verge
    after sunset, or watch the light from the fire on the pan.
    On a Mac or PC with hardware ray queries, trees and parked cars
    can cast shadows into the beam. The WebGPU version uses the ground
    and the visible scene.
  - Dynamic resolution in `moppe/render/dynamic_resolution.hh` aims
    for 60 fps. It lowers the 3D resolution in steps of 1/32 and raises
    it again when the GPU has time. In ordinary play on a Mac with
    MetalFX, sustained pressure also switches to the portable resolve,
    hands trees and grass to their simpler shapes sooner and skips
    motion blur and mild defocus. Near shadows cover half the usual
    width with the same number of texels. The far map takes over
    outside this region. The near road surface keeps its relief,
    tyre contact and loose gravel.
  - If the smallest scene still misses the budget on a large display,
    the Mac can reduce output to 1080 pixels high. On an ultrawide
    screen the 16∶9 play area is then 1920×1080. The HUD uses the
    output pixels. The scene keeps at least 450 lines where the
    available input allows. Output stays reduced until a display
    change or restart to avoid repeatedly reallocating the history.
    `MOPPE_PIXELDENSITY` pins the density limit instead.
  - If the GPU still takes more than 1/48 s per frame for eight
    consecutive measurement windows at the floor, ordinary Mac play
    paces at 30 fps. Four windows below about 19 ms bring back 60.
    `MOPPE_FPS_REPORT=1` logs the loop and the slowest step.
    [Full-screen measurements](metal-shader-profiling.md#fullscreen-play)
    include actual display times, scene sizes and GPU costs.
  - The portable launcher selects the Deck preset on Steam Deck.
    It paces play at 30 fps and keeps at least 22/32 of each native
    dimension at 1280×800 (see [Steam Deck](steam-deck.md)). An explicit
    render scale, a capture and a recording keep a fixed size.
- Two forest-light choices, on by default on the desktop. A sweep of the
  crowns within about 240 m finds the skylight that reaches the ground at
  2 m a cell (`moppe/renderer/world/near_canopy.hh`); the world's own map
  is 78 m a cell in an 80 km world. `MOPPE_NEAR_CANOPY=0` turns it off,
  and `=1` turns it on in the browser, where it is untried.
  `MOPPE_CROWN_FLOOR` scales the least skylight inside a crown: 0.4 by
  default, 1 for the older bright interiors. Still open: the map holds only
  the light at the ground, so trunks take that value all the way up, and
  the land counts as level within a ray's reach.
- An opening shot with `above M` keeps that height over the ground or road
  as it moves (`moppe/game/opening.hh`), e.g. `shot drive eye X Y Z heading
  62 pitch -3 fov 66 hold 14 push 140 above 1.7`. Any other moving shot
  that dives underground says so on stderr.
- The forest is the trunk forest (`moppe/renderer/shaders/world/forest.lisp`):
  tiered spruce and birch with leaf clumps on branches, at mature-stand
  heights with long clear trunks in closed stands. Autumn reaches the
  uplands first: birch there turns, crown tops first and clump by
  clump, along a ramp from green through lime and lemon to gold, amber,
  and for a few russet (`autumn-leaf` and `tree-palette`), drops a leaf
  carpet, and the high heath turns. The `leaves` program adds falling
  leaves only in autumn.
  Look for small fans of leaves on short birch twigs, forked tufts of
  Scots pine needles and the droop of the older spruce limbs. The
  open-grown trees spread more, especially birch. Wider crowns count
  towards the visible area of their species in the distant stand. The same
  branches supply the silhouettes of distant crowns. To check the
  transitions from helicopter height, record [the crown
  route](../tools/crowns.shots) with the command at the top of the file.
  A compute pass culls individual trees and counts the indirect draws by
  species, variant and [detail tier](nhal.md#forest-detail-and-shadows).
  All share one index buffer.
  Within some 13 to 30 m, by lens, a spruce gets a mesh of its own
  (`TreeArchetypeLibrary::close`): each bough is a tapering limb with
  side twigs and hanging combs, cut from a finer needle atlas
  (`build_shoot_atlas`). Hazel leaves by the road are life size, 9 cm or
  so, with teeth cut by `leaf-margin` in grass.lisp.
- The woods come up to the road. Trees are no longer cleared from a wide
  strip on either side. Each way keeps its own verge (`verge_of` in
  `moppe/game/forest.cc`), and young spruce, birch and pine fill the light
  it lets in (`woodland::Understorey`). Storms lay logs the same way, more
  or less, with stumps at their feet (`woodland::Deadwood`). Moss grows
  along a log's back and a walker can climb over it. Bracken holds the
  glades, part of it turned gold and rust, and leaves drift on gravel
  outside the wheel lanes. To count trees by distance from the road, run
  `tools/moppe-studio stand X Z --reach 60` against a live game. To film a
  road with its bends, give a shot in a `MOPPE_OPENING` list
  `follow METRES` and `above 1.7`, as in [this
  drive](../tools/forest-road.shots).
- Look for apple trees beside kept farmhouses, in short rows behind them
  and occasionally on grazed meadow edges. Their low forks follow
  the season. To stage [the same garden](../tools/apple.shots), set
  `MOPPE_APPLE_SEASON` at launch to `spring` (pink buds and blossom),
  `summer` (small green fruit), `autumn` (ripening fruit and turning leaves)
  or `winter` (bare spurs). This override affects only apple trees.
  With no apple override the orchard follows the **My world** season.
- The hiker in `models/hiker.blend` wears Krisjanis's blue shirt, navy
  cap, cargo shorts, hiking boots and canvas pack. The fitted shirt has
  rolled sleeves, a split hem and an open collar. Press `Y` to add a
  neckerchief. The four builds reshape the rest mesh and clothing
  around the same 16 bones. The grip and
  expression shape keys curl the fingers and move the brows and smile.
  `shared/avatar.cc` solves the skeleton and `shared/figure.cc` skins the
  visible parts. On foot the first-person camera hides the local body.
  In a cab it keeps the arms and lap clear of the near plane.
  `make figure` exports the editable parts to
  `data/models/hiker/*.arrows` and the ranges and rest frames to
  `moppe/shared/hiker_model.hh`. It also renders a pose lineup to
  `FIGURE_PREVIEW` (default `/tmp/hiker.png`). `make figure-model`
  regenerates the .blend from `tools/figure/build.py`, discarding hand
  edits. Bone joints and lengths must match `avatar_size`.
- The bike and glider are modelled the same way, `models/bike.blend` and
  `models/glider.blend` (scripts `tools/figure/bike.py`, `glider.py`), as
  rigid assemblies: empties marked `moppe_mesh` export their children in
  the empty's frame, and empties marked `moppe_point` export model-space
  points (axles, pivots, grips, pegs, saddle, harness) that the game
  places parts and the rider by. `tools/figure/export_model.py` writes
  `moppe/game/{bike,glider}_model.hh` and the compressed Arrow meshes
  in `data/models/`. The glider's two bridles stretch from the basebar
  eyes to the moving fork clamps and the grab strap across the rear
  subframe. `make models` re-exports all vehicles. `MODELS_REBUILD=1`
  also regenerates their .blend files from the Python sources.
  `tools/figure/beauty.py` renders one model's studio
  portrait in Cycles for the README (`screenshots/vehicles/`). Each paint
  carries its material's whole Principled BSDF (`model_mesh::Paint`:
  metallic, roughness, clear coat, transmission, sheen, emission), set
  in each script's `FINISH` table (the Caddy's and the jeep's
  `MATERIALS`) through
  `shapes.material`: glossy plastics and bright alloys on the bike,
  flat army paint on the jeep, old enamel and cast iron on the
  tractor, aviation paint and a see-through canopy on the helicopter,
  sailcloth and aluminium on the glider.
- Road lights follow the driver, including the autopilot. Steering past
  46% flashes the corresponding indicators for another 1.2 seconds after
  straightening. A steering correction can switch sides only between
  flashes. Holding reverse first lights the brakes at speed, then
  the white lamps as reverse engages. Companions share the lit signals.
  Buses signal into and out of stops. At night, drivers dip from 84 m to
  39 m when they see another vehicle ahead within 155 m, including over
  a crest once it comes into sight. Stopped buses keep their beams low.
  Try `MOPPE_WEATHER=mist tools/record OUT.mp4 caddy --clock 21.5` or add
  `MOPPE_RIDE_CAMERA=front` to watch the beams from ahead.
  As the sun comes up, light reflected from the road fades while
  the lamp faces stay visible. Mist and rain keep more of the glow.
  Surfaces look up nearby lamps in 16 m cells. The half-resolution shafts
  pass samples the stretch of each beam between the eye and the visible
  surface. Lamps don't cast their own shadows.
- The Caddy (`mov::Car` on `caddy_rig`, `moppe/mov/car.*`,
  `models/caddy.blend` from
  `tools/figure/caddy.py`, drawn by `game/caddy_render.*`) is a
  first-series VW Caddy pickup on Swedish plates, usually parked
  up from the boat’s shore. The fibreglass camper has
  three glazed openings, tied curtains, a roof vent and a mountain stripe.
  The rear sling legs pick up the eyes on its roof rails. The compressed
  front seats and raised headliner give the driver and passenger room
  under the roof. In first person, the needle in the instrument panel
  shows the car's speed along its length, up to 160 km/h in either
  direction. On foot, press `F` beside it to drive it and `F` again to
  leave through the driver's door. Use `W`/`S`, `A`/`D` and `Space` as
  in the jeep. It is a Box3D assemblage like the jeep but a road car:
  front-wheel drive, soft springs, some 140 km/h flat out (its wheels
  may spin faster than Box3D's quarter turn a step). What the mount key
  takes on foot is the nearest vehicle within its reach
  (`GameSession::mount_within_reach`). `MOPPE_DEMO=caddy`
  (`tools/record OUT.mp4 caddy`) has the autopilot drive it.
- Model materials reach the shaders: each streamed vertex carries a
  `render::Surface` (metallic, roughness, clear coat, sheen), set from
  the exported Principled BSDF by `model_mesh::record`, and the uber
  program shades such vertices with GGX sun highlights, the sky
  reflected (the water's `water-sky`) and blurred with roughness, and a
  clear coat; see-through paints (glass) draw blended with Fresnel.
  Draw lists without a material keep the old shading. Vehicles lend
  their meshes to the sun's near shadow cascade
  (`Renderer::begin_shadow_casters`, the `mesh-shadow` program), so they
  shade the ground and their own insides.
  `pose_holding` seats the rider. The shoulders lean far enough to
  keep the bars inside the curled fingers through a turn. On the cycles
  the boot and pedal pitch together under the ball of the foot. A
  driver lets the steering rim slip through their hands at full lock.
  A glider pilot hangs prone at the basebar.
  `MOPPE_DEMO=glide` deploys the wing on the autopilot's first high leap,
  and `MOPPE_RIDE_CAMERA=side|front` locks a capture camera beside or
  ahead of the bike, the glider, or the driven jeep, tractor, or Caddy.
  For a closer look at a vehicle, use `MOPPE_RIDE_CAMERA=detail` with
  `MOPPE_RIDE_CAMERA_ANGLE=125` (degrees around from behind). Use
  `orbit` for a moving shot. With either, `MOPPE_RIDE_CAMERA_DISTANCE`
  sets the boom in metres, e.g. 32 to frame a plane in portrait.
  These follow the helicopter even when it
  carries a load. The boat keeps its own wider orbit described below.
  Use `MOPPE_RIDE_CAMERA=helm` for the first-person view on any machine.
  `tools/record` starts `ride`, `wheelie`, `glide`, `jeep`, `tractor`, `caddy`,
  `school_bus`, `mountain_bike` and `long_john` on a clear run of generated road
  (`MOPPE_DEMO_ROAD=auto`). The search shares the walking recorder's checks
  for tread width, slope, bridges and bends. It tries a 192 m run, then
  shorter ones, keeping each vehicle's usual stunts. A world with no such
  road keeps its original start. Use `MOPPE_DEMO_ROAD=off` to film there.
  To compare machines on the same road, try
  `MOPPE_DEMO_ROAD=580 MOPPE_RIDE_CAMERA=orbit tools/record /tmp/drive.mp4 jeep`.
  It starts the driver 580 metres along the bus loop and holds the
  throttle, leaving bends to the usual road assist. The value in metres
  wraps round the loop. This needs a land vehicle and a world with the
  bus road. Snowmobiles keep their snowfield.
  To film off-road, give `MOPPE_DEMO_ROAD=64424,38400,-70` instead:
  x and z in metres, then heading in degrees from +z toward +x. Scout
  the run first. The driver holds the throttle even away from a road
  and won't steer around trees, water or the edge of a cliff.
  The same triple can launch `boat` or `jet_ski` on open water, keeping
  the water autopilot. A dry or frozen mark leaves the usual berth.
  Nearby tyres cast tight contact shadows on the road. They follow
  the springs on each wheel, including the tractor's trailer and other
  players' vehicles. They fade as the tyres lift off and beyond 26 m.
- The jeep (`mov::Car` on `jeep_rig`, `moppe/mov/car.*`,
  `models/jeep.blend` from
  `tools/figure/jeep.py`, drawn by `game/jeep_render.*`) looks for a
  pull-out along the road loop. Its speedometer
  follows the wheels' forward speed, the spare on the tail shares their
  rim paint, and the four orange eyes on the cage take the sling.
  The winch and rolled canvas are decorative. Find any of the
  machines on the map or in the log under `moppe: ... parked`. On foot,
  press `F` beside the jeep to drive it and `F` again to step out. `W`/`S`
  drive and reverse, `A`/`D` steer, `Space` brakes, `Tab` cycles the
  view. It is life size and seats two: in multiplayer, `F` beside the
  passenger seat of the other player's jeep takes it
  (`Doing::riding_along (Machine::jeep)`), and the jeep's pose travels
  in the companion snapshot. Every machine that seats two rides the
  same way, by its `MachineKind::passenger_seat`: the jeep and the
  Caddy beside the driver, the helicopter beside the pilot (both
  behind its tinted glass), the boat on its fore seat, and the jet ski
  pillion behind its rider; one standing on land, or the boat or jet
  ski while the other player drives it (`seat_within_reach`). The
  bikes and the tractor seat one. Like the bike it is a
  Box3D assemblage: a chassis of two box hulls on four sphere wheels,
  each on a wheel joint that springs, drives, brakes, and (in front)
  steers it, over its own streamed height-field patch and trunk
  capsules (`mov::GroundPatch`, which the bike shares). Its frame is the world's, x to the driver's left.
  `MOPPE_DEMO=jeep` has the autopilot drive it (`tools/record OUT.mp4
  jeep`), and `MOPPE_RIDE_ALONG=1` takes the other player's passenger
  seat as soon as they appear, for captures.
- The mountainbike (`models/mountain_bike.blend` from
  `tools/figure/mountain_bike.py`, drawn by `game/mountain_bike_render.*`)
  is a classic early-nineties hardtail in deep green and cream at life
  size, left at the top of the trail's climb facing down it, or at the
  highest lookout near the trailhead (`park_mountain_bike`). On foot, `F`
  beside it rides it and `F` gets off; `W` pedals (the crank turns at a
  cadence through the gears, still while freewheeling), `S` brakes,
  `A`/`D` steer, and `Space` bunny-hops. It is the rigid bike's
  assemblage on another `mov::BikeRig` (`mountain_bike_rig` in
  `mov/rigid_bike.hh`; the MX 17 uses `trail90_rig`), and the session
  holds it as a second `mov::Vehicle` (`GameSession::mountain_bike`,
  `Doing::driving (Machine::mountain_bike)`). `MOPPE_DEMO=mountain_bike` (`tools/record OUT.mp4
  mountain_bike`) pedals it on the autopilot; the other player sees it
  (companion wire version 7).
- The Long John (`models/long_john.blend` from `tools/figure/long_john.py`,
  drawn by `game/long_john_render.*`) is Krisjanis's homemade cargo
  bike: a donor 26-inch rear triangle in worn red welded to his raw-steel
  box and hoop, a 20-inch front wheel 1.894 m ahead, cable steering,
  38/18 single speed. Its geometry comes from
  `tools/figure/long_john_source.py`, the procedural twin solved from
  his photos, run without weld beads or chain links. It stands outside
  the nearest farmhouse (`m_places`), or at a lake outlet or the
  landing, within 3 km (`park_long_john`); `F` by its saddle rides it, `W` pedals (with its
  hub motor's help, some 25 km/h), `S` brakes, `Shift` skids. It rides
  on `mov::long_john_rig` (`BikeRig::front_wheel_radius` gives it its
  small front wheel), as `Doing::driving (Machine::long_john)`; `MOPPE_DEMO=long_john`
  (`tools/record OUT.mp4 long_john`) pedals it, and the other player
  sees it (companion wire version 12).
- The boat (`moppe/mov/boat.*`, `models/boat.blend` from
  `tools/figure/boat.py`, drawn by `game/boat_render.*`) is Krisjanis's
  hard-chined plywood skiff, to his figures: 3.93 m long, 0.95 m wide,
  0.4 m deep, of Latvijas Finieris film-faced birch under glass and
  epoxy, lately painted white (the dark film shows where it is worn),
  its sheets joined by CNC-cut serpentine joints, with a blunt narrow
  bow, a carrying handle and a blue painter there, and two moulded seats
  in tandem. Its long-tail (a Honda GX200, 4.1 kW, under a GX160's
  sticker as on his) hangs on a gimbal centred on the transom: a grey
  shaft to a red three-blade propeller behind a red sickle skeg, and a
  long black handle with an hour meter, offset to starboard.
  It lies moored at
  the shore of the sea or a big lake nearest the spawn (`park_boat` in
  game_machines.cc). On foot, `F` beside it takes the helm and `F` steps ashore
  over whichever side has the shallowest water; `W`/`S` drive and
  reverse, `A`/`D` swing the tail to steer, and `Space` (the right
  trigger) holds the governor tied back. The engine's thrust is the
  propeller's grip standing and its power under way, and the hull's
  hump of wave-making drag is added whole, so it does his figures:
  some 24 km/h alone (29 tied back) and 15 two-up, stuck at the hump
  (26 tied back). The boat and engine weigh 70 kg. In multiplayer, `F`
  beside the other player's boat while they are at its helm takes the
  fore seat (`Doing::riding_along ()`, `m_seat_boat`), and the helm's game carries
  the passenger's 80 kg (`Boat::set_passenger`). Run up on the land,
  `F` takes up a rope to its bow handle and walking drags it back to
  the water (`Machine::boat` in rescue.hh); the helicopter can hook it
  too. The water acts on the hull
  panel by panel (pressure at depth, ram and suction, skin friction, all
  relative to the current, so rivers carry it), which floats, heels,
  trims, and planes it; the propeller drives only while in the water,
  in the stern wave that rises round it at speed. The skeg below the
  propeller steers even while coasting. It responds to water crossing
  it, so drifting at the speed of the river gives little steerage.
  The crew shifts weight into a roll and the hull can glance off a rock
  while pitching and turning. Capsizing cuts the motor. The boat floats
  and rights itself after three seconds, the jet ski after two. In open
  water they keep drifting downstream. The helmsman's 80 kg
  comes aboard and steps off with them. The sea heaves under waves
  (`moppe/terrain/sea_waves.hh`: six Gerstner trains before the wind,
  a metre or so trough to crest) that move the water program's surface
  itself and break white in the shallows; `water_surface_at` reads the
  same waves on the CPU at the game's time, so the boat rides, the
  walker wades, and the wake lies on what is drawn (`still_water_at` is
  the level without them). They scale by the sheet's wave lane squared
  and die over the last four metres of depth, so lakes stay all but
  calm and rivers flat. In the shallows, reeds follow the waterline and
  lily pads grow in patches on the still side of the current, with white
  blooms among the leaves. They part around the player. Their positions
  come from the same water, flow and detailed ground as the shore, with
  the two levels of each plant sharing one set of vertices. Look from the
  bank or from the boat with `MOPPE_BOAT=lake`.
  The boat is moored on the nearest open shore
  of the sea (`MOPPE_BOAT=lake` takes the nearest big lake instead). It draws a Kelvin wake, a
  rooster tail, and bow spray; `MOPPE_DEMO=boat` (`tools/record OUT.mp4
  boat`) has the autopilot take it out (companion wire version 9),
  weaving over open water clear of the shallows; `MOPPE_BOAT=river`
  moors it on the greatest river some 1.2 km above its mouth
  and the autopilot follows the river down to
  the sea. Besides `side|front`, `MOPPE_RIDE_CAMERA` films the boat as
  `drone`, `aerial`, `orbit`, `top`, `fpv`, `hull`, `stern`, `helm`,
  or `flyby` (each with its own lens; `MOPPE_RIDE_CAMERA_ANGLE` swings
  the following ones round), and `tools/boat-promo OUT.mp4` records
  and cuts a 50 s 1080p promo from them (clips kept in
  `build/boat-promo`, so recutting `FILM` takes a minute).
- The Ripa 440 snowmobile stands on open high ground; find it on the map,
  or start riding with `MOPPE_DEMO=snowmobile`. `F` mounts or dismounts,
  `W` opens the throttle, `S` brakes then reverses, `A`/`D` turn the
  runners and Space brakes the track. The steel keels steer only under
  load and scrape on bare ground. On the snowy fells the belt kicks up
  a fan of powder and ice chips, leaving a ribbed trench between two
  narrow ski cuts. Boots and tyres compress the same snow. A hiker's
  footprints follow the heel and toe at each footfall, including other
  players' steps. The terrain reads the signed height of each cut and
  the powder pushed up at its edges. Marked tiles stay in session
  memory outside the view.
  `tools/record OUT.mp4 snowmobile --start 3` films the ride.
- The jet ski (`moppe/mov/jet_ski.*`, `models/jet_ski.blend` from
  `tools/figure/jet_ski.py`, drawn by `game/jet_ski_render.*`) is a
  sit-down runabout of the early nineties: white glass fibre 2.9 m
  long and a metre in the beam, teal and magenta flashes down its
  flanks, a long saddle between two footwells, a cowl rising to the
  bars, and a 650 cc two-stroke twin (37 kW) turning a jet pump. It
  lies afloat beside the boat: at the landing, alongside the jetty's
  other side (`park_jet_ski` in game_machines.cc; the log line `moppe: jet ski
  afloat` says where). Major rivers clear submerged sills under their
  final water level, including the approach to a lake or the sea. Stay
  in the channel: exposed bars and banks can still beach the ski.
  On foot, `F` beside it gets on and `F` gets off
  over whichever side has the shallowest water; `W` opens the
  throttle, `S` drops the reverse bucket, and `A`/`D` swing the
  nozzle. It is the boat's kind of body (one Box3D hull over its own
  ground patch) under the same water, panel by panel
  (`mov/hull_water.*`: `press_hull`, shared with `mov::Boat`), but
  decked, so it floats however it lies, with a vee bottom that planes
  within a few lengths, some 60 km/h flat out, and 285 kg with its
  rider. The pump pushes only while its intake grate is in the water
  (the engine races off a wave), and only the jet steers: with the
  throttle shut the bars do next to nothing. The rider balances it
  and leans it into a turn (`JetSki::lean`). Run up on the land, `F`
  takes up a rope to the eye in its stem and walking drags it back
  (`Machine::jet_ski`); the helicopter can hook it. It throws a plume
  from the nozzle and spray from the bow, and leaves the boat's kind
  of wake. `MOPPE_DEMO=jet_ski` (`tools/record OUT.mp4 jet_ski`) has
  the autopilot ride it out over open water, and
  `MOPPE_RIDE_CAMERA=side|front` stands beside it; the other player
  sees it (companion wire version 14).
- The bus's model (`models/bus.blend` from `tools/figure/bus.py`,
  exported as `moppe/game/bus_model.*` by `make models`) is a
  forward-control country bus of the fifties in post-coach yellow, 11 m
  by 2.5 m, its origin on the road under its middle: a body with the
  cabin in it, the glass to draw last, a front wheel and a rear pair,
  the door's two leaves (each about its hinge's point, opening outward),
  and the steering wheel, with points for the axle ends, the driver's
  seat, grips, and pedals, the 42 passenger seats, the door, the step,
  the lamps, and the blank destination sign.
- On the MX 17, tap `Space` to spring off the suspension and hold for
  jet thrust. The Night Rider helmet, sleeves and shin guards light
  up in mint and violet, pulsing in sequence under boost. Twin aurora ribbons stream from the bells and leave a
  trail of mint and violet sparks. Hold boost through 0.6 seconds of
  airtime to launch a gold star inside a ring of sparks. Keep flying
  for another burst every two seconds, alternating cyan and pink.
  Both bikes allow the same late and early jumps as skis.
  Holding the trigger through a landing never requests another hop.
- To feel the yielding ground, coast from loose trail onto a stretch
  of packed gravel. The rear wheel spends a little more energy making
  a deep rut. Turn round and look from hub height to see the rubber
  blocks, low lips and the break where the rear wheel came off the
  ground. The latest 20 metres stay visible. A hard surface, snow
  or water ends the trail of displaced soil.
- Skids, on both bikes: riding, `Shift` (the controller's left trigger)
  stamps on the rear brake. The rear wheel locks, its tyre's grip drops
  to a sliding friction, and the bars swing the tail out about the
  front wheel, so a held skid with the bars over brakes the bike round
  into a new heading, throwing a fan of dirt; let go, the tyre grips
  again gradually (`RigidBikeControls::skid`, `Vehicle::set_skid`).
- Wheelies on the MX 17: riding, hold `R` (the controller's left
  shoulder) to lean back and open the throttle: the rider's weight goes
  back, the traction control lets the front come up, and the throttle
  rolls on progressively, so the drive lifts the front wheel and the
  Box3D bike pivots on the rear (`RigidBikeControls::wheelie`). Up there
  the rider balances it with their body as far as it reaches; more
  throttle lifts it, `Shift` (covered, not stamped on) brings it down,
  and a throttle held open rears it past the vertical to fall over
  backwards. The rider hangs back off the saddle on straight arms
  (`pose_rider` in vehicle_render.cc). The ground covered on the back
  wheel counts over the speedometer and scores two points a metre past
  five (`m_wheelie_m` in game_session.cc); `MOPPE_DEMO=wheelie`
  (`tools/record OUT.mp4 wheelie`) rides them on the autopilot
  (companion wire version 11).
- The orange MX 17 (`models/bike.blend` from `tools/figure/bike.py`,
  drawn by `game/vehicle_render.*`) uses the original Trail 90 simulation
  (`trail90_rig`, 1.22 m between axles, 5.2 kW, 175 kg with its rider).
  The knobby front and rear wheels have different rims and share a
  290 mm rolling radius. The fork telescopes, the chain swings with the
  rear wheel and the monoshock coil compresses between its two collars.
  The hiker puts on a full-face helmet, rises on the pegs as the wheels
  extend and folds into landings. In a turn the bars pivot along the rake
  of the fork, dipping the inside grip. The rider shifts across the seat,
  raises the outside elbow and looks through the bend. The garage colour
  follows the shrouds, helmet, tail, hand guards and fender. In Blender,
  tag materials with `moppe_repaint` set to `body` or `rim` to opt a vehicle
  into explicit paint slots. Leave the marks off to keep automatic colour
  selection.
- The helicopter (`moppe/mov/helicopter.*`, `models/helicopter.blend`
  from `tools/figure/helicopter.py`, drawn by `game/helicopter_render.*`)
  stands on a pad of its own a few hundred metres from the trailhead,
  the levellest open ground there, raised where it can be, with no
  tree within reach of its rotor (`park_helicopter` in
  game_machines.cc). The rescue helicopter has a three-bladed rotor,
  a glazed cabin for two and controls linked to the pilot's hands.
  In first person the view follows the nose through a bank. The attitude
  indicator shows pitch and roll, and the red end of the compass points
  north, even with the HUD hidden. The other gauges are decorative.
  On foot, `F` beside it takes the pilot's seat; the rotor spools up for
  a few seconds before it will lift. `W`/`S` fly ahead and back, `A`/`D`
  turn, `Space` (right trigger) climbs, and `Shift` (or holding `E`,
  controller `A`) descends; `F` steps out once it is down. It is one
  Box3D body on skids whose rotor thrust acts along its up, so it goes
  where it leans, but a flight computer flies the attitude and the
  collective: let go and it holds its height and comes to a hover, low
  and fast it keeps clear of the ground ahead, and descending it slows
  for the touchdown. `MOPPE_DEMO=helicopter` (`tools/record OUT.mp4
  helicopter`) has the autopilot take it up, hook the jeep parked
  beside it, and fly it off. Flying over a machine (the bike, the
  mountainbike, the jeep, the tractor, the Caddy, the boat, or the jet
  ski) with the line in reach of it -- some metres up and up to eight
  to one side, no aiming needed -- `F` hooks it on a line under the
  helicopter (`moppe/game/sling.*`, `GameLogicState::m_sling`,
  `GameSession::hook_within_reach`), and `F` again lets it go, from any
  height, before `F` steps out. The line is a stiff spring from the
  hook to a ring over the load's centre of mass, pushed each step on
  both Box3D bodies; the flight computer lifts and leans against its
  pull (`Helicopter::set_load`), so a heavy load drags it down and
  slows its climb, and the Caddy, slung, damps its swinging and turns
  its nose the way it is carried (`Car::set_slung`).
  `MOPPE_RIDE_CAMERA=side|front` stands beside the hanging load. The
  other player sees the load fly but not the line.
- The tractor (`moppe/mov/tractor.*`, `models/tractor.blend` from
  `tools/figure/tractor.py`, drawn by `game/tractor_render.*`) is a
  little red farm tractor of the old kind, open, with a pan seat
  between big ribbed rear wheels. It stands out on the open ground
  ahead on the bike's other side from the jeep (`park_tractor` in
  game_machines.cc). On foot,
  `F` beside it climbs up to drive and `F` again climbs down; `W`/`S`
  drive and reverse, `A`/`D` steer, `Space` brakes, and off the
  throttle it comes to a stand by itself. Its frame's origin is on the
  ground between the axles. Like the jeep it is a Box3D assemblage, a
  rear-heavy chassis of three box hulls on four sphere wheels, but only
  the big rear pair drive it: hard and slowly, the engine governed to
  some thirty kilometres an hour, easing off if its nose lifts so that
  it does not rear over. The stack smokes while someone sits at the
  wheel. It tows a trailer everywhere (`models/trailer.blend` from
  `tools/figure/trailer.py`, drawn with it by `render_tractor`): a
  one-axle plank trailer whose sides, headboard, and tailgate are
  boarded in the rainbow's six colours, violet at the foot to red at
  the top, between navy stakes under a cream rail, with a ladder rack,
  a pine deck, pink wheels, and a yellow A-frame drawbar. It is part
  of the tractor's assemblage (`Tractor::trailer_*`): a box hull on two
  sprung sphere wheels, its drawbar's eye on a ball joint at the
  tractor's drawbar pin that lets it swing some 65 degrees either way,
  so it cuts corners, follows round, and jackknifes backing up. Its
  wheels roll free, brake with the tractor's, and lock when it is
  parked. Machines that meet it knock it aside by bumpers of its own
  (`towed_bumpers` in rescue.cc); the rope and the sling tie to the
  tractor. The other player sees it, its driver, and the trailer
  (companion wire version 15); `MOPPE_DEMO=tractor` (`tools/record
  OUT.mp4 tractor`) has the autopilot drive it.
- Walking and pogoing use the same capsule sweeps, contact planes and
  foot probes against scenery and the local fleet (`mov::MoverScene`).
  They meet the machines' actual Box3D hulls and wheels, including the
  tractor's trailer, without meeting the copies of the ground in each
  rig. On the Moon only the shuttle is present. This contact is one-way:
  the walker doesn't shove the machine or ride along on its roof.
- Fleet collisions (`game_session_vehicles.cc`): all local machines apply
  forces before one shared Box3D step. Wheels and hulls can wake parked
  machines and an impact on the trailer pulls through the hitch. Each rig
  touches only its own streamed ground and obstacle patch. Buses and peers
  supply moving bumpers: they can push local machines but follow their
  owner's trajectory. `tools/record OUT.mp4 trailer` shows a side impact.
- Moving equipment (`work_equipment.cc`): the crane and stabilizers, timber
  arm, harvester and held stem, bin lift, helicopter bucket and pickup
  trailer and cargo have moving boxes in that same world. They block the
  walker and push loose gear and other rigs. They follow the animation even
  on impact, without pushing their own carrier or stopping on scenery.
  Machines on a sling keep their own dynamic bodies. The pickup unloads
  the Jeep beside the trailer.
- Getting unstuck (`moppe/game/rescue.*`): a machine whose
  driver holds the throttle three seconds without its getting three
  metres on is stuck (`Trouble`, in `GameLogicState::m_trouble`);
  driven and stuck, it heaves itself the way the driver wants every
  second and a half, harder each time. A skiff or jet ski can only
  push off against something solid. Hold `A` or `D` with the throttle to
  choose a side. While the hull still floats, the shoves stop growing
  after the second one. Left stuck, `F` beside it takes
  up a rope to its nearer end instead of getting in: walking away hauls
  it out after the walker, slowly, walking at it pushes it, and `F` lets
  go; moved three metres it is free and `F` gets in again. `tools/record
  OUT.mp4 haul` and `bump` show both.
- [Wild birds](birds.md): `tools/record OUT.mp4 birds` walks up to the
  starlings on the cottage fence. `cranes` follows migrating common cranes,
  `murmuration` the starlings gathering over water at dusk. `mallards`
  follows a feeding pair as a skiff approaches, with sound. `sandpiper`
  follows a common sandpiper across the shallows with sound. Add `--audio`
  for the mix at the player's ears, even when the camera flies away.
- Target range (`moppe/game/target_range.hh`). In play press Shift-Tab
  to equip a rifle and again to switch between rifle and bazooka. Press G
  while equipped to travel to the firing line, marked Shooting range on
  the local map. The targets and crates stay in the clearing near the
  trailhead even when you put the gun away.
  Use WASD to walk. Aim with the arrow keys or mouse.
  Fire with Space or a click.
  Listen for three notes and watch which brass suns light up. The call
  changes with the season. Echo it with the rifle and choose the order
  of the last two notes, or make up all five. The clearing plays your
  tune back. Match the call and the lanterns stay lit. Press R to hear
  the call again. Record with `tools/record OUT.mp4 sun-clocks`.
  The rifle scores 25 for a bullseye or
  10 for an outer ring. A rocket bursts after a short flight, breaking
  wooden crates and scoring 5 per prop. R resets the gallery. Escape puts
  the weapon away. Herd animals and poultry have shields that block firing.
  Multiplayer friends have gold rings. Tag them for 20 points at most once
  per second per friend. They see a notice. Only the tag travels over the
  network. The gallery props and scores are local, and shots never damage
  players, wildlife or the landscape.
- Animals (`moppe/game/animals.*`, drawn by `game/animal_render.*`;
  models `models/<species>.blend` from `tools/figure/animals.py`, the
  poultry from `tools/figure/hens.py`, `make animals`): North Swedish
  horses, fjällkor, and Gotland sheep
  graze the ground the farms, the landing, and the kept sanctuaries
  still graze (`grazing_pressure`), with a paddock of each a stone's
  throw from the trailhead (`Fold::Kind::trailhead`), and wild herds keep to their own
  country -- moose browsing young forest by the mires, roe deer at the
  forest's edges, reindeer on the highest of the fell. Each wanders,
  stands, puts its head down to crop (`Animal::head`; the muzzle
  reaches the grass), and walks on to fresh grass near its herd; someone
  coming near makes it look up and then move off with its herd, the wild
  ones from much further (`SpeciesTraits::wary`), a machine from
  further still. Nothing can hurt them. They still give way and run,
  but within 80 m of the player their torsos meet the walker, vehicles
  and loose gear in the shared solver. Tied stock use the stall's fixed
  collider. Birds yield or fly off without blocking movement.
  The four-legged animals are drawn as rigid parts swung
  about pivots (neck, head, two parts a leg drawn on both sides, tail),
  stepped within 700 m of the camera, not in `GameState` and not shared
  with the other player. `MOPPE_WALK=animals[:SPECIES]` starts beside
  the nearest herd (of stock, or of `cow`, `roe_deer`...), waits, and
  walks at it; `MOPPE_ANIMAL_CAMERA=<m>` follows that animal from the
  side; `tools/record OUT.mp4 animals` records it; The log's `moppe: animals:` lines say how many and
  where the nearest of each stand. Each barn lived in keeps two horses
  and two cows tied in their stalls with their heads to the manger and
  two or three Linderöd pigs loose in a pen (`Stall`, `Animal::indoors`,
  `keep_indoors`), standing on the floor (`floor_at`). Its poultry
  (`moppe/game/hens.*`: Skånsk blommehöns, a rooster, five hens, and a
  mother with her chicks at her heels) peck about the byre and the
  yard, in and out by the ramp, scurry from whoever steps among them,
  and at dusk go up to roost on the perches; they lay in the four nest
  boxes on the end wall (`GameLogicState::m_nests`, `lay_eggs`: up to
  three a box, one every few hours of the clock). On foot facing a box
  with an egg in it, `E` takes one into the basket, six at most. In the
  dark the barn's lantern is the lamp. `MOPPE_WALK=barn|byre|hens|eggs`
  starts before its doors, in the byre, facing the hens' corner, or by
  the boxes; `eggs` (`tools/record OUT.mp4 eggs`) takes three, walks out
  into the yard, and fries and eats them.
- Places at the ends of the roads (`moppe/game/places.*`, planned
  from `GeneratedWorld::roads()` when a world activates, before the
  trees and rocks, which keep out of their clearings): the landing has
  a plank jetty out to water deep enough to moor, and the skiff lies
  alongside it (`park_boat` moors it there before trying the nearest
  open shore); each peak sanctuary has a stone fire platform inside a
  low enclosure wall, with paving out through its gap down the
  footpath, tumbled the longer it has been left (`RoadPlace::
  abandoned_years_ago`). On foot at the platform, `T` lights its
  beacon and `T` puts it out (`GameLogicState::m_beacons`); it burns
  as a blaze, can be cooked on, burns for the other player too
  (companion wire version 13), and from afar shows as a glow by night
  and a column of smoke by day (`draw_beacon` in camp.cc), from the
  sanctuaries on its sightlines and anywhere else that sees the
  summit. Each lake outlet has a farm, `models/farm.blend` from
  `tools/figure/farm.py` (`make models`): a timber watermill with its
  undershot wheel turning in the outlet stream, a Falu-red house, and
  a barn, left as stone plinths once long abandoned (each building
  exports at three levels of detail, `house`, `house_mid`, and
  `house_far`, and places.cc draws the finest whose smallest parts --
  5 cm, 10 cm, the massing -- still span a pixel, through
  `Renderer::scene_focal_pixels`; no two of its faces share a plane);
  with a landing
  stage on the lake to fish from. Farmsteads -- a house and a barn,
  without the mill -- also stand beside the roads and across the open
  country below the high fells, some 380 m apart at least, the first a
  few hundred metres from the trailhead (`plan_homesteads`, `Farm::
  homestead`; 13 in the default world). The barn (12 by 8 m, Falu red)
  opens by a pair of doors up a stone ramp onto a board floor under a
  hay loft, its walls limewashed over a tarred skirting, its floor laid
  in planks, lit by day from its doors (`light_farms` in world_places.cc) and
  furnished (`barn_things` in farm.py: hay racks, the horses' tack,
  tools by the door, a wheelbarrow, a feed bin, a milking stool and
  pails, a horseshoe over the door, a cat asleep on the sacks); it
  can be walked into, the camera keeping inside; round
  it the yard's grass is trodden short (`UndergrowthParams::yard_*`).
  Two lanterns flank the farmhouse porch. A round loft window sits
  above the balcony. Winter adds thick snow caps, icicles, a lit
  garland and a star on the potted spruce beside the steps.
  The door stands open over a step, and inside, under a ceiling, are a
  woven rug, books, candles, a quilted bed and a stone fireplace.
  Press E by the bed to settle in, wait three seconds to fall asleep
  and press E to get up. Stage this with `MOPPE_WALK=bed`. The
  following camera keeps inside its walls (`ChaseCamera::confine`), and
  no grass grows under the floor of the house nearest the camera
  (`UndergrowthParams::bare_*`). `MOPPE_WALK=house` walks in through
  the door, `MOPPE_WALK=indoors` stands inside. By each place where
  two trees take a
  hammock, an old fire ring takes the camp's fire. `MOPPE_WALK=
  landing|sanctuary|farm|house|indoors|barn` starts on foot there; `moppe: places:` lines
  say where everything stands.
- Mushrooms (`moppe/game/mushrooms.cc`) grow in arcs around a few
  percent of the trees, more near the trailhead: chanterelles and funnel
  chanterelles under spruce, porcini under both, fly agaric under birch,
  drawn larger than life so they show over the forest floor. On foot,
  `E` (controller `A`; `F` too when the bike is out of reach) picks the
  one at hand. The first pick brings out the basket in the left hand.
  It fills visibly. Fly agaric is poisonous and stays. The picked indices
  live in `GameLogicState::m_basket` (`game/basket.hh`), and the ground
  follows them, meshed in 16 m tiles near the camera. The two nearest
  tile rings can cast the same caps into the sun map. The cap profile
  supplies baked sky visibility along the stem. Studio and opening
  shots stream the patch under the camera.
- The scan (`moppe/game/scan.*`): on foot, `Q` sends a ring sweeping
  out 60 m over the ground, and what it passes lights up for twelve
  seconds. In the point view click a name or its diamond to examine
  the find, just like clicking the object itself. Finds include groups
  of mushrooms (fly agaric in red, POISONOUS), suitable pairs of trees
  with their separation, and vehicles. The nearest get names where
  there is room. Each group remembers its individual mushrooms and
  updates when another player picks one. The moving light follows the
  ground. The names and distances use the same full-resolution Slug
  layer as the focus label. Direct control keeps vehicle silhouettes
  and bearings. The ring also works across a map seam.
- Vegetation (`map::analyze_vegetation` in `moppe/map/surface.cc`) is
  not drawn as zones. Hidden site fields -- soil water, soil depth, peat,
  cold (height, north aspect, frost hollows), wind exposure, and bedrock
  (a limestone sheet over a crystalline basement, cut through where
  erosion went deeper than it) -- meet each species' tolerance curve, and
  the species compete: spruce, Scots pine (`ForestForm::pine`), birch,
  and fell birch for the canopy; in the light they leave, lichen,
  heather and crowberry, bilberry, sphagnum, dwarf birch, sedge, and the
  alvar's turf on limestone pavement. The heath, the bog, the alvar, and
  the fjäll are where those overlap. Each species' share is a reading;
  the forest plan draws each tree's species from the canopy's shares
  (shrinking spruce to krummholz among the fell birch, bog pines to a
  person's height; the fell birch is its own form,
  `ForestForm::fell_birch`, a low tree of three to six white stems
  that sweep out low from one base and bend up at a knee, each with a
  forked twig and small clumps at the tips), and the field
  layer reaches the ground and grass as
  two sheets at texture slots 5 and 4. In ruska the fjäll's dwarf birch
  goes gold and its bilberry crimson. In the woods the same bilberry
  field grows patches of low, fruiting canes with red lingonberries
  on the drier rises. They displace the taller grass. Pale reindeer
  lichen breaks into low mats on the heath. The grass, flower and
  shrub passes sample the same patch and regional fields as the ground,
  so short turf can take hold in the darker hollows. The flower pass
  keeps their leaves on the same stems as the fruit drops below a
  couple of pixels. Look for blue-green juniper mats and spires on dry
  open heath, hazel poles fanning from one stool in broken shade on
  fresh lowland soil, and the arching canes and red hips of dog rose
  in sunny rough grass. These [shrubs](landscapes/vegetation.md) share
  the flower pass's wind and bend aside as you walk through them.
  To check their distance transitions, follow the juniper beside the
  pale boulder in [the riverbank shots](../tools/shrubs.shots). The
  camera pulls back along the road, zooms in on willows on the far
  bank and crosses a ridge. For the ride itself, try
  `MOPPE_DEMO_ROAD=672 tools/record /tmp/verge.mp4 ride --seconds 9
  --clock 14.8 -- --world-size 10 --terrain-resolution 1024`.
  Repeat with `--render-scale 0.38` after the double dash.
  Curling birch leaves and broken twigs lie on the
  slope of the ground triangle at their centre. The tree cover and
  the litter sheet choose where they gather. From further away the
  forest floor carries the same colours. In open sun, look across the
  grass at head height. Wind bends ripening seed heads in waves, and
  patches of willow run through the wetter hollows. The grass shader
  samples the same thickets for the distant sward and the near canes.
  On open sand and shingle just above the wash, look for sea buckthorn.
  The narrow leaves flash silver underneath. At the autumn equinox some
  have turned straw yellow and a few bushes have shed their leaves.
  Orange berries hug the older wood of female shoots, below the thorns.
  From farther away each bunch becomes a strip through the same fruit.
  Where heather leads, ling stands
  in the grass system as knee-high cushions with peaty gaps between
  them (shoots stiff, olive below, faded mauve, rust, or silver at the
  tip, as at the equinox: the higher, the more gone over), lower on the
  fjäll, where the grass gives out, and without meadow flowers
  (`ling-colour`, `ling-bloom` in world.lisp). Two readings come from the rock
  itself (`bedrock_exposure`, `spring_fen_abundance`, a sheet at slot
  12): granite whalebacks where the ice scoured the basement bare on
  knolls and ridges, pink-grey and jointed, with crusts of lichen
  and short turf in sheltered pockets, and the spring fen, bright
  green with ochre runnels, below the limestone's foot on a hillside,
  where the water that sank through the sheet comes out over the
  basement in a line of seeps. The log line `moppe: vegetation:` says
  how much dry ground each species leads, and how much is bare rock
  (some 4% and 2% fen in the default world, near
  (4023, 703) and (4096, 683) east of the trailhead).
- Disturbance (`moppe/game/disturbance.*`, `game::disturb_surface`)
  is the vegetation's last hidden field: what has happened to the
  ground. After the roads are planned over the undisturbed vegetation
  and built into the ground,
  lightning fires run through the dry pine country (downwind and uphill,
  stopped by water, bog, and bare rock, up to some 260 years old), each
  place the roads join grazes its pastures while it is lived in (the
  sanctuaries their upland slopes) and is walked back into once it goes
  quiet, and roads in use keep their verges cut. That gives three
  readings, `grazing_pressure`, `stand_recovery`, and `burn_recency`, and
  the vegetation is read again over them: fireweed (`fireweed_abundance`)
  takes a fresh scar, birch comes first after it, pine later, spruce
  last, grazing leaves heath on poor ground and turf on good, and the
  forest plan grows no older trees than the ground has had time for,
  while the stand a fire killed still stands over its burn as snags
  (`ForestForm::snag`: grey, bare, broken-topped, charred at the foot,
  and solid), fewer the longer ago it burnt. No trunk or bough is
  drawn thinner than a pixel (`stem-floor` in world.lisp): one that
  would be is widened to a pixel and, by a hash of its own, left out in
  proportion, so a far stand of snags or birch keeps its bark's share of
  the picture in steady lines rather than flickering slivers. The
  ground and grass read them from a third sheet (texture slot 11):
  fireweed wine-red with white seed, char on a young burn, cropped
  pasture. The log line `moppe: disturbance:` counts the fires and
  pastures; in the default world the youngest fire, ten years old, is
  at about (2760, 1925), and a living sanctuary's pasture lies some 1.3 km
  north of the trailhead.
- West of the garage, limestone breaks through strips of green and
  straw-coloured turf. On the granite southwest of it, look for larger
  glacial blocks and low outcrops with a common fracture running across
  the faces. Ride between them or take the track over the crest.
  `tools/rock-ridges.shots` visits both hills, from the track down to
  the lichen on the rock. Its header gives the recording command.
  `terrain::RockShelves` shapes the ground the wheels and the camera
  share. The steps follow the exposed stone, preserve the mean height
  of each survey cell and meet neighbouring tiles at their pinned edges.
  Wet ground, the home site and the tread stay clear of new steps.
- Follow a block as you ride towards it. Its edges gain detail with
  their size on screen. New vertices start on the existing edges,
  carrying the stone's normals and any snow with them. On the way out,
  the smaller stones settle first and the largest hold the skyline
  for about a kilometre. The terrain grids share the same shading and
  carry the snow relief down to the coarser triangle surface.
  [Six moving views](../tools/stone-lod.shots) cross these boundaries
  in both directions. The last two use a long lens to reveal seams
  in the wind marks on snow.
- Boulders (`moppe/game/boulders.cc`, the `boulders` program)
  follow the terrain. Look for talus, scree, shore cobbles, upland
  erratics and occasional glacial blocks in the thin soil on a wooded
  knoll. A local mineral field runs through the cleaved faces. Look up
  close for patches of lichen, moss cushions and dark wet collars. The
  bigger stones have colliders. Within 32 m the `scree` compute pass
  also settles small fragments on the drawn terrain triangles. These
  ride under the wheels and occupy a fixed 192 KiB per scene.
  In the first few metres, the same mixture of quartz and mica
  catches the light on the scoured bedrock below them. Wet banks
  resolve into loose pebbles and silt, with sand at the coast.
  Running water lays its own
  (`game/river_stones.*`) by what its spate can move, a Shields
  competence of depth times grade: keystone steps and boulders in steep
  headwaters, cobbles on riffles and on bars inside bends and below
  confluences, nothing where it is slow, the odd great rock; the same
  competence makes the bed and the bars beside it (`read_river_bed`, in
  the ground's deposition and shore lanes) sand or cobbles. Where a
  stream is shallow and narrow a row of solid stepping stones crosses
  it, some 80 in the default world (the log names the nearest); the
  walker steps across dry, and wading -- slower the deeper, pushed by
  the current -- and riding through rivers are held back
  (`water_surface_at` in walker.hh).
- The ground (`ground-surface` in world/terrain.lisp) is surfaced
  from the world's fields: turf, heath and stony fell above it, forest
  litter, soil, cobbles, sand along the water and silt on its bed, bedded
  rock, the trail, and snow on the highest level ground. There the powder
  settles into wind-shaped drifts and rounds off the crowns of boulders,
  leaving their cleaved sides exposed. Look along the drifts towards a
  low sun. Light soaks through the crests, the hollows turn blue and
  single crystals flash as you pass. On the high fells loose snow streams
  over the crust in ribbons. Neither the snow nor its tracks rewrite the
  generated land.
  At walking height look for individual birch leaves and straw on the
  moss, dark earth under its lip, chalky lichen in granite fissures and
  pale ash flecked with charcoal after fire. The [material atlas](nhal.md)
  follows these transitions out into the hills. For a walking view use
  `MOPPE_WALK_CAMERA=eyes tools/record /tmp/ground.mp4 gait`.
  [A 34-second route](../tools/landscape.shots) covers the forest floor,
  a granite slab, a burn scar, a limestone ridge, flowering heath and the
  flight from one crown out over the forest on the default 80 km map.
  The [field route](../tools/field.shots) follows the
  [landscape references](landscapes/README.md) on seed 129, from grass
  and willow to the wet margins, a forest track and the cloud layer.
  Each file gives its recording command. Repeat with a render scale
  of 0.35 to expose popping, shimmer and changes of colour with distance.
- Multiplayer (`moppe/game/companion.hh`, `moppe/game/companion_transport.*`,
  `moppe/game/companion_link.*`): up to eight players (one local + up to seven
  companions) share one world. `--multiplayer` (`MOPPE_MULTIPLAYER=1`)
  discovers players on the local network over UDP port 27960;
  `--join <host[:port]>` connects directly (with `"MOPP"` peer introductions
  forming a direct mesh among three or more players); and
  `--join ws[s]://host/room/<name>` or `--join room:<name>` (expanded via
  `MOPPE_RELAY_URL`, default `ws://127.0.0.1:27960`) relays over WebSocket for
  internet and browser play (`bun run tools/relay.ts` runs a lightweight
  reference relay). In play, `J` opens the multiplayer menu to toggle LAN,
  create or join a relay room, paste an address, inspect connected players and
  world mismatches, or disconnect. Use the pointer or Up/Down to select
  a friend. On foot, click or press Enter to meet them, or use `F` on
  a free passenger seat to ride along. `Tab` pins their current position
  on the map. A controller can open Multiplayer with Menu then X,
  choose with the stick or D-pad, meet with A, ride with Y, pin with X
  and leave with B. The selected friend stays selected as the roster changes.
  Keep the room open across outings. The Little Country, The Last Cable Car,
  The Summer Toboggan Run, Last Leaves, Sun Clocks and Two Echoes use this same link.
  New outings should publish their state through `CompanionSnapshot` in
  `Companionship::follow`, consume compatible peers from `snapshots()` and
  leave connection, room selection and disconnect to the game-wide menu.
  On Mac, press Command+X in play to see a friend's live camera.
  Repeat to cycle through friends and back home. Escape returns immediately.
  With no available camera the shortcut opens Multiplayer.
  Players share camera pose and zoom, never screen pixels or menus.
  Your own character stays in the world while you watch.
  Desktop voice chat is enabled by Starter's Voice chat switch
  (`MOPPE_VOICE=1`). Join with J, then hold **F5** or, on Mac,
  **Option+Command** to talk
  and release to mute. On the first Mac permission prompt, allow microphone
  access and press again. Use headphones. Everyone in the relay room can
  receive the audio, including players in different worlds. Use a private
  room with trusted friends. LAN and plain WebSocket audio is unencrypted.
  Desktop listeners need voice enabled too. No audio is saved by Moppe.
  Each player simulates their own body and fleet and sends compact delta-masked snapshots thirty times a
  second (wire version 43, keeping packets under 1,200 B), while peers render
  each other a moment behind (`CompanionTrack`, ~60 ms on a steady link) across
  torus seams — including hikers, the whole fleet, tractor trailers, helicopter
  slings, fishing rods, hauling ropes, campfires, frying pans (with fish and
  eggs), snow tracks, skate strokes, ice spray, boat wakes and collisions, plus
  riding along in any peer's two-seat machine or sharing the eight front seats
  of the bus. Friends can see you pick mushrooms, eat and sit down.
  Drivers keep their bay when someone joins. A parked vehicle that needs
  to move changes bays without driving through other cars. Two passengers
  reaching for the same seat agree on one rider by player ID. On the bus
  the other rider slides over to a free seat. Matching jackets get distinct
  colors for this session without changing saved outfits.
  Picked mushrooms, beacons, the day clock,
  and the bus timetable are synchronized. The avatar takes four bytes
  in a customization update. The walking pose spends one byte on each
  neckerchief angle and one on the strap adjustment. Peers interpolate
  stride, velocity, airborne time and gear motion, then pose the same
  rig against the local ground. Use matching game builds and worlds
  (without `--seed`, multiplayer pins seed 123); mismatched seeds, resolutions,
  or extents are explained on the HUD and in the `J` menu. Two or more games on
  one machine find each other too (subsequent launches take any free UDP port).
- The weather changes (`moppe/game/weather.*`): spells of clear, fair,
  overcast, valley mist, drizzle, rain, and thunderstorm follow one
  another from the seed and the hour (`WeatherTimeline`, a few hours
  each, two-hour changes), so two players sharing a clock share it.
  Rain comes only out of an overcast (wet some 8% of the time), mist
  mostly at dawn, thunder mostly by night, lightning flashing the haze
  and the ground (`lightning_flash`). Summer holds clear skies and
  winter brings snow flurries. In spring and autumn the first morning
  is fair, then the weather changes. Outside winter, clear nights leave
  dew and a layer of dawn mist, thicker after rain. The rising sun clears
  the valleys first, then dries the ground. The state is `GameLogicState::m_weather`
  and the log says `moppe: weather: rain from 15.1 h`.
  `MOPPE_WEATHER=clear|fair|overcast|mist|drizzle|rain|storm` holds one
  kind. A held sun keeps the drifting sky. The NHAL renderer draws the
  mist and rain, from a drizzle at 1 up to a downpour at 2.5. As the
  camera climbs, drops give way to snow near the alpine freeze line.
  Flakes drift in the wind, blaze when you look towards the sun and
  flash as they turn. This is a visual effect and does not change snow
  depth or traction. Try
  `MOPPE_WEATHER=storm tools/record /tmp/flurry.mp4 skate` or
  `MOPPE_WEATHER=rain tools/record /tmp/powder.mp4 ski`.
- Cumulus grows in a layer from 1.35 to 3.35 km. Weather, lobes and
  shadows travel together. The sky's depth test skips hidden pixels
  on the ground. In flight, a second pass marches the same volume over
  land and water up to the nearest visible surface. Precipitation thins
  from 2.25 km and stops at 3.10 km. Try a shot list over one place at
  400, 1800, 2500 and 4000 metres with a downward pitch of 20 degrees
  and `MOPPE_WEATHER=fair` or `storm`.
- Cloud shadows: the sky's cumulus deck shades the land, the trees, the
  grass, the water, and everything else the sun lights, and the shade
  drifts with the clouds. Each frame a compute pass (`cloud-shadow` in
  `shaders/core/sky.lisp`) marches the sky's own
  coarse cloud density along the sun from a 256x256 grid spanning 32 km
  on the cloud base; `CLOUD-LIT` in `shaders/core/shared.lisp` follows
  the sun up from a lit place to read it, inside every `SUN-LIT`. It
  fades out as the sun sets and toward an overcast, whose sun is
  already dimmed. `MOPPE_CLOUD_SHADOWS=0` turns it off for comparison;
  a still from above in fair weather shows it best (`MOPPE_WEATHER=fair`,
  a shot list with an eye some 500 m over the land).
- Fire truck and forest fires (`moppe/game/fire_truck_render.*`,
  `models/fire_truck.blend` from `tools/figure/fire_truck.py`,
  `moppe/game/wildfire.*`, `moppe/game/water_cannon.*`): a 5.6-tonne 4x4
  Nordic forestry tender (`Machine::fire_truck`, `mov::fire_truck_rig`) parks
  near the trailhead with a sculpted rounded cab, chrome grille and bullbar,
  boarding steps, wheel arches over treaded off-road tyres, three corrugated
  roll-up side lockers per flank, a rear pump panel with gauges, valve levers,
  brass Storz couplings, and booster hose reel, extension and rear access
  ladders, suction hoses, articulated roof water monitor, and cross-diagonal
  blue LED roof strobes (`R` toggles lights). Active wildfires (`WildfireSystem`) anchor to real
  forest stands (`TrunkField`), burning with charred soot rings, glowing coal
  beds, multi-tiered licking flames, spiraling embers, towering convective
  smoke columns, and flickering orange firelight, and spread downwind to dry
  neighboring trees while marked on the map and compass. Ordinary play
  starts with at most one fire in the woods beyond the trailhead. Up to
  four trees catch at first. The fire can spread to one more tree every
  12 seconds, up to 12 trees in all, including those already put out.
  Once the last flame goes out, at least one full day passes before
  another fire can start. Skipping time never stacks up fires.
  - Where possible the first outbreak is within range of a road the
    truck can reach from its bay. In the fire truck, press `M`, click
    the flame on the chart or atlas and choose **Drive to fire**. The
    preview gives the drive and the remaining distance from the road.
    The driver pulls out of the bay and stops on the road. Look toward
    the fire with a right drag. Hold `E` (or controller `A`) to spray.
    At low speed the monitor corrects its aim for a burning tree close
    to your line of sight. The pump and lights leave the brake on.
  - Ballistic water packets arc with gravity, air drag, and wind
    drift, breaking into foaming spray, glistening droplets and white
    steam on impact to extinguish burning trees. `MOPPE_DEMO=fire_truck`
    brings the truck to a clear stretch of road and starts a fire on
    the verge. Use `fire_hose` for the handheld nozzle and `pogo_hose`
    to see it used in a jump. These three demos choose a road by
    default. `MOPPE_DEMO_ROAD=off` retains the parked position, and
    a numeric mark picks a point on the bus route.
  - `MOPPE_DEMO=heli_water` starts a loaded helicopter above an outbreak.
    Its water reaches the crowns before falling through to the ground.
    `MOPPE_DEMO=heli_scoop` collects water at the lake instead. For
    example, run `MOPPE_DEMO=heli_water tools/record /tmp/drop.mp4 play
    --seconds 3 --sheet`.
- The yellow school bus (`tools/figure/school_bus.py`) parks near a hamlet,
  at a roadside pull-out or outside the trailhead. Pick **School Bus** on
  the **Work** wheel or press `F` beside it. It shares the work trucks'
  chassis, passenger seat and lights. `tools/record OUT.mp4 school_bus`
  films the autopilot driving it.
- The orange crane truck (`moppe/game/crane_truck.cc`,
  `tools/figure/crane_truck.py`) stands at the forest landing and is on the
  **Work** wheel. It lifts parked vehicles of up to 4000 kg. Stop on level
  ground and press `E` to put out the outriggers and raise the boom. The
  truck then stays put while the driving controls work the crane: `A`/`D`
  turn it, `W`/`S` move the hook out and in, and `Space`/`E` raise and lower
  it. Press `F` to hook the vehicle under the hook or let it go, and `R` to
  reset the crane. It lowers and releases any load before folding.
  Once the hook is empty, press `R` again to finish folding immediately.
  When packed, `R` toggles the lights. `MOPPE_DEMO=crane-start` puts you
  at the controls with a jeep behind the truck. Leaving the
  truck lets go of the load. `tools/record OUT.mp4 crane` films it lifting
  the jeep from behind the truck to the front (`MOPPE_DEMO=crane`), and
  `crane_truck` just drives it.
- Garbage truck and timber truck (`moppe/game/work_trucks_render.cc`,
  `tools/figure/garbage_truck.py` and `tools/figure/timber_truck.py`, both
  on the lofted forward-control lorry of `tools/figure/lorry.py`, riding
  `mov::fire_truck_rig`): a white Volvo cab before a green compactor body
  lettered RENHÅLLNING, whose bin lifter tips a wheelie bin over the hopper
  while `E` is held, and a blue Scania with a cab guard, red-staked bunks,
  and a knuckle-boom crane. The timber truck starts empty. Back up to the
  forest machine and hold `E` to take logs from its grapple and rack. The
  crane also picks up dropped logs and fallen trees, up to ten logs total.
  Both trucks have amber beacons (`R`).
  `MOPPE_DEMO=garbage_truck` and `MOPPE_DEMO=timber_truck` start at the
  wheel.
- Play **Games** on a radar-house computer (`5` or `games` in the shell)
  or tap **Games** at the top of the phone (`Tab` when no dispatch is
  pending). Use the chevrons to page through four sets of games, or
  `Q`/`E` to cycle through all ten. Click tiles or move with the arrows
  and play with `Enter` or `Space`. `R` starts a new round. Each device keeps
  its own boards. Tap **Chat** to return to your draft. Snake remains on the
  computer's `4` tab. For screenshots, combine `MOPPE_PHONE=games` or
  `MOPPE_TERMINAL=games` with a title such as `MOPPE_ARCADE=Ice`.
  - **Glow** puts a firefly in a maze with two spiders. Use the arrows
    or tap in the direction you want to go. Collect every spark to win.
    Mint pickups freeze both spiders briefly.
  - **Grove** is a miniature island sandbox. Choose a corner tool (`B`
    cycles). Build cycles through trees, mountains, ponds, houses and grass.
    Raise and Lower change the ground beneath them. Clear resets a tile.
  - **Dig** hides four gems. Each number counts gems in the eight surrounding
    blocks. Find them all in 16 digs.
  - **Span** links two towers. Tap water to lay a plank or tap a plank to
    pick it up. You have four. Only shared edges connect.
  - **Ice** slides the red-hatted explorer to the next obstacle. Gather all
    five crystals. **Push** moves one step at a time. Push both crates onto
    the gold pads. In either game, tap the diagonal buttons or use the arrow
    keys. Undo (`Backspace`) retraces up to 100 moves.
  - **Flow** rotates canal tiles to connect the spring to the tree.
  - **Lights** flips a tile and its four neighbours. Turn them all off.
    **Pairs** hides eight pairs of letters. **Three** pits your X against
    the computer's O.
- **Trail goals**. Press `C`, then click **Goals** or press the right
  arrow in chat. Earn **First Spark** by lighting your campfire,
  **Sweet Dreams** by falling asleep in a hammock, shelter or bed,
  **Sky Rider** by holding boost in the air for five seconds on the
  Motocross, **Ice Dancer** by skating, **Reel Deal** by keeping a fish,
  and **Moon Boots** by walking on the Moon. `Tab` returns to chat.
  Badges carry across worlds in the local cache (`trail-goals.txt`).
  Scripted walks, demos and planned recordings have their own temporary
  badges so making a film leaves the player's progress alone.
- In-game smartphone (`moppe/game/phone.*`, `moppe/game/walker_render.cc`,
  `moppe/game/companion_wire.cc`): press `C` during play (shown beside `[M] Map`
  at the minimap) to pull out your smartphone and chat with your friend.
  On foot, choose **Taxi** (`/taxi`) and pick a stop for fast travel.
  **Esc** cancels before arrival. Open **My city** (`/city`) to preview
  maples, window gardens and blue lamps. Use arrows and **Enter** to buy
  for 1, 2 or 3 market coins. Each purchase lasts for this session and
  toggles freely. The phone shows 100 game coins as $1.00.
  Tap **Camera** or press the left arrow in chat. On foot, use **Space**
  to switch between the view ahead and a selfie. Tap the shutter or press
  **Enter** for a clean PNG in `screenshots/run-*/`. **Esc** returns to
  your draft without sending a message. When
  connected to multiplayer friends (`J`), messages travel live over
  `CompanionLink` (`chat_seq`/`chat_text` in `CompanionSnapshot`) and arrive as
  frosted top-right notification banners with unread counts when tucked away.
  In solo play, you chat with your context-aware trail buddy **Freja**, who
  reacts to your vehicle (including the NASA Space Shuttle & LC-39A), altitude,
  speed, weather, wildfires, basket/creel, and nearest named place. Supports
  free UTF-8 typing (`Enter` to send, `Esc` to put away, mouse wheel or
  `Up`/`Down` to scroll), one-click context-aware quick-reply chips, live
  `Pin` location sharing, and a 3D handheld smartphone in the hiker's right
  hand (`MOPPE_DEMO=phone`, `MOPPE_PHONE=open|chat|games|toast`).

  For OpenAI replies on Linux or Mac, run `./build/moppe-login` on the
  machine you play on. Approve ChatGPT plan usage in the browser. Start
  `MOPPE_FREJA=chatgpt ./build/moppe` (on Mac substitute
  `./build/moppe.app/Contents/MacOS/moppe`). Eligible accounts use their
  plan allowance or available credits. NXT refreshes the credential in
  `~/.config/moppe/chatgpt/session.json`. Re-run login if access expires.
  Disconnect Moppe in ChatGPT Settings to revoke access.

  Set `MOPPE_FREJA_MODEL` to override `gpt-6.1-terra`. Only
  `MOPPE_FREJA=api` (HTTP) or `MOPPE_FREJA=api-ws` (WebSocket) uses
  `OPENAI_API_KEY` and separate API billing. Linux `nix develop` includes
  the build dependencies. Other desktop builds need OpenSSL 3, Boost,
  zlib, jwt-cpp and nlohmann/json at configure time for online support.
  Try naming your ride, hopping out, then asking what you called it. You can
  put the phone away and keep playing while you wait.

  Each solo send, including a pin, shares up to eight recent turns with
  OpenAI, including in-game places, waypoint, conditions, inventory, badges
  and recent events such as changing vehicles or losing a fish. Multiplayer
  chat stays out. Freja can text, not act in the world. A new world or restart
  clears her memory. Starting normally keeps replies offline. Missing login,
  model errors and a 15-second timeout fall back to `[Offline]` texts.
