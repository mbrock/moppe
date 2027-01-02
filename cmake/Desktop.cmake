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
  if(NXT_JSON AND (APPLE OR CMAKE_SYSTEM_NAME STREQUAL "Linux"))
    target_sources(moppe-sdl PRIVATE moppe/platform/sdl/live_edit.cc)
    target_compile_definitions(moppe-sdl PRIVATE MOPPE_VOICE_EDIT)
    if(NOT TARGET moppe-nxt-net)
      target_include_directories(moppe-sdl PRIVATE nxt/src ${NXT_JSON})
      target_compile_definitions(moppe-sdl PRIVATE NXT_AMP_ONLY)
    endif()
  endif()
  if(TARGET moppe-nxt-net)
    target_link_libraries(moppe-sdl PUBLIC moppe-nxt-net)
    add_executable(moppe-login moppe/platform/sdl/chatgpt_login.cc)
    target_include_directories(moppe-login PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(moppe-login PRIVATE moppe-nxt-net SDL3::SDL3)
    install(TARGETS moppe-login RUNTIME DESTINATION bin)
  endif()
  if(EMSCRIPTEN)
    target_compile_options(moppe-sdl PRIVATE --use-port=emdawnwebgpu)
  elseif(APPLE)
    target_link_libraries(moppe-sdl PUBLIC "-framework AVFoundation")
    target_compile_options(moppe-sdl PRIVATE
      $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)

    # FTLC emits a standalone executable. Keep Objective-C++ and Apple's
    # frameworks on the native side of its dlopen boundary.
    add_library(moppe-metal SHARED EXCLUDE_FROM_ALL
      tools/ftlc/native.cc moppe/platform/sdl/device_metal.mm
      moppe/renderer/world_shaders_metal.cc moppe/terrain/orogeny_metal.mm)
    add_dependencies(moppe-metal moppe_nhal_world_msl moppe_nhal_orogeny_msl)
    target_include_directories(moppe-metal PRIVATE
      ${CMAKE_BINARY_DIR}/ftlc/bridge ${CMAKE_BINARY_DIR}/nhal-world
      ${CMAKE_BINARY_DIR}/nhal-orogeny ${CMAKE_CURRENT_SOURCE_DIR}/nxt/src)
    target_compile_options(moppe-metal PRIVATE
      $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    target_link_libraries(moppe-metal PRIVATE moppe-nhal-device
      mp-units::mp-units SDL3::SDL3 "-framework AVFoundation")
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
      file(READ ${web}/touch.css MOPPE_TOUCH_CSS)
      set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        ${web}/touch.css)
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
  if(TARGET moppe-login)
    add_dependencies(moppe moppe-login)
  endif()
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
