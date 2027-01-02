# Tests are configured for IDEs and CTest, but excluded from the default build.
# The rules can also run headless, without game assets, SDL or a GPU.
if(BUILD_TESTING AND NOT MOPPE_MOBILE_APPLE)
  add_library(moppe-runtime-checks OBJECT EXCLUDE_FROM_ALL
    tests/test_main.cc tests/runtime/decision_test.cc
    tests/game/dawn_vote_test.cc
    tests/runtime/process_test.cc tests/render/frames_test.cc
    tests/render/pass_protocol_test.cc)
  target_include_directories(moppe-runtime-checks PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/nxt/src)
  target_link_libraries(moppe-runtime-checks PUBLIC moppe-frames)
  if(MOPPE_PROFILE_ALLOCATIONS)
    target_compile_definitions(moppe-runtime-checks PRIVATE MOPPE_PROFILE_ALLOCATIONS)
  endif()
  add_executable(moppe-runtime-tests EXCLUDE_FROM_ALL)
  target_link_libraries(moppe-runtime-tests PRIVATE moppe-runtime-checks)

  add_executable(moppe-tests EXCLUDE_FROM_ALL
    tests/mat4_test.cc
    tests/carpentry/brygga_test.cc
    tests/carpentry/work_bay_test.cc
    tests/quaternion_test.cc
    tests/units_test.cc
    tests/pacioli_test.cc
    tests/lavoir/buffer_test.cc
    tests/lavoir/wave_test.cc
    tests/spatial/bundle_test.cc
    tests/spatial/bundle_storage_test.cc
    tests/spatial/footprint_test.cc
    tests/spatial/search_test.cc
    tests/terrain/domain_test.cc
    tests/terrain/dual_contour_test.cc
    tests/terrain/geological_test.cc
    tests/terrain/lithology_test.cc
    tests/terrain/lowest_ready_test.cc
    tests/terrain/world_recipe_test.cc
    tests/terrain/readings_test.cc
    tests/terrain/drainage_test.cc
    tests/terrain/fractional_drainage_test.cc
    tests/terrain/river_test.cc
    tests/terrain/channel_test.cc
    tests/terrain/glacial_test.cc
    tests/terrain/flood_test.cc
    tests/terrain/waterline_test.cc
    tests/terrain/sediment_transport_test.cc
    tests/terrain/stream_power_evolution_test.cc
    tests/terrain/tile_refinement_test.cc
    tests/terrain/glacier_tongue.cc
    tests/terrain/trail_test.cc
    tests/terrain/roads_test.cc
    tests/terrain/route_graph_test.cc
    tests/terrain/moisture_test.cc
    tests/terrain/watercourse_test.cc
    tests/game/game_state_test.cc
    tests/game/play_director_test.cc
    tests/game/cruise_camera_test.cc
    tests/game/adventure_camera_test.cc
    tests/game/cursor_test.cc
    tests/game/ground_marks_test.cc
    tests/game/land_test.cc
    tests/game/relief_map_test.cc
    tests/game/fingerposts_test.cc
    tests/game/walker_test.cc
    tests/game/cloth_test.cc
    tests/game/figure_test.cc
    tests/game/gardener_test.cc
    tests/game/action_pose_test.cc
    tests/game/garments_test.cc
    tests/game/frame_view_test.cc
    tests/game/boarding_test.cc
    tests/game/hud_test.cc
    tests/game/terrain_test.cc
    tests/mov/trunk_field_test.cc
    tests/mov/rigid_bike_test.cc
    tests/mov/jeep_test.cc
    tests/mov/helicopter_test.cc
    tests/mov/boat_test.cc
    tests/mov/jet_ski_test.cc
    tests/mov/tractor_test.cc
    tests/mov/caddy_test.cc
    tests/mov/glider_test.cc
    tests/mov/pogo_parachute_test.cc
    tests/game/input_frame_test.cc
    tests/game/interaction_test.cc
    tests/game/letters_test.cc
    tests/game/launch_options_test.cc
    tests/game/simulation_clock_test.cc
    tests/game/chase_camera_test.cc
    tests/game/generated_world_test.cc
    tests/game/world_audit_test.cc
    tests/game/waterfall_surface_test.cc
    tests/game/shore_surf_test.cc
    tests/game/forest_test.cc
    tests/game/landscape_stream_test.cc
    tests/game/boulders_test.cc
    tests/game/river_stones_test.cc
    tests/game/mushrooms_test.cc
    tests/game/animals_test.cc
    tests/game/hens_test.cc
    tests/game/camp_test.cc
    tests/game/places_test.cc
    tests/game/bridge_render_test.cc
    tests/game/bus_test.cc
    tests/game/fishing_test.cc
    tests/game/companion_test.cc
    tests/game/phone_test.cc
    tests/game/programming_terminal_test.cc
    tests/game/wildfire_test.cc
    tests/game/rescue_base_test.cc
    tests/game/rescue_test.cc
    tests/game/daylight_test.cc
    tests/game/weather_test.cc
    tests/game/cinematic_flight_test.cc
    tests/game/opening_test.cc
    tests/game/customizer_test.cc
    tests/game/lunar_test.cc
    tests/map/surface_test.cc
    tests/map/water_surface_test.cc
    tests/map/terrain_generation_test.cc
    tests/render/dynamic_resolution_test.cc
    tests/render/buffer_page_test.cc
    tests/render/ground_detail_test.cc
    tests/render/weave_test.cc
    tests/render/model_glass_test.cc
    tests/startup_batch_test.cc
    tests/render/shader_units_test.cc
    tests/render/slug_test.cc
    tests/render/text_test.cc
    tests/render/tree_archetypes_test.cc
    tests/render/tube_test.cc
    tests/render/panels_test.cc
    tests/render/viewport_test.cc
    tests/render/water_flow_test.cc
    tests/game/trail_drive_test.cc
    tests/game/world_survey_test.cc
    tests/game/atlas_ride_test.cc
    tests/game/atmosphere_test.cc
    tests/game/sauna_test.cc
    tests/game/sauna_site_test.cc
    tests/game/sauna_pack_test.cc
    tests/game/sauna_pour_test.cc
    tests/game/sauna_ladder_test.cc
    tests/game/sauna_seat_test.cc
    tests/game/sauna_fx_test.cc
    tests/game/sauna_peers_test.cc
    tests/game/sauna_room_test.cc
    tests/game/sauna_stove_test.cc
    tests/game/riga_play_test.cc
    tests/game/riga_sites_test.cc
    tests/game/riga_walk_test.cc
    tests/game/sand_play_test.cc
    tests/game/irrigation_test.cc
    tests/game/physiology_test.cc
    tests/game/body_test.cc
    tests/game/sprites_test.cc
    tests/game/sand_digger_test.cc
    tests/game/demo_test.cc
    tests/game/downhill_test.cc
    tests/game/toboggan_test.cc
    tests/game/water_spray_test.cc
    tests/file_output_test.cc
    tests/work_cache_test.cc
    tests/game/tiled_texture_test.cc
    tests/terrain/downhill_test.cc
    tests/game/lake_route_test.cc
    tests/game/harbor_test.cc
    tests/game/market_routes_test.cc
    tests/game/market_motor_test.cc
    tests/game/guest_book_test.cc
    tests/game/neighbours_test.cc
    tests/game/tunnel_render_test.cc
    tests/game/snapshot_note_test.cc
    tests/game/convivial_places_test.cc
  )
  if(MOPPE_PROFILE_ALLOCATIONS)
    target_sources(moppe-tests PRIVATE tests/game/frame_storage_test.cc)
    set_source_files_properties(
      tests/game/frame_storage_test.cc tests/game/irrigation_test.cc PROPERTIES
      COMPILE_DEFINITIONS MOPPE_PROFILE_ALLOCATIONS
      INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/nxt/src"
      SKIP_UNITY_BUILD_INCLUSION ON)
  endif()
  # The atlas smoke test drives the application shell on a synthetic world.
  # Keep the host stubs and game.hh out of the other tests' unity batches.
  set_source_files_properties(tests/game/atlas_ride_test.cc PROPERTIES
    INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/nxt/src"
    SKIP_UNITY_BUILD_INCLUSION ON)
  target_link_libraries(moppe-tests PRIVATE moppe-game moppe-runtime-checks)
  target_compile_definitions(moppe-tests PRIVATE
    MOPPE_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_sources(moppe-tests PRIVATE tests/terrain/local_evolution_test.cc
    tests/render/light_grid_test.cc
    tests/render/contact_grid_test.cc moppe/renderer/world/root_field.cc
    tests/render/near_canopy_test.cc moppe/renderer/world/near_canopy.cc
    tests/render/boulder_hull_test.cc moppe/renderer/world/boulder_hull.cc
    moppe/renderer/world/boulder_field.cc
    tests/render/motion_history_test.cc
    tests/render/road_buckets_test.cc
    tests/render/tread_tiles_test.cc
    tests/render/ray_geometry_test.cc moppe/renderer/core/ray_geometry.cc)
  set_source_files_properties(tests/render/boulder_hull_test.cc
    moppe/renderer/world/root_field.cc
    tests/render/near_canopy_test.cc moppe/renderer/world/near_canopy.cc
    moppe/renderer/world/boulder_hull.cc moppe/renderer/world/boulder_field.cc
    tests/render/ray_geometry_test.cc
    moppe/renderer/core/ray_geometry.cc PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
  if(MOPPE_HAS_VULKAN)
    target_sources(moppe-tests PRIVATE tests/render/vulkan_buffer_test.cc)
    set_source_files_properties(tests/render/vulkan_buffer_test.cc
      PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
  endif()
  if(MOPPE_OROGENY_BACKEND)
    add_dependencies(moppe-tests ${MOPPE_OROGENY_TARGET})
    target_sources(moppe-tests PRIVATE tests/terrain/orogeny_dispatch_test.cc)
    set_source_files_properties(tests/render/shader_units_test.cc
      tests/terrain/orogeny_dispatch_test.cc
      PROPERTIES
        SKIP_UNITY_BUILD_INCLUSION ON
        INCLUDE_DIRECTORIES "${MOPPE_NHAL_OROGENY}"
        OBJECT_DEPENDS "${MOPPE_NHAL_OROGENY}/orogeny_reflection.hh")
  endif()
  if(APPLE)
    target_sources(moppe-tests PRIVATE moppe/platform/apple/game_controller.mm)
    target_link_libraries(moppe-tests PRIVATE moppe-apple-test)
    moppe_configure_apple_target(moppe-tests)
    target_sources(moppe-tests PRIVATE
      atelier/embedding.cc
      atelier/hex_sheet.cc
      atelier/tree_embedding.cc
      tests/atelier/bundle_test.cc
      tests/atelier/embedding_test.cc
      tests/atelier/hex_sheet_test.cc
      tests/atelier/tree_test.cc)
  else()
    target_link_libraries(moppe-tests PRIVATE moppe-headless)
  endif()
  if(TARGET garden-core)
    target_sources(moppe-tests PRIVATE garden/test.cc garden/digger_test.cc
      garden/outline_test.cc garden/existing_test.cc garden/scene_test.cc
      garden/survey_test.cc garden/estate_drive_test.cc
      garden/bike_drive_test.cc
      garden/calendar_test.cc garden/project_test.cc garden/arrangement_test.cc
      garden/plumbing_test.cc garden/selection_test.cc garden/reference_test.cc)
    target_link_libraries(moppe-tests PRIVATE garden-core)
  endif()
  add_test(NAME moppe-tests COMMAND moppe-tests)
endif()
