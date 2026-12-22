#ifndef MOPPE_GAME_FOREST_RECRUITMENT_HH
#define MOPPE_GAME_FOREST_RECRUITMENT_HH

#include <moppe/correct_math.hh>
#include <moppe/game/forest_plan.hh>
#include <moppe/gfx/signal.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace moppe::game::woodland {
  // Marginal woodland stays sparse while the best spruce habitat can
  // form a closed stand. Spacing sets the physical upper bound.
  constexpr scale_factor_t proposal_scale_min = 0.55f * scale_factor[one];
  constexpr scale_factor_t proposal_scale_max = 0.95f * scale_factor[one];
  // The hard core's radius, as a share of the planting spacing.
  constexpr scale_factor_t exclusion_ratio = 0.40f * scale_factor[one];

  constexpr scale_factor_t fell_shrink = 0.30f * scale_factor[one];

  enum class Origin : std::uint8_t { canopy, pioneer, snag, orchard };

  // One contender before spacing removes its lower-priority neighbours.
  // The streaming grid keeps its network ID separately. The global plan
  // only needs the deterministic hash lanes.
  struct Candidate {
    meters_t x {};
    meters_t z {};
    map::ForestCover cover {};
    map::SurfaceMoisture moisture {};
    proportion_t grove {};
    Origin origin = Origin::canopy;
    map::SpruceAbundance spruce {};
    map::PineAbundance pine {};
    map::BirchAbundance birch {};
    map::MountainBirchAbundance fell {};
    map::SphagnumAbundance bog {};
    map::StandRecovery recovery {};
    proportion_t priority {};
    std::uint32_t identity = 0;
  };

  inline bool precedes (const Candidate& a, const Candidate& b) {
    return a.priority < b.priority ||
           (a.priority == b.priority && a.identity < b.identity);
  }

  // A uniform draw from [0, 1) off one of a site's hash lanes.
  inline proportion_t draw (std::uint32_t identity, std::uint32_t lane) {
    return hash_lane (identity, lane) * proportion[one];
  }

  inline std::uint32_t grove_laps (meters_t extent, meters_t patch) {
    return std::max<std::uint32_t> (
      1,
      static_cast<std::uint32_t> (
        std::round ((extent / patch).numerical_value_in (one))));
  }

  inline proportion_t wetness (map::SurfaceMoisture moisture) {
    return band (0.30f * map::surface_moisture[one],
                 0.70f * map::surface_moisture[one],
                 moisture);
  }

  // Where birch may dominate: a coherent field of patches from roughly
  // eighty to two hundred metres across, so birches arrive as groves
  // rather than as a sprinkle through the spruce.
  struct Groves {
    meters_t width;
    meters_t depth;
    std::uint32_t seed;
    std::uint32_t laps_x = grove_laps (width, 200.0f * u::m);
    std::uint32_t laps_z = grove_laps (depth, 80.0f * u::m);

    proportion_t operator() (meters_t x, meters_t z) const {
      const proportion_t along_x = x / width;
      const proportion_t along_z = z / depth;
      const noise_signal_t field =
        0.65f * periodic_noise (along_x, along_z, laps_x, seed ^ 0x5b1e) +
        0.35f * periodic_noise (along_x, along_z, laps_z, seed ^ 0x8c3d);
      return band (0.54f * noise_signal[one], 0.68f * noise_signal[one], field);
    }
  };

  inline proportion_t soil_suitability (map::BedrockExposure bedrock,
                                        map::AlvarAbundance alvar,
                                        const terrain::TerrainNormal& normal) {
    const proportion_t rock_clear =
      1.0f * proportion[one] - band (0.08f * map::bedrock_exposure[one],
                                     0.24f * map::bedrock_exposure[one],
                                     bedrock);
    const proportion_t alvar_clear =
      1.0f * proportion[one] - 0.90f * band (0.26f * map::alvar_abundance[one],
                                             0.62f * map::alvar_abundance[one],
                                             alvar);
    const proportion_t flat =
      std::clamp (
        static_cast<float> (normal.numerical_value_in (one)[1]), 0.0f, 1.0f) *
      proportion[one];
    const proportion_t slope_clear =
      band (0.80f * proportion[one], 0.90f * proportion[one], flat);
    return rock_clear.numerical_value_in (one) *
           alvar_clear.numerical_value_in (one) *
           slope_clear.numerical_value_in (one) * proportion[one];
  }

  // Probe the trunk and the rim of the root plate. Only the sampler knows
  // whether ground and water can share an interpolation stencil.
  inline bool roots_dry (meters_t x, meters_t z, const auto& depth_at) {
    constexpr meters_t root_plate = 1.6f * u::m;
    constexpr terrain::ElevationChange wet_depth =
      0.02f * terrain::surface_elevation[u::m];
    constexpr std::array<std::array<float, 2>, 7> probes { {
      { 0.0f, 0.0f },
      { 1.0f, 0.0f },
      { 0.5f, 0.866f },
      { -0.5f, 0.866f },
      { -1.0f, 0.0f },
      { -0.5f, -0.866f },
      { 0.5f, -0.866f },
    } };

    for (const auto& [dx, dz] : probes)
      if (depth_at (x + root_plate * dx, z + root_plate * dz) > wet_depth)
        return false;
    return true;
  }

  // The distant canopy integrates these same populations over a cell.
  // Nearby trees instead draw a single winner and compete for spacing.
  inline proportion_t canopy_population (map::ForestCover cover,
                                         proportion_t substrate) {
    return band (0.08f * map::forest_cover[one],
                 0.62f * map::forest_cover[one],
                 cover)
             .numerical_value_in (one) *
           substrate.numerical_value_in (one) * proportion[one];
  }

  inline proportion_t off_routes (map::TrailInfluence trail,
                                  map::HomeBaseInfluence home) {
    return std::clamp ((1.0f - trail.numerical_value_in (one)) *
                         (1.0f - home.numerical_value_in (one)),
                       0.0f,
                       1.0f) *
           proportion[one];
  }

  inline proportion_t open_population (map::PineAbundance pine,
                                       map::MountainBirchAbundance fell,
                                       proportion_t unrouted,
                                       proportion_t substrate) {
    return (0.34f * pine.numerical_value_in (one) +
            0.32f * fell.numerical_value_in (one)) *
           unrouted.numerical_value_in (one) *
           substrate.numerical_value_in (one) * proportion[one];
  }

  constexpr proportion_t pioneer_limit = 0.22f * proportion[one];

  inline proportion_t pioneer_population (proportion_t grove,
                                          map::SurfaceMoisture moisture,
                                          map::TreeHabitat trees,
                                          proportion_t unrouted,
                                          proportion_t substrate) {
    const auto habitat = band (
      0.25f * map::tree_habitat[one], 0.60f * map::tree_habitat[one], trees);
    return pioneer_limit.numerical_value_in (one) *
           grove.numerical_value_in (one) *
           wetness (moisture).numerical_value_in (one) *
           habitat.numerical_value_in (one) *
           unrouted.numerical_value_in (one) *
           substrate.numerical_value_in (one) * proportion[one];
  }

  inline probability_t birch_probability (map::ForestCover cover,
                                          proportion_t grove,
                                          map::SurfaceMoisture moisture) {
    const proportion_t edge =
      1.0f * proportion[one] - band (0.15f * map::forest_cover[one],
                                     0.55f * map::forest_cover[one],
                                     cover);
    return (0.03f +
            grove.numerical_value_in (one) *
              (0.30f + 0.70f * std::max (edge, 0.8f * wetness (moisture))
                                 .numerical_value_in (one))) *
           probability[one];
  }

  inline scale_factor_t recovery_scale (map::StandRecovery recovery) {
    return std::lerp (0.45f,
                      1.0f,
                      band (0.0f * map::stand_recovery[one],
                            0.3f * map::stand_recovery[one],
                            recovery)
                        .numerical_value_in (one)) *
           scale_factor[one];
  }

  inline probability_t planting_chance (proportion_t population) {
    const scale_factor_t proposal_scale =
      std::lerp (proposal_scale_min.numerical_value_in (one),
                 proposal_scale_max.numerical_value_in (one),
                 population.numerical_value_in (one)) *
      scale_factor[one];
    return population.numerical_value_in (one) *
           proposal_scale.numerical_value_in (one) * probability[one];
  }

  // Proposal positions and terrain storage differ between a global bake
  // and a live tile. Keep field lookups lazy so an early rejection costs
  // neither the noise evaluation nor all of the canopy reads.
  inline std::optional<Candidate> recruit (meters_t x,
                                           meters_t z,
                                           std::uint32_t identity,
                                           proportion_t plant_draw,
                                           proportion_t substrate,
                                           const Groves& groves,
                                           const auto& sample,
                                           const auto& dry) {
    if (substrate <= 0.01f * proportion[one])
      return {};
    const map::ForestCover cover = sample (map::forest_cover);
    proportion_t population = canopy_population (cover, substrate);
    // Pine and the fell birch stand open where they hold the ground --
    // over the lichen, on the bog, along the treeline -- so they come
    // up at a population of their own, low enough to ride between.
    const map::PineAbundance pine = sample (map::pine_abundance);
    const map::MountainBirchAbundance fell =
      sample (map::mountain_birch_abundance);
    // On a burn the stand the fire killed still stands as snags, as
    // thick as it grew, and falls over the decades after: most of it
    // is down in thirty years and nearly all in a century.
    const map::BurnRecency burn = sample (map::burn_recency);
    const bool burnt = burn > 1e-6f * map::burn_recency[one];
    const age_t since_fire =
      (burnt ? -12.0f * cr::log (burn.numerical_value_in (one))
             : std::numeric_limits<float>::infinity ()) *
      age[astronomy::Julian_year];
    const proportion_t snag_population =
      (burnt ? 0.42f *
                 cr::exp ((-since_fire / (30.0f * age[astronomy::Julian_year]))
                            .numerical_value_in (one)) *
                 substrate.numerical_value_in (one)
             : 0.0f) *
      proportion[one];
    // Away from the trails and the home base: what a route leaves open.
    std::optional<proportion_t> routes;
    const auto unrouted = [&] {
      if (!routes)
        routes = off_routes (sample (map::trail_influence),
                             sample (map::home_base_influence));
      return *routes;
    };
    const proportion_t open =
      (pine != 0.0f * map::pine_abundance[one] ||
       fell != 0.0f * map::mountain_birch_abundance[one])
        ? open_population (pine, fell, unrouted (), substrate)
        : 0.0f * proportion[one];
    // Inside a birch grove, wet open ground adds at most 0.22 to
    // population before snags; reject early when even that ceiling
    // cannot beat the planting draw.
    const proportion_t upper_population = std::min (
      std::max ({ population, open, pioneer_limit }) + snag_population,
      1.0f * proportion[one]);
    if (plant_draw.numerical_value_in (one) >
        planting_chance (upper_population).numerical_value_in (one))
      return {};

    const proportion_t grove = groves (x, z);
    // Inside a birch grove, wet open ground carries a sparse stand of
    // its own: spread-out birches over a meadow the spruce never
    // reaches. Only the spruce mosaic is waived; habitat, routes, and
    // settlements still keep their ground clear.
    map::SurfaceMoisture moisture = 0.0f * map::surface_moisture[one];
    bool pioneer = false;
    if (grove > 0.0f * proportion[one]) {
      moisture = sample (map::surface_moisture);
      const auto birches = pioneer_population (
        grove, moisture, sample (map::tree_habitat), unrouted (), substrate);
      pioneer = birches > population;
      population = std::max (population, birches);
    }
    if (open > population) {
      population = open;
      pioneer = false;
    }
    const proportion_t pre_snag = population;
    population =
      std::min (population + snag_population, 1.0f * proportion[one]);
    const probability_t planted = planting_chance (population);
    if ((cover < 0.06f * map::forest_cover[one] &&
         population <= 0.0f * proportion[one]) ||
        plant_draw.numerical_value_in (one) >
          planted.numerical_value_in (one) ||
        !dry ())
      return {};
    const bool snag = draw (identity, 11) *
                        (pre_snag + snag_population).numerical_value_in (one) <
                      snag_population;

    return Candidate { .x = x,
                       .z = z,
                       .cover = cover,
                       .moisture = moisture,
                       .grove = grove,
                       .origin = snag      ? Origin::snag
                                 : pioneer ? Origin::pioneer
                                           : Origin::canopy,
                       .spruce = sample (map::spruce_abundance),
                       .pine = pine,
                       .birch = sample (map::birch_abundance),
                       .fell = fell,
                       .bog = sample (map::sphagnum_abundance),
                       .recovery = sample (map::stand_recovery),
                       .priority = draw (identity, 3),
                       .identity = identity };
  }

  // Young trees under and beside the canopy. They come up wherever light
  // reaches the ground: thickest in the strip a road opens, along the
  // margins of a stand, and here and there in the gaps inside one. They
  // stand in thickets with room to see between, not as an even hedge.
  struct Understorey {
    static constexpr std::uint32_t proposals = 3;
    // Nothing grows up into a mature stem.
    static constexpr meters_t stem_room = 1.15f * u::m;
    static constexpr meters_t thicket = 19.0f * u::m;

    static proportion_t roadside (meters_t margin) {
      return band (0.7f * u::m, 2.2f * u::m, margin) -
             0.55f * band (6.0f * u::m, 10.5f * u::m, margin);
    }

    static proportion_t population (map::ForestCover cover,
                                    proportion_t substrate,
                                    proportion_t roadside,
                                    noise_signal_t thickets) {
      constexpr proportion_t whole = 1.0f * proportion[one];
      const proportion_t stand = band (
        0.05f * map::forest_cover[one], 0.34f * map::forest_cover[one], cover);
      const proportion_t shade = band (
        0.34f * map::forest_cover[one], 0.62f * map::forest_cover[one], cover);
      const proportion_t light =
        std::max (0.40f * whole - 0.23f * shade, 0.62f * roadside);
      const proportion_t clump =
        0.30f * whole + 1.25f * band (0.36f * noise_signal[one],
                                      0.62f * noise_signal[one],
                                      thickets);
      return std::min (
        whole, quantity_cast<proportion> (stand * light * clump * substrate));
    }
  };

  // Trees the wind has taken, lying where they fell. One storm lays its
  // trees the same way, more or less, and a trunk that snapped leaves its
  // stump standing at the foot.
  struct Deadwood {
    static constexpr meters_t storm = 260.0f * u::m;
    static constexpr meters_t collider = 1.6f * u::m;

    static proportion_t population (map::ForestCover cover,
                                    proportion_t substrate) {
      return quantity_cast<proportion> (0.24f * substrate *
                                        band (0.16f * map::forest_cover[one],
                                              0.46f * map::forest_cover[one],
                                              cover));
    }

    static heading_t fall (noise_signal_t storm, std::uint32_t identity) {
      return (12.0f * storm.numerical_value_in (one) +
              1.5f * (draw (identity, 6) - draw (identity, 7))
                       .numerical_value_in (one)) *
             heading[u::rad];
    }
  };

  // What a young tree is and how tall it has grown. Spruce waits in the
  // shade; birch and pine need the open strip by the road.
  void sprout (ForestForm& form,
               meters_t& height,
               meters_t& crown_radius,
               map::SpruceAbundance spruce,
               map::PineAbundance pine,
               map::BirchAbundance birch,
               proportion_t roadside,
               std::uint32_t identity);

  TreeSizeFactor size_for_age (ForestAge age, std::uint32_t identity);

  // Assign species, age and stature to a wild tree after the spacing test.
  void mature (ForestSite& site,
               const Candidate& candidate,
               bool recent_cut = false);
}

#endif
