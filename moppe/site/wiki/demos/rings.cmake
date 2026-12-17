target_link_libraries(wiki PRIVATE nanoarrow::nanoarrow)
target_sources(wiki PRIVATE
  ${PROJECT_SOURCE_DIR}/moppe/game/terrain.cc
  ${PROJECT_SOURCE_DIR}/moppe/terrain/readings.cc
  ${PROJECT_SOURCE_DIR}/moppe/terrain/tile_refinement.cc)
