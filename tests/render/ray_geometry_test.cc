#include <moppe/renderer/core/ray_geometry.hh>

#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace {
  using namespace moppe;
  using nhal::core::RayGeometry;
  using nhal::core::RayProxy;

  void triangle (render::IndexedMesh& mesh,
                 const position_t& a,
                 const position_t& b,
                 const position_t& c,
                 render::DrawState state = {}) {
    const auto first = std::uint32_t (mesh.indices.size ());
    mesh.runs.push_back ({ state, nullptr, first, 3 });
    for (const position_t& at : { a, b, c }) {
      const auto& p = position_value (at);
      render::Vertex v {};
      v.px = p[0];
      v.py = p[1];
      v.pz = p[2];
      v.color = { 1.f, .5f, 0.f };
      v.lit = 1;
      mesh.indices.push_back (std::uint32_t (mesh.vertices.size ()));
      mesh.vertices.push_back (v);
    }
  }

  RayProxy panel () {
    render::IndexedMesh mesh;
    triangle (mesh,
              position ({ 0, 0, 0 }),
              position ({ 1, 0, 0 }),
              position ({ 0, 1, 0 }));
    return { mesh, position ({ .5f, .5f, 0 }), displacement ({ .5f, .5f, 0 }) };
  }
}

MOPPE_TEST (ray_proxy_keeps_opaque_authored_gaps_and_linear_colour) {
  render::IndexedMesh mesh;
  const auto face = [&] (render::DrawState state) {
    triangle (mesh,
              position ({ 0, 0, 0 }),
              position ({ 1, 0, 0 }),
              position ({ 0, 1, 0 }),
              state);
  };
  face ({});
  mesh.vertices[2].color.b = 255;
  for (auto flag : { &render::DrawState::blend,
                     &render::DrawState::additive,
                     &render::DrawState::glass,
                     &render::DrawState::raster,
                     &render::DrawState::depth_write }) {
    render::DrawState state;
    state.*flag = !(state.*flag);
    face (state);
  }
  triangle (mesh, {}, {}, {});
  const RayProxy proxy (
    mesh, position ({ .5f, .5f, 0 }), displacement ({ .5f, .5f, 0 }));
  MOPPE_CHECK (proxy.size () == 1);

  RayGeometry rays;
  rays.begin (7, {});
  rays.add (proxy, { Mat4::identity () });
  rays.finish ();
  MOPPE_CHECK (rays.size () == 1 && rays.frame_index () == 7);
  MOPPE_CHECK (rays.positions ().size () == 9);
  const auto surface = rays.surfaces ().front ();
  MOPPE_CHECK (surface[0] == 0 && surface[1] == 0);
  const auto green = std::round (255 * std::pow (128.f / 255, 2.2f));
  MOPPE_CHECK (surface[2] == 255.f + 256.f * green);
  MOPPE_CHECK_NEAR (surface[3], 1.f / 3.f, .0001f);
}

MOPPE_TEST (ray_geometry_preserves_a_small_moving_part_far_from_zero) {
  const auto proxy = panel ();
  RayGeometry rays;
  const auto origin = position ({ 79000, 50, 75000 });
  rays.begin (1, position ({ 79003, 51, 75001 }));
  rays.add (proxy, { Mat4::translation ({ .001f, 0, -.002f }), origin });
  rays.finish ();
  MOPPE_CHECK (rays.size () == 1);
  if (rays.size ()) {
    MOPPE_CHECK_NEAR (rays.positions ()[0], -2.999f, .00001f);
    MOPPE_CHECK_NEAR (rays.positions ()[2], -1.002f, .00001f);
  }
}

MOPPE_TEST (ray_geometry_rebases_each_pose_and_never_uses_stale_casters) {
  const auto proxy = panel ();
  RayGeometry rays;
  const position_t camera = position ({ 79000, 50, 75000 });
  for (int i = 0; i < 2; ++i) {
    rays.begin (42 + i, camera);
    // Behind the eye in the camera's +Z hemisphere. Only distance matters.
    rays.add (proxy,
              { Mat4::translation (position_value (camera) + Vec3 (i, 0, 5)) *
                Mat4::scaling ({ -.003f, 2, 1 }) });
    rays.add (
      proxy,
      { Mat4::translation (position_value (camera) + Vec3 (0, 0, -80)) });
    rays.add (proxy,
              { Mat4::translation (position_value (camera)) *
                Mat4::scaling ({ 1, 0, 1 }) });
    rays.finish ();
    MOPPE_CHECK (rays.size () == 1);
    MOPPE_CHECK_NEAR (rays.positions ()[3], i - .003f, .000001f);
    MOPPE_CHECK_NEAR (rays.positions ()[7], 2.f, .000001f);
    MOPPE_CHECK_NEAR (rays.positions ()[8], 5.f, .000001f);
    // Mirroring folds the -Z pole onto the corner of the octahedron.
    MOPPE_CHECK (rays.surfaces ()[0][0] == 1 && rays.surfaces ()[0][1] == 1);
  }
  rays.begin (44, {});
  rays.finish ();
  MOPPE_CHECK (rays.positions ().empty () && rays.surfaces ().empty ());
  rays.clear ();
  MOPPE_CHECK (rays.frame_index () != 44);
}

MOPPE_TEST (ray_proxy_localises_map_wide_batches_and_crossing_bridges) {
  render::IndexedMesh mesh;
  for (int i = 0; i < 500; ++i)
    triangle (mesh,
              position ({ 0, 0, 0 }),
              position ({ 10, 0, 0 }),
              position ({ 0, 10, 0 }));
  triangle (mesh,
            position ({ 79000, 0, 0 }),
            position ({ 79001, 0, 0 }),
            position ({ 79000, 1, 0 }));
  triangle (mesh,
            position ({ 78800, 0, 1 }),
            position ({ 79010, 0, 1 }),
            position ({ 78800, 3, 1 }));
  RayProxy proxy (
    mesh, position ({ 39505, 5, .5f }), displacement ({ 39505, 5, .5f }));
  RayGeometry rays;
  rays.begin (1, position ({ 79000, 0, 0 }));
  rays.add (proxy, {});
  rays.finish ();
  MOPPE_CHECK (rays.size () == 2);
  MOPPE_CHECK_NEAR (rays.positions ()[3], 1.f, .0001f);
  MOPPE_CHECK_NEAR (rays.positions ()[9], -200.f, .001f);
}

MOPPE_TEST (ray_proxy_keeps_the_courses_of_a_nearby_terrace) {
  render::IndexedMesh mesh;
  // The 16 m wall shares a mesh with small foliage. A cut by area alone
  // must not let indirect light straight through the stone courses.
  for (int i = 0; i < 32; ++i)
    for (int j = 0; j < 16; ++j) {
      const auto x = .5f * i, y = .25f * j;
      const auto a = position ({ x, y, 0 });
      const auto b = position ({ x + .5f, y + .25f, 0 });
      triangle (mesh, a, position ({ x + .5f, y, 0 }), b);
      triangle (mesh, a, b, position ({ x, y + .25f, 0 }));
      for (int k = 0; k < 6; ++k)
        triangle (mesh,
                  a,
                  position ({ x + .02f, y, 0 }),
                  position ({ x, y + .01f * (k + 1), 0 }));
    }
  RayProxy wall (mesh, position ({ 8, 2, 0 }), displacement ({ 8, 2, 0 }));
  RayGeometry rays;
  rays.begin (1, {});
  rays.add (wall, {});
  rays.finish ();
  MOPPE_CHECK (rays.size () == 32 * 16 * 2);
}

MOPPE_TEST (ray_geometry_reserves_the_budget_for_nearby_instances) {
  const auto proxy = panel ();
  RayGeometry rays;
  rays.begin (0, {});
  for (std::size_t i = 0; i < RayGeometry::max_triangles; ++i)
    rays.add (proxy, { Mat4::translation ({ 30, 0, 0 }) });
  rays.add (proxy, { Mat4::translation ({ 3, 0, 0 }) });
  rays.finish ();
  MOPPE_CHECK (rays.size () == RayGeometry::max_triangles);
  MOPPE_CHECK (rays.positions ().size () == rays.size () * 9);
  MOPPE_CHECK_NEAR (rays.positions ()[0], 3.f, .00001f);
}

MOPPE_TEST (ray_proxy_collapses_detail_without_perforating_a_panel) {
  render::IndexedMesh mesh;
  const auto point = [] (int x, int y) {
    return position ({ x / 32.f, y / 32.f, 0 });
  };
  for (int j = 0; j < 32; ++j)
    for (int i = 0; i < 32; ++i) {
      triangle (mesh, point (i, j), point (i + 1, j), point (i + 1, j + 1));
      triangle (mesh, point (i, j), point (i + 1, j + 1), point (i, j + 1));
    }
  RayProxy proxy (
    mesh, position ({ .5f, .5f, 0 }), displacement ({ .5f, .5f, 0 }));
  RayGeometry rays;
  rays.begin (1, {});
  rays.add (proxy, {});
  rays.finish ();
  MOPPE_CHECK (rays.size () < 100);
  const auto p = rays.positions ();
  square_meters_t total {};
  for (std::size_t i = 0; i < p.size (); i += 9) {
    const meters_t ax = (p[i + 3] - p[i]) * u::m;
    const meters_t ay = (p[i + 4] - p[i + 1]) * u::m;
    const meters_t bx = (p[i + 6] - p[i]) * u::m;
    const meters_t by = (p[i + 7] - p[i + 1]) * u::m;
    total += .5f * (ax * by - ay * bx);
  }
  MOPPE_CHECK_NEAR (total.numerical_value_in (u::m * u::m), 1.f, .001f);
}

MOPPE_TEST (ray_geometry_derives_normals_from_the_posed_surface) {
  render::IndexedMesh mesh;
  triangle (mesh, {}, position ({ 1, 1, 0 }), position ({ 0, 1, 1 }));
  const RayProxy proxy (
    mesh, position ({ .5f, .5f, .5f }), displacement ({ .5f, .5f, .5f }));
  RayGeometry rays;
  rays.begin (1, {});
  rays.add (proxy, { Mat4::scaling ({ 2, 1, 4 }) });
  rays.finish ();
  MOPPE_CHECK (rays.size () == 1);
  // Transformed edges cross to (4, -8, 2), with L1 length 14.
  MOPPE_CHECK_NEAR (rays.surfaces ()[0][0], 2.f / 7.f, .00001f);
  MOPPE_CHECK_NEAR (rays.surfaces ()[0][1], -4.f / 7.f, .00001f);
}

MOPPE_TEST (ray_geometry_keeps_solid_stems_inside_a_separate_budget) {
  RayGeometry rays;
  render::TrunkCasters& trees = rays;
  const auto up = unit_direction ({ 0, 1, 0 });
  const position_t eye = position ({ 79000, 13, 75000 });
  const auto offer = [&] (const position_t& root,
                          meters_t radius,
                          render::ForestSpecies species) {
    trees.trunk (root, up, 10.f * u::m, radius, species);
  };
  using enum render::ForestSpecies;
  rays.begin (1, eye);
  offer (eye, .015f * u::m, Pine);
  offer (position ({ 79024, 13, 75024 }), .2f * u::m, Pine);
  offer (position ({ 79000, -40, 75000 }), .2f * u::m, Conifer);
  rays.finish ();
  MOPPE_CHECK (rays.size () == 0);

  rays.begin (2, eye);
  for (std::size_t i = 0; i < 2 * RayGeometry::max_trunks; ++i)
    offer (position ({ 79000, 10, 75025 }), .12f * u::m, Conifer);
  offer (position ({ 79002, 10, 75000 }), .2f * u::m, Broadleaf);
  const auto mesh = panel ();
  rays.add (mesh, { Mat4::translation ({ 79000, 13, 75030 }) });
  rays.finish ();
  MOPPE_CHECK (rays.size () == 12 * RayGeometry::max_trunks + 1);
  // The late, pale birch is nearest. Its taper and bark survive packing.
  const auto p = rays.positions ();
  MOPPE_CHECK_NEAR (p[0], 2.2f, .0001f);
  MOPPE_CHECK_NEAR (p[1], -3.f, .0001f);
  MOPPE_CHECK_NEAR (p[3], 2.064f, .0001f);
  MOPPE_CHECK_NEAR (p[4], 7.f, .0001f);
  MOPPE_CHECK (rays.surfaces ()[0][3] > rays.surfaces ()[12][3]);
  MOPPE_CHECK_NEAR (p.back (), 30.f, .0001f);
}

MOPPE_TEST (ray_geometry_respects_trunk_tilt_and_vertical_reach) {
  RayGeometry rays;
  rays.begin (0, position ({ 0, 36, 0 }));
  rays.trunk ({},
              unit_direction ({ .6f, .8f, 0 }),
              10.f * u::m,
              .2f * u::m,
              render::ForestSpecies::Pine);
  rays.finish ();
  MOPPE_CHECK (rays.size () == 12);
  const auto p = rays.positions ();
  MOPPE_CHECK_NEAR (p[3], 6.f + .064f * .8f, .0001f);
  MOPPE_CHECK_NEAR (p[4], -28.f - .064f * .6f, .0001f);
}
