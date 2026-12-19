cmake_minimum_required(VERSION 3.24)

set(MOPPE_IOS FALSE)
set(MOPPE_TVOS FALSE)
set(MOPPE_MOBILE_APPLE FALSE)
set(MOPPE_APPLE_SIMULATOR FALSE)
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  set(MOPPE_IOS TRUE)
  set(MOPPE_MOBILE_APPLE TRUE)
elseif(CMAKE_SYSTEM_NAME STREQUAL "tvOS")
  set(MOPPE_TVOS TRUE)
  set(MOPPE_MOBILE_APPLE TRUE)
endif()
if(CMAKE_OSX_SYSROOT MATCHES "[Ss]imulator")
  set(MOPPE_APPLE_SIMULATOR TRUE)
endif()

#The normal build is an edit build : do no optimization, and keep only the line
#tables needed to turn a crash address into a source location.Optimized
#gameplay, profiling, and distribution builds select RelWithDebInfo or Release
#explicitly.
if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug CACHE STRING
    "Build type (Debug, Release, RelWithDebInfo, or MinSizeRel)" FORCE)
  set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS
    Debug Release RelWithDebInfo MinSizeRel)
endif()

#Moppe's Apple renderer is Metal 4-only.  Metal 4 arrived with the 26.0
#platform generation, so every Apple target names that contract explicitly
#instead of inheriting an SDK - dependent desktop default or carrying an older
#Metal compatibility path.FORCE also upgrades existing build directories.
if(APPLE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "26.0" CACHE STRING
    "Minimum Apple platform version (required by Metal 4)" FORCE)
endif()

project(moppe LANGUAGES C CXX)

#Keep editor tooling in sync with the normal Ninja and Makefile builds.
#Multi - config generators such as Xcode do not support this output.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(CTest)
include(FetchContent)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
add_compile_options(-Wall)
#A world generates bit for bit the same on every platform : no fused
#multiply - adds the source does not ask for (an arm64 build would fuse where
#baseline x86 - 64 cannot), and correctly rounded transcendental functions
#from CORE - MATH below(docs / determinism.md).
add_compile_options(-ffp-contract=off)
#In the browser(docs / web.md) errors are WebAssembly's own exceptions, and
#every object of the program is compiled alike.The page has one thread:
#threads would need a cross - origin isolated page, which few hosts serve,
#and only generating a world gains from them.
if(EMSCRIPTEN)
  add_compile_options(-fwasm-exceptions)
  add_link_options(-fwasm-exceptions)
endif()
if(CMAKE_CXX_COMPILER_ID MATCHES "^(AppleClang|Clang)$")
  add_compile_options($<$<CONFIG:Debug>:-gline-tables-only>)
endif()

set(MOPPE_VERSION "0.14.1" CACHE STRING "Moppe release version")
set(MOPPE_BUILD_NUMBER "1" CACHE STRING "Moppe release build number")
option(MOPPE_XBOX_GAME
  "On Windows, build the game for Xbox rather than the headless core probe"
  OFF)
option(MOPPE_WINDOWS_DESKTOP
  "On Windows, build the desktop game (SDL3 and Vulkan) rather than for Xbox"
  OFF)
option(MOPPE_NHAL_RENDERER
  "Build the NHAL renderer into the macOS game (needs luv-shaderc or nix)" ON)
option(MOPPE_BUILD_DEVELOPER_TOOLS
  "Build demos, experiments, testbeds, and command-line tools" OFF)
option(MOPPE_UNITY_BUILD
  "Compile each target as unity translation units of several sources" ON)
set(MOPPE_UNITY_BATCH_SIZE "4" CACHE STRING
  "Sources per unity translation unit")
option(MOPPE_VULKAN_DYNAMIC
  "Load the host Vulkan loader with volk instead of linking libvulkan" OFF)
option(MOPPE_ENABLE_TRACY "Enable Tracy runtime profiling" OFF)
option(MOPPE_PROFILE_ALLOCATIONS "Count C++ heap requests per desktop frame" OFF)
set(MOPPE_TVOS_BAKED_WORLD "" CACHE PATH
  "Host-baked default finished-world cache to bundle into the tvOS app")
set(MOPPE_XBOX_BAKED_WORLD "" CACHE PATH
  "Host-baked finished-world cache to ship in the Xbox game package")
set(MOPPE_LANDS_DIR "" CACHE PATH
  "Land files (moppe/game/land.hh) to ship in the game's worlds/ folder")
option(MOPPE_EMBED_ASSETS
  "Build the assets and MOPPE_LANDS_DIR's land into the desktop game" OFF)

#Moppe's implementation files are deliberately small, but compiling each
#separately parses the heavily - templated headers(notably mp - units) once per
#file.Unity batches of MOPPE_UNITY_BATCH_SIZE sources parse them once per
#batch : on 16 cores a full build of moppe and moppe - tests takes 54 s and 13
#minutes of CPU, and editing one source recompiles its batch(10 to 15 s)
#rather than the whole program.Most of each unit's time is still parsing
#headers, so moppe / quantities.hh includes only the mp - units systems it
#uses.The engine is a library built once(below), and the programs link
#it.Set MOPPE_UNITY_BUILD = OFF for the quickest edits, or a larger batch for
#a slow machine.
if(MOPPE_UNITY_BUILD)
  set(CMAKE_UNITY_BUILD ON)
  set(CMAKE_UNITY_BUILD_BATCH_SIZE ${MOPPE_UNITY_BATCH_SIZE})
endif()

#Keep the units vocabulary available to every target without forcing a
#large - scale conversion of existing float - based APIs.Consumers opt in with
#target_link_libraries(<target> PRIVATE mp - units::mp - units).
set(MP_UNITS_BUILD_INSTALL OFF CACHE BOOL
  "Do not install the vendored mp-units target" FORCE)
set(MP_UNITS_API_CONTRACTS NONE CACHE STRING
  "Avoid an additional contracts dependency" FORCE)
FetchContent_Declare(mp-units
#Pinned to master(post - v2.5.0, pre - v2.6.0) for cartesian_vector / tensor
#and the reworked representation - concepts machinery.
  URL https://github.com/mpusz/mp-units/archive/f9016a280dcd62a040fa96df762241d6c8d9f633.tar.gz
  URL_HASH
    SHA256=84127fb457846c4e8391fb485084326b8b91671bab9b2ce377c52c3bb2dafc71
  SOURCE_SUBDIR src
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(mp-units)

# Vendored Zstandard for Arrow world caches and embedded assets.
add_library(moppe-zstd STATIC third_party/zstd/zstd.c)
target_include_directories(moppe-zstd SYSTEM PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/zstd)
set_target_properties(moppe-zstd PROPERTIES UNITY_BUILD OFF)

#nanoarrow is vendored as its upstream amalgamation so bundle storage is
#available offline and uses the same implementation on every platform.
add_library(nanoarrow STATIC
  third_party/nanoarrow/nanoarrow.c
  third_party/nanoarrow/nanoarrow_ipc.c
  third_party/nanoarrow/flatcc.c)
add_library(nanoarrow::nanoarrow ALIAS nanoarrow)
target_include_directories(nanoarrow SYSTEM PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/nanoarrow)
target_compile_definitions(nanoarrow PRIVATE NANOARROW_IPC_WITH_ZSTD)
target_link_libraries(nanoarrow PUBLIC moppe-zstd)
set_target_properties(nanoarrow PROPERTIES UNITY_BUILD OFF)

#Box3D is vendored from upstream(see third_party / box3d / VENDOR.md).Only the
#library is built; its own CMake files and samples are not vendored.
file(GLOB BOX3D_SOURCES CONFIGURE_DEPENDS
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/box3d/src/*.c)
add_library(box3d STATIC ${BOX3D_SOURCES})
add_library(box3d::box3d ALIAS box3d)
# World positions cross the library ABI. Keep local vectors and the solver
# in float, but integrate even sub-millimetre motion out at the map edge.
target_compile_definitions(box3d PUBLIC BOX3D_DOUBLE_PRECISION)
target_include_directories(box3d
  SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/box3d/include
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/box3d/src)
set_target_properties(box3d PROPERTIES
  C_STANDARD 17
  C_STANDARD_REQUIRED YES
  C_EXTENSIONS YES
  UNITY_BUILD OFF)
# Upstream builds without floating-point contraction for cross-platform
# determinism, and maps its SSE2 path onto wasm SIMD128 under Emscripten.
target_compile_options(box3d PRIVATE -ffp-contract=off)
if(EMSCRIPTEN)
  target_compile_options(box3d PRIVATE -msimd128 -msse2)
  # Emscripten 6.0.3's clang recurses without end selecting WebAssembly
  # SIMD instructions for b3CreateShape at -O2; -O1 compiles it.
  set_source_files_properties(third_party/box3d/src/shape.c
    PROPERTIES COMPILE_OPTIONS -O1)
endif()

# CORE-MATH's correctly rounded sin, cos, tan, atan2, exp, log, log2, pow,
# and hypot in both precisions: each has one right answer, so they agree on
# every platform where the C libraries' do not (moppe/correct_math.hh).
set(CORE_MATH_FUNCTIONS sin cos tan atan2 exp log log2 pow hypot)
set(CORE_MATH_SOURCES)
foreach(function IN LISTS CORE_MATH_FUNCTIONS)
  list(APPEND CORE_MATH_SOURCES
    third_party/core-math/binary32/${function}/${function}f.c
    third_party/core-math/binary64/${function}/${function}.c)
endforeach()
if(MINGW AND CMAKE_C_COMPILER_ID MATCHES "Clang")
  list(APPEND CORE_MATH_SOURCES moppe/roundeven_windows.c)
endif()
add_library(core-math STATIC ${CORE_MATH_SOURCES})
set_target_properties(core-math PROPERTIES
  C_STANDARD 11
  C_EXTENSIONS YES
  UNITY_BUILD OFF)
target_compile_options(core-math PRIVATE -w)
# Nothing reads the floating-point exception flags, which hypot and pow
# would otherwise save and restore around every call (a library call on
# arm64; third_party/core-math/VENDOR.md).
target_compile_definitions(core-math PRIVATE CORE_MATH_IGNORE_FLAGS)
# nixbox's Xbox compiler searches the MSVC headers before Clang's own, so
# <emmintrin.h> declares the SSE intrinsics as external functions nothing
# defines. Use Clang's inline definitions for the SIMD kernels.
if(WIN32 AND CMAKE_C_COMPILER_ID STREQUAL "Clang"
    AND CMAKE_C_COMPILER_FRONTEND_VARIANT STREQUAL "GNU")
  execute_process(
    COMMAND ${CMAKE_C_COMPILER} -print-resource-dir
    OUTPUT_VARIABLE MOPPE_CLANG_RESOURCE_DIR
    OUTPUT_STRIP_TRAILING_WHITESPACE)
  foreach(kernel IN ITEMS box3d core-math moppe-zstd)
    target_include_directories(${kernel} SYSTEM BEFORE PRIVATE
      ${MOPPE_CLANG_RESOURCE_DIR}/include)
  endforeach()
endif()
# WebAssembly has no floating-point exception flags, and Emscripten's
# <fenv.h> names none; raising none of them is what CORE-MATH then does.
if(EMSCRIPTEN)
  target_compile_definitions(core-math PRIVATE
    FE_INVALID=0 FE_DIVBYZERO=0 FE_OVERFLOW=0 FE_UNDERFLOW=0 FE_INEXACT=0)
endif()

if(MOPPE_ENABLE_TRACY)
  set(TRACY_ENABLE ON CACHE BOOL "Enable Tracy profiling" FORCE)
  set(TRACY_ON_DEMAND ON CACHE BOOL "Record only with a connected viewer"
    FORCE)
  set(TRACY_ONLY_LOCALHOST ON CACHE BOOL "Accept only local Tracy clients"
    FORCE)
  set(TRACY_NO_BROADCAST ON CACHE BOOL "Disable Tracy network discovery"
    FORCE)
  FetchContent_Declare(tracy
    URL https://github.com/wolfpld/tracy/archive/refs/tags/v0.13.1.tar.gz
    URL_HASH
      SHA256=d4efc50ebcb0bfcfdbba148995aeb75044c0d80f5d91223aebfaa8fa9e563d2b
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(tracy)
endif()

if(APPLE)
  enable_language(OBJCXX)
  set(CMAKE_OBJCXX_STANDARD 23)
  set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
  set(CMAKE_OBJCXX_EXTENSIONS OFF)
endif()

# ---------------------------------------------------------------
# Atelier: a deliberately tiny, standalone Metal graphics workshop.

if(APPLE AND NOT MOPPE_MOBILE_APPLE)
  FetchContent_Declare(metal-cpp
    GIT_REPOSITORY https://github.com/apple/metal-cpp.git
    GIT_TAG 27c4382b7151d55a51692cdcb27aaa98752240de)
  FetchContent_MakeAvailable(metal-cpp)

  add_executable(atelier MACOSX_BUNDLE EXCLUDE_FROM_ALL
    atelier/atelier.cc
    atelier/atelier.hh
    atelier/atelier_mac.mm
    atelier/atelier_renderer.cc
    atelier/atelier_renderer.hh
    atelier/atelier_shaders.hh
    atelier/camera.hh
    atelier/carpet.hh
    atelier/embedding.cc
    atelier/embedding.hh
    atelier/hex_sheet.cc
    atelier/hex_sheet.hh
    atelier/matrix.hh
    atelier/metal.hh
    atelier/pipeline.hh
    atelier/prism.hh
    atelier/space.hh
    atelier/surface.hh
    atelier/tabulate.hh
    atelier/tree.cc
    atelier/tree.hh
    atelier/tree_embedding.cc
    atelier/tree_embedding.hh
    atelier/wire.hh
  )
  set_target_properties(atelier PROPERTIES UNITY_BUILD OFF)
  target_include_directories(atelier PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${metal-cpp_SOURCE_DIR})
  target_compile_options(atelier PRIVATE
    -mmacosx-version-min=26.0
    $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
  target_link_options(atelier PRIVATE -mmacosx-version-min=26.0)
  target_link_libraries(atelier PRIVATE
    mp-units::mp-units
    "-framework Cocoa"
    "-framework ImageIO"
    "-framework Metal"
    "-framework QuartzCore"
    "-framework UniformTypeIdentifiers")

  # Lavoir: the wash-house by the water. A fresh workshop with Arrow
  # storage at the bottom and Metal at the top.
  add_executable(lavoir MACOSX_BUNDLE EXCLUDE_FROM_ALL
    lavoir/buffer.hh
    lavoir/bundle.hh
    lavoir/lavoir_mac.mm
    lavoir/lending.hh
    lavoir/metal.hh
    lavoir/pipeline.hh
    lavoir/renderer.cc
    lavoir/renderer.hh
    lavoir/shaders.hh
    lavoir/surface.hh
    lavoir/units.hh
    lavoir/wave.hh
  )
  set_target_properties(lavoir PROPERTIES UNITY_BUILD OFF)
  target_include_directories(lavoir PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${metal-cpp_SOURCE_DIR})
  target_compile_options(lavoir PRIVATE
    -mmacosx-version-min=26.0
    $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
  target_link_options(lavoir PRIVATE -mmacosx-version-min=26.0)
  target_link_libraries(lavoir PRIVATE
    mp-units::mp-units
    nanoarrow
    "-framework Cocoa"
    "-framework ImageIO"
    "-framework Metal"
    "-framework QuartzCore"
    "-framework UniformTypeIdentifiers")
endif()

# ---------------------------------------------------------------
# Source composition.
#
# Split where a second consumer needs a smaller part of the engine.
# Each component has one owner even if the build includes the game, its
# headless tests, the terrain tools and the interactive flight bench.

set(MOPPE_FORMATION_SOURCES
  moppe/map/formation.cc
  moppe/terrain/noise.cc
  moppe/terrain/drainage.cc
  moppe/terrain/fractional_drainage.cc
  moppe/terrain/flood.cc
  moppe/terrain/geological.cc
  moppe/terrain/glacial_process.cc
  moppe/terrain/lithology.cc
  moppe/terrain/sediment_transport.cc
  moppe/terrain/stream_power_evolution.cc
  moppe/terrain/world_recipe.cc
)

set(MOPPE_HIKER_SOURCES
  moppe/mov/character.cc
  moppe/mov/trunk_field.cc
  moppe/game/walker.cc
  moppe/game/physiology.cc
  moppe/game/avatar.cc
  moppe/game/cloth.cc
  moppe/game/garments.cc
  moppe/game/customization.cc
  moppe/game/figure.cc
  moppe/game/gardener.cc
  moppe/game/figure_detail.cc
  moppe/game/frame_view_walker.cc
  moppe/game/fishing.cc
)

set(MOPPE_RENDER_SOURCES
  moppe/render/mesh_occlusion.cc
  moppe/render/flower_meshes.cc
  moppe/render/foliage_atlas.cc
  moppe/render/ground_detail.cc
  moppe/render/slug.cc
  moppe/render/text.cc
  moppe/render/texture_mips.cc
  moppe/render/crown_atlas.cc
  moppe/render/tree_archetypes.cc
  moppe/render/truetype.cc
)

set(MOPPE_TERRAIN_SOURCES
  moppe/terrain/readings.cc
  moppe/terrain/river.cc
  moppe/terrain/channel.cc
  moppe/terrain/glacial.cc
  moppe/terrain/waterline.cc
  moppe/terrain/tile_refinement.cc
  moppe/terrain/trail.cc
  moppe/terrain/roads.cc
  moppe/terrain/road_formation.cc
  moppe/terrain/road_surface.cc
  moppe/terrain/road_crossings.cc
  moppe/terrain/site_earthworks.cc
  moppe/terrain/route_graph.cc
  moppe/terrain/road_alignment.cc
  moppe/terrain/moisture.cc
  moppe/terrain/watercourse.cc
  moppe/terrain/downhill.cc
)

# Luv's Lisp shader compiler (luv-shaderc): from PATH, or else the version
# this repository's flake pins. The lowered shaders depend on the compiler
# too, so a new luv-shaderc relowers them.
find_program(MOPPE_LUV_SHADERC luv-shaderc NO_CACHE)
if(MOPPE_LUV_SHADERC)
  set(MOPPE_LUV_SHADERC_COMMAND ${MOPPE_LUV_SHADERC})
else()
  set(MOPPE_LUV_SHADERC "${CMAKE_CURRENT_SOURCE_DIR}/flake.lock")
  set(MOPPE_LUV_SHADERC_COMMAND
    nix run "${CMAKE_CURRENT_SOURCE_DIR}#luv-shaderc" --)
endif()
list(APPEND MOPPE_LUV_SHADERC_COMMAND --compact)

# Portable GPU terrain orogeny (moppe/terrain/shaders/orogeny.lisp), lowered
# by luv-shaderc to MSL (Apple), SPIR-V (Linux/Windows Vulkan), or HLSL/DXIL
# (Xbox D3D12) and run over a headless NHAL compute device.
set(MOPPE_NHAL_OROGENY ${CMAKE_CURRENT_BINARY_DIR}/nhal-orogeny)
set(MOPPE_NHAL_OROGENY_SOURCE
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/terrain/shaders/orogeny.lisp)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  ${MOPPE_NHAL_OROGENY_SOURCE})
file(READ ${MOPPE_NHAL_OROGENY_SOURCE} MOPPE_NHAL_OROGENY_LISP)
string(REGEX MATCHALL "\n\\(define-shader-program [^)]*\\)"
  MOPPE_NHAL_OROGENY_FORMS "${MOPPE_NHAL_OROGENY_LISP}")
set(MOPPE_NHAL_OROGENY_PROGRAMS)
set(MOPPE_NHAL_OROGENY_STAGES)
set(MOPPE_NHAL_OROGENY_PROGRAMS_DEF
  "// Generated by CMake from orogeny.lisp's define-shader-program forms.\n")
set(MOPPE_NHAL_OROGENY_REFLECTION
  "// Generated by CMake from orogeny.lisp.\n#pragma once\n")
foreach(form IN LISTS MOPPE_NHAL_OROGENY_FORMS)
  string(REGEX REPLACE "^\n\\(define-shader-program +([^ \n]+).*" "\\1"
    program "${form}")
  string(REPLACE "-" "_" program ${program})
  list(APPEND MOPPE_NHAL_OROGENY_PROGRAMS ${program})
  list(APPEND MOPPE_NHAL_OROGENY_STAGES ${program}.compute)
  string(APPEND MOPPE_NHAL_OROGENY_PROGRAMS_DEF
    "MOPPE_OROGENY_COMPUTE(${program})\n")
  string(APPEND MOPPE_NHAL_OROGENY_REFLECTION "#include <${program}.hh>\n")
endforeach()
file(CONFIGURE OUTPUT ${MOPPE_NHAL_OROGENY}/orogeny_programs.def
  CONTENT "${MOPPE_NHAL_OROGENY_PROGRAMS_DEF}" @ONLY)
file(CONFIGURE OUTPUT ${MOPPE_NHAL_OROGENY}/orogeny_reflection.hh
  CONTENT "${MOPPE_NHAL_OROGENY_REFLECTION}" @ONLY)

function(moppe_lower_orogeny_shaders language extension outputs)
  set(written)
  foreach(stage IN LISTS MOPPE_NHAL_OROGENY_STAGES)
    string(REGEX REPLACE "[.].*" "" program ${stage})
    list(APPEND written
      ${MOPPE_NHAL_OROGENY}/${program}.hh
      ${MOPPE_NHAL_OROGENY}/${stage}.${extension})
  endforeach()
  list(REMOVE_DUPLICATES written)
  set(stages_inc
    "// Generated by CMake: the orogeny programs' ${language} code.\n")
  foreach(stage IN LISTS MOPPE_NHAL_OROGENY_STAGES)
    string(REPLACE "." "_" name ${stage})
    if(language STREQUAL "spirv")
      string(APPEND stages_inc
        "alignas (4) const unsigned char ${name}[] = {\n"
        "#embed \"${stage}.${extension}\"\n};\n")
    elseif(language STREQUAL "hlsl")
      string(APPEND stages_inc "#include <shader_${name}.h>\n")
    else()
      string(APPEND stages_inc
        "const char ${name}[] = {\n#embed \"${stage}.${extension}\"\n, 0\n};\n")
    endif()
  endforeach()
  file(CONFIGURE OUTPUT ${MOPPE_NHAL_OROGENY}/orogeny_stages_${language}.inc
    CONTENT "${stages_inc}" @ONLY)
  if(NOT TARGET moppe_nhal_orogeny_${language})
    add_custom_command(
      OUTPUT ${written}
      COMMAND ${MOPPE_LUV_SHADERC_COMMAND} --out ${MOPPE_NHAL_OROGENY}
        --target ${language} ${MOPPE_NHAL_OROGENY_SOURCE}
      DEPENDS ${MOPPE_NHAL_OROGENY_SOURCE} ${MOPPE_LUV_SHADERC}
      COMMENT "Lowering the terrain orogeny Lisp shaders to ${language}"
      VERBATIM)
    add_custom_target(moppe_nhal_orogeny_${language} DEPENDS ${written})
  endif()
  set(${outputs} ${written} PARENT_SCOPE)
endfunction()

set(MOPPE_LOCAL_EVOLUTION_SOURCES moppe/terrain/local_evolution.cc)
set(MOPPE_OROGENY_BACKEND "")
set(MOPPE_OROGENY_TARGET "")
set(MOPPE_OROGENY_SHADER_DEPS)

if(APPLE)
  set(MOPPE_OROGENY_BACKEND "metal")
  moppe_lower_orogeny_shaders(msl metal MOPPE_OROGENY_LOWERED)
  set(MOPPE_OROGENY_TARGET moppe_nhal_orogeny_msl)
  set(MOPPE_OROGENY_SHADER_DEPS ${MOPPE_OROGENY_LOWERED})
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
  list(APPEND MOPPE_LOCAL_EVOLUTION_SOURCES
    moppe/terrain/gpu_evolution.cc
    moppe/terrain/orogeny_metal.mm)
  set_source_files_properties(moppe/terrain/orogeny_metal.mm PROPERTIES
    COMPILE_OPTIONS "-fobjc-arc")
elseif(MOPPE_XBOX_GAME)
  set(MOPPE_OROGENY_BACKEND "d3d12")
  find_program(MOPPE_DXC dxc REQUIRED)
  moppe_lower_orogeny_shaders(hlsl hlsl MOPPE_OROGENY_LOWERED)
  set(MOPPE_OROGENY_DXIL)
  foreach(stage IN LISTS MOPPE_NHAL_OROGENY_STAGES)
    string(REPLACE "." "_" entry ${stage})
    add_custom_command(
      OUTPUT ${MOPPE_NHAL_OROGENY}/shader_${entry}.h
      COMMAND ${MOPPE_DXC} -O3 -Gis -T cs_6_0 -E ${entry}
        -Fh ${MOPPE_NHAL_OROGENY}/shader_${entry}.h -Vn shader_${entry}
        ${MOPPE_NHAL_OROGENY}/${stage}.hlsl
      DEPENDS ${MOPPE_NHAL_OROGENY}/${stage}.hlsl
      VERBATIM)
    list(APPEND MOPPE_OROGENY_DXIL ${MOPPE_NHAL_OROGENY}/shader_${entry}.h)
  endforeach()
  add_custom_target(moppe_nhal_orogeny_dxil DEPENDS ${MOPPE_OROGENY_DXIL})
  set(MOPPE_OROGENY_TARGET moppe_nhal_orogeny_dxil)
  set(MOPPE_OROGENY_SHADER_DEPS ${MOPPE_OROGENY_LOWERED} ${MOPPE_OROGENY_DXIL})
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
    moppe_lower_orogeny_shaders(spirv spv MOPPE_OROGENY_LOWERED)
    set(MOPPE_OROGENY_TARGET moppe_nhal_orogeny_spirv)
    set(MOPPE_OROGENY_SHADER_DEPS ${MOPPE_OROGENY_LOWERED})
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
      INCLUDE_DIRECTORIES "${MOPPE_NHAL_OROGENY}"
      OBJECT_DEPENDS "${MOPPE_OROGENY_SHADER_DEPS}")
endif()

set(MOPPE_WORLD_SOURCES
  moppe/game/place_names.cc
  moppe/game/generated_world.cc
  moppe/game/disturbance.cc
  moppe/game/world_cache.cc
  moppe/game/land.cc
  moppe/game/forest_plan.cc
  moppe/game/forest_recruitment.cc
  moppe/game/relief_map.cc
  moppe/terrain/fine_terrain_cache.cc
  moppe/file_output.cc
)

set(MOPPE_SIMULATION_SOURCES
  moppe/mov/glider.cc
  moppe/mov/parachute.cc
  moppe/mov/pogo.cc
  moppe/mov/vehicle.cc
  moppe/mov/rigid_bike.cc
  moppe/mov/ground_patch.cc
  moppe/mov/car.cc
  moppe/mov/helicopter.cc
  moppe/mov/hull_water.cc
  moppe/mov/boat.cc
  moppe/mov/jet_ski.cc
  moppe/mov/tractor.cc
  moppe/game/chase_camera.cc
  moppe/game/game_session.cc
  moppe/game/game_session_body.cc
  moppe/game/play_director.cc
  moppe/game/cruise_camera.cc
  moppe/game/adventure_camera.cc
  moppe/game/game_session_bike.cc
  moppe/game/game_session_camera.cc
  moppe/game/game_session_reach.cc
  moppe/game/game_session_vehicles.cc
  moppe/game/surroundings.cc
  moppe/game/rescue.cc
  moppe/game/sling.cc
  moppe/game/stars.cc
  moppe/game/dust.cc
  moppe/game/snow.cc
  moppe/game/ice_trail.cc
  moppe/game/water_spray.cc
  moppe/game/walker_world.cc
)

set(MOPPE_SCENE_SOURCES
  moppe/game/graphics_settings.cc
  moppe/game/launch_options.cc
  moppe/game/frame_view.cc
  moppe/game/daylight.cc
  moppe/game/weather.cc
  moppe/gfx/tga.cc
  moppe/game/surface_presentation.cc
  moppe/game/water_presentation.cc
  moppe/game/shore_surf.cc
  moppe/game/waterfall_surface.cc
  moppe/game/bridge_render.cc
  moppe/game/cinematic_flight.cc
  moppe/game/opening.cc
  moppe/game/cairn.cc
  moppe/game/building_materials.cc
  moppe/game/building_render.cc
  moppe/game/convivial_places.cc
  moppe/game/kiosk_map.cc
  moppe/game/places.cc
  moppe/game/directions.cc
  moppe/game/fingerposts.cc
  moppe/game/bus.cc
  moppe/game/bus_render.cc
  moppe/game/walker_render.cc
  moppe/game/model_mesh.cc
  moppe/game/animal_render.cc
  moppe/game/hens.cc
  moppe/game/blob_shadow.cc
  moppe/game/sprites.cc
  moppe/game/glider_render.cc
  moppe/game/parachute_render.cc
  moppe/game/fire_hose.cc
  moppe/game/fire_hose_render.cc
  moppe/game/fire_truck.cc
  moppe/game/heli_bucket_render.cc
  moppe/game/heli_bucket.cc
  moppe/game/fire_truck_render.cc
  moppe/game/demo_staging.cc
  moppe/game/staging_lane.cc
  moppe/game/equipment_step.cc
  moppe/game/harvester_render.cc
  moppe/game/pickup_render.cc
  moppe/game/rally_car_render.cc
  moppe/game/police_car_render.cc
  moppe/game/work_trucks_render.cc
  moppe/game/aircraft_render.cc
  moppe/game/nasa_shuttle_render.cc
  moppe/game/lunar_realm.cc
  moppe/game/phone.cc
  moppe/game/programming_terminal.cc
  moppe/game/arcade.cc
  moppe/game/fun_trucks_render.cc
  moppe/game/trailhead_base.cc
  moppe/game/trailhead_base_render.cc
  moppe/game/rescue_cutscene.cc
  moppe/game/air_mail.cc
  moppe/game/pogo_render.cc
  moppe/game/water_cannon.cc
  moppe/game/wildfire.cc
  moppe/game/world_ground.cc
  moppe/game/way_back.cc
  moppe/game/car_render.cc
  moppe/game/jeep_render.cc
  moppe/game/helicopter_render.cc
  moppe/game/boat_render.cc
  moppe/game/jet_ski_render.cc
  moppe/game/snowmobile_render.cc
  moppe/game/tractor_render.cc
  moppe/game/caddy_render.cc
  moppe/game/mountain_bike_render.cc
  moppe/game/long_john_render.cc
  moppe/game/vehicle_render.cc
  moppe/game/scene_lights.cc
  moppe/game/customizer.cc
  moppe/game/cursor.cc
  moppe/game/ground_marks.cc
  moppe/game/hud.cc
  moppe/game/action_wheel.cc
  moppe/game/interaction.cc
  moppe/game/trip_planner.cc
  moppe/game/letters.cc
  moppe/game/letter_camera.cc
  moppe/game/letter_hud.cc
  moppe/game/notebook.cc
  moppe/game/world_survey.cc
  moppe/game/map_sheet.cc
  moppe/game/map_vectors.cc
  moppe/game/map_ground.cc
  moppe/game/navigator.cc
  moppe/game/forest.cc
  moppe/game/boulders.cc
  moppe/game/river_stones.cc
  moppe/game/mushrooms.cc
  moppe/game/animals.cc
  moppe/game/camp.cc
  moppe/game/scan.cc
  moppe/game/affordances.cc
  moppe/game/fleet_render.cc
  moppe/game/machine.cc
  moppe/game/machine_controls.cc
  moppe/game/companion.cc
  moppe/game/companion_wire.cc
  moppe/game/companion_link.cc
  moppe/game/companion_transport.cc
  moppe/game/video.cc
  moppe/game/world_audit.cc
  moppe/game/station_render.cc
  moppe/game/railway.cc
  moppe/game/rail_route.cc
  moppe/game/lift_bridge.cc
  moppe/game/alpine_city.cc
  moppe/game/train_model.cc
  moppe/game/field_guide.cc
  moppe/game/trail_drive.cc
  moppe/game/car_turn.cc
  moppe/game/structure_shading.cc
  moppe/game/star_render.cc
  moppe/game/dust_render.cc
  moppe/game/ice_render.cc
  moppe/game/water_spray_render.cc
)
if(APPLE)
  list(APPEND MOPPE_SCENE_SOURCES moppe/game/companion_relay_apple.mm)
  set_source_files_properties(moppe/game/companion_relay_apple.mm PROPERTIES
    COMPILE_OPTIONS "-fobjc-arc"
    SKIP_UNITY_BUILD_INCLUSION ON)
endif()

set(MOPPE_ENGINE_SOURCES
  atelier/tree.cc
  moppe/game/world_places.cc
  ${MOPPE_SIMULATION_SOURCES}
  ${MOPPE_SCENE_SOURCES}
  moppe/game/companionship.cc
  moppe/game/demo_pilot.cc
  moppe/game/parking.cc
  moppe/game/player_render.cc
  moppe/game/boarding.cc
  moppe/game/sky_clock.cc
  moppe/game/terrain.cc
  moppe/game/sauna.cc
  moppe/game/sauna_room.cc
  moppe/game/sauna_visit.cc
  moppe/game/sauna_site.cc
  moppe/game/sauna_model.cc
  moppe/game/sauna_fx.cc
  moppe/game/sauna_pack.cc
  moppe/game/sauna_ladder.cc
  moppe/game/sauna_pour.cc
  moppe/game/sauna_seat.cc
  moppe/game/sauna_view.cc
  moppe/game/sauna_peers.cc
  moppe/game/sauna_stove.cc
  moppe/game/riga_sites.cc
  moppe/game/site_frame.cc
  moppe/game/riga_walk.cc
  moppe/game/riga_landscape.cc
  moppe/game/riga_play.cc
  moppe/game/yard.cc
  moppe/game/riga_fx.cc
  moppe/game/sand_play.cc
  moppe/game/sand_play_draw.cc
  moppe/game/sand_digger.cc
  moppe/game/sand_digger_draw.cc
  moppe/game/atmosphere.cc
  moppe/game/waterworks.cc
  moppe/game/irrigation.cc
  moppe/game/irrigation_draw.cc
  moppe/game/irrigation_play.cc
  moppe/game/lawn.cc
  moppe/game/tiled_texture.cc
  moppe/game/map_projection.cc
)

set(MOPPE_APPLICATION_SOURCES
  moppe/game/capture_cameras.cc
  moppe/game/frame_capture.cc
  moppe/game/game.cc
  moppe/game/game_audio.cc
  moppe/game/game_camp.cc
  moppe/game/game_map.cc
  moppe/game/game_company.cc
  moppe/game/game_draw.cc
  moppe/game/game_render.cc
  moppe/game/game_step.cc
  moppe/game/game_yard.cc
  moppe/game/game_world.cc
  moppe/game/heads_up.cc
  moppe/game/world_survey_hud.cc
  moppe/game/opening_director.cc
  moppe/game/point_hud.cc
  moppe/game/point_play.cc
  moppe/game/point_staging.cc
  moppe/game/studio_control.cc
  moppe/game/walk_scripts.cc
  moppe/game/seed_memory.cc
  moppe/game/world_loading.cc
  moppe/game/game_sauna.cc
  moppe/game/downhill_clock.cc
)

set(MOPPE_APPLE_COMMON_SOURCES
  moppe/platform/apple/apple_common.mm
  moppe/platform/apple/game_controller.mm
)

function(moppe_configure_code_target target)
  set(scope PRIVATE)
  if(ARGC GREATER 1)
    set(scope ${ARGV1})
  endif()
  # Public simulation and drawing signatures can borrow synchronous
  # callbacks through NXT's header-only function_ref.
  target_include_directories(${target} ${scope}
    ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/nxt/src)
  if(MOPPE_CLANG_RESOURCE_DIR)
    # signal.hh also uses SSE2 in the engine's callers.
    target_include_directories(${target} SYSTEM BEFORE ${scope}
      ${MOPPE_CLANG_RESOURCE_DIR}/include)
  endif()
  if(WIN32 AND NOT MOPPE_WINDOWS_DESKTOP)
    # MSVC's stable_sort needs aligned temporary storage for SIMD values.
    target_compile_definitions(${target} ${scope} _ENABLE_EXTENDED_ALIGNED_STORAGE)
    target_compile_definitions(${target} PRIVATE
      NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
  endif()
  # No precompiled header: with one, Emscripten's clang 23 (and the MinGW
  # build, with the same errors) no longer sees astronomy::Julian_year as a
  # unit. Unity batches already share the mp-units parse.
  target_link_libraries(${target} ${scope}
    mp-units::mp-units
    nanoarrow::nanoarrow
    box3d::box3d
    core-math)
  if(MOPPE_ENABLE_TRACY)
    target_link_libraries(${target} ${scope} Tracy::TracyClient)
  endif()
endfunction()

# Only the formatter in NXT's coroutine runtime needs a compiled object.
# Share it with the atelier. Keep the deck and layout headers local to
# the implementation files that use them.
add_library(moppe-nxt STATIC nxt/src/nxtrt/format.cpp)
target_include_directories(moppe-nxt PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/nxt/src)
if(MOPPE_PROFILE_ALLOCATIONS)
  if(NOT ((APPLE AND NOT MOPPE_MOBILE_APPLE) OR CMAKE_SYSTEM_NAME STREQUAL "Linux"))
    message(FATAL_ERROR "Allocation tracing requires a macOS or Linux desktop build")
  endif()
  # Only diagnostic builds replace the global allocation operators.
  target_sources(moppe-nxt PRIVATE nxt/src/nxtrt/alloc_trace.cpp)
  set_property(SOURCE moppe/platform/sdl/host.cc APPEND PROPERTY
    COMPILE_DEFINITIONS MOPPE_PROFILE_ALLOCATIONS)
endif()
set_source_files_properties(moppe/game/interaction.cc moppe/game/letters.cc
  moppe/game/game.cc moppe/game/game_step.cc moppe/game/point_play.cc
  moppe/game/trip_planner.cc moppe/game/companionship.cc
  moppe/game/walker.cc moppe/game/play_director.cc moppe/game/cruise_camera.cc
  moppe/game/adventure_camera.cc moppe/game/world_loading.cc
  moppe/game/notebook.cc moppe/game/world_survey.cc moppe/game/game_world.cc
  PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

# The renderer and the small atelier drive the same frame game. No world
# shaders, assets or engine objects are needed to exercise its rules.
add_library(moppe-frames STATIC EXCLUDE_FROM_ALL
  moppe/renderer/core/frames.cc
  moppe/renderer/core/frame_queue.cc)
target_include_directories(moppe-frames PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/nxt/src)
target_link_libraries(moppe-frames PRIVATE moppe-nxt)
if(MOPPE_ENABLE_TRACY)
  target_link_libraries(moppe-frames PRIVATE Tracy::TracyClient)
endif()

# The fingerprint and bakers take only the deterministic CPU path. Flight
# and the game can also run the same solver on a headless compute device.
function(moppe_component name)
  add_library(${name} STATIC EXCLUDE_FROM_ALL ${ARGN})
  moppe_configure_code_target(${name} PUBLIC)
endfunction()

moppe_component(moppe-formation ${MOPPE_FORMATION_SOURCES})
moppe_component(moppe-evolution ${MOPPE_LOCAL_EVOLUTION_SOURCES})
target_link_libraries(moppe-evolution PUBLIC moppe-formation)
if(TARGET moppe-nhal-device)
  target_link_libraries(moppe-evolution PUBLIC moppe-nhal-device)
endif()
if(MOPPE_OROGENY_TARGET)
  add_dependencies(moppe-evolution ${MOPPE_OROGENY_TARGET})
endif()

moppe_component(moppe-surface moppe/map/surface.cc ${MOPPE_TERRAIN_SOURCES})
target_link_libraries(moppe-surface PUBLIC moppe-formation)
moppe_component(moppe-world ${MOPPE_WORLD_SOURCES})
target_link_libraries(moppe-world PUBLIC moppe-surface)

moppe_component(moppe-input moppe/platform/input.cc)
moppe_component(moppe-draw
  moppe/render/draw.cc
  moppe/render/panels.cc
  moppe/render/tube.cc
  moppe/render/surface_detail.cc
  moppe/render/weave.cc)
moppe_component(moppe-hiker ${MOPPE_HIKER_SOURCES})
# Independently edited pose, customisation and capsule code.
set_target_properties(moppe-hiker PROPERTIES UNITY_BUILD OFF)
target_link_libraries(moppe-hiker PUBLIC moppe-draw PRIVATE moppe-nxt)
moppe_component(moppe-render ${MOPPE_RENDER_SOURCES})
target_link_libraries(moppe-render PUBLIC moppe-draw moppe-surface)

add_library(moppe-headless OBJECT EXCLUDE_FROM_ALL moppe/platform/headless.cc)
moppe_configure_code_target(moppe-headless)
target_compile_definitions(moppe-headless PRIVATE
  MOPPE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

add_library(moppe-engine STATIC ${MOPPE_ENGINE_SOURCES})
moppe_configure_code_target(moppe-engine PUBLIC)
target_link_libraries(moppe-engine PUBLIC
  moppe-evolution moppe-world moppe-hiker moppe-render moppe-input
  PRIVATE moppe-nxt)
if(APPLE)
  target_link_libraries(moppe-engine PRIVATE "-framework Foundation")
elseif(WIN32)
  target_link_libraries(moppe-engine PRIVATE ws2_32 iphlpapi)
endif()

# The application shell is also the entry to the headless core probe.
# Host-specific defaults stay in main.cc.
moppe_component(moppe-game ${MOPPE_APPLICATION_SOURCES})
target_link_libraries(moppe-game PUBLIC moppe-engine PRIVATE moppe-nxt)

function(moppe_configure_apple_target target)
  target_compile_options(${target} PRIVATE
    $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
  set_target_properties(${target} PROPERTIES
    XCODE_ATTRIBUTE_CLANG_ENABLE_OBJC_ARC "YES")
  target_link_libraries(${target} PRIVATE
    "-framework Foundation"
    "-framework CoreGraphics"
    "-framework AVFoundation"
    "-framework GameController")
endfunction()

if(APPLE AND NOT MOPPE_MOBILE_APPLE)
  add_library(moppe-apple-test OBJECT EXCLUDE_FROM_ALL
    moppe/platform/apple/apple_common.mm)
  moppe_configure_code_target(moppe-apple-test)
  moppe_configure_apple_target(moppe-apple-test)
  target_compile_definitions(moppe-apple-test PRIVATE
    MOPPE_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
endif()

# NHAL, the renderer's hardware layer (docs/nhal.md). Its world programs are
# Luv's Lisp, lowered by luv-shaderc (configured above).

set(MOPPE_NHAL_WORLD ${CMAKE_CURRENT_BINARY_DIR}/nhal-world)
set(MOPPE_NHAL_WORLD_SOURCE
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/world.lisp)
set(MOPPE_NHAL_WORLD_SHADER_MODULES
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/site/shaders/genesis.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/core/quantities.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/core/shared.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/core/sky.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/core/scene.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/core/hzb.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/core/text.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/core/dial.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/core/post.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/core/material_guides.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/core/indirect.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/world/terrain-snow.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/world/ground-detail.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/world/terrain.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/world/gi.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/world/forest.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/world/far_canopy.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/world/stand_bricks.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/world/shrub-beds.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/world/sea-buckthorn.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/world/grass.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/world/shrubs.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/world/boulders.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/world/water.lisp
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/world/water-plants.lisp)
# The world programs are the define-shader-program forms across the renderer's
# core/ and world/ Lisp shader modules (loaded by world.lisp): a form with a
# :compute stage is a compute program, one with a :fragment stage is drawn,
# and one with only a :vertex stage is a shadow caster. Everything that must
# name every program (the stages luv-shaderc lowers, the embedded code, and
# the renderer's WorldShaders) is generated from them.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  ${MOPPE_NHAL_WORLD_SOURCE} ${MOPPE_NHAL_WORLD_SHADER_MODULES})
set(MOPPE_NHAL_WORLD_LISP "")
foreach(shader_mod IN LISTS MOPPE_NHAL_WORLD_SOURCE
    MOPPE_NHAL_WORLD_SHADER_MODULES)
  file(READ ${shader_mod} shader_mod_text)
  string(APPEND MOPPE_NHAL_WORLD_LISP "\n${shader_mod_text}")
endforeach()
string(REGEX MATCHALL "\n\\(define-shader-program [^)]*\\)" MOPPE_NHAL_WORLD_FORMS
  "${MOPPE_NHAL_WORLD_LISP}")
string(REGEX MATCHALL "\\(define-shader-program " MOPPE_NHAL_WORLD_STARTS
  "${MOPPE_NHAL_WORLD_LISP}")
list(LENGTH MOPPE_NHAL_WORLD_STARTS MOPPE_NHAL_WORLD_STARTS_COUNT)
list(LENGTH MOPPE_NHAL_WORLD_FORMS MOPPE_NHAL_WORLD_FORMS_COUNT)
if(MOPPE_NHAL_WORLD_FORMS_COUNT EQUAL 0
    OR NOT MOPPE_NHAL_WORLD_FORMS_COUNT EQUAL MOPPE_NHAL_WORLD_STARTS_COUNT)
  message(FATAL_ERROR
    "world.lisp: ${MOPPE_NHAL_WORLD_STARTS_COUNT} define-shader-program "
    "forms but ${MOPPE_NHAL_WORLD_FORMS_COUNT} read; each must start a line "
    "and keep its stages up to the closing parenthesis")
endif()
set(MOPPE_NHAL_WORLD_DRAWN)
set(MOPPE_NHAL_WORLD_CASTERS)
set(MOPPE_NHAL_WORLD_COMPUTED)
set(MOPPE_GUIDED_MATERIALS "")
set(MOPPE_NHAL_WORLD_PROGRAMS_DEF
  "// Generated by CMake from world.lisp's define-shader-program forms.\n")
foreach(form IN LISTS MOPPE_NHAL_WORLD_FORMS)
  string(REGEX REPLACE "^\n\\(define-shader-program +([^ \n]+).*" "\\1" program
    "${form}")
  string(REPLACE "-" "_" program ${program})
  if(program MATCHES "^(.+)_guided$")
    string(APPEND MOPPE_GUIDED_MATERIALS
      "MOPPE_GUIDED(${CMAKE_MATCH_1}, ${program}, true)\n")
  elseif(program MATCHES "^(.+)_overlay$")
    string(APPEND MOPPE_GUIDED_MATERIALS
      "MOPPE_GUIDED(${CMAKE_MATCH_1}, ${program}, false)\n")
  endif()
  if(form MATCHES ":compute")
    list(APPEND MOPPE_NHAL_WORLD_COMPUTED ${program})
    string(APPEND MOPPE_NHAL_WORLD_PROGRAMS_DEF
      "MOPPE_WORLD_COMPUTE(${program})\n")
  elseif(form MATCHES ":fragment")
    list(APPEND MOPPE_NHAL_WORLD_DRAWN ${program})
    string(APPEND MOPPE_NHAL_WORLD_PROGRAMS_DEF
      "MOPPE_WORLD_DRAWN(${program})\n")
  else()
    list(APPEND MOPPE_NHAL_WORLD_CASTERS ${program})
    string(APPEND MOPPE_NHAL_WORLD_PROGRAMS_DEF
      "MOPPE_WORLD_CASTER(${program})\n")
  endif()
endforeach()
set(MOPPE_NHAL_WORLD_REFLECTION "// Generated by CMake from world.lisp.
#pragma once
")
foreach(program IN LISTS MOPPE_NHAL_WORLD_DRAWN MOPPE_NHAL_WORLD_CASTERS
    MOPPE_NHAL_WORLD_COMPUTED)
  string(APPEND MOPPE_NHAL_WORLD_REFLECTION "#include <${program}.hh>\n")
endforeach()
file(CONFIGURE OUTPUT ${MOPPE_NHAL_WORLD}/world_reflection.hh
  CONTENT "${MOPPE_NHAL_WORLD_REFLECTION}" @ONLY)
file(CONFIGURE OUTPUT ${MOPPE_NHAL_WORLD}/world_programs.def
  CONTENT "${MOPPE_NHAL_WORLD_PROGRAMS_DEF}" @ONLY)
file(CONFIGURE OUTPUT ${MOPPE_NHAL_WORLD}/world_guides.def
  CONTENT "${MOPPE_GUIDED_MATERIALS}" @ONLY)
# The streamed vertex's layout, which shaders/core/scene.lisp states as
# (:field word) rows and renderer/core/resources.cc holds render::Vertex to.
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/core/scene.lisp
  MOPPE_NHAL_SCENE_LISP)
string(REGEX MATCHALL "\\(:[a-z]+ [0-9]+\\)" MOPPE_NHAL_VERTEX_ROWS
  "${MOPPE_NHAL_SCENE_LISP}")
set(MOPPE_NHAL_VERTEX_HEADER "// Generated by CMake from world.lisp's *streamed-vertex*.
#pragma once
namespace moppe::nhal::streamed_vertex {
")
foreach(row IN LISTS MOPPE_NHAL_VERTEX_ROWS)
  string(REGEX REPLACE "^\\(:([a-z]+) ([0-9]+)\\)$" "  inline constexpr unsigned \\1 = \\2;\n"
    row "${row}")
  string(APPEND MOPPE_NHAL_VERTEX_HEADER "${row}")
endforeach()
string(APPEND MOPPE_NHAL_VERTEX_HEADER "}\n")
file(CONFIGURE OUTPUT ${MOPPE_NHAL_WORLD}/streamed_vertex.hh
  CONTENT "${MOPPE_NHAL_VERTEX_HEADER}" @ONLY)
# The tree classes' tiers, which shaders/world/forest.lisp states as
# (:tree-name numbers) rows (*tree-steps*) and ForestPass reads.
string(REGEX MATCHALL "\\(:tree-[a-z-]+( [0-9]+)+\\)" MOPPE_NHAL_TREE_ROWS
  "${MOPPE_NHAL_WORLD_LISP}")
set(MOPPE_NHAL_TREE_HEADER "// Generated by CMake from world.lisp's *tree-steps*.
#pragma once
namespace moppe::nhal::tree_steps {
")
foreach(row IN LISTS MOPPE_NHAL_TREE_ROWS)
  string(REGEX REPLACE "^\\(:tree-([a-z-]+) ([0-9 ]+)\\)$" "\\1;\\2" row "${row}")
  list(POP_FRONT row name)
  string(REPLACE "-" "_" name ${name})
  string(REPLACE " " ";" row "${row}")
  list(LENGTH row count)
  string(REPLACE ";" ", " numbers "${row}")
  if(count EQUAL 1)
    string(APPEND MOPPE_NHAL_TREE_HEADER
      "  inline constexpr unsigned ${name} = ${numbers};\n")
  else()
    string(APPEND MOPPE_NHAL_TREE_HEADER
      "  inline constexpr unsigned ${name}[] = {${numbers}};\n")
  endif()
endforeach()
string(APPEND MOPPE_NHAL_TREE_HEADER "}\n")
file(CONFIGURE OUTPUT ${MOPPE_NHAL_WORLD}/tree_steps.hh
  CONTENT "${MOPPE_NHAL_TREE_HEADER}" @ONLY)
set(MOPPE_NHAL_WORLD_STAGES)
foreach(program IN LISTS MOPPE_NHAL_WORLD_DRAWN)
  list(APPEND MOPPE_NHAL_WORLD_STAGES ${program}.vertex ${program}.fragment)
endforeach()
foreach(program IN LISTS MOPPE_NHAL_WORLD_CASTERS)
  list(APPEND MOPPE_NHAL_WORLD_STAGES ${program}.vertex)
endforeach()
foreach(program IN LISTS MOPPE_NHAL_WORLD_COMPUTED)
  list(APPEND MOPPE_NHAL_WORLD_STAGES ${program}.compute)
endforeach()

# Lowers world.lisp to LANGUAGE (msl, hlsl, spirv, or wgsl), whose stage
# files end in EXTENSION, once per build: the custom target
# moppe_nhal_world_LANGUAGE owns the command (Xcode lets one target own it).
# Sets OUTPUTS to every file it writes: each program's reflection header and
# stages.
function(moppe_lower_world_shaders language extension outputs)
  set(written)
  foreach(stage IN LISTS MOPPE_NHAL_WORLD_STAGES)
    string(REGEX REPLACE "[.].*" "" program ${stage})
    list(APPEND written
      ${MOPPE_NHAL_WORLD}/${program}.hh
      ${MOPPE_NHAL_WORLD}/${stage}.${extension})
  endforeach()
  list(REMOVE_DUPLICATES written)
  # The stages' code as the backend's world_shaders_<backend>.cc includes
  # it: #embed cannot sit in a macro, so the declarations are written here
  # instead of by hand, one array per stage named <program>_<stage>.
  set(stages_inc "// Generated by CMake: the world programs' ${language} code.\n")
  foreach(stage IN LISTS MOPPE_NHAL_WORLD_STAGES)
    string(REPLACE "." "_" name ${stage})
    if(language STREQUAL "spirv")
      string(APPEND stages_inc
        "alignas (4) const unsigned char ${name}[] = {\n"
        "#embed \"${stage}.${extension}\"\n};\n")
    elseif(language STREQUAL "hlsl")
      string(APPEND stages_inc "#include <shader_${name}.h>\n")
    else()
      string(APPEND stages_inc
        "const char ${name}[] = {\n#embed \"${stage}.${extension}\"\n, 0\n};\n")
    endif()
  endforeach()
  file(CONFIGURE OUTPUT ${MOPPE_NHAL_WORLD}/world_stages_${language}.inc
    CONTENT "${stages_inc}" @ONLY)
  if(NOT TARGET moppe_nhal_world_${language})
    add_custom_command(
      OUTPUT ${written}
      COMMAND ${MOPPE_LUV_SHADERC_COMMAND} --out ${MOPPE_NHAL_WORLD}
        --target ${language} ${MOPPE_NHAL_WORLD_SOURCE}
      DEPENDS ${MOPPE_NHAL_WORLD_SOURCE} ${MOPPE_LUV_SHADERC}
        ${MOPPE_NHAL_WORLD_SHADER_MODULES}
      COMMENT "Lowering the renderer's Lisp shaders to ${language}"
      VERBATIM)
    add_custom_target(moppe_nhal_world_${language} DEPENDS ${written})
  endif()
  set(${outputs} ${written} PARENT_SCOPE)
endfunction()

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
  moppe/renderer/world/boulders_pass.cc
  moppe/renderer/world/forest_pass.cc
  moppe/renderer/world/grass_pass.cc
  moppe/renderer/world/terrain_pass.cc
  moppe/renderer/world/water_pass.cc
  moppe/renderer/world/world_renderer.cc
)
set(MOPPE_NHAL_RENDERER_SOURCES
  ${MOPPE_RENDERER_CORE_SOURCES}
  ${MOPPE_RENDERER_WORLD_SOURCES}
)

# Compile the survey against its own reflection, even when the caller
# embeds the same programs in the larger world shader set.
set(MOPPE_SITE_SHADERS ${CMAKE_CURRENT_BINARY_DIR}/site-shaders)
set(MOPPE_SITE_SHADER_SOURCE
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/site/shaders/genesis.lisp)
function(moppe_genesis language extension)
  if(TARGET moppe-genesis)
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
  add_library(moppe-genesis STATIC EXCLUDE_FROM_ALL moppe/site/genesis.cc)
  target_include_directories(moppe-genesis PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
    PRIVATE ${MOPPE_SITE_SHADERS})
  target_link_libraries(moppe-genesis PUBLIC mp-units::mp-units)
  add_dependencies(moppe-genesis moppe_site_shaders)
endfunction()

# Adds the NHAL renderer to TARGET, with its world programs embedded in
# LANGUAGE through WORLD_SHADERS (world_shaders_<backend>.cc).
function(moppe_add_nhal_renderer target language extension world_shaders)
  moppe_lower_world_shaders(${language} ${extension} lowered)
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
  # Relowered shaders recompile what includes or embeds them. Xcode's
  # browsing target lists these sources too, and an object dependency there
  # would give the lowering a second owner; the target dependency orders it.
  if(NOT CMAKE_GENERATOR STREQUAL "Xcode")
    set_source_files_properties(
      ${MOPPE_NHAL_RENDERER_SOURCES} ${world_shaders}
      TARGET_DIRECTORY ${target} PROPERTIES OBJECT_DEPENDS "${lowered}")
  endif()
endfunction()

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

# Tests are configured for IDEs and CTest, but excluded from the default build.
# The rules can also run headless, without game assets, SDL or a GPU.
if(BUILD_TESTING AND NOT MOPPE_MOBILE_APPLE)
  add_library(moppe-runtime-checks OBJECT EXCLUDE_FROM_ALL
    tests/test_main.cc tests/runtime/decision_test.cc
    tests/game/dawn_vote_test.cc
    tests/runtime/process_test.cc tests/render/frames_test.cc)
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
    tests/quaternion_test.cc
    tests/units_test.cc
    tests/pacioli_test.cc
    tests/lavoir/buffer_test.cc
    tests/lavoir/wave_test.cc
    tests/spatial/bundle_test.cc
    tests/spatial/bundle_storage_test.cc
    tests/spatial/footprint_test.cc
    tests/terrain/domain_test.cc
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
    tests/game/water_spray_test.cc
    tests/file_output_test.cc
    tests/game/tiled_texture_test.cc
    tests/terrain/downhill_test.cc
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
    tests/render/motion_history_test.cc
    tests/render/ray_geometry_test.cc moppe/renderer/core/ray_geometry.cc)
  set_source_files_properties(tests/render/ray_geometry_test.cc
    moppe/renderer/core/ray_geometry.cc PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
  if(MOPPE_HAS_VULKAN)
    target_sources(moppe-tests PRIVATE tests/render/vulkan_buffer_test.cc)
    set_source_files_properties(tests/render/vulkan_buffer_test.cc
      PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
  endif()
  if(MOPPE_OROGENY_BACKEND)
    target_sources(moppe-tests PRIVATE tests/terrain/orogeny_dispatch_test.cc)
    set_source_files_properties(tests/render/shader_units_test.cc
      tests/terrain/orogeny_dispatch_test.cc
      PROPERTIES
        SKIP_UNITY_BUILD_INCLUSION ON
        INCLUDE_DIRECTORIES "${MOPPE_NHAL_OROGENY}"
        OBJECT_DEPENDS "${MOPPE_OROGENY_SHADER_DEPS}")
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
  add_test(NAME moppe-tests COMMAND moppe-tests)
endif()

if(APPLE AND MOPPE_IOS)
  set(MOPPE_IOS_ASSETS
    ${CMAKE_CURRENT_SOURCE_DIR}/moppe/platform/ios/Assets.xcassets)
  set_source_files_properties(${MOPPE_IOS_ASSETS} PROPERTIES
    MACOSX_PACKAGE_LOCATION Resources)

  add_executable(moppe-ios MACOSX_BUNDLE
    moppe/game/main.cc
    ${MOPPE_APPLE_COMMON_SOURCES}
    moppe/platform/ios/main_ios.mm
    ${MOPPE_IOS_ASSETS}
  )
  target_link_libraries(moppe-ios PRIVATE moppe-game)
  target_compile_definitions(moppe-ios PRIVATE MOPPE_PHONE_WORLD)
  moppe_configure_apple_target(moppe-ios)
  moppe_add_nhal_renderer(moppe-ios msl metal
    moppe/renderer/world_shaders_metal.cc)
  set_source_files_properties(moppe/platform/ios/main_ios.mm
    TARGET_DIRECTORY moppe-ios PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
  target_link_libraries(moppe-ios PRIVATE
    "-framework Metal" "-weak_framework MetalFX" "-framework QuartzCore"
    "-framework MetalKit")
  target_link_libraries(moppe-ios PRIVATE "-framework UIKit")
  set_target_properties(moppe-ios PROPERTIES
    OUTPUT_NAME "Moppe"
    XCODE_GENERATE_SCHEME TRUE
    MACOSX_BUNDLE_INFO_PLIST
      ${CMAKE_CURRENT_SOURCE_DIR}/moppe/platform/ios/Info.plist.in
    MACOSX_BUNDLE_BUNDLE_NAME "Moppe"
    MACOSX_BUNDLE_GUI_IDENTIFIER "se.brockman.moppe"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${MOPPE_VERSION}"
    MACOSX_BUNDLE_BUNDLE_VERSION "${MOPPE_BUILD_NUMBER}"
    XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME "AppIcon"
    XCODE_ATTRIBUTE_CURRENT_PROJECT_VERSION "${MOPPE_BUILD_NUMBER}"
    XCODE_ATTRIBUTE_DEBUG_INFORMATION_FORMAT "dwarf-with-dsym"
    XCODE_ATTRIBUTE_GCC_GENERATE_DEBUGGING_SYMBOLS "YES"
    XCODE_ATTRIBUTE_INSTALL_PATH "$(LOCAL_APPS_DIR)"
    XCODE_ATTRIBUTE_MARKETING_VERSION "${MOPPE_VERSION}"
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "se.brockman.moppe"
    XCODE_ATTRIBUTE_SKIP_INSTALL "NO"
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2")
  add_custom_command(TARGET moppe-ios POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      ${CMAKE_CURRENT_SOURCE_DIR}/textures
      $<TARGET_BUNDLE_CONTENT_DIR:moppe-ios>/textures
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      ${CMAKE_CURRENT_SOURCE_DIR}/data
      $<TARGET_BUNDLE_CONTENT_DIR:moppe-ios>/data
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      ${CMAKE_CURRENT_SOURCE_DIR}/fonts
      $<TARGET_BUNDLE_CONTENT_DIR:moppe-ios>/fonts
    COMMENT "Bundling assets into Moppe.app (iOS)")
endif()

if(APPLE AND MOPPE_TVOS)
  add_executable(moppe-tvos MACOSX_BUNDLE
    moppe/game/main.cc
    ${MOPPE_APPLE_COMMON_SOURCES}
    moppe/platform/tvos/main_tvos.mm
  )
  target_link_libraries(moppe-tvos PRIVATE moppe-game)
  moppe_configure_apple_target(moppe-tvos)
  moppe_add_nhal_renderer(moppe-tvos msl metal
    moppe/renderer/world_shaders_metal.cc)
  set_source_files_properties(moppe/platform/tvos/main_tvos.mm
    TARGET_DIRECTORY moppe-tvos PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
  target_link_libraries(moppe-tvos PRIVATE
    "-framework Metal" "-weak_framework MetalFX" "-framework QuartzCore"
    "-framework MetalKit")
  target_compile_definitions(moppe-tvos PRIVATE
    MOPPE_DEFAULT_APPLE_TV_GRAPHICS)
  if(MOPPE_TVOS_BAKED_WORLD)
    if(NOT IS_DIRECTORY "${MOPPE_TVOS_BAKED_WORLD}")
      message(FATAL_ERROR
        "MOPPE_TVOS_BAKED_WORLD is not a directory: "
        "${MOPPE_TVOS_BAKED_WORLD}")
    endif()
    target_compile_definitions(moppe-game PRIVATE
      MOPPE_BUNDLED_WORLD_CACHE="world/apple-tv-default")
  endif()
  target_link_libraries(moppe-tvos PRIVATE "-framework UIKit")
  set_target_properties(moppe-tvos PROPERTIES
    OUTPUT_NAME "Moppe"
    XCODE_GENERATE_SCHEME TRUE
    MACOSX_BUNDLE_INFO_PLIST
      ${CMAKE_CURRENT_SOURCE_DIR}/moppe/platform/tvos/Info.plist.in
    MACOSX_BUNDLE_BUNDLE_NAME "Moppe"
    MACOSX_BUNDLE_GUI_IDENTIFIER "se.brockman.moppe.tvos"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${MOPPE_VERSION}"
    MACOSX_BUNDLE_BUNDLE_VERSION "${MOPPE_BUILD_NUMBER}"
    XCODE_ATTRIBUTE_CURRENT_PROJECT_VERSION "${MOPPE_BUILD_NUMBER}"
    XCODE_ATTRIBUTE_DEBUG_INFORMATION_FORMAT "dwarf-with-dsym"
    XCODE_ATTRIBUTE_GCC_GENERATE_DEBUGGING_SYMBOLS "YES"
    XCODE_ATTRIBUTE_INSTALL_PATH "$(LOCAL_APPS_DIR)"
    XCODE_ATTRIBUTE_MARKETING_VERSION "${MOPPE_VERSION}"
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "se.brockman.moppe.tvos"
    XCODE_ATTRIBUTE_SKIP_INSTALL "NO"
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "3")
  add_custom_command(TARGET moppe-tvos POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      ${CMAKE_CURRENT_SOURCE_DIR}/textures
      $<TARGET_BUNDLE_CONTENT_DIR:moppe-tvos>/textures
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      ${CMAKE_CURRENT_SOURCE_DIR}/data
      $<TARGET_BUNDLE_CONTENT_DIR:moppe-tvos>/data
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      ${CMAKE_CURRENT_SOURCE_DIR}/fonts
      $<TARGET_BUNDLE_CONTENT_DIR:moppe-tvos>/fonts
    COMMENT "Bundling assets into Moppe.app (tvOS)")
  if(MOPPE_TVOS_BAKED_WORLD)
    add_custom_command(TARGET moppe-tvos POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E remove_directory
        $<TARGET_BUNDLE_CONTENT_DIR:moppe-tvos>/terrain
      COMMAND ${CMAKE_COMMAND} -E make_directory
        $<TARGET_BUNDLE_CONTENT_DIR:moppe-tvos>/world/apple-tv-default
      COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${MOPPE_TVOS_BAKED_WORLD}
        $<TARGET_BUNDLE_CONTENT_DIR:moppe-tvos>/world/apple-tv-default
      COMMENT "Bundling host-baked Apple TV world")
  endif()
endif()

# ---------------------------------------------------------------
# The desktop game: an SDL3 window on macOS, Linux, and Windows, drawn by
# the NHAL renderer through Metal 4 or Vulkan (moppe/platform/sdl/). On
# Linux, `nix develop` provides SDL3, Vulkan, and luv-shaderc; elsewhere a
# missing SDL3 is built from its release. Windows (MOPPE_WINDOWS_DESKTOP)
# is cross-built from Linux (moppe/platform/sdl/windows.nix). The browser's
# game is the same host on Emscripten, whose window is the page's canvas,
# drawn through WebGPU (docs/web.md); SDL3 and Dawn's WebGPU bindings are
# Emscripten's ports.

if((APPLE AND NOT MOPPE_MOBILE_APPLE) OR CMAKE_SYSTEM_NAME STREQUAL "Linux"
    OR EMSCRIPTEN OR MOPPE_WINDOWS_DESKTOP)
  if(EMSCRIPTEN)
    add_library(SDL3::SDL3 INTERFACE IMPORTED)
    target_compile_options(SDL3::SDL3 INTERFACE --use-port=sdl3)
    target_link_options(SDL3::SDL3 INTERFACE --use-port=sdl3)
  else()
    find_package(SDL3 CONFIG QUIET)
  endif()
  if(NOT SDL3_FOUND AND NOT EMSCRIPTEN)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(SDL3
      URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.14/SDL3-3.4.14.tar.gz
      URL_HASH
        SHA256=30d4aa2b3037718142b32dffd4e72f917ebb6cc5227150e7bb9c45efb2153aeb
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(SDL3)
  endif()

  if(EMSCRIPTEN)
    set(MOPPE_SDL_DEVICE
      moppe/nhal/webgpu/webgpu_device.cc
      moppe/platform/sdl/device_webgpu.cc)
    set(MOPPE_SDL_SHADERS wgsl wgsl
      moppe/renderer/world_shaders_webgpu.cc)
  elseif(APPLE)
    set(MOPPE_SDL_DEVICE moppe/platform/sdl/device_metal.mm)
    set(MOPPE_SDL_SHADERS msl metal moppe/renderer/world_shaders_metal.cc)
  else()
    if(MOPPE_VULKAN_DYNAMIC)
      find_package(VulkanHeaders CONFIG REQUIRED)
      find_package(volk CONFIG REQUIRED)
    else()
      find_package(Vulkan REQUIRED)
    endif()
    if(TARGET moppe-nhal-device)
      set(MOPPE_SDL_DEVICE moppe/platform/sdl/device_vulkan.cc)
    else()
      set(MOPPE_SDL_DEVICE
        moppe/nhal/vulkan/vulkan_device.cc
        moppe/platform/sdl/device_vulkan.cc)
    endif()
    set(MOPPE_SDL_SHADERS spirv spv
      moppe/renderer/world_shaders_vulkan.cc)
  endif()

  # The game and the optional demo must use the same Vulkan dispatch model.
  function(moppe_link_vulkan target)
    if(MOPPE_VULKAN_DYNAMIC)
      target_compile_definitions(${target} PRIVATE MOPPE_VULKAN_DYNAMIC)
      target_link_libraries(${target} PRIVATE volk::volk Vulkan::Headers)
    else()
      target_link_libraries(${target} PRIVATE Vulkan::Vulkan)
    endif()
  endfunction()

  # Builds the assets, and the land in MOPPE_LANDS_DIR as the worlds/
  # folder's, into TARGET, so that its executable is the whole game; the
  # services unpack one into the cache when it is first asked for.
  function(moppe_embed_assets target)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    find_program(MOPPE_ZSTD zstd REQUIRED)
    set(source ${CMAKE_CURRENT_SOURCE_DIR})
    file(GLOB_RECURSE files CONFIGURE_DEPENDS
      ${source}/fonts/* ${source}/textures/* ${source}/data/*)
    set(assets)
    foreach(file ${files})
      file(RELATIVE_PATH name ${source} ${file})
      list(APPEND assets "${file}=${name}")
    endforeach()
    if(MOPPE_LANDS_DIR)
      file(GLOB lands CONFIGURE_DEPENDS
        ${MOPPE_LANDS_DIR}/land-*.arrows
        ${MOPPE_LANDS_DIR}/land-*.arrows.routes)
      foreach(land ${lands})
        cmake_path(GET land FILENAME name)
        list(APPEND assets "${land}=worlds/${name}")
      endforeach()
      list(APPEND files ${lands})
    endif()
    set(packed ${CMAKE_CURRENT_BINARY_DIR}/embedded-assets)
    add_custom_command(
      OUTPUT ${packed}/embedded_assets.inc
      COMMAND ${CMAKE_COMMAND} -E env MOPPE_ZSTD=${MOPPE_ZSTD}
        ${Python3_EXECUTABLE} ${source}/tools/pack-assets ${packed} ${assets}
      DEPENDS ${files} ${source}/tools/pack-assets
      COMMENT "Packing the assets into the game"
      VERBATIM)
    add_custom_target(${target}-embedded-assets
      DEPENDS ${packed}/embedded_assets.inc)
    add_dependencies(${target} ${target}-embedded-assets)
    target_compile_definitions(${target} PRIVATE
      "MOPPE_EMBEDDED_ASSETS=\"${packed}/embedded_assets.inc\"")
    target_link_libraries(${target} PRIVATE moppe-zstd)
  endfunction()

  # The testbed and game run the same renderer and device adapter. Only
  # executable-specific services (embedded assets or the updater) need a
  # separate compile when those features are enabled.
  option(MOPPE_AUTO_UPDATES "Include Sparkle in the Mac app" OFF)
  option(MOPPE_SDL_SOURCE_ASSETS
    "Look in the source checkout for assets missing from an SDL build" ON)
  add_library(moppe-sdl OBJECT EXCLUDE_FROM_ALL ${MOPPE_SDL_DEVICE})
  set_target_properties(moppe-sdl PROPERTIES UNITY_BUILD OFF)
  moppe_configure_code_target(moppe-sdl)
  moppe_add_nhal_renderer(moppe-sdl ${MOPPE_SDL_SHADERS})
  target_link_libraries(moppe-sdl PUBLIC SDL3::SDL3)
  if(EMSCRIPTEN)
    target_compile_options(moppe-sdl PRIVATE --use-port=emdawnwebgpu)
  elseif(APPLE)
    target_compile_options(moppe-sdl PRIVATE
      $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
  elseif(NOT TARGET moppe-nhal-device)
    moppe_link_vulkan(moppe-sdl)
  endif()
  if(TARGET moppe-nhal-device)
    target_link_libraries(moppe-sdl PUBLIC moppe-nhal-device)
  endif()
  if(MOPPE_SDL_SOURCE_ASSETS)
    set_property(SOURCE moppe/platform/sdl/services.cc APPEND PROPERTY
      COMPILE_DEFINITIONS "MOPPE_SOURCE_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}\"")
  endif()
  set_source_files_properties(
    moppe/platform/sdl/services.cc moppe/platform/sdl/host.cc PROPERTIES
    SKIP_UNITY_BUILD_INCLUSION ON)
  set(moppe_local_services)
  if(MOPPE_EMBED_ASSETS)
    list(APPEND moppe_local_services moppe/platform/sdl/services.cc)
  else()
    target_sources(moppe-sdl PRIVATE moppe/platform/sdl/services.cc)
  endif()
  if(APPLE AND MOPPE_AUTO_UPDATES)
    list(APPEND moppe_local_services moppe/platform/sdl/host.cc)
  else()
    target_sources(moppe-sdl PRIVATE moppe/platform/sdl/host.cc)
  endif()

  function(moppe_add_sdl_host target)
    target_link_libraries(${target} PRIVATE moppe-sdl)
    if(moppe_local_services)
      target_sources(${target} PRIVATE ${moppe_local_services})
    endif()
    if(EMSCRIPTEN)
      cmake_parse_arguments(PAGE "" "SHELL;INITIAL_MEMORY" "ASSETS;PRE_JS" ${ARGN})
      # The page: shell.html around the program, pre.js acquiring its
      # WebGPU device, and the assets as a preloaded file system. The world
      # is assembled on the page's own stack, hence its size.
      set(web ${CMAKE_CURRENT_SOURCE_DIR}/moppe/platform/web)
      set(MOPPE_WEB_PROGRAM ${target})
      if(NOT PAGE_SHELL)
        set(PAGE_SHELL ${web}/shell.html)
      endif()
      if(NOT PAGE_INITIAL_MEMORY)
        set(PAGE_INITIAL_MEMORY 512MB)
      endif()
      configure_file(${PAGE_SHELL}
        ${CMAKE_CURRENT_BINARY_DIR}/${target}.html @ONLY)
      target_compile_options(${target} PRIVATE --use-port=emdawnwebgpu)
      target_link_options(${target} PRIVATE
        --use-port=emdawnwebgpu
        --pre-js=${web}/pre.js
        --pre-js=${web}/touch.js
        --preload-file=${CMAKE_CURRENT_BINARY_DIR}/web-fonts@/fonts
        # The page keeps function names for its stack traces but no DWARF,
        # which would also hold back Binaryen's optimizer.
        -g0 --profiling-funcs
        -sALLOW_MEMORY_GROWTH=1
        -sINITIAL_MEMORY=${PAGE_INITIAL_MEMORY}
        -sMAXIMUM_MEMORY=4294967296
        -sSTACK_SIZE=8388608
        "-sDEFAULT_LIBRARY_FUNCS_TO_INCLUDE=$ENV,$addRunDependency,$removeRunDependency")
      # The page's faces are cut down to what the game draws.
      set(web_fonts
        ${CMAKE_CURRENT_BINARY_DIR}/web-fonts/Geomini-Regular.ttf
        ${CMAKE_CURRENT_BINARY_DIR}/web-fonts/Geomini-SemiBold.ttf)
      if(NOT TARGET moppe-web-fonts)
        add_custom_command(
          OUTPUT ${web_fonts}
          COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tools/subset-font
            ${CMAKE_CURRENT_BINARY_DIR}/web-fonts
          DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/fonts/Geomini-Regular.ttf
            ${CMAKE_CURRENT_SOURCE_DIR}/fonts/Geomini-SemiBold.ttf
            ${CMAKE_CURRENT_SOURCE_DIR}/tools/subset-font
          COMMENT "Cutting the page's faces down to what the game draws")
        add_custom_target(moppe-web-fonts DEPENDS ${web_fonts})
      endif()
      add_dependencies(${target} moppe-web-fonts)
      # Emscripten packs these at link time. Track file edits and the list
      # itself, since a removal cannot be found by comparing timestamps.
      set(web_assets ${PAGE_PRE_JS})
      foreach(script IN LISTS PAGE_PRE_JS)
        target_link_options(${target} PRIVATE --pre-js=${script})
      endforeach()
      if(NOT PAGE_ASSETS)
        set(PAGE_ASSETS textures data)
      endif()
      foreach(asset IN LISTS PAGE_ASSETS)
        target_link_options(${target} PRIVATE
          "--preload-file=${CMAKE_CURRENT_SOURCE_DIR}/${asset}@/${asset}")
        if(IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/${asset}")
          file(GLOB_RECURSE contents CONFIGURE_DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/${asset}/*")
          list(APPEND web_assets ${contents})
        else()
          list(APPEND web_assets "${CMAKE_CURRENT_SOURCE_DIR}/${asset}")
        endif()
      endforeach()
      if(MOPPE_LANDS_DIR AND target STREQUAL "moppe")
        target_link_options(${target} PRIVATE
          --preload-file=${MOPPE_LANDS_DIR}@/worlds)
        file(GLOB_RECURSE web_lands CONFIGURE_DEPENDS ${MOPPE_LANDS_DIR}/*)
        list(APPEND web_assets ${web_lands})
      endif()
      set(inventory ${CMAKE_CURRENT_BINARY_DIR}/${target}-preloads.txt)
      file(CONFIGURE OUTPUT ${inventory} CONTENT "${web_assets}\n" @ONLY)
      set_target_properties(${target} PROPERTIES SUFFIX ".js")
      set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS
        ${web}/pre.js ${web}/touch.js ${web_fonts} ${inventory} ${web_assets})
      add_custom_command(TARGET ${target} POST_BUILD
        BYPRODUCTS ${target}.wasm ${target}.data
        COMMAND ${CMAKE_COMMAND} -E true)
    elseif(APPLE)
      target_compile_options(${target} PRIVATE
        $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    endif()
  endfunction()

  # The game. On the Mac it is an app bundle with the assets inside, still
  # runnable from a shell: build/moppe.app/Contents/MacOS/moppe.
  if(APPLE)
    add_executable(moppe MACOSX_BUNDLE
      moppe/game/main.cc)
    set_target_properties(moppe PROPERTIES
      MACOSX_BUNDLE_INFO_PLIST
        ${CMAKE_CURRENT_SOURCE_DIR}/moppe/platform/mac/Info.plist.in
      MACOSX_BUNDLE_BUNDLE_NAME "Moppe"
      MACOSX_BUNDLE_GUI_IDENTIFIER "se.brockman.moppe"
      MACOSX_BUNDLE_SHORT_VERSION_STRING "${MOPPE_VERSION}"
      MACOSX_BUNDLE_BUNDLE_VERSION "${MOPPE_BUILD_NUMBER}"
      XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "se.brockman.moppe")
    if(MOPPE_EMBED_ASSETS)
      moppe_embed_assets(moppe)
    else()
      add_custom_command(TARGET moppe POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
          ${CMAKE_CURRENT_SOURCE_DIR}/textures
          $<TARGET_BUNDLE_CONTENT_DIR:moppe>/Resources/textures
        COMMAND ${CMAKE_COMMAND} -E copy_directory
          ${CMAKE_CURRENT_SOURCE_DIR}/data
          $<TARGET_BUNDLE_CONTENT_DIR:moppe>/Resources/data
        COMMAND ${CMAKE_COMMAND} -E copy_directory
          ${CMAKE_CURRENT_SOURCE_DIR}/fonts
          $<TARGET_BUNDLE_CONTENT_DIR:moppe>/Resources/fonts
        COMMENT "Bundling assets into moppe.app")
      if(MOPPE_LANDS_DIR)
        add_custom_command(TARGET moppe POST_BUILD
          COMMAND ${CMAKE_COMMAND} -E copy_directory ${MOPPE_LANDS_DIR}
            $<TARGET_BUNDLE_CONTENT_DIR:moppe>/Resources/worlds
          COMMENT "Bundling land into moppe.app")
      endif()
    endif()
  elseif(EMSCRIPTEN)
    # build-web/moppe.html, with its .js, .wasm, and .data beside it.
    add_executable(moppe
      moppe/game/main.cc)
    # build-web/moppe-refine-worker.js and .wasm: the Web Workers that
    # refine fine terrain tiles and trace occlusion under the roofs.
    # The page and the workers use the same solvers and message layouts.
    add_executable(moppe-refine-worker
      moppe/render/mesh_occlusion.cc
      moppe/terrain/fine_terrain_cache.cc)
    target_link_libraries(moppe-refine-worker PRIVATE moppe-surface)
    target_compile_definitions(moppe-refine-worker PRIVATE
      MOPPE_REFINE_WORKER=1)
    target_link_options(moppe-refine-worker PRIVATE
      -sBUILD_AS_WORKER=1
      -sENVIRONMENT=worker
      --no-entry
      -sEXPORTED_FUNCTIONS=_moppe_refine_setup,_moppe_refine_tile,_moppe_bake_occlusion
      -sALLOW_MEMORY_GROWTH=1
      -sMAXIMUM_MEMORY=4294967296
      -g0 --profiling-funcs)
    set_target_properties(moppe-refine-worker PROPERTIES SUFFIX ".js")
    add_custom_command(TARGET moppe-refine-worker POST_BUILD
      BYPRODUCTS moppe-refine-worker.wasm
      COMMAND ${CMAKE_COMMAND} -E true)
    add_dependencies(moppe moppe-refine-worker)
  else()
    add_executable(moppe
      moppe/game/main.cc)
    install(TARGETS moppe RUNTIME DESTINATION bin)
    if(MOPPE_EMBED_ASSETS)
      moppe_embed_assets(moppe)
    else()
      install(DIRECTORY fonts textures data DESTINATION share/moppe)
      if(MOPPE_LANDS_DIR)
        install(DIRECTORY ${MOPPE_LANDS_DIR}/ DESTINATION share/moppe/worlds
          FILES_MATCHING PATTERN "land-*.arrows" PATTERN "land-*.arrows.routes")
      endif()
    endif()
  endif()
  target_link_libraries(moppe PRIVATE moppe-game)
  moppe_add_sdl_host(moppe PRE_JS
    ${CMAKE_CURRENT_SOURCE_DIR}/moppe/platform/web/game.js)

  # The packaged game source sets omit the standalone workshops.
  if(EMSCRIPTEN)
    include(garden/garden.cmake OPTIONAL)
  elseif(TARGET moppe-nhal-device AND (APPLE OR CMAKE_SYSTEM_NAME STREQUAL "Linux"))
    include(atelier/flight/flight.cmake OPTIONAL)
    include(garden/garden.cmake OPTIONAL)
  endif()
  if(APPLE AND MOPPE_AUTO_UPDATES)
    set(MOPPE_SPARKLE_ROOT "" CACHE PATH "Pinned Sparkle distribution")
    if(NOT EXISTS "${MOPPE_SPARKLE_ROOT}/Sparkle.framework")
      message(FATAL_ERROR "Fetch Sparkle with scripts/sparkle-release.py first")
    endif()
    target_sources(moppe PRIVATE deploy/macos/game-updates.mm)
    target_compile_definitions(moppe PRIVATE MOPPE_SPARKLE=1)
    target_compile_options(moppe PRIVATE
      $<$<COMPILE_LANGUAGE:OBJCXX>:-F${MOPPE_SPARKLE_ROOT}>)
    target_link_options(moppe PRIVATE -F${MOPPE_SPARKLE_ROOT}
      -Wl,-rpath,@executable_path/../Frameworks)
    target_link_libraries(moppe PRIVATE "-framework Cocoa" "-framework Sparkle")
    add_custom_command(TARGET moppe POST_BUILD
      COMMAND /usr/bin/ditto "${MOPPE_SPARKLE_ROOT}/Sparkle.framework"
        "$<TARGET_BUNDLE_CONTENT_DIR:moppe>/Frameworks/Sparkle.framework")
  endif()
  set_source_files_properties(moppe/game/main.cc
    PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

  if(MOPPE_BUILD_DEVELOPER_TOOLS)
    # Renderer testbed: spinning solids and HUD shapes, no game.
    add_executable(moppe-testbed EXCLUDE_FROM_ALL moppe/game/testbed.cc)
    target_link_libraries(moppe-testbed PRIVATE moppe-render moppe-input)
    moppe_add_sdl_host(moppe-testbed)
  endif()

endif()

# The NHAL demo (docs/nhal.md): a valley, a spruce stand, and their sun
# shadow on Metal 4 or Vulkan. Its shaders are read at run time.
if((APPLE AND NOT MOPPE_MOBILE_APPLE) OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(MOPPE_NHAL_SHADERS ${CMAKE_CURRENT_BINARY_DIR}/nhal-shaders)
  if(APPLE)
    set(MOPPE_NHAL_DEMO_LANGUAGE msl)
    set(MOPPE_NHAL_DEMO_EXTENSION metal)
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
    add_executable(nhal-light-tests EXCLUDE_FROM_ALL tests/nhal/ray_query.cc)
    if(APPLE)
      target_sources(nhal-light-tests PRIVATE
        tests/nhal/main.mm tests/nhal/denoise.cc)
      target_compile_options(nhal-light-tests PRIVATE
        $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    else()
      target_sources(nhal-light-tests PRIVATE tests/nhal/main_linux.cc)
    endif()
    target_link_libraries(nhal-light-tests PRIVATE moppe-nhal-device)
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

# The website (docs/site.md). Its geology grows the land on a small
# lattice: under Emscripten a module for a Web Worker, natively a timing
# tool. Its genesis view draws that land through NHAL from genesis.lisp:
# under Emscripten a module for the page's thread, on WebGPU, and on Linux a
# capture tool on Vulkan.
if(NOT MOPPE_MOBILE_APPLE)
  add_executable(moppe-site-geology EXCLUDE_FROM_ALL
    moppe/site/geology.cc)
  target_link_libraries(moppe-site-geology PRIVATE moppe-surface)
  if(EMSCRIPTEN)
    add_subdirectory(moppe/site/wiki)

    # build-web/moppe-site-geology.js and .wasm.
    target_link_options(moppe-site-geology PRIVATE
      -sENVIRONMENT=worker
      -sMODULARIZE=1
      -sEXPORT_NAME=createGeology
      -sEXPORTED_FUNCTIONS=_moppe_geology_grow
      -sALLOW_MEMORY_GROWTH=1
      -g0 --profiling-funcs)

    # build-web/moppe-site-genesis.js and .wasm.
    add_executable(moppe-site-genesis EXCLUDE_FROM_ALL
      moppe/site/genesis_web.cc
      moppe/nhal/webgpu/webgpu_device.cc)
    target_link_libraries(moppe-site-genesis PRIVATE moppe-genesis)
    target_include_directories(moppe-site-genesis PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR} ${MOPPE_SITE_SHADERS})
    target_compile_options(moppe-site-genesis PRIVATE
      --use-port=emdawnwebgpu)
    set_source_files_properties(moppe/site/genesis_web.cc
      TARGET_DIRECTORY moppe-site-genesis PROPERTIES
      COMPILE_OPTIONS "--embed-dir=${MOPPE_SITE_SHADERS}"
      OBJECT_DEPENDS "${MOPPE_SITE_SHADERS}/genesis_terrain.vertex.wgsl")
    target_link_options(moppe-site-genesis PRIVATE
      --use-port=emdawnwebgpu
      -sENVIRONMENT=web
      -sMODULARIZE=1
      -sEXPORT_NAME=createGenesis
      -sEXPORTED_FUNCTIONS=_genesis_start,_genesis_resize,_genesis_heights,_genesis_frame,_malloc,_free
      -sEXPORTED_RUNTIME_METHODS=HEAPF32
      -sALLOW_MEMORY_GROWTH=1
      -g0 --profiling-funcs)
  else()
    target_sources(moppe-site-geology PRIVATE moppe/site/geology_tool.cc)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
      add_executable(moppe-site-genesis-capture EXCLUDE_FROM_ALL
        moppe/site/genesis_capture.cc
        moppe/site/geology.cc)
      target_link_libraries(moppe-site-genesis-capture PRIVATE
        moppe-surface moppe-genesis moppe-nhal-device)
      target_include_directories(moppe-site-genesis-capture PRIVATE
        ${MOPPE_SITE_SHADERS})
      target_compile_definitions(moppe-site-genesis-capture PRIVATE
        MOPPE_SITE_SHADERS="${MOPPE_SITE_SHADERS}")
    endif()
  endif()
endif()

if(APPLE AND NOT MOPPE_MOBILE_APPLE)
  # The core probe from the command line (moppe/game/core_probe.hh): the
  # headless world generation and simulation measurement moppe-core-xbox
  # makes on the console, for comparison.
  add_executable(moppe-core-probe EXCLUDE_FROM_ALL
    moppe/game/core_probe.cc
    moppe/platform/mac/core_probe_mac.cc)
  target_link_libraries(moppe-core-probe PRIVATE moppe-game moppe-apple-test)
  moppe_configure_apple_target(moppe-core-probe)
endif()



# Xbox Series consoles in Developer Mode: x86_64 UWP, cross-built by nixbox.
# MOPPE_XBOX_GAME chooses the game (moppe/platform/uwp/game.nix; `nix build
# .#moppe-xbox`) over the core probe (moppe/platform/uwp/xbox.nix; `nix build
# .#moppe-core-xbox`), which runs world generation and simulation headlessly
# on the console and reports how they fare.
if(WIN32 AND NOT MOPPE_WINDOWS_DESKTOP)
  # The game is drawn by the NHAL renderer through Direct3D 12. luv-shaderc
  # lowers the renderer's Lisp shaders to HLSL and DXC compiles each stage
  # to a header of signed DXIL.
  if(MOPPE_XBOX_GAME)
    if(NOT MOPPE_LUV_SHADERC)
      message(FATAL_ERROR "The Xbox game needs luv-shaderc on PATH")
    endif()
    find_program(MOPPE_DXC dxc REQUIRED)
    set(MOPPE_XBOX_SHADERS ${MOPPE_NHAL_WORLD})
    set(MOPPE_XBOX_STAGES ${MOPPE_NHAL_WORLD_STAGES})
    moppe_lower_world_shaders(hlsl hlsl MOPPE_XBOX_LOWERED)
    set(MOPPE_XBOX_DXIL)
    foreach(stage IN LISTS MOPPE_XBOX_STAGES)
      string(REPLACE "." "_" entry ${stage})
      string(REGEX REPLACE "^[^.]*[.]" "" kind ${stage})
      if(kind STREQUAL "vertex")
        set(profile vs_6_0)
      elseif(kind STREQUAL "fragment")
        set(profile ps_6_0)
      else()
        set(profile cs_6_0)
      endif()
      add_custom_command(
        OUTPUT ${MOPPE_XBOX_SHADERS}/shader_${entry}.h
        COMMAND ${MOPPE_DXC} -O3 -T ${profile} -E ${entry}
          -Fh ${MOPPE_XBOX_SHADERS}/shader_${entry}.h -Vn shader_${entry}
          ${MOPPE_XBOX_SHADERS}/${stage}.hlsl
        DEPENDS ${MOPPE_XBOX_SHADERS}/${stage}.hlsl
        VERBATIM)
      list(APPEND MOPPE_XBOX_DXIL ${MOPPE_XBOX_SHADERS}/shader_${entry}.h)
    endforeach()
    set_source_files_properties(${MOPPE_XBOX_LOWERED} ${MOPPE_XBOX_DXIL}
      PROPERTIES HEADER_FILE_ONLY ON)

    # The SDL host, on nixbox's SDL3 with its UWP backend.
    find_package(SDL3 CONFIG REQUIRED)
    add_executable(moppe-xbox WIN32
      moppe/game/main.cc
      ${MOPPE_NHAL_RENDERER_SOURCES}
      moppe/renderer/world_shaders_d3d12.cc
      moppe/platform/sdl/host.cc
      moppe/platform/sdl/device_d3d12.cc
      moppe/platform/uwp/platform_uwp.cc
      moppe/platform/uwp/main_uwp.cc
      ${MOPPE_XBOX_LOWERED}
      ${MOPPE_XBOX_DXIL})
    moppe_genesis(hlsl hlsl)
    target_link_libraries(moppe-xbox PRIVATE moppe-game moppe-frames moppe-genesis)
    target_include_directories(moppe-xbox PRIVATE ${MOPPE_XBOX_SHADERS})
    # main.cc's main is the game's entry, which main_uwp.cc's main, under
    # SDL's UWP entry point, calls after the console's prelude.
    set_source_files_properties(moppe/game/main.cc PROPERTIES
      COMPILE_DEFINITIONS "main=moppe_main;MOPPE_DEFAULT_XBOX_WORLD")
    set_source_files_properties(
      moppe/game/main.cc
      ${MOPPE_NHAL_RENDERER_SOURCES}
      moppe/renderer/world_shaders_d3d12.cc
      moppe/platform/sdl/host.cc
      moppe/platform/sdl/device_d3d12.cc
      moppe/platform/uwp/platform_uwp.cc
      moppe/platform/uwp/main_uwp.cc
      PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
    set_source_files_properties(moppe/renderer/world_shaders_d3d12.cc
      PROPERTIES OBJECT_DEPENDS "${MOPPE_XBOX_DXIL}")
    set_source_files_properties(${MOPPE_NHAL_RENDERER_SOURCES}
      PROPERTIES OBJECT_DEPENDS "${MOPPE_XBOX_LOWERED}")
    target_link_libraries(moppe-xbox PRIVATE SDL3::SDL3 -ld3d12 -ldxgi)
    # A package may ship a finished world baked on the host
    # (tools/bake-world); the game starts in it instead of generating one.
    target_compile_definitions(moppe-xbox PRIVATE
      NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
    target_compile_definitions(moppe-game PRIVATE
      MOPPE_BUNDLED_WORLD_CACHE="world/default")
    install(TARGETS moppe-xbox RUNTIME DESTINATION bin)
    install(DIRECTORY fonts textures data DESTINATION share/moppe-xbox)
    if(MOPPE_XBOX_BAKED_WORLD)
      if(NOT EXISTS "${MOPPE_XBOX_BAKED_WORLD}/topology.bin")
        message(FATAL_ERROR
          "MOPPE_XBOX_BAKED_WORLD is not a finished-world cache: "
          "${MOPPE_XBOX_BAKED_WORLD}")
      endif()
      install(DIRECTORY ${MOPPE_XBOX_BAKED_WORLD}/
        DESTINATION share/moppe-xbox/world/default)
    endif()
    if(MOPPE_LANDS_DIR)
      install(DIRECTORY ${MOPPE_LANDS_DIR}/ DESTINATION share/moppe-xbox/worlds
        FILES_MATCHING PATTERN "land-*.arrows" PATTERN "land-*.arrows.routes")
    endif()
  else()
    add_executable(moppe-core-xbox WIN32
      moppe/game/core_probe.cc
      moppe/platform/uwp/platform_uwp.cc
      moppe/platform/uwp/core_main.cc)
    target_link_libraries(moppe-core-xbox PRIVATE moppe-game)
    # windows.h and C++/WinRT stay out of the game's unity translation unit.
    set_source_files_properties(
      moppe/platform/uwp/platform_uwp.cc
      moppe/platform/uwp/core_main.cc
      PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
    target_link_libraries(moppe-core-xbox PRIVATE -ld3d11 -ldxgi)
    target_compile_definitions(moppe-core-xbox PRIVATE
      NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
    install(TARGETS moppe-core-xbox RUNTIME DESTINATION bin)
    install(DIRECTORY fonts textures data
      DESTINATION share/moppe-core-xbox)
  endif()
endif()



# CMake's Xcode generator normally presents sources target-by-target, which is
# useful for building but awkward for browsing. Add one read-only source tree
# and tuck the shader plumbing into a collapsed folder.
if(CMAKE_GENERATOR STREQUAL "Xcode")
  set_property(GLOBAL PROPERTY USE_FOLDERS ON)
  file(GLOB_RECURSE MOPPE_XCODE_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/moppe/*.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/moppe/*.h
    ${CMAKE_CURRENT_SOURCE_DIR}/moppe/*.hh
    ${CMAKE_CURRENT_SOURCE_DIR}/moppe/*.metal
    ${CMAKE_CURRENT_SOURCE_DIR}/moppe/*.mm
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/*.h
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/*.hh)
  add_custom_target(Source SOURCES ${MOPPE_XCODE_SOURCES})
  source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}
    FILES ${MOPPE_XCODE_SOURCES})

endif()
