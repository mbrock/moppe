#include <moppe/renderer/world/boulder_hull.hh>

#include <tests/test.hh>

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace moppe::nhal::world {
  MOPPE_TEST (all_three_boulder_meshes_are_closed_and_share_their_corners) {
    const auto& mesh = boulder_topology ();
    MOPPE_CHECK (mesh.corners.size () == 162);
    MOPPE_CHECK (mesh.indices.size () == 60 + 960);
    MOPPE_CHECK (mesh.medium.size () == 240);
    const auto closed = [&] (std::span<const std::uint16_t> tris,
                             std::size_t size) {
      std::map<std::pair<unsigned, unsigned>, int> edges;
      for (std::size_t i = 0; i < tris.size (); i += 3)
        for (int j = 0; j < 3; ++j) {
          const auto a = tris[i + j], b = tris[i + (j + 1) % 3];
          MOPPE_CHECK (a < size && a != b);
          ++edges[{ a, b }];
        }
      MOPPE_CHECK (edges.size () == tris.size ());
      for (auto [edge, n] : edges) {
        MOPPE_CHECK (n == 1);
        MOPPE_CHECK (edges.contains (std::pair { edge.second, edge.first }));
      }
    };
    closed (std::span (mesh.indices).first (60), 12);
    closed (mesh.medium, 42);
    closed (std::span (mesh.indices).subspan (60), 162);
  }

  MOPPE_TEST (cleaved_stone_ray_mesh_keeps_its_buried_side_and_full_crown) {
    render::BoulderInstance stone {};
    stone.radius = 1.25f * u::m;
    for (const auto seed : { 0u, 57u, 123u, 0xffffffffu, 0x7fc08000u }) {
      stone.seed = seed;
      const BoulderHull hull (stone);
      const auto proxy = hull.proxy (false);
      MOPPE_CHECK (hull.proxy (true).size () == 320);
      MOPPE_CHECK (proxy.size () == 80);
      bool above = false, below = false;
      for (const auto& offset : hull.offsets) {
        const auto d = length (displacement_value (offset)) * u::m;
        MOPPE_CHECK (d > .1f * stone.radius && d < 2.1f * stone.radius);
        above |= y_of (offset) > .25f * stone.radius;
        below |= y_of (offset) < -.5f * stone.radius;
      }
      MOPPE_CHECK (above && below);
    }
  }

  MOPPE_TEST (forest_erratic_matches_the_metal_shadow_sculpt) {
    // GPU samples of offsets (before moss/snow) at the third view in
    // tools/stone.shots. Include the crown, cleaved face and buried skirt.
    const render::BoulderInstance stone {
      .ground_normal =
        Vec3 (.06704119f, .9976368f, .01504405f) * terrain::terrain_normal[one],
      .radius = 1.8668901f * u::m,
      .seed = 4263699554u
    };
    const BoulderHull hull (stone);
    const auto check = [&] (std::size_t i, displacement_t expected) {
      const auto error = hull.offsets[i] - expected;
      MOPPE_CHECK (length (displacement_value (error)) * u::m < .0001f * u::m);
    };
    check (0, displacement ({ -.649481f, 1.284678f, .960483f }));
    check (8, displacement ({ -1.408809f, -1.453207f, -.094029f }));
    check (35, displacement ({ 1.453930f, -.539662f, -.947919f }));
    check (62, displacement ({ -1.427708f, .318873f, 1.344385f }));
    check (143, displacement ({ -1.340274f, -1.137962f, -.582252f }));
  }

  MOPPE_TEST (stones_follow_the_eye_across_a_seam_without_rebuilding) {
    BoulderWindow window;
    const auto period = plan_extent (80000.f * u::m, 80000.f * u::m);
    std::array<BoulderSeed, 3> rocks { {
      { { 1, 150, 79999, 1.2f }, { 0, 1, 0 }, 123u },
      { { .5f, 150, .25f, .03f }, { 0, 1, 0 }, 42u },
      { { 1, 250, 79999, 1.f }, { 0, 1, 0 }, 3u },
    } };
    const auto refresh = [&] (const position_t& eye, bool trace) {
      window.begin ();
      window.include (rocks, eye, period);
      window.finish (trace);
      MOPPE_CHECK (window.stones ().size () == 1);
    };
    refresh (position ({ 79998, 151, 2 }), true);
    const auto& local = window.stones ().front ();
    MOPPE_CHECK (local.instance.centre == position ({ 80001, 150, -1 }));
    const auto* cached = local.hull.get ();
    MOPPE_CHECK (cached && local.rays && local.rays->size () == 320);
    core::RayGeometry scene;
    scene.begin (1, position ({ 79998, 151, 2 }));
    scene.add (*local.rays, { Mat4::identity (), local.instance.centre });
    scene.finish ();
    MOPPE_CHECK (scene.size () == 320);
    for (const auto lane : scene.positions ())
      MOPPE_CHECK (std::abs (lane) < 6.f);
    refresh (position ({ -2, 151, 80002 }), false);
    MOPPE_CHECK (window.stones ().front ().instance.centre ==
                 position ({ 1, 150, 79999 }));
    MOPPE_CHECK (window.stones ().front ().hull.get () == cached);
    MOPPE_CHECK (!window.stones ().front ().rays);
    const auto old = window.stones ().front ().hull->offsets[0];
    rocks[0].centre_radius[3] *= 2.f;
    refresh (position ({ -2, 151, 80002 }), true);
    const auto now = window.stones ().front ().hull->offsets[0];
    MOPPE_CHECK (now == 2.f * old);
    window.begin ();
    window.finish (true);
    MOPPE_CHECK (window.stones ().empty ());
  }

  MOPPE_TEST (a_dense_bank_retains_whole_stones_within_the_ray_budget) {
    BoulderWindow window;
    std::vector<BoulderSeed> bank;
    for (unsigned i = 0; i < 160; ++i)
      bank.push_back (
        { { float (i % 16), 0, float (i / 16), .75f }, { 0, 1, 0 }, i });
    const auto visit = [&] {
      window.begin ();
      window.include (bank, {}, {});
      window.finish (true);
      MOPPE_CHECK (window.stones ().size () == BoulderWindow::capacity);
      std::vector<std::uint32_t> visible;
      std::size_t count = 0;
      for (const auto& s : window.stones ())
        if (s.rays) {
          visible.push_back (s.instance.seed);
          const auto faces = s.rays->size ();
          MOPPE_CHECK (faces == 80 || faces == 320);
          count += faces;
        }
      MOPPE_CHECK (count == BoulderWindow::ray_budget);
      MOPPE_CHECK (visible.size () == 15);
      MOPPE_CHECK (visible.front () == 0u);
      return visible;
    };
    const auto first = visit ();
    std::reverse (bank.begin (), bank.end ());
    MOPPE_CHECK (visit () == first);
  }
}
