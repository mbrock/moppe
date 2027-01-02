# World collision inventory

Static objects go into `mov::TrunkField` once at placement, never per draw.
The walker and camera query its resident cells. Vehicle and loose-gear
ground patches copy nearby shapes. Walkable decks also carry ground friction.
Trees use streamed trunk capsules (branches and leaves bend); boulders use
rounded proxies for the large stones. Small gravel is surface detail.
Fingerposts use the planted square shaft and each board's measured span.
The box ends halfway into the tapered arrowhead.
See [procedural draws](world-draws.md) for non-Blender geometry and effects.

`tools/figure/export_model.py` writes `<model>_solids.hh` for new rigid
assets. Place each assembly with `place_solids (name_model::part_solids,
frame, boxes)` and publish the boxes alongside the site's existing ones.
Use the mesh's rigid frame. Each Blender child contributes a box in assembly
coordinates. Supply a low-detail `_far` assembly to combine trim, retain
doorways and limit shape count. Mark walkable slabs with `moppe_floor`.
Collision stays fixed when the camera changes detail levels. The bus shelter
uses this path for its pad, posts, walls, seat and pitched roof. Its old
row of fat capsules filled windows and left gaps at the corners.

`make check-collision` rejects a missing or stale collision export, an
unplaced assembly, a missing owner below or an unclassified draw. It checks
registration in source, not runtime coverage. Test actual sweeps across
solids and through openings. Keep existing articulated bodies and custom
site geometry in the table instead of adding overlapping static copies.

| Assets | Contact owner (path:symbol) | Scope and limits |
| --- | --- | --- |
| `bike mountain_bike long_john` | mov/rigid_bike.cc:b3CreateCapsuleShape | Chassis, rider and wheel rig. |
| `jeep caddy estate pickup fire_truck ice_cream_truck garbage_truck timber_truck school_bus police_car rally_car monster_truck crane_truck snowmobile harvester` | mov/car.cc:b3CreateHullShape | Shared chassis and running gear, not moving tools or individual trim. |
| `tractor trailer` | mov/tractor.cc:b3CreateHullShape | Separate tractor and towed bed. |
| `boat` | mov/boat.cc:b3CreateHullShape | Hull, not spray. |
| `jet_ski` | mov/jet_ski.cc:b3CreateHullShape | Hull, not spray. |
| `plane spaceship nasa_shuttle helicopter` | mov/helicopter.cc:b3CreateHullShape | Flight rig, not spinning blades. |
| `glider` | mov/glider.cc:height_above_ground | Flight clearance. |
| `hiker gardener cecilia hola marcel mbrock` | mov/character.cc:Character:: | On-foot capsule. Clothing, portraits and remote visual poses do not add a second body. |
| `farm` | game/places.cc:building_colliders | Houses and barns use solid walls, roofs and floors with open entrances. Mills and ruins use coarser proxies. |
| `city` | game/game_world.cc:city.rooms | Rooms and structural posts. Street crowds do not block narrow footpaths. |
| `bastu bastu_wood bastu_loft` | game/sauna_view.cc:sauna_obstacles | Bathhouse, landing and separately moving door leaves. |
| `riga k5_house k5_sand k5_wood k5_castle k5_digger k5_hose k5_bike k5_flags` | shared/riga_walk.cc:yard::obstacles | Site walls, fences, garden beds and movable yard props. Cloth, hose and sand use activity interactions rather than rigid walls. |
| `wayside trail_entry` | game/convivial_places.cc:publish_colliders | Sites, seats, fences and trail entrances settle against local terrain. |
| `platform` | game/railway.cc:m_platforms | Platform and stairs, clock and sign share supports. |
| `fingerpost` | game/fingerposts.cc:RoadSigns::settle_shafts | Planted shaft and measured boards. Clamps share the shaft. |
| `bus ferry` | game/bus.cc:BusLine::body | Timetabled passenger transport follows the live service. |
| `run_kiosk run_track run_station run_tow` | game/outing_obstacles.hh:toboggan_obstacles | Course, station and tow supports follow construction. |
| `run_lake run_sled run_bus` | game/game_step.cc:GameSession::sync_outing_parts | Boat hull, raft deck, sled and coach follow the ride. |
| `run_berries run_guests` | game/toboggan.cc:Toboggan::step | Guests and catches follow the outing simulation. Water and berries are not static barriers. |
| `cable_station cable_tower cable_motor` | game/outing_obstacles.hh:cable_obstacles | Static station, motor and tower supports. |
| `cable_cabin cable_cradle` | game/game_step.cc:GameSession::sync_outing_parts | Cabin and service cradle follow the line. Hangers are not separate bodies. |
| `cable_houses` | game/outing_obstacles.hh:cable_obstacles | Keeper's hut and village houses share rendered frames. |
| `cable_oskars cable_supper` | pass-through | Scripted host and supper tableau. No independent free-roam bodies. |
| `soccer` | game/alpine_city.cc:m_ball_x | Court ball uses game-specific kicks and boundaries. Leaf is an effect. |
| `target_range` | game/range_obstacles.hh:range_obstacles | Deck, cases, dials and breakable chests stay solid outside aiming mode. |
| `cow horse sheep pig roe_deer reindeer moose` | game/animals.cc:Animals::append_bodies | Moving torsos within 80 m. Tied stock use existing stall contacts. |
| `hen chick rooster` | pass-through | Small birds yield to passing travellers. |
