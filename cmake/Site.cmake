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
