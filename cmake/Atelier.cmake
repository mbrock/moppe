# Atelier: a deliberately tiny, standalone Metal graphics workshop.

if(APPLE AND NOT MOPPE_MOBILE_APPLE)
  FetchContent_Declare(metal-cpp
    GIT_REPOSITORY https://github.com/apple/metal-cpp.git
    GIT_TAG 27c4382b7151d55a51692cdcb27aaa98752240de)
  FetchContent_MakeAvailable(metal-cpp)

  add_executable(atelier MACOSX_BUNDLE EXCLUDE_FROM_ALL
    atelier/atelier.cc
    atelier/atelier.hh
    atelier/atelier_mac.mm
    atelier/atelier_renderer.cc
    atelier/atelier_renderer.hh
    atelier/atelier_shaders.hh
    atelier/camera.hh
    atelier/carpet.hh
    atelier/embedding.cc
    atelier/embedding.hh
    atelier/hex_sheet.cc
    atelier/hex_sheet.hh
    atelier/matrix.hh
    atelier/metal.hh
    atelier/pipeline.hh
    atelier/prism.hh
    atelier/space.hh
    atelier/surface.hh
    atelier/tabulate.hh
    atelier/tree.cc
    atelier/tree.hh
    atelier/tree_embedding.cc
    atelier/tree_embedding.hh
    atelier/wire.hh
  )
  set_target_properties(atelier PROPERTIES UNITY_BUILD OFF)
  target_include_directories(atelier PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${metal-cpp_SOURCE_DIR})
  target_compile_options(atelier PRIVATE
    -mmacosx-version-min=26.0
    $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
  target_link_options(atelier PRIVATE -mmacosx-version-min=26.0)
  target_link_libraries(atelier PRIVATE
    mp-units::mp-units
    "-framework Cocoa"
    "-framework ImageIO"
    "-framework Metal"
    "-framework QuartzCore"
    "-framework UniformTypeIdentifiers")

  # Lavoir: the wash-house by the water. A fresh workshop with Arrow
  # storage at the bottom and Metal at the top.
  add_executable(lavoir MACOSX_BUNDLE EXCLUDE_FROM_ALL
    lavoir/buffer.hh
    lavoir/bundle.hh
    lavoir/lavoir_mac.mm
    lavoir/lending.hh
    lavoir/metal.hh
    lavoir/pipeline.hh
    lavoir/renderer.cc
    lavoir/renderer.hh
    lavoir/shaders.hh
    lavoir/surface.hh
    lavoir/units.hh
    lavoir/wave.hh
  )
  set_target_properties(lavoir PROPERTIES UNITY_BUILD OFF)
  target_include_directories(lavoir PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${metal-cpp_SOURCE_DIR})
  target_compile_options(lavoir PRIVATE
    -mmacosx-version-min=26.0
    $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
  target_link_options(lavoir PRIVATE -mmacosx-version-min=26.0)
  target_link_libraries(lavoir PRIVATE
    mp-units::mp-units
    nanoarrow
    "-framework Cocoa"
    "-framework ImageIO"
    "-framework Metal"
    "-framework QuartzCore"
    "-framework UniformTypeIdentifiers")
endif()
