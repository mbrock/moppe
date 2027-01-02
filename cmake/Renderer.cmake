set(MOPPE_RENDERER_CORE_SOURCES
  moppe/renderer/core/capture_pass.cc
  moppe/renderer/core/frame_context.cc
  moppe/renderer/core/post_pass.cc
  moppe/renderer/core/indirect_pass.cc
  moppe/renderer/core/ray_geometry.cc
  moppe/renderer/core/resources.cc
  moppe/renderer/core/scene_pass.cc
  moppe/renderer/core/shadow_pass.cc
)
set(MOPPE_RENDERER_WORLD_SOURCES
  moppe/renderer/world/boulder_field.cc
  moppe/renderer/world/boulder_hull.cc
  moppe/renderer/world/boulders_pass.cc
  moppe/renderer/world/forest_pass.cc
  moppe/renderer/world/near_canopy.cc
  moppe/renderer/world/root_field.cc
  moppe/renderer/world/grass_pass.cc
  moppe/renderer/world/terrain_pass.cc
  moppe/renderer/world/water_pass.cc
  moppe/renderer/world/world_renderer.cc
)
set(MOPPE_NHAL_RENDERER_SOURCES
  ${MOPPE_RENDERER_CORE_SOURCES}
  ${MOPPE_RENDERER_WORLD_SOURCES}
)

# Luv compiles the standalone survey separately. FTLC reflects its two
# programs once, alongside the world that embeds them.
set(MOPPE_SITE_SHADERS ${CMAKE_CURRENT_BINARY_DIR}/site-shaders)
if(MOPPE_WORLD_COMPILER STREQUAL "ftlc")
  set(MOPPE_SITE_SHADERS ${MOPPE_NHAL_WORLD})
endif()
set(MOPPE_SITE_SHADER_SOURCE
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/site/shaders/genesis.lisp)
function(moppe_genesis language extension)
  if(TARGET moppe-genesis)
    return()
  endif()
  add_library(moppe-genesis STATIC EXCLUDE_FROM_ALL moppe/site/genesis.cc)
  target_include_directories(moppe-genesis PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
    PRIVATE ${MOPPE_SITE_SHADERS})
  target_link_libraries(moppe-genesis PUBLIC mp-units::mp-units)
  if(MOPPE_WORLD_COMPILER STREQUAL "ftlc")
    add_custom_target(moppe_site_shaders DEPENDS moppe_nhal_world_${language})
    add_dependencies(moppe-genesis moppe_site_shaders)
    return()
  endif()
  set(written)
  foreach(program IN ITEMS genesis_terrain genesis_sky)
    list(APPEND written ${MOPPE_SITE_SHADERS}/${program}.hh
      ${MOPPE_SITE_SHADERS}/${program}.vertex.${extension}
      ${MOPPE_SITE_SHADERS}/${program}.fragment.${extension})
  endforeach()
  add_custom_command(
    OUTPUT ${written}
    COMMAND ${MOPPE_LUV_SHADERC_COMMAND} --out ${MOPPE_SITE_SHADERS}
      --target ${language} ${MOPPE_SITE_SHADER_SOURCE}
    DEPENDS ${MOPPE_SITE_SHADER_SOURCE} ${MOPPE_LUV_SHADERC}
    COMMENT "Lowering the shared survey shaders to ${language}"
    VERBATIM)
  add_custom_target(moppe_site_shaders DEPENDS ${written})
  add_dependencies(moppe-genesis moppe_site_shaders)
endfunction()

# Adds the NHAL renderer to TARGET, with its world programs embedded in
# LANGUAGE through WORLD_SHADERS (world_shaders_<backend>.cc).
function(moppe_add_nhal_renderer target language extension world_shaders)
  moppe_lower_shaders(world ${language} ${extension})
  add_dependencies(${target} moppe_nhal_world_${language})
  moppe_genesis(${language} ${extension})
  target_link_libraries(${target} PUBLIC moppe-frames moppe-genesis)
  target_sources(${target} PRIVATE ${MOPPE_NHAL_RENDERER_SOURCES} ${world_shaders})
  target_include_directories(${target} PUBLIC ${MOPPE_NHAL_WORLD})
  set_source_files_properties(${MOPPE_NHAL_RENDERER_SOURCES}
    TARGET_DIRECTORY ${target} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
  set_source_files_properties(${world_shaders}
    TARGET_DIRECTORY ${target} PROPERTIES
    COMPILE_OPTIONS "--embed-dir=${MOPPE_NHAL_WORLD}"
    SKIP_UNITY_BUILD_INCLUSION ON)
endfunction()
