# Materials and models

**Buildings and structures come first.** A red gable should draw the eye
across the valley. At the door, there should be a sill, joints and a reason
for wear where hands and boots touch. Check both against the
[lake study and Chapel frames](../direction/index.html).

## First structure and vehicle upgrades

These changes have local or studio checks. The bike and bus have matched
Chapel views. The last column records what the next pass must check.

| Source | Change | Remaining check |
|---|---|---|
| [Farm](../../tools/figure/farm.py) | Shuttered windows with divided panes even at distance, barn vent, mill door, floor grain and splash wear. | Winter roof and ruin transitions. |
| [Market](../../moppe/game/market_render.cc) | Sunburst gables and continuous ribs around the arcade bends. | Check fine spokes and repeating shadows at riding speed. |
| [City](../../tools/figure/city.py) | Recessed stonework, fanlights, display glass and fitted canvas. | Check awnings, distant walls and the very angular street trees. |
| [Programming House](../../moppe/game/trailhead_base_render.cc) | Recessed glazing, shaded soffits, zinc coping and radar feet. | Look through the windows and check the open balcony. |
| [Piers](../../moppe/game/brygga_render.cc) | Wet piles, fittings, contact shade and a simplified distant deck. | Boat approach, waterline and change of detail. |
| [Repair bay](../../moppe/game/boatyard_render.cc) | Bolted red gable truss, braced bench, vise and tool rack. Lake 14252 fixture: 17,936 → 19,916 triangles, four material runs, 23 collision boxes unchanged. | Check tool highlights from the water and at the bench on Chapel. No separate distant mesh. |
| [Sauna](../../tools/figure/bastu.py) | Pegged porch braces, red fascia, door fittings and lined eaves. | Check fine highlights at the threshold in daylight. |
| [Cable stations](../../moppe/game/cable_station_model.hh) | Staggered masonry, curved larch and brass trim at both stops. | Inspect the change of detail on arrival. |
| [Wayside](../../tools/figure/wayside.py) | Split rails and lashings, shelter joinery and firewood. | Check rails from a moving bike. |
| [Fingerposts](../../moppe/game/fingerposts.cc) | Shod pine, bolted irons and bevelled arrows. Both sides of the six-way fork keep their names and distances. | Check bolt shimmer and GPU cost on Chapel. |
| [Trail entry](../../tools/figure/trail_entry.py) | Timber braces, shingles, steel straps and looped cycle stands. Gateways follow connected paths. | Check post bases through grass and the approach on Chapel. |
| [Bridges](../../moppe/game/bridge_render.cc) | Fitted rails, crossbeams and flanged lift towers. | Watch the deck and cables at riding speed. |
| [Bike](../../tools/figure/bike.py) | Chapel confirms a distinct round tail lamp and visible rack rails. Distant wheels stay centred on the axles. | Check lens detail, metal reflections, enamel and tread in daylight without boost. |
| [Bus](../../tools/figure/bus.py) | Chapel confirmed seat and lining finish, strapped roof case and rear route badge. | Check door seals and distant glass on Chapel. The chase camera misses the doorway. |
| [Bus shelter](../../tools/figure/bus_shelter.py) | Braced openings, folded roof, slatted bench and larger timetable. Darker 164 mm lettering fits both Björkmon and Örnforsen vägskäl. | Check names in motion. The queued Chapel comparison predates the lettering change. |

The 80 km CPU world (seed 123, 4096 samples, cache 61014) keeps all 20
kiosks. Only Ulvleden and Aspspåret have room for an arch on a connected
footpath. The renderer and collision posts use the same crossing after
grading. Check the `trail arch` log lines after routes change.

In the [earlier survey](https://ampcode.com/threads/T-01a2d6e4-d810-70a1-9d94-b1bb975bed07)
(cache 60014), none of eight fixed offsets crossed a trail. The same fit
found Lugnspåret and Fagerleden there. The other six sites lacked a
connected footpath or clearance from the road.

The [fingerpost probe](https://ampcode.com/threads/T-01a2d6e4-d810-70a1-9d94-b1bb975bed07)
kept 392 sites, 1,816 boards and 48,672 glyphs. The warm all-map bake in
the test renderer rose from about 13 to 56 ms. The extra 23.1 MiB counts
unindexed geometry across all sites. The game builds signs by square and
indexes vertices before upload. Neither number measures frame time.

## Structure teams

| Family | What to inspect |
|---|---|
| [Farmhouses, barns and mill](https://ampcode.com/threads/T-01a2d6e4-a55f-7686-8ab0-5df38afecf6e) | Look across the yard, then under the eaves. Check winter roofs, tier changes and ruins. |
| [Programming House](https://ampcode.com/threads/T-01a2d6e4-ae62-74fc-b7d0-5ae485b1d051) | Garage approach, slate cladding, balcony, radar towers and cutaway interior. |
| [Sauna](https://ampcode.com/threads/T-01a2d6e4-bbc1-7416-943b-de9ffceb682f) | Porch, glazing, end grain and the threshold into the hot room. |
| [Bridges and lift towers](https://ampcode.com/threads/T-01a2d6e4-c4a7-7614-8a5b-7c1e0520910c) | Read the supports from below and check rail shimmer from the deck. |
| [Piers and boatyards](https://ampcode.com/threads/T-01a2d6e4-ce54-7348-a0e1-bccb6a05451a) | Wet line, pilings and fittings at the water and repair bench. |
| [Fences and shelters](https://ampcode.com/threads/T-01a2d6e4-d810-70a1-9d94-b1bb975bed07) | Grain follows rails; light through gaps stays steady on approach. |
| [Cable stations and towers](https://ampcode.com/threads/T-01a2d6e4-e633-7140-8107-62a49b477fb9) | Inspect platform joins, lattice and fasteners against snow during arrival. |
| [Shop fronts](https://ampcode.com/threads/T-01a2d6f4-3b37-7719-8841-8b36315a5669) | Compare the café and hotel at dawn and midmorning. |
| [Markets](https://ampcode.com/threads/T-01a2d6f4-4648-71e0-9c04-00e66d3ced00) | Check the sunburst gables on approach and the rib shadows under the vault. |

The [tunnel approaches](https://ampcode.com/threads/T-01a2d6f4-4edd-75e0-a593-6c6c8f4db0d9)
now have closed arch joints and fitted granite wings. Local road and rail
views still show the old pavement transition.

The [garage and depot](https://ampcode.com/threads/T-01a2d6e4-ae62-74fc-b7d0-5ae485b1d051)
now have a glazed overhead door, a folded weather hood, rear windows
and protected columns. Check the seals and glass from inside the truck.
The [railway platform](https://ampcode.com/threads/T-01a2d70d-c9e6-7402-8db2-7c2cc79c2bb8)
has granite paving, tactile edging and a suspended enamel sign with a
backlit clock. Local summer and winter views show the sign and boarding
line. Check the slab joints in motion and clock hands from the stairs.

## Parallel ride and renderer work

The [fire truck](https://ampcode.com/threads/T-01a2d6d3-f2c0-74f5-bc9d-6430a70ffe19)
now has folded aluminium shutters 38–43 mm inside the red body. The
[Yawl M5 comparison](https://ampcode.com/threads/T-01a2d792-be81-7074-a4f4-b42c4c93a542)
used the same FTLC base (`ddd29cf7`) and standing camera at 720p30.
The slats stayed distinct through moving shade with no visible popping
in 16 consecutive frames (1.50–2.00 s). The side view shows the driver
through the cab glass. The local Vulkan orbit showed slight edge stepping.
The truck draws 54,026 triangles up close and 22,890 at distance, versus
49,264 before. Check the switch near four pixels per slat and tyre contact
separately. The close views cut off the front wheels.

| Order | State | Owner / boundary | Test at play distance |
|---|---|---|---|
| 1 | In review | [Linear mesh data](https://ampcode.com/threads/T-01a2d6d4-0967-73de-8939-f69c29d27c33), upload and mip generation | Flat slope bytes now decode flat. Compare cloth in `materials`, bridge metal and sand. Protect colour tiles. |
| 2 | Rear silhouette checked | [Player bike](https://ampcode.com/threads/T-01a2d6d3-f2c0-74f5-bc9d-6430a70ffe19), bike export and rigid assemblies | Chapel `ride` at 0.167 s, 1080p30, engine `acd07a99`: the rider hides the tank and boost obscures tread. Check a side approach on current master for wear and moving spokes. |
| 3 | Keep current filter | [Road and shoulder](https://ampcode.com/threads/T-01a2d6d8-892b-7318-8749-9da5f6648d8d), world surface shaders | No road-only shimmer isolated. Chapel `pace` at 18 km/h in snow: 99th percentile one-frame brightness reversal 4/255 in lane, 6/255 at dashes. Repeat faster in clear daylight without boost. |
| 4 | Keep current bias | [Roadside vegetation](https://ampcode.com/threads/T-01a2d6d8-98fd-704a-86bb-352e2839bd0a), spruce filtering | [Lateral pass](surfaces.md#near-spruce-keeps-its-detail): removing the bias lost more contrast than temporal error. Repeat on Chapel and check the stand transition. |
| 5 | Chase verified | [Route bus](https://ampcode.com/threads/T-01a2d6d3-fe5d-77d3-8d47-b0dddbea7110), bus export and boarding meshes | Chapel `bus-ride` at 28825.2 40311.6, 720p frames 9, 26 and 100. Both runs predate the linear atlas fix. Boarding views are local Vulkan. |
| 6 | Open | Water and shore | `upstream`: separate moving reflection, submerged stones and shoreline foam at low sun. |
| 7 | Open | Animals and secondary fleet | Check coats in silhouette and choose the next frequently ridden machine from the register. |

Exposure estimates use default play, proximity, screen area, repeated
placement and duration, not telemetry. A = core or persistent close view,
B = recurring or local, C = occasional or low impact. Within a tier, fix
demonstrated errors before risks. The bus can proceed alongside the higher
ranked landscape work because it shares no authoring files. Coordinate with
[art direction](https://ampcode.com/threads/T-01a2d696-3cde-7726-8fad-a57f90c1ccdf)
on atmospheric changes and [FTLC](https://ampcode.com/threads/T-01a2d5c7-c895-720d-baa9-4dffa57c5b83)
on shader math and interfaces.

## Where to find an item

- [Blender models and disk textures](models.md): material paths, detail
  coverage, alternate meshes and what to inspect for each asset.
- [Procedural objects and UI](objects.md): C++ geometry, moving parts,
  surfaces added over exports, instruments and screen graphics.
- [World surfaces and shaders](surfaces.md): generated maps, terrain,
  vegetation, water, lighting, motion, post-processing and filtering.
- [Space tracker](https://ampcode.com/artifacts/materials-and-models-tracker-ae681a05-8ed4-4809-94fc-86fe8184a6ad): pictures, active work and results.

For the exact slot, assembly and material values, run from the repo root:

```sh
uv run --with pyarrow python docs/quality/inventory.py > build/paints.csv
```

The [inventory](inventory.py) joins source names, Arrow palettes, triangle
indices, vertex attributes and generated headers. Use `model` and `slot`
within a revision. Match assemblies and named paints across re-exports:
slot numbers can change. Empty names mean the export carries no stable
label. Triangle counts include alternate meshes, not just one frame.
`export_tag` is a request, not evidence that a draw bound that texture.

## When a change earns its place

1. Record the base revision, [Chapel](../gpu.md) recipe, lens, seed, time,
   weather, resolution, render scale and frame. Compare the same take with
   only the change applied. Use a second, closer view for material diagnosis.
   Check dawn and 10:30 with `--graphics-quality cinematic --render-scale 1`.
   Confirm `bounce lighting mesh` without fallback in the log before judging
   reflected light. Keep terrain-only comparisons labelled separately.
2. Watch a moving edge, a stop and the LOD crossing. Check highlights at
   two angles, shadows, silhouette, seams and reduced scale. A still cannot
   prove a shimmer fix. Preserve controls, rig, customization and frame cost.
3. Re-run the inventory and relevant tests. Update the affected register,
   board status, remaining risks and Space pictures together. Record the
   accepted revision and evidence or the reason to hold. Keep generated
   spreadsheets and recordings out of Git.
