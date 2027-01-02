# Blender and texture register

2 January 2027, including the rebuilt fire truck.
The [inventory](README.md#where-to-find-an-item) found **83** Blender
sources, **4,707,217** stored triangles and **701 of 2,126** paint slots
with detail tags across **43** palettes. All 83 bundles have vertex normals
and varying vertex ambient occlusion (AO). Neither is a baked normal map.
The checks below are aliasing risks inferred from source, not measured
defects. A is everyday exposure, B local or recurring, C occasional.

## What the counts mean

Every name below identifies `models/NAME.blend`, `data/models/NAME/` and
`moppe/{game,shared}/NAME_model.hh`. Rows sharing a technique list counts
in name order. **Tagged/total** counts authored detail requests, not area.
**F** means at least one named far mesh, **M** a mid mesh too. A dash
means no `_far` alternative found, not proof of no runtime simplification.

- [Rigid export](../../tools/figure/export_model.py) stores assembly-local
  geometry, split normals, raycast vertex AO and paint IDs. The
  [draw path](../../moppe/shared/model_mesh.cc) applies colour, unlit flag,
  metalness, roughness, coat, coat roughness, sheen and glass opacity.
  Exported IOR and emission are not direct inputs to that material call.
- Zero tags normally means **scalar finishes**. A tag adds a metric atlas
  with tint, roughness, slopes, cavity and near-view height offset. Rigid
  parts use projected charts. Clear, unlit, unbound or explicitly tiled
  draws can bypass the atlas. See [material recipes](../model-materials.md)
  and [the upload audit](surfaces.md). None of these maps moves a silhouette.
- **Tile** overrides selected paints with the two-slope texture path below.
  **Film** marks a separate UV/wear stream, not a complete PBR set. The
  skinned [figure](../../moppe/shared/figure.cc) uses its own garment charts,
  expressions and pose data. Check removable parts in `tailoring`.

## The rider and machines stay close to the camera

| Tier | Blender source | Tagged/total | LOD | Finish and first moving check |
|---|---|---|---|---|
| A | `bike` | 13/25 | F | Enamel wear film, metal and leather grain (also on rubber). Wheel pair drops from 18,188 to 2,600 triangles. Check tread transition and glints on the rack. |
| A | `hiker` | 26/42 | – | Film, contact and optics. Watch skin under cap, moving harness shadow and weave at grazing angles. |
| B | `cecilia`, `marcel`, `mbrock`, `gardener` | 28/43, 29/44, 31/45, 33/68 | – | Skinned film, skin, hair, garments and metal. Test lashes, thin straps and seams through portrait pullback. |
| B | `bus` | 9/26 | M | Steel, brass, upholstery, lining, wood and canvas. Near and mid doors articulate; far shell includes wheels. Check window bars and the change to opaque glass. |
| B | `snowmobile` | 0/16 | – | Track, cleats and skis. Watch repeating teeth against snow. Keep the Ripa lamp and cargo work. |
| B | `boat` | 0/22 | – | Film wear on hull. Test chipped paint and propeller against water. |
| B | `ferry`, `jet_ski` | 0/27, 0/12 | – | Test rail silhouettes against the lake and glossy fairing against spray. |
| B | `mountain_bike`, `long_john` | 0/14, 0/11 | – | Thin wheel and pedal lines, cargo rack and flat tyre response. |
| B | `caddy`, `estate`, `trailer` | 5/37, 2/20, 2/16 | – | Cabin fabrics, seat leather, trailer metal and timber. Inspect rim highlights, roof seams and plank repeat. |
| B | `jeep`, `pickup`, `rally_car` | 0/37, 0/32, 0/32 | – | Check grille slots, bed rails and paint under changing sun. |
| B | `police_car`, `school_bus`, `ice_cream_truck` | 0/31, 0/30, 0/36 | – | Light bars, long window divisions and small livery at a passing distance. |
| B | `tractor`, `harvester`, `timber_truck` | 0/19, 0/17, 0/39 | – | Tread rhythm, cutter teeth and stacked log ends. Separate dust from paint. |
| B | `glider`, `plane`, `helicopter` | 0/16, 0/18, 0/29 | – | Inspect sail edges, wing struts and rotor against sky. |
| A | [`fire_truck`](../../tools/figure/fire_truck.py) | 9/29 | F | Six recessed shutters, enamel returns, yellow catches and separate cab glass. Metal detail on five paints, leather grain on rubber and upholstery. Far wheels and lockers share the near origins. Check slat transitions and tyre contact on Chapel. |
| C | `crane_truck`, `garbage_truck`, `monster_truck` | 0/36, 0/38, 0/28 | – | Boom, bin arms, tall tread. Check moving self-shadow and metal pinpoints. |
| C | `nasa_shuttle`, `spaceship` | 0/27, 0/6 | – | Hull contours and fins against sky. Spaceship has 1,124 stored triangles. |

## Places and wildlife repeat across the route

| Tier | Blender source | Tagged/total | LOD | Finish and first moving check |
|---|---|---|---|---|
| A | `farm` | 16/54 | M | Coated panes, vented ridge, braced mill door and spokes across tiers. [Tiles](../../moppe/shared/building_materials.cc) on facades, floors along the boards, stone and roofs. Four flat panes preserve the cottage crossbars at distance (+24 triangles per house). Check snow, ruins and glazing at dusk. |
| B | `wayside` | 0/29 | – | Directional timber and stone on benches, fences, shelter and kiosk. Export includes lashed split rails and stacked firewood. Test slat gaps. |
| A | [`bus_shelter`](../../tools/figure/bus_shelter.py) | 8/12 | F | Timber boards, pine bench and folded metal roof. Near 6,336 triangles, far and shadow 396. Check battens at the switch and shaded stop names. |
| A | [`fingerpost`](../../tools/figure/fingerpost.py) | 0/5 | – | Pine post with directional timber at draw time, stepped cap and iron shoe (156 triangles). Bolted clamp per arrow (52). Variable boards remain procedural. Check highlights on the bolts in motion. |
| B | [`trail_entry`](../../tools/figure/trail_entry.py) | 0/10 | – | Shingled arch (2,780 triangles) and cycle rack (2,556). Seven directional timber bindings at draw time, blackened iron straps and galvanised loops. Check loop shimmer and post alignment with the path. |
| B | [`platform`](../../tools/figure/railway_platform.py) | 0/13 | – | Granite deck (2,772 triangles) and suspended sign with coated enamel, brass and luminous dial (4,728). Vertex AO and normals, no relief maps. Deck detail drops out with sleepers. Check paving seams and thin clock marks. |
| B | `city` | 13/51 | F | [Near facades](../../moppe/game/alpine_city.cc) use 20 relief bindings and an atlas. Recessed windows and shop glass, stone courses, awning trim and supports. Check the transition to untextured distant walls. |
| B | `bastu`, `bastu_loft`, `bastu_wood` | 0/61, 0/65, 0/35 | F, M, F | [Tiles](../../moppe/game/sauna_model.cc) on veranda, skids, seats, bark, split faces and end grain. Check veranda handoff, hot highlights and bench gaps. |
| B | `riga`, `hola` | 142/237, 21/45 | M, F | Fabric, metal and wood. Check awnings, railings and canopy silhouettes across tiers. |
| B | `cow`, `horse`, `pig`, `sheep` | 0/5, 0/6, 0/5, 0/4 | M | Scalar hide and fleece. Watch limb seams and popping wool profiles. |
| B | `moose`, `reindeer`, `roe_deer` | 0/7, 0/6, 0/8 | M | Scalar coats. Check fine antlers, ears and legs against the forest. |
| B | `hen`, `rooster`, `chick` | 0/7, 0/9, 0/5 | M | Scalar feathers. Watch comb, tail and feet disappear in grass. |
| B | `soccer` | 2/6 | – | Leather ball panels and plain leaves. Watch panel trails during a fast pass and leaf edges against the floor. |
| C | `target_range` | 7/10 | – | Wood and metal on deck, chest and clockwork. Check thin dial bands and the lantern swap. |

## Dedicated outings already have alternate geometry

| Tier | Blender source | Tagged/total | LOD | Finish and first moving check |
|---|---|---|---|---|
| B | `cable_cabin`, `cable_cradle` | 9/14, 11/12 | F | Leather, metal, wood or cloth. Check window edges and suspension over sky. |
| B | `cable_motor`, `cable_tower`, `cable_station` | 15/21, 8/9, 13/22 | F | Metal, wood and motor fabrics. Booths have granite courses, larch staves and brass trim. Check masonry seams, wheels, cable joins and tower lattice. |
| B | `cable_houses`, `cable_supper`, `cable_oskars` | 31/46, 16/30, 30/35 | F | Wood, linen, metal, skin and hair on Oskars. Preserve faces in warm light, inspect roof edges and pot rim. |
| B | `run_sled`, `run_track`, `run_tow` | 10/11, 11/20, 8/8 | F | Wood, metal. Check wheel rims, bank seams and cable continuity in chase view. |
| B | `run_bus`, `run_lake`, `run_station` | 9/31, 24/24, 18/19 | F | Metal, wood and soft trim. Inspect glazing, raft slats and flags at approach. |
| B | `run_guests`, `run_kiosk`, `run_berries` | 12/22, 12/26, 4/16 | F | Guest film, skin and cloth; kiosk timber and metal; woody stems. Check faces, trim and fruit clusters. |
| B | `k5_bike`, `k5_flags`, `k5_hose` | 9/24, 5/5, 4/10 | F, F, M | Metal, saddle leather and flag cloth. Check spoke crawl, pole width and hose bends. |
| B | `k5_house`, `k5_wood` | 18/18, 15/15 | M, F | Metal and wood. Check eaves and repeating deck gaps. |
| B | `k5_digger`, `k5_sand`, `k5_castle` | 9/11, 1/7, 3/7 | F, F, M | [Custom sheet remap](../../moppe/shared/little_country_draw.cc) replaces export tags. Watch piston glints and grain on the excavated lip. |

## Disk textures: keep colour separate from data

[Building textures](../../tools/figure/building_textures.py) generates the
first 15 square RGB tiles in `textures/`. Red modulates paint, green and
blue carry **sRGB-encoded slopes**. Height is the offline source, not a
runtime channel. No separate AO, roughness or displacement. The
[loader](../../moppe/shared/tiled_texture.cc) requests repeating mipmaps;
see [actual sampler limits](surfaces.md). Sizes are pixels per side.

| Tier | TGA stems | Size | Use and risk |
|---|---|---|---|
| A | `sawn-boards`, `roof-slate`, `roof-shingle` | 256 | Farm and city. Parallel grain and courses can beat against pixels. |
| B | `folded-sheet`, `aggregate`, `fieldstone` | 256 | Seamed metal, masonry and wayside stone. Check specular lines and repeating chips. |
| B | `weathered-timber`, `sauna-spruce`, `sauna-end` | 256 | Decks, bridge, sauna. Check knots, direction changes and rings at joints. |
| B | `airstrip`, `apron-concrete`, `rail-ballast` | 256 | Runway, pavement and track. Check oblique aggregate at speed. |
| B | `shuttering`, `tunnel-road`, `blasted-rock` | 512, 512, 1024 | Tunnel, city road and rail cuts. Check seams, pits and rock breakup in headlight. |
| B | `k5-sand` | 1024 | [Packed sheet](../../tools/figure/k5_atlas.py): `models/k5_sand/{wet,dry}_{albedo,roughness,height,ao}.png`, slopes from height. Check wet/dry transition. |
| B | `k5-digger` | 1024 | `models/k5_digger/{ash,enamel}.png`: gain, roughness and height, derived slopes, constant cavity. `rubber.png` is not packed. Check sharp enamel reflections. |
| B | `station` | 1024 | [Drawn RGB atlas](../../tools/figure/station.py) on terminal instruments. Watch key labels across geometry switch. |
| B | `wardrobe` | 896×1232 | RGBA pack and HUD pictures, no surface maps. Check alpha fringes and neighbouring cells when reduced. |
| C | `grass3` | 1024 | Garden plot colour tile, no active Moppe terrain binding found. Do not retouch this for the verge. |
