#ifndef MOPPE_TERRAIN_BILINEAR_GROUND_HH
#define MOPPE_TERRAIN_BILINEAR_GROUND_HH

#include <moppe/gfx/signal.hh>
#include <moppe/terrain/domain.hh>
#include <moppe/terrain/torus.hh>

#include <array>
#include <cmath>
#include <span>

namespace moppe::terrain {
  // A borrowed full-resolution field. Interpolate heights, but read masks
  // and water depths at the nearest lattice point.
  struct BilinearGround {
    const TerrainDomain& domain;
    std::span<const SurfaceElevation> elevations;
    int width;
    int height;
    meters_t spacing_x;
    meters_t spacing_z;

    BilinearGround (const TerrainDomain& grid,
                    std::span<const SurfaceElevation> values)
        : domain (grid), elevations (values),
          width (static_cast<int> (grid.width ())),
          height (static_cast<int> (grid.height ())),
          spacing_x (grid.spacing_x ()), spacing_z (grid.spacing_z ()) {}

    std::size_t cell (int x, int z) const {
      return static_cast<std::size_t> (wrap_index (z, height)) * width +
             static_cast<std::size_t> (wrap_index (x, width));
    }

    // A lane's length in lattice steps, the boundary into cells.
    magnitude_t steps_x (meters_t x) const {
      return x / spacing_x;
    }

    magnitude_t steps_z (meters_t z) const {
      return z / spacing_z;
    }

    // Bilinear, as the renderer and physics read it.
    SurfaceElevation at (plan_position_t point) const {
      return at_steps (steps_x (x_of (point)), steps_z (z_of (point)));
    }

    SurfaceElevation at_steps (magnitude_t gx, magnitude_t gz) const {
      const magnitude_t fx = mp_units::floor<one> (gx);
      const magnitude_t fz = mp_units::floor<one> (gz);
      const int x = static_cast<int> (scalar_value (fx));
      const int z = static_cast<int> (scalar_value (fz));
      const blend_weight_t tx = quantity_cast<blend_weight> (gx - fx);
      const blend_weight_t tz = quantity_cast<blend_weight> (gz - fz);
      const int x0 = (x >= 0 && x < width) ? x : wrap_index (x, width);
      const int x1 = x0 + 1 < width ? x0 + 1 : 0;
      const int z0 = (z >= 0 && z < height) ? z : wrap_index (z, height);
      const int z1 = z0 + 1 < height ? z0 + 1 : 0;
      const std::size_t row0 = static_cast<std::size_t> (z0) * width;
      const std::size_t row1 = static_cast<std::size_t> (z1) * width;
      return lerp (lerp (elevations[row0 + x0], elevations[row0 + x1], tx),
                   lerp (elevations[row1 + x0], elevations[row1 + x1], tx),
                   tz);
    }

    // The lattice point nearest a point, column then row.
    std::array<int, 2> nearest (plan_position_t point) const {
      return {
        static_cast<int> (std::lround (scalar_value (steps_x (x_of (point))))),
        static_cast<int> (std::lround (scalar_value (steps_z (z_of (point)))))
      };
    }

    std::size_t nearest_cell (plan_position_t point) const {
      const auto [x, z] = nearest (point);
      return cell (x, z);
    }
  };
}

#endif
