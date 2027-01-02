# Source composition.
#
# Split where a second consumer needs a smaller part of the engine.
# Each component has one owner even if the build includes the game, its
# headless tests, the terrain tools and the interactive flight bench.

set(MOPPE_FORMATION_SOURCES
  moppe/map/formation.cc
  moppe/terrain/noise.cc
  moppe/terrain/drainage.cc
  moppe/terrain/fractional_drainage.cc
  moppe/terrain/flood.cc
  moppe/terrain/geological.cc
  moppe/terrain/glacial_process.cc
  moppe/terrain/lithology.cc
  moppe/terrain/sediment_transport.cc
  moppe/terrain/stream_power_evolution.cc
  moppe/terrain/world_recipe.cc
)

set(MOPPE_HIKER_SOURCES
  moppe/mov/character.cc
  moppe/mov/trunk_field.cc
  moppe/shared/walker.cc
  moppe/shared/walker_water.cc
  moppe/shared/physiology.cc
  moppe/shared/avatar.cc
  moppe/shared/cloth.cc
  moppe/shared/garments.cc
  moppe/shared/customization.cc
  moppe/shared/figure.cc
  moppe/shared/gardener.cc
  moppe/shared/figure_detail.cc
  moppe/shared/frame_view_walker.cc
  moppe/shared/fishing.cc
)

set(MOPPE_RENDER_SOURCES
  moppe/render/mesh_occlusion.cc
  moppe/render/flower_meshes.cc
  moppe/render/foliage_atlas.cc
  moppe/render/ground_detail.cc
  moppe/render/slug.cc
  moppe/render/text.cc
  moppe/render/texture_mips.cc
  moppe/render/crown_atlas.cc
  moppe/render/tree_archetypes.cc
  moppe/render/truetype.cc
)

set(MOPPE_TERRAIN_SOURCES
  moppe/terrain/readings.cc
  moppe/terrain/river.cc
  moppe/terrain/channel.cc
  moppe/terrain/glacial.cc
  moppe/terrain/waterline.cc
  moppe/terrain/tile_refinement.cc
  moppe/terrain/trail.cc
  moppe/terrain/roads.cc
  moppe/terrain/road_formation.cc
  moppe/terrain/road_surface.cc
  moppe/terrain/roadbed.cc
  moppe/terrain/road_crossings.cc
  moppe/terrain/site_earthworks.cc
  moppe/terrain/route_graph.cc
  moppe/terrain/road_alignment.cc
  moppe/terrain/moisture.cc
  moppe/terrain/watercourse.cc
  moppe/terrain/river_surface.cc
  moppe/terrain/channel_beds.cc
  moppe/terrain/downhill.cc
  moppe/terrain/rock_shelves.cc
)

set(MOPPE_WORLD_SOURCES
  moppe/game/place_names.cc
  moppe/game/generated_world.cc
  moppe/game/disturbance.cc
  moppe/game/world_cache.cc
  moppe/game/land.cc
  moppe/game/forest_plan.cc
  moppe/game/forest_recruitment.cc
  moppe/game/relief_map.cc
)

set(MOPPE_SIMULATION_SOURCES
  moppe/mov/glider.cc
  moppe/mov/parachute.cc
  moppe/mov/pogo.cc
  moppe/mov/helicopter.cc
  moppe/mov/hull_water.cc
  moppe/mov/boat.cc
  moppe/mov/jet_ski.cc
  moppe/mov/tractor.cc
  moppe/game/game_session.cc
  moppe/game/game_session_body.cc
  moppe/game/play_director.cc
  moppe/game/cruise_camera.cc
  moppe/game/adventure_camera.cc
  moppe/game/game_session_bike.cc
  moppe/game/game_session_camera.cc
  moppe/game/game_session_reach.cc
  moppe/game/game_session_vehicles.cc
  moppe/game/surroundings.cc
  moppe/game/rescue.cc
  moppe/game/sling.cc
  moppe/game/crane_truck.cc
  moppe/game/stars.cc
  moppe/game/dust.cc
  moppe/game/snow.cc
  moppe/game/ice_trail.cc
  moppe/game/water_spray.cc
  moppe/game/walker_world.cc
)

set(MOPPE_SCENE_SOURCES
  moppe/game/graphics_settings.cc
  moppe/game/launch_options.cc
  moppe/game/frame_view.cc
  moppe/game/weather.cc
  moppe/game/surface_presentation.cc
  moppe/game/water_presentation.cc
  moppe/game/shore_surf.cc
  moppe/game/waterfall_surface.cc
  moppe/game/bridge_render.cc
  moppe/game/tunnel_render.cc
  moppe/game/cinematic_flight.cc
  moppe/game/opening.cc
  moppe/game/cairn.cc
  moppe/game/convivial_places.cc
  moppe/game/kiosk_map.cc
  moppe/game/places.cc
  moppe/game/directions.cc
  moppe/game/fingerposts.cc
  moppe/game/bus.cc
  moppe/game/bus_render.cc
  moppe/game/walker_render.cc
  moppe/game/animal_render.cc
  moppe/game/hens.cc
  moppe/game/blob_shadow.cc
  moppe/game/sprites.cc
  moppe/game/glider_render.cc
  moppe/game/parachute_render.cc
  moppe/game/fire_hose.cc
  moppe/game/fire_hose_render.cc
  moppe/game/fire_truck.cc
  moppe/game/heli_bucket_render.cc
  moppe/game/heli_bucket.cc
  moppe/game/fire_truck_render.cc
  moppe/game/demo_staging.cc
  moppe/game/staging_lane.cc
  moppe/game/equipment_step.cc
  moppe/game/harvester_render.cc
  moppe/game/pickup_render.cc
  moppe/game/rally_car_render.cc
  moppe/game/police_car_render.cc
  moppe/game/work_trucks_render.cc
  moppe/game/aircraft_render.cc
  moppe/game/nasa_shuttle_render.cc
  moppe/game/lunar_realm.cc
  moppe/game/phone.cc
  moppe/game/programming_terminal.cc
  moppe/game/arcade.cc
  moppe/game/fun_trucks_render.cc
  moppe/game/trailhead_base.cc
  moppe/game/trailhead_base_render.cc
  moppe/game/rescue_cutscene.cc
  moppe/game/air_mail.cc
  moppe/game/pogo_render.cc
  moppe/game/water_cannon.cc
  moppe/game/wildfire.cc
  moppe/game/world_ground.cc
  moppe/game/way_back.cc
  moppe/game/car_render.cc
  moppe/game/jeep_render.cc
  moppe/game/helicopter_render.cc
  moppe/game/boat_render.cc
  moppe/game/jet_ski_render.cc
  moppe/game/snowmobile_render.cc
  moppe/game/tractor_render.cc
  moppe/game/caddy_render.cc
  moppe/game/mountain_bike_render.cc
  moppe/game/long_john_render.cc
  moppe/game/vehicle_render.cc
  moppe/game/scene_lights.cc
  moppe/game/customizer.cc
  moppe/game/ground_marks.cc
  moppe/game/hud.cc
  moppe/game/action_wheel.cc
  moppe/game/interaction.cc
  moppe/game/trip_planner.cc
  moppe/game/water_route.cc
  moppe/game/route_moments.cc
  moppe/game/letters.cc
  moppe/game/letter_camera.cc
  moppe/game/letter_hud.cc
  moppe/game/notebook.cc
  moppe/game/world_survey.cc
  moppe/game/map_sheet.cc
  moppe/game/map_vectors.cc
  moppe/game/map_ground.cc
  moppe/game/navigator.cc
  moppe/game/forest.cc
  moppe/game/boulders.cc
  moppe/game/river_stones.cc
  moppe/game/mushrooms.cc
  moppe/game/animals.cc
  moppe/game/flocks.cc
  moppe/game/flock_render.cc
  moppe/game/waterfowl.cc
  moppe/game/eagle.cc
  moppe/game/eagle_render.cc
  moppe/game/camp.cc
  moppe/game/scan.cc
  moppe/game/affordances.cc
  moppe/game/fleet_render.cc
  moppe/game/machine_controls.cc
  moppe/game/companion.cc
  moppe/game/companion_wire.cc
  moppe/game/companion_link.cc
  moppe/game/companion_transport.cc
  moppe/game/world_audit.cc
  moppe/game/station_render.cc
  moppe/game/railway.cc
  moppe/game/rail_route.cc
  moppe/game/lift_bridge.cc
  moppe/game/alpine_city.cc
  moppe/game/train_model.cc
  moppe/game/field_guide.cc
  moppe/game/trail_drive.cc
  moppe/game/car_turn.cc
  moppe/game/structure_shading.cc
  moppe/game/star_render.cc
  moppe/game/dust_render.cc
  moppe/game/ice_render.cc
  moppe/game/water_spray_render.cc
)
if(APPLE)
  list(APPEND MOPPE_SCENE_SOURCES moppe/game/companion_relay_apple.mm)
  set_source_files_properties(moppe/game/companion_relay_apple.mm PROPERTIES
    COMPILE_OPTIONS "-fobjc-arc"
    SKIP_UNITY_BUILD_INCLUSION ON)
endif()

set(MOPPE_ENGINE_SOURCES
  moppe/game/world_places.cc
  ${MOPPE_SIMULATION_SOURCES}
  ${MOPPE_SCENE_SOURCES}
  moppe/game/companionship.cc
  moppe/game/demo_pilot.cc
  moppe/game/parking.cc
  moppe/game/player_render.cc
  moppe/game/boarding.cc
  moppe/game/sky_clock.cc
  moppe/game/terrain.cc
  moppe/game/sauna.cc
  moppe/game/sauna_room.cc
  moppe/game/sauna_visit.cc
  moppe/game/sauna_site.cc
  moppe/game/sauna_model.cc
  moppe/game/sauna_fx.cc
  moppe/game/sauna_pack.cc
  moppe/game/sauna_ladder.cc
  moppe/game/sauna_pour.cc
  moppe/game/sauna_seat.cc
  moppe/game/sauna_view.cc
  moppe/game/sauna_peers.cc
  moppe/game/sauna_stove.cc
  moppe/game/riga_sites.cc
  moppe/game/riga_landscape.cc
  moppe/game/riga_play.cc
  moppe/game/hola_play.cc
  moppe/game/yard.cc
  moppe/game/riga_fx.cc
  moppe/game/irrigation_play.cc
  moppe/game/loose_gear.cc
  moppe/game/site_trail.cc
  moppe/game/shore_plan.cc
  moppe/game/tree_bench.cc
  moppe/game/brygga_render.cc
  moppe/game/shore_repair.cc
  moppe/game/lake_route.cc
  moppe/game/boatyard.cc
  moppe/game/boatyard_render.cc
  moppe/game/skiff_pilot.cc
  moppe/game/pier_ledger.cc
  moppe/game/harbor.cc
  moppe/game/market.cc
  moppe/game/market_routes.cc
  moppe/game/market_motor.cc
  moppe/game/market_freight.cc
  moppe/game/market_ride.cc
  moppe/game/market_hall.cc
  moppe/game/market_arcade.cc
  moppe/game/market_arcade_render.cc
  moppe/game/market_walk.cc
  moppe/game/market_company.cc
  moppe/game/market_call.cc
  moppe/game/market_render.cc
  moppe/game/footfall.cc
  moppe/game/neighbours.cc
  moppe/game/basket_render.cc
  moppe/game/provisions.cc
  moppe/game/guest_book.cc
  moppe/game/cupboard.cc
  moppe/game/keeper.cc
  moppe/game/hospitality.cc
  moppe/game/trail_bridges.cc
  moppe/game/weather_roofs.cc
  moppe/game/market_turn.cc
  moppe/game/market_chart.cc
  moppe/game/tunnel_fittings.cc
  moppe/game/snapshot_note.cc
  moppe/game/trail_goals.cc
  moppe/game/work_equipment.cc
)

set(MOPPE_APPLICATION_SOURCES
  moppe/game/capture_cameras.cc
  moppe/game/frame_capture.cc
  moppe/game/game.cc
  moppe/game/game_audio.cc
  moppe/game/game_camp.cc
  moppe/game/game_map.cc
  moppe/game/game_company.cc
  moppe/game/game_draw.cc
  moppe/game/game_render.cc
  moppe/game/game_step.cc
  moppe/game/game_outings.cc
  moppe/game/game_yard.cc
  moppe/game/game_world.cc
  moppe/game/loading/arrival.cc
  moppe/game/loading/staging.cc
  moppe/game/heads_up.cc
  moppe/game/world_survey_hud.cc
  moppe/game/opening_director.cc
  moppe/game/point/point_hud.cc
  moppe/game/point/point_play.cc
  moppe/game/point/point_staging.cc
  moppe/game/studio_control.cc
  moppe/game/walk_scripts.cc
  moppe/game/seed_memory.cc
  moppe/game/world_loading.cc
  moppe/game/game_sauna.cc
  moppe/game/downhill_clock.cc
  moppe/game/market_outing.cc
  moppe/game/game_cable.cc
  moppe/game/cable_render.cc
  moppe/game/toboggan.cc
  moppe/game/toboggan_render.cc
  moppe/game/orchard_coast.cc
  moppe/game/cliff_tiles.cc
)

set(MOPPE_APPLE_COMMON_SOURCES
  moppe/platform/apple/apple_common.mm
  moppe/platform/apple/game_controller.mm
)

function(moppe_configure_code_target target)
  set(scope PRIVATE)
  if(ARGC GREATER 1)
    set(scope ${ARGV1})
  endif()
  # Public simulation and drawing signatures can borrow synchronous
  # callbacks through NXT's header-only function_ref.
  target_include_directories(${target} ${scope}
    ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/nxt/src)
  if(MOPPE_CLANG_RESOURCE_DIR)
    # signal.hh also uses SSE2 in the engine's callers.
    target_include_directories(${target} SYSTEM BEFORE ${scope}
      ${MOPPE_CLANG_RESOURCE_DIR}/include)
  endif()
  if(WIN32 AND NOT MOPPE_WINDOWS_DESKTOP)
    # MSVC's stable_sort needs aligned temporary storage for SIMD values.
    target_compile_definitions(${target} ${scope} _ENABLE_EXTENDED_ALIGNED_STORAGE)
    target_compile_definitions(${target} PRIVATE
      NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
  endif()
  # No precompiled header: with one, Emscripten's clang 23 (and the MinGW
  # build, with the same errors) no longer sees astronomy::Julian_year as a
  # unit. Unity batches already share the mp-units parse.
  target_link_libraries(${target} ${scope}
    mp-units::mp-units
    nanoarrow::nanoarrow
    box3d::box3d
    core-math)
  if(MOPPE_ENABLE_TRACY)
    target_link_libraries(${target} ${scope} Tracy::TracyClient)
  endif()
endfunction()

# Share the formatter with the atelier. Only desktop chat needs networking.
add_library(moppe-nxt STATIC nxt/src/nxtrt/format.cpp)
target_include_directories(moppe-nxt PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/nxt/src)
if((APPLE AND NOT MOPPE_MOBILE_APPLE) OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(OpenSSL 3 QUIET)
  find_package(ZLIB QUIET)
  find_path(NXT_BOOST boost/config.hpp)
  find_path(NXT_JWT jwt-cpp/traits/nlohmann-json/defaults.h)
  find_path(NXT_JSON nlohmann/json.hpp)
  if(OpenSSL_FOUND AND ZLIB_FOUND AND NXT_BOOST AND NXT_JWT AND NXT_JSON)
    add_library(moppe-nxt-net STATIC
      nxt/src/nxtrt/buffers.cpp nxt/src/nxtrt/compression.cpp
      nxt/src/nxtrt/crypto.cpp nxt/src/nxtrt/tls.cpp
      nxt/src/nxtrt/wand/kqueue.cpp nxt/src/nxt/crypto.cpp
      nxt/src/nxt/crypto/aes128gcm.cpp nxt/src/nxt/crypto/sha1.cpp
      nxt/src/nxt/crypto/sha256.cpp nxt/src/nxt/crypto/x25519.cpp
      nxt/src/nxt/tls/cert.cpp)
    target_include_directories(moppe-nxt-net PUBLIC nxt/src nxt/vendor/hub/include
      ${NXT_BOOST} ${NXT_JWT} ${NXT_JSON})
    target_link_libraries(moppe-nxt-net PUBLIC moppe-nxt OpenSSL::Crypto ZLIB::ZLIB)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
      target_compile_definitions(moppe-nxt-net PUBLIC NXTRT_DEFAULT_WAND=epoll_wand)
    endif()
  else()
    message(STATUS "Freja offline: need OpenSSL 3, zlib, Boost, jwt-cpp and nlohmann/json")
  endif()
endif()
if(MOPPE_PROFILE_ALLOCATIONS)
  if(NOT ((APPLE AND NOT MOPPE_MOBILE_APPLE) OR CMAKE_SYSTEM_NAME STREQUAL "Linux"))
    message(FATAL_ERROR "Allocation tracing requires a macOS or Linux desktop build")
  endif()
  # Only diagnostic builds replace the global allocation operators.
  target_sources(moppe-nxt PRIVATE nxt/src/nxtrt/alloc_trace.cpp)
  set_property(SOURCE moppe/platform/sdl/host.cc APPEND PROPERTY
    COMPILE_DEFINITIONS MOPPE_PROFILE_ALLOCATIONS)
endif()
set_source_files_properties(moppe/game/interaction.cc moppe/game/letters.cc
  moppe/game/flocks.cc moppe/game/flock_render.cc
  moppe/game/waterfowl.cc
  moppe/game/eagle.cc moppe/game/eagle_render.cc
  moppe/game/game.cc moppe/game/game_step.cc moppe/game/point/point_play.cc
  moppe/game/game_outings.cc
  moppe/game/trip_planner.cc moppe/game/companionship.cc
  moppe/shared/walker.cc moppe/game/play_director.cc moppe/game/cruise_camera.cc
  moppe/game/adventure_camera.cc moppe/game/world_loading.cc
  moppe/game/notebook.cc moppe/game/world_survey.cc moppe/game/game_world.cc
  moppe/game/loading/arrival.cc moppe/game/loading/staging.cc
  PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

# The renderer and the small atelier drive the same frame game. No world
# shaders, assets or engine objects are needed to exercise its rules.
add_library(moppe-frames STATIC EXCLUDE_FROM_ALL
  moppe/renderer/core/frames.cc
  moppe/renderer/core/frame_queue.cc)
target_include_directories(moppe-frames PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/nxt/src)
target_link_libraries(moppe-frames PRIVATE moppe-nxt)
if(MOPPE_ENABLE_TRACY)
  target_link_libraries(moppe-frames PRIVATE Tracy::TracyClient)
endif()

# The fingerprint and bakers take only the deterministic CPU path. Flight
# and the game can also run the same solver on a headless compute device.
function(moppe_component name)
  add_library(${name} STATIC EXCLUDE_FROM_ALL ${ARGN})
  moppe_configure_code_target(${name} PUBLIC)
endfunction()

moppe_component(moppe-storage moppe/spatial/bundle_storage.cc)
moppe_component(moppe-formation ${MOPPE_FORMATION_SOURCES})
target_link_libraries(moppe-formation PUBLIC moppe-storage)
moppe_component(moppe-evolution ${MOPPE_LOCAL_EVOLUTION_SOURCES})
target_link_libraries(moppe-evolution PUBLIC moppe-formation)
if(TARGET moppe-nhal-device)
  target_link_libraries(moppe-evolution PUBLIC moppe-nhal-device)
endif()
if(MOPPE_OROGENY_TARGET)
  add_dependencies(moppe-evolution ${MOPPE_OROGENY_TARGET})
endif()

moppe_component(moppe-surface moppe/map/surface.cc ${MOPPE_TERRAIN_SOURCES})
target_link_libraries(moppe-surface PUBLIC moppe-formation)
moppe_component(moppe-refinement moppe/terrain/fine_terrain_cache.cc)
target_link_libraries(moppe-refinement PUBLIC moppe-surface)
moppe_component(moppe-files moppe/file_output.cc moppe/work_cache.cc)
moppe_component(moppe-world ${MOPPE_WORLD_SOURCES})
target_link_libraries(moppe-world PUBLIC moppe-refinement moppe-files)

moppe_component(moppe-input moppe/platform/input.cc)
moppe_component(moppe-carpentry
  moppe/carpentry/brygga.cc
  moppe/carpentry/work_bay.cc)
moppe_component(moppe-draw
  moppe/render/draw.cc
  moppe/render/panels.cc
  moppe/render/tube.cc
  moppe/render/surface_detail.cc
  moppe/render/weave.cc)
moppe_component(moppe-hiker ${MOPPE_HIKER_SOURCES})
# Independently edited pose, customisation and capsule code.
set_target_properties(moppe-hiker PROPERTIES UNITY_BUILD OFF)
target_link_libraries(moppe-hiker PUBLIC moppe-draw PRIVATE moppe-nxt moppe-storage)
moppe_component(moppe-car moppe/mov/car.cc moppe/mov/ground_patch.cc
  moppe/mov/rigid_bike.cc moppe/mov/vehicle.cc moppe/game/chase_camera.cc
  moppe/game/machine.cc moppe/game/road_controls.cc)
target_link_libraries(moppe-car PUBLIC moppe-hiker moppe-refinement)
moppe_component(moppe-render ${MOPPE_RENDER_SOURCES})
target_link_libraries(moppe-render PUBLIC moppe-draw moppe-surface)

# Common controls and site readings, independent of either application.
moppe_component(moppe-shared
  moppe/shared/action_wheel.cc
  moppe/shared/wheel_face.cc
  moppe/shared/cursor.cc
  moppe/shared/daylight.cc
  moppe/shared/map_projection.cc
  moppe/shared/model_mesh.cc
  moppe/shared/site_frame.cc
  moppe/shared/waterworks.cc
  moppe/shared/yard.cc)
target_link_libraries(moppe-shared PUBLIC moppe-render moppe-input moppe-hiker)

# Both applications walk, furnish and water a yard. Only Moppe needs
# world generation, the vehicle fleet, session and HUD.
moppe_component(moppe-yard
  atelier/tree.cc
  moppe/gfx/tga.cc
  moppe/shared/atmosphere.cc
  moppe/shared/boarding_pose.cc
  moppe/shared/building_materials.cc
  moppe/shared/building_render.cc
  moppe/shared/irrigation.cc
  moppe/shared/irrigation_draw.cc
  moppe/shared/lawn.cc
  moppe/shared/little_country.cc
  moppe/shared/little_country_draw.cc
  moppe/shared/riga_walk.cc
  moppe/shared/sand_play.cc
  moppe/shared/sand_play_draw.cc
  moppe/shared/sand_digger.cc
  moppe/shared/sand_digger_draw.cc
  moppe/shared/tiled_texture.cc
  moppe/shared/video.cc)
target_link_libraries(moppe-yard PUBLIC moppe-shared moppe-files)

add_library(moppe-headless OBJECT EXCLUDE_FROM_ALL moppe/platform/headless.cc)
moppe_configure_code_target(moppe-headless)
target_compile_definitions(moppe-headless PRIVATE
  MOPPE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

add_library(moppe-engine STATIC ${MOPPE_ENGINE_SOURCES})
moppe_configure_code_target(moppe-engine PUBLIC)
add_library(moppe-freja STATIC moppe/game/freja.cc)
target_include_directories(moppe-freja PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
if(TARGET moppe-nxt-net)
  target_link_libraries(moppe-freja PRIVATE moppe-nxt-net)
  target_compile_definitions(moppe-freja PRIVATE MOPPE_NATIVE_FREJA)
endif()
target_link_libraries(moppe-engine PUBLIC
  moppe-evolution moppe-world moppe-yard moppe-carpentry moppe-car
  PRIVATE moppe-nxt moppe-freja)
if(APPLE)
  target_link_libraries(moppe-engine PRIVATE "-framework Foundation")
elseif(WIN32)
  target_link_libraries(moppe-engine PRIVATE ws2_32 iphlpapi)
endif()

# The application shell is also the entry to the headless core probe.
# Host-specific defaults stay in main.cc.
moppe_component(moppe-game ${MOPPE_APPLICATION_SOURCES})
target_link_libraries(moppe-game PUBLIC moppe-engine PRIVATE moppe-nxt)

# The PNG identifies the exact game revision even in an incremental build.
set(snapshot_header "${CMAKE_CURRENT_BINARY_DIR}/capture/snapshot_build.hh")
add_custom_target(moppe-snapshot-build
  COMMAND "${CMAKE_COMMAND}" "-DHEADER=${snapshot_header}" "-DVERSION=${MOPPE_VERSION}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/SnapshotBuild.cmake"
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
  BYPRODUCTS "${snapshot_header}" VERBATIM)
add_dependencies(moppe-game moppe-snapshot-build)
target_include_directories(moppe-game PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/capture")
