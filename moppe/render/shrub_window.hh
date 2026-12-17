#pragma once

#include <moppe/gfx/math.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::render {
  // A square torus of immutable planting decisions. Whole cells, including
  // empty ones, follow the *world*. On a diagonal step update each new
  // corner only once. The strips may wrap in storage, never in world space.
  class ShrubWindow {
  public:
    static constexpr int side = 1024;
    static constexpr int step = 8;
    static constexpr auto pitch = .65f * u::m;
    // Leave room for snapping the centre as well as a rounded draw window.
    static constexpr auto reach = (side / 2 - step - 2) * pitch;

    struct Strip {
      int x, z, width, height;

      int cells () const {
        return width * height;
      }
    };
    using Update = std::array<Strip, 2>;

    Update move (position_t eye, scale_factor_t density) {
      const auto first = [] (meters_t centre) {
        return step * int (std::floor (
                        (centre / (step * pitch)).numerical_value_in (one))) -
               side / 2;
      };
      const int x = first (x_of (eye)), z = first (z_of (eye));
      const int dx = x - m_x, dz = z - m_z;
      const bool all = !m_valid || density != m_density ||
                       std::abs (dx) >= side || std::abs (dz) >= side;
      m_x = x;
      m_z = z;
      m_density = density;
      m_valid = true;
      if (all)
        return { Strip { x, z, side, side }, Strip {} };
      return { Strip { x + (dx > 0 ? side - dx : 0), z, std::abs (dx), side },
               Strip { x + std::max (-dx, 0),
                       z + (dz > 0 ? side - dz : 0),
                       side - std::abs (dx),
                       std::abs (dz) } };
    }

    void invalidate () {
      m_valid = false;
    }

  private:
    int m_x = 0, m_z = 0;
    scale_factor_t m_density {};
    bool m_valid = false;
  };
}
