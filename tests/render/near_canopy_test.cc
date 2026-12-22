#include <moppe/renderer/world/near_canopy.hh>

#include <tests/test.hh>

#include <array>
#include <cmath>
#include <numeric>

namespace moppe::nhal::world {
  namespace {
    constexpr meters_t lap = 4096.0f * u::m;

    plan_extent_t period () {
      return plan_extent (lap, lap);
    }

    render::ForestInstance spruce (plan_position_t root, std::uint32_t id) {
      render::ForestInstance tree;
      tree.root = position (
        Vec3 (meters_value (x_of (root)), 0.0f, meters_value (z_of (root))));
      tree.height = 20.0f * u::m;
      tree.crown_radius = 3.0f * u::m;
      tree.id = id;
      tree.species = render::ForestSpecies::Conifer;
      return tree;
    }

    // All the foliage over one place in the world, or -1 off the field.
    int leaves (const NearCanopy& canopy, plan_position_t place) {
      const auto cell = [] (meters_t off) {
        const float laps = (off / lap).numerical_value_in (one);
        const meters_t within = off - std::floor (laps) * lap;
        return int ((within / NearCanopy::cell).numerical_value_in (one));
      };
      const int cx = cell (x_of (place) - x_of (canopy.corner ()));
      const int cz = cell (z_of (place) - z_of (canopy.corner ()));
      if (cx >= NearCanopy::side || cz >= NearCanopy::side)
        return -1;
      const auto& at =
        canopy.cells ()[std::size_t (cz) * NearCanopy::side + cx];
      return std::accumulate (at.begin (), at.end (), 0);
    }

    bool follow (NearCanopy& canopy, plan_position_t eye) {
      return canopy.follow (
        position (
          Vec3 (meters_value (x_of (eye)), 2.0f, meters_value (z_of (eye)))),
        period ());
    }

    plan_position_t at (meters_t x, meters_t z) {
      return plan_position (x, z);
    }

    const plan_position_t glade = at (1001.0f * u::m, 1001.0f * u::m);
    const plan_position_t camp = at (1000.0f * u::m, 1000.0f * u::m);
  }

  MOPPE_TEST (near_canopy_keeps_a_crown_in_place_as_the_eye_moves) {
    NearCanopy canopy;
    canopy.plant (1, std::array { spruce (glade, 7) });
    MOPPE_CHECK (follow (canopy, camp));
    const int shade = leaves (canopy, glade);
    MOPPE_CHECK (shade > 0);
    MOPPE_CHECK (leaves (canopy, at (1021.0f * u::m, 1001.0f * u::m)) == 0);
    // Standing about draws nothing. A walk moves the window only.
    MOPPE_CHECK (!follow (canopy, glade));
    MOPPE_CHECK (follow (canopy, at (1100.0f * u::m, 940.0f * u::m)));
    MOPPE_CHECK (leaves (canopy, glade) == shade);
  }

  MOPPE_TEST (near_canopy_crosses_the_seam_of_the_world) {
    const plan_position_t edge = at (lap - 5.0f * u::m, 9.0f * u::m);
    NearCanopy canopy;
    canopy.plant (1, std::array { spruce (edge, 7) });
    follow (canopy, at (3.0f * u::m, 3.0f * u::m));
    MOPPE_CHECK (leaves (canopy, edge) > 0);
    follow (canopy, at (lap - 3.0f * u::m, 3.0f * u::m));
    MOPPE_CHECK (leaves (canopy, edge) > 0);
  }

  MOPPE_TEST (near_canopy_opens_where_a_tree_is_felled) {
    NearCanopy canopy;
    canopy.plant (1, std::array { spruce (glade, 7) });
    follow (canopy, camp);
    canopy.fell (7);
    MOPPE_CHECK (follow (canopy, camp));
    MOPPE_CHECK (leaves (canopy, glade) == 0);
  }
}
