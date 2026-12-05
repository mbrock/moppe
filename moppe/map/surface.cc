#include <moppe/correct_math.hh>
#include <moppe/environment.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/map/surface.hh>

#include <moppe/parallel.hh>
#include <moppe/profile.hh>
#include <moppe/spatial/bundle_operations.hh>
#include <moppe/spatial/bundle_storage.hh>
#include <moppe/terrain/domain_storage.hh>
#include <moppe/terrain/glacial.hh>
#include <moppe/terrain/lithology.hh>
#include <moppe/terrain/river.hh>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <ranges>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace moppe::map {
  // ---- Geometry ----

  namespace {
    // How far the broad support plane reaches, as a step across the lattice.
    // This is the one place the metre radius meets the sample spacing.
    struct SnowSupportStencil {
      int dx;
      int dz;
    };

    SnowSupportStencil
    snow_support_stencil (const terrain::TerrainDomain& domain) {
      constexpr meters_t support_radius = 24.0f * u::m;
      const auto cells = [] (meters_t radius, meters_t spacing) {
        return std::max (
          1,
          static_cast<int> (std::lround (
            (radius / spacing).numerical_value_in (mp_units::one))));
      };
      return {
        .dx = cells (support_radius, domain.spacing_x ()),
        .dz = cells (support_radius, domain.spacing_z ()),
      };
    }

    // The broad plane the snow rests on: a weighted average of the normals
    // one stencil step away, which is a coarser reading of the ground than
    // the lighting normal at a single cell.
    SurfaceNormal snow_support_normal (const SurfaceGeometry& geometry,
                                       const SnowSupportStencil& stencil,
                                       terrain::TerrainIndex site) {
      const terrain::TerrainDomain& domain = geometry.domain ();
      const auto sample = [&] (int dx, int dz) {
        return spatial::get<terrain::terrain_normal> (
          geometry[domain.shifted (site, dx, dz)]);
      };
      SurfaceNormal support = sample (0, 0) * 4.0f;
      support += (sample (-stencil.dx, 0) + sample (stencil.dx, 0) +
                  sample (0, -stencil.dz) + sample (0, stencil.dz)) *
                 2.0f;
      support +=
        sample (-stencil.dx, -stencil.dz) + sample (stencil.dx, -stencil.dz) +
        sample (-stencil.dx, stencil.dz) + sample (stencil.dx, stencil.dz);
      return support / support.magnitude ();
    }

    void populate_snow_support (SurfaceGeometry& geometry) {
      MOPPE_PROFILE_ZONE ("surface.populate_snow_support");
      const SnowSupportStencil stencil =
        snow_support_stencil (geometry.domain ());
      // Snow answers to how level that broad plane lies, which is the plane
      // projected onto the vertical -- the same reading the habitat rule
      // takes of the ground itself.
      const auto world_up = Vec3 (0.0f, 1.0f, 0.0f) * one;
      constexpr auto level_ground = terrain::terrain_normal[one];
      spatial::for_each_site (geometry, [&] (const auto& site) {
        const SurfaceNormal support =
          snow_support_normal (geometry, stencil, site.index ());
        const auto levelness = std::clamp (
          dot (support, world_up), 0.0f * level_ground, 1.0f * level_ground);
        spatial::get<snow_support> (site) = levelness.magnitude ();
      });
    }

    void recompute_surface_normals (SurfaceGeometry& geometry) {
      MOPPE_PROFILE_ZONE ("map::recompute_normals");
      const terrain::TerrainDomain& domain = geometry.domain ();
      std::ranges::fill (spatial::get<terrain::terrain_normal> (geometry),
                         Vec3 (0, 0, 0) *
                           terrain::terrain_normal[mp_units::one]);

      // One lattice step in world space, read once for the whole sweep
      // rather than per corner.
      const meters_t step_x = domain.spacing_x ();
      const meters_t step_z = domain.spacing_z ();

      // A cell corner as a place in the world. The elevation is read at the
      // wrapped position, but the horizontal coordinate does not wrap: a face
      // spanning the seam has to stay continuous, or its normal would fold
      // back on itself there.
      const auto corner = [&] (terrain::TerrainIndex site, int dx, int dz) {
        const meters_t along_x =
          step_x * static_cast<float> (static_cast<int> (site.column) + dx);
        const meters_t along_z =
          step_z * static_cast<float> (static_cast<int> (site.row) + dz);
        const SurfaceElevation height =
          spatial::get<terrain::surface_elevation> (
            geometry[domain.shifted (site, dx, dz)]);
        return terrain::at_elevation (plan_position (along_x, along_z), height);
      };

      // The normal of the triangle spanned by two corners and the origin.
      // Crossing two edges of a surface gives a vector along its normal whose
      // length is twice the triangle's area, so dividing by its own magnitude
      // is what leaves a direction and nothing else.
      const auto facet = [&] (terrain::TerrainIndex site,
                              const position_t& origin,
                              int dx1,
                              int dz1,
                              int dx2,
                              int dz2) -> SurfaceNormal {
        const auto spanned = cross (corner (site, dx1, dz1) - origin,
                                    corner (site, dx2, dz2) - origin);
        return spanned / spanned.magnitude () *
               terrain::terrain_normal[mp_units::one];
      };

      const auto add = [&] (terrain::TerrainIndex site,
                            int dx,
                            int dz,
                            const SurfaceNormal& face) {
        spatial::get<terrain::terrain_normal> (
          geometry[domain.shifted (site, dx, dz)]) += face;
      };

      // Each site owns the cell reaching one step further along both axes,
      // split into two triangles whose normals every touched corner
      // accumulates. A corner shared by several faces ends up holding their
      // sum, which points along the average of the surface there.
      for (const terrain::TerrainIndex site : spatial::sites (geometry)) {
        const position_t origin = corner (site, 0, 0);
        const SurfaceNormal left = facet (site, origin, 0, 1, 1, 1);
        const SurfaceNormal right = facet (site, origin, 1, 1, 1, 0);
        add (site, 0, 0, left);
        add (site, 0, 1, left);
        add (site, 1, 1, left);
        add (site, 0, 0, right);
        add (site, 1, 0, right);
        add (site, 1, 1, right);
      }

      // Those sums carry the faces' areas as their length; only the direction
      // is wanted, so each is divided by its own magnitude.
      for (SurfaceNormal& value :
           spatial::get<terrain::terrain_normal> (geometry))
        value = value / value.magnitude ();
    }
  }

  SurfaceNormal ground_normal_at (const SurfaceGeometry& surface,
                                  const position_t& at) {
    if (!spatial::get<terrain::terrain_normal> (surface).empty ())
      return spatial::sample<terrain::terrain_normal> (surface, at);
    const auto& d = surface.domain ();
    const auto& h = spatial::get<terrain::surface_elevation> (surface);
    return spatial::sample_field (d, at, [&] (terrain::TerrainIndex site) {
      const auto centre = h[d.offset (site)];
      const auto edge = [&] (int x, int z) {
        return displacement (
          Vec3 (meters_value (x * d.spacing_x ()),
                (h[d.offset (d.shifted (site, x, z))] - centre)
                  .numerical_value_in (u::m),
                meters_value (z * d.spacing_z ())));
      };
      const std::array edges { edge (0, 1),  edge (1, 1),   edge (1, 0),
                               edge (0, -1), edge (-1, -1), edge (-1, 0) };
      SurfaceNormal sum {};
      for (unsigned i = 0; i < edges.size (); ++i) {
        auto face = cross (edges[i], edges[(i + 1) % edges.size ()]);
        sum += face / face.magnitude () * terrain::terrain_normal[one];
      }
      return sum / sum.magnitude ();
    });
  }

  void rebuild_geometry (SurfaceGeometry& geometry) {
    MOPPE_PROFILE_ZONE ("map::rebuild_geometry");
    recompute_surface_normals (geometry);
    populate_snow_support (geometry);
  }

  // ---- Generation ----

  namespace {
    constexpr auto coastline = 0.4f * terrain::continent_shape[one];
    constexpr meters_t initial_land_relief = 20.0f * u::m;
    constexpr meters_t initial_bathymetric_relief = 240.0f * u::m;
    constexpr auto maximum_uplift_m_per_year =
      0.001f * u::m / moppe::astronomy::Julian_year;

    void reset_material_history (SurfaceGeometry& surface) {
      std::ranges::fill (spatial::get<terrain::sediment_thickness> (surface),
                         0.0f * terrain::sediment_thickness[u::m]);
      std::ranges::fill (spatial::get<eroded_surface_material> (surface),
                         0.0f * eroded_surface_material[u::m]);
      std::ranges::fill (spatial::get<deposited_surface_material> (surface),
                         0.0f * deposited_surface_material[u::m]);
    }

    // The solver answers in linear buffers, so this is where those meet the
    // surface's typed columns. The geological material histories deliberately
    // exclude the later trail earthwork pass.
    void
    set_evolution_result (SurfaceGeometry& surface,
                          const terrain::StreamPowerEvolutionResult& result) {
      const terrain::TerrainDomain& domain = surface.domain ();
      for (const terrain::TerrainIndex site : spatial::sites (surface)) {
        const std::size_t offset = domain.offset (site);
        const auto row = surface[site];
        spatial::get<terrain::surface_elevation> (surface[site]) =
          result.heights[offset];
        spatial::get<terrain::sediment_thickness> (row) =
          result.sediment_thickness[offset];
        spatial::get<eroded_surface_material> (row) +=
          result.eroded_thickness[offset].numerical_value_in (u::m) *
          eroded_surface_material[u::m];
        spatial::get<deposited_surface_material> (row) +=
          result.deposited_thickness[offset].numerical_value_in (u::m) *
          deposited_surface_material[u::m];
      }
    }
  }

  std::vector<meters_per_julian_year_t>
  initialize_terrain (SurfaceGeometry& surface,
                      terrain::Seed seed,
                      meters_t water_datum,
                      const terrain::GeologicalProgress& progress) {
    MOPPE_PROFILE_ZONE ("terrain.initialize");
    terrain::GeologicalSections geology =
      terrain::generate_geology (surface.domain (), seed, progress);
    std::vector<meters_per_julian_year_t> uplift;
    uplift.reserve (geology.size ());
    for (const terrain::TerrainIndex site : spatial::sites (surface)) {
      const auto ground = geology[site];
      const auto land =
        spatial::get<terrain::continent_shape> (ground) - coastline;
      const meters_t relief = land < 0.0f * terrain::continent_shape[one]
                                ? initial_bathymetric_relief
                                : initial_land_relief;
      spatial::get<terrain::surface_elevation> (surface[site]) =
        terrain::surface_elevation_point (water_datum + relief * land);
      uplift.push_back (spatial::get<terrain::uplift_weight> (ground) *
                        maximum_uplift_m_per_year);
    }
    reset_material_history (surface);
    return uplift;
  }

  terrain::StreamPowerEvolutionReport
  evolve_terrain (SurfaceGeometry& surface,
                  std::span<const meters_per_julian_year_t> uplift,
                  const terrain::StreamPowerEvolution& parameters,
                  const terrain::StreamPowerProgress& progress) {
    MOPPE_PROFILE_ZONE ("terrain.evolve");
    const auto& initial_sediment =
      spatial::get<terrain::sediment_thickness> (surface);
    terrain::StreamPowerEvolutionResult result = terrain::evolve_stream_power (
      surface, uplift, parameters, progress, {}, initial_sediment);
    set_evolution_result (surface, result);
    return result.report;
  }

  terrain::ChannelFormationResult
  form_river_channels (SurfaceGeometry& surface,
                       meters_t water_datum,
                       const terrain::ChannelFormation& parameters) {
    MOPPE_PROFILE_ZONE ("terrain.form_channels");
    const auto env_enabled = [] (const char* name) {
      const char* value = moppe::environment (name);
      return value && *value && std::string_view (value) != "0";
    };
    const terrain::TerrainDomain& domain = surface.domain ();
    const bool macro_world =
      std::max (domain.period_x (), domain.period_z ()) > 10000.0f * u::m;
    const bool skip_all = env_enabled ("MOPPE_NO_SCULPT");
    const bool skip_glacial =
      skip_all || env_enabled ("MOPPE_NO_GLACIAL") ||
      (macro_world && !env_enabled ("MOPPE_FORCE_GLACIAL_SCULPT"));
    const bool skip_channels = skip_all || env_enabled ("MOPPE_NO_CHANNELS");
    // First analyze pre-glacial drainage and carve Scandinavian glacial
    // U-troughs (grading the main stem smoothly from highlands to sea while
    // leaving side tributaries perched as hanging-valley waterfalls), alpine
    // cirques, and cold-based vidda shelves.
    const terrain::SurfaceElevation sea_level =
      terrain::surface_elevation_point (water_datum);
    if (!skip_glacial) {
      const terrain::FloodField pre_flood =
        terrain::analyze_standing_water (surface, sea_level);
      const terrain::LakeCensus pre_lakes = terrain::census_lakes (pre_flood);
      const terrain::DrainageGraph pre_drainage =
        terrain::analyze_wet_drainage (pre_flood, pre_lakes);
      const terrain::RiverNetwork pre_rivers = terrain::extract_river_network (
        pre_flood,
        pre_lakes,
        pre_drainage,
        terrain::analyze_fractional_drainage (pre_flood, pre_lakes),
        terrain::visible_river_minimum_area ());
      const terrain::GlacialSculptingResult glacial =
        terrain::sculpt_glacial_valleys (
          surface, pre_flood, pre_lakes, pre_drainage, pre_rivers, sea_level);
      if (glacial.troughs > 0 || glacial.snowfields > 0 || glacial.horns > 0 ||
          glacial.cirques > 0) {
        const terrain::TerrainDomain& domain = surface.domain ();
        for (const terrain::TerrainIndex site : spatial::sites (surface)) {
          const std::size_t offset = domain.offset (site);
          const meters_t change =
            quantity_cast<isq::length> (glacial.change[offset]);
          const terrain::SedimentThickness outwash = glacial.outwash[offset];
          if (change == 0.0f * u::m &&
              outwash == 0.0f * terrain::sediment_thickness[u::m])
            continue;
          const auto row = surface[site];
          if (change != 0.0f * u::m) {
            spatial::get<terrain::surface_elevation> (row) =
              glacial.heights[offset];
            auto& sediment = spatial::get<terrain::sediment_thickness> (row);
            if (change < 0.0f * u::m) {
              sediment = std::max (
                sediment + quantity_cast<terrain::sediment_thickness> (change),
                0.0f * terrain::sediment_thickness[u::m]);
              spatial::get<eroded_surface_material> (row) +=
                quantity_cast<eroded_surface_material> (-change);
            }
          }
          if (outwash > 0.0f * terrain::sediment_thickness[u::m]) {
            auto& sediment = spatial::get<terrain::sediment_thickness> (row);
            if (sediment < outwash) {
              const meters_t added =
                quantity_cast<isq::length> (outwash - sediment);
              sediment = outwash;
              spatial::get<deposited_surface_material> (row) +=
                quantity_cast<deposited_surface_material> (added);
            }
          }
        }
      }
    }

    // Re-analyze hydrology on the glaciated relief and carve the post-glacial
    // navigable river beds, plunge pools, and submarine estuaries.
    if (skip_channels)
      return {};
    const terrain::FloodField flood =
      terrain::analyze_standing_water (surface, sea_level);
    const terrain::LakeCensus lakes = terrain::census_lakes (flood);
    const terrain::DrainageGraph drainage =
      terrain::analyze_wet_drainage (flood, lakes);
    const terrain::RiverNetwork rivers = terrain::extract_river_network (
      flood,
      lakes,
      drainage,
      terrain::analyze_fractional_drainage (flood, lakes),
      terrain::visible_river_minimum_area ());
    terrain::ChannelFormationResult result = terrain::form_channels (
      surface, flood, lakes, drainage, rivers, parameters);
    for (const terrain::TerrainIndex site : spatial::sites (surface)) {
      const std::size_t offset = domain.offset (site);
      const meters_t change =
        quantity_cast<isq::length> (result.change[offset]);
      if (change == 0.0f * u::m)
        continue;
      const auto row = surface[site];
      spatial::get<terrain::surface_elevation> (row) = result.heights[offset];
      // What a river lays down is loose; what it cuts, it cuts from the
      // loose cover first.
      auto& sediment = spatial::get<terrain::sediment_thickness> (row);
      if (change > 0.0f * u::m) {
        sediment += quantity_cast<terrain::sediment_thickness> (change);
        spatial::get<deposited_surface_material> (row) +=
          quantity_cast<deposited_surface_material> (change);
      } else {
        sediment = std::max (
          sediment + quantity_cast<terrain::sediment_thickness> (change),
          0.0f * terrain::sediment_thickness[u::m]);
        spatial::get<eroded_surface_material> (row) +=
          quantity_cast<eroded_surface_material> (-change);
      }
    }
    return result;
  }

  terrain::RoadFormationResult
  form_terrain_roads (SurfaceGeometry& surface,
                      terrain::RoadNetwork& roads,
                      const terrain::FloodField& flood,
                      const terrain::DrainageGraph& drainage,
                      const terrain::RoadFormation& parameters) {
    MOPPE_PROFILE_ZONE ("terrain.form_roads");
    terrain::RoadFormationResult result =
      terrain::form_roads (surface.domain (),
                           spatial::get<terrain::surface_elevation> (surface),
                           roads,
                           flood,
                           drainage,
                           parameters);
    const terrain::TerrainDomain& domain = surface.domain ();
    for (const terrain::TerrainIndex site : spatial::sites (surface)) {
      const std::size_t offset = domain.offset (site);
      const meters_t change =
        quantity_cast<isq::length> (result.change[offset]);
      if (change == 0.0f * u::m)
        continue;
      const auto row = surface[site];
      spatial::get<terrain::surface_elevation> (row) = result.heights[offset];
      // A cutting bares what lay under the cover; an embankment is made
      // ground.
      auto& sediment = spatial::get<terrain::sediment_thickness> (row);
      if (change > 0.0f * u::m) {
        sediment += quantity_cast<terrain::sediment_thickness> (change);
        spatial::get<deposited_surface_material> (row) +=
          quantity_cast<deposited_surface_material> (change);
      } else {
        sediment = std::max (
          sediment + quantity_cast<terrain::sediment_thickness> (change),
          0.0f * terrain::sediment_thickness[u::m]);
        spatial::get<eroded_surface_material> (row) +=
          quantity_cast<eroded_surface_material> (-change);
      }
    }
    return result;
  }

  terrain::TrailNetwork
  form_terrain_trails (SurfaceGeometry& surface,
                       const terrain::TrailFormation& parameters) {
    MOPPE_PROFILE_ZONE ("terrain.form_trails");
    const terrain::TerrainDomain& domain = surface.domain ();
    // On macro worlds (> 10 km), coarse lattice spacing is wider than a
    // footpath and the regional road network already provides formed ways;
    // keep the trailhead and painted path without bulldozing a multi-cell
    // terrace into the coarse elevation field.
    if (std::max (domain.period_x (), domain.period_z ()) > 10000.0f * u::m)
      return terrain::analyze_trail_network (surface, parameters);
    terrain::TrailFormationResult result =
      terrain::form_trails (surface, parameters);
    for (const terrain::TerrainIndex site : spatial::sites (surface)) {
      const SurfaceElevation formed = result.heights[domain.offset (site)];
      auto& elevation =
        spatial::get<terrain::surface_elevation> (surface[site]);
      elevation = formed;
    }
    return std::move (result.network);
  }

  // ---- Readings ----

  namespace {
    // Quantities of one spec are ordered, so the percentile never has to
    // leave the column's own type: nth_element compares them directly and
    // the scale that comes back divides its own readings.
    template <typename Values>
    auto robust_positive_scale (const Values& values) {
      using Value = std::ranges::range_value_t<Values>;
      constexpr Value zero {};
      std::vector<Value> positive;
      positive.reserve (values.size () / 8);
      for (const Value value : values)
        if (value > zero)
          positive.push_back (value);
      if (positive.empty ())
        return 1.0f * Value::reference;
      const std::size_t rank = positive.size () * 49 / 50;
      std::nth_element (
        positive.begin (), positive.begin () + rank, positive.end ());
      return std::max (positive[rank], 1e-6f * Value::reference);
    }
  }

  GeologyMaterials analyze_geology_materials (const SurfaceGeometry& geometry) {
    const auto& eroded = spatial::get<eroded_surface_material> (geometry);
    const auto& deposited = spatial::get<deposited_surface_material> (geometry);
    const auto eroded_scale = robust_positive_scale (eroded);
    const auto deposited_scale = robust_positive_scale (deposited);
    GeologyMaterials values (geometry.domain ());
    for (const terrain::TerrainIndex site : spatial::sites (geometry)) {
      const auto ground = geometry[site];
      const auto reading = values[site];
      // A reading over the scale drawn from its own column is a ratio, and a
      // ratio of two like quantities has no unit to speak of.
      const auto share = [] (auto value, auto scale) {
        return std::clamp (
          (value / scale).numerical_value_in (mp_units::one), 0.0f, 1.0f);
      };
      spatial::get<erosion_exposure> (reading) =
        share (spatial::get<eroded_surface_material> (ground), eroded_scale) *
        erosion_exposure[one];
      spatial::get<deposition_cover> (reading) =
        share (spatial::get<deposited_surface_material> (ground),
               deposited_scale) *
        deposition_cover[one];
    }
    return values;
  }

  namespace {
    template <typename Body>
    void parallel_sites (const terrain::TerrainDomain& domain, Body body) {
      parallel_for (domain.size (), 8192, [&] (size_t begin, size_t end) {
        for (size_t i = begin; i < end; ++i)
          body (domain.index (i));
      });
    }

    // A field smoothed over about RADIUS on the world torus: two passes of
    // a box along each axis, which is close to a tent of twice the radius.
    // A plant answers to a stand's ground, not a sample's, so vegetation
    // reads the ground through this rather than cell by cell.
    template <typename Value>
    spatial::LargeVector<Value>
    smoothed (spatial::LargeVector<Value> field,
              spatial::LargeVector<proportion_t>& scratch,
              const terrain::TerrainDomain& domain,
              meters_t radius) {
      static_assert (sizeof (Value) == sizeof (float) &&
                     alignof (Value) == alignof (float));
      const int width = static_cast<int> (domain.width ());
      const int height = static_cast<int> (domain.height ());
      const auto cells = [] (meters_t reach, meters_t spacing) {
        return std::max (1,
                         static_cast<int> (std::lround (
                           (reach / spacing).numerical_value_in (one))));
      };
      const int rx = cells (radius, domain.spacing_x ());
      const int rz = cells (radius, domain.spacing_z ());
      if (scratch.size () != field.size ())
        scratch.resize (field.size ());
      const scale_factor_t wx =
        (1.0f / static_cast<float> (2 * rx + 1)) * scale_factor[one];
      const scale_factor_t wz =
        (1.0f / static_cast<float> (2 * rz + 1)) * scale_factor[one];
      auto* field_raw = reinterpret_cast<float*> (field.data ());
      auto* scratch_raw = reinterpret_cast<float*> (scratch.data ());
      for (int twice = 0; twice < 2; ++twice) {
        parallel_for (height, 16, [&] (size_t begin, size_t end) {
          detail::box_blur_horizontal_rows (field_raw,
                                            scratch_raw,
                                            width,
                                            rx,
                                            wx.numerical_value_in (one),
                                            begin,
                                            end);
        });
        // Adjacent columns travel together. Even at 4096 samples the
        // vertical pass reads whole cache lines and keeps each column's
        // running sum in exactly the order used by the serial filter.
        constexpr size_t tile = 64;
        parallel_for (
          (width + tile - 1) / tile, 2, [&] (size_t begin, size_t end) {
            for (size_t block = begin; block < end; ++block) {
              const size_t x = block * tile;
              const size_t lanes = std::min (tile, size_t (width) - x);
              detail::box_blur_vertical_tile (scratch_raw,
                                              field_raw,
                                              width,
                                              height,
                                              rz,
                                              wz.numerical_value_in (one),
                                              x,
                                              lanes);
            }
          });
      }
      return field;
    }

    // Value noise of OCTAVES octaves from PATCHES a lap, 0 to 1. The
    // octaves' weights are the noise's own arithmetic.
    noise_signal_t layered_noise (terrain::TerrainDomain::LapPosition where,
                                  std::uint32_t patches,
                                  std::uint32_t seed,
                                  std::uint32_t octaves = 4) {
      noise_signal_t sum = 0.0f * noise_signal[one];
      scale_factor_t amplitude = 1.0f * scale_factor[one];
      scale_factor_t norm = 0.0f * scale_factor[one];
      for (std::uint32_t octave = 0; octave < octaves; ++octave) {
        sum +=
          amplitude.numerical_value_in (one) *
          periodic_noise (
            where.along_x, where.along_z, patches << octave, seed + octave);
        norm += amplitude;
        amplitude = amplitude * 0.5f;
      }
      return sum / norm.numerical_value_in (one);
    }

    std::array<noise_signal_t, 4>
    layered_noise_row4 (std::array<proportion_t, 4> along_x,
                        proportion_t along_z,
                        std::uint32_t patches,
                        std::uint32_t seed,
                        std::uint32_t octaves = 4) {
      std::array<noise_signal_t, 4> sum {};
      scale_factor_t amplitude = 1.0f * scale_factor[one];
      scale_factor_t norm = 0.0f * scale_factor[one];
      for (std::uint32_t octave = 0; octave < octaves; ++octave) {
        const auto sample = periodic_noise_row4 (
          along_x, along_z, patches << octave, seed + octave);
        const auto weight = amplitude.numerical_value_in (one);
        for (std::size_t lane = 0; lane < 4; ++lane)
          sum[lane] += weight * sample[lane];
        norm += amplitude;
        amplitude = amplitude * 0.5f;
      }
      const auto denom = norm.numerical_value_in (one);
      for (std::size_t lane = 0; lane < 4; ++lane)
        sum[lane] = sum[lane] / denom;
      return sum;
    }

    // What the plants read of a site is a share of it, none to all, and so
    // is each tolerance and claim made from those.
    constexpr auto part = proportion[one];
    constexpr proportion_t whole = 1.0f * part;

    // Shares multiplied are a soft "and": a share of a share, which is
    // still a share.
    template <typename Product>
    proportion_t together (Product product) {
      return quantity_cast<proportion> (product);
    }

    proportion_t
    rises (proportion_t edge0, proportion_t edge1, proportion_t value) {
      return band (edge0, edge1, value);
    }

    proportion_t
    falls (proportion_t edge0, proportion_t edge1, proportion_t value) {
      return whole - band (edge0, edge1, value);
    }

    // The hidden quantities at one place, each 0 to 1, as the plants read
    // them: a stand's worth of ground, not a sample's.
    struct Site {
      proportion_t wet;       // soil water: the wetness index, smoothed
      proportion_t dry;       // share of the stand that is dry
      proportion_t soaked;    // share of the stand that is soaked
      proportion_t thin;      // share of the stand with bedrock within a span
      proportion_t peat;      // share of the stand under deep wet soil
      proportion_t poor;      // thin and dry together: sand and rock
      proportion_t level;     // flat enough to hold water
      proportion_t limestone; // on the limestone sheet
      proportion_t cold;      // height, north aspect, and frost hollows
      proportion_t exposure;  // ridges and high ground, open to the wind
      proportion_t grazed;    // cropped by the beasts of a place still lived in
      proportion_t recovery;  // come back since last opened, 0 to the old stand
      proportion_t burnt;     // how recently fire went over it
      proportion_t spring;    // fed by a spring at the limestone's foot
      proportion_t rock;      // the basement scoured bare
    };

    // How far each tree has come back on ground that was opened: birch
    // first, from seed blown in the next spring; the fell birch, which
    // sprouts again from its stump; pine, whose seed wants the bare
    // mineral soil a fire leaves; spruce last, in the shade of the others.
    // Grazing keeps all of them off.
    proportion_t
    returned (const Site& at, proportion_t early, proportion_t late) {
      return together (rises (early, late, at.recovery) *
                       falls (0.15f * part, 0.75f * part, at.grazed));
    }

    // A species' tolerance of a site, 0 to 1. Each curve is wide where the
    // species will grow at all; where it wins is decided by competition.
    struct Species {
      // How hard it pushes the others out where both grow.
      scale_factor_t strength;
      proportion_t (*tolerance) (const Site&, proportion_t light);
      std::uint32_t lane;
    };

    // Trees. Spruce shades out everything where the soil is deep and damp
    // and the summer long enough; pine grows almost anywhere below the
    // fjäll but wins only where the others cannot, on dry sand and rock
    // and in the bog; birch grows wherever it is not too dry or cold and
    // wins at the edges; the fell birch holds the treeline.
    constexpr Species canopy[] = {
      { 1.00f * scale_factor[one],
        [] (const Site& at, proportion_t) {
          return together (rises (0.20f * part, 0.65f * part, whole - at.thin) *
                           rises (0.08f * part, 0.18f * part, at.wet) *
                           falls (0.45f * part, 0.75f * part, at.wet) *
                           falls (0.30f * part, 0.55f * part, at.cold) *
                           falls (0.30f * part, 0.80f * part, at.peat) *
                           (whole - 0.85f * at.poor) *
                           (whole - together (0.6f * at.limestone * at.thin)) *
                           returned (at, 0.30f * part, 0.75f * part));
        },
        0x5b1ceU },
      { 0.80f * scale_factor[one],
        [] (const Site& at, proportion_t) {
          const proportion_t poor =
            std::max (at.poor, rises (0.20f * part, 0.60f * part, at.peat));
          return together (falls (0.55f * part, 0.80f * part, at.cold) *
                           (0.40f * part + 0.60f * poor) *
                           returned (at, 0.06f * part, 0.30f * part) *
                           (whole + 0.5f * at.burnt));
        },
        0x9a1e5U },
      { 0.52f * scale_factor[one],
        [] (const Site& at, proportion_t) {
          return together (0.9f * falls (0.45f * part, 0.75f * part, at.cold) *
                           rises (0.05f * part, 0.14f * part, at.wet) *
                           falls (0.50f * part, 0.90f * part, at.peat) *
                           (whole - 0.6f * at.poor) *
                           returned (at, 0.01f * part, 0.08f * part));
        },
        0xb12c4U },
      { 0.95f * scale_factor[one],
        [] (const Site& at, proportion_t) {
          return together (rises (0.25f * part, 0.50f * part, at.cold) *
                           falls (0.65f * part, 0.85f * part, at.cold) *
                           (whole - 0.5f * at.exposure) *
                           falls (0.6f * part, 0.95f * part, at.soaked) *
                           returned (at, 0.02f * part, 0.12f * part));
        },
        0x3f3b1U },
    };
    // How much light each tree's canopy takes from the ground.
    constexpr proportion_t canopy_shade[] = {
      0.90f * part, 0.40f * part, 0.55f * part, 0.45f * part
    };

    // The field layer, in the light the trees leave.
    constexpr Species field[] = {
      // Reindeer lichen: dry, thin, acid ground in good light.
      { 0.75f * scale_factor[one],
        [] (const Site& at, proportion_t light) {
          return together (at.poor * (whole - 0.85f * at.limestone) *
                           rises (0.30f * part, 0.65f * part, light) *
                           rises (0.15f * part, 0.50f * part, at.recovery));
        },
        0x11c4e5U },
      // Heather and crowberry: open, poor, acid ground, and the wind.
      { 0.85f * scale_factor[one],
        [] (const Site& at, proportion_t light) {
          return together (
            rises (0.45f * part, 0.75f * part, light) *
            falls (0.30f * part, 0.55f * part, at.wet) *
            (whole - 0.7f * at.limestone) *
            (0.35f * part +
             0.65f * std::max ({ at.thin,
                                 at.exposure,
                                 rises (0.4f * part, 0.7f * part, at.cold),
                                 together (at.grazed * (whole - at.wet)) })) *
            rises (0.04f * part, 0.15f * part, at.recovery));
        },
        0x4ea74U },
      // Bilberry: the half-shade of the conifers, damp acid humus.
      { 0.70f * scale_factor[one],
        [] (const Site& at, proportion_t light) {
          return together (rises (0.08f * part, 0.25f * part, light) *
                           falls (0.55f * part, 0.85f * part, light) *
                           rises (0.08f * part, 0.18f * part, at.wet) *
                           falls (0.45f * part, 0.70f * part, at.wet) *
                           (whole - 0.6f * at.limestone) *
                           falls (0.82f * part, 1.0f * part, at.cold) *
                           rises (0.08f * part, 0.35f * part, at.recovery));
        },
        0xb1bb3U },
      // Sphagnum: level ground the water cannot leave. It grows its own
      // ground, so once it is there little else holds.
      { 1.25f * scale_factor[one],
        [] (const Site& at, proportion_t light) {
          return together (
            at.level *
            std::max (rises (0.20f * part, 0.50f * part, at.soaked),
                      rises (0.25f * part, 0.60f * part, at.peat)) *
            rises (0.20f * part, 0.50f * part, light) *
            std::max (whole - at.limestone, at.peat) *
            (whole - 0.8f * at.spring));
        },
        0x5a6c1U },
      // Dwarf birch: cold, damp, open ground of the fjäll.
      { 0.90f * scale_factor[one],
        [] (const Site& at, proportion_t light) {
          return together (rises (0.40f * part, 0.70f * part, at.cold) *
                           rises (0.12f * part, 0.28f * part, at.wet) *
                           rises (0.40f * part, 0.70f * part, light));
        },
        0xdb1c7U },
      // Sedge: the wet margins in the open.
      { 0.75f * scale_factor[one],
        [] (const Site& at, proportion_t light) {
          return together (rises (0.15f * part, 0.45f * part, at.soaked) *
                           rises (0.40f * part, 0.70f * part, light));
        },
        0x5ed6eU },
      // The alvar's short turf on bare limestone, which drains through its
      // karst.
      { 0.92f * scale_factor[one],
        [] (const Site& at, proportion_t light) {
          return together (at.limestone *
                           rises (0.42f * part, 0.62f * part, at.thin) *
                           rises (0.25f * part, 0.50f * part, at.dry) *
                           falls (0.15f * part, 0.45f * part, at.soaked) *
                           rises (0.40f * part, 0.70f * part, light) *
                           falls (0.70f * part, 0.90f * part, at.cold));
        },
        0xa17a2U },
      // Fireweed: the ground something has just opened -- a burn, a felled
      // verge, a pasture let go -- in the light, until the birch closes over
      // it; the beasts eat it where they still graze.
      { 1.10f * scale_factor[one],
        [] (const Site& at, proportion_t light) {
          return together (falls (0.12f * part, 0.35f * part, at.recovery) *
                           rises (0.35f * part, 0.65f * part, light) *
                           rises (0.06f * part, 0.16f * part, at.wet) *
                           falls (0.55f * part, 0.85f * part, at.wet) *
                           falls (0.60f * part, 0.85f * part, at.cold) *
                           (whole - 0.85f * at.grazed) *
                           (0.6f * part + 0.4f * at.burnt));
        },
        0xf13e7dU },
      // The spring fen: hard water seeping out of the limestone's foot
      // keeps the ground soaked and rich all year, which suits brown moss,
      // sedge, and marsh marigold and starves the sphagnum.
      { 1.30f * scale_factor[one],
        [] (const Site& at, proportion_t light) {
          return together (rises (0.12f * part, 0.45f * part, at.spring) *
                           rises (0.20f * part, 0.50f * part, light) *
                           falls (0.75f * part, 0.95f * part, at.cold));
        },
        0x5f1e9eU },
      // Grass and herbs: deep, moist, fertile soil in the light, and the
      // grazed turf of a pasture. Not stored: the ground draws turf
      // wherever nothing else holds it.
      { 0.90f * scale_factor[one],
        [] (const Site& at, proportion_t light) {
          return together (rises (0.25f * part, 0.70f * part, whole - at.thin) *
                           rises (0.08f * part, 0.22f * part, at.wet) *
                           falls (0.50f * part, 0.80f * part, at.wet) *
                           rises (0.30f * part, 0.60f * part, light) *
                           falls (0.60f * part, 0.85f * part, at.cold) *
                           (whole + 0.4f * at.grazed));
        },
        0x9a55eU },
    };

    // Competition: each species' claim is its tolerance times its strength,
    // a little frayed by chance (where seed happened to land and take), and
    // the claims share the ground in proportion to their cubes, so the
    // strongest dominates without the others vanishing at its edge. What a
    // species holds is its share times how well it grows there.
    template <std::size_t N>
    std::array<proportion_t, N>
    compete (const std::array<proportion_t, N>& tolerance,
             const Species (&species)[N],
             const std::array<scale_factor_t, N>& chance) {
      // A claim is a cube: it is weighed only against the others' claims.
      const auto claim_of = [&] (std::size_t s) {
        const auto c = tolerance[s] * species[s].strength * chance[s];
        return c * c * c;
      };
      using Claim = decltype (claim_of (0));
      std::array<Claim, N> claim {};
      Claim total = 1e-6f * Claim::reference;
      for (std::size_t s = 0; s < N; ++s) {
        claim[s] = claim_of (s);
        total += claim[s];
      }
      std::array<proportion_t, N> held {};
      for (std::size_t s = 0; s < N; ++s)
        held[s] = together (claim[s] / total * tolerance[s]);
      return held;
    }

    Site site_from_context (const VegetationContext& context,
                            std::size_t i,
                            proportion_t limestone_val,
                            proportion_t rock_val,
                            proportion_t grazed,
                            proportion_t recovery,
                            proportion_t burnt) {
      const proportion_t fed = context.spring[i];
      return {
        .wet = context.wet[i],
        .dry = together (context.dry[i] * (whole - fed)),
        .soaked = context.soaked[i],
        .thin = context.thin[i],
        .peat = context.peat[i],
        .poor = band (0.44f * part,
                      0.60f * part,
                      0.5f * (context.thin[i] + context.dry[i])),
        .level = band (0.95f * part, 0.985f * part, context.up[i]),
        .limestone = limestone_val,
        .cold = context.cold[i],
        .exposure = context.exposure[i],
        .grazed = grazed,
        .recovery = recovery,
        .burnt = burnt,
        .spring = fed,
        .rock = rock_val,
      };
    }

    template <typename Reading>
    void write_species_abundances (
      const Reading& reading,
      const std::array<proportion_t, std::size (canopy)>& held,
      const std::array<proportion_t, std::size (field)>& ground) {
      using spatial::get;
      get<spruce_abundance> (reading) =
        quantity_cast<spruce_abundance> (held[0]);
      get<pine_abundance> (reading) = quantity_cast<pine_abundance> (held[1]);
      get<birch_abundance> (reading) = quantity_cast<birch_abundance> (held[2]);
      get<mountain_birch_abundance> (reading) =
        quantity_cast<mountain_birch_abundance> (held[3]);
      get<lichen_abundance> (reading) =
        quantity_cast<lichen_abundance> (ground[0]);
      get<heather_abundance> (reading) =
        quantity_cast<heather_abundance> (ground[1]);
      get<bilberry_abundance> (reading) =
        quantity_cast<bilberry_abundance> (ground[2]);
      get<sphagnum_abundance> (reading) =
        quantity_cast<sphagnum_abundance> (ground[3]);
      get<dwarf_birch_abundance> (reading) =
        quantity_cast<dwarf_birch_abundance> (ground[4]);
      get<sedge_abundance> (reading) =
        quantity_cast<sedge_abundance> (ground[5]);
      get<alvar_abundance> (reading) =
        quantity_cast<alvar_abundance> (ground[6]);
      get<fireweed_abundance> (reading) =
        quantity_cast<fireweed_abundance> (ground[7]);
      get<spring_fen_abundance> (reading) =
        quantity_cast<spring_fen_abundance> (ground[8]);
    }

    void evaluate_species_scalar (
      const VegetationContext& context,
      terrain::TerrainIndex site,
      const Site& at,
      proportion_t footing,
      std::array<proportion_t, std::size (canopy)>& out_held,
      std::array<proportion_t, std::size (field)>& out_ground) {
      const auto where = context.domain.lap_position (site);
      const auto chances = [&] (const auto& tolerances, const auto& species) {
        std::array<scale_factor_t,
                   std::extent_v<std::remove_reference_t<decltype (species)>>>
          chance {};
        for (std::size_t s = 0; s < chance.size (); ++s) {
          if (tolerances[s] == 0.0f * part) {
            chance[s] = 1.0f * scale_factor[one];
          } else {
            chance[s] =
              0.75f * scale_factor[one] +
              quantity_cast<scale_factor> (quantity_cast<dimensionless> (
                0.5f * layered_noise (where,
                                      context.chance_laps,
                                      context.seed ^ species[s].lane,
                                      2)));
          }
        }
        return chance;
      };

      std::array<proportion_t, std::size (canopy)> trees {};
      for (std::size_t s = 0; s < trees.size (); ++s)
        // Only pine finds the cracks in bare rock.
        trees[s] = together (canopy[s].tolerance (at, whole) * footing *
                             (whole - (s == 1 ? 0.6f : 0.92f) * at.rock));
      out_held = compete (trees, canopy, chances (trees, canopy));
      proportion_t shade = 0.0f * part;
      for (std::size_t s = 0; s < out_held.size (); ++s)
        shade += together (canopy_shade[s] * out_held[s]);
      const proportion_t light = std::clamp (whole - shade, 0.0f * part, whole);

      std::array<proportion_t, std::size (field)> plants {};
      const proportion_t field_footing = std::max (footing, 0.3f * part);
      for (std::size_t s = 0; s < plants.size (); ++s)
        // Lichen takes the thin skin of soil in the rock's hollows.
        plants[s] = together (field[s].tolerance (at, light) * field_footing *
                              (whole - (s == 0 ? 0.25f : 0.85f) * at.rock));
      out_ground = compete (plants, field, chances (plants, field));
    }

    void evaluate_species_row4 (
      const VegetationContext& context,
      std::size_t row,
      std::size_t col,
      const std::array<bool, 4>& active,
      const std::array<Site, 4>& sites,
      const std::array<proportion_t, 4>& footings,
      std::array<std::array<proportion_t, std::size (canopy)>, 4>& out_held,
      std::array<std::array<proportion_t, std::size (field)>, 4>& out_ground) {
      constexpr std::size_t canopy_count = std::size (canopy);
      constexpr std::size_t field_count = std::size (field);
      const terrain::TerrainDomain& domain = context.domain;
      bool prepared = false;
      PeriodicRow4 row0 {}, row1 {};
      const auto ensure_rows = [&] () {
        if (prepared)
          return;
        const proportion_t along_z = domain.lap_position ({ col, row }).along_z;
        const std::array<proportion_t, 4> along_x {
          domain.lap_position ({ col + 0, row }).along_x,
          domain.lap_position ({ col + 1, row }).along_x,
          domain.lap_position ({ col + 2, row }).along_x,
          domain.lap_position ({ col + 3, row }).along_x,
        };
        row0 = prepare_periodic_row4 (along_x, along_z, context.chance_laps);
        row1 =
          prepare_periodic_row4 (along_x, along_z, context.chance_laps << 1);
        prepared = true;
      };
      const auto sample_chance4 = [&] (std::uint32_t lane) {
        ensure_rows ();
        const std::uint32_t species_seed = context.seed ^ lane;
        const auto n0 = sample_periodic_row4 (row0, species_seed);
        const auto n1 = sample_periodic_row4 (row1, species_seed + 1U);
        std::array<scale_factor_t, 4> out {};
        for (std::size_t k = 0; k < 4; ++k) {
          const noise_signal_t layered = (n0[k] + 0.5f * n1[k]) / 1.5f;
          out[k] = 0.75f * scale_factor[one] +
                   quantity_cast<scale_factor> (
                     quantity_cast<dimensionless> (0.5f * layered));
        }
        return out;
      };

      std::array<std::array<proportion_t, canopy_count>, 4> trees {};
      for (std::size_t k = 0; k < 4; ++k) {
        if (!active[k])
          continue;
        for (std::size_t s = 0; s < canopy_count; ++s)
          trees[k][s] =
            together (canopy[s].tolerance (sites[k], whole) * footings[k] *
                      (whole - (s == 1 ? 0.6f : 0.92f) * sites[k].rock));
      }
      std::array<std::array<scale_factor_t, canopy_count>, 4> tree_chance {};
      for (std::size_t s = 0; s < canopy_count; ++s) {
        const bool needed = (active[0] && trees[0][s] != 0.0f * part) ||
                            (active[1] && trees[1][s] != 0.0f * part) ||
                            (active[2] && trees[2][s] != 0.0f * part) ||
                            (active[3] && trees[3][s] != 0.0f * part);
        if (needed) {
          const auto c4 = sample_chance4 (canopy[s].lane);
          for (std::size_t k = 0; k < 4; ++k)
            tree_chance[k][s] = c4[k];
        } else {
          for (std::size_t k = 0; k < 4; ++k)
            tree_chance[k][s] = 1.0f * scale_factor[one];
        }
      }

      std::array<std::array<proportion_t, field_count>, 4> plants {};
      for (std::size_t k = 0; k < 4; ++k) {
        if (!active[k])
          continue;
        out_held[k] = compete (trees[k], canopy, tree_chance[k]);
        proportion_t shade = 0.0f * part;
        for (std::size_t s = 0; s < canopy_count; ++s)
          shade += together (canopy_shade[s] * out_held[k][s]);
        const proportion_t light =
          std::clamp (whole - shade, 0.0f * part, whole);
        const proportion_t field_footing = std::max (footings[k], 0.3f * part);
        for (std::size_t s = 0; s < field_count; ++s)
          plants[k][s] =
            together (field[s].tolerance (sites[k], light) * field_footing *
                      (whole - (s == 0 ? 0.25f : 0.85f) * sites[k].rock));
      }

      std::array<std::array<scale_factor_t, field_count>, 4> field_chance {};
      for (std::size_t s = 0; s < field_count; ++s) {
        const bool needed = (active[0] && plants[0][s] != 0.0f * part) ||
                            (active[1] && plants[1][s] != 0.0f * part) ||
                            (active[2] && plants[2][s] != 0.0f * part) ||
                            (active[3] && plants[3][s] != 0.0f * part);
        if (needed) {
          const auto c4 = sample_chance4 (field[s].lane);
          for (std::size_t k = 0; k < 4; ++k)
            field_chance[k][s] = c4[k];
        } else {
          for (std::size_t k = 0; k < 4; ++k)
            field_chance[k][s] = 1.0f * scale_factor[one];
        }
      }
      for (std::size_t k = 0; k < 4; ++k)
        if (active[k])
          out_ground[k] = compete (plants[k], field, field_chance[k]);
    }

    ForestCover compute_forest_cover_cell (TreeHabitat habitat_val,
                                           TrailInfluence trail_val,
                                           HomeBaseInfluence home_val,
                                           SpruceAbundance spruce_val,
                                           BirchAbundance birch_val,
                                           noise_signal_t stands,
                                           noise_signal_t breaks) {
      constexpr auto signal = noise_signal[one];
      const noise_signal_t mosaic = 0.72f * stands + 0.28f * breaks;
      const proportion_t habitable =
        cr::pow (habitat_val.numerical_value_in (one), 1.15f) * part;
      const noise_signal_t reluctant = 0.74f * signal;
      const noise_signal_t eager = 0.30f * signal;
      const noise_signal_t gate =
        reluctant + quantity_cast<noise_signal> (quantity_cast<dimensionless> (
                      (eager - reluctant) * habitable));
      const proportion_t seeded =
        band (gate - 0.085f * signal, gate + 0.085f * signal, mosaic);
      constexpr auto trail = map::trail_influence[one];
      const proportion_t route_clearance =
        whole - 0.96f * band (0.35f * trail, 0.65f * trail, trail_val);
      const proportion_t settled_clearance = whole - home_val;
      const proportion_t thickness = 0.45f * part + 0.55f * habitable;
      const proportion_t closing = spruce_val + 0.8f * birch_val;
      const proportion_t wanted =
        together (thickness * seeded * route_clearance * settled_clearance *
                  band (0.08f * part, 0.45f * part, closing));
      return quantity_cast<forest_cover> (
        std::clamp (wanted, 0.0f * part, whole));
    }
  }

  DisturbanceMap undisturbed (const terrain::TerrainDomain& domain) {
    DisturbanceMap values (domain);
    std::ranges::fill (spatial::get<stand_recovery> (values),
                       1.0f * stand_recovery[one]);
    return values;
  }

  VegetationContext
  prepare_vegetation_context (const SurfaceGeometry& geometry,
                              std::span<const terrain::SoilWetness> wetness,
                              meters_t water_level,
                              meters_t land_top,
                              std::uint32_t seed) {
    MOPPE_PROFILE_ZONE ("map::prepare_vegetation_context");
    if (wetness.size () != geometry.domain ().size ())
      throw std::invalid_argument ("Wetness does not share the surface domain");
    using spatial::get;
    using terrain::ElevationChange;
    const terrain::TerrainDomain& domain = geometry.domain ();
    const std::size_t count = domain.size ();
    const std::size_t width = domain.width ();
    const std::size_t height_rows = domain.height ();
    constexpr auto signal = noise_signal[one];

    const auto& sediment = get<terrain::sediment_thickness> (geometry);
    const auto& normals = get<terrain::terrain_normal> (geometry);
    const auto& elevation = get<terrain::surface_elevation> (geometry);
    spatial::LargeVector<ElevationChange> height (count);
    spatial::LargeVector<proportion_t> wet (count), thin (count), dry (count),
      soaked (count), peat (count), bare (count);
    // The ground normal's upward and southward lanes, each a share of its
    // unit length; a north face's southward share is negative.
    spatial::LargeVector<proportion_t> up (count), south (count);
    parallel_for (count, 8192, [&] (std::size_t begin, std::size_t end) {
      for (std::size_t i = begin; i < end; ++i) {
        const meters_t soil = sediment[i];
        wet[i] = wetness[i];
        // Under a span of soil a root reaches bedrock; over two and a half
        // metres of it the ground is peat if it is also wet.
        thin[i] = whole - band (0.15f * u::m, 0.60f * u::m, soil);
        bare[i] = whole - band (0.08f * u::m, 0.45f * u::m, soil);
        peat[i] = together (band (0.80f * u::m, 2.50f * u::m, soil) *
                            band (0.2f * part, 0.4f * part, wet[i]));
        dry[i] = whole - band (0.12f * part, 0.28f * part, wet[i]);
        soaked[i] = band (0.30f * part, 0.60f * part, wet[i]);
        // The stored normal's lanes, read once.
        const Vec3 normal = normals[i].numerical_value_in (one);
        up[i] = normal[1] * part;
        // North is -z, so a slope facing the sun leans its normal toward +z.
        south[i] = normal[2] * part;
        height[i] = elevation[i].delta_from_zero ();
      }
    });
    spatial::LargeVector<proportion_t> scratch (count);
    wet = smoothed (std::move (wet), scratch, domain, 12.0f * u::m);
    thin = smoothed (std::move (thin), scratch, domain, 25.0f * u::m);
    dry = smoothed (std::move (dry), scratch, domain, 25.0f * u::m);
    soaked = smoothed (std::move (soaked), scratch, domain, 25.0f * u::m);
    peat = smoothed (std::move (peat), scratch, domain, 25.0f * u::m);
    up = smoothed (std::move (up), scratch, domain, 25.0f * u::m);
    south = smoothed (std::move (south), scratch, domain, 25.0f * u::m);
    // The ground's height against its neighbourhood's: a ridge stands
    // above it, a hollow below, where cold air settles on still nights.
    spatial::LargeVector<ElevationChange> around =
      smoothed (height, scratch, domain, 75.0f * u::m);
    // A knoll's height over the ground a stone's throw round it: the ice
    // ground its way over these and scoured them to the rock.
    spatial::LargeVector<ElevationChange> nearby =
      smoothed (height, scratch, domain, 18.0f * u::m);
    bare = smoothed (std::move (bare), scratch, domain, 5.0f * u::m);

    const auto laps = [&] (meters_t patch) {
      return std::max<std::uint32_t> (
        1,
        static_cast<std::uint32_t> (
          std::lround ((domain.period_x () / patch).numerical_value_in (one))));
    };
    const std::uint32_t chance_laps = laps (160.0f * u::m);
    const ElevationChange sea =
      quantity_cast<terrain::surface_elevation> (water_level);
    const meters_t relief = std::max (land_top - water_level, 1.0f * u::m);

    // Sample the same 3D stratigraphic lithology that governed fluvial
    // incision once per cell, populating both limestone and bare-rock
    // exposure before discarding bare/nearby.
    const terrain::Lithology lithology =
      terrain::make_lithology (terrain::Seed { seed },
                               domain.period_x (),
                               domain.period_z (),
                               terrain::surface_elevation_point (water_level));
    spatial::LargeVector<proportion_t> limestone (count), rock (count);
    spatial::LargeVector<ElevationChange> slope_height =
      smoothed (height, scratch, domain, 12.0f * u::m);
    const meters_t sx = domain.spacing_x ();
    const meters_t sz = domain.spacing_z ();
    const auto rise_over = [] (ElevationChange rise, meters_t run) {
      return quantity_cast<grade> (quantity_cast<isq::height> (rise) / run);
    };
    parallel_sites (geometry.domain (), [&] (terrain::TerrainIndex site) {
      const std::size_t i = domain.offset (site);
      const terrain::SurfaceElevation bedrock =
        elevation[i] - meters_t (sediment[i]);
      const terrain::LithologySample strata =
        lithology.sample (domain.lap_position (site), bedrock, sediment[i]);
      limestone[i] = strata.limestone;
      if (strata.basement == 0.0f * part || bare[i] == 0.0f * part ||
          soaked[i] == whole) {
        rock[i] = 0.0f * part;
        return;
      }
      proportion_t fissure_term = 0.0f * part;
      if (strata.fissure > 0.0f * terrain::fissure_intensity[one]) {
        const auto at = [&] (int columns, int rows) {
          return domain.offset (domain.shifted (site, columns, rows));
        };
        const grade_t gx = rise_over (
          slope_height[at (1, 0)] - slope_height[at (-1, 0)], 2.0f * sx);
        const grade_t gz = rise_over (
          slope_height[at (0, 1)] - slope_height[at (0, -1)], 2.0f * sz);
        const grade_t steepness = sqrt (gx * gx + gz * gz);
        fissure_term =
          0.55f *
          together (quantity_cast<proportion> (strata.fissure) *
                    band (0.28f * grade[one], 0.55f * grade[one], steepness));
      }
      const proportion_t knoll =
        band (-0.5f * u::m, 2.5f * u::m, height[i] - nearby[i]) +
        0.5f * band (2.0f * u::m, 10.0f * u::m, height[i] - around[i]) +
        0.45f * strata.granite_dome + fissure_term;
      rock[i] = together (strata.basement * bare[i] * std::min (knoll, whole) *
                          (whole - soaked[i]));
    });
    spatial::LargeVector<proportion_t> ().swap (bare);
    spatial::LargeVector<ElevationChange> ().swap (nearby);

    // The limestone is a sponge: the rain sinks through its joints and
    // runs along its foot, over the basement it cannot get into, until
    // the foot comes out on a hillside and the water with it.
    spatial::LargeVector<proportion_t> spring (count);
    {
      const std::uint32_t seep_laps = laps (45.0f * u::m);
      constexpr meters_t reach[] = {
        8.0f * u::m, 18.0f * u::m, 32.0f * u::m, 50.0f * u::m
      };
      constexpr proportion_t fade[] = {
        1.0f * part, 0.95f * part, 0.85f * part, 0.65f * part
      };
      const auto spring_prefix = [&] (terrain::TerrainIndex site,
                                      std::size_t i) -> proportion_t {
        if (limestone[i] == whole || height[i] - sea <= 1.0f * u::m)
          return 0.0f * part;
        const auto at = [&] (int columns, int rows) {
          return domain.offset (domain.shifted (site, columns, rows));
        };
        const grade_t gx = rise_over (
          slope_height[at (1, 0)] - slope_height[at (-1, 0)], 2.0f * sx);
        const grade_t gz = rise_over (
          slope_height[at (0, 1)] - slope_height[at (0, -1)], 2.0f * sz);
        const grade_t steepness = sqrt (gx * gx + gz * gz);
        if (steepness <= 0.03f * grade[one])
          return 0.0f * part;
        proportion_t upslope = 0.0f * part;
        if (steepness > 1e-4f * grade[one])
          for (std::size_t k = 0; k < std::size (reach); ++k) {
            const int columns = static_cast<int> (std::lround (
              (gx / steepness * reach[k] / sx).numerical_value_in (one)));
            const int rows = static_cast<int> (std::lround (
              (gz / steepness * reach[k] / sz).numerical_value_in (one)));
            upslope = std::max (
              upslope, together (fade[k] * limestone[at (columns, rows)]));
          }
        return together (
          (whole - limestone[i]) * upslope * upslope *
          band (0.03f * grade[one], 0.10f * grade[one], steepness));
      };
      parallel_for (height_rows, 16, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t row = begin; row < end; ++row) {
          const std::size_t row_base = row * width;
          const proportion_t along_z = domain.lap_position ({ 0, row }).along_z;
          std::size_t col = 0;
          for (; col + 4 <= width; col += 4) {
            std::array<proportion_t, 4> prefix {};
            bool any = false;
            for (std::size_t k = 0; k < 4; ++k) {
              prefix[k] = spring_prefix ({ col + k, row }, row_base + col + k);
              if (prefix[k] != 0.0f * part)
                any = true;
            }
            if (!any) {
              for (std::size_t k = 0; k < 4; ++k)
                spring[row_base + col + k] = 0.0f * part;
              continue;
            }
            const std::array<proportion_t, 4> along_x {
              domain.lap_position ({ col + 0, row }).along_x,
              domain.lap_position ({ col + 1, row }).along_x,
              domain.lap_position ({ col + 2, row }).along_x,
              domain.lap_position ({ col + 3, row }).along_x,
            };
            const auto seeps =
              layered_noise_row4 (along_x, along_z, seep_laps, seed ^ 0x5ee95U);
            for (std::size_t k = 0; k < 4; ++k) {
              const std::size_t i = row_base + col + k;
              spring[i] =
                prefix[k] == 0.0f * part
                  ? 0.0f * part
                  : together (prefix[k] *
                              band (0.45f * signal, 0.62f * signal, seeps[k]) *
                              band (1.0f * u::m, 4.0f * u::m, height[i] - sea));
            }
          }
          for (; col < width; ++col) {
            const std::size_t i = row_base + col;
            const proportion_t prefix = spring_prefix ({ col, row }, i);
            if (prefix == 0.0f * part) {
              spring[i] = 0.0f * part;
              continue;
            }
            const noise_signal_t seeps = layered_noise (
              domain.lap_position ({ col, row }), seep_laps, seed ^ 0x5ee95U);
            spring[i] =
              together (prefix * band (0.45f * signal, 0.62f * signal, seeps) *
                        band (1.0f * u::m, 4.0f * u::m, height[i] - sea));
          }
        }
      });
      spatial::LargeVector<ElevationChange> ().swap (slope_height);
      spring = smoothed (std::move (spring), scratch, domain, 6.0f * u::m);
      // The ice left the rock in whalebacks, not in the lines of the
      // spurs: what it scoured is read over a few tens of metres and broken
      // up by a noise of about that size.
      rock = smoothed (std::move (rock), scratch, domain, 9.0f * u::m);
      spatial::LargeVector<proportion_t> ().swap (scratch);
      const std::uint32_t whaleback_laps = laps (60.0f * u::m);
      parallel_for (height_rows, 16, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t row = begin; row < end; ++row) {
          const std::size_t row_base = row * width;
          const proportion_t along_z = domain.lap_position ({ 0, row }).along_z;
          std::size_t col = 0;
          for (; col + 4 <= width; col += 4) {
            const std::array<proportion_t, 4> along_x {
              domain.lap_position ({ col + 0, row }).along_x,
              domain.lap_position ({ col + 1, row }).along_x,
              domain.lap_position ({ col + 2, row }).along_x,
              domain.lap_position ({ col + 3, row }).along_x,
            };
            const auto whaleback = layered_noise_row4 (
              along_x, along_z, whaleback_laps, seed ^ 0x9a817eU, 3);
            for (std::size_t k = 0; k < 4; ++k) {
              const std::size_t i = row_base + col + k;
              rock[i] =
                band (0.22f * part,
                      0.48f * part,
                      rock[i] + quantity_cast<proportion> (
                                  quantity_cast<dimensionless> (
                                    0.7f * (whaleback[k] - 0.5f * signal))));
            }
          }
          for (; col < width; ++col) {
            const std::size_t i = row_base + col;
            const noise_signal_t whaleback =
              layered_noise (domain.lap_position ({ col, row }),
                             whaleback_laps,
                             seed ^ 0x9a817eU,
                             3);
            rock[i] = band (0.22f * part,
                            0.48f * part,
                            rock[i] + quantity_cast<proportion> (
                                        quantity_cast<dimensionless> (
                                          0.7f * (whaleback - 0.5f * signal))));
          }
        }
      });
    }

    // Fold height, around, south, and spring into compact static fields so
    // height and around can be freed before allocating VegetationMap.
    spatial::LargeVector<proportion_t> exposure (count);
    parallel_for (count, 8192, [&] (std::size_t begin, std::size_t end) {
      for (std::size_t i = begin; i < end; ++i) {
        const proportion_t rise =
          quantity_cast<proportion> (meters_t (height[i] - sea) / relief);
        const ElevationChange above = height[i] - around[i];
        const proportion_t fed =
          std::clamp (2.0f * spring[i], 0.0f * part, whole);
        wet[i] = std::min (wet[i] + 0.35f * fed, whole);
        soaked[i] = std::max (soaked[i], 0.8f * fed);
        south[i] = band (0.40f * part,
                         0.90f * part,
                         rise - 0.20f * south[i] +
                           0.05f * band (0.0f * u::m, 8.0f * u::m, -above));
        exposure[i] =
          std::clamp (0.7f * band (0.0f * u::m, 8.0f * u::m, above) +
                        0.6f * band (0.45f * part, 0.9f * part, rise),
                      0.0f * part,
                      whole);
        spring[i] = fed;
      }
    });
    return {
      .domain = domain,
      .seed = seed,
      .chance_laps = chance_laps,
      .wet = std::move (wet),
      .dry = std::move (dry),
      .soaked = std::move (soaked),
      .thin = std::move (thin),
      .peat = std::move (peat),
      .up = std::move (up),
      .cold = std::move (south),
      .exposure = std::move (exposure),
      .spring = std::move (spring),
      .limestone = std::move (limestone),
      .rock = std::move (rock),
    };
  }

  VegetationMap evaluate_vegetation (const VegetationContext& context,
                                     const DisturbanceMap& disturbance) {
    MOPPE_PROFILE_ZONE ("map::evaluate_vegetation");
    const terrain::TerrainDomain& domain = context.domain;
    if (disturbance.domain () != domain)
      throw std::invalid_argument (
        "Disturbance does not share the surface domain");
    using spatial::get;
    const std::size_t width = domain.width ();
    const std::size_t height_rows = domain.height ();
    const auto& grazing_col = get<grazing_pressure> (disturbance);
    const auto& recovery_col = get<stand_recovery> (disturbance);
    const auto& burn_col = get<burn_recency> (disturbance);
    VegetationMap values (domain);
    parallel_for (height_rows, 16, [&] (std::size_t begin, std::size_t end) {
      constexpr std::array<bool, 4> all_active { true, true, true, true };
      for (std::size_t row = begin; row < end; ++row) {
        const std::size_t row_base = row * width;
        std::size_t col = 0;
        for (; col + 4 <= width; col += 4) {
          std::array<Site, 4> sites {};
          std::array<proportion_t, 4> footings {};
          for (std::size_t k = 0; k < 4; ++k) {
            const std::size_t i = row_base + col + k;
            sites[k] = site_from_context (context,
                                          i,
                                          context.limestone[i],
                                          context.rock[i],
                                          grazing_col[i],
                                          recovery_col[i],
                                          burn_col[i]);
            footings[k] = band (0.70f * part, 0.85f * part, context.up[i]);
          }
          std::array<std::array<proportion_t, std::size (canopy)>, 4> held {};
          std::array<std::array<proportion_t, std::size (field)>, 4> ground {};
          evaluate_species_row4 (
            context, row, col, all_active, sites, footings, held, ground);
          for (std::size_t k = 0; k < 4; ++k) {
            const auto reading = values[{ col + k, row }];
            get<limestone_cover> (reading) =
              quantity_cast<limestone_cover> (sites[k].limestone);
            get<bedrock_exposure> (reading) =
              quantity_cast<bedrock_exposure> (sites[k].rock);
            write_species_abundances (reading, held[k], ground[k]);
          }
        }
        for (; col < width; ++col) {
          const std::size_t i = row_base + col;
          const Site at = site_from_context (context,
                                             i,
                                             context.limestone[i],
                                             context.rock[i],
                                             grazing_col[i],
                                             recovery_col[i],
                                             burn_col[i]);
          const proportion_t footing =
            band (0.70f * part, 0.85f * part, context.up[i]);
          std::array<proportion_t, std::size (canopy)> held {};
          std::array<proportion_t, std::size (field)> ground {};
          evaluate_species_scalar (
            context, { col, row }, at, footing, held, ground);
          const auto reading = values[{ col, row }];
          get<limestone_cover> (reading) =
            quantity_cast<limestone_cover> (at.limestone);
          get<bedrock_exposure> (reading) =
            quantity_cast<bedrock_exposure> (at.rock);
          write_species_abundances (reading, held, ground);
        }
      }
    });
    return values;
  }

  void apply_disturbed_vegetation (const VegetationContext& context,
                                   const DisturbanceMap& disturbance,
                                   std::uint32_t cover_seed,
                                   SurfaceReadings& readings) {
    MOPPE_PROFILE_ZONE ("map::apply_disturbed_vegetation");
    const terrain::TerrainDomain& domain = context.domain;
    if (disturbance.domain () != domain || readings.domain () != domain)
      throw std::invalid_argument (
        "Disturbance or readings do not share the surface domain");
    using spatial::get;
    const std::size_t width = domain.width ();
    const std::size_t height_rows = domain.height ();
    const auto& grazing_col = get<grazing_pressure> (disturbance);
    const auto& recovery_col = get<stand_recovery> (disturbance);
    const auto& burn_col = get<burn_recency> (disturbance);
    const auto& limestone_col = get<limestone_cover> (readings);
    const auto& rock_col = get<bedrock_exposure> (readings);
    const auto& habitat_col = get<tree_habitat> (readings);
    const auto& trail_col = get<trail_influence> (readings);
    const auto& home_col = get<home_base_influence> (readings);
    const auto& spruce_col = get<spruce_abundance> (readings);
    const auto& birch_col = get<birch_abundance> (readings);
    auto& cover_col = get<forest_cover> (readings);
    constexpr std::uint32_t stands_per_lap = 7;
    constexpr std::uint32_t breaks_per_lap = 23;
    const auto is_disturbed = [&] (std::size_t i) {
      return grazing_col[i] != 0.0f * grazing_pressure[one] ||
             recovery_col[i] != 1.0f * stand_recovery[one] ||
             burn_col[i] != 0.0f * burn_recency[one];
    };
    parallel_for (height_rows, 16, [&] (std::size_t begin, std::size_t end) {
      for (std::size_t row = begin; row < end; ++row) {
        const std::size_t row_base = row * width;
        const proportion_t along_z = domain.lap_position ({ 0, row }).along_z;
        std::size_t col = 0;
        for (; col + 4 <= width; col += 4) {
          std::array<bool, 4> active {};
          bool any = false;
          for (std::size_t k = 0; k < 4; ++k) {
            active[k] = is_disturbed (row_base + col + k);
            if (active[k])
              any = true;
          }
          if (!any)
            continue;
          std::array<Site, 4> sites {};
          std::array<proportion_t, 4> footings {};
          for (std::size_t k = 0; k < 4; ++k) {
            if (!active[k])
              continue;
            const std::size_t i = row_base + col + k;
            sites[k] = site_from_context (context,
                                          i,
                                          limestone_col[i],
                                          rock_col[i],
                                          grazing_col[i],
                                          recovery_col[i],
                                          burn_col[i]);
            footings[k] = band (0.70f * part, 0.85f * part, context.up[i]);
          }
          std::array<std::array<proportion_t, std::size (canopy)>, 4> held {};
          std::array<std::array<proportion_t, std::size (field)>, 4> ground {};
          evaluate_species_row4 (
            context, row, col, active, sites, footings, held, ground);
          bool need_cover = false;
          std::array<bool, 4> cover_active {};
          for (std::size_t k = 0; k < 4; ++k) {
            if (!active[k])
              continue;
            const std::size_t i = row_base + col + k;
            write_species_abundances (
              readings[{ col + k, row }], held[k], ground[k]);
            const proportion_t closing = spruce_col[i] + 0.8f * birch_col[i];
            if (closing <= 0.08f * part || whole - home_col[i] <= 0.0f * part) {
              cover_col[i] = 0.0f * forest_cover[one];
            } else {
              cover_active[k] = true;
              need_cover = true;
            }
          }
          if (need_cover) {
            const std::array<proportion_t, 4> along_x {
              domain.lap_position ({ col + 0, row }).along_x,
              domain.lap_position ({ col + 1, row }).along_x,
              domain.lap_position ({ col + 2, row }).along_x,
              domain.lap_position ({ col + 3, row }).along_x,
            };
            const auto stands = periodic_noise_row4 (
              along_x, along_z, stands_per_lap, cover_seed ^ 0x4b1d9e37U);
            const auto breaks = periodic_noise_row4 (
              along_x, along_z, breaks_per_lap, cover_seed ^ 0x91e10da5U);
            for (std::size_t k = 0; k < 4; ++k) {
              if (!cover_active[k])
                continue;
              const std::size_t i = row_base + col + k;
              cover_col[i] = compute_forest_cover_cell (habitat_col[i],
                                                        trail_col[i],
                                                        home_col[i],
                                                        spruce_col[i],
                                                        birch_col[i],
                                                        stands[k],
                                                        breaks[k]);
            }
          }
        }
        for (; col < width; ++col) {
          const std::size_t i = row_base + col;
          if (!is_disturbed (i))
            continue;
          const Site at = site_from_context (context,
                                             i,
                                             limestone_col[i],
                                             rock_col[i],
                                             grazing_col[i],
                                             recovery_col[i],
                                             burn_col[i]);
          const proportion_t footing =
            band (0.70f * part, 0.85f * part, context.up[i]);
          std::array<proportion_t, std::size (canopy)> held {};
          std::array<proportion_t, std::size (field)> ground {};
          evaluate_species_scalar (
            context, { col, row }, at, footing, held, ground);
          write_species_abundances (readings[{ col, row }], held, ground);
          const proportion_t closing = spruce_col[i] + 0.8f * birch_col[i];
          if (closing <= 0.08f * part || whole - home_col[i] <= 0.0f * part) {
            cover_col[i] = 0.0f * forest_cover[one];
          } else {
            const auto where = domain.lap_position ({ col, row });
            const noise_signal_t stands =
              periodic_noise (where.along_x,
                              where.along_z,
                              stands_per_lap,
                              cover_seed ^ 0x4b1d9e37U);
            const noise_signal_t breaks =
              periodic_noise (where.along_x,
                              where.along_z,
                              breaks_per_lap,
                              cover_seed ^ 0x91e10da5U);
            cover_col[i] = compute_forest_cover_cell (habitat_col[i],
                                                      trail_col[i],
                                                      home_col[i],
                                                      spruce_col[i],
                                                      birch_col[i],
                                                      stands,
                                                      breaks);
          }
        }
      }
    });
  }

  VegetationMap
  analyze_vegetation (const SurfaceGeometry& geometry,
                      std::span<const terrain::SoilWetness> wetness,
                      meters_t water_level,
                      meters_t land_top,
                      std::uint32_t seed,
                      const DisturbanceMap& disturbance) {
    MOPPE_PROFILE_ZONE ("map::analyze_vegetation");
    const VegetationContext context = prepare_vegetation_context (
      geometry, wetness, water_level, land_top, seed);
    return evaluate_vegetation (context, disturbance);
  }

  TreeHabitatMap analyze_tree_habitat (const SurfaceGeometry& geometry,
                                       const terrain::MoistureMap& moisture,
                                       meters_t water_level,
                                       meters_t tree_tops) {
    if (moisture.domain () != geometry.domain ())
      throw std::invalid_argument (
        "Moisture does not share the surface domain");

    using spatial::get;
    using u::m;

    if (tree_tops <= water_level + 20.0f * m)
      throw std::invalid_argument (
        "Tree line must leave a terrestrial habitat band");

    TreeHabitatMap values (geometry.domain ());

    // How level the ground lies is the ground normal projected onto the
    // vertical: a normal pointing straight up gives one, a cliff face gives
    // nothing. Saying it as a dot product means no one has to know which lane
    // of the vector the vertical happens to be stored in.
    const auto world_up = Vec3 (0.0f, 1.0f, 0.0f) * one;
    constexpr auto level_ground = terrain::terrain_normal[one];

    parallel_sites (geometry.domain (), [&] (terrain::TerrainIndex site) {
      const auto ground = geometry[site];
      const auto ground_normal = get<terrain::terrain_normal> (ground);
      const auto ground_level =
        get<terrain::surface_elevation> (ground).delta_from_zero ();

      const auto ground_horizontality = dot (ground_normal, world_up);

      const proportion_t soil_stability =
        band (0.72f * level_ground, 0.96f * level_ground, ground_horizontality);

      const proportion_t soil_dryness =
        band (water_level + 3.0f * m, water_level + 18.0f * m, ground_level);

      // Trees thin out as the ground approaches the tree line and stop at
      // it. The band rises from 0 to 1 across the last 35 m of climb, so one
      // minus it is the headroom still left below the line: full well down
      // the slope, nothing at the top.
      const proportion_t tree_line_headroom =
        whole - band (tree_tops - 35.0f * m, tree_tops, ground_level);

      // What the ground holds, not how near it is to open water: a bank a
      // step from the river can be a dry cut, and a flat two hundred metres
      // away can be a bog. The tree is standing in soil, not beside a view.
      const auto wetness = get<terrain::soil_wetness> (moisture[site]);

      // Where these bands sit is a reading of the index's own distribution
      // over a generated world: the driest tenth of the ground sits at zero,
      // the median hillside near a fifth, and the wettest tenth is standing
      // water and the flats around it. So trees want more than a bare ridge
      // and less than a bog, and almost every hillside qualifies.
      const proportion_t hydrated = band (0.05f * part, 0.20f * part, wetness);
      const proportion_t not_sodden =
        whole - band (0.60f * part, 0.88f * part, wetness);
      const proportion_t water_response =
        0.28f * part + together (0.72f * hydrated * not_sodden);
      const proportion_t treeishness = together (
        soil_dryness * tree_line_headroom * soil_stability * water_response);

      get<tree_habitat> (values[site]) =
        quantity_cast<tree_habitat> (treeishness);
    });
    return values;
  }

  // How much canopy the world wants at each place, from 0 for bare ground to
  // 1 for closed forest.
  //
  // Nothing here plants a tree. Placement samples this field later and turns
  // it into three separate things: whether a candidate site gets a tree at
  // all, how tall that tree grows, and how its foliage is tinted. So this is
  // a density the world is asking for, not a probability -- forest.cc derives
  // the probability from it with a threshold of its own.
  ForestCoverMap analyze_forest_cover (const TreeHabitatMap& habitat,
                                       const terrain::TrailUseMap& use,
                                       const VegetationMap& vegetation,
                                       std::uint32_t seed) {
    if (use.domain () != habitat.domain () ||
        vegetation.domain () != habitat.domain ())
      throw std::invalid_argument (
        "Trail use or vegetation do not share the surface domain");

    using spatial::get;

    const terrain::TerrainDomain& domain = habitat.domain ();
    const std::size_t width = domain.width ();
    const std::size_t height_rows = domain.height ();
    ForestCoverMap values (domain);

    // Woodland is patchy at more than one scale: a few large stands per lap
    // of the world, with smaller breaks inside them. Each count is how many
    // patches fit around the world, which is also the period the field wraps
    // on -- one number now, so the two cannot drift apart.
    constexpr std::uint32_t stands_per_lap = 7;
    constexpr std::uint32_t breaks_per_lap = 23;
    const auto& habitat_col = get<tree_habitat> (habitat);
    const auto& trail_col = get<trail_influence> (use);
    const auto& home_col = get<home_base_influence> (use);
    const auto& spruce_col = get<spruce_abundance> (vegetation);
    const auto& birch_col = get<birch_abundance> (vegetation);
    auto& cover_col = get<forest_cover> (values);

    parallel_for (height_rows, 16, [&] (std::size_t begin, std::size_t end) {
      for (std::size_t row = begin; row < end; ++row) {
        const std::size_t row_base = row * width;
        const proportion_t along_z = domain.lap_position ({ 0, row }).along_z;
        std::size_t col = 0;
        for (; col + 4 <= width; col += 4) {
          std::array<bool, 4> active {};
          bool any = false;
          for (std::size_t k = 0; k < 4; ++k) {
            const std::size_t i = row_base + col + k;
            const proportion_t closing = spruce_col[i] + 0.8f * birch_col[i];
            if (closing > 0.08f * part && whole - home_col[i] > 0.0f * part) {
              active[k] = true;
              any = true;
            } else {
              cover_col[i] = 0.0f * forest_cover[one];
            }
          }
          if (!any)
            continue;
          const std::array<proportion_t, 4> along_x {
            domain.lap_position ({ col + 0, row }).along_x,
            domain.lap_position ({ col + 1, row }).along_x,
            domain.lap_position ({ col + 2, row }).along_x,
            domain.lap_position ({ col + 3, row }).along_x,
          };
          const auto stands = periodic_noise_row4 (
            along_x, along_z, stands_per_lap, seed ^ 0x4b1d9e37U);
          const auto breaks = periodic_noise_row4 (
            along_x, along_z, breaks_per_lap, seed ^ 0x91e10da5U);
          for (std::size_t k = 0; k < 4; ++k) {
            if (!active[k])
              continue;
            const std::size_t i = row_base + col + k;
            cover_col[i] = compute_forest_cover_cell (habitat_col[i],
                                                      trail_col[i],
                                                      home_col[i],
                                                      spruce_col[i],
                                                      birch_col[i],
                                                      stands[k],
                                                      breaks[k]);
          }
        }
        for (; col < width; ++col) {
          const std::size_t i = row_base + col;
          const proportion_t closing = spruce_col[i] + 0.8f * birch_col[i];
          if (closing <= 0.08f * part || whole - home_col[i] <= 0.0f * part) {
            cover_col[i] = 0.0f * forest_cover[one];
            continue;
          }
          const auto where = domain.lap_position ({ col, row });
          const noise_signal_t stands = periodic_noise (
            where.along_x, where.along_z, stands_per_lap, seed ^ 0x4b1d9e37U);
          const noise_signal_t breaks = periodic_noise (
            where.along_x, where.along_z, breaks_per_lap, seed ^ 0x91e10da5U);
          cover_col[i] = compute_forest_cover_cell (habitat_col[i],
                                                    trail_col[i],
                                                    home_col[i],
                                                    spruce_col[i],
                                                    birch_col[i],
                                                    stands,
                                                    breaks);
        }
      }
    });
    return values;
  }

  // ---- Cache ----

  bool try_load_cache (SurfaceGeometry& geometry, const std::string& path) {
    std::ifstream file (path, std::ios::binary);
    if (!file)
      return false;
    return spatial::load_bundle (file, geometry);
  }

  void save_cache (const SurfaceGeometry& geometry, const std::string& path) {
    std::ofstream file (path, std::ios::binary);
    if (!file)
      throw std::runtime_error ("can't write surface cache: " + path);
    spatial::write_bundle (file, geometry);
    if (!file)
      throw std::runtime_error ("can't write surface cache: " + path);
  }
}
