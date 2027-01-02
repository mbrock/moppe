# The NHAL demo (docs/nhal.md): a valley, a spruce stand, and their sun
# shadow on Metal 4 or Vulkan. Its shaders are read at run time.
if((APPLE AND NOT MOPPE_MOBILE_APPLE) OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(MOPPE_NHAL_SHADERS ${CMAKE_CURRENT_BINARY_DIR}/nhal-shaders)
  if(APPLE)
    set(MOPPE_NHAL_DEMO_LANGUAGE msl)
    set(MOPPE_NHAL_DEMO_EXTENSION metal)
    add_custom_target(moppe_nhal_demo_spirv
      COMMAND ${MOPPE_LUV_SHADERC_COMMAND} --out ${MOPPE_NHAL_SHADERS}-spirv
        --target spirv ${CMAKE_CURRENT_SOURCE_DIR}/moppe/nhal/demo/shaders/scene.lisp
      VERBATIM)
  else()
    set(MOPPE_NHAL_DEMO_LANGUAGE spirv)
    set(MOPPE_NHAL_DEMO_EXTENSION spv)
  endif()
  set(MOPPE_NHAL_SHADER_OUTPUTS)
  foreach(stage IN ITEMS
      terrain.vertex terrain.fragment terrain_shadow.vertex
      trees.vertex trees.fragment trees_shadow.vertex
      sky.vertex sky.fragment tonemap.vertex tonemap.fragment
      forest_wind.compute resolve.vertex resolve.fragment)
    string(REGEX REPLACE "[.].*" "" program ${stage})
    list(APPEND MOPPE_NHAL_SHADER_OUTPUTS
      ${MOPPE_NHAL_SHADERS}/${program}.hh
      ${MOPPE_NHAL_SHADERS}/${stage}.${MOPPE_NHAL_DEMO_EXTENSION})
  endforeach()
  list(REMOVE_DUPLICATES MOPPE_NHAL_SHADER_OUTPUTS)
  add_custom_command(
    OUTPUT ${MOPPE_NHAL_SHADER_OUTPUTS}
    COMMAND ${MOPPE_LUV_SHADERC_COMMAND} --out ${MOPPE_NHAL_SHADERS}
      --target ${MOPPE_NHAL_DEMO_LANGUAGE}
      ${CMAKE_CURRENT_SOURCE_DIR}/moppe/nhal/demo/shaders/scene.lisp
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/moppe/nhal/demo/shaders/scene.lisp
      ${MOPPE_LUV_SHADERC}
    COMMENT "Lowering the NHAL demo's Lisp shaders"
    VERBATIM)
  set_source_files_properties(${MOPPE_NHAL_SHADER_OUTPUTS} PROPERTIES
    HEADER_FILE_ONLY ON)
  if(BUILD_TESTING)
    set(light_dir ${CMAKE_CURRENT_BINARY_DIR}/nhal-light-shaders)
    set(light_programs)
    foreach(name IN ITEMS ground_cells ground_probe)
      list(APPEND light_programs ${light_dir}/${name}.hh
        ${light_dir}/${name}.compute.${MOPPE_NHAL_DEMO_EXTENSION})
    endforeach()
    add_custom_command(
      OUTPUT ${light_programs}
      COMMAND ${MOPPE_LUV_SHADERC_COMMAND} --out ${light_dir}
        --target ${MOPPE_NHAL_DEMO_LANGUAGE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/nhal/ground.lisp
      DEPENDS tests/nhal/ground.lisp
        moppe/renderer/shaders/core/ground_rays.lisp ${MOPPE_LUV_SHADERC}
      COMMENT "Lowering the terrain ray tests"
      VERBATIM)
    set_source_files_properties(${light_programs} PROPERTIES HEADER_FILE_ONLY ON)
    add_executable(nhal-light-tests EXCLUDE_FROM_ALL tests/nhal/ray_query.cc
      tests/nhal/ground.cc ${light_programs})
    target_include_directories(nhal-light-tests PRIVATE ${light_dir})
    set_source_files_properties(tests/nhal/ground.cc PROPERTIES
      COMPILE_OPTIONS "--embed-dir=${light_dir}")
    if(APPLE)
      target_sources(nhal-light-tests PRIVATE
        tests/nhal/main.mm tests/nhal/denoise.cc)
      target_compile_options(nhal-light-tests PRIVATE
        $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    else()
      target_sources(nhal-light-tests PRIVATE tests/nhal/main_linux.cc)
    endif()
    target_link_libraries(nhal-light-tests PRIVATE moppe-nhal-device mp-units::mp-units)
  endif()
  if(APPLE)
    add_executable(nhal-demo EXCLUDE_FROM_ALL
      moppe/nhal/demo/scene.cc
      moppe/nhal/demo/main_mac.mm
      ${MOPPE_NHAL_SHADER_OUTPUTS})
    target_compile_options(nhal-demo PRIVATE
      $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    target_link_libraries(nhal-demo PRIVATE
      "-framework AppKit"
      "-framework Metal"
      "-weak_framework MetalFX"
      "-framework QuartzCore"
      "-framework ImageIO"
      "-framework UniformTypeIdentifiers")
  else()
    add_executable(nhal-demo EXCLUDE_FROM_ALL
      moppe/nhal/demo/scene.cc
      moppe/nhal/demo/main_linux.cc
      ${MOPPE_NHAL_SHADER_OUTPUTS})
    target_link_libraries(nhal-demo PRIVATE SDL3::SDL3)
  endif()
  target_link_libraries(nhal-demo PRIVATE moppe-nhal-device)
  target_include_directories(nhal-demo PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR} ${MOPPE_NHAL_SHADERS})
  target_compile_definitions(nhal-demo PRIVATE
    MOPPE_NHAL_DEMO_SHADERS="${MOPPE_NHAL_SHADERS}")
endif()
