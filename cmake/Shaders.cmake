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
set(MOPPE_NHAL_WORLD ${CMAKE_CURRENT_BINARY_DIR}/nhal-world)
set(MOPPE_NHAL_WORLD_SOURCE
  ${CMAKE_CURRENT_SOURCE_DIR}/moppe/renderer/shaders/world.lisp)

# One owner per backend, even when Xcode builds several consumers. Only the
# batch interfaces have fixed names. The programs inside are Lisp's to name.
function(moppe_lower_shaders suite language extension)
  set(target moppe_nhal_${suite}_${language})
  if(TARGET ${target})
    return()
  endif()
  set(driver ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/manifest.lisp)
  set(embed ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/Embed.cmake)
  set(parts programs.def reflection.hh stages_${language}.inc)
  if(suite STREQUAL "world")
    set(out ${MOPPE_NHAL_WORLD})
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
      DEPENDS ${source} ${driver} ${embed} ${MOPPE_LUV_SHADERC} ${MOPPE_DXC}
      COMMENT "Lowering ${batch} shaders to ${language}"
      VERBATIM)
  endforeach()
  add_custom_target(${target} DEPENDS ${stamps})
endfunction()
