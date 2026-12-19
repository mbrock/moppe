#ifndef MOPPE_TESTS_GAME_ROAD_FIXTURE_HH
#define MOPPE_TESTS_GAME_ROAD_FIXTURE_HH

#include <moppe/game/world_ground.hh>
#include <moppe/map/surface.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/terrain/world_recipe.hh>

#include <algorithm>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

// A completed world with test-defined terrain, water and roads.
namespace moppe::test {
  struct RoadFixture {
    game::WorldParams params;
    game::GeneratedWorld generated;
    mov::TrunkField trunks;
    meters_t relief = 200.0f * u::m;

    RoadFixture (const std::function<meters_t (float, float)>& height,
                 meters_t map_span,
                 int resolution,
                 meters_t water_level,
                 meters_t land_relief,
                 terrain::RoadNetwork roads = {},
                 std::vector<plan_position_t> circuit = {})
        : params (make_params (map_span, resolution, water_level)),
          generated (make_world (params,
                                 height,
                                 water_level,
                                 std::move (roads),
                                 std::move (circuit))),
          relief (land_relief) {}

    game::WorldGround ground () const {
      return {
        .world = params,
        .generated = generated,
        .trunks = trunks,
        .land_relief = relief,
      };
    }

    // A session borrows its world, but the game takes ownership. Construct
    // the nonmovable GeneratedWorld at its permanent address in this case.
    static std::unique_ptr<game::GeneratedWorld>
    level_world (meters_t height,
                 meters_t span,
                 int resolution,
                 terrain::RoadNetwork roads) {
      const auto p = make_params (span, resolution, height - 12.f * u::m);
      return std::unique_ptr<game::GeneratedWorld> { new game::GeneratedWorld (
        make_world (
          p,
          [height] (float, float) { return height; },
          p.water_level,
          std::move (roads))) };
    }

  private:
    static game::WorldParams
    make_params (meters_t span, int resolution, meters_t water_level) {
      game::WorldParams p;
      p.resolution = resolution;
      p.map_size = spatial_extent_in_metres (
        Vec3 (meters_value (span), meters_value (span), meters_value (span)));
      p.water_level = water_level;
      return p;
    }

    static game::GeneratedWorld
    make_world (const game::WorldParams& p,
                const std::function<meters_t (float, float)>& height,
                meters_t water_level,
                terrain::RoadNetwork roads,
                std::vector<plan_position_t> circuit = {}) {
      const terrain::WorldRecipe recipe =
        terrain::make_world_recipe (p.map_size,
                                    p.resolution,
                                    terrain::Seed { 91u },
                                    p.water_level,
                                    terrain::TerrainGenerationProfile::Smoke);
      const terrain::TerrainDomain domain (
        p.resolution, p.resolution, p.map_size);
      map::SurfaceGeometry surface (domain);
      auto& elev = spatial::get<terrain::surface_elevation> (surface);
      for (int row = 0; row < domain.height (); ++row)
        for (int col = 0; col < domain.width (); ++col) {
          const float x =
            static_cast<float> (col) * meters_value (domain.spacing_x ());
          const float z =
            static_cast<float> (row) * meters_value (domain.spacing_z ());
          elev[static_cast<std::size_t> (row * domain.width () + col)] =
            terrain::surface_elevation_point (height (x, z));
        }
      map::rebuild_geometry (surface);
      terrain::WaterSheets water (domain);
      std::ranges::fill (spatial::get<terrain::surface_elevation> (water),
                         terrain::surface_elevation_point (water_level));
      map::SurfaceReadings readings (domain);
      terrain::TrailNetwork trails { .domain = domain,
                                     .use = terrain::TrailUseMap (domain) };
      trails.alignment.points = std::move (circuit);
      game::Hydrology hydro {
        terrain::FloodField { .surface = terrain::FloodSurface (domain) },
        terrain::LakeCensus {},
        terrain::DrainageGraph { .readings =
                                   terrain::DrainageReadings (domain) },
        terrain::RiverNetwork {}
      };
      return game::GeneratedWorld (p,
                                   recipe,
                                   std::move (surface),
                                   std::move (hydro),
                                   std::move (water),
                                   std::move (trails),
                                   std::move (readings),
                                   std::move (roads),
                                   game::ForestPlan {});
    }
  };
}

#endif
