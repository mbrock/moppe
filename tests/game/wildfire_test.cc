#include <tests/test.hh>

#include <moppe/game/fire_truck_render.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/generated_world.hh>
#include <moppe/game/water_cannon.hh>
#include <moppe/game/wildfire.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/terrain/world_recipe.hh>

#include <cmath>
#include <vector>

namespace {
  using namespace moppe;
  using namespace moppe::game;

  struct DryForestFixture {
    WorldParams params;
    GeneratedWorld generated;
    mov::TrunkField trunks;

    DryForestFixture ()
        : params (make_params ()), generated (make_world (params)) {
      std::vector<mov::Trunk> trees;
      // Plant a dry spruce grove 24-36 m ahead of origin along +Z.
      for (int row = 0; row < 3; ++row)
        for (int col = -1; col <= 1; ++col) {
          const float x = 100.0f + col * 5.0f;
          const float z = 124.0f + row * 5.0f;
          trees.push_back ({
            .root = position (Vec3 (x, 80.0f, z)),
            .axis = unit_direction (Vec3 (0, 1, 0)),
            .height = 16.0f * u::m,
            .radius = 0.25f * u::m,
            .clear = 3.5f * u::m,
          });
        }
      const plan_extent_t period = plan_extent (
        generated.surface ().domain ().period_x (),
        generated.surface ().domain ().period_z ());
      trunks.set_trunks (std::move (trees), period);
    }

    WorldGround ground () const {
      return {
        .world = params,
        .generated = generated,
        .trunks = trunks,
        .land_relief = 100.0f * u::m,
      };
    }

  private:
    static WorldParams make_params () {
      WorldParams p;
      p.resolution = 32;
      p.map_size = spatial_extent_in_metres (Vec3 (320, 320, 320));
      p.water_level = 50.0f * u::m;
      return p;
    }

    static GeneratedWorld make_world (const WorldParams& p) {
      const terrain::WorldRecipe recipe = terrain::make_world_recipe (
        p.map_size, p.resolution, terrain::Seed { 77u }, p.water_level,
        terrain::TerrainGenerationProfile::Smoke);
      const terrain::TerrainDomain domain (
        p.resolution, p.resolution, p.map_size);
      map::SurfaceGeometry surface (domain);
      std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                         terrain::surface_elevation_point (80.0f * u::m));
      map::rebuild_geometry (surface);
      terrain::WaterSheets water (domain);
      std::ranges::fill (spatial::get<terrain::surface_elevation> (water),
                         terrain::surface_elevation_point (50.0f * u::m));
      map::SurfaceReadings readings (domain);
      terrain::TrailNetwork trails { .domain = domain,
                                     .use = terrain::TrailUseMap (domain) };
      Hydrology hydro { terrain::FloodField {
                          .surface = terrain::FloodSurface (domain) },
                        terrain::LakeCensus {},
                        terrain::DrainageGraph {
                          .readings = terrain::DrainageReadings (domain) },
                        terrain::RiverNetwork {} };
      return GeneratedWorld (p,
                             recipe,
                             std::move (surface),
                             std::move (hydro),
                             std::move (water),
                             std::move (trails),
                             std::move (readings),
                             terrain::RoadNetwork {},
                             ForestPlan {});
    }
  };
}

MOPPE_TEST (fire_truck_nozzle_tracks_aim_and_clamps_pitch) {
  CarPose truck;
  truck.position = position (Vec3 (100.0f, 80.5f, 100.0f));
  truck.forward = unit_direction (Vec3 (0, 0, 1));
  truck.up = unit_direction (Vec3 (0, 1, 0));

  FireTruckEquip equip;
  for (int i = 0; i < 60; ++i)
    WaterCannon::aim (equip, 0.5f * u::rad, 1.5f * inclination[u::rad],
                      0.05f * u::s);
  MOPPE_CHECK_NEAR (radians_value (equip.cannon_yaw), 0.5f, 1e-3f);
  MOPPE_CHECK (equip.cannon_pitch <= 0.93f * inclination[u::rad]);

  const NozzlePose nozzle = fire_truck_nozzle_pose (truck, equip);
  MOPPE_CHECK (position_value (nozzle.origin)[1] > 82.8f);
  MOPPE_CHECK (direction_value (nozzle.direction)[1] > 0.5f);
}

MOPPE_TEST (wildfire_spreads_to_neighbouring_trees_and_water_cannon_puts_it_out) {
  DryForestFixture fix;
  const WorldGround ground = fix.ground ();

  WildfireSystem fire;
  const std::size_t started = fire.ignite_near (
    ground, fix.trunks, position (Vec3 (100.0f, 80.0f, 124.0f)), 4.0f * u::m, 1);
  MOPPE_CHECK (started == 1);
  MOPPE_CHECK (fire.active_count () == 1);

  // Let the fire burn and spread to adjacent dry trees.
  seconds_t sim_t = 0.0f * u::s;
  for (int step = 0; step < 120; ++step) {
    sim_t += 0.1f * u::s;
    fire.step (0.1f * u::s, sim_t, ground, fix.trunks);
  }
  MOPPE_CHECK (fire.active_count () >= 2);

  // Park the fire truck facing the burning grove and blast the roof water
  // cannon straight into the blaze.
  CarPose truck;
  truck.position = position (Vec3 (100.0f, 80.5f, 100.0f));
  truck.forward = unit_direction (Vec3 (0, 0, 1));
  truck.up = unit_direction (Vec3 (0, 1, 0));
  FireTruckEquip equip;
  equip.spraying = true;
  equip.cannon_yaw = 0.0f * u::rad;
  equip.cannon_pitch = 0.10f * inclination[u::rad];

  WaterCannon cannon;
  bool saw_steam = false;
  for (int step = 0; step < 300 && fire.active_count () > 0; ++step) {
    // Sweep gently across the grove so the jet hits every burning tree.
    equip.cannon_yaw =
      (0.28f * std::sin (static_cast<float> (step) * 0.08f)) * u::rad;
    equip.cannon_pitch =
      (0.08f + 0.14f * std::abs (std::sin (static_cast<float> (step) * 0.05f))) *
      inclination[u::rad];
    sim_t += (1.0f / 30.0f) * u::s;
    cannon.step ((1.0f / 30.0f) * u::s, sim_t, truck, velocity (Vec3 ()), equip,
                 ground, fire);
    fire.step ((1.0f / 30.0f) * u::s, sim_t, ground, fix.trunks);
    for (const WaterSplash& s : cannon.splashes ())
      if (s.steam)
        saw_steam = true;
  }

  MOPPE_CHECK (!cannon.packets ().empty ());
  MOPPE_CHECK (saw_steam);
  MOPPE_CHECK (fire.active_count () == 0);
  MOPPE_CHECK (fire.extinguished_total () >= 2);
}
