set(MOPPE_LOCAL_EVOLUTION_SOURCES moppe/terrain/local_evolution.cc)
set(MOPPE_OROGENY_BACKEND "")
set(MOPPE_OROGENY_TARGET "")

if(APPLE)
  set(MOPPE_OROGENY_BACKEND "metal")
  moppe_lower_shaders(orogeny msl metal)
  set(MOPPE_OROGENY_TARGET moppe_nhal_orogeny_msl)
  add_library(moppe-nhal-device STATIC moppe/nhal/metal/metal_device.mm)
  set_target_properties(moppe-nhal-device PROPERTIES UNITY_BUILD OFF)
  target_include_directories(moppe-nhal-device PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR})
  target_compile_options(moppe-nhal-device PRIVATE
    $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
  target_link_libraries(moppe-nhal-device PUBLIC
    "-framework Foundation"
    "-framework CoreGraphics"
    "-framework Metal"
    "-weak_framework MetalFX"
    "-framework QuartzCore")
  if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    target_link_libraries(moppe-nhal-device PUBLIC "-framework AppKit")
  endif()
  list(APPEND MOPPE_LOCAL_EVOLUTION_SOURCES
    moppe/terrain/gpu_evolution.cc
    moppe/terrain/orogeny_metal.mm)
  set_source_files_properties(moppe/terrain/orogeny_metal.mm PROPERTIES
    COMPILE_OPTIONS "-fobjc-arc")
elseif(MOPPE_XBOX_GAME)
  set(MOPPE_OROGENY_BACKEND "d3d12")
  find_program(MOPPE_DXC dxc REQUIRED)
  moppe_lower_shaders(orogeny hlsl hlsl)
  set(MOPPE_OROGENY_TARGET moppe_nhal_orogeny_hlsl)
  add_library(moppe-nhal-device STATIC moppe/nhal/d3d12/d3d12_device.cc)
  set_target_properties(moppe-nhal-device PROPERTIES UNITY_BUILD OFF)
  target_include_directories(moppe-nhal-device PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR})
  target_compile_definitions(moppe-nhal-device PRIVATE
    NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
  target_link_libraries(moppe-nhal-device PUBLIC -ld3d12 -ldxgi)
  list(APPEND MOPPE_LOCAL_EVOLUTION_SOURCES
    moppe/terrain/gpu_evolution.cc
    moppe/terrain/orogeny_d3d12.cc)
elseif(NOT EMSCRIPTEN AND NOT MOPPE_XBOX_CORE)
  if(MOPPE_VULKAN_DYNAMIC)
    find_package(VulkanHeaders CONFIG REQUIRED)
    find_package(volk CONFIG REQUIRED)
    set(MOPPE_HAS_VULKAN ON)
  else()
    find_package(Vulkan QUIET)
    set(MOPPE_HAS_VULKAN ${Vulkan_FOUND})
  endif()
  if(MOPPE_HAS_VULKAN)
    set(MOPPE_OROGENY_BACKEND "vulkan")
    moppe_lower_shaders(orogeny spirv spv)
    set(MOPPE_OROGENY_TARGET moppe_nhal_orogeny_spirv)
    add_library(moppe-nhal-device STATIC moppe/nhal/vulkan/vulkan_device.cc)
    set_target_properties(moppe-nhal-device PROPERTIES UNITY_BUILD OFF)
    target_include_directories(moppe-nhal-device PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR})
    option(MOPPE_VULKAN_RAY_QUERY "Build optional Vulkan ray queries" ON)
    find_program(MOPPE_GLSLANG glslangValidator)
    if(MOPPE_VULKAN_RAY_QUERY AND MOPPE_GLSLANG)
      set(ray_kernel
        ${CMAKE_CURRENT_SOURCE_DIR}/moppe/nhal/vulkan/closest_hit.comp)
      set(ray_spv ${CMAKE_CURRENT_BINARY_DIR}/nhal_closest_hit.spv)
      add_custom_command(OUTPUT ${ray_spv}
        COMMAND ${MOPPE_GLSLANG} -V --target-env vulkan1.2
          ${ray_kernel} -o ${ray_spv}
        DEPENDS ${ray_kernel} ${MOPPE_GLSLANG}
        COMMENT "Building the Vulkan ray query kernel" VERBATIM)
      set_source_files_properties(${ray_spv} PROPERTIES HEADER_FILE_ONLY ON)
      target_sources(moppe-nhal-device PRIVATE ${ray_spv})
      target_include_directories(moppe-nhal-device PRIVATE
        ${CMAKE_CURRENT_BINARY_DIR})
      target_compile_definitions(moppe-nhal-device PRIVATE
        MOPPE_VULKAN_RAY_QUERY=1)
    endif()
    if(MOPPE_VULKAN_DYNAMIC)
      target_compile_definitions(moppe-nhal-device PUBLIC MOPPE_VULKAN_DYNAMIC)
      target_link_libraries(moppe-nhal-device PUBLIC
        volk::volk Vulkan::Headers)
    else()
      target_link_libraries(moppe-nhal-device PUBLIC Vulkan::Vulkan)
    endif()
    list(APPEND MOPPE_LOCAL_EVOLUTION_SOURCES
      moppe/terrain/gpu_evolution.cc
      moppe/terrain/orogeny_vulkan.cc)
  endif()
endif()

if(MOPPE_OROGENY_BACKEND)
  set_source_files_properties(moppe/terrain/local_evolution.cc PROPERTIES
    COMPILE_DEFINITIONS MOPPE_GPU_EVOLUTION)
  set_source_files_properties(
    moppe/terrain/gpu_evolution.cc
    moppe/terrain/orogeny_metal.mm
    moppe/terrain/orogeny_vulkan.cc
    moppe/terrain/orogeny_d3d12.cc
    PROPERTIES
      SKIP_UNITY_BUILD_INCLUSION ON
      INCLUDE_DIRECTORIES "${MOPPE_NHAL_OROGENY}")
endif()
