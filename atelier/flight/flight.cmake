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

if(TARGET moppe-tests)
  set(flight_tests tests/atelier/flight_test.cc tests/atelier/tiles_test.cc)
  add_executable(atelier-flight-tests EXCLUDE_FROM_ALL
    tests/test_main.cc ${flight_tests})
  target_link_libraries(atelier-flight-tests PRIVATE flight-core)
  target_sources(moppe-tests PRIVATE ${flight_tests})
  target_link_libraries(moppe-tests PRIVATE flight-core)
endif()

# Four small Luv programs with their own reflection. A shader experiment
# here has no dependency on the main world's shader manifest.
set(flight_gen ${CMAKE_CURRENT_BINARY_DIR}/flight-shaders)
set(flight_src ${CMAKE_CURRENT_SOURCE_DIR}/atelier/flight/flight.lisp)
list(GET MOPPE_SDL_SHADERS 0 flight_language)
list(GET MOPPE_SDL_SHADERS 1 flight_suffix)
set(flight_outputs)
set(flight_code "")
foreach(stage alpine.vertex alpine.fragment alpine_sun.vertex
              inlet.vertex inlet.fragment vault.vertex vault.fragment)
  string(REPLACE "." "_" symbol "${stage}")
  string(REGEX REPLACE "[.].*" "" program "${stage}")
  list(APPEND flight_outputs "${flight_gen}/${program}.hh"
    "${flight_gen}/${stage}.${flight_suffix}")
  if(APPLE)
    string(APPEND flight_code
      "const char ${symbol}[] = {\n#embed \"${stage}.metal\"\n, 0\n};\n")
  else()
    string(APPEND flight_code
      "alignas(4) const unsigned char ${symbol}[] = {\n#embed \"${stage}.spv\"\n};\n")
  endif()
endforeach()
list(REMOVE_DUPLICATES flight_outputs)
file(CONFIGURE OUTPUT ${flight_gen}/flight_stages.inc
  CONTENT "${flight_code}" @ONLY)
add_custom_command(OUTPUT ${flight_outputs}
  COMMAND ${MOPPE_LUV_SHADERC_COMMAND} --out ${flight_gen}
    --target ${flight_language} ${flight_src}
  DEPENDS ${flight_src} ${MOPPE_LUV_SHADERC}
    moppe/renderer/shaders/core/quantities.lisp
  COMMENT "Lowering the flight atelier's Luv shaders"
  VERBATIM)
set_source_files_properties(${flight_outputs} PROPERTIES HEADER_FILE_ONLY ON)
add_library(flight-scene STATIC EXCLUDE_FROM_ALL
  atelier/flight/scene.cc atelier/flight/shaders.cc ${flight_outputs})
target_compile_options(flight-scene PRIVATE -Wall -Wextra)
target_include_directories(flight-scene PRIVATE ${flight_gen})
target_link_libraries(flight-scene PUBLIC flight-core moppe-nhal-device)
set_target_properties(flight-scene PROPERTIES UNITY_BUILD OFF)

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
