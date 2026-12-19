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
