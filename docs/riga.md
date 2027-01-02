# Fukušima and Kalna garden

Both places belong to the normal map. From the wheel (the key labelled
§ or backtick), press **J** for the sauna or **G** for the garden.
On a controller, change groups to **Places** to see the pins. Press
**Q** or gamepad **X** for **Keep ride** to take a vehicle with you.
On the map, look for the pair of notes and the seedling. From the small
corner map, press **M** to expand, **Enter** to open the atlas and
**Enter** again to search. Type **Kalna** or **Fukushima**, then press
**Tab** for a waypoint or **Enter** for a preview. When the land allows,
both drives join public roads. Take the bike and choose **Ride**.
The garden stop is beside the gate, leaving the walk to the well open.
At Fukušima leave the bike where the drive narrows, then walk to the
sauna. Its fingerpost points past the DJ bus and fire pit to the treehouse.
See [Features](features.md) for controls and the optional Riga sun.

## Arrive on foot

Run this from the checkout after building. On Linux use `build/moppe`.
Change `fukusima` to `kalna` for the garden. To check a crossing, use
`treehouse` at the foot of the stairs or `gangway` facing the raft. Hold
`W` to walk straight ahead.

```sh
MOPPE_OPENING=none MOPPE_CUSTOMIZER=off MOPPE_POINT=1 \
MOPPE_WALK=fukusima MOPPE_WALK_START_ONLY=1 \
build/moppe.app/Contents/MacOS/moppe --seed 123 --world-size 80
```

A visit runs in the current world. Both sites stay in place as you move
between them, and the stove, music, hearth and crops keep their session
state. Each has a guest hammock. Your portable camp remains separate.

## Play in the garden

In the command above, use `MOPPE_WALK=kalna-yard` to start at the blue
freight container. Use `MOPPE_WALK=kalna-sand` for the sandbox close-up.
You can also reach both from the garden gate.

- Friends in the same world share both tomato beds. Press **E** to water
  a dry bed, or spray the soil with the hose. Rain counts too. One player
  can nap in the hammock while the other watches the tomatoes ripen.
  Press **E** to pick and eat a ripe tomato. The next crop needs water.
- Click the sand in front of the red playhouse. Grab the orange spoon
  by its bowl or handle and drag it through the sand. Keep the left
  button down. The spoon lifts when full or after a short pause.
  Move the pointer over the blue bucket and release when a mint green
  ring appears. Release over the sand instead to build a mound.
  Drag the bucket to carry it. Hold the right mouse button to tip
  either tool and scroll to raise or lower it. Choose **Leave**,
  press **Esc** or walk away. The shape of the sand and the bucket
  contents stay as you left them.
- Click a container door or use **E** by the latch. Both doors swing
  outward. Walk to the wheelbarrow handles and press **E** to lift.
  The first time, let go of the controls to back it out of the doorway.
  Roll with **W** and **S**, steer with **A** and **D**, and press **E**
  to park. Walk back to the handles to pick it up again.
- Open the greenhouse at its narrow end and walk between the two beds.
  The view opens from above when you enter. Close the door from either
  side. The little door beside the container works too.
- Climb the short steps by the playhouse and approach the top of the
  slide. Press **E** to ride down. Sit on either side of the picnic
  table, either red chair or one of the garden benches. Use **E** to
  stand again.

The garden keeps doors and parked tools locally for this session.
At the sandbox, join the same room with **J** and press **F** by the
digger. One player digs and tips with **Space**. The other moves the
blue pail under the scoop and turns each catch into a tower with
**Space**. Alone, press **R** after digging to fill the pail and again
to build. **Tab** passes the seat to a friend or switches to hand tools
alone. The holes, piles and towers stay when you leave.

**The Little Country**
has its own shared course. Enter under the red pennant to the left of
the playhouse steps with **E**. Two people can share a keyboard: one
rides with the arrows, the other swings the digger with **A** and **D**
and works the bucket with **Space**. For separate views, connect with
**J** before entering. Up to three riders can join the operator. Pass
the seat with **Tab**. **Esc** takes you back to the playhouse without
disturbing the spoon and bucket.

```sh
tools/record yard.mp4 kalna-yard --audio -- --seed 123 --world-size 80
tools/record sand.mp4 kalna-sand --audio -- --seed 123 --world-size 80
tools/record country.mp4 little-country --audio
```

## Run the water

The gate has a round iron cover just inside the fence. Click it or walk
over and press **E** to lift it. Press **E** again to turn the blue main
valve. **R** lowers the cover. The valve stays where you left it.

1. Open the freight container and take the striped green coil on the
   wall just inside. Stand beside the coil and press **E**, or click it.
2. Walk to the tap between the two tomato beds or the one below the
   tank by the playhouse. Press **E** at the brass fitting to connect
   the 25 m hose, then **F** to open the tap.
3. Click to walk. Hold the left mouse button to spray and drag across
   the garden. From mouse look, aim with the view. You can also hold
   **E** to spray straight ahead. Aim at the soil around the tomato
   stems. Water has to land there to start the next crop.
4. **T** sets the nozzle down, still connected. Click it or press **E**
   nearby to pick it up. To move the hose to the other post, bring the
   nozzle back to the fitting, close the tap with **F** and press **R**
   to disconnect and coil it. A tap left open keeps running. Return
   the coil to the hooks with **E**.

The outdoor kitchen has its own tap above the dark green wash tub.
Press **E** there to start or stop filling. Once there's a little water
in the tub, use **R** to wash the plate. **T** opens or plugs the drain.
All three taps depend on the street valve. The tub, wet soil and hose
belong to this play session.

Use `MOPPE_WALK=kalna-water` with `MOPPE_WALK_START_ONLY=1` to arrive at
the street valve. For a shorter control test, `MOPPE_WALK=kalna-hose`
starts at the front tap with the main already on and the coil in hand.

```sh
MOPPE_AVATAR=gardener tools/record water.mp4 kalna-water --audio -- \
  --seed 123 --world-size 80
```

## Placing the buildings

The layout studies supplied local measurements. In the game +X is east
and −Z is north. Bearings run clockwise from north. Kalna's garden opens
through its southern gate at 180.12°. The bathhouse looks across the water
at a preferred 282.36°. These are the directions the **sites** face. A
walker arriving on the street looks the other way, into the garden.

- `riga_sites.cc` surveys river reaches, first at the surveyed heading,
  then at other westerly headings. Lake shores come next. On dry land the
  bathhouse can appear without a jetty. Kalna tries road verges and then
  clear ground while keeping its bearing. Unbuildable worlds can omit
  either place. The planner checks existing settlements and transport
  corridors before reserving clearings and grading local pads.
- Each assembly has its own metre-space frame. The fire, bar, wall and
  lookout can follow a bend. The stair and ramp meet the local bank and
  water height. A one-time sample of the same fine terrain used by the
  walker gives the small props their final heights without moving the
  active streaming window. Fence panels and the fallen maple follow the
  terrain across their full lengths.
- `riga_walk.cc` makes solid obstacles and raised floors. Pointer routes
  enter through the thresholds of the two sauna rooms, the foot of the
  treehouse stairs or the bank above the raft. `riga_play.cc` checks
  available actions again on arrival. Hand poses, steam, fire and the DJ
  set use the same positions as interaction and sound.
- The garden has an oak toward the street, maples supporting the yellow
  hammock, a fallen maple, birches, two plum trees and volunteer trees.
  The game's broadleaf canopy stands in for several species. Positions
  and heights are approximate. This is a playable interpretation on
  generated land, unsuitable for taking construction measurements.

## Record the two places

The launch log includes the world and site frames. Make shots from the
log of the same seed, size, terrain resolution, profile and backend. The
tour cuts between the sites. It skips any missing locations and prints
the resulting duration. Use `--stills build/poses` to save a locked
camera per shot, or `--site kalna` for just the garden.

```sh
tools/record build/sauna.mp4 fukusima-play --audio -- \
  --seed 123 --world-size 80 --terrain-resolution 4096 2>build/visit.log
tools/record build/garden.mp4 kalna-play --audio -- \
  --seed 123 --world-size 80 --terrain-resolution 4096
tools/riga-tour build/visit.log -o build/tour.shots
MOPPE_OPENING="$PWD/build/tour.shots" MOPPE_HUD=none MOPPE_DAY=0 \
MOPPE_RIGA_DATE=2026-06-21 MOPPE_WEATHER=clear \
tools/record build/tour.mp4 opening --clock 16.3 --seconds 40 -- \
  --seed 123 --world-size 80 --terrain-resolution 4096
```

## Edit the kit

`models/riga.blend` holds the independent assemblies with three detail
levels each. Preserve each part's origin and check its matching walk
surfaces and interaction points when changing the shape. Use the project's
Blender build to supply pyarrow and moppe_export. The exporter writes
the mesh header and three packed Arrow tables under `data/models/riga`.

```sh
nix run .#blender -- -b models/riga.blend -P tools/figure/riga.py -- --check
nix run .#blender -- -b models/riga.blend -P tools/figure/export_model.py -- riga_model
clang-format -i moppe/shared/riga_model.hh
```

### The Little Country

Kalna uses `models/k5_house.blend` and `models/k5_wood.blend` for the
playhouse and sandbox rim in the garden. The rim sits in `sand::frame`,
turned ten degrees from the site. The gate at the playhouse is four times
the one at the starting line. The castle's front comes off to show the
rider inside. Keep the back half, including the tunnel roof, in place.

Edit the named assemblies in Blender. Re-export only the kit you changed:

```sh
kit=k5_castle
nix run .#blender -- -b models/$kit.blend -P tools/figure/export_model.py -- ${kit}_model
clang-format -i moppe/game/${kit}_model.hh
```

`tools/figure/k5_*.py` build the original meshes. Regenerating a Blender
file discards hand edits. The sand and digger generators also make the
source maps in `models/k5_sand/` and `models/k5_digger/`. After changing
those, run `uv run --with pillow --with numpy python tools/figure/k5_atlas.py`
to pack the two game textures. The dry tile wraps the pit and castle.
The wet tile's two ruts run along the path, one repeat every 188 mm.
Use `tools/record ride.mp4 little-country --seconds 22 --audio --sheet`
to check the opening, bridge, tunnel cutaway and swinging lift.

## Where Hola Sauna stands

Hola chooses a common first. It stands where the plunge pools would
have gone and looks along 36 bearings, out to 4 km or a third of the
map. It counts the open water it can see, how high the hills rise
beyond 500 m and whether a bank closes in nearby. The gate side counts
half because the lodge fills it. A quarter of the view in water already
makes a lake setting. Water with hills scores more than either alone.
Grading and the distance from the spawn still count against a lot.

The finest outlook with room to park wins. Without a road, the search
crosses the map in eight headings and refines the six best places. Hola
leaves a strip 72 m wide open from the gate to 120 m beyond the centre.
The survey checks for dry ground between the common and each alternative
within 320 m. It does not clear a path through the common.

Roadside gardens still need a working driveway. Elsewhere the survey
looks for deep water to orient the baths. It favours a stand behind the
lodge, but counts canopy under each foundation against it. As in
`tools/site-repair`, only a former opening with no recent fire or active
grazing earns a reuse credit. Each trial turns about the gate, fits the
three rooms separately and traces a possible pier. Only the winner can
clear trees or grade ground. If no trial fits, Hola stays off the map.

On seed 123 at 10 km the CPU reference land keeps the peninsula at
7092 5004 open and puts the baths at 7032 4925. Look for `Hola common`
and `Hola Sauna` in the launch log. Compare `tools/record OUT.mp4
hola-common` with `MOPPE_HOLA=terraces` (same kit on the peninsula) or
`MOPPE_HOLA=original` (one level garden).

## Edit Hola Sauna

`models/hola.blend` is the editable source for the [Hola prototype](https://holasauna.com).
The full site sits at the origin. The simpler `Horizon` copy sits 60 m
to the right for comparison. Edit both silhouettes. The exporter measures
each mesh from its parent empty, so the offset never reaches the game.

Keep each `canopy` separate from its numbered `yurt` so the indoor camera
can lift one roof. The doors face local −Y in Blender. Keep the thresholds,
hearth centres and pool steps aligned with `moppe/shared/hola.hh` and
`RigaWalkways`. Check the approach and pouring distance with the walk below.

```sh
nix run .#blender -- -b models/hola.blend -P tools/figure/export_model.py -- hola_model
clang-format -i moppe/game/hola_model.hh
cmake --build build --target moppe
tools/record build/hola.mp4 hola
```

## Reference credits

The original site studies used the following survey sources under
[Creative Commons Attribution 4.0](https://creativecommons.org/licenses/by/4.0/),
accessed 18 December 2026.

- Rīgas valstspilsētas pašvaldība, GEO Rīga
  [2022 LiDAR, reality model and orthophotos](https://georiga.eu/atvertie-dati/lidar-punktu-makonis/)
  and [building footprints](https://georiga.eu/atvertie-dati/buves-rigas-valstspilsetas-administrativaja-teritorija/).
- Valsts zemes dienests,
  [open cadastral spatial data](https://data.gov.lv/dati/dataset/kadastra-informacijas-sistemas-atverti-telpiskie-dati).

The studies aligned and interpreted the surveys, sketches and photographs.
The game meshes simplify the outlines, use local origins, and adapt their
heights and placement to generated terrain. The painted panels and bus art
were drawn for the game. The kit contains no source photos or survey tiles.
