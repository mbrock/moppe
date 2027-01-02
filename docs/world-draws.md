# What stops a walker or vehicle?

Run `tools/check-world-draws` from the checkout. These tables are its
input. For a new object, add contact in the same placement frame as the
art, test it, and point to its owner below. Use **Exception:** for something
that should not block, with the reason. A soil shadow or a picking target
is not a solid. For moving ride bodies see `GameSession::sync_outing_parts`;
the station and track entries below cover the fixed structures.

Files are relative to `moppe/game/` except `shared/` and `render/` under `moppe/`.
Owner paths are relative to `moppe/`. For `mesh`, `mesh_at` and `list`,
copy the first argument without whitespace or a leading dereference. For
`batch`, use the producer's name. `builder` tracks the bridge surface's
`add_` and `paint_` routines. A space separates sites sharing a policy.
Each occurrence consumes one entry, including a repeated draw or shadow
pass. No source line numbers belong in this file.

## Roads, settlements and transport

| File | Kind | Sites | Contact owner or reason |
|---|---|---|---|
| `bridge_render.cc` | mesh | `bridge.mesh bridge.detail` | `mov/ground_patch.cc:GroundPatch::add_bridges` Deck and rail walls, not each joint or decorative light. |
| `bridge_render.cc` | mesh | `chunk.mesh` | `mov/ground_patch.cc:guardrail_spans_near` Roadside barriers use the road's post spans. |
| `bridge_render.cc` | builder | `add_road add_spans add_guardrails` | `mov/ground_patch.cc:GroundPatch::add_bridges` Main crossing and rail surfaces. |
| `bridge_render.cc` | builder | `add_footbridges` | `game/trail_bridges.cc:TrailBridge::support` Footbridge deck follows individual bays. |
| `bridge_render.cc` | builder | `add_course` | `game/outing_obstacles.hh:outing_obstacles` Downhill gate posts. Cloth yields; ramps follow the road. |
| `bridge_render.cc` | builder | `add_markers paint_trails` | `game/bridge_render.cc:append_obstacles` Granite milestones and freestanding stakes. Flexible snow poles yield. |
| `bridge_render.cc` | builder | `add_culverts add_boardwalks` | `game/bridge_render.cc:append_obstacles` Masonry, collars, planks and sleepers. |
| `tunnel_render.cc` | mesh | `bore.shell bore.mesh` | `mov/ground_patch.cc:GroundPatch::add_tunnels` Bore floor, walls and crown. |
| `fingerposts.cc` | mesh | `square.mesh square.mesh` | `game/fingerposts.cc:RoadSigns::settle_shafts` Junction and local shafts; arms and letters share each post. |
| `places.cc` | mesh | `mesh piece.coarser[1]?*piece.coarser[1]:*piece.mesh` | `game/game_world.cc:MoppeGame::settle_obstacles` Landscape floors and trunks for jetties, stages, benches, walls and farms. Shadow LOD shares the site. |
| `places.cc` | batch | `record build_jetty build_jetty build_tree_bench` | `game/places.cc:PlacesLandscape::rebuild` Bake callbacks collect site trunks for jetties and seating. |
| `places.cc` | batch | `box` | `game/places.cc:PlacesLandscape::rebuild` Mooring post shares the rendered dimensions. |
| `places.cc` | batch | `market::draw_footboard market::draw_seat_roof market::draw_cupboard` | `game/places.cc:PlacesLandscape::rebuild` Seat floor, roof, columns and cupboard supports. |
| `places.cc` | batch | `market::draw_arcade` | `game/market_arcade_render.cc:draw_arcade` Arcade emits boxes alongside the mesh. |
| `places.cc` | batch | `draw_market_bay market::furnish draw_work_bay` | `game/boatyard_render.cc:draw_market_bay` Fixed bays supply solids; small market fittings are listed separately. |
| `places.cc` | batch | `draw_brygga` | `game/brygga_render.cc:draw_brygga` Pier floors and supports. |
| `places.cc` | batch | `m_materials.record_farm m_materials.record_farm` | `game/places.cc:building_colliders` Farm footings, ruins and walls. |
| `places.cc` | batch | `model_mesh::record` | `game/places.cc:mill_axle` Swept wheel and axle only at mills with a wheel. |
| `places.cc` | mesh | `m_rowboat m_rowboat` | `game/places.cc:moored_hull` Five sections at resting water level, ignoring wave bob. |
| `places.cc` | list | `rope_dl` | Exception: mooring line flexes between boat and pier. |
| `orchard_coast.cc` | mesh_at | `bank.mesh grove` | `game/game_world.cc:MoppeGame::settle_obstacles` Coastal terraces and trees register as boxes and trunks. |
| `cliff_tiles.cc` | mesh_at | `tile.mesh` | `game/cliff_tiles.cc:CliffTiles::stream` The same indexed rock faces feed the walker and vehicles via set_tile_rock. |
| `alpine_city.cc` | mesh | `d<detail?*facade.near:*facade.far m_items[item]` | `game/alpine_city.cc:AlpineCity::plan` Building rooms and street fixture obstacles share the plot frame. |
| `alpine_city.cc` | mesh | `plot.paving` | Exception: surface finish on the street, no extra step. |
| `alpine_city.cc` | mesh | `m_items[planter] m_items[leaf]` | Exception: upper façade flowers and loose leaves, not ground planters. |
| `alpine_city.cc` | mesh | `m_items[football]` | Exception: sports interaction handles the ball, not a permanent obstacle. |
| `alpine_city.cc` | batch | `dl.sphere` | Exception: aim dots on the pitch. |
| `alpine_city.cc` | batch | `render_walker render_walker render_walker` | Exception: neighbours and opponents follow authored motion, not blocking crowds. |
| `alpine_city.cc` | batch | `draw` | `game/game_step.cc:TrafficSample` Nearby city cars use shared traffic bodies. |
| `bus_render.cc` | mesh | `signs[i] shelter` | `game/bus_render.cc:bus_stop_colliders` Stop poles and shelter supports. |
| `bus_render.cc` | mesh | `models.far m_doors[0] m_doors[1] shadow.mesh` | `game/game_step.cc:TrafficSample` Scheduled coach body includes folding doors, no individual leaf motion. |
| `bus_render.cc` | batch | `render_car` | `game/game_session_vehicles.cc:sync_traffic` Shared near and far coach body. |
| `bus_render.cc` | batch | `seat_car_passenger` | Exception: seated riders move with the coach. |
| `bus_render.cc` | list | `m_occupants` | Exception: fallback stream for the coach and seated figures above. |
| `railway.cc` | mesh | `section.mesh m_panels[panel.aperture] m_deck` | `game/railway.cc:m_platforms` Platform boxes and adjacent pier trunks approximate static structures. |
| `railway.cc` | mesh | `m_clock m_hour m_minute` | Exception: dial and hands mounted to the station. |
| `railway.cc` | mesh | `i==0?*cars.engine:i==3?*cars.tail:*cars.coach` | `game/bus.cc:BusLine::carriage` Four independent traffic bodies follow the track. |
| `lift_bridge.cc` | mesh | `m_towers m_deck m_weights` | `game/lift_bridge.cc:LiftBridge::sync` Kinematic deck and counterweights. |
| `lift_bridge.cc` | mesh | `m_far m_hull m_mast m_masthead m_glass` | `game/bus.cc:BusLine::body` Ferry hull follows the service, mast and glass share it. |
| `lift_bridge.cc` | batch | `seat_car_passenger seat_car_passenger seat_car_passenger` | Exception: passengers seated aboard the ferry. |
| `cable_render.cc` | mesh_at | `shape` | `game/outing_obstacles.hh:cable_obstacles` Station edges, tower, terrace and generator. Ropes, signals and passengers are not independent walls. |
| `toboggan_render.cc` | mesh_at | `mesh panel` | `game/outing_obstacles.hh:toboggan_obstacles` Station, kiosk, queue, supports, banked deck and tow works. The moving sled shares its frame with the ride body. |

## Trailhead, stops and shelters

| File | Kind | Sites | Contact owner or reason |
|---|---|---|---|
| `trailhead_base_render.cc` | mesh | `m_garage_mesh m_garage_mesh` | `game/trailhead_base_render.cc:add_garage_colliders` Garage shell and fixed fittings. |
| `trailhead_base_render.cc` | mesh | `m_vehicle_garage_mesh m_vehicle_garage_mesh` | `game/trailhead_base_render.cc:record_vehicle_garage` Bays and upstairs rooms emit their own boxes. |
| `trailhead_base_render.cc` | mesh | `m_launch_site_mesh m_launch_site_mesh` | `game/trailhead_base_render.cc:record_launch_site` Apron, legs and tower. |
| `trailhead_base_render.cc` | mesh | `m_nasa_site_mesh m_nasa_site_mesh` | `game/trailhead_base_render.cc:record_nasa_site` Launch pad and mast supports. |
| `trailhead_base_render.cc` | mesh | `m_house_tiers[tier] m_house_tiers[2]?*m_house_tiers[2]:*m_house_tiers[0]` | `game/places.cc:add_farmhouse_solids` All house LODs use one room layout. |
| `trailhead_base_render.cc` | mesh | `m_house_yard_mesh` | `game/trailhead_base_render.cc:record_house_yard` Yard boxes. |
| `trailhead_base_render.cc` | mesh | `m_helipad_mesh m_helipad_mesh` | `game/trailhead_base_render.cc:add_helipad_colliders` Helipad fittings. |
| `trailhead_base_render.cc` | mesh | `m_runway_mesh m_runway_mesh` | Exception: strip follows the formed terrain; no duplicate slab. |
| `station_render.cc` | mesh | `keys` | Exception: keyboard detail on a workstation, not a separate walking surface. |
| `convivial_places.cc` | mesh | `mesh inst.panel inst.panel` | `game/convivial_places.cc:ConvivialPlacesLandscape::settle` Site-specific bench, shelter, kiosk, fountain, garden and cairn proxies. |
| `convivial_places.cc` | mesh | `m_overlook_deck m_picnic_table m_harbor_rack m_summit_plaque` | `game/convivial_places.cc:ConvivialPlacesLandscape::settle` Extra platform, rail, table, rack and plaque proxies at site height. |
| `convivial_places.cc` | mesh | `m_lantern_post m_stone_wall m_flagpole m_gardesgard m_village_sign m_mailbox_stand` | `game/convivial_places.cc:ConvivialPlacesLandscape::settle` Fountain square posts, walls, fence, sign and mailboxes. |
| `convivial_places.cc` | mesh | `m_bike_rack m_trail_arch m_firewood_stack` | `game/convivial_places.cc:ConvivialPlacesLandscape::settle` Trail and campsite extras. |
| `convivial_places.cc` | mesh | `m_fireside_seat` | `game/convivial_places.cc:seat_contacts` Camp bench. |
| `convivial_places.cc` | mesh | `m_garden_meshes[index]` | `game/convivial_places.cc:garden_part` Bed boxes and steps share garden placement; leaves are soft. |
| `convivial_places.cc` | mesh | `m_flagstone_slab m_flagstone_slab m_hearth m_flower_box` | `game/convivial_places.cc:ConvivialPlacesLandscape::settle` Walkable paving, rear fire ring, grate and planters. |
| `convivial_places.cc` | mesh | `m_eave_lantern m_eave_lantern` | Exception: mounted trim shares the eave. |
| `convivial_places.cc` | list | `vdl` | Exception: waving flag cloth, separate from the solid pole. |
| `sauna_model.cc` | mesh_at | `m_room m_exterior` | `game/sauna_view.cc:WorldPlaces::sauna_obstacles` Static hut, benches, stove and landings. |
| `sauna_model.cc` | mesh_at | `mesh mesh` | `game/sauna_view.cc:WorldPlaces::sauna_doors` Shared placement and cutaway paths include doors; small linens, fuel and instruments are interaction details. |
| `sauna_model.cc` | mesh_at | `m_dipper m_water` | Exception: hand prop and liquid move with the grip. |
| `riga_landscape.cc` | mesh_at | `part.shape[level]` | `shared/riga_walk.cc:RigaWalkways::build` Static building, pier, garden and service boxes. Yard motion uses RigaWalkways::sync. |

## World batches and activities

| File | Kind | Sites | Contact owner or reason |
|---|---|---|---|
| `game_draw.cc` | list | `m_world_dl.list() m_world_dl.list() m_world_dl.list() m_world_dl.list()` | Exception: flushes lunar actors, terrestrial actors, ice marks and wakes. Producers are checked separately. |
| `game_draw.cc` | list | `m_caster_dl m_caster_dl m_caster_dl m_caster_dl m_caster_dl m_caster_dl` | Exception: shadow copies of market, plank, toboggan, irrigation, sand and range. |
| `game_draw.cc` | batch | `cast_nasa_shuttle_only cast_fleet m_company.cast_shadows` | Exception: shadow copies of machines and peers. |
| `game_draw.cc` | batch | `draw_plank draw_plank` | `game/shore_repair.cc:set_tile_boxes` Resting repair plank; carried timber travels with its bearer. |
| `game_draw.cc` | batch | `m_run->draw m_run->draw` | `game/outing_obstacles.hh:toboggan_obstacles` Ride works and shadow. |
| `game_draw.cc` | batch | `draw_range_props draw_range_props` | `game/range_obstacles.hh:range_obstacles` Deck, cases and chests. Broken chests clear the lane. |
| `target_range_world.hh` | mesh_at | `shape` | `game/range_obstacles.hh:range_obstacles` Dials switch to their resting footprint at impact. |
| `game_draw.cc` | batch | `draw_range_weapon` | Exception: equipped hand item. |
| `game_draw.cc` | batch | `m_customizer.draw_presents` | Exception: wardrobe preview set dressing, not the playable landscape. |
| `game_draw.cc` | batch | `draw_home_base_marker dl.append` | Exception: navigation indicator and its cached geometry. |
| `game_draw.cc` | batch | `draw_nasa_shuttle_only` | `mov/helicopter.cc:Helicopter::set_trunks` Lunar flight body. |
| `game_draw.cc` | batch | `mesh_primitives::emit_box` | Exception: lunar patrol targets and their pulse use shooting rules, not static walls. |
| `game_draw.cc` | batch | `render_walker draw_player` | `mov/character.cc:Character::slide` Local lunar and terrestrial walker capsule. |
| `game_draw.cc` | batch | `render_pogo` | `mov/pogo.cc:Pogo::update` Lunar pogo movement. |
| `game_draw.cc` | batch | `draw_player m_company.draw` | Exception: staged walkers and network poses are not extra local physics bodies. |
| `companionship.cc` | batch | `draw_player draw_load` | Exception: peer pose and its carried load follow remote state. |
| `game_draw.cc` | batch | `item.draw` | `game/loose_gear.cc:LooseGear::prepare` Unpacked equipment has a rigid body. |
| `game_draw.cc` | batch | `render_basket_set_down` | Exception: small basket at the cabin is a pickup, not a barrier. |
| `game_draw.cc` | batch | `m_places.draw` | `game/game_world.cc:MoppeGame::settle_obstacles` Dispatches loaded landscapes; additional list producers below. |
| `world_places.cc` | batch | `landscape.draw_beacons draw_hearth` | Exception: fuel and low fire rings allow stepping across. |
| `game_draw.cc` | batch | `m_places.base_landscape.draw_dynamic` | `game/trailhead_base_render.cc:sync_garage_door` Door follows the panels overhead in quarter-panel steps. Windsock and radar share their supports. |
| `game_draw.cc` | batch | `m_places.city.draw_streets m_places.lift.draw_company market::draw_visits market::draw_visits` | Exception: dispatches street, ferry and market actors, including market shadows; see individual producer policies. |
| `game_draw.cc` | batch | `draw_collection` | Exception: scaled garage display models, not driveable machines. |
| `game_draw.cc` | batch | `m_air_mail->draw` | Exception: scripted delivery shot. |
| `air_mail.cc` | batch | `render_helicopter render_sling render_ice_cream_truck render_police_car` | Exception: choreographed helicopter, line and cargo in the delivery shot. |
| `game_draw.cc` | batch | `riga::props riga::furnishings irrigation::draw irrigation::draw sand::draw sand::draw` | Exception: dispatchers for garden and play objects below, including shadows. |
| `riga_fx.cc` | batch | `render::tube render::tube dl.begin dl.sphere dl.torus dl.torus dl.sphere dl.sphere` | Exception: handheld watering can, droplets and fruit. |
| `riga_fx.cc` | batch | `draw_hammock draw_hammock` | Exception: flexible cloth uses a resting pose rather than a blocking wall. |
| `riga_fx.cc` | batch | `hola::furnishings` | `shared/riga_walk.cc:ranch` Pool rims, steps and stage. Water, dice, drinks and timers are activity details. |
| `riga_fx.cc` | batch | `grate equalizer tomatoes` | Exception: grill fittings, music display and soft plants. |
| `shared/irrigation_draw.cc` | batch | `art::cover art::handle art::dishes art::hose` | Exception: movable fittings, tableware and flexible hose; fixed table and taps belong to Riga walkways. |
| `shared/irrigation_draw.cc` | batch | `art::damp art::pool art::water art::crowns` | Exception: wetness, water and splashes. |
| `shared/sand_play_draw.cc` | batch | `detail::ground_patch detail::bed detail::gravel detail::draw_digger` | `shared/sand_digger.cc:obstacles` Tray rim, mean sand level and parked digger. Individual grains use the sand simulation. |
| `shared/sand_play_draw.cc` | batch | `detail::castle` | Exception: soft sand towers inside the tray yield underfoot. The tray supplies the walking surface. |
| `shared/sand_play_draw.cc` | batch | `detail::pail detail::spoon detail::grains detail::cursor` | Exception: toy tools, sand particles and aiming aid. |
| `shared/sand_play_draw.cc` | batch | `country::draw country::model country::draw` | Exception: tabletop course with its own miniature simulation. |
| `shared/little_country_draw.cc` | mesh_at | `baked` | Exception: miniature scenery in the sand tray. |
| `game_draw.cc` | batch | `render_vehicle` | Exception: miniature bikes on the tabletop course. |
| `market_render.cc` | batch | `render_walker serve parcel parcel draw_gifts` | Exception: visiting actors, meals and small exchanges follow scripted poses. |
| `market_render.cc` | batch | `block crate fireside render_pickup block block crate crate` | `game/market_render.cc:Obstacles::sync` Stands, stools, boards and resting cargo. Visiting pickups use traffic. |
| `market_render.cc` | batch | `grocer::scale sign returns awning crate` | Exception: stall-mounted fittings, shade and merchandise, not freestanding walls. |

## Players and machines

The physical body is for the machine, not each moving part. An owner here
does not promise that a rotor, extended crane or open door sweeps a shape.
The body mapping is in `moppe/shared/machines.inc`.

| File | Kind | Sites | Contact owner or reason |
|---|---|---|---|
| `player_render.cc` | batch | `draw_fleet` | `game/game_session_vehicles.cc:solve_fleet` Local machines share the physics step. |
| `player_render.cc` | batch | `figure::draw figure::draw render_walker` | `mov/character.cc:Character::slide` Capsule rather than limbs. Seated poses follow the seat. |
| `shared/figure.cc` | mesh_at | `sphere sphere` | Exception: fitted avatar details move with the figure. |
| `player_render.cc` | batch | `render_glider` | `mov/glider.cc:Glider::update` Flight and landing. |
| `glider_render.cc` | mesh | `meshes.glider meshes.tether` | `mov/glider.cc:Glider::sweep` Sail, rigging and pilot move together; tether is flexible. |
| `player_render.cc` | batch | `render_pogo` | `mov/pogo.cc:Pogo::update` Ground and obstacle response. |
| `player_render.cc` | batch | `render_parachute` | `mov/parachute.cc:Parachute::update` Landing, not independent canopy contact. |
| `player_render.cc` | batch | `render_sling draw_fire_hose` | Exception: flexible lines are not rigid obstacles. |
| `player_render.cc` | batch | `draw_heli_bucket render_harvester_timber` | `game/work_equipment.cc:GameSession::sync_work_equipment` Moving bucket and held stem. |
| `player_render.cc` | batch | `draw_hammock draw_hearth draw_pan` | Exception: resting cloth and low camp cooking items allow traversal. |
| `player_render.cc` | batch | `render_spoon market::serve render_canteen player_drawing::pour render_basket_set_down render_basket_set_down render_pick` | Exception: hand props, pouring and small foraging pickups. |
| `player_render.cc` | batch | `blob.draw blob.draw blob.draw blob.draw blob.under_walker blob.under_walker` | Exception: projected shadows. |
| `fleet_render.cc` | batch | `render_vehicle render_mountain_bike render_long_john` | `mov/rigid_bike.cc:RigidBike::set_trunks` Three bicycle/moped rigs. |
| `vehicle_render.cc` | mesh_at | `mesh mesh` | `mov/rigid_bike.cc:RigidBike::set_trunks` Bike parts and variants. |
| `vehicle_render.cc` | mesh_at | `bike_meshes(r).helmet bm.helmet` | Exception: wearable helmet follows rider or machine. |
| `mountain_bike_render.cc` | mesh_at | `mesh` | `mov/rigid_bike.cc:RigidBike::set_trunks` Mountain bike. |
| `long_john_render.cc` | mesh_at | `mesh` | `mov/rigid_bike.cc:RigidBike::set_trunks` Cargo bike. |
| `fleet_render.cc` | batch | `render_snowmobile render_fire_truck render_harvester render_caddy render_pickup render_rally_car render_police_car render_garbage_truck render_school_bus render_crane_truck render_timber_truck render_monster_truck render_ice_cream_truck render_jeep` | `mov/car.cc:Car::set_trunks` Road vehicle rigs, including tracked variants. |
| `car_render.cc` | mesh_at | `mesh` | `mov/car.cc:Car::set_trunks` Shared chassis and wheels on fleet vehicles. |
| `snowmobile_render.cc` | mesh | `body bars i?*right:*left track cleat glass` | `mov/car.cc:Car::set_trunks` Snowmobile chassis proxy. |
| `fire_truck_render.cc` | mesh | `meshes.turret meshes.barrel` | `game/work_equipment.cc:GameSession::sync_work_equipment` Monitor follows both yaw and pitch pivots. |
| `fun_trucks_render.cc` | mesh | `meshes.cone` | `game/work_equipment.cc:GameSession::sync_work_equipment` Three tiers follow the cone base independently of stripe rotation. |
| `harvester_render.cc` | mesh | `meshes.bogie_track meshes.bogie_wheel` | `mov/car.cc:Car::set_trunks` Harvester running gear. |
| `harvester_render.cc` | mesh | `meshes.crane_boom meshes.crane_stick meshes.harvester_head` | `game/work_equipment.cc:GameSession::sync_work_equipment` Arm and cutting head follow their working poses. |
| `work_trucks_render.cc` | mesh | `meshes.turntable meshes.boom meshes.middle meshes.tip meshes.ram meshes.rod meshes.hook meshes.rope meshes.outrigger meshes.jack` | `game/work_equipment.cc:GameSession::sync_work_equipment` Boom, hook and stabilizers push bodies without transferring reaction to the truck. Flexible line excluded. |
| `work_trucks_render.cc` | mesh | `meshes.lifter meshes.bin meshes.column meshes.boom meshes.grapple meshes.logs[i%3]` | `game/work_equipment.cc:GameSession::sync_work_equipment` Lift, bin and timber arm move independently of the chassis. |
| `fleet_render.cc` | batch | `render_tractor` | `mov/tractor.cc:Tractor::set_trunks` Tractor rig. |
| `tractor_render.cc` | mesh | `mesh` | `mov/tractor.cc:Tractor::set_trunks` Tractor parts. |
| `fleet_render.cc` | batch | `render_boat` | `mov/boat.cc:Boat::set_trunks` Powered boat. |
| `boat_render.cc` | mesh | `meshes.hull meshes.longtail meshes.propeller` | `mov/boat.cc:Boat::set_trunks` Hull proxy, not individual blades. |
| `fleet_render.cc` | batch | `render_jet_ski` | `mov/jet_ski.cc:JetSki::set_trunks` Personal watercraft. |
| `jet_ski_render.cc` | mesh | `meshes.hull meshes.bars meshes.nozzle` | `mov/jet_ski.cc:JetSki::set_trunks` Hull proxy. |
| `fleet_render.cc` | batch | `render_nasa_shuttle render_plane render_helicopter` | `mov/helicopter.cc:Helicopter::set_trunks` Flight rigs. |
| `fleet_render.cc` | mesh | `hull` | `mov/helicopter.cc:Helicopter::set_trunks` Survey spaceship. |
| `aircraft_render.cc` | mesh | `meshes.body meshes.propeller` | `mov/helicopter.cc:Helicopter::set_trunks` Plane body proxy. |
| `helicopter_render.cc` | mesh | `meshes.cyclic meshes.horizon meshes.compass meshes.body meshes.main_rotor meshes.tail_rotor` | `mov/helicopter.cc:Helicopter::set_trunks` Helicopter body, cockpit and rotor assembly. |
| `nasa_shuttle_render.cc` | mesh | `meshes.body meshes.door_l meshes.door_r meshes.arm_upper meshes.arm_lower meshes.rudder_l meshes.rudder_r meshes.elevon_l meshes.elevon_r` | `mov/helicopter.cc:Helicopter::set_trunks` Shuttle body proxy; bay arm is an attachment. |
| `nasa_shuttle_render.cc` | mesh | `meshes.nose_door_l meshes.nose_door_r meshes.main_door_l meshes.main_door_r meshes.nose_gear meshes.main_gear meshes.main_gear` | `mov/helicopter.cc:Helicopter::set_trunks` Gear and doors belong to the same shuttle. |
| `fleet_render.cc` | batch | `mesh_primitives::emit_box mesh_primitives::emit_box` | `game/fleet_render.cc:building_solids::add_collection_shelves` One board across the miniature displays. Badge lights do not need extra shapes. |
| `fleet_render.cc` | batch | `tow_rig mesh_primitives::emit_box mesh_primitives::emit_cyl_z` | `game/work_equipment.cc:GameSession::sync_work_equipment` Pickup trailer and removable load. |
| `fleet_render.cc` | batch | `draw_boarding` | Exception: boarding animation follows the machine. |
| `fleet_render.cc` | batch | `s.blob->under_tyre scene.blob->draw scene.blob->draw scene.blob->draw scene.blob->under_walker` | Exception: projected shadows. |

## Moon, wildlife and visual passes

| File | Kind | Sites | Contact owner or reason |
|---|---|---|---|
| `lunar_realm.cc` | mesh | `ch.mesh ch.mesh` | `game/lunar_realm.cc:LunarRealm::elevation_at` Lunar terrain and shadow. |
| `lunar_realm.cc` | mesh | `m_landmarks_mesh m_boulders_mesh m_landmarks_mesh m_boulders_mesh` | `game/lunar_realm.cc:LunarRealm::populate_landmarks` Separate lunar trunk field. |
| `lunar_realm.cc` | mesh | `m_earth_mesh` | Exception: Earth in the lunar sky. |
| `game_draw.cc` | batch | `sky::draw draw_nest_eggs` | Exception: birds flee and eggs are small collectibles. |
| `flock_render.cc` | batch | `swallow eagle::draw wagtail_body sandpiper::draw oystercatcher::body mallard body wings` | Exception: flock animation, not stationary obstacles. |
| `flock_render.cc` | batch | `barn_wire twig twig dl.sphere` | Exception: thin perches and mostly buried shore pebbles. |
| `hens.cc` | mesh | `mesh` | Exception: small mobile birds, not terrain blockers. |
| `animal_render.cc` | mesh | `parts[part]` | `game/animals.cc:Animals::append_bodies` Mammals use moving torso shapes. Tied stock use stall contacts. |
| `mushrooms.cc` | mesh | `tile.mesh` | Exception: pickable soft growth underfoot. |
| `star_render.cc` | mesh | `meshes.body meshes.halo` | Exception: collectible and glow, intended to pass through the player. |
| `game_draw.cc` | batch | `m_blob.draw firefighting.wildfire.draw_char_and_embers draw_ice_trail draw_skate_shadow draw_dust sky::draw_wakes draw_fishing_rings` | Exception: shadows, scorch marks, particles and water or ice traces. |
| `game_sauna.cc` | batch | `draw_sauna_water draw_sauna_effects` | Exception: liquid and steam. |
| `game_sauna.cc` | list | `m_world_dl.list()` | Exception: flush of those sauna effects. |
| `boat_render.cc` | list | `m_dl` | Exception: wake foam. |
| `dust_render.cc` | list | `scratch` | Exception: transient particles. |
| `scan.cc` | list | `m_dl` | Exception: survey visualization. |
| `sprites.cc` | list | `dl` | Exception: billboard effects such as smoke and glows. |
| `testbed.cc` | list | `m_list` | Exception: developer renderer test, no playable scene. |

## Dedicated rendering passes

| File | Kind | Sites | Contact owner or reason |
|---|---|---|---|
| `render/renderer.hh` | pass | `forest` | `game/forest.cc:trunk_of` Woody trunks and fallen logs, not soft understory. |
| `render/renderer.hh` | pass | `boulders` | `game/boulders.cc:boulder_collider` Rounded stones and tilted ledges. |
| `render/renderer.hh` | pass | `terrain` | `mov/ground_patch.cc:b3CreateHeightFieldShape` Heightfield and surface probes. |
| `render/renderer.hh` | pass | `sky undergrowth falling_leaves` | Exception: atmosphere, soft vegetation and drifting leaves. |
| `render/renderer.hh` | pass | `ocean waterfalls` | Exception: water uses swimming, buoyancy and flow instead of solid surfaces. |
| `render/renderer.hh` | pass | `model_glass world_text world_labels` | Exception: transparent pass and lettering on shapes submitted above. |

## Scope of the check

This is a source inventory, not a physics test. It checks direct calls to
`draw_mesh`, `draw_mesh_at` and `draw_list` in game and shared C++ sources,
plus calls passing the world or shadow list and selected downstream
dispatchers (`DISPATCH` in the tool). It checks that a named owner occurs
in the indicated source outside comments and ordinary strings. It cannot
prove the owner is called or that the shape fits, blocks every mover, or
stays aligned after an edit. Review placement and test actual contacts.

The unit is a call site, not each instance, model, triangle or helper
inside an existing mesh. The scanner is lexical: new aliases, macros,
complex argument expressions and other submission APIs can escape it.
When introducing a new dispatcher, extend the scan as well as this table.
Dedicated non-HUD `draw_` passes are checked at the renderer interface,
not per instance or backend. See the [world collision inventory](world-collision.md)
for Blender assets and the combined `make check-collision` check.
