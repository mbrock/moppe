# The flight atelier stands beside the game. Keep both the full renderer
# and asset generation out of this iteration loop. Only the coroutine
# runtime's formatter needs compiling from the NXT subtree.
add_library(flight-core STATIC EXCLUDE_FROM_ALL
  atelier/flight/frames.cc
  atelier/flight/land.cc
  atelier/flight/tiles.cc
  atelier/flight/valley.cc
  moppe/terrain/noise.cc
  nxt/src/nxtrt/format.cpp)
set_target_properties(flight-core PROPERTIES UNITY_BUILD OFF)
target_include_directories(flight-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/nxt/src)
target_link_libraries(flight-core PUBLIC mp-units::mp-units
  PRIVATE nanoarrow::nanoarrow)
target_compile_options(flight-core PRIVATE -Wall -Wextra)

# Use the game's capsule, gait and actual skinned mesh. The contact
# surface and the deformed vertex sink are supplied by this host.
add_library(flight-trail OBJECT EXCLUDE_FROM_ALL
  atelier/flight/path.cc
  atelier/flight/radio.cc
  atelier/flight/trail.cc)
target_link_libraries(flight-trail PUBLIC flight-core PRIVATE box3d::box3d)
target_include_directories(flight-trail PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/nxt/src)
target_compile_options(flight-trail PRIVATE -Wall -Wextra)
set_target_properties(flight-trail PROPERTIES UNITY_BUILD OFF)

# Full-game tests already have these definitions in moppe-engine.
add_library(flight-hiker STATIC EXCLUDE_FROM_ALL
  atelier/flight/assets.cc
  moppe/game/avatar.cc
  moppe/game/customization.cc
  moppe/game/figure.cc
  moppe/game/frame_view_walker.cc
  moppe/game/fishing.cc
  moppe/game/walker.cc
  moppe/mov/character.cc
  moppe/mov/trunk_field.cc
  moppe/render/draw.cc)
moppe_configure_code_target(flight-hiker PUBLIC)
target_link_libraries(flight-hiker PUBLIC flight-core)
target_compile_definitions(flight-hiker PRIVATE
  FLIGHT_ASSETS="${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(flight-hiker PRIVATE -Wall -Wextra)
set_target_properties(flight-hiker PROPERTIES UNITY_BUILD OFF)

if(TARGET moppe-tests)
  set(flight_tests tests/atelier/flight_test.cc tests/atelier/tiles_test.cc
    tests/atelier/formation_test.cc tests/atelier/trail_test.cc)
  set_source_files_properties(tests/atelier/flight_test.cc PROPERTIES
    INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/nxt/src")
  add_executable(atelier-flight-tests EXCLUDE_FROM_ALL
    tests/test_main.cc ${flight_tests})
  target_link_libraries(atelier-flight-tests PRIVATE
    flight-formation flight-trail flight-hiker)
  target_sources(moppe-tests PRIVATE ${flight_tests})
  target_link_libraries(moppe-tests PRIVATE flight-formation flight-trail)
endif()

# Only the part of world building that raises and erodes the ground.
# These kernels are independent of the interactive rules and their tests.
add_library(flight-formation STATIC EXCLUDE_FROM_ALL
  atelier/flight/formation.cc
  atelier/flight/raise.cc
  moppe/map/formation.cc
  moppe/terrain/drainage.cc
  moppe/terrain/fractional_drainage.cc
  moppe/terrain/flood.cc
  moppe/terrain/geological.cc
  moppe/terrain/glacial_process.cc
  moppe/terrain/lithology.cc
  moppe/terrain/sediment_transport.cc
  moppe/terrain/stream_power_evolution.cc
  moppe/terrain/world_recipe.cc
  ${MOPPE_LOCAL_EVOLUTION_SOURCES})
target_link_libraries(flight-formation PUBLIC flight-core moppe-nhal-device
  PRIVATE core-math)
target_include_directories(flight-formation PRIVATE
  ${MOPPE_NHAL_OROGENY} ${CMAKE_CURRENT_SOURCE_DIR}/nxt/src)
target_compile_options(flight-formation PRIVATE -Wall -Wextra)
add_dependencies(flight-formation ${MOPPE_OROGENY_TARGET})
set_target_properties(flight-formation PROPERTIES UNITY_BUILD OFF)

# Standalone Luv programs with their own reflection. A shader experiment
# here has no dependency on the main world's shader manifest.
set(flight_gen ${CMAKE_CURRENT_BINARY_DIR}/flight-shaders)
list(GET MOPPE_SDL_SHADERS 0 flight_language)
list(GET MOPPE_SDL_SHADERS 1 flight_suffix)
add_library(flight-scene STATIC EXCLUDE_FROM_ALL
  atelier/flight/scene.cc atelier/flight/shaders.cc atelier/flight/preview.cc
  atelier/flight/hikers.cc
  moppe/site/genesis.cc)
target_compile_options(flight-scene PRIVATE -Wall -Wextra)
target_include_directories(flight-scene PRIVATE ${flight_gen}
  ${MOPPE_NHAL_OROGENY} ${CMAKE_CURRENT_SOURCE_DIR}/nxt/src)
target_link_libraries(flight-scene PUBLIC flight-formation flight-hiker
  PRIVATE flight-trail)
set_target_properties(flight-scene PROPERTIES UNITY_BUILD OFF)

function(flight_bundle name source)
  set(outputs)
  set(code "")
  foreach(stage IN LISTS ARGN)
    string(REPLACE "." "_" symbol "${stage}")
    string(REGEX REPLACE "[.].*" "" program "${stage}")
    list(APPEND outputs "${flight_gen}/${program}.hh"
      "${flight_gen}/${stage}.${flight_suffix}")
    if(APPLE)
      string(APPEND code
        "const char ${symbol}[] = {\n#embed \"${stage}.metal\"\n, 0\n};\n")
    else()
      string(APPEND code
        "alignas(4) const unsigned char ${symbol}[] = {\n#embed \"${stage}.spv\"\n};\n")
    endif()
  endforeach()
  list(REMOVE_DUPLICATES outputs)
  file(CONFIGURE OUTPUT ${flight_gen}/${name}_stages.inc
    CONTENT "${code}" @ONLY)
  add_custom_command(OUTPUT ${outputs}
    COMMAND ${MOPPE_LUV_SHADERC_COMMAND} --out ${flight_gen}
      --target ${flight_language} ${CMAKE_CURRENT_SOURCE_DIR}/${source}
    DEPENDS ${source} ${MOPPE_LUV_SHADERC}
      moppe/renderer/shaders/core/quantities.lisp
    COMMENT "Lowering ${name} for the flight atelier"
    VERBATIM)
  set_source_files_properties(${outputs} PROPERTIES HEADER_FILE_ONLY ON)
  target_sources(flight-scene PRIVATE ${outputs})
endfunction()

flight_bundle(flight atelier/flight/flight.lisp
  alpine.vertex alpine.fragment alpine_sun.vertex
  inlet.vertex inlet.fragment vault.vertex vault.fragment
  reveal.vertex reveal.fragment
  hiker.vertex hiker.fragment hiker_sun.vertex)
flight_bundle(genesis moppe/site/shaders/genesis.lisp
  genesis_terrain.vertex genesis_terrain.fragment
  genesis_sky.vertex genesis_sky.fragment)

add_executable(atelier-flight EXCLUDE_FROM_ALL atelier/flight/main.cc)
set_target_properties(atelier-flight PROPERTIES UNITY_BUILD OFF)
target_link_libraries(atelier-flight PRIVATE flight-scene SDL3::SDL3)
target_compile_options(atelier-flight PRIVATE -Wall -Wextra)
if(APPLE)
  target_sources(atelier-flight PRIVATE atelier/flight/metal.mm)
  target_compile_options(atelier-flight PRIVATE
    $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
else()
  target_sources(atelier-flight PRIVATE atelier/flight/vulkan.cc)
endif()
