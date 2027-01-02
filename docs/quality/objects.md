# Procedural objects and on-screen instruments

Check the moving rider, hand props, roadside lettering and crossing rails first.
They combine small, high-contrast parts with camera motion. Compare a stationary
close view with a slow pass at the same sun angle, at native and reduced scene
scale. Check the HUD separately at two display scales.

**A** routine close view or core play; **B** recurring or local encounter;
**C** rare or low impact. These are exposure estimates, not defect scores.
Construction and mitigations below are observed **in source**. The last column
lists risks to test, **not** aliasing seen in captures. No frames were sampled.
References are `moppe/game/` file stems (`.cc` unless specified); `shared/`,
`render/`, `carpentry/` and `site/` start at `moppe/`.

## How to read the surfaces

- Default: coloured geometry, sometimes with explicit metallic, roughness and
  gloss settings. Flat face normals on boxes/panels, radial sides and flat caps
  on cylinders, curved normals on spheres. No extra texture, normal map, local
  AO bake or displacement implied (`shared/mesh_primitives.hh`, `render/draw.hh`,
  `render/tube`). Retaining a mesh does **not** bake lighting.
- **Tile** means a relief texture: red modulates colour, green/blue perturb the
  normal. A **surface atlas** supplies tagged colour, slopes and close
  height-based UV offset. Neither moves the silhouette. A colour-only bind is
  not relief. See `renderer/shaders/core/scene.lisp:400–461`. **Export** means
  imported geometry, normals and vertex AO; atlas or projected tiles only where
  bound (`shared/model_mesh:465–639`). Export slots are a separate inventory.
- AO below means extra vertex shading, not the opaque scene pass before glass
  and effects (`game_draw:1477`). `structure_shading:108–164` bakes only submitted
  lists. Contact blobs, painted shadows and unlit additive light are not AO.

## People, equipment and wildlife

| | Object and source | Construction and surface | Check in motion |
|---|---|---|---|
| A | Walker, rider, seated guests, peers, preview; `shared/figure`, `shared/gardener`, `boarding`, `companionship` | Export skinning and pose corrections move face, fingers, clothing, boots, pack, skis/skates and normals; contact shade, skin/hair/fabric atlas and wet film. | Eyelids, glasses, straps and hand contacts during turns and boarding. |
| A | Cloak, headwear, blossom, festive beard; `shared/cloth:821–1036`, `shared/garments` | Simulated double-sided cloth with moving normals, optional grain atlas and open AO; shaped hat, pompom and trim are geometry. | Grazing folds, cloth crossing pack, small bright tufts. |
| A | Wicker basket, contents, picking hand; `walker_render`, `mushrooms` | Curved checker bands, tubular rim and handle. Revolved, varied chanterelle, funnel chanterelle, porcini and fly agaric profiles with vertex visibility; same caps picked, piled and cooked. | Weave crawl, cap spots and gill edges as basket swings. |
| A | Poles, board, rope, spoon, canteen/filter, phone; `walker_render`, `player_render` | Tapered pole sections, upturned board ends, four-sided sagging line, shaped utensils, bottle and droplet solids. Metal handset, raised lenses and luminous chat bars, not a live UI texture. | Pole tips, adjacent screen layers, glints and tiny drops. |
| B | Rod, reel, float, line, catch; `shared/fishing` | Bent shaft and slack strand, turned fittings, fish built in local sections with flexing fins, rays, scale flecks and eyes. | Line dropout against water, fin stripes in a swing. |
| B | Hammock, straps, rings, hearth, pan and food; `camp:599,1964,2239`, `hens:759–946` | Loaded cloth trough, lines and metal hardware; stone/log ring, glowing coals, profiled metal pan, fish, mushrooms, smooth egg shells, flat white and domed yolk. | Webbing, hot rim, food crossing pan; compare empty/loaded. |
| B | Carried or dropped coffee pot, pail, log, rock; `loose_gear:draw_load` | Reuses sauna pot; tapered zinc-rimmed bucket, narrow handle, nested cut ends and scaled sphere. | End-face separation and handle width while tumbling. |
| B | Herds and poultry; `animal_render`, `hens` | Articulated export tiers; procedural stride, neck, tail and ground contact, separate nest eggs. | Leg joints, fine markings and detail swaps. |
| B | Swallow, starling, tit, wagtail, mallard, crane, eagle, sandpiper, oystercatcher; `flock_render`, `eagle_render`, `sandpiper_render.hh`, `oystercatcher_render.hh` | Untextured ovals, feather fans and flapping panels, some fixed up normals; wire, mud nests, twig and cobbles. | Wing flash from below, thin toes and wire disappearing. |

## Machines and moving attachments

| | Object and source | Construction and surface | Check in motion |
|---|---|---|---|
| A | Bike, helmet, suspension, luminous guards, exhaust and jets; `vehicle_render:39–119,519–660,824–963` | Export wheels, fork, scaled spring and pivoting bells; unlit 10/20 mm chevron strips, stretched additive cones and soft sprite cores. | Spokes and coils during acceleration, trim and jet trails at dusk. |
| A | Tyre and body contacts, lamps; `fleet_render`, `blob_shadow`, `scene_lights`, `sprites` | Projected shadow quads plus halos at moving mounts. | Shadow edges on grades; lamp separation from steering parts. |
| B | Steering, gauge needles, wheels, hitch, skis and pedals; `car_render:199–269`, `jeep_render`, `pickup_render`, `tractor_render`, `snowmobile_render`, `mountain_bike_render`, `long_john_render` | Posed export parts, including rotating crank and cassette; no new C++ tread or dial map. | Needle width through glass, cassette teeth and spinning spokes. |
| B | Longtail, tiller, prop and jet nozzle; `boat_render`, `jet_ski_render`, `waterfowl` | Articulated exports; rod reused at helm. Boat wake is a separate fading triangle strip with up normals; birds have their own wakes. | Prop flicker, wake edges and seam at stern. |
| B | Collection shelf, unlock pips, pickup watercraft trailer; `fleet_render:287–439` | Scaled export fleet, box shelves, unlit status strips; beam hitch, bunks, mudguards, cylinder tyres and hubs under exported cargo. | Miniature detail, pip merging and wheel shimmer. |
| B | Harvester, crane, timber and garbage trucks; `harvester_render`, `work_trucks_render` | Procedural cut cylinders, crown tufts, held, stacked and falling timber on export rig. Truck logs, grapple, telescoping boom, rope, hook, lifter and bin are transformed exports. | Log ends, extended cable and rotating amber lights. |
| B | Plane, helicopter, glider, caddy sling and bucket; `aircraft_render`, `helicopter_render`, `glider_render`, `caddy_render`, `heli_bucket_render` | Export prop, rotors, attitude/compass parts and stretched bridles; sagging square sling, cable, bucket frustum and fill disc. | Rotor reversal, instrument ticks and line loss against sky. |
| B | Fire hose and nozzle; `fire_hose_render`, `fire_truck_render` | Smoothed pressure tube, brass unions, grip, flared bumper, movable bail; export truck and beacon halos. | Sparkling couplers, elbow facets, jet/nozzle continuity. |
| B | Pogo and parachute; `pogo_render`, `parachute_render` | Telescoping chrome rod, real helix, squashed foot, ribbed grips; smooth 12-gore dome, prism lines, webbing and toggles. | Spring moiré and cord dropout on descent. |
| B | Cableway and toboggan; `cable_render:166–206`, `toboggan_render:117–251` | Export rope segments along sag with clamp and near braid; repeated towers, cabins and flags. Track panels bent to bank with inverse-transpose normals and retained AO; sled, tow, raft and splash beads. | Cable pitch change at 32 m, rail seams and moving hangers. |
| C | Police, rally, monster, ice cream and work lights; `police_car_render`, `rally_car_render`, `fun_trucks_render`, `work_trucks_render` | Coloured halos/discs over export light clusters. | Separate intentional flash from subpixel flicker. |
| C | Shuttle chutes and thrusters; `nasa_shuttle_render` | Generated canopies, cords, reaction jets and halos attached to export shuttle. | Cord contrast and bright nozzle breakup. |
| C | Earth, lunar flag, plaque, descent stage, rover, dish, science array, patrol; `lunar_realm:990–1626`, `game_draw:578–640` | Vertex-coloured unlit globe, folded flag facets, metal struts and panels, unlit box aliens and pulse train. | Stripes, legs, antennae and spaced pulse blocks. |

## Roads, buildings and local play

| | Object and source | Construction and surface | Check in motion |
|---|---|---|---|
| A | Home cairn and winter snowman; `game_world:103–126`, `cairn`, `convivial_places:1619–1662` | Irregular stone belts and facets, snow spheres and trim. Wayside cairn separately binds granite tile and bakes 0.8 m AO. | Stone edges and silhouette; don't infer that bake for the home marker. |
| A | Fingerposts; `fingerposts`, `fingerpost_model` | Exported post and clamps, procedural arrows with 8 mm bevels and contact shading. Two-sided Slug lettering clears the most exposed rounded corner. | Check bevels, bolts and lettering on a moving approach. |
| A | Bus signs, timetable, shelter; `bus_render` | Two exported shelter tiers and Slug world lettering. Darker 164 mm stop names fit under the eaves. | Check legibility from the bus. |
| A | Road and foot bridges, boardwalks, culverts, guardrails; `bridge_render:35–72,502–727,2768–2789,3420–3435` | Surveyed decks, beams, piers, wing walls, rubble, pipes, markers and stains. Deck tiles, concrete/zinc atlas, painted metal, hand-set contact and pipe AO; near detail streamed separately. | Repeated slats/posts, rail highlights and detail arrival. |
| B | Tunnel portals, lining, road/rail bed and services; `tunnel_render`, `tunnel_fittings`, `tunnel_masonry.hh` | Continuous throat normals, fitted arch and granite courses, banded zinc boards, fan grilles and graded drains. Rock, shuttering, ballast and asphalt tiles. Inside, AO carries portal aperture and coat carries dampness. | Pavement step at entry remains. Check grilles in motion and indirect light in the bore. |
| B | Railway, platforms and clocks; `railway.cc` | Four-metre rail panels, wire, surveyed bed, supports and stairs. Exported deck overlays the long-range warning stripe and lip. Slug names draw over enamel; separate hands pivot on the exported spindle. Tunnel sky visibility. | Sleeper strobing, paving handoff, catenary and clock hands. |
| B | Locomotive and coaches; `train_model:30–114,202–286,350–834` | Section loft with tangent normals and hard caps; enamel stripes, lights, bogies, wipers, pantograph, reveals, racks, cases and seats. Far painted windows replace cabin and glass. | Stripe continuity and cabin switch in a passing train. |
| B | Lift span and ferry; `lift_bridge:108–375,632–750` | Braced towers, moving truss and weights; near export ferry, glass and stretched mast, far box silhouette. | Truss interference, mast and ferry detail switch. |
| A | Garage, depot, house yard, helipad, runway and launch pads; `trailhead_base_render:record_*`, `shared/building_render` | Split wall skins around glazed openings, steel pier guards, folded hood, seals and alarm conduit. Board, roof, gravel, slab and tar tiles. Static AO: garage/launch 12 m, depot 14, NASA 16, helipad 1, runway 1.4. | Bay edges, roof repeats and long grazing runway stripes. |
| B | Door, windsock, radar bar, dish and lattice; `trailhead_base_render:draw_dynamic` | Six steel sections with glazing carried onto the ceiling track. Raised fields within 55 m. Striped fabric, spinning beams, parabola slope normals, ribs and feedhorns; separate from static AO. | Glazing at the header, lattice beat and sock stripes against sky. |
| B | Farm, mill, tree bench, jetty, summit wall/platform; `places:2527–2902,3109–3171`, `shared/building_materials` | Export farm tiers, wheel and winter roof overlays with timber, aggregate, slate/shingle tiles; procedural timber and fitted fieldstone, summit AO 1.15 m with deferred rebake. | Roof swap, wheel spokes and masonry before/after refit. |
| B | Pier, repair plank, work bay and moored rowboat; `carpentry/brygga`, `carpentry/work_bay`, `brygga_render`, `boatyard_render`, `places:1478,3006` | Carpentry supplies bearings, bents and benches. Stone/timber tiles, piles, moss, links, bollards and cage lamp. Procedural truss, vise and retained tools use steel, brass and wood finishes with pier shade. Nine-station coloured hull, gunwale, thwarts, oars and line. | Tool highlights, plank gaps, chain and mooring rope against bright water. |
| B | Market vault, stalls and gifts; `market_arcade_render`, `market_render`, `basket_render`, `places` | Stone piers, moulded ribs with per-triangle bend normals, shaded soffit, sunburst gables and double-sided scalloped cloth on rails. Solid crates, herring, greens, parcels, scale, turned bowls, cupboard, loaf, bouquet and willow. | Vault repeats, striped skirt, string, stems and bowl rims. |
| B | Wayside and village furniture; `convivial_places` | Export bench, shelter, fountain, kiosk, fences, firewood, hearth, bike rack and arch; procedural deck, picnic table, harbour rack, mailboxes and flower box. Timber relief on the arch and bike rack, stone tiles on slabs/walls; lanterns, plaque, signs, flagpole and animated flag. | Slats, stacked wood, flag edges and lantern glow. |
| B | Alpine streets, interiors and sports hall; `alpine_city` | Export facades, furniture and traffic; graded asphalt/paving tiles, bevelled gutters, zebra and drain bars cut into deck rather than overlaid. Wall pads, pennants and aim dots. Exported football has its own motion history. | Oblique drain bars, crossing edges, facade tier changes and fast passes. |
| B | Sauna shell and room; `sauna_model:229–358,3123–3286` | Boards, glazing, stairs, doors, loft, landing, benches, stove, stones, hatch, damper, bucket, ladle, ladder and lifebuoy. Timber, spruce, end grain and folded metal tiles; room AO only. Export logs, linen, cap, porch, gear and bedding; quilt morph. | Slats, door gaps, glass, dial needle and cutaway swaps. |
| B | Riga yards, raft and bathhouse; `riga_landscape`, `riga_fx`, `hola_play` | Export buildings and yard props, atlas boards on stepped jetty, festoon wires/bulbs, raised beds, wheelbarrow, tomatoes, glowing grate and DJ meter. Flumes, mosaic, hoops, drink glasses, spinner and dice. | Bulbs, meter bars, transparent drink edges and dice marks. |
| B | Waterworks and irrigation; `shared/waterworks`, `shared/irrigation_draw` | Wood atlas on timber, tap, post, tank, crate, bench, rack, wound hose, fittings and nozzle built from blocks and tubes. | Coil spacing and small reflective fittings. |
| B | Sandpit, digger and miniature course; `shared/sand_play_draw`, `shared/sand_digger_draw`, `shared/little_country_draw` | Export pit and miniatures plus shaped bed, gravel, spoon, pail, grains, saddle, arm, shovel, load and landing mark. Course geometry follows edits; pressed/loose sand uses its own two-column detail sheet, not actual concrete/zinc. | Flecks, thin levers, gates and track edges at toy scale. |
| C | Range weapon, sight, targets, chests and debris; `target_range_world.hh` | Tubes, scope rings and box fragments. All five clocks share indexed assemblies. Deck, clocks and chests stay on the GPU for scene and shadow passes. | Target bands, ring overlap, sight against distant lanes. |
| C | Pickup stars, presents; `star_render`, `customizer:2039+` | Unlit torus/core and additive sphere; wrapped boxes with bow loops. | Halo pulse, ribbons and tiny silhouettes. |

## Labels, pictures and effects

Screen overlays use point-space coloured geometry, curves, Slug glyphs or
picture quads, not scene normals, AO or displacement. World labels are the
exception to screen placement. Check scaling and legibility, not just shading.

| | Object and source | Construction and surface | Check |
|---|---|---|---|
| A | Touch controls; `platform/web/touch.js`, `touch.css`, `platform/ios/main_ios.mm` under `moppe/` | Browser elements and native capsule buttons, stick circles drawn as layers. Outside the scene resolve. | Check thin rings and button contrast over sun and shadow on a phone. |
| A | Gauges, clock, find/basket cards, prompts, ride controls, action wheel, waymarks, scan and cursor; `hud`, `heads_up`, `shared/wheel_face`, `shared/cursor`, `scan`, `point/point_hud` | Shape/text runs, picture atlas, projected curves for lane, steps, hammock preview, aim, ripples and hover leaders. Scan glow in world, captions after resolve. | Fractional strokes, overlap at forks, moving labels and icon bleed. |
| A | Chart, trail map, navigator and notebook; `map_ground`, `map_vectors`, `map_sheet`, `navigator`, `notebook`, `field_guide:13–147` | Raster relief, contour/road curves, footprint fills, symbols, compass, route and labels. Fish/mushroom portraits CPU-lit from mesh normals with depth, then mipmapped sheet quads. | Zoom transitions, rail dashes, label collisions and portrait gutters. |
| B | Workstation, keyboard, dashboard and sauna thermometer; `trailhead_base_render:433+`, `station_render:20–78,135–350`, `sauna_model:3088,3424` | Colour sheet `textures/station.tga`, distant plate vs bevelled keys with 4 cm AO; live world graphics, labels and separate dial hand. | Key legends, graph lines and grazing depth separation. |
| B | Phone, terminal, arcade; `phone`, `programming_terminal`, `arcade:675+` | Chat, badges, camera, taxi, city, radar, ops, shell, snake; coloured grids, isometric tiles, cards, sparks and pieces drawn in 2D. | Small text scrolling, diagonal tile seams and busy grids. |
| B | Customizer, multiplayer, bus board, sand tools, spyglass; `customizer`, `hud`, `heads_up`, `game_yard`, `game_render:668–716` | Menus over staged models, selection marks, labels, elliptical mask, reticle and ignition bar. | Text clipping and ring widths at small viewport sizes. |
| C | Loading survey, titles, letters, rescue, game over, capture and diagnostics; `world_survey_hud`, `opening_director`, `letter_hud`, `rescue_cutscene`, `frame_capture`, `hud` | Plates, compass, mattes, captions and readings over scene or flat backing. | Subtitle contrast, fine ticks and safe insets. |
| B | Fire, smoke, steam, dust, snow, ice tracks and spray; `sprites`, `dust_render`, `ice_render`, `wildfire`, `game_sauna`, `sauna_fx`, `sauna_pour`, `water_spray_render` | Textured billboards, soft discs, embers, ribbons, strips and droplets; some additive and depth-tested, not solid surface detail. | Edge halos, particle popping and trail depth on ice. |

## Coverage and limits

Cross-checked `DrawList`, mesh creation/submission, text, curves, texture binds
and AO calls in source and headers against `game_render:617–921`, `game_draw`,
`world_places:1272+`, `player_render` and `fleet_render`. `site/genesis:105–131,266–281`
draws sky and tiled terrain; `site/wiki/wiki:72–88` submits a full-screen
triangle. Neither adds a separate C++ prop inventory.

The Riga verge (`riga_landscape`, `shared/lawn`, B) adds seeded, folded
rosettes and scaled flower meshes. Check the double-sided margins and
subpixel stems. It uses vertex tint, shaped normals and scalar finish,
without separate AO, normal or displacement textures.

Open checks: actual aliasing, screen coverage and encounter frequency; whether
optional maps load on each backend; alternate quality, seasonal, multiplayer
and distant variants. This groups repeated parts by builder, not every instance
or UI string. Export-only geometry/slots, natural ground and boulders, plants,
water surfaces, shader internals, site page content and developer test
scenes are outside this pass.
