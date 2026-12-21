#include <moppe/terrain/waterline.hh>

#include <tests/test.hh>

#include <array>
#include <vector>

using namespace moppe;
using namespace moppe::terrain;

namespace {
  WaterBodyMembership uniform_membership (std::size_t count, WaterBodyId body) {
    return WaterBodyMembership (
      std::vector<WaterBodyId> (count, body),
      WaterBodyDomain (body == no_water_body ? 0 : body.value + 1));
  }

  ElevationMap elevation_map (std::size_t width,
                              std::size_t height,
                              std::vector<float> values) {
    return make_elevation_map (TerrainDomain (width, height),
                               std::move (values));
  }
}

MOPPE_TEST (waterline_finds_the_exact_bilinear_crossing) {
  // Ground climbs along x (0, 4, 8) out of a lake at level 1; the
  // sheet holds the level on the wet column and ground elsewhere, as
  // the painter does.  The level meets the ground slope a quarter of
  // the way along the first edge.
  const std::array ground { 0.f, 4.f, 8.f, 0.f, 4.f, 8.f, 0.f, 4.f, 8.f };
  const ElevationMap terrain = make_elevation_map (
    TerrainDomain (3, 3, 2.0f * mp_units::si::metre), ground);
  const ElevationMap surface =
    elevation_map (3, 3, { 1.f, 4.f, 8.f, 1.f, 4.f, 8.f, 1.f, 4.f, 8.f });
  const Waterline waterline =
    extract_waterline (terrain,
                       surface,
                       uniform_membership (9, WaterBodyId { 4 }),
                       0.0f * surface_elevation[u::m]);

  // The wrap gives the wet column a second shoreline where the ground
  // falls from 8 back toward the water: level 1 meets that slope at
  // x = 5.75.  Both contours are straight lines of constant x.
  MOPPE_CHECK (waterline.contours.size () == 2);
  std::vector<float> shorelines;
  for (const WaterlineContour& contour : waterline.contours) {
    MOPPE_CHECK (contour.body == 4u);
    MOPPE_CHECK (contour.size () >= 3);
    for (std::size_t i = 1; i < contour.size (); ++i)
      MOPPE_CHECK_NEAR (meters_value (x_of (contour.points[i])),
                        meters_value (x_of (contour.points[0])),
                        1e-6f);
    shorelines.push_back (meters_value (x_of (contour.points[0])));
  }
  std::ranges::sort (shorelines);
  MOPPE_CHECK_NEAR (shorelines[0], 0.5f, 1e-6f);
  MOPPE_CHECK_NEAR (shorelines[1], 5.75f, 1e-6f);
}

MOPPE_TEST (waterline_follows_the_signed_bank_across_a_sloping_sheet) {
  const auto terrain =
    elevation_map (3, 3, { 0.f, 4.f, 4.f, 0.f, 4.f, 4.f, 0.f, 4.f, 4.f });
  const auto surface =
    elevation_map (3, 3, { 1.f, 3.f, 3.f, 1.f, 3.f, 3.f, 1.f, 3.f, 3.f });
  const auto shore = extract_waterline (terrain,
                                        surface,
                                        uniform_membership (9, no_water_body),
                                        0.f * surface_elevation[u::m]);
  MOPPE_CHECK (shore.contours.size () == 2);
  for (const auto& loop : shore.contours)
    for (const auto& p : loop.points)
      MOPPE_CHECK_NEAR (std::abs (meters_value (x_of (p)) - 1.5f), 1.f, 1e-6f);
}

MOPPE_TEST (waterline_resolves_offset_saddles_on_either_diagonal_and_seam) {
  const auto terrain = elevation_map (4, 4, std::vector<float> (16, 10.f));
  for (const auto x : { 1u, 3u })
    for (const auto z : { 1u, 3u })
      for (const auto flip : { false, true }) {
        const auto loops = [&] (std::array<meters_t, 4> depths) {
          const auto [a, b, c, d] = depths;
          std::vector<float> level (16, 9.f);
          const auto left = flip ? (x + 1) % 4 : x;
          const auto right = flip ? x : (x + 1) % 4;
          level[z * 4 + left] = 10.f + meters_value (a);
          level[((z + 1) % 4) * 4 + right] = 10.f + meters_value (b);
          level[z * 4 + right] = 10.f - meters_value (c);
          level[((z + 1) % 4) * 4 + left] = 10.f - meters_value (d);
          return extract_waterline (terrain,
                                    elevation_map (4, 4, level),
                                    uniform_membership (16, no_water_body),
                                    0.f * surface_elevation[u::m])
            .contours.size ();
        };
        const meters_t m = 1.f * u::m;
        MOPPE_CHECK (loops ({ 3.f * m, .2f * m, m, m }) == 2);
        MOPPE_CHECK (loops ({ m, m, 3.f * m, .2f * m }) == 1);
        MOPPE_CHECK (loops ({ m, m, m, m }) == 2);
      }
}

MOPPE_TEST (waterline_closes_a_loop_around_a_pond) {
  // A pond in a pit: ground dips to -2 at the center of a flat plain,
  // holding water at level -1.  The level crosses the pit's walls
  // halfway along each edge, so the contour is a closed diamond
  // through the four midpoints.
  std::vector<float> ground (25, 0.0f);
  ground[2 * 5 + 2] = -2.0f;
  std::vector<float> level = ground;
  level[2 * 5 + 2] = -1.0f;
  const ElevationMap terrain =
    make_elevation_map (TerrainDomain (5, 5), ground);
  std::vector<WaterBodyId> body_at_cell (25, no_water_body);
  body_at_cell[2 * 5 + 2] = WaterBodyId { 7 };
  const WaterBodyMembership membership (std::move (body_at_cell),
                                        WaterBodyDomain (8));
  const Waterline waterline =
    extract_waterline (terrain,
                       elevation_map (5, 5, level),
                       membership,
                       0.0f * surface_elevation[u::m]);

  MOPPE_CHECK (waterline.contours.size () == 1);
  const WaterlineContour& contour = waterline.contours.front ();
  MOPPE_CHECK (contour.closed);
  MOPPE_CHECK (contour.body == 7u);
  MOPPE_CHECK (contour.size () == 4);
  // All four points half a cell from the wet node.
  for (std::size_t i = 0; i < contour.size (); ++i) {
    const float dx = meters_value (x_of (contour.points[i])) - 2.0f;
    const float dy = meters_value (z_of (contour.points[i])) - 2.0f;
    MOPPE_CHECK_NEAR (std::abs (dx) + std::abs (dy), 0.5f, 1e-6f);
  }
}

MOPPE_TEST (waterline_wraps_around_the_torus) {
  // A wet column on a torus: two shorelines, each a loop closing
  // around the wrap.
  const std::size_t unique = 4;
  std::vector<float> ground (unique * unique, 0.0f);
  for (std::size_t y = 0; y < unique; ++y)
    ground[y * unique] = -2.0f;
  std::vector<float> level (unique * unique, 0.0f);
  for (std::size_t y = 0; y < unique; ++y)
    level[y * unique] = -1.0f;
  const ElevationMap terrain =
    make_elevation_map (TerrainDomain (unique, unique), ground);
  const Waterline waterline =
    extract_waterline (terrain,
                       elevation_map (unique, unique, level),
                       uniform_membership (unique * unique, WaterBodyId { 0 }),
                       0.0f * surface_elevation[u::m]);

  MOPPE_CHECK (waterline.contours.size () == 2);
  for (const WaterlineContour& contour : waterline.contours) {
    MOPPE_CHECK (contour.closed);
    MOPPE_CHECK (contour.size () == 4);
    // Each loop is a straight line of constant x.
    for (std::size_t i = 1; i < contour.size (); ++i)
      MOPPE_CHECK_NEAR (meters_value (x_of (contour.points[i])),
                        meters_value (x_of (contour.points[0])),
                        1e-6f);
  }
}

MOPPE_TEST (waterline_proximity_measures_the_band_exactly) {
  // The straight shoreline at x = 0.5 m (see the crossing test): node
  // distances are |x_world - 0.5|, clamped to the band.
  const std::array ground { 0.f, 4.f, 8.f, 0.f, 4.f, 8.f, 0.f, 4.f, 8.f };
  const ElevationMap terrain = make_elevation_map (
    TerrainDomain (3, 3, 2.0f * mp_units::si::metre), ground);
  const ElevationMap surface =
    elevation_map (3, 3, { 1.f, 4.f, 8.f, 1.f, 4.f, 8.f, 1.f, 4.f, 8.f });
  const WaterBodyMembership membership =
    uniform_membership (9, WaterBodyId { 0 });
  const Waterline waterline = extract_waterline (
    terrain, surface, membership, 0.0f * surface_elevation[u::m]);
  const WaterlineProximity proximity =
    waterline_proximity (waterline, 2.5f * u::m);
  const auto& distance = spatial::get<waterline_distance> (proximity);
  const auto at = [&] (std::size_t x, std::size_t y) {
    return distance[proximity.domain ().offset ({ x, y })].numerical_value_in (
      u::m);
  };

  // Nodes measure to the nearer of the two shorelines (x = 0.5 and,
  // across the wrap, x = 5.75).
  MOPPE_CHECK_NEAR (at (0, 1), 0.25f, 1e-5f);
  MOPPE_CHECK_NEAR (at (1, 1), 1.5f, 1e-5f);
  MOPPE_CHECK_NEAR (at (2, 1), 1.75f, 1e-5f);
}

MOPPE_TEST (waterline_extraction_is_deterministic) {
  std::vector<float> ground (49, 0.0f);
  std::vector<float> level (49);
  for (std::size_t y = 0; y < 7; ++y)
    for (std::size_t x = 0; x < 7; ++x)
      level[y * 7 + x] = 0.5f * std::sin (0.9f * static_cast<float> (x)) +
                         0.4f * std::cos (1.3f * static_cast<float> (y)) - 0.2f;
  const ElevationMap terrain =
    make_elevation_map (TerrainDomain (7, 7), ground);
  const WaterBodyMembership membership =
    uniform_membership (49, WaterBodyId { 1 });
  const Waterline first =
    extract_waterline (terrain, elevation_map (7, 7, level), membership);
  const Waterline second =
    extract_waterline (terrain, elevation_map (7, 7, level), membership);

  MOPPE_CHECK (first.contours.size () == second.contours.size ());
  MOPPE_CHECK (!first.contours.empty ());
  for (std::size_t i = 0; i < first.contours.size (); ++i) {
    MOPPE_CHECK (first.contours[i].points == second.contours[i].points);
    MOPPE_CHECK (first.contours[i].closed == second.contours[i].closed);
  }
}
