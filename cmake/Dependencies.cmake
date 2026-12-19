# Targets opt into the units vocabulary by linking mp-units::mp-units.
set(MP_UNITS_BUILD_INSTALL OFF CACHE BOOL
  "Do not install the vendored mp-units target" FORCE)
set(MP_UNITS_API_CONTRACTS NONE CACHE STRING
  "Avoid an additional contracts dependency" FORCE)
FetchContent_Declare(mp-units
  # Pinned for cartesian_vector, tensor and the new representation concepts.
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
