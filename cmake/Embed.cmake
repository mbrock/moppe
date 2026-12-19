# Run after luv-shaderc. Ninja must see a changed output on the same build
# that changed a stage or a reflection header. The depfiles from C++ alone
# would only notice the new contents on the next build.
set(vertex vs_6_0)
set(fragment ps_6_0)
set(compute cs_6_0)
if(batch STREQUAL "orogeny")
  set(precise -Gis)
endif()

macro(program name)
  file(SHA256 "${out}/${name}.hh" hash)
  string(APPEND headers "#include <${name}.hh> // ${hash}\n")
  foreach(stage ${ARGN})
    set(entry ${name}_${stage})
    set(file ${name}.${stage}.${extension})
    if(language STREQUAL "hlsl")
      set(header shader_${entry}.h)
      execute_process(COMMAND "${dxc}" -O3 ${precise} -T ${${stage}} -E ${entry}
        -Fh ${header} -Vn shader_${entry} ${file}
        WORKING_DIRECTORY "${out}" COMMAND_ERROR_IS_FATAL ANY)
      set(file ${header})
    endif()
    file(SHA256 "${out}/${file}" hash)
    string(APPEND code "// ${hash}\n")
    if(language STREQUAL "hlsl")
      string(APPEND code "#include <${header}>\n")
    elseif(language STREQUAL "spirv")
      string(APPEND code "alignas (4) const unsigned char ${entry}[] = {\n"
        "#embed \"${file}\"\n};\n")
    else()
      string(APPEND code "const char ${entry}[] = {\n#embed \"${file}\"\n, 0\n};\n")
    endif()
  endforeach()
endmacro()

include("${out}/${batch}.cmake")
file(CONFIGURE OUTPUT "${out}/${batch}_reflection.hh" CONTENT "${headers}" @ONLY)
file(CONFIGURE OUTPUT "${out}/${batch}_stages_${language}.inc" CONTENT "${code}" @ONLY)
