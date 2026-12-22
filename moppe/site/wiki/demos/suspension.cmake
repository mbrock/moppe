target_link_libraries(wiki PRIVATE box3d::box3d nanoarrow::nanoarrow moppe-nxt)
target_include_directories(wiki PRIVATE ${PROJECT_SOURCE_DIR}/nxt/src)
target_sources(wiki PRIVATE
  ../../mov/character.cc
  ../../mov/trunk_field.cc
  ../../mov/rigid_bike.cc
  ../../mov/ground_patch.cc
  ../../map/surface.cc
  ../../terrain/road_crossings.cc
  ../../terrain/road_surface.cc
  ../../terrain/roadbed.cc
  ../../terrain/site_earthworks.cc
  ../../terrain/fine_terrain_cache.cc
  ../../shared/walker.cc)
