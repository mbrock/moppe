#include <moppe/terrain/dual_contour.hh>

#include <tests/test.hh>

#include <algorithm>
#include <cmath>
#include <set>

using namespace moppe;
using namespace moppe::terrain;

MOPPE_TEST (dual_contour_preserves_box_corners_and_outward_winding) {
  // Only the central lattice point is inside. Averaging crossings would
  // shrink the box to a third of its size along every axis.
  const auto box = [] (displacement_t p) {
    const auto& v = displacement_value (p);
    return std::max ({ std::abs (v[0]) - 0.27f,
                       std::abs (v[1]) - 0.64f,
                       std::abs (v[2]) - 0.83f }) *
           one_meter;
  };
  const auto mesh =
    dual_contour (displacement (-one_meter, -one_meter, -one_meter),
                  { 2, 2, 2 },
                  one_meter,
                  box);
  MOPPE_CHECK (mesh.vertices.size () == 8);
  MOPPE_CHECK (mesh.indices.size () == 36);
  std::set<int> corners;
  for (displacement_t p : mesh.vertices) {
    const auto& v = displacement_value (p);
    MOPPE_CHECK_NEAR (std::abs (v[0]), 0.27f, 0.0001f);
    MOPPE_CHECK_NEAR (std::abs (v[1]), 0.64f, 0.0001f);
    MOPPE_CHECK_NEAR (std::abs (v[2]), 0.83f, 0.0001f);
    corners.insert ((v[0] > 0) + 2 * (v[1] > 0) + 4 * (v[2] > 0));
  }
  MOPPE_CHECK (corners.size () == 8);
  auto vertex = [&] (int i) {
    return displacement_value (mesh.vertices.at (mesh.indices[i]));
  };
  for (int i = 0; i < 36; i += 3) {
    const auto a = vertex (i), b = vertex (i + 1), c = vertex (i + 2);
    MOPPE_CHECK (dot (cross (b - a, c - a), a) > 0);
  }
}

MOPPE_TEST (dual_contour_grid_aligned_plane_has_open_borders) {
  const meters_t step = 0.25f * one_meter;
  const displacement_t lower = displacement (step, -step, 3 * step);
  const auto mesh = dual_contour (
    lower, { 3, 2, 5 }, step, [] (displacement_t p) { return y_of (p); });
  MOPPE_CHECK (mesh.vertices.size () == 15);
  MOPPE_CHECK (mesh.indices.size () == 2 * 4 * 6);
  for (displacement_t p : mesh.vertices) {
    MOPPE_CHECK_NEAR (meters_value (y_of (p)), 0, 1e-6f);
    MOPPE_CHECK (x_of (p) > step && x_of (p) < 4 * step);
    MOPPE_CHECK (z_of (p) > 3 * step && z_of (p) < 8 * step);
  }
}

MOPPE_TEST (dual_contour_intersects_oblique_planes_on_a_crease) {
  const auto wedge = [] (displacement_t p) {
    const meters_t x = x_of (p), y = y_of (p);
    return std::max (x + y - 0.7f * one_meter, x - 2 * y + 0.2f * one_meter);
  };
  const auto mesh = dual_contour (
    displacement (Vec3 (0, -0.5f, 0)), { 1, 1, 1 }, one_meter, wedge);
  MOPPE_CHECK (mesh.vertices.size () == 1);
  const displacement_t p = mesh.vertices.front ();
  MOPPE_CHECK_NEAR (meters_value (x_of (p)), 0.4f, 0.0001f);
  MOPPE_CHECK_NEAR (meters_value (y_of (p)), 0.3f, 0.0001f);
  MOPPE_CHECK_NEAR (meters_value (z_of (p)), 0.5f, 0.0001f);
}
