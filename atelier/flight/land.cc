#include <atelier/flight/tiles.hh>

#include <moppe/game/land.hh>
#include <moppe/terrain/domain_storage.hh>

#include <memory>
#include <stdexcept>
#include <utility>

namespace moppe::flight {
  terrain::ElevationField load_land (const std::filesystem::path& path) {
    // Decode just the height column. Reuse Moppe's Arrow validation, fixed
    // point grids and toroidal interpolation without running world setup.
    auto data = spatial::read_bundle_file<game::Land> (path, 1);
    if (!data)
      throw std::runtime_error ("Unable to read Moppe land " + path.string ());
    auto land = std::make_shared<const game::Land> (std::move (*data));
    return [land] (plan_position_t where) {
      const auto& domain = land->domain ();
      const auto heights = terrain::elevations (*land);
      return spatial::sample_field (
        domain, at_height (where, 0.0f * u::m), [&] (terrain::TerrainIndex i) {
          return heights[domain.offset (i)];
        });
    };
  }
}
