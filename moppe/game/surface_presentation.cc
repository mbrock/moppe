#include <moppe/game/surface_presentation.hh>

#include <moppe/game/river_stones.hh>

#include <moppe/parallel.hh>
#include <moppe/profile.hh>
#include <moppe/render/texture_pixels.hh>
#include <moppe/terrain/biomes.hh>
#include <moppe/terrain/glacier_tongue.hh>

namespace moppe::game {
  namespace {
    struct TerrainMaterialSource {
      const map::SurfaceGeometry& geometry;
      const map::SurfaceReadings& readings;
      const terrain::WaterSheets& water;
      const RiverBedReading& river_bed;
    };

    void write_landscape_materials (const void* opaque,
                                    render::PixelFormat format,
                                    std::byte* destination) {
      const auto& source = *static_cast<const TerrainMaterialSource*> (opaque);
      const auto& moisture =
        spatial::get<map::surface_moisture> (source.readings);
      const auto& erosion =
        spatial::get<map::erosion_exposure> (source.readings);
      const auto& deposition =
        spatial::get<map::deposition_cover> (source.readings);
      const auto& forest = spatial::get<map::forest_cover> (source.readings);
      const std::size_t stride = render::bytes_per_pixel (format);
      parallel_for (
        moisture.size (), 16384, [&] (std::size_t begin, std::size_t end) {
          for (std::size_t pixel = begin; pixel < end; ++pixel) {
            std::byte* at = destination + pixel * stride;
            // Under running water and on the strands beside it the ground is
            // what the current leaves: the ground draws the deposition lane
            // by the water as sand where it is fine and cobbles where it is
            // coarse, so there the lane carries the bed's fineness instead of
            // the land's deposition.
            const float fineness =
              source.river_bed.fineness[pixel].numerical_value_in (one);
            const float laid =
              fineness >= 0.0f
                ? fineness
                : render::detail::stored_scalar (deposition[pixel]);
            render::detail::write_channel (
              at, format, render::detail::stored_scalar (moisture[pixel]));
            render::detail::write_channel (
              at + 1, format, render::detail::stored_scalar (erosion[pixel]));
            render::detail::write_channel (at + 2, format, laid);
            render::detail::write_channel (
              at + 3, format, render::detail::stored_scalar (forest[pixel]));
          }
        });
    }

    void write_ground_materials (const void* opaque,
                                 render::PixelFormat format,
                                 std::byte* destination) {
      const auto& source = *static_cast<const TerrainMaterialSource*> (opaque);
      const auto& shore =
        spatial::get<map::waterline_distance> (source.readings);
      const auto& snow = spatial::get<map::snow_support> (source.geometry);
      const auto& ground =
        spatial::get<terrain::surface_elevation> (source.geometry);
      const auto& level =
        spatial::get<terrain::surface_elevation> (source.water);
      const auto& trail = spatial::get<map::trail_influence> (source.readings);
      const auto& home =
        spatial::get<map::home_base_influence> (source.readings);
      const std::size_t stride = render::bytes_per_pixel (format);
      parallel_for (
        shore.size (), 16384, [&] (std::size_t begin, std::size_t end) {
          for (std::size_t pixel = begin; pixel < end; ++pixel) {
            std::byte* at = destination + pixel * stride;
            // A strand a river's spate covers reads as its shore, so the ground
            // draws it bare by the water and lets grass take the higher parts.
            float metres = render::detail::stored_scalar (shore[pixel]);
            if (const float strand =
                  source.river_bed.strand[pixel].numerical_value_in (one);
                strand >= 0.0f)
              metres = std::min (metres, 0.8f + 2.0f * strand);
            render::detail::write_channel (
              at,
              format,
              render::terrain_shore_lane (metres,
                                          level[pixel] > ground[pixel]));
            render::detail::write_channel (
              at + 1, format, render::detail::stored_scalar (snow[pixel]));
            render::detail::write_channel (
              at + 2, format, render::detail::stored_scalar (trail[pixel]));
            render::detail::write_channel (
              at + 3, format, render::detail::stored_scalar (home[pixel]));
          }
        });
    }

    template <auto... Lanes>
    void write_lanes (const void* opaque,
                      render::PixelFormat format,
                      std::byte* destination) {
      const auto& source = *static_cast<const TerrainMaterialSource*> (opaque);
      const std::size_t stride = render::bytes_per_pixel (format);
      const std::size_t count = source.readings.domain ().size ();
      constexpr bool bedrock = ((Lanes == map::bedrock_exposure) || ...);
      static_assert (!bedrock || sizeof...(Lanes) == 2);
      const bool regional =
        bedrock && has_provinces (source.readings.domain ());
      std::optional<terrain::GlacierTongue> glacier;
      if (regional)
        glacier.emplace (source.readings, source.geometry, source.water);
      parallel_for (count, 16384, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t pixel = begin; pixel < end; ++pixel) {
          std::byte* at = destination + pixel * stride;
          std::size_t lane = 0;
          (render::detail::write_channel (
             at + lane++,
             format,
             render::detail::stored_scalar (
               spatial::get<Lanes> (source.readings)[pixel])),
           ...);
          if (regional) {
            const auto [chalk, desert] = terrain::provinces (
              source.readings, source.geometry, source.water, pixel);
            // Chalk and sand never overlap. Their common part is ice.
            const auto ice = (*glacier)[pixel];
            render::detail::write_channel (
              at + lane++,
              format,
              std::max (chalk, ice).numerical_value_in (one));
            render::detail::write_channel (
              at + lane++,
              format,
              std::max (desert, ice).numerical_value_in (one));
          }
          for (; lane < stride; ++lane)
            at[lane] = std::byte { 0 };
        }
      });
    }
  }

  void upload_surface_readings (render::Renderer& renderer,
                                const map::SurfaceGeometry& geometry,
                                const map::SurfaceReadings& readings,
                                const terrain::WaterSheets& water) {
    const auto bed = read_river_bed (geometry, water);
    begin_surface_upload (renderer, geometry, readings, water, bed).finish ();
  }

  BuildSteps begin_surface_upload (render::Renderer& renderer,
                                   const map::SurfaceGeometry& geometry,
                                   const map::SurfaceReadings& readings,
                                   const terrain::WaterSheets& water,
                                   const RiverBedReading& bed) {
    const TerrainMaterialSource source {
      geometry,
      readings,
      water,
      bed,
    };
    using Layer = render::Renderer::TerrainLayer;
    const auto send = [&] (Layer layer, render::TexturePixels::Writer writer) {
      MOPPE_PROFILE_ZONE ("surface.upload_layer");
      renderer.set_terrain_layer (layer,
                                  { readings.domain ().width (),
                                    readings.domain ().height (),
                                    render::PixelFormat::rgba8unorm,
                                    &source,
                                    writer });
    };
    send (Layer::landscape, &write_landscape_materials);
    co_await std::suspend_always {};
    send (Layer::ground, &write_ground_materials);
    co_await std::suspend_always {};
    send (Layer::plants,
          &write_lanes<map::lichen_abundance,
                       map::heather_abundance,
                       map::bilberry_abundance,
                       map::sphagnum_abundance>);
    co_await std::suspend_always {};
    send (Layer::more_plants,
          &write_lanes<map::dwarf_birch_abundance,
                       map::sedge_abundance,
                       map::alvar_abundance,
                       map::limestone_cover>);
    co_await std::suspend_always {};
    send (Layer::scars,
          &write_lanes<map::fireweed_abundance,
                       map::grazing_pressure,
                       map::burn_recency,
                       map::stand_recovery>);
    co_await std::suspend_always {};
    send (Layer::bedrock,
          &write_lanes<map::bedrock_exposure, map::spring_fen_abundance>);
  }
}
