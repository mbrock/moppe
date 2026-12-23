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

# Default to an edit build. Profiling and distribution builds select
# RelWithDebInfo or Release explicitly.
if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug CACHE STRING
    "Build type (Debug, Release, RelWithDebInfo, or MinSizeRel)" FORCE)
  set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS
    Debug Release RelWithDebInfo MinSizeRel)
endif()

# Metal 4 requires the 26.0 platform generation on every Apple target.
if(APPLE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "26.0" CACHE STRING
    "Minimum Apple platform version (required by Metal 4)" FORCE)
endif()

project(moppe LANGUAGES C CXX)

# A clone does not carry Git hooks. Configure them on the developer's host.
if(PROJECT_IS_TOP_LEVEL AND EXISTS "${PROJECT_SOURCE_DIR}/.git" AND
   NOT DEFINED ENV{CI} AND CMAKE_HOST_UNIX)
  execute_process(COMMAND tools/install-pre-push
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" RESULT_VARIABLE hook_status)
  if(NOT hook_status EQUAL 0)
    message(WARNING "Could not install Moppe's pre-push check. Run make check-push before pushing.")
  endif()
endif()

# Keep editor tooling in sync with Ninja and Makefile builds.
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
# Keep world generation identical on arm64 and x86-64 (docs/determinism.md).
add_compile_options(-ffp-contract=off)
# Every object in the browser build uses WebAssembly exceptions.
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
  "Build the NHAL renderer into the macOS game (needs Nix)" ON)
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

# Unity builds parse mp-units once per batch. Disable for faster single-file
# edits, or increase the batch size for faster full builds.
if(MOPPE_UNITY_BUILD)
  set(CMAKE_UNITY_BUILD ON)
  set(CMAKE_UNITY_BUILD_BATCH_SIZE ${MOPPE_UNITY_BATCH_SIZE})
endif()

if(APPLE)
  enable_language(OBJCXX)
  set(CMAKE_OBJCXX_STANDARD 23)
  set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
  set(CMAKE_OBJCXX_EXTENSIONS OFF)
endif()

include(cmake/Dependencies.cmake)
include(cmake/Atelier.cmake)
include(cmake/Shaders.cmake)
include(cmake/Device.cmake)
include(cmake/Engine.cmake)
include(cmake/Renderer.cmake)

include(cmake/Apple.cmake)
include(cmake/Desktop.cmake)
include(cmake/Xbox.cmake)
include(cmake/Site.cmake)
include(cmake/Demo.cmake)
include(cmake/Tools.cmake)
include(cmake/Tests.cmake)
include(cmake/Xcode.cmake)
