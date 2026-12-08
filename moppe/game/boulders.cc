#include <moppe/correct_math.hh>
#include <moppe/game/boulders.hh>
#include <moppe/game/generated_world.hh>
#include <moppe/game/places.hh>
#include <moppe/game/river_stones.hh>

#include <moppe/gfx/signal.hh>
#include <moppe/parallel.hh>
#include <moppe/profile.hh>
#include <moppe/terrain/fine_terrain_cache.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

namespace moppe::game {
  namespace {
    // One candidate per lattice cell, jittered anywhere inside it. The
    // pitch bounds the density of the rockiest ground; thinning by habitat
    // decides everywhere else.
    constexpr meters_t boulder_cell_spacing = 6.0f * u::m;
    constexpr probability_t boulder_cell_odds = 0.70f * probability[one];
    // Stones smaller than this are ridden over rather than into.
    constexpr meters_t boulder_collider_radius = 0.5f * u::m;
    // The tread a rider follows; no part of a rock's footprint enters it.
    constexpr map::TrailInfluence boulder_trail_tread =
      0.75f * map::trail_influence[one];
    constexpr radians_t boulder_tau = 6.2831853f * u::rad;

    // Every field a candidate stone consults, read at one place.
    struct StoneGround {
      terrain::SurfaceElevation elevation;
      terrain::TerrainNormal normal;
      map::ErosionExposure erosion;
      map::DepositionCover deposition;
      map::ForestCover forest;
      map::SurfaceMoisture moisture;
      map::TrailInfluence trail;
      terrain::HomeBaseInfluence home;
      terrain::WaterlineDistance waterline;
      // Still or running water's level above the ground; below it on land.
      terrain::ElevationChange water_depth;
      // Running water within reach, which lays its own stones.
      bool by_running_water;
    };

    position_t stone_probe (const plan_position_t& at) {
      return at_height (at, 0.0f * u::m);
    }

    terrain::SurfaceElevation
    stone_elevation (const map::SurfaceGeometry& surface,
                     const plan_position_t& at) {
      return spatial::sample<terrain::surface_elevation> (surface,
                                                          stone_probe (at));
    }

    terrain::ElevationChange
    stone_water_depth (const map::SurfaceGeometry& surface,
                       const terrain::WaterSheets& water,
                       const plan_position_t& at) {
      const terrain::SurfaceElevation level =
        spatial::sample<terrain::surface_elevation> (water, stone_probe (at));
      return level - stone_elevation (surface, at);
    }

    map::TrailInfluence stone_trail (const map::SurfaceReadings& readings,
                                     const plan_position_t& at) {
      return spatial::sample<map::trail_influence> (readings, stone_probe (at));
    }

    // Every lattice cell within a waterline band's reach of a current. The
    // river planner places the stones there by what the current can move,
    // so the generic shore cobbles keep to still water.
    spatial::LargeVector<std::uint8_t>
    running_water_reach (const map::SurfaceGeometry& surface,
                         const terrain::WaterSheets& water) {
      const terrain::TerrainDomain& domain = surface.domain ();
      const int width = static_cast<int> (domain.width ());
      const int height = static_cast<int> (domain.height ());
      const auto& ground = spatial::get<terrain::surface_elevation> (surface);
      const auto& level = spatial::get<terrain::surface_elevation> (water);
      const auto& current = spatial::get<terrain::water_velocity> (water);
      const int reach = static_cast<int> (
        std::ceil (8.0f / domain.spacing_x ().numerical_value_in (u::m)));
      spatial::LargeVector<std::uint8_t> running (domain.size (), 0);
      spatial::LargeVector<std::uint8_t> near (domain.size (), 0);
      for (std::size_t cell = 0; cell < domain.size (); ++cell) {
        const Vec3 flow = current[cell].numerical_value_in (u::m / u::s);
        running[cell] = level[cell] > ground[cell] &&
                        flow[0] * flow[0] + flow[2] * flow[2] > 0.03f * 0.03f;
      }
      // Rows, then columns: a square of the reach around each current.
      spatial::LargeVector<std::uint8_t> rows (domain.size (), 0);
      for (int z = 0; z < height; ++z)
        for (int x = 0; x < width; ++x)
          if (running[static_cast<std::size_t> (z) * width + x])
            for (int dx = -reach; dx <= reach; ++dx)
              rows[static_cast<std::size_t> (z) * width +
                   terrain::wrap_index (x + dx, width)] = 1;
      for (int z = 0; z < height; ++z)
        for (int x = 0; x < width; ++x)
          if (rows[static_cast<std::size_t> (z) * width + x])
            for (int dz = -reach; dz <= reach; ++dz)
              near[static_cast<std::size_t> (
                     terrain::wrap_index (z + dz, height)) *
                     width +
                   x] = 1;
      return near;
    }

    std::size_t nearest_cell (const terrain::TerrainDomain& domain,
                              const plan_position_t& at) {
      const auto nearest =
        [] (meters_t along, meters_t spacing, std::size_t count) {
          return static_cast<std::size_t> (
            terrain::wrap_index (static_cast<int> (std::lround (
                                   (along / spacing).numerical_value_in (one))),
                                 static_cast<int> (count)));
        };
      return domain.offset (
        { .column = nearest (x_of (at), domain.spacing_x (), domain.width ()),
          .row = nearest (z_of (at), domain.spacing_z (), domain.height ()) });
    }

    StoneGround read_stone_ground (const map::SurfaceGeometry& surface,
                                   const map::SurfaceReadings& readings,
                                   const terrain::WaterSheets& water,
                                   std::span<const std::uint8_t> running,
                                   const plan_position_t& at) {
      const position_t where = stone_probe (at);
      const auto read = [&] (auto quantity) {
        return spatial::sample<quantity> (readings, where);
      };
      return {
        .elevation = stone_elevation (surface, at),
        .normal = spatial::sample<terrain::terrain_normal> (surface, where),
        .erosion = read (map::erosion_exposure),
        .deposition = read (map::deposition_cover),
        .forest = read (map::forest_cover),
        .moisture = read (map::surface_moisture),
        .trail = read (map::trail_influence),
        .home = read (map::home_base_influence),
        .waterline = read (map::waterline_distance),
        .water_depth = stone_water_depth (surface, water, at),
        .by_running_water = running[nearest_cell (surface.domain (), at)] != 0,
      };
    }

    // How much loose rock the ground holds, and which story put it there.
    struct Rockiness {
      proportion_t total;
      proportion_t erratic; // share of the answer owed to high open ground
      proportion_t scree;   // share owed to a cliff above
      proportion_t stream;  // share owed to running or standing water nearby
    };

    // The ground's steepness as one less the normal's upward lane.
    terrain::slope_t steepness_of (const terrain::TerrainNormal& normal) {
      return (1.0f - normal.numerical_value_ref_in (one)[1]) *
             terrain::terrain_slope[one];
    }

    Rockiness stone_rockiness (const StoneGround& ground,
                               terrain::slope_t steepness_above,
                               proportion_t altitude) {
      const terrain::slope_t steepness = steepness_of (ground.normal);
      constexpr proportion_t whole = 1.0f * proportion[one];
      // Talus: frost and erosion break rock out of steep slopes, but it
      // cannot rest on a face much past its angle of repose.
      const proportion_t talus = quantity_cast<proportion> (
        0.8f * band (0.05f, 0.20f, steepness) *
        (0.15f * proportion[one] + 0.85f * ground.erosion) *
        (whole - band (0.45f, 0.62f, steepness)));
      // Scree: what falls from a cliff collects on the gentler ground
      // below it, where the world laid material down.
      const proportion_t scree = quantity_cast<proportion> (
        band (0.18f, 0.40f, steepness_above) *
        (whole - band (0.25f, 0.45f, steepness)) *
        (0.45f * proportion[one] + 0.55f * ground.deposition));
      // Erratics: the ice left single stones lying on the high open ground,
      // while deep high-altitude snowfields bury knee-high stones beneath
      // packed drift, leaving scattered outcrops along steeper fell margins.
      const proportion_t deep_snow = quantity_cast<proportion> (
        band (0.68f * proportion[one], 0.82f * proportion[one], altitude) *
        (whole - band (0.12f, 0.24f, steepness)));
      const proportion_t erratic = quantity_cast<proportion> (
        0.45f *
        band (0.45f * proportion[one], 0.80f * proportion[one], altitude) *
        (whole - ground.forest) * (whole - band (0.15f, 0.35f, steepness)) *
        (whole - 0.84f * deep_snow));
      // Cobbles along a shore, more where it deposits.
      proportion_t stream = 0.0f * proportion[one];
      if (!ground.by_running_water)
        stream = quantity_cast<proportion> (
          (whole - band (0.5f * u::m, 7.5f * u::m, ground.waterline)) *
          (0.35f * proportion[one] + 0.65f * ground.deposition));
      // A lush, level meadow has buried what rock it had.
      const proportion_t lush = quantity_cast<proportion> (
        band (
          0.45f * proportion[one], 0.80f * proportion[one], ground.moisture) *
        (whole - band (0.03f, 0.12f, steepness)) * (whole - ground.erosion));
      const proportion_t dry = quantity_cast<proportion> (
        std::max ({ talus, scree, erratic }) * (whole - 0.7f * lush));
      const proportion_t rock = std::max (dry, stream);
      const proportion_t total = quantity_cast<proportion> (
        (rock + 0.015f * proportion[one]) * (whole - 0.85f * ground.forest));
      const proportion_t sum =
        std::max (talus + scree + erratic + stream, 1e-4f * proportion[one]);
      return { .total = std::clamp (
                 total, 0.0f * proportion[one], 1.0f * proportion[one]),
               .erratic = quantity_cast<proportion> (erratic / sum),
               .scree = quantity_cast<proportion> (scree / sum),
               .stream = quantity_cast<proportion> (stream / sum) };
    }

    // How much steeper the ground is a little way uphill: a cliff above
    // shows as a steep reading there.
    terrain::slope_t steepness_uphill (const map::SurfaceGeometry& surface,
                                       const StoneGround& ground,
                                       const plan_position_t& at) {
      const Vec3& normal = ground.normal.numerical_value_ref_in (one);
      const float across = cr::hypot (normal[0], normal[2]);
      if (across < 1e-3f)
        return steepness_of (ground.normal);
      // The normal leans downhill, so uphill is against its lean.
      constexpr meters_t reach = 12.0f * u::m;
      const plan_direction_t uphill =
        plan_unit_direction (Vec2 (-normal[0] / across, -normal[2] / across));
      return steepness_of (spatial::sample<terrain::terrain_normal> (
        surface, stone_probe (at + along (uphill, reach))));
    }

    // The body's top stands boulder_squash * 2 - boulder_burial radii above
    // its underside; a stone in water must still break the surface.
    bool stone_breaks_water (meters_t radius, terrain::ElevationChange depth) {
      return depth <= 0.0f * u::m ||
             (depth < 0.6f * u::m &&
              meters_t ((2.0f * boulder_squash - boulder_burial) * radius) >
                depth + 0.15f * u::m);
    }

    terrain::SurfaceElevation
    stone_centre_height (terrain::SurfaceElevation ground, meters_t radius) {
      return ground + terrain::ElevationChange (quantity_cast<isq::length> (
                        (boulder_squash - boulder_burial) * radius));
    }

    // Mostly knee-high stones, with a heavy tail of rare large ones. Cobbles
    // on a shore run smaller; erratics and scree run larger.
    meters_t stone_radius (std::uint32_t identity, const Rockiness& rock) {
      const proportion_t draw = hash_lane (identity, 4) * proportion[one];
      // The draw shaped into a size: from 0.3 of a metre to 1.2.
      const scale_factor_t size =
        0.3f * scale_factor[one] +
        quantity_cast<scale_factor> (
          quantity_cast<dimensionless> (0.9f * draw * draw));
      meters_t radius =
        meters_t (size * (1.0f * proportion[one] - 0.25f * rock.stream) * u::m);
      const probability_t large_odds =
        quantity_cast<probability> (quantity_cast<dimensionless> (
          0.03f * proportion[one] + 0.15f * rock.erratic + 0.08f * rock.scree));
      if (hash_lane (identity, 5) * probability[one] < large_odds) {
        const meters_t ceiling =
          std::lerp (2.0f, 3.0f, rock.erratic.numerical_value_in (one)) * u::m;
        radius = 1.2f * u::m + (ceiling - 1.2f * u::m) *
                                 cr::pow (hash_lane (identity, 6), 1.6f);
      }
      return std::max (radius, 0.25f * u::m);
    }

    // What lies under a stone's footprint: four points around its rim and
    // its centre.
    struct StoneFootprint {
      // the ground height the body rests on
      terrain::SurfaceElevation settled;
      bool clear; // out of the tread and above deep water
    };

    StoneFootprint stone_footprint (const map::SurfaceGeometry& surface,
                                    const map::SurfaceReadings& readings,
                                    const terrain::WaterSheets& water,
                                    const StoneGround& ground,
                                    const plan_position_t& at,
                                    meters_t radius,
                                    radians_t turn) {
      // Heights measured from the vertical frame's zero, so they sum.
      terrain::ElevationChange lowest = ground.elevation.delta_from_zero ();
      terrain::ElevationChange sum = lowest;
      terrain::ElevationChange deepest = ground.water_depth;
      for (int k = 0; k < 4; ++k) {
        const radians_t angle =
          turn + 0.25f * boulder_tau * static_cast<float> (k);
        const plan_position_t rim =
          at +
          plan_displacement (0.85f * radius * cr::cos (radians_value (angle)),
                             0.85f * radius * cr::sin (radians_value (angle)));
        if (stone_trail (readings, rim) > boulder_trail_tread)
          return { .settled = {}, .clear = false };
        const terrain::ElevationChange height =
          stone_elevation (surface, rim).delta_from_zero ();
        lowest = std::min (lowest, height);
        sum += height;
        deepest = std::max (deepest, stone_water_depth (surface, water, rim));
      }
      // Neither perched on the highest ground beneath it nor sunk to the
      // lowest: halfway between the lowest and the mean.
      return { .settled =
                 terrain::SurfaceElevation (0.5f * (lowest + 0.2f * sum)),
               .clear = stone_breaks_water (radius, deepest) };
    }

    BoulderSite stone_site (const plan_position_t& at,
                            terrain::SurfaceElevation centre,
                            const StoneGround& ground,
                            meters_t radius,
                            std::uint32_t identity) {
      return {
        .centre = terrain::at_elevation (at, centre),
        .normal = ground.normal,
        .radius = radius,
        .moisture = ground.moisture,
        .seed = identity,
      };
    }
  }

  BoulderPlan plan_boulders (const map::SurfaceGeometry& surface,
                             const map::SurfaceReadings& readings,
                             const terrain::WaterSheets& water,
                             const terrain::RiverNetwork& rivers,
                             std::uint32_t seed,
                             terrain::SurfaceElevation sea_level,
                             meters_t land_relief) {
    MOPPE_PROFILE_ZONE ("plan_boulders");
    if (land_relief <= 0.0f * u::m)
      throw std::invalid_argument ("Boulder land relief must be positive");
    const terrain::TerrainDomain& domain = surface.domain ();
    const meters_t width = domain.period_x ();
    const meters_t depth = domain.period_z ();
    BoulderPlan plan;
    plan.period = spatial_extent_in_metres (
      Vec3 (meters_value (width), 0.0f, meters_value (depth)));
    const spatial::LargeVector<std::uint8_t> running =
      running_water_reach (surface, water);

    const meters_t largest_side = std::max (width, depth);
    const meters_t effective_boulder_spacing =
      largest_side > 10000.0f * u::m
        ? boulder_cell_spacing * (meters_value (largest_side) / 10000.0f)
        : boulder_cell_spacing;
    const auto cells = [effective_boulder_spacing] (meters_t extent) {
      return std::max<std::uint32_t> (
        1,
        static_cast<std::uint32_t> (std::round (
          (extent / effective_boulder_spacing).numerical_value_in (one))));
    };
    const std::uint32_t cells_x = cells (width);
    const std::uint32_t cells_z = cells (depth);
    const meters_t cell_x = width / static_cast<float> (cells_x);
    const meters_t cell_z = depth / static_cast<float> (cells_z);
    // Rocks come in groups: a field of patches a couple of hundred metres
    // across, broken up by a finer one, decides where the ground is stony.
    const auto laps = [] (meters_t extent, meters_t patch) {
      return std::max<std::uint32_t> (
        1,
        static_cast<std::uint32_t> (
          std::round ((extent / patch).numerical_value_in (one))));
    };
    const std::uint32_t broad_laps = laps (width, 180.0f * u::m);
    const std::uint32_t fine_laps = laps (width, 45.0f * u::m);
    // A satellite's place, wrapped back onto the torus as the planner
    // always has: one lap added, then the remainder.
    const auto wrapped = [] (meters_t along, meters_t period) {
      return std::fmod (meters_value (along), meters_value (period)) * u::m;
    };

    // Rows are independent, so bands of them plan in parallel and join in
    // row order: the plan is the same whatever the thread count.
    const auto plan_row = [&] (std::uint32_t iz,
                               std::vector<BoulderSite>& sites) {
      for (std::uint32_t ix = 0; ix < cells_x; ++ix) {
        const std::uint32_t identity = lattice_hash (ix, iz, seed);
        const probability_t odds = hash_lane (identity, 2) * probability[one];
        if (odds >= boulder_cell_odds)
          continue;
        const plan_position_t at = plan_position (
          (static_cast<float> (ix) + hash_lane (identity, 0)) * cell_x,
          (static_cast<float> (iz) + hash_lane (identity, 1)) * cell_z);
        const proportion_t along_x = x_of (at) / width;
        const proportion_t along_z = z_of (at) / depth;
        const noise_signal_t grouping =
          0.6f * periodic_noise (along_x, along_z, broad_laps, seed ^ 0x60b1u) +
          0.4f * periodic_noise (along_x, along_z, fine_laps, seed ^ 0x7c3au);
        // How strongly the groups gather stone here: past one at their
        // hearts.
        const scale_factor_t cluster =
          0.12f * scale_factor[one] +
          quantity_cast<scale_factor> (quantity_cast<dimensionless> (
            1.6f * band (0.30f * noise_signal[one],
                         0.75f * noise_signal[one],
                         grouping)));
        const scale_factor_t whole = 1.0f * scale_factor[one];
        // Rockiness never exceeds one, so between the groups most candidates
        // are refused before any field is read.
        if (odds >= quantity_cast<probability> (boulder_cell_odds *
                                                std::min (whole, cluster)))
          continue;

        const StoneGround ground =
          read_stone_ground (surface, readings, water, running, at);
        if (ground.elevation < sea_level ||
            ground.home > 0.02f * proportion[one] ||
            ground.trail > boulder_trail_tread ||
            ground.water_depth > 0.6f * u::m)
          continue;
        const Rockiness rock = stone_rockiness (
          ground,
          steepness_uphill (surface, ground, at),
          quantity_cast<proportion> (meters_t (ground.elevation - sea_level) /
                                     land_relief));
        if (odds >=
            quantity_cast<probability> (
              boulder_cell_odds * std::min (whole,
                                            quantity_cast<scale_factor> (
                                              quantity_cast<dimensionless> (
                                                rock.total * cluster)))))
          continue;

        const meters_t radius = stone_radius (identity, rock);
        const StoneFootprint footprint =
          stone_footprint (surface,
                           readings,
                           water,
                           ground,
                           at,
                           radius,
                           boulder_tau * hash_lane (identity, 3));
        if (!footprint.clear)
          continue;
        sites.push_back (
          stone_site (at,
                      stone_centre_height (footprint.settled, radius),
                      ground,
                      radius,
                      identity));

        // A large rock gathers a few smaller ones that broke from it or
        // lodged against it, nestled close around its foot.
        if (radius < 0.6f * u::m)
          continue;
        const int satellites = static_cast<int> (
          hash_lane (identity, 7) * 3.99f *
          std::min (1.0f, (radius / (1.2f * u::m)).numerical_value_in (one)));
        for (int k = 0; k < satellites; ++k) {
          const std::uint32_t child = lattice_hash (
            identity, static_cast<std::uint32_t> (k + 1), seed ^ 0x5a7e111u);
          const meters_t small =
            radius * (0.18f + 0.27f * hash_lane (child, 0));
          const radians_t angle = boulder_tau * hash_lane (child, 1);
          const meters_t reach = 0.95f * radius + 0.6f * small;
          const plan_position_t beside_at = plan_position (
            wrapped (x_of (at) + reach * cr::cos (radians_value (angle)) +
                       width,
                     width),
            wrapped (z_of (at) + reach * cr::sin (radians_value (angle)) +
                       depth,
                     depth));
          const StoneGround beside =
            read_stone_ground (surface, readings, water, running, beside_at);
          if (beside.elevation < sea_level ||
              beside.home > 0.02f * proportion[one] ||
              beside.trail > boulder_trail_tread)
            continue;
          const StoneFootprint under =
            stone_footprint (surface,
                             readings,
                             water,
                             beside,
                             beside_at,
                             small,
                             boulder_tau * hash_lane (child, 2));
          if (!under.clear)
            continue;
          sites.push_back (
            stone_site (beside_at,
                        stone_centre_height (under.settled, small),
                        beside,
                        small,
                        child));
        }
      }
    };
    const std::size_t hardware_threads =
      std::max (1u, std::thread::hardware_concurrency ());
    const std::size_t band_count = std::min<std::size_t> (
      cells_z, std::max<std::size_t> (1, hardware_threads));
    std::vector<std::vector<BoulderSite>> bands (band_count);
    {
      const auto plan_band = [&] (std::size_t band) {
        const auto first =
          static_cast<std::uint32_t> (band * cells_z / band_count);
        const auto last =
          static_cast<std::uint32_t> ((band + 1) * cells_z / band_count);
        for (std::uint32_t iz = first; iz < last; ++iz)
          plan_row (iz, bands[band]);
      };
      // The caller plans the first band, so a host with one hardware
      // thread (a browser page) starts none.
      std::vector<std::jthread> workers;
      workers.reserve (band_count - 1);
      for (std::size_t band = 1; band < band_count; ++band)
        workers.emplace_back (plan_band, band);
      plan_band (0);
    }
    for (const std::vector<BoulderSite>& band : bands)
      plan.sites.insert (plan.sites.end (), band.begin (), band.end ());
    RiverStones river =
      plan_river_stones (surface, readings, water, rivers, seed ^ 0x51e7u);
    plan.sites.insert (
      plan.sites.end (), river.sites.begin (), river.sites.end ());
    plan.crossings = std::move (river.crossings);
    return plan;
  }

  namespace {
    // A buried vertical capsule in the boulder's shape: its upper cap meets
    // the top of the body, and its walls run down into the ground, so a bike
    // meets a rock's flank rather than tripping on a buried sphere. A stone
    // made solid to be stood on takes nearly its whole breadth, which
    // follows its flattened top more closely, so that feet passing from one
    // stepping stone to the next find a footing in the crease between them.
    mov::Trunk boulder_collider (const BoulderSite& site) {
      const meters_t height = position_value (site.centre)[1] * u::m;
      const meters_t girth = (site.solid ? 0.95f : 0.8f) * site.radius;
      const meters_t upper =
        height + meters_t (boulder_squash * site.radius) - girth;
      const meters_t lower = upper - 0.6f * site.radius;
      return { .root = at_height (plan (site.centre), lower - girth),
               .axis = unit_direction (Vec3 (0.0f, 1.0f, 0.0f)),
               .height = upper - lower + girth,
               .radius = girth };
    }
  }

  void BoulderLandscape::rebuild (render::Renderer& renderer,
                                  const BoulderPlan& plan) {
    MOPPE_PROFILE_ZONE ("BoulderLandscape::rebuild");
    m_streaming = false;
    m_resident_tiles.clear ();
    m_physics_tiles.clear ();
    m_river_tiles.clear ();
    std::vector<render::BoulderInstance> instances;
    instances.reserve (plan.sites.size ());
    m_colliders.clear ();
    for (const BoulderSite& site : plan.sites) {
      instances.push_back ({
        .centre = site.centre,
        .ground_normal = site.normal,
        .radius = site.radius,
        .moisture = site.moisture,
        .seed = site.seed,
      });
      if (site.solid || site.radius >= boulder_collider_radius)
        m_colliders.push_back (boulder_collider (site));
    }
    renderer.set_boulders ({ .period = plan.period }, instances);
    m_boulder_count = instances.size ();
    std::cerr << "moppe: boulders: " << m_boulder_count << " rocks, "
              << m_colliders.size () << " solid" << std::endl;
  }

  namespace {
    constexpr meters_t boulder_tile_target = 128.0f * u::m;
    constexpr meters_t boulder_visual_load_radius = 768.0f * u::m;
    constexpr meters_t boulder_visual_evict_radius = 1024.0f * u::m;
    constexpr meters_t boulder_physics_load_radius = 384.0f * u::m;
    constexpr meters_t boulder_physics_evict_radius = 512.0f * u::m;
    constexpr meters_t boulder_teleport_prime_radius = 512.0f * u::m;

    int boulder_tile_delta (int a, int b, int period) {
      int d = a - b;
      if (d > period / 2)
        d -= period;
      if (d < -period / 2)
        d += period;
      return d;
    }

    terrain::SurfaceElevation
    stream_boulder_elevation (const map::SurfaceGeometry& surface,
                              const terrain::FineTerrainCache::Snapshot* fine,
                              const plan_position_t& at) {
      if (fine) {
        if (const auto h = fine->sample_height (at))
          return *h;
      }
      return spatial::sample<terrain::surface_elevation> (surface,
                                                          stone_probe (at));
    }

    terrain::TerrainNormal
    stream_boulder_normal (const map::SurfaceGeometry& surface,
                           const terrain::FineTerrainCache::Snapshot* fine,
                           const plan_position_t& at) {
      if (fine) {
        if (const auto n = fine->sample_normal (at))
          return *n;
      }
      const terrain::TerrainDomain& domain = surface.domain ();
      const meters_t sx = domain.spacing_x ();
      const meters_t sz = domain.spacing_z ();
      const auto h = [&] (meters_t px, meters_t pz) {
        return spatial::sample<terrain::surface_elevation> (
          surface, stone_probe (plan_position (px, pz)));
      };
      const meters_t x = x_of (at);
      const meters_t z = z_of (at);
      const grade_t dx = quantity_cast<grade> (
        quantity_cast<isq::length> (h (x + sx, z) - h (x - sx, z)) /
        (2.0f * sx));
      const grade_t dz = quantity_cast<grade> (
        quantity_cast<isq::length> (h (x, z + sz) - h (x, z - sz)) /
        (2.0f * sz));
      const Vec3 n = normalized (Vec3 (
        -dx.numerical_value_in (one), 1.0f, -dz.numerical_value_in (one)));
      return n * terrain::terrain_normal[one];
    }

    terrain::WaterlineDistance
    sample_waterline (const GeneratedWorld& generated,
                      const plan_position_t& at) {
      const terrain::TerrainDomain& domain = generated.surface ().domain ();
      return spatial::sample_field (
        domain, stone_probe (at), [&] (terrain::TerrainIndex site) {
          return generated.waterline_at_cell (site);
        });
    }
  }

  void BoulderLandscape::set_river_stones (RiverStones river,
                                           spatial_extent_t period) {
    m_river_tiles.clear ();
    m_tile_reaches.clear ();
    m_period = period;
    const meters_t width = extent_value (period)[0] * u::m;
    const meters_t depth = extent_value (period)[2] * u::m;
    if (width <= 0.0f * u::m || depth <= 0.0f * u::m)
      return;
    m_tiles_x =
      std::max (1,
                static_cast<int> (std::ceil (
                  (width / boulder_tile_target).numerical_value_in (one))));
    m_tiles_z =
      std::max (1,
                static_cast<int> (std::ceil (
                  (depth / boulder_tile_target).numerical_value_in (one))));
    const meters_t tile_w = width / static_cast<float> (m_tiles_x);
    const meters_t tile_d = depth / static_cast<float> (m_tiles_z);
    for (BoulderSite& site : river.sites) {
      const plan_position_t at = plan (site.centre);
      const int tx =
        terrain::wrap_index (static_cast<int> (std::floor (
                               (x_of (at) / tile_w).numerical_value_in (one))),
                             m_tiles_x);
      const int tz =
        terrain::wrap_index (static_cast<int> (std::floor (
                               (z_of (at) / tile_d).numerical_value_in (one))),
                             m_tiles_z);
      m_river_tiles[tile_key (tx, tz)].push_back (site);
    }
  }

  bool BoulderLandscape::tile_is_fine (
    int tx,
    int tz,
    const terrain::FineTerrainCache::Snapshot* fine_snap) const {
    if ((!fine_snap && !m_ctx.fine_terrain) || m_tiles_x <= 0 || m_tiles_z <= 0)
      return false;
    const meters_t width = extent_value (m_period)[0] * u::m;
    const meters_t depth = extent_value (m_period)[2] * u::m;
    const plan_position_t centre =
      plan_position ((static_cast<float> (tx) + 0.5f) *
                       (width / static_cast<float> (m_tiles_x)),
                     (static_cast<float> (tz) + 0.5f) *
                       (depth / static_cast<float> (m_tiles_z)));
    if (fine_snap)
      return fine_snap->sample_height (centre).has_value ();
    return m_ctx.fine_terrain->sample_height (centre).has_value ();
  }

  void BoulderLandscape::plan_tile (
    int tx,
    int tz,
    std::vector<render::BoulderInstance>& out_instances,
    std::vector<mov::Trunk>* out_colliders,
    const terrain::FineTerrainCache::Snapshot* fine_snap) const {
    out_instances.clear ();
    if (out_colliders)
      out_colliders->clear ();
    if (!m_ctx.generated || m_tiles_x <= 0 || m_tiles_z <= 0 ||
        m_ctx.land_relief <= 0.0f * u::m)
      return;
    const auto owned_snap = (!fine_snap && m_ctx.fine_terrain)
                              ? m_ctx.fine_terrain->snapshot ()
                              : nullptr;
    const terrain::FineTerrainCache::Snapshot* fine =
      fine_snap ? fine_snap : owned_snap.get ();
    const GeneratedWorld& generated = *m_ctx.generated;
    const map::SurfaceGeometry& surface = generated.surface ();
    const terrain::TerrainDomain& domain = surface.domain ();
    const terrain::WaterView water = generated.water_view ();
    const meters_t width = domain.period_x ();
    const meters_t depth = domain.period_z ();
    if (width <= 0.0f * u::m || depth <= 0.0f * u::m)
      return;

    const int wx_tile = terrain::wrap_index (tx, m_tiles_x);
    const int wz_tile = terrain::wrap_index (tz, m_tiles_z);
    const meters_t tile_w = width / static_cast<float> (m_tiles_x);
    const meters_t tile_d = depth / static_cast<float> (m_tiles_z);
    const meters_t x_lo = static_cast<float> (wx_tile) * tile_w;
    const meters_t x_hi = static_cast<float> (wx_tile + 1) * tile_w;
    const meters_t z_lo = static_cast<float> (wz_tile) * tile_d;
    const meters_t z_hi = static_cast<float> (wz_tile + 1) * tile_d;

    // Local 8 m dilation of running water covering only this tile + halo.
    const int d_w = static_cast<int> (domain.width ());
    const int d_h = static_cast<int> (domain.height ());
    const int reach =
      std::max (1,
                static_cast<int> (std::ceil (
                  8.0f / domain.spacing_x ().numerical_value_in (u::m))));
    const int pad = reach + 3;
    const int cx0 = static_cast<int> (std::floor (
                      (x_lo / domain.spacing_x ()).numerical_value_in (one))) -
                    pad;
    const int cx1 = static_cast<int> (std::ceil (
                      (x_hi / domain.spacing_x ()).numerical_value_in (one))) +
                    pad;
    const int cz0 = static_cast<int> (std::floor (
                      (z_lo / domain.spacing_z ()).numerical_value_in (one))) -
                    pad;
    const int cz1 = static_cast<int> (std::ceil (
                      (z_hi / domain.spacing_z ()).numerical_value_in (one))) +
                    pad;
    const int span_x = std::max (1, cx1 - cx0 + 1);
    const int span_z = std::max (1, cz1 - cz0 + 1);
    const auto& ground_col = spatial::get<terrain::surface_elevation> (surface);
    std::vector<std::uint8_t> running (
      static_cast<std::size_t> (span_x) * span_z, 0);
    for (int gz = 0; gz < span_z; ++gz) {
      const int wz_cell = terrain::wrap_index (cz0 + gz, d_h);
      const meters_t pz = static_cast<float> (wz_cell) * domain.spacing_z ();
      for (int gx = 0; gx < span_x; ++gx) {
        const int wx_cell = terrain::wrap_index (cx0 + gx, d_w);
        const meters_t px = static_cast<float> (wx_cell) * domain.spacing_x ();
        const terrain::SurfaceElevation g =
          ground_col[static_cast<std::size_t> (wz_cell) * d_w + wx_cell];
        const position_t probe = stone_probe (plan_position (px, pz));
        const terrain::SurfaceElevation wl =
          water.sample<terrain::surface_elevation> (probe);
        if (wl <= g)
          continue;
        const Vec3 flow =
          water.sample<terrain::water_velocity> (probe).numerical_value_in (
            u::m / u::s);
        if (flow[0] * flow[0] + flow[2] * flow[2] > 0.03f * 0.03f)
          running[static_cast<std::size_t> (gz) * span_x + gx] = 1;
      }
    }
    std::vector<std::uint8_t> rows_dilated (running.size (), 0);
    std::vector<std::uint8_t> near_running (running.size (), 0);
    for (int gz = 0; gz < span_z; ++gz)
      for (int gx = 0; gx < span_x; ++gx)
        if (running[static_cast<std::size_t> (gz) * span_x + gx])
          for (int dx = std::max (0, gx - reach);
               dx <= std::min (span_x - 1, gx + reach);
               ++dx)
            rows_dilated[static_cast<std::size_t> (gz) * span_x + dx] = 1;
    for (int gz = 0; gz < span_z; ++gz)
      for (int gx = 0; gx < span_x; ++gx)
        if (rows_dilated[static_cast<std::size_t> (gz) * span_x + gx])
          for (int dz = std::max (0, gz - reach);
               dz <= std::min (span_z - 1, gz + reach);
               ++dz)
            near_running[static_cast<std::size_t> (dz) * span_x + gx] = 1;

    const auto by_running = [&] (const plan_position_t& at) {
      const int rx = static_cast<int> (std::lround (
        (x_of (at) / domain.spacing_x ()).numerical_value_in (one)));
      const int rz = static_cast<int> (std::lround (
        (z_of (at) / domain.spacing_z ()).numerical_value_in (one)));
      const int lx = rx - cx0;
      const int lz = rz - cz0;
      if (lx < 0 || lx >= span_x || lz < 0 || lz >= span_z)
        return false;
      return near_running[static_cast<std::size_t> (lz) * span_x + lx] != 0;
    };

    const auto read_ground = [&] (const plan_position_t& at) -> StoneGround {
      const position_t where = stone_probe (at);
      const terrain::SurfaceElevation elev =
        stream_boulder_elevation (surface, fine, at);
      const terrain::SurfaceElevation wl =
        water.sample<terrain::surface_elevation> (where);
      return {
        .elevation = elev,
        .normal = stream_boulder_normal (surface, fine, at),
        .erosion = generated.reading<map::erosion_exposure> (where),
        .deposition = generated.reading<map::deposition_cover> (where),
        .forest = generated.reading<map::forest_cover> (where),
        .moisture = generated.reading<map::surface_moisture> (where),
        .trail = generated.reading<map::trail_influence> (where),
        .home = generated.reading<map::home_base_influence> (where),
        .waterline = sample_waterline (generated, at),
        .water_depth = wl - elev,
        .by_running_water = by_running (at),
      };
    };

    const auto uphill_steepness = [&] (const StoneGround& ground,
                                       const plan_position_t& at) {
      const Vec3& normal = ground.normal.numerical_value_ref_in (one);
      const float across = cr::hypot (normal[0], normal[2]);
      if (across < 1e-3f)
        return steepness_of (ground.normal);
      constexpr meters_t reach_up = 12.0f * u::m;
      const plan_direction_t uphill =
        plan_unit_direction (Vec2 (-normal[0] / across, -normal[2] / across));
      return steepness_of (
        stream_boulder_normal (surface, fine, at + along (uphill, reach_up)));
    };

    const auto footprint_at = [&] (const StoneGround& ground,
                                   const plan_position_t& at,
                                   meters_t radius,
                                   radians_t turn) -> StoneFootprint {
      terrain::ElevationChange lowest = ground.elevation.delta_from_zero ();
      terrain::ElevationChange sum = lowest;
      terrain::ElevationChange deepest = ground.water_depth;
      for (int k = 0; k < 4; ++k) {
        const radians_t angle =
          turn + 0.25f * boulder_tau * static_cast<float> (k);
        const plan_position_t rim =
          at +
          plan_displacement (0.85f * radius * cr::cos (radians_value (angle)),
                             0.85f * radius * cr::sin (radians_value (angle)));
        if (generated.reading<map::trail_influence> (stone_probe (rim)) >
            boulder_trail_tread)
          return { .settled = {}, .clear = false };
        const terrain::SurfaceElevation rim_elev =
          stream_boulder_elevation (surface, fine, rim);
        const terrain::ElevationChange height = rim_elev.delta_from_zero ();
        lowest = std::min (lowest, height);
        sum += height;
        const terrain::SurfaceElevation rim_wl =
          water.sample<terrain::surface_elevation> (stone_probe (rim));
        deepest = std::max (deepest, rim_wl - rim_elev);
      }
      return { .settled =
                 terrain::SurfaceElevation (0.5f * (lowest + 0.2f * sum)),
               .clear = stone_breaks_water (radius, deepest) };
    };

    const terrain::RoadSurface& roads = generated.road_surface ();
    const terrain::RoadFormation& road_form = roads.formation ();
    const auto accept_site = [&] (const BoulderSite& site) {
      if (!site.solid) {
        if (m_ctx.places && cleared (*m_ctx.places, site.centre))
          return;
        const terrain::RoadSample road = roads.nearest (plan (site.centre));
        if (road.found && road.kind == terrain::Road::Kind::Road &&
            !road.bridge &&
            abs (road.across) <
              road_form.half_width + road_form.shoulder + site.radius)
          return;
      }
      out_instances.push_back ({
        .centre = site.centre,
        .ground_normal = site.normal,
        .radius = site.radius,
        .moisture = site.moisture,
        .seed = site.seed,
      });
      if (out_colliders &&
          (site.solid || site.radius >= boulder_collider_radius))
        out_colliders->push_back (boulder_collider (site));
    };

    // Full Nordic boulder spacing at every world extent.
    const auto cells_count = [] (meters_t extent) {
      return std::max<std::uint32_t> (
        1,
        static_cast<std::uint32_t> (std::round (
          (extent / boulder_cell_spacing).numerical_value_in (one))));
    };
    const std::uint32_t cells_x = cells_count (width);
    const std::uint32_t cells_z = cells_count (depth);
    const meters_t cell_x = width / static_cast<float> (cells_x);
    const meters_t cell_z = depth / static_cast<float> (cells_z);
    const auto laps = [] (meters_t extent, meters_t patch) {
      return std::max<std::uint32_t> (
        1,
        static_cast<std::uint32_t> (
          std::round ((extent / patch).numerical_value_in (one))));
    };
    const std::uint32_t broad_laps = laps (width, 180.0f * u::m);
    const std::uint32_t fine_laps = laps (width, 45.0f * u::m);
    const auto wrapped = [] (meters_t along, meters_t period) {
      return std::fmod (meters_value (along), meters_value (period)) * u::m;
    };
    const auto owns_point = [&] (const plan_position_t& at) {
      const auto axis_tile = [] (meters_t coord, meters_t period, int count) {
        if (count <= 1)
          return 0;
        const float w = terrain::wrap_coordinate (meters_value (coord),
                                                  meters_value (period));
        return std::min (count - 1,
                         int (w / meters_value (period) * float (count)));
      };
      return axis_tile (x_of (at), width, m_tiles_x) == wx_tile &&
             axis_tile (z_of (at), depth, m_tiles_z) == wz_tile;
    };

    const int ix_begin =
      static_cast<int> (std::floor ((x_lo / cell_x).numerical_value_in (one)));
    const int ix_end =
      static_cast<int> (std::ceil ((x_hi / cell_x).numerical_value_in (one)));
    const int iz_begin =
      static_cast<int> (std::floor ((z_lo / cell_z).numerical_value_in (one)));
    const int iz_end =
      static_cast<int> (std::ceil ((z_hi / cell_z).numerical_value_in (one)));

    for (int iz_raw = iz_begin; iz_raw < iz_end; ++iz_raw) {
      const auto iz = static_cast<std::uint32_t> (
        terrain::wrap_index (iz_raw, int (cells_z)));
      for (int ix_raw = ix_begin; ix_raw < ix_end; ++ix_raw) {
        const auto ix = static_cast<std::uint32_t> (
          terrain::wrap_index (ix_raw, int (cells_x)));
        const std::uint32_t identity = lattice_hash (ix, iz, m_ctx.seed);
        const probability_t odds = hash_lane (identity, 2) * probability[one];
        if (odds >= boulder_cell_odds)
          continue;
        const plan_position_t at = plan_position (
          (static_cast<float> (ix) + hash_lane (identity, 0)) * cell_x,
          (static_cast<float> (iz) + hash_lane (identity, 1)) * cell_z);
        if (!owns_point (at))
          continue;
        const proportion_t along_x = x_of (at) / width;
        const proportion_t along_z = z_of (at) / depth;
        const noise_signal_t grouping =
          0.6f * periodic_noise (
                   along_x, along_z, broad_laps, m_ctx.seed ^ 0x60b1u) +
          0.4f *
            periodic_noise (along_x, along_z, fine_laps, m_ctx.seed ^ 0x7c3au);
        const scale_factor_t cluster =
          0.12f * scale_factor[one] +
          quantity_cast<scale_factor> (quantity_cast<dimensionless> (
            1.6f * band (0.30f * noise_signal[one],
                         0.75f * noise_signal[one],
                         grouping)));
        const scale_factor_t whole = 1.0f * scale_factor[one];
        if (odds >= quantity_cast<probability> (boulder_cell_odds *
                                                std::min (whole, cluster)))
          continue;

        const StoneGround ground = read_ground (at);
        if (ground.elevation < m_ctx.sea_level ||
            ground.home > 0.02f * proportion[one] ||
            ground.trail > boulder_trail_tread ||
            ground.water_depth > 0.6f * u::m)
          continue;
        const Rockiness rock = stone_rockiness (
          ground,
          uphill_steepness (ground, at),
          quantity_cast<proportion> (
            meters_t (ground.elevation - m_ctx.sea_level) / m_ctx.land_relief));
        if (odds >=
            quantity_cast<probability> (
              boulder_cell_odds * std::min (whole,
                                            quantity_cast<scale_factor> (
                                              quantity_cast<dimensionless> (
                                                rock.total * cluster)))))
          continue;

        const meters_t radius = stone_radius (identity, rock);
        const StoneFootprint footprint = footprint_at (
          ground, at, radius, boulder_tau * hash_lane (identity, 3));
        if (!footprint.clear)
          continue;
        accept_site (
          stone_site (at,
                      stone_centre_height (footprint.settled, radius),
                      ground,
                      radius,
                      identity));

        if (radius < 0.6f * u::m)
          continue;
        const int satellites = static_cast<int> (
          hash_lane (identity, 7) * 3.99f *
          std::min (1.0f, (radius / (1.2f * u::m)).numerical_value_in (one)));
        for (int k = 0; k < satellites; ++k) {
          const std::uint32_t child =
            lattice_hash (identity,
                          static_cast<std::uint32_t> (k + 1),
                          m_ctx.seed ^ 0x5a7e111u);
          const meters_t small =
            radius * (0.18f + 0.27f * hash_lane (child, 0));
          const radians_t angle = boulder_tau * hash_lane (child, 1);
          const meters_t reach_sat = 0.95f * radius + 0.6f * small;
          const plan_position_t beside_at = plan_position (
            wrapped (x_of (at) + reach_sat * cr::cos (radians_value (angle)) +
                       width,
                     width),
            wrapped (z_of (at) + reach_sat * cr::sin (radians_value (angle)) +
                       depth,
                     depth));
          const StoneGround beside = read_ground (beside_at);
          if (beside.elevation < m_ctx.sea_level ||
              beside.home > 0.02f * proportion[one] ||
              beside.trail > boulder_trail_tread)
            continue;
          const StoneFootprint under = footprint_at (
            beside, beside_at, small, boulder_tau * hash_lane (child, 2));
          if (!under.clear)
            continue;
          accept_site (stone_site (beside_at,
                                   stone_centre_height (under.settled, small),
                                   beside,
                                   small,
                                   child));
        }
      }
    }

    if (const auto river_it = m_river_tiles.find (tile_key (wx_tile, wz_tile));
        river_it != m_river_tiles.end ()) {
      for (const BoulderSite& site : river_it->second)
        accept_site (site);
    } else if (const auto reaches_it =
                 m_tile_reaches.find (tile_key (wx_tile, wz_tile));
               reaches_it != m_tile_reaches.end ()) {
      const RiverStones tile_river = plan_river_stones_for_reaches (
        generated, m_ctx.seed ^ 0x51e7u, reaches_it->second);
      for (const BoulderSite& site : tile_river.sites)
        if (owns_point (plan (site.centre)))
          accept_site (site);
    }
  }

  void BoulderLandscape::begin_streaming (render::Renderer& renderer,
                                          const BoulderStreamContext& ctx,
                                          const position_t& focus,
                                          mov::TrunkField& trunk_field) {
    MOPPE_PROFILE_ZONE ("BoulderLandscape::begin_streaming");
    m_streaming = true;
    m_ctx = ctx;
    m_tile_reaches.clear ();
    m_resident_tiles.clear ();
    m_physics_tiles.clear ();
    m_colliders.clear ();
    m_boulder_count = 0;
    if (!ctx.generated)
      return;
    const terrain::TerrainDomain& domain = ctx.generated->surface ().domain ();
    const meters_t width = domain.period_x ();
    const meters_t depth = domain.period_z ();
    m_period = spatial_extent_in_metres (
      Vec3 (meters_value (width), 0.0f, meters_value (depth)));
    m_tiles_x =
      std::max (1,
                static_cast<int> (std::ceil (
                  (width / boulder_tile_target).numerical_value_in (one))));
    m_tiles_z =
      std::max (1,
                static_cast<int> (std::ceil (
                  (depth / boulder_tile_target).numerical_value_in (one))));
    const meters_t tile_w = width / static_cast<float> (m_tiles_x);
    const meters_t tile_d = depth / static_cast<float> (m_tiles_z);
    if (m_river_tiles.empty ()) {
      constexpr meters_t reach_margin = 36.0f * u::m;
      const plan_extent_t period = plan_extent (width, depth);
      const auto& reaches = ctx.generated->rivers ().reaches;
      for (std::size_t r = 0; r < reaches.size (); ++r) {
        const auto& pts = reaches[r].alignment.points;
        if (pts.size () < 2)
          continue;
        const auto rid = static_cast<std::uint32_t> (r);
        for (std::size_t i = 1; i < pts.size (); ++i) {
          const plan_position_t a = pts[i - 1].place;
          const plan_position_t b =
            terrain::nearest_image (pts[i].place, a, period);
          const meters_t x0 = std::min (x_of (a), x_of (b)) - reach_margin;
          const meters_t x1 = std::max (x_of (a), x_of (b)) + reach_margin;
          const meters_t z0 = std::min (z_of (a), z_of (b)) - reach_margin;
          const meters_t z1 = std::max (z_of (a), z_of (b)) + reach_margin;
          const int tx0 = static_cast<int> (
            std::floor ((x0 / tile_w).numerical_value_in (one)));
          const int tx1 = std::min (tx0 + m_tiles_x - 1,
                                    static_cast<int> (std::floor (
                                      (x1 / tile_w).numerical_value_in (one))));
          const int tz0 = static_cast<int> (
            std::floor ((z0 / tile_d).numerical_value_in (one)));
          const int tz1 = std::min (tz0 + m_tiles_z - 1,
                                    static_cast<int> (std::floor (
                                      (z1 / tile_d).numerical_value_in (one))));
          for (int tz = tz0; tz <= tz1; ++tz) {
            const int wz = terrain::wrap_index (tz, m_tiles_z);
            for (int tx = tx0; tx <= tx1; ++tx) {
              const int wx = terrain::wrap_index (tx, m_tiles_x);
              auto& bucket = m_tile_reaches[tile_key (wx, wz)];
              if (bucket.empty () || bucket.back () != rid)
                bucket.push_back (rid);
            }
          }
        }
      }
    }
    renderer.begin_boulder_tiles (m_period, m_tiles_x, m_tiles_z);
    const plan_position_t at = plan (focus);
    const int cx =
      terrain::wrap_index (static_cast<int> (std::floor (
                             (x_of (at) / tile_w).numerical_value_in (one))),
                           m_tiles_x);
    const int cz =
      terrain::wrap_index (static_cast<int> (std::floor (
                             (z_of (at) / tile_d).numerical_value_in (one))),
                           m_tiles_z);
    const int rx = std::min (
      m_tiles_x / 2,
      static_cast<int> (std::ceil (
        (boulder_visual_load_radius / tile_w).numerical_value_in (one))));
    const int rz = std::min (
      m_tiles_z / 2,
      static_cast<int> (std::ceil (
        (boulder_visual_load_radius / tile_d).numerical_value_in (one))));
    const square_meters_t vis_r2 =
      boulder_visual_load_radius * boulder_visual_load_radius;
    const square_meters_t phys_r2 =
      boulder_physics_load_radius * boulder_physics_load_radius;

    struct Job {
      int wx = 0;
      int wz = 0;
      bool want_physics = false;
      square_meters_t dist2 {};
    };
    std::vector<Job> jobs;
    std::unordered_set<std::uint64_t> seen;
    for (int dz = -rz; dz <= rz; ++dz) {
      for (int dx = -rx; dx <= rx; ++dx) {
        const int wx = terrain::wrap_index (cx + dx, m_tiles_x);
        const int wz = terrain::wrap_index (cz + dz, m_tiles_z);
        if (!seen.insert (tile_key (wx, wz)).second)
          continue;
        const meters_t ox = static_cast<float> (dx) * tile_w;
        const meters_t oz = static_cast<float> (dz) * tile_d;
        const square_meters_t d2 = ox * ox + oz * oz;
        if (d2 > vis_r2)
          continue;
        jobs.push_back ({ wx, wz, d2 <= phys_r2, d2 });
      }
    }
    std::ranges::sort (
      jobs, [] (const Job& a, const Job& b) { return a.dist2 < b.dist2; });

    const auto fine_snap =
      m_ctx.fine_terrain ? m_ctx.fine_terrain->snapshot () : nullptr;
    std::vector<std::vector<render::BoulderInstance>> tile_insts (jobs.size ());
    std::vector<std::vector<mov::Trunk>> tile_colls (jobs.size ());
    parallel_for (jobs.size (), 1, [&] (std::size_t begin, std::size_t end) {
      for (std::size_t i = begin; i < end; ++i)
        plan_tile (jobs[i].wx,
                   jobs[i].wz,
                   tile_insts[i],
                   jobs[i].want_physics ? &tile_colls[i] : nullptr,
                   fine_snap.get ());
    });
    for (std::size_t i = 0; i < jobs.size (); ++i) {
      const Job& job = jobs[i];
      const std::uint64_t key = tile_key (job.wx, job.wz);
      renderer.set_boulder_tile (job.wx, job.wz, tile_insts[i]);
      const auto n = static_cast<std::uint32_t> (tile_insts[i].size ());
      m_resident_tiles[key] = {
        n, tile_is_fine (job.wx, job.wz, fine_snap.get ())
      };
      m_boulder_count += n;
      if (job.want_physics) {
        trunk_field.set_tile_trunks (trunk_tile_key (job.wx, job.wz),
                                     tile_colls[i]);
        m_physics_tiles.insert (key);
      }
    }
    std::cerr << "moppe: streaming boulders: primed "
              << m_resident_tiles.size () << " tiles (" << m_boulder_count
              << " rocks, " << m_physics_tiles.size () << " physics tiles)\n";
  }

  void BoulderLandscape::update_streaming (render::Renderer& renderer,
                                           const position_t& visual_focus,
                                           const position_t& physics_focus,
                                           mov::TrunkField& trunk_field,
                                           bool teleport_cut) {
    if (!m_streaming || !m_ctx.generated || m_tiles_x <= 0 || m_tiles_z <= 0)
      return;
    const meters_t width = extent_value (m_period)[0] * u::m;
    const meters_t depth = extent_value (m_period)[2] * u::m;
    const meters_t tile_w = width / static_cast<float> (m_tiles_x);
    const meters_t tile_d = depth / static_cast<float> (m_tiles_z);
    const auto tile_coord = [&] (const position_t& pos) -> std::pair<int, int> {
      const plan_position_t at = plan (pos);
      const int x =
        terrain::wrap_index (static_cast<int> (std::floor (
                               (x_of (at) / tile_w).numerical_value_in (one))),
                             m_tiles_x);
      const int z =
        terrain::wrap_index (static_cast<int> (std::floor (
                               (z_of (at) / tile_d).numerical_value_in (one))),
                             m_tiles_z);
      return { x, z };
    };
    const auto [vcx, vcz] = tile_coord (visual_focus);
    const auto [pcx, pcz] = tile_coord (physics_focus);
    const auto dist2_from = [&] (int wx, int wz, int cx, int cz) {
      const meters_t dx =
        static_cast<float> (boulder_tile_delta (wx, cx, m_tiles_x)) * tile_w;
      const meters_t dz =
        static_cast<float> (boulder_tile_delta (wz, cz, m_tiles_z)) * tile_d;
      return dx * dx + dz * dz;
    };
    const square_meters_t vis_evict_r2 =
      boulder_visual_evict_radius * boulder_visual_evict_radius;
    const square_meters_t phys_evict_r2 =
      boulder_physics_evict_radius * boulder_physics_evict_radius;

    for (auto it = m_resident_tiles.begin (); it != m_resident_tiles.end ();) {
      const int wx = static_cast<int> (it->first >> 32);
      const int wz = static_cast<int> (static_cast<std::uint32_t> (it->first));
      if (dist2_from (wx, wz, vcx, vcz) > vis_evict_r2) {
        m_boulder_count -= it->second.rock_count;
        renderer.evict_boulder_tile (wx, wz);
        it = m_resident_tiles.erase (it);
      } else {
        ++it;
      }
    }
    for (auto it = m_physics_tiles.begin (); it != m_physics_tiles.end ();) {
      const int wx = static_cast<int> (*it >> 32);
      const int wz = static_cast<int> (static_cast<std::uint32_t> (*it));
      if (dist2_from (wx, wz, pcx, pcz) > phys_evict_r2) {
        trunk_field.evict_tile_trunks (trunk_tile_key (wx, wz));
        it = m_physics_tiles.erase (it);
      } else {
        ++it;
      }
    }

    struct StreamJob {
      int wx = 0;
      int wz = 0;
      bool need_visual = false;
      bool need_physics = false;
      square_meters_t dist2 {};
    };
    std::unordered_map<std::uint64_t, std::size_t> job_index;
    std::vector<StreamJob> jobs;
    const auto add_job = [&] (int wx,
                              int wz,
                              bool need_visual,
                              bool need_physics,
                              square_meters_t d2) {
      const std::uint64_t key = tile_key (wx, wz);
      const auto [it, inserted] = job_index.emplace (key, jobs.size ());
      if (inserted) {
        jobs.push_back ({ wx, wz, need_visual, need_physics, d2 });
      } else {
        StreamJob& job = jobs[it->second];
        job.need_visual = job.need_visual || need_visual;
        job.need_physics = job.need_physics || need_physics;
        job.dist2 = std::min (job.dist2, d2);
      }
    };

    const int vrx = std::min (
      m_tiles_x / 2,
      static_cast<int> (std::ceil (
        (boulder_visual_load_radius / tile_w).numerical_value_in (one))));
    const int vrz = std::min (
      m_tiles_z / 2,
      static_cast<int> (std::ceil (
        (boulder_visual_load_radius / tile_d).numerical_value_in (one))));
    const auto fine_snap =
      m_ctx.fine_terrain ? m_ctx.fine_terrain->snapshot () : nullptr;
    const square_meters_t vis_load_r2 =
      boulder_visual_load_radius * boulder_visual_load_radius;
    const square_meters_t tele_r2 =
      boulder_teleport_prime_radius * boulder_teleport_prime_radius;
    for (int dz = -vrz; dz <= vrz; ++dz) {
      for (int dx = -vrx; dx <= vrx; ++dx) {
        const meters_t ox = static_cast<float> (dx) * tile_w;
        const meters_t oz = static_cast<float> (dz) * tile_d;
        const square_meters_t d2 = ox * ox + oz * oz;
        if (d2 > vis_load_r2)
          continue;
        const int wx = terrain::wrap_index (vcx + dx, m_tiles_x);
        const int wz = terrain::wrap_index (vcz + dz, m_tiles_z);
        const std::uint64_t key = tile_key (wx, wz);
        const auto res = m_resident_tiles.find (key);
        const bool is_fine =
          fine_snap && tile_is_fine (wx, wz, fine_snap.get ());
        if (res == m_resident_tiles.end () ||
            (is_fine && !res->second.fine_snapped))
          add_job (wx, wz, true, false, d2);
      }
    }

    const int prx = std::min (
      m_tiles_x / 2,
      static_cast<int> (std::ceil (
        (boulder_physics_load_radius / tile_w).numerical_value_in (one))));
    const int prz = std::min (
      m_tiles_z / 2,
      static_cast<int> (std::ceil (
        (boulder_physics_load_radius / tile_d).numerical_value_in (one))));
    const square_meters_t phys_load_r2 =
      boulder_physics_load_radius * boulder_physics_load_radius;
    for (int dz = -prz; dz <= prz; ++dz) {
      for (int dx = -prx; dx <= prx; ++dx) {
        const meters_t ox = static_cast<float> (dx) * tile_w;
        const meters_t oz = static_cast<float> (dz) * tile_d;
        const square_meters_t d2 = ox * ox + oz * oz;
        if (d2 > phys_load_r2)
          continue;
        const int wx = terrain::wrap_index (pcx + dx, m_tiles_x);
        const int wz = terrain::wrap_index (pcz + dz, m_tiles_z);
        const std::uint64_t key = tile_key (wx, wz);
        const auto res = m_resident_tiles.find (key);
        const bool is_fine =
          fine_snap && tile_is_fine (wx, wz, fine_snap.get ());
        const bool resnap = res != m_resident_tiles.end () && is_fine &&
                            !res->second.fine_snapped;
        if (!m_physics_tiles.contains (key) || resnap)
          add_job (wx, wz, resnap, true, d2);
      }
    }
    if (jobs.empty ())
      return;

    std::ranges::sort (jobs, [] (const StreamJob& a, const StreamJob& b) {
      if (a.need_physics != b.need_physics)
        return a.need_physics > b.need_physics;
      return a.dist2 < b.dist2;
    });
    // Colliders in the focus tile and its neighbours must be ready now.
    // The outer collision ring is lookahead; spread it across frames along
    // with visual tiles. Teleports still prime the full collision ring.
    const square_meters_t adjacent_r2 = tile_w * tile_w + tile_d * tile_d;
    std::size_t run_count = 0;
    constexpr std::size_t normal_budget = 2;
    for (const StreamJob& job : jobs) {
      const bool urgent =
        job.need_physics && (teleport_cut || job.dist2 <= adjacent_r2);
      if (run_count >= normal_budget && !urgent &&
          !(teleport_cut && job.dist2 <= tele_r2))
        break;
      ++run_count;
    }
    jobs.resize (run_count);

    std::vector<std::vector<render::BoulderInstance>> tile_insts (jobs.size ());
    std::vector<std::vector<mov::Trunk>> tile_colls (jobs.size ());
    if (jobs.size () >= 2) {
      parallel_for (jobs.size (), 1, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t i = begin; i < end; ++i)
          plan_tile (jobs[i].wx,
                     jobs[i].wz,
                     tile_insts[i],
                     jobs[i].need_physics ? &tile_colls[i] : nullptr,
                     fine_snap.get ());
      });
    } else {
      for (std::size_t i = 0; i < jobs.size (); ++i)
        plan_tile (jobs[i].wx,
                   jobs[i].wz,
                   tile_insts[i],
                   jobs[i].need_physics ? &tile_colls[i] : nullptr,
                   fine_snap.get ());
    }

    for (std::size_t i = 0; i < jobs.size (); ++i) {
      const StreamJob& job = jobs[i];
      const std::uint64_t key = tile_key (job.wx, job.wz);
      const bool is_fine =
        fine_snap && tile_is_fine (job.wx, job.wz, fine_snap.get ());
      if (job.need_visual) {
        if (const auto prev = m_resident_tiles.find (key);
            prev != m_resident_tiles.end ())
          m_boulder_count -= prev->second.rock_count;
        renderer.set_boulder_tile (job.wx, job.wz, tile_insts[i]);
        const auto n = static_cast<std::uint32_t> (tile_insts[i].size ());
        m_resident_tiles[key] = { n, is_fine };
        m_boulder_count += n;
      }
      if (job.need_physics) {
        trunk_field.set_tile_trunks (trunk_tile_key (job.wx, job.wz),
                                     tile_colls[i]);
        m_physics_tiles.insert (key);
      }
    }
  }

  void BoulderLandscape::draw (render::Renderer& renderer) const {
    if (m_boulder_count || m_streaming)
      renderer.draw_boulders ();
  }
}
