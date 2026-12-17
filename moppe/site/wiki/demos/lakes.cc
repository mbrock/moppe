#include <moppe/site/wiki/simulation.hh>
#include <moppe/terrain/flood.hh>

namespace moppe::site {
  void lakes (const Lanes& controls, Trace& samples) {
    // Repeat the section across the periodic map so neither pass can
    // be bypassed by walking around the end of the ridge.
    const std::array row { -2.f, -1.f, 0.f,         controls[0], 2.f,
                           1.f,  0.f,  controls[1], 0.f,         1.f,
                           3.f,  5.f,  2.f,         0.f,         -2.f };
    std::vector<float> heights;
    for (int i = 0; i < 3; ++i)
      heights.insert (heights.end (), row.begin (), row.end ());
    const auto land = terrain::make_elevation_map (
      terrain::TerrainDomain (row.size (), 3), heights);
    const auto flood = terrain::analyze_standing_water (
      land, terrain::surface_elevation_point (0.0f * u::m));
    for (std::size_t i = 0; i < row.size (); ++i)
      samples.push_back ({ row[i], flood.water_level_m (i) });
  }
}
