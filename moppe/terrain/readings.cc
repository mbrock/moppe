#include <moppe/terrain/readings.hh>

#include <algorithm>
#include <vector>

namespace moppe::terrain {
  ElevationRange detail::measure_elevation_range (
    const TerrainDomain& domain, std::span<const SurfaceElevation> elevations) {
    SurfaceElevation minimum = elevation_point_at (domain, elevations, 0, 0);
    SurfaceElevation maximum = minimum;
    for (std::size_t row = 0; row < domain.height (); ++row)
      for (std::size_t column = 0; column < domain.width (); ++column) {
        const SurfaceElevation value =
          elevation_point_at (domain, elevations, column, row);
        minimum = std::min (minimum, value);
        maximum = std::max (maximum, value);
      }
    return { minimum, maximum };
  }

  meters_t
  detail::measure_climatic_relief (const TerrainDomain& domain,
                                   std::span<const SurfaceElevation> elevations,
                                   SurfaceElevation sea_level) {
    const std::size_t width = domain.width ();
    const std::size_t height = domain.height ();
    const std::size_t step_x = std::max<std::size_t> (1, width / 256);
    const std::size_t step_z = std::max<std::size_t> (1, height / 256);
    std::vector<meters_t> above;
    above.reserve (((width + step_x - 1) / step_x) *
                   ((height + step_z - 1) / step_z));
    meters_t maximum = 0.0f * u::m;
    for (std::size_t row = 0; row < height; row += step_z)
      for (std::size_t column = 0; column < width; column += step_x) {
        const SurfaceElevation value =
          elevation_point_at (domain, elevations, column, row);
        if (value > sea_level) {
          const meters_t rise = quantity_cast<isq::length> (value - sea_level);
          above.push_back (rise);
          maximum = std::max (maximum, rise);
        }
      }
    if (above.empty ())
      return 1.0f * u::m;
    // Use the 93rd percentile of above-sea land scaled to massif relief so even
    // a broad alpine range covering 3-6% of a compact 10 km map keeps the tree
    // line and snowline anchored below the kalfjäll snowfield plateau.
    const std::size_t p93_index = (above.size () - 1) * 930 / 1000;
    std::nth_element (above.begin (), above.begin () + p93_index, above.end ());
    const meters_t broad_relief = above[p93_index] / 0.68f;
    // On macro worlds where a 1,000+ m tectonic massif occupies only a few
    // percent of the map, the 93rd percentile falls in the lowland foothills.
    // Anchor to the 99th-percentile mountain flank when it stands higher while
    // keeping narrow summit horn spires above the climatic ceiling.
    const std::size_t p99_index = (above.size () - 1) * 990 / 1000;
    if (p99_index > p93_index)
      std::nth_element (above.begin () + p93_index + 1,
                        above.begin () + p99_index,
                        above.end ());
    const meters_t massif_relief = 0.95f * above[p99_index];
    const meters_t quantile_relief = std::max (broad_relief, massif_relief);
    return std::max (1.0f * u::m, std::min (maximum, quantile_relief));
  }
}
