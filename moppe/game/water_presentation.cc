#include <moppe/game/water_presentation.hh>

#include <moppe/game/shore_surf.hh>
#include <moppe/profile.hh>
#include <moppe/render/texture_pixels.hh>
#include <moppe/terrain/water_view.hh>

#include <cstdint>
#include <utility>
#include <vector>

namespace moppe::game {
  namespace {
    constexpr meters_t ocean_half_extent = 5500.0f * u::m;

    void write_shore_surf (const void* opaque,
                           render::PixelFormat format,
                           std::byte* destination) {
      const auto& surf = *static_cast<const ShoreSurf*> (opaque);
      const std::size_t stride = render::bytes_per_pixel (format);
      const std::size_t lane = render::channel_bytes (format);
      for (std::size_t i = 0; i < surf.samples.size (); ++i)
        for (std::size_t c = 0; c < 4; ++c)
          render::detail::write_channel (
            destination + i * stride + c * lane, format, surf.samples[i][c]);
    }

    // Each wet sample touches up to four tiles, including across the
    // periodic seam. Mark only tiles that can pass the shader's wet-cell
    // test, at the same lattice spacing as the original sheet.
    using Ocean = render::OceanSetup;
    std::vector<Ocean::Mask>
    wet_patches (const terrain::WaterSheets& water,
                 std::span<const terrain::SurfaceElevation> ground) {
      const std::size_t width = water.domain ().width ();
      const std::size_t height = water.domain ().height ();
      constexpr std::size_t patch = render::terrain_patch_cells;
      constexpr std::size_t tile = Ocean::tile_cells;
      constexpr std::size_t side = Ocean::tiles;
      static_assert (tile * side == patch && side * side == 16);
      if (ground.size () != width * height || width % patch || height % patch)
        return {};
      const auto& levels = spatial::get<terrain::surface_elevation> (water);
      const std::size_t across = width / patch, down = height / patch;
      std::vector<Ocean::Mask> wet (across * down);
      const auto mark = [&] (std::size_t tx, std::size_t tz) {
        const auto bit = (tz % side) * side + tx % side;
        wet[(tz / side) * across + tx / side] |= Ocean::Mask (1u << bit);
      };
      for (std::size_t z = 0; z < height; ++z)
        for (std::size_t x = 0; x < width; ++x) {
          if (!(levels[z * width + x] > ground[z * width + x]))
            continue;
          const auto tx = x / tile, tz = z / tile;
          mark (tx, tz);
          const auto left = tx ? tx - 1 : across * side - 1;
          const auto above = tz ? tz - 1 : down * side - 1;
          if (!(x % tile))
            mark (left, tz);
          if (!(z % tile)) {
            mark (tx, above);
            if (!(x % tile))
              mark (left, above);
          }
        }
      return wet;
    }

    render::OceanSetup ocean_setup (meters_t water_datum,
                                    const spatial_extent_t& world_extent,
                                    std::vector<Ocean::Mask> wet) {
      const Vec3& extent = extent_value (world_extent);
      return {
        .level = water_datum,
        .center = position (Vec3 (0.5f * extent[0], 0.0f, 0.5f * extent[2])),
        .half_extent = ocean_half_extent,
        .cells = 300,
        .wet_patches = std::move (wet),
      };
    }
  }

  WaterPresentation
  prepare_water (const terrain::WaterSheets& water,
                 std::span<const terrain::SurfaceElevation> ground,
                 meters_t water_datum,
                 const spatial_extent_t& world_extent) {
    return { ocean_setup (
               water_datum, world_extent, wet_patches (water, ground)),
             make_shore_surf (water, ground) };
  }

  void upload_water (render::Renderer& renderer,
                     const terrain::WaterSheets& water,
                     std::span<const terrain::SurfaceElevation> ground,
                     meters_t water_datum,
                     const spatial_extent_t& world_extent) {
    MOPPE_PROFILE_ZONE ("water.upload");
    const auto sheet = prepare_water (water, ground, water_datum, world_extent);
    sheet.upload_levels (renderer, water);
    sheet.upload_flow (renderer, water);
  }

  void
  WaterPresentation::upload_levels (render::Renderer& renderer,
                                    const terrain::WaterSheets& water) const {
    MOPPE_PROFILE_ZONE ("startup.ocean");
    renderer.set_ocean (ocean,
                        render::texture_pixels<terrain::surface_elevation,
                                               terrain::wave_amplitude> (
                          water, render::PixelFormat::rg32f));
  }

  void
  WaterPresentation::upload_flow (render::Renderer& renderer,
                                  const terrain::WaterSheets& water) const {
    MOPPE_PROFILE_ZONE ("startup.currents");
    using render::PixelFormat;
    constexpr auto ice =
      +[] (const terrain::WaterSheets& sheets, std::size_t cell) {
        return terrain::WaterView (&sheets)
          .ice_current (cell)
          .numerical_value_in (u::m / u::s);
      };
    renderer.set_water_flow (
      render::spatial_texture_pixels<terrain::water_velocity, ice> (
        water, PixelFormat::rgba16f));
    renderer.set_shore_surf ({ surf.width,
                               surf.height,
                               PixelFormat::rgba16f,
                               &surf,
                               &write_shore_surf });
  }
}
