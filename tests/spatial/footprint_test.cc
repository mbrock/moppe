#include <moppe/shared/site_frame.hh>
#include <moppe/spatial/footprint.hh>
#include <moppe/spatial/geometry.hh>
#include <tests/test.hh>

using namespace moppe;

MOPPE_TEST (spatial_headings_and_vertical_axes_have_stable_normals) {
  const auto east = unit_direction (Vec3 (1, 0, 0));
  const auto up = unit_direction (Vec3 (0, 1, 0));
  const auto south = unit_direction (Vec3 (0, 0, 1));
  MOPPE_CHECK (spatial::level_dir (up) == south);
  MOPPE_CHECK (spatial::level_dir (-up, east) == east);
  MOPPE_CHECK (spatial::level_dir (along (up, 8.f * u::m)) == south);
  MOPPE_CHECK (spatial::left_of (south) == east);
  MOPPE_CHECK (spatial::left_of (east) == -south);
  for (const direction_t way : { east, south, -east, -south }) {
    const plan_direction_t forward =
      plan_unit_direction (plan (direction_value (way)));
    const auto left = spatial::left_of (forward);
    MOPPE_CHECK (plan_value (left) ==
                 plan (direction_value (spatial::left_of (way))));
    MOPPE_CHECK (spatial::right_of (left) == forward);
    MOPPE_CHECK (spatial::right_of (forward) == -left);
  }
  MOPPE_CHECK (spatial::bearing ({}) == -south);
  for (const auto& axis :
       { east, up, direction_of (displacement (Vec3 (2, 5, -2))) }) {
    const auto [a, b] = spatial::cross_section (axis);
    MOPPE_CHECK_NEAR (length (direction_value (a)), 1.f, .00001f);
    MOPPE_CHECK_NEAR (length (direction_value (b)), 1.f, .00001f);
    MOPPE_CHECK (length (cross (direction_value (a), direction_value (b)) -
                         direction_value (axis)) < .00001f);
  }
}

MOPPE_TEST (spatial_ground_frame_agrees_with_a_place_on_a_wrapping_map) {
  const auto frame =
    spatial::PlanFrame::rotated (plan_position (99, 2), -37.f * u::deg);
  const auto site = game::SiteFrame::at_height (frame, 4.f * u::m);
  const auto p = displacement (3.f * u::m, 1.f * u::m, 5.f * u::m);
  const auto world = site.world (p);
  MOPPE_CHECK (frame.world (x_of (p), z_of (p)) == plan (world));
  MOPPE_CHECK (y_of (world) == 5.f * u::m);
  MOPPE_CHECK (length (site.ground ().local (plan (world)) - plan (p)) <
               .0001f * u::m);
  const auto period = plan_extent (100.f * u::m, 100.f * u::m);
  const auto near = at_height (
    plan (world) - plan_displacement (100.f * u::m, {}), y_of (world));
  MOPPE_CHECK ((site.local (near, period) - p).magnitude () < .0001f * u::m);
  MOPPE_CHECK ((site.local (world, {}) - p).magnitude () < .0001f * u::m);
}

MOPPE_TEST (spatial_footprints_share_edges_and_reject_rotated_overlaps) {
  using u::m;
  const auto frame = spatial::PlanFrame::rotated (plan_position (0, 0), {});
  const spatial::Footprint a { frame, 4.f * m, 2.f * m };
  auto b = a;
  b.frame.at = plan_position (4, 0);
  MOPPE_CHECK (!a.overlaps (b) && !b.overlaps (a));
  b.frame = spatial::PlanFrame::rotated (b.frame.at, 28.f * u::deg);
  MOPPE_CHECK (a.overlaps (b) && b.overlaps (a));
  MOPPE_CHECK (a.crosses (plan_position (-3, -1), plan_position (3, 1)));
  MOPPE_CHECK (!a.crosses (plan_position (-3, -1), plan_position (3, -1)));
  MOPPE_CHECK (a.distance_squared (plan_position (5, 5)) == 25.f * u::m2);
  MOPPE_CHECK (a.distance_squared (a.frame.at) == square_meters_t {});
  auto bigger = b.expanded (.5f * m);
  for (auto v : b.corners ())
    MOPPE_CHECK (bigger.contains (v));
}
