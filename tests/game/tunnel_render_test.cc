#include <moppe/game/tunnel_fittings.hh>
#include <moppe/terrain/roads.hh>

#include <tests/test.hh>

#include <algorithm>
#include <cmath>

using namespace moppe;

namespace tunnel_render_test {
  using terrain::RoadSurface;
  using u::m;
  constexpr game::TunnelProfile road { RoadSurface::tunnel_half_width,
                                       RoadSurface::tunnel_wall_height,
                                       RoadSurface::tunnel_arch_rise };
  constexpr game::TunnelProfile rail {
    3.6f * m, 3.4f * m, 3.4f * m, -.35f * m
  };

  auto slope () {
    std::vector<game::TunnelStation> stations;
    const auto forward = unit_direction (Vec3 (0, 0, 1));
    const auto left = unit_direction (Vec3 (1, 0, 0));
    for (int i = 0; i <= 50; ++i) {
      const auto s = (1.2f * i) * m;
      stations.push_back (
        { displacement ({}, -.05f * s, s), forward, left, s });
    }
    return stations;
  }

  void check_faces (const render::DrawList& dl) {
    MOPPE_CHECK (!dl.empty ());
    for (const auto& run : dl.runs ())
      MOPPE_CHECK (run.state.enclosed);
    const auto& vertices = dl.vertices ();
    MOPPE_CHECK (vertices.size () % 3 == 0);
    const auto at = [&] (std::size_t i) {
      const auto& v = vertices[i];
      return Vec3 (v.px, v.py, v.pz);
    };
    for (std::size_t i = 0; i + 2 < vertices.size (); i += 3) {
      const auto normal = cross (at (i + 1) - at (i), at (i + 2) - at (i));
      MOPPE_CHECK (length (normal) > 1e-7f);
      const auto& v = vertices[i];
      const auto n = Vec3 (v.nx, v.ny, v.nz);
      MOPPE_CHECK (std::abs (length (n) - 1.f) < .001f);
      MOPPE_CHECK (dot (normal, n) > 0.f);
    }
  }
}

MOPPE_TEST (road_lining_starts_at_the_physical_clearance_profile) {
  using namespace tunnel_render_test;
  const auto sections = slope ();
  render::DrawList dl;
  road.build_lining (dl, sections, nullptr, nullptr, 9921);
  check_faces (dl);
  MOPPE_CHECK (!dl.state ().enclosed);
  const auto lining = (sections.size () - 1) * road.segments * 6;
  const auto vertices = std::span (dl.vertices ());
  MOPPE_CHECK (vertices.size () > lining);
  for (const auto& bolt : vertices.subspan (lining)) {
    const auto s = bolt.pz * m;
    MOPPE_CHECK (std::min (s, sections.back ().along - s) > 6.f * m);
  }
  for (int i = 0; i <= road.segments; ++i) {
    auto [x, y] = road.point (i);
    if (y >= road.spring)
      MOPPE_CHECK (abs (y - RoadSurface::tunnel_vault_height (x)) < .001f * m);
    else
      MOPPE_CHECK (abs (x) == road.half_width);
    if (y == meters_t {})
      y -= .25f * m;
    for (const auto& st : { sections.front (), sections.back () })
      MOPPE_CHECK (std::ranges::any_of (dl.vertices (), [&] (const auto& v) {
        return abs (v.px * m - x) < .001f * m &&
               abs (v.py * m - y - y_of (st.centre)) < .001f * m &&
               abs (v.pz * m - st.along) < .001f * m;
      }));
  }
  for (const auto& v : vertices.first (lining)) {
    const auto s = v.pz * m;
    const auto light =
      road.portal_light (std::min (s, sections.back ().along - s));
    MOPPE_CHECK (std::abs (1.f - v.wind / 255.f -
                           light.numerical_value_in (one)) < .0021f);
  }
  MOPPE_CHECK (road.portal_light (2.f * m) > road.portal_light (8.f * m));
  MOPPE_CHECK (road.portal_light (40.f * m) < .025f * proportion[one]);
}

MOPPE_TEST (rail_walks_return_into_ballast_at_both_ends) {
  using namespace tunnel_render_test;
  const auto sections = slope ();
  render::DrawList dl;
  rail.build_track_bed (dl, sections, nullptr, nullptr);
  check_faces (dl);
  for (const auto& st : { sections.front (), sections.back () })
    for (const int side : { -1, 1 })
      for (const auto edge : { 2.08f * m, 3.78f * m })
        MOPPE_CHECK (std::ranges::any_of (dl.vertices (), [&] (const auto& v) {
          return abs (v.px * m - side * edge) < .001f * m &&
                 abs (v.pz * m - st.along) < .001f * m &&
                 std::abs (v.nz) > .99f &&
                 v.py * m - y_of (st.centre) < -.6f * m;
        }));
}

MOPPE_TEST (tunnel_lenses_follow_the_grade_and_face_the_track) {
  using namespace tunnel_render_test;
  const auto sections = slope ();
  for (const bool on_rail : { false, true }) {
    render::DrawList dl;
    const auto lamps = game::build_tunnel_fittings (
      dl,
      on_rail ? rail : road,
      sections,
      on_rail ? game::TunnelUse::railway : game::TunnelUse::road);
    check_faces (dl);
    MOPPE_CHECK (!dl.state ().enclosed);
    MOPPE_CHECK (lamps.size () == 4);
    for (std::size_t i = 0; i < lamps.size (); ++i) {
      const auto& lamp = lamps[i];
      const auto s = z_of (lamp.source);
      const auto h = on_rail ? 3.85f * m : road.spring + road.rise - .48f * m;
      MOPPE_CHECK (abs (s - ((i + .5f) * 15.f) * m) < .001f * m);
      MOPPE_CHECK (abs (y_of (lamp.source) + s * .05f - h) < .001f * m);
      if (on_rail) {
        MOPPE_CHECK (abs (abs (x_of (lamp.source)) - 2.91f * m) < .001f * m);
        MOPPE_CHECK (direction_value (lamp.across)[0] * x_of (lamp.source) >
                     2.9f * m);
        if (i)
          MOPPE_CHECK (lamps[i - 1].across == -lamp.across);
      } else {
        MOPPE_CHECK (x_of (lamp.source) == meters_t {});
      }
    }
  }
}
