#include <moppe/game/actor_models.hh>
#include <moppe/game/bike_model.hh>
#include <moppe/game/boat_model.hh>
#include <moppe/game/bus_model.hh>
#include <moppe/game/chick_model.hh>
#include <moppe/game/cow_model.hh>
#include <moppe/game/crane_truck_model.hh>
#include <moppe/game/fire_truck_model.hh>
#include <moppe/game/garbage_truck_model.hh>
#include <moppe/game/glider_model.hh>
#include <moppe/game/harvester_model.hh>
#include <moppe/game/helicopter_model.hh>
#include <moppe/game/hen_model.hh>
#include <moppe/game/horse_model.hh>
#include <moppe/game/ice_cream_truck_model.hh>
#include <moppe/game/jeep_model.hh>
#include <moppe/game/jet_ski_model.hh>
#include <moppe/game/long_john_model.hh>
#include <moppe/game/monster_truck_model.hh>
#include <moppe/game/moose_model.hh>
#include <moppe/game/mountain_bike_model.hh>
#include <moppe/game/pickup_model.hh>
#include <moppe/game/pig_model.hh>
#include <moppe/game/police_car_model.hh>
#include <moppe/game/rally_car_model.hh>
#include <moppe/game/reindeer_model.hh>
#include <moppe/game/roe_deer_model.hh>
#include <moppe/game/rooster_model.hh>
#include <moppe/game/school_bus_model.hh>
#include <moppe/game/sheep_model.hh>
#include <moppe/game/snowmobile_model.hh>
#include <moppe/game/structure_shading.hh>
#include <moppe/game/timber_truck_model.hh>
#include <moppe/game/tractor_model.hh>
#include <moppe/game/trailer_model.hh>
#include <moppe/render/mesh_occlusion.hh>
#include <moppe/shared/caddy_model.hh>
#include <moppe/shared/farm_model.hh>
#include <moppe/shared/figure.hh>
#include <moppe/shared/hiker_model.hh>
#include <moppe/shared/model_mesh.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <thread>

namespace {
  using namespace moppe;

  void check_packing (const game::model_mesh::Mesh& mesh,
                      const game::model_mesh::PaintStyle* style = nullptr) {
    render::Texture atlas;
    const auto* detail = mesh.surfaces ? &atlas : nullptr;
    render::DrawList dl;
    game::model_mesh::record (dl, mesh, false, style, {}, detail);
    const auto packed = game::model_mesh::prepare (mesh, style, detail);
    MOPPE_CHECK (dl.vertices ().size () == mesh.triangle_count * 3);
    MOPPE_CHECK (packed.indices.size () == dl.vertices ().size ());
    MOPPE_CHECK (packed.runs.size () == dl.runs ().size ());
    for (std::size_t i = 0; i < packed.runs.size (); ++i) {
      const auto& a = packed.runs[i];
      const auto& b = dl.runs ()[i];
      MOPPE_CHECK (a.first == b.first && a.count == b.count);
      MOPPE_CHECK (a.state == b.state && a.texture == b.texture);
    }
    for (std::size_t i = 0; i < packed.indices.size (); ++i) {
      const auto& v = packed.vertices.at (packed.indices[i]);
      MOPPE_CHECK (std::memcmp (&v, &dl.vertices ()[i], sizeof v) == 0);
    }
  }
}

MOPPE_TEST (draw_list_keeps_world_placement_across_stream_origins) {
  render::DrawList first, second;
  const auto place = position (Vec3 (40000, 50, 35000));
  first.clear (place);
  first.translate (place);
  first.begin (render::Prim::Triangles);
  first.vertex (0, 0, 0);
  first.vertex (.001f, 0, 0);
  first.vertex (0, .001f, 0);
  first.end ();
  second.clear (position (Vec3 (39998, 50, 35000)));
  second.translate (1, 2, 3);
  second.append (first);
  second.load_identity ();
  second.begin (render::Prim::Triangles);
  for (int i = 0; i < 3; ++i)
    second.vertex (place);
  second.end ();
  MOPPE_CHECK (second.runs ().size () == 1);
  MOPPE_CHECK (second.vertices ().size () == 6);
  MOPPE_CHECK_NEAR (second.vertices ()[1].px, 2.001f, 1e-6f);
  MOPPE_CHECK_NEAR (second.vertices ()[2].py, .001f, 1e-6f);
  MOPPE_CHECK_NEAR (second.vertices ()[3].px, 2.f, 1e-6f);
  second.clear ();
  MOPPE_CHECK (length2 (position_value (second.origin ())) == 0.f);
}

MOPPE_TEST (a_first_triangle_batch_keeps_only_complete_faces) {
  render::DrawList dl;
  for (int count : { 5, 14, 3 }) {
    dl.clear ();
    dl.begin (render::Prim::Triangles);
    for (int i = 0; i < count; ++i)
      dl.vertex (i, 0, 0);
    dl.end ();
    auto kept = count - count % 3;
    MOPPE_CHECK (int (dl.vertices ().size ()) == kept);
    dl.state ().cull = false;
    dl.begin (render::Prim::Quads);
    for (int i = 0; i < 4; ++i)
      dl.vertex (20 + i, 1, 0);
    dl.end ();
    MOPPE_CHECK (dl.runs ().size () == 2);
    MOPPE_CHECK (int (dl.runs ()[0].count) == kept);
    MOPPE_CHECK (int (dl.runs ()[1].first) == kept);
    MOPPE_CHECK (dl.runs ()[1].count == 6);
    const auto packed = render::index_mesh (dl);
    MOPPE_CHECK (int (packed.indices.size ()) == kept + 6);
    for (int i = 0; i < kept; ++i)
      MOPPE_CHECK (packed.vertices[packed.indices[i]].px == i);
    MOPPE_CHECK (packed.vertices[packed.indices[kept]].px == 20);
  }
}

MOPPE_TEST (indexing_reuses_only_identical_shader_inputs_across_runs) {
  render::DrawList dl;
  const auto empty = render::index_mesh (dl);
  MOPPE_CHECK (empty.indices.empty () && empty.vertices.empty () &&
               empty.runs.empty ());
  const auto triangle = [&] {
    dl.begin (render::Prim::Triangles);
    dl.vertex (0, 0, 0);
    dl.vertex (1, 0, 0);
    dl.vertex (0, 1, 0);
    dl.end ();
  };
  triangle ();
  dl.state ().cull = false;
  triangle ();
  dl.normal (Vec3 (0, 1, 0));
  triangle ();
  dl.uv (0.25f, 0.5f);
  triangle ();
  dl.color (0.3f, 0.4f, 0.1f);
  triangle ();
  dl.wind (0.8f * proportion[one]);
  triangle ();
  dl.material (0.1f, 0.8f, 0.0f);
  triangle ();
  dl.occlusion (0.35f * proportion[one]);
  triangle ();

  const auto mesh = render::index_mesh (dl);
  MOPPE_CHECK (mesh.runs.size () == 2);
  MOPPE_CHECK (mesh.runs[0].count == 3 && mesh.runs[1].first == 3);
  MOPPE_CHECK (!mesh.runs[1].state.cull && mesh.runs[1].count == 21);
  MOPPE_CHECK (mesh.vertices.size () == 21);
  MOPPE_CHECK (mesh.indices.size () == dl.vertices ().size ());
  for (std::size_t i = 0; i < mesh.indices.size (); ++i) {
    MOPPE_CHECK (mesh.indices[i] == (i < 3 ? i : i - 3));
    const auto& v = mesh.vertices.at (mesh.indices[i]);
    MOPPE_CHECK (std::memcmp (&v, &dl.vertices ()[i], sizeof v) == 0);
  }
}

MOPPE_TEST (draw_batch_keeps_geometry_and_origin_but_isolates_producers) {
  render::DrawBatch batch;
  batch.clear (position (Vec3 (100, 0, 0)));
  render::Texture tile;
  auto& dl = batch.next ();
  dl.translate (4, 0, 0);
  dl.set_texture (&tile);
  dl.state ().blend = true;
  dl.color (0, 1, 0, 1);
  dl.push ();
  dl.set_texture (nullptr);
  dl.state ().blend = false;
  dl.color (1, 0, 0, 1);
  dl.pop ();
  const auto draw = [] (render::DrawList& list) {
    list.begin (render::Prim::Triangles);
    list.vertex (101, 0, 0);
    list.vertex (102, 0, 0);
    list.vertex (101, 1, 0);
    list.end ();
  };
  draw (dl);
  draw (batch.next ());
  const auto& runs = batch.list ().runs ();
  const auto& v = batch.list ().vertices ();
  MOPPE_CHECK (runs.size () == 2 && v.size () == 6);
  MOPPE_CHECK (runs[0].texture == &tile && runs[0].state.blend);
  MOPPE_CHECK (!runs[1].texture && !runs[1].state.blend);
  MOPPE_CHECK (v[0].px == 5 && v[0].color.r == 0);
  MOPPE_CHECK (v[3].px == 1 && v[3].color.r == 255);
}

// The exported cabin has glazing inset among opaque panels. Both the
// streamed recorder and baked meshes consume these same draw runs.
MOPPE_TEST (helicopter_panes_share_a_late_run_and_keep_their_finish) {
  render::DrawList dl;
  render::Texture foreign;
  dl.set_texture (&foreign);
  dl.fogged (false);
  game::model_mesh::record (dl, game::helicopter_model::body);
  const auto& runs = dl.runs ();
  MOPPE_CHECK (runs.size () == 2);
  MOPPE_CHECK (!runs[0].texture && !runs[1].texture);
  MOPPE_CHECK (!runs[0].state.glass && runs[0].state.depth_write);
  MOPPE_CHECK (runs[1].state.glass && runs[1].state.blend);
  MOPPE_CHECK (!runs[1].state.depth_write);
  MOPPE_CHECK (runs[1].count > 0 && runs[0].count > runs[1].count);
  MOPPE_CHECK (runs[0].count + runs[1].count ==
               game::helicopter_model::body.triangle_count * 3);
  MOPPE_CHECK (!dl.state ().glass && dl.state ().depth_write);
  const auto& pane = dl.vertices ()[runs[1].first];
  MOPPE_CHECK ((pane.fogged & 1) == 0);
  MOPPE_CHECK ((pane.fogged >> 1) > 0);
  // Glass panes stay unoccluded (AO darkness 0).
  MOPPE_CHECK (pane.wind == 0);
}

// A farm assembly mixes textured cladding with ordinary painted trim.
MOPPE_TEST (farm_relief_is_local_to_its_paint_and_ignores_world_placement) {
  render::Texture tile;
  const game::model_mesh::ReliefPaint paints[] {
    { game::farm_model::paint_slate, &tile }
  };
  render::DrawList local, placed;
  placed.translate (1500, 40, 2600);
  placed.rotate (41.0f * u::deg, 0, 1, 0);
  for (auto* list : { &local, &placed })
    game::model_mesh::record (
      *list, game::farm_model::house, false, nullptr, paints);
  local.batch_static_materials ();
  placed.batch_static_materials ();
  MOPPE_CHECK (local.runs ().size () == 2);
  MOPPE_CHECK (local.vertices ().size () ==
               3 * game::farm_model::house.triangle_count);
  bool found = false;
  for (const auto& run : local.runs ()) {
    for (auto i = run.first; i < run.first + run.count; ++i) {
      const auto& v = local.vertices ()[i];
      MOPPE_CHECK (v.flutter == (run.texture ? 255 : 0));
      MOPPE_CHECK (v.u == placed.vertices ()[i].u);
      MOPPE_CHECK (v.v == placed.vertices ()[i].v);
      found |= run.texture == &tile && (v.u != 0 || v.v != 0);
    }
  }
  MOPPE_CHECK (found);
}

MOPPE_TEST (material_detail_leaves_foliage_relief_and_film_intact) {
  using render::SurfaceDetail;
  render::Texture texture;
  render::DrawList dl;
  dl.flutter (.4f * proportion[one]);
  dl.set_texture (&texture);
  dl.surface_detail (SurfaceDetail::Leather);
  MOPPE_CHECK (dl.pack_vertex ({}).flutter == 102);
  dl.material (.3f, .5f, .1f);
  MOPPE_CHECK (dl.pack_vertex ({}).flutter ==
               static_cast<uint8_t> (SurfaceDetail::Leather));
  dl.set_texture (&texture, true);
  dl.surface_detail (SurfaceDetail::Twill);
  MOPPE_CHECK (dl.pack_vertex ({}).flutter == 255);
  dl.set_texture (&texture);
  MOPPE_CHECK (dl.pack_vertex ({}).flutter == 0);
  dl.worn (.6f);
  dl.surface_detail (SurfaceDetail::Solid);
  MOPPE_CHECK (dl.pack_vertex ({}).lit > 2);
  dl.set_texture (nullptr);
  MOPPE_CHECK (dl.pack_vertex ({}).flutter == 0);
  dl.plain ();
  MOPPE_CHECK (dl.pack_vertex ({}).flutter == 102);
}

MOPPE_TEST (an_indexed_draw_snapshots_the_normal_transform_and_material) {
  using namespace render;
  DrawList dl;
  dl.clear (position (Vec3 (36000.f, 8.f, 22000.f)));
  dl.translate (position (Vec3 (36003.f, 9.f, 21998.f)));
  dl.rotate (.37f * u::rad, 0.f, 1.f, 0.f);
  dl.scale (.57f, 1.1f, 1.45f);
  dl.uv (.317f, .76f);
  dl.fogged (false);
  dl.flutter (.45f * proportion[one]);
  dl.worn (.6f);
  for (const bool relief : { false, true }) {
    dl.push ();
    if (relief) {
      dl.material (.3f, .7f, .1f);
      dl.surface_detail (SurfaceDetail::Leather);
      dl.occlusion (.12f * proportion[one]);
    }
    const auto write = dl.vertex_writer ();
    const auto p = displacement (Vec3 (.6f, .12f, -.3f));
    const auto n = direction_of (p);
    dl.color (.92f, .42f, .23f, .75f);
    dl.normal (n);
    const auto expected = dl.pack_vertex (p);
    dl.pop ();
    dl.plain ();
    dl.uv (0, 0);
    dl.translate (p);
    dl.color (1.f, 1.f, 1.f);
    const auto packed = write.pack (p, n, { .92f, .42f, .23f, .75f });
    MOPPE_CHECK (std::memcmp (&expected, &packed, sizeof (packed)) == 0);
    MOPPE_CHECK (dl.empty ());
  }
}

MOPPE_TEST (assembly_detail_moves_with_the_vehicle_without_splitting_runs) {
  using render::SurfaceDetail;
  using namespace game;
  render::Texture atlas;
  const auto inspect = [&] (const model_mesh::Mesh& mesh,
                            SurfaceDetail required) {
    const auto plain = model_mesh::prepare (mesh);
    const auto rich = model_mesh::prepare (mesh, nullptr, &atlas);
    MOPPE_CHECK (plain.runs.size () == rich.runs.size ());
    MOPPE_CHECK (rich.indices.size () == plain.indices.size ());
    for (const auto& run : rich.runs)
      MOPPE_CHECK (run.texture == &atlas);

    render::DrawList placed;
    placed.translate (1500, 40, 2600);
    placed.rotate (41.0f * u::deg, 0, 1, 0);
    model_mesh::record (placed, mesh, false, nullptr, {}, &atlas);
    MOPPE_CHECK (placed.vertices ().size () == rich.indices.size ());
    bool found = false;
    for (std::size_t i = 0; i < rich.indices.size (); ++i) {
      const auto& v = rich.vertices.at (rich.indices[i]);
      const auto& original = plain.vertices.at (plain.indices[i]);
      const auto& other = placed.vertices ()[i];
      MOPPE_CHECK (v.wind == original.wind && v.lit == original.lit);
      MOPPE_CHECK (v.flutter != 0 && v.flutter == other.flutter);
      MOPPE_CHECK (v.u == other.u && v.v == other.v);
      MOPPE_CHECK (std::isfinite (v.u) && std::isfinite (v.v));
      if (v.flutter != static_cast<uint8_t> (required))
        continue;
      found |= required == SurfaceDetail::Solid || v.u != 0.f || v.v != 0.f;
      if (required == SurfaceDetail::Wood && v.ny > .98f)
        MOPPE_CHECK_NEAR (
          v.v * meters_value (render::surface_period (required)), v.pz, .0001f);
    }
    MOPPE_CHECK (found);
    MOPPE_CHECK (placed.pack_vertex ({}).flutter == 0);
  };
  inspect (bike_model::chassis, SurfaceDetail::Leather);
  inspect (caddy_model::seats, SurfaceDetail::Twill);
  inspect (caddy_model::seats, SurfaceDetail::Leather);
  inspect (caddy_model::wheel, SurfaceDetail::Metal);
  inspect (trailer_model::body, SurfaceDetail::Wood);
  inspect (trailer_model::body, SurfaceDetail::Solid);
  const auto glass = model_mesh::prepare (caddy_model::glass, nullptr, &atlas);
  // The seals are opaque. The clear panes still draw last.
  MOPPE_CHECK (!glass.runs.empty () && glass.runs.back ().state.glass);
  for (const auto& run : glass.runs)
    MOPPE_CHECK (!run.texture);
}

MOPPE_TEST (exported_vehicles_carry_baked_ambient_occlusion) {
  render::DrawList dl;
  game::model_mesh::record (dl, game::bike_model::chassis);
  uint8_t min_dark = 255;
  uint8_t max_dark = 0;
  for (const render::Vertex& v : dl.vertices ()) {
    MOPPE_CHECK ((v.surface.a & 128) != 0);
    min_dark = std::min (min_dark, v.wind);
    max_dark = std::max (max_dark, v.wind);
  }
  MOPPE_CHECK (min_dark < 30);
  MOPPE_CHECK (max_dark > 100);
}

MOPPE_TEST (boat_hull_loads_compressed_bundles_and_weathered_film) {
  render::DrawList dl;
  game::model_mesh::record (dl, game::boat_model::hull);
  MOPPE_CHECK (dl.vertices ().size () ==
               game::boat_model::hull.triangle_count * 3);
  bool has_worn = false;
  bool has_plain = false;
  for (const render::Vertex& v : dl.vertices ()) {
    if (v.lit >= 2)
      has_worn = true;
    else
      has_plain = true;
  }
  MOPPE_CHECK (has_worn);
  MOPPE_CHECK (has_plain);
}

MOPPE_TEST (every_exported_model_loads_from_its_compressed_arrow_bundles) {
  const std::array<const game::model_mesh::Mesh*, 36> samples {
    &game::bike_model::chassis,       &game::boat_model::hull,
    &game::bus_model::body,           &game::caddy_model::body,
    &game::chick_model::body,         &game::cow_model::body,
    &game::farm_model::barn,          &game::fire_truck_model::body,
    &game::garbage_truck_model::body, &game::glider_model::glider,
    &game::harvester_model::body,     &game::helicopter_model::body,
    &game::hen_model::body,           &game::hiker_model::body,
    &game::horse_model::body,         &game::ice_cream_truck_model::body,
    &game::jeep_model::body,          &game::jet_ski_model::hull,
    &game::long_john_model::frame,    &game::monster_truck_model::body,
    &game::moose_model::body,         &game::mountain_bike_model::frame,
    &game::pickup_model::body,        &game::pig_model::body,
    &game::police_car_model::body,    &game::rally_car_model::body,
    &game::reindeer_model::body,      &game::roe_deer_model::body,
    &game::rooster_model::body,       &game::sheep_model::body,
    &game::snowmobile_model::body,    &game::timber_truck_model::body,
    &game::tractor_model::body,       &game::trailer_model::body,
    &game::school_bus_model::body,    &game::crane_truck_model::body,
  };
  // Request in a different order than the worker and compare the
  // consumed stock geometry with a fresh recording, then repaint it.
  game::model_mesh::clear_cache ();
  game::model_mesh::preload_actors (game::model_mesh::actor_models);
  for (const game::model_mesh::Mesh* mesh : samples)
    check_packing (*mesh);
  game::model_mesh::PaintStyle style;
  style.body_colour = DisplayColor (0.65f, 0.02f, 0.3f);
  style.override_finish = true;
  check_packing (game::helicopter_model::body, &style);
  const auto body = game::model_mesh::prepare (game::tractor_model::body);
  MOPPE_CHECK (body.vertices.size () * 2 < body.indices.size ());
  MOPPE_CHECK (game::figure::vertices ().size () ==
               game::hiker_model::body.vertex_count);
  MOPPE_CHECK (game::figure::triangles ().size () ==
               game::hiker_model::body.triangle_count);
  MOPPE_CHECK (game::figure::colours ().size () ==
               game::figure::colour_names ().size ());
  game::model_mesh::clear_cache ();
}

MOPPE_TEST (exported_animals_provide_coarser_lod_tiers) {
  struct AnimalTiers {
    const game::model_mesh::Mesh *near_mesh, *mid_mesh, *far_mesh;
  };
  const std::array<AnimalTiers, 10> bodies { {
    { &game::horse_model::body,
      &game::horse_model::body_mid,
      &game::horse_model::body_far },
    { &game::cow_model::body,
      &game::cow_model::body_mid,
      &game::cow_model::body_far },
    { &game::sheep_model::body,
      &game::sheep_model::body_mid,
      &game::sheep_model::body_far },
    { &game::reindeer_model::body,
      &game::reindeer_model::body_mid,
      &game::reindeer_model::body_far },
    { &game::moose_model::body,
      &game::moose_model::body_mid,
      &game::moose_model::body_far },
    { &game::roe_deer_model::body,
      &game::roe_deer_model::body_mid,
      &game::roe_deer_model::body_far },
    { &game::pig_model::body,
      &game::pig_model::body_mid,
      &game::pig_model::body_far },
    { &game::hen_model::body,
      &game::hen_model::body_mid,
      &game::hen_model::body_far },
    { &game::rooster_model::body,
      &game::rooster_model::body_mid,
      &game::rooster_model::body_far },
    { &game::chick_model::body,
      &game::chick_model::body_mid,
      &game::chick_model::body_far },
  } };
  for (const AnimalTiers& t : bodies) {
    MOPPE_CHECK (t.near_mesh->triangle_count > t.mid_mesh->triangle_count);
    MOPPE_CHECK (t.mid_mesh->triangle_count > t.far_mesh->triangle_count);
    MOPPE_CHECK (t.far_mesh->triangle_count > 0);
    for (const game::model_mesh::Mesh* m :
         { t.near_mesh, t.mid_mesh, t.far_mesh }) {
      render::DrawList dl;
      game::model_mesh::record (dl, *m);
      MOPPE_CHECK (dl.vertices ().size () == m->triangle_count * 3);
    }
  }
  game::model_mesh::clear_cache ();
}

namespace {
  render::DrawList test_roof (bool glass) {
    render::DrawList dl;
    dl.material (0, 0.8f, 0);
    dl.lit (true);
    dl.normal (Vec3 (0, 1, 0));
    dl.begin (render::Prim::Triangles);
    dl.vertex (0, 0, 0);
    dl.vertex (0.25f, 0, 0);
    dl.vertex (0, 0, 0.25f);
    dl.end ();
    auto roof = dl.state ();
    roof.glass = roof.blend = glass;
    roof.depth_write = !glass;
    dl.state (roof);
    dl.begin (render::Prim::Quads);
    dl.vertex (-4, 1, -4);
    dl.vertex (-4, 1, 4);
    dl.vertex (4, 1, 4);
    dl.vertex (4, 1, -4);
    dl.end ();
    return dl;
  }
}

// Both the open hangar and the glazed clerestory use this retained-mesh
// bake. The floor sees an opaque roof from below and sky through glass.
MOPPE_TEST (static_ambient_bake_distinguishes_a_roof_from_glazing) {
  const auto slot =
    std::filesystem::temp_directory_path () / "moppe-test-roof-occlusion.bin";
  std::filesystem::remove (slot);
  for (bool glass : { false, true }) {
    auto dl = test_roof (glass);
    auto expected = dl;
    expected.bake_ambient_occlusion (8.0f * u::m);
    // Cold, warm and truncated slots must all agree. The second roof
    // uses the first roof's slot with a changed opaque run.
    for (int attempt = 0; attempt < 3; ++attempt) {
      if (attempt == 2)
        std::filesystem::resize_file (slot, 8);
      auto copy = dl;
      copy.bake_ambient_occlusion (8.0f * u::m, slot.string ());
      for (std::size_t i = 0; i < copy.vertices ().size (); ++i)
        MOPPE_CHECK (copy.vertices ()[i].wind == expected.vertices ()[i].wind);
    }
    dl.bake_ambient_occlusion (8.0f * u::m, slot.string ());
    MOPPE_CHECK (glass ? dl.vertices ().front ().wind == 0
                       : dl.vertices ().front ().wind > 190);
    MOPPE_CHECK (dl.vertices ().back ().wind == 0);
  }
  std::filesystem::remove (slot);
}

MOPPE_TEST (occlusion_messages_keep_the_whole_roof_and_publish_together) {
  using Bake = render::DrawList::Occlusion;
  for (const bool glass : { false, true }) {
    auto source = test_roof (glass);
    auto expected = source;
    expected.bake_ambient_occlusion (8.f * u::m);
    Bake bake (source, 8.f * u::m, {}, 3);
    MOPPE_CHECK (bake.pieces () == 3 && !bake.ready ());
    MOPPE_CHECK (bake.request (3).empty ());
    MOPPE_CHECK (!bake.accept (3, {}));
    for (auto k : { 2, 0, 1 }) {
      auto packet = bake.request (k);
      auto answer = Bake::answer (packet);
      MOPPE_CHECK (!answer.empty ());
      packet.pop_back ();
      MOPPE_CHECK (Bake::answer (packet).empty ());
      MOPPE_CHECK (!bake.accept (k, {}));
      MOPPE_CHECK (bake.accept (k, answer));
      MOPPE_CHECK (!bake.accept (k, answer));
      MOPPE_CHECK (bake.request (k).empty ());
      MOPPE_CHECK (bake.ready () == (k == 1));
      MOPPE_CHECK (source.vertices ().front ().wind == 0);
    }
    bake.apply ();
    for (std::size_t i = 0; i < source.vertices ().size (); ++i)
      MOPPE_CHECK (source.vertices ()[i].wind == expected.vertices ()[i].wind);
  }
}

MOPPE_TEST (cancelled_occlusion_leaves_no_partial_light_or_cache_entry) {
  using Bake = render::DrawList::Occlusion;
  const auto slot = std::filesystem::temp_directory_path () /
                    "moppe-test-partial-occlusion.bin";
  std::filesystem::remove (slot);
  auto source = test_roof (false);
  {
    Bake abandoned (source, 8.f * u::m, slot.string (), 3);
    MOPPE_CHECK (abandoned.accept (0, Bake::answer (abandoned.request (0))));
    bool refused = false;
    try {
      abandoned.apply ();
    } catch (const std::logic_error&) {
      refused = true;
    }
    MOPPE_CHECK (refused);
  }
  MOPPE_CHECK (!std::filesystem::exists (slot));
  MOPPE_CHECK (source.vertices ().front ().wind == 0);
  {
    Bake retry (source, 8.f * u::m, slot.string (), 4);
    MOPPE_CHECK (retry.accept (2, Bake::answer (retry.request (2))));
    retry.trace (false);
    MOPPE_CHECK (retry.ready ());
    retry.apply ();
  }
  MOPPE_CHECK (source.vertices ().front ().wind > 190);
  auto next = test_roof (false);
  Bake warm (next, 8.f * u::m, slot.string (), 2);
  MOPPE_CHECK (warm.ready () && warm.pieces () == 0);
  warm.apply ();
  for (std::size_t i = 0; i < next.vertices ().size (); ++i)
    MOPPE_CHECK (next.vertices ()[i].wind == source.vertices ()[i].wind);
  std::filesystem::remove (slot);
}

MOPPE_TEST (arrival_shading_installs_complete_meshes_only_on_the_owner) {
  struct Walls : test::RecordingRenderer {
    std::vector<render::IndexedMesh> meshes;
    render::MeshPtr
    create_indexed_mesh (const render::IndexedMesh& mesh) override {
      meshes.push_back (mesh);
      return std::make_shared<render::Mesh> ();
    }
  } renderer;
  const auto owner = std::this_thread::get_id ();
  std::size_t delivered = 0;
  const auto fill = [&] (game::StructureShading& batch) {
    for (std::size_t i = 0; i < 10; ++i)
      game::StructureShading::record (renderer,
                                      &batch,
                                      test_roof (i % 2),
                                      8.f * u::m,
                                      {},
                                      [&, i] (render::MeshPtr mesh) {
                                        MOPPE_CHECK (
                                          std::this_thread::get_id () == owner);
                                        MOPPE_CHECK (mesh && delivered == i);
                                        ++delivered;
                                      });
    batch.start ();
  };
  {
    game::StructureShading abandoned;
    fill (abandoned);
    // Interrupt a whole batch before acknowledging any uploads.
  }
  MOPPE_CHECK (!delivered && renderer.meshes.empty ());
  game::StructureShading live;
  fill (live);
  MOPPE_CHECK (live.progress () == proportion_t {});
  live.poll (renderer);
  MOPPE_CHECK (live.poll (renderer, true));
  MOPPE_CHECK (live.poll (renderer));
  MOPPE_CHECK (live.progress () == 1.f * proportion[one]);
  MOPPE_CHECK (delivered == 10 && renderer.meshes.size () == 10);
  for (std::size_t i = 0; i < renderer.meshes.size (); ++i) {
    auto dl = test_roof (i % 2);
    dl.bake_ambient_occlusion (8.f * u::m);
    dl.batch_static_materials ();
    const auto expected = render::index_mesh (dl);
    const auto& mesh = renderer.meshes[i];
    MOPPE_CHECK (mesh.indices == expected.indices);
    MOPPE_CHECK (mesh.vertices.size () == expected.vertices.size ());
    MOPPE_CHECK (mesh.runs.size () == expected.runs.size ());
    for (std::size_t j = 0; j < mesh.vertices.size (); ++j)
      MOPPE_CHECK (std::memcmp (&mesh.vertices[j],
                                &expected.vertices.at (j),
                                sizeof (render::Vertex)) == 0);
  }
}

// The standing mill and its ruin have the same raised stone footing.
// Removing the walls and roof must uncover its top, including at the far LOD.
MOPPE_TEST (ruined_mill_footing_is_open_to_the_sky) {
  const auto top_darkness = [] (const game::model_mesh::Mesh& mesh) {
    render::DrawList dl;
    game::model_mesh::record (dl, mesh);
    int darkest = -1;
    for (const auto& v : dl.vertices ())
      if (v.ny > 0.99f && v.py > 0)
        darkest = std::max (darkest, static_cast<int> (v.wind));
    return darkest;
  };
  const int exposed = top_darkness (game::farm_model::mill_ruin_far);
  const int covered = top_darkness (game::farm_model::mill_base_far);
  MOPPE_CHECK (exposed >= 0 && exposed < 10);
  MOPPE_CHECK (covered > exposed + 60);
}
