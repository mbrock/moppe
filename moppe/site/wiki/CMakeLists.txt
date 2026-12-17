# Keep the experiments out of the game's shader manifest. Load it first so
# the experiments can call any of its functions without copying them.
set(dir ${CMAKE_CURRENT_BINARY_DIR})
set(manifest "(load \"${MOPPE_NHAL_WORLD_SOURCE}\")\n")
string(APPEND manifest "(load \"${CMAKE_CURRENT_SOURCE_DIR}/lake.lisp\")\n")
file(GLOB demos CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/demos/*.lisp")
file(GLOB simulations CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/demos/*.cc")
foreach(source IN LISTS demos)
  get_filename_component(name ${source} NAME_WE)
  set(simulate nullptr)
  if("${CMAKE_CURRENT_SOURCE_DIR}/demos/${name}.cc" IN_LIST simulations)
    string(APPEND stages "namespace moppe::site { Simulation ${name}; }\n")
    set(simulate "site::${name}")
  endif()
  string(APPEND manifest "(load \"${source}\")\n")
  string(APPEND stages "#include <${name}.hh>\n")
  list(APPEND outputs ${dir}/${name}.hh)
  foreach(stage vertex fragment)
    list(APPEND outputs ${dir}/${name}.${stage}.wgsl)
    string(APPEND stages "const char ${name}_${stage}[] = {\n"
      "#embed \"${name}.${stage}.wgsl\"\n, 0\n};\n")
  endforeach()
  string(APPEND registry "{\"${name}\", &nhal::shaders::${name}::program, "
    "${name}_vertex, ${name}_fragment, ${simulate}},\n")
endforeach()
file(CONFIGURE OUTPUT wiki.lisp CONTENT "${manifest}" @ONLY)
file(CONFIGURE OUTPUT demos.inc CONTENT "${stages}" @ONLY)
file(CONFIGURE OUTPUT registry.inc CONTENT "${registry}" @ONLY)
add_custom_command(OUTPUT ${outputs}
  COMMAND ${MOPPE_LUV_SHADERC_COMMAND} --out ${dir} --target wgsl ${dir}/wiki.lisp
  DEPENDS ${dir}/wiki.lisp lake.lisp ${demos} ${MOPPE_LUV_SHADERC}
    ${MOPPE_NHAL_WORLD_SOURCE} ${MOPPE_NHAL_WORLD_SHADER_MODULES}
  VERBATIM)
add_executable(wiki EXCLUDE_FROM_ALL wiki.cc ../../nhal/webgpu/webgpu_device.cc
  ${simulations})
set_target_properties(wiki PROPERTIES UNITY_BUILD OFF)
target_link_libraries(wiki PRIVATE mp-units::mp-units core-math)
# A simulation can link its own engine component without editing the registry.
file(GLOB components CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/demos/*.cmake")
foreach(component IN LISTS components)
  include(${component})
endforeach()
set_source_files_properties(wiki.cc PROPERTIES OBJECT_DEPENDS "${outputs}"
  COMPILE_OPTIONS "--embed-dir=${dir}")
target_include_directories(wiki PRIVATE ${PROJECT_SOURCE_DIR} ${dir})
target_compile_options(wiki PRIVATE --use-port=emdawnwebgpu)
target_link_options(wiki PRIVATE --use-port=emdawnwebgpu -sENVIRONMENT=web
  -sMODULARIZE=1 -sEXPORT_ES6=1 -sEXPORTED_RUNTIME_METHODS=ccall,HEAPF32
  -sALLOW_MEMORY_GROWTH=1 -g0)
set_target_properties(wiki PROPERTIES SUFFIX .mjs RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
