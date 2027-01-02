# Resolve once per configure, even if an older shell put another compiler
# on PATH. Nix derivations and the offline GPU sandbox already have the
# flake's native build inputs, but cannot call Nix themselves.
find_program(moppe_nix nix NO_CACHE NO_CMAKE_FIND_ROOT_PATH)
if(moppe_nix AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/flake.lock")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    flake.nix flake.lock)
  execute_process(
    COMMAND "${moppe_nix}" build --no-update-lock-file --print-out-paths
      --out-link "${CMAKE_CURRENT_BINARY_DIR}/luv-shaderc"
      "${CMAKE_CURRENT_SOURCE_DIR}#luv-shaderc"
    OUTPUT_VARIABLE shaderc_package OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY)
  set(MOPPE_LUV_SHADERC "${shaderc_package}/bin/luv-shaderc")
elseif(DEFINED ENV{NIX_STORE} OR DEFINED ENV{NIX_BUILD_TOP})
  find_program(MOPPE_LUV_SHADERC luv-shaderc NO_CACHE NO_CMAKE_FIND_ROOT_PATH)
endif()
if(MOPPE_LUV_SHADERC)
  set(MOPPE_LUV_SHADERC_COMMAND ${MOPPE_LUV_SHADERC} --compact)
else()
  # Shader-free targets (e.g. the Windows fingerprint) need no Nix.
  set(MOPPE_LUV_SHADERC "${CMAKE_CURRENT_SOURCE_DIR}/flake.lock")
  set(MOPPE_LUV_SHADERC_COMMAND
    nix run "${CMAKE_CURRENT_SOURCE_DIR}#luv-shaderc" -- --compact)
endif()

# Portable GPU terrain orogeny (moppe/terrain/shaders/orogeny.lisp), lowered
# by luv-shaderc to MSL (Apple), SPIR-V (Linux/Windows Vulkan), or HLSL/DXIL
# (Xbox D3D12) and run over a headless NHAL compute device.
set(MOPPE_NHAL_OROGENY ${CMAKE_CURRENT_BINARY_DIR}/nhal-orogeny)
set(MOPPE_NHAL_OROGENY_SOURCE
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/terrain/shaders/orogeny.lisp)
set(MOPPE_NHAL_WORLD ${CMAKE_CURRENT_BINARY_DIR}/nhal-world)
set(MOPPE_NHAL_WORLD_SOURCE
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/world.lisp)

# FTLC ships a host compiler for these two native desktop builds. Cross
# targets still use Luv's backend and matching host interface together.
set(MOPPE_WORLD_COMPILER luv)
if(NOT CMAKE_CROSSCOMPILING AND
   ((CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_HOST_SYSTEM_PROCESSOR STREQUAL "x86_64") OR
    (CMAKE_SYSTEM_NAME STREQUAL "Darwin" AND CMAKE_HOST_SYSTEM_PROCESSOR STREQUAL "arm64")))
  set(MOPPE_WORLD_COMPILER ftlc)
endif()

# One owner per backend, even when Xcode builds several consumers. Only the
# batch interfaces have fixed names.
function(moppe_lower_shaders suite language extension)
  set(target moppe_nhal_${suite}_${language})
  if(TARGET ${target})
    return()
  endif()
  set(driver ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/manifest.lisp)
  set(embed ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/Embed.cmake)
  set(parts programs.def reflection.hh stages_${language}.inc)
  if(suite STREQUAL "world" OR suite STREQUAL "world_reference")
    set(out ${MOPPE_NHAL_WORLD})
    if(suite STREQUAL "world_reference")
      set(out ${out}-reference)
      if(language STREQUAL "msl")
        set(out ${out}-msl)
      endif()
      set(MOPPE_WORLD_COMPILER luv)
    endif()
    # The watcher reads this before selecting its reference modules.
    set(producer ${out}/compiler.txt)
    file(CONFIGURE OUTPUT ${producer} CONTENT "${MOPPE_WORLD_COMPILER}\n" @ONLY)
    if(MOPPE_WORLD_COMPILER STREQUAL "ftlc")
      set(tools ${CMAKE_CURRENT_SOURCE_DIR}/tools/ftlc)
      set(src ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/ftlc)
      file(GLOB_RECURSE inputs CONFIGURE_DEPENDS
        ${src}/*.cc ${src}/*.hh)
      add_custom_command(
        OUTPUT ${out}/world.stamp
        BYPRODUCTS ${out}/world_programs.def ${out}/world_guides.def
          ${out}/streamed_vertex.hh ${out}/tree_steps.hh
          ${out}/world_reflection.hh ${out}/world_stages_${language}.inc ${out}/world.cmake
        COMMAND bash ${tools}/bootstrap ${CMAKE_CURRENT_BINARY_DIR}
          --shaders --emit-world ${language}
        COMMAND ${CMAKE_COMMAND} -Dout=${out} -Dbatch=world -Dlanguage=${language}
          -Dextension=${extension} -P ${embed}
        COMMAND ${CMAKE_COMMAND} -E touch ${out}/world.stamp
        DEPENDS ${producer} ${inputs} ${tools}/bootstrap ${tools}/shaders.py ${tools}/world.py
          ${tools}/port.py ${tools}/packing.py ${tools}/shaderc.nix ${embed}
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        COMMENT "Building world shaders and host reflection with FTLC"
        VERBATIM)
      add_custom_target(${target} DEPENDS ${out}/world.stamp)
      return()
    endif()
    # FTLC checks the SPIR-V interface before translating edits to Metal.
    # Keep its reference manifests separate from the embedded MSL.
    if(APPLE AND language STREQUAL "spirv" AND suite STREQUAL "world")
      set(out ${out}-spirv)
    endif()
    set(source ${MOPPE_NHAL_WORLD_SOURCE})
    set(batches core hud post terrain forest ground water)
    list(APPEND parts guides.def)
    foreach(part IN LISTS parts)
      set(includes "")
      foreach(batch IN LISTS batches)
        string(APPEND includes "#include <${batch}_${part}>\n")
      endforeach()
      file(CONFIGURE OUTPUT ${out}/world_${part} CONTENT "${includes}" @ONLY)
    endforeach()
  else()
    set(out ${MOPPE_NHAL_OROGENY})
    set(source ${MOPPE_NHAL_OROGENY_SOURCE})
    set(batches orogeny)
  endif()

  set(stamps)
  foreach(batch IN LISTS batches)
    set(stamp ${out}/${batch}.stamp)
    list(APPEND stamps ${stamp})
    list(TRANSFORM parts PREPEND "${out}/${batch}_" OUTPUT_VARIABLE outputs)
    if(batch STREQUAL "core")
      list(APPEND outputs ${out}/streamed_vertex.hh)
    elseif(batch STREQUAL "forest")
      list(APPEND outputs ${out}/tree_steps.hh)
    endif()
    add_custom_command(
      OUTPUT ${stamp}
      BYPRODUCTS ${outputs} ${out}/${batch}.cmake
      COMMAND ${CMAKE_COMMAND} -E make_directory ${out}
      COMMAND ${CMAKE_COMMAND} -E env MOPPE_OUT=${out} MOPPE_SOURCE=${source}
        MOPPE_BATCH=${batch} MOPPE_STAMP=${stamp}
        ${MOPPE_LUV_SHADERC_COMMAND} --out ${out} --target ${language} ${driver}
      COMMAND ${CMAKE_COMMAND} -Dout=${out} -Dbatch=${batch} -Ddxc=${MOPPE_DXC}
        -Dlanguage=${language} -Dextension=${extension} -P ${embed}
      COMMAND ${CMAKE_COMMAND} -E touch ${stamp}
      DEPFILE ${out}/${batch}.d
      DEPENDS ${source} ${driver} ${embed} ${MOPPE_LUV_SHADERC} ${MOPPE_DXC} ${producer}
      COMMENT "Lowering ${batch} shaders to ${language}"
      VERBATIM)
  endforeach()
  add_custom_target(${target} DEPENDS ${stamps})
endfunction()

if(MOPPE_WORLD_COMPILER STREQUAL "ftlc")
  # Independent ABI checks, image comparisons and Luv source profiling.
  # The desktop game and live editor don't depend on these targets.
  moppe_lower_shaders(world_reference spirv spv)
  if(APPLE)
    moppe_lower_shaders(world_reference msl metal)
  endif()
elseif(APPLE AND NOT CMAKE_CROSSCOMPILING)
  moppe_lower_shaders(world spirv spv)
endif()
