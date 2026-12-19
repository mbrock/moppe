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
    # The SDL host, on nixbox's SDL3 with its UWP backend.
    find_package(SDL3 CONFIG REQUIRED)
    add_executable(moppe-xbox WIN32
      moppe/game/main.cc
      moppe/platform/sdl/host.cc
      moppe/platform/sdl/device_d3d12.cc
      moppe/platform/uwp/platform_uwp.cc
      moppe/platform/uwp/main_uwp.cc)
    set_target_properties(moppe-xbox PROPERTIES UNITY_BUILD OFF)
    moppe_add_nhal_renderer(moppe-xbox hlsl hlsl
      moppe/renderer/world_shaders_d3d12.cc)
    target_link_libraries(moppe-xbox PRIVATE moppe-game SDL3::SDL3 -ld3d12 -ldxgi)
    target_compile_definitions(moppe-xbox PRIVATE
      MOPPE_DEFAULT_XBOX_WORLD MOPPE_BUNDLED_WORLD_CACHE="world/default"
      NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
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
