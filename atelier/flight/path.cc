#include <atelier/flight/trail.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

namespace moppe::flight {
  namespace {
    // The full page is owned by a streaming job or the GPU. Keep a tiny
    // independent window of the same lattice for the simulation thread.
    struct FootGrid {
      struct Node {
        int x = 0, z = 0;
        meters_t h {};
        bool valid = false;
      };

      terrain::ElevationField field;
      static constexpr int width = 8;
      std::array<Node, width * width> nodes {};
      const meters_t step = Tile { 0, 0, 0 }.spacing ();

      meters_t at (int x, int z) {
        auto& n = nodes[(z & (width - 1)) * width + (x & (width - 1))];
        if (!n.valid || n.x != x || n.z != z) {
          const auto h = field (plan_position (x * step, z * step));
          n = { x, z, terrain::surface_elevation_value (h) * u::m, true };
        }
        return n.h;
      }

      mov::GroundContact sample (plan_position_t p) {
        const auto x = scalar_value (x_of (p) / step);
        const auto z = scalar_value (z_of (p) / step);
        const int i = static_cast<int> (std::floor (x));
        const int j = static_cast<int> (std::floor (z));
        const auto east = (x - i) * one, south = (z - j) * one;
        const auto a = at (i, j), d = at (i + 1, j + 1);
        // Same NW-SE split as grid_indices, including negative cells.
        const auto dx = east > south ? at (i + 1, j) - a : d - at (i, j + 1);
        const auto dz = d - a - dx;
        const auto normal = direction_of (displacement (-dx, step, -dz));
        return { a + dx * scalar_value (east) + dz * scalar_value (south),
                 normal };
      }
    };
  }

  mov::WalkingGround walking_ground (terrain::ElevationField field) {
    auto grid = std::make_shared<FootGrid> (std::move (field));
    return { [grid] (plan_position_t p) { return grid->sample (p).height; },
             [grid] (plan_position_t p) { return grid->sample (p); } };
  }

  plan_position_t landfall (const mov::WalkingGround& ground,
                            const View& view) {
    const auto here = plan (view.eye);
    const auto yaw = view.yaw.numerical_value_in (u::rad);
    const auto direction =
      plan_unit_direction (Vec2 (std::sin (yaw), std::cos (yaw)));
    auto best = here;
    auto cost = std::numeric_limits<float>::max () * u::m;
    // Land under the eye when the ground is suitable. Over a lake or
    // cliff, look for a nearby bank with room for a running start.
    for (int ring = 0; ring < 14; ++ring) {
      const auto radius = (ring ? 1 << (ring + 1) : 0) * u::m;
      if (radius >= cost)
        break;
      for (int i = 0; i < (ring ? 28 : 1); ++i) {
        const auto angle = i * (2 * PI / 28.f);
        const auto p = here + plan_displacement (radius * std::cos (angle),
                                                 radius * std::sin (angle));
        const auto contact = ground.contact (p);
        const auto slope = direction_value (contact.normal)[1];
        if (slope < .80f || contact.height < view.sea + 1.5f * u::m)
          continue;
        auto penalty = radius + (1.f - slope) * 140.f * u::m;
        for (int j = 1; j <= 4; ++j) {
          const auto q = p + along (direction, j * 4.f * u::m);
          const auto delta = ground.height (q) - contact.height;
          if (contact.height + delta <= view.sea)
            penalty += 300.f * u::m;
          penalty += abs (delta) + std::max (meters_t {}, delta) * 4;
        }
        if (penalty < cost) {
          best = p;
          cost = penalty;
        }
      }
    }
    return best;
  }
}
