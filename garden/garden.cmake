# Offline garden planner. Private survey data stays outside Git.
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
  garden/plumbing.cc
  garden/watering.cc
  garden/view.cc
  garden/yard.cc)
moppe_configure_code_target(garden-core PUBLIC)
target_link_libraries(garden-core PUBLIC moppe-engine)
set_target_properties(garden-core PROPERTIES UNITY_BUILD OFF)
add_executable(moppe-garden EXCLUDE_FROM_ALL
  moppe/platform/sdl/picture.cc
  garden/main.cc garden/studio.cc garden/library.cc garden/welcome.cc
  garden/outline_panel.cc garden/sketch.cc
  garden/garden.cc garden/commands.cc garden/controls.cc
  garden/panel.cc garden/feature_labels.cc garden/item_panel.cc garden/water_panel.cc
  garden/route_panel.cc
  garden/arrange_controls.cc garden/arrange_panel.cc
  garden/select_controls.cc garden/selection_panel.cc
  garden/trace_controls.cc garden/trace_panel.cc
  garden/sun_panel.cc garden/layout_panel.cc garden/level_panel.cc
  garden/rain_panel.cc garden/digger_panel.cc)
set_target_properties(moppe-garden PROPERTIES UNITY_BUILD OFF)
target_link_libraries(moppe-garden PRIVATE garden-core)
moppe_add_sdl_host(moppe-garden)
if(TARGET moppe-tests)
  target_sources(moppe-tests PRIVATE garden/test.cc garden/digger_test.cc
    garden/outline_test.cc garden/existing_test.cc garden/scene_test.cc
    garden/survey_test.cc
    garden/calendar_test.cc garden/project_test.cc garden/arrangement_test.cc
    garden/plumbing_test.cc garden/selection_test.cc garden/reference_test.cc)
  target_link_libraries(moppe-tests PRIVATE garden-core)
endif()
