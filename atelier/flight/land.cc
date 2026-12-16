#include <atelier/flight/tiles.hh>

#include <moppe/game/land.hh>
#include <moppe/terrain/domain_storage.hh>

#include <moppe/terrain/elevation_hash.hh>

#include <bit>
#include <memory>
#include <stdexcept>
#include <utility>

namespace moppe::flight {
  std::uint64_t world_id (std::uint64_t heights,
                          const terrain::TerrainDomain& domain) {
    // Identical elevation arrays can span different distances.
    auto hash = heights;
    for (auto part :
         { static_cast<std::uint32_t> (domain.width ()),
           static_cast<std::uint32_t> (domain.height ()),
           std::bit_cast<std::uint32_t> (meters_value (domain.spacing_x ())),
           std::bit_cast<std::uint32_t> (meters_value (domain.spacing_z ())) })
      hash = (hash ^ part) * 1099511628211ULL;
    return hash;
  }

  terrain::ElevationField load_land (const std::filesystem::path& path,
                                     std::uint64_t* world) {
    // Decode just the height column. Reuse Moppe's Arrow validation, fixed
    // point grids and toroidal interpolation without running world setup.
    auto data = spatial::read_bundle_file<game::Land> (path, 1);
    if (!data)
      throw std::runtime_error ("Unable to read Moppe land " + path.string ());
    auto land = std::make_shared<const game::Land> (std::move (*data));
    if (world)
      *world = world_id (terrain::elevation_hash (terrain::elevations (*land)),
                         land->domain ());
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
