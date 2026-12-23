# Walkable garden planner. Private survey data stays outside Git.
add_library(garden-core STATIC EXCLUDE_FROM_ALL
  garden/survey.cc
  garden/survey_source.cc
  garden/parcel.cc
  garden/plot.cc
  garden/projects.cc
  garden/plot_form.cc
  garden/existing.cc
  garden/outline.cc
  garden/outline_editor.cc
  garden/plot_mesh.cc
  garden/scene.cc
  garden/study_layer.cc
  garden/tree_mesh.cc
  garden/turf.cc
  garden/structures.cc
  garden/levels.cc
  garden/rain.cc
  garden/calendar.cc
  garden/sun.cc
  garden/arrangement.cc
  garden/selection.cc
  garden/reference.cc
  garden/plan.cc
  garden/plan_io.cc
  garden/dimensions.cc
  garden/layouts.cc
  garden/pdf.cc
  garden/print.cc
  garden/schedule.cc
  garden/print_site.cc
  garden/access.cc
  garden/planting.cc
  garden/orchard.cc
  garden/soil.cc
  garden/digger.cc
  garden/person.cc
  garden/house.cc
  garden/plumbing.cc
  garden/watering.cc
  garden/view.cc
  garden/yard.cc)
moppe_configure_code_target(garden-core PUBLIC)
target_link_libraries(garden-core PUBLIC moppe-yard)
set_target_properties(garden-core PROPERTIES UNITY_BUILD OFF)
add_executable(moppe-garden EXCLUDE_FROM_ALL
  moppe/platform/sdl/picture.cc moppe/platform/sdl/local_file.cc
  garden/main.cc garden/studio.cc garden/library.cc garden/welcome.cc
  garden/outline_panel.cc garden/sketch.cc
  garden/garden.cc garden/commands.cc garden/controls.cc garden/actions.cc
  garden/panel.cc garden/feature_labels.cc garden/item_panel.cc garden/water_panel.cc
  garden/route_panel.cc
  garden/arrange_controls.cc garden/arrange_panel.cc
  garden/select_controls.cc garden/selection_panel.cc
  garden/trace_controls.cc garden/trace_panel.cc
  garden/sun_panel.cc garden/layout_panel.cc garden/level_panel.cc
  garden/rain_panel.cc garden/digger_panel.cc)
set_target_properties(moppe-garden PROPERTIES UNITY_BUILD OFF)
target_link_libraries(moppe-garden PRIVATE garden-core)
if(EMSCRIPTEN)
  # Never preload a development library. An explicit list also keeps
  # saved variants and tracing photographs out of the fictional cottage.
  file(GLOB garden_groups CONFIGURE_DEPENDS
    RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} garden/examples/groups/*.group)
  file(READ ${CMAKE_CURRENT_SOURCE_DIR}/garden/icon.svg GARDEN_ICON)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS garden/icon.svg)
  # Enable MEMFS trackingDelegate callbacks for the browser library.
  target_link_options(moppe-garden PRIVATE -sFS_DEBUG=1)
  moppe_add_sdl_host(moppe-garden
    SHELL ${CMAKE_CURRENT_SOURCE_DIR}/garden/web/shell.html
    INITIAL_MEMORY 128MB
    PRE_JS ${CMAKE_CURRENT_SOURCE_DIR}/garden/web/storage.js
      ${CMAKE_CURRENT_SOURCE_DIR}/garden/web/library.js
    ASSETS ${garden_groups}
      data/models/gardener data/models/hiker data/models/wayside data/models/riga
      data/models/cecilia data/models/marcel
      textures/sawn-boards.tga textures/roof-slate.tga textures/roof-shingle.tga
      textures/aggregate.tga textures/folded-sheet.tga textures/grass3.tga
      garden/examples/cottage/site/plot.txt
      garden/examples/cottage/site/existing.garden
      garden/examples/cottage/design.garden
      "garden/examples/cottage/Layouts/Open lawn.garden")
else()
  moppe_add_sdl_host(moppe-garden)
endif()
if(APPLE)
  # Resolve licences here so bundle-mac also works with a shared dependency
  # cache or a FETCHCONTENT_SOURCE_DIR override.
  set(notices "${CMAKE_CURRENT_BINARY_DIR}/garden-licences")
  if(sdl3_SOURCE_DIR)
    configure_file("${sdl3_SOURCE_DIR}/LICENSE.txt"
      "${notices}/SDL3.txt" COPYONLY)
  endif()
  configure_file("${metal-cpp_SOURCE_DIR}/LICENSE.txt"
    "${notices}/metal-cpp.txt" COPYONLY)
  configure_file("${mp-units_SOURCE_DIR}/LICENSE.md"
    "${notices}/mp-units.md" COPYONLY)
  foreach(lib box3d core-math zstd)
    configure_file(third_party/${lib}/LICENSE "${notices}/${lib}.txt" COPYONLY)
  endforeach()
  foreach(file LICENSE.txt NOTICE.txt FLATCC-LICENSE)
    configure_file(third_party/nanoarrow/${file}
      "${notices}/nanoarrow-${file}" COPYONLY)
  endforeach()
endif()
if(TARGET moppe-tests)
  target_sources(moppe-tests PRIVATE garden/test.cc garden/digger_test.cc
    garden/outline_test.cc garden/existing_test.cc garden/scene_test.cc
    garden/survey_test.cc
    garden/calendar_test.cc garden/project_test.cc garden/arrangement_test.cc
    garden/plumbing_test.cc garden/selection_test.cc garden/reference_test.cc)
  target_link_libraries(moppe-tests PRIVATE garden-core)
endif()
