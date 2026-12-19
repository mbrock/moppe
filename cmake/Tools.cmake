# Developer tools for inspecting and iterating on terrain generation.
if(MOPPE_BUILD_DEVELOPER_TOOLS AND NOT MOPPE_MOBILE_APPLE)
  add_executable(terrain-orogeny-benchmark EXCLUDE_FROM_ALL
    moppe/terrain/orogeny_benchmark.cc)
  target_link_libraries(terrain-orogeny-benchmark PRIVATE moppe-world moppe-evolution)

  add_executable(terrain-trail-soak EXCLUDE_FROM_ALL
    moppe/terrain/trail_soak.cc)
  target_link_libraries(terrain-trail-soak PRIVATE moppe-world)

  add_executable(terrain-cache-bake EXCLUDE_FROM_ALL
    moppe/terrain/cache_bake.cc)
  target_link_libraries(terrain-cache-bake PRIVATE moppe-world)

  # Optional base relief and forest maps from a finished, graded world.
  add_executable(world-raster-bake EXCLUDE_FROM_ALL
    moppe/game/raster_bake.cc)
  target_link_libraries(world-raster-bake PRIVATE moppe-engine moppe-headless)

  # A recipe's land as the game makes it, under its land file name
  # (tools/bake-land, tools/publish-land).
  add_executable(land-bake EXCLUDE_FROM_ALL
    moppe/terrain/land_bake.cc)
  target_link_libraries(land-bake PRIVATE moppe-world)

  # A hash after every generation stage and geological step, for comparing
  # builds and machines line by line.
  add_executable(world-fingerprint EXCLUDE_FROM_ALL
    moppe/terrain/world_fingerprint.cc)
  target_link_libraries(world-fingerprint PRIVATE moppe-world)
  if(WIN32)
    target_link_libraries(world-fingerprint PRIVATE psapi)
    target_link_libraries(terrain-orogeny-benchmark PRIVATE psapi)
  endif()

  # Where each river's water stands and where it runs dry.
  add_executable(river-census EXCLUDE_FROM_ALL
    moppe/terrain/river_census.cc)
  target_link_libraries(river-census PRIVATE moppe-world)

  # High-resolution shaded topographic map exporter (tools/export-map).
  add_executable(map-export EXCLUDE_FROM_ALL
    moppe/game/map_export.cc)
  target_link_libraries(map-export PRIVATE moppe-world)

  # Stage 2 convivial route network simulation lab (RFC-016).
  add_executable(route-lab EXCLUDE_FROM_ALL
    moppe/terrain/route_lab.cc)
  target_link_libraries(route-lab PRIVATE moppe-world)
endif()
