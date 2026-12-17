# Flight is a thin desktop test bench. Only its scenario, input adapters
# and specialist drawing passes live here. The game components own every
# production source and the shared test runner.
add_library(flight-lab STATIC EXCLUDE_FROM_ALL
  atelier/flight/land.cc
  atelier/flight/tiles.cc
  atelier/flight/valley.cc
  atelier/flight/path.cc
  atelier/flight/radio.cc
  atelier/flight/trail.cc
  atelier/flight/formation.cc
  atelier/flight/raise.cc)
target_link_libraries(flight-lab PUBLIC moppe-evolution moppe-hiker moppe-frames
  PRIVATE moppe-nxt)
target_include_directories(flight-lab PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/nxt/src)
target_compile_options(flight-lab PRIVATE -Wall -Wextra)
set_target_properties(flight-lab PROPERTIES UNITY_BUILD OFF)

if(TARGET moppe-tests)
  add_library(flight-checks OBJECT EXCLUDE_FROM_ALL
    tests/atelier/tiles_test.cc tests/atelier/formation_test.cc
    tests/atelier/trail_test.cc)
  target_link_libraries(flight-checks PUBLIC flight-lab)
  if(MOPPE_PROFILE_ALLOCATIONS)
    target_compile_definitions(flight-checks PRIVATE MOPPE_PROFILE_ALLOCATIONS)
    target_include_directories(flight-checks PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/nxt/src)
  endif()
  add_executable(atelier-flight-tests EXCLUDE_FROM_ALL)
  target_link_libraries(atelier-flight-tests PRIVATE
    flight-checks moppe-runtime-checks moppe-headless)
  target_link_libraries(moppe-tests PRIVATE flight-checks)
endif()

# Standalone Luv programs with their own reflection. A shader experiment
# here has no dependency on the main world's shader manifest.
set(flight_gen ${CMAKE_CURRENT_BINARY_DIR}/flight-shaders)
list(GET MOPPE_SDL_SHADERS 0 flight_language)
list(GET MOPPE_SDL_SHADERS 1 flight_suffix)
add_library(flight-scene STATIC EXCLUDE_FROM_ALL
  atelier/flight/scene.cc atelier/flight/shaders.cc atelier/flight/preview.cc
  atelier/flight/hikers.cc)
target_compile_options(flight-scene PRIVATE -Wall -Wextra)
target_include_directories(flight-scene PRIVATE ${MOPPE_SITE_SHADERS} ${flight_gen}
  ${MOPPE_NHAL_OROGENY} ${CMAKE_CURRENT_SOURCE_DIR}/nxt/src)
target_link_libraries(flight-scene PUBLIC flight-lab moppe-genesis)
set_target_properties(flight-scene PROPERTIES UNITY_BUILD OFF)

function(flight_bundle name directory source)
  set(outputs)
  set(code "")
  foreach(stage IN LISTS ARGN)
    string(REPLACE "." "_" symbol "${stage}")
    string(REGEX REPLACE "[.].*" "" program "${stage}")
    list(APPEND outputs "${directory}/${program}.hh"
      "${directory}/${stage}.${flight_suffix}")
    if(APPLE)
      string(APPEND code
        "const char ${symbol}[] = {\n#embed \"${stage}.metal\"\n, 0\n};\n")
    else()
      string(APPEND code
        "alignas(4) const unsigned char ${symbol}[] = {\n#embed \"${stage}.spv\"\n};\n")
    endif()
  endforeach()
  list(REMOVE_DUPLICATES outputs)
  file(CONFIGURE OUTPUT ${directory}/${name}_stages.inc
    CONTENT "${code}" @ONLY)
  if(NOT source)
    # The shared survey has already declared these outputs.
    return()
  endif()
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

flight_bundle(flight ${flight_gen} atelier/flight/flight.lisp
  alpine.vertex alpine.fragment alpine_sun.vertex
  inlet.vertex inlet.fragment vault.vertex vault.fragment
  reveal.vertex reveal.fragment
  hiker.vertex hiker.fragment hiker_sun.vertex)
flight_bundle(genesis ${MOPPE_SITE_SHADERS} ""
  genesis_terrain.vertex genesis_terrain.fragment
  genesis_sky.vertex genesis_sky.fragment)

add_executable(atelier-flight EXCLUDE_FROM_ALL atelier/flight/main.cc)
set_target_properties(atelier-flight PROPERTIES UNITY_BUILD OFF)
target_link_libraries(atelier-flight PRIVATE flight-scene moppe-headless SDL3::SDL3)
target_compile_options(atelier-flight PRIVATE -Wall -Wextra)
if(APPLE)
  target_sources(atelier-flight PRIVATE atelier/flight/metal.mm)
  target_compile_options(atelier-flight PRIVATE
    $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
else()
  target_sources(atelier-flight PRIVATE atelier/flight/vulkan.cc)
endif()
