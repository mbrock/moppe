#pragma once

#include <moppe/environment.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/map/surface.hh>
#include <moppe/terrain/torus.hh>
#include <moppe/terrain/watercourse.hh>

#include <string_view>

namespace moppe::terrain {
  // A study on the large map. Keep the districts in metres so the same
  // land can be scouted at lower resolution.
  inline bool biome_study (const terrain::TerrainDomain& domain) {
    const auto* flag = environment ("MOPPE_BIOMES");
    return flag && std::string_view (flag) == "1" &&
           domain.period_x () == 80000.f * u::m &&
           domain.period_z () == 80000.f * u::m;
  }

  struct Provinces {
    proportion_t chalk, desert;
  };

  inline Provinces climate (const TerrainDomain& domain, std::size_t i) {
    const auto site = domain.index (i);
    const auto x = float (site.column) * domain.spacing_x ();
    const auto z = float (site.row) * domain.spacing_z ();
    const auto district =
      [&] (meters_t east, meters_t south, meters_t width, meters_t depth) {
        const auto dx =
          terrain::minimum_image_delta (x - east, domain.period_x ());
        const auto dz =
          terrain::minimum_image_delta (z - south, domain.period_z ());
        const auto r =
          length (plan_displacement (dx + .28f * dz, dz * (width / depth)));
        return band (width, .58f * width, r);
      };
    return {
      district (19000.f * u::m, 8000.f * u::m, 5300.f * u::m, 10000.f * u::m),
      district (63500.f * u::m, 37000.f * u::m, 9500.f * u::m, 11500.f * u::m)
    };
  }

  // At the finished shore, reserve the strand and the gallery of trees
  // along each channel. The sign comes from the actual painted sheet.
  inline Provinces provinces (const map::SurfaceReadings& readings,
                              const map::SurfaceGeometry& ground,
                              const WaterSheets& water,
                              std::size_t i) {
    const auto reach = spatial::get<waterline_distance> (readings)[i];
    const bool wet = spatial::get<surface_elevation> (water)[i] >
                     spatial::get<surface_elevation> (ground)[i];
    const meters_t inland (wet ? -reach : reach);
    auto [chalk, desert] = climate (readings.domain (), i);
    return { portion (chalk, band (120.f * u::m, 55.f * u::m, inland)),
             portion (desert, band (12.f * u::m, 100.f * u::m, inland)) };
  }
}
