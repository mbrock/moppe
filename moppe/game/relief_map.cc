#include <moppe/game/relief_map.hh>

#include <moppe/color.hh>
#include <moppe/game/world_rasters.hh>
#include <moppe/parallel.hh>
#include <moppe/profile.hh>
#include <moppe/spatial/large_allocator.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

namespace moppe::game {
  namespace {
    using terrain::ElevationChange;
    using terrain::SurfaceElevation;

    // The number behind a ratio of two like quantities.
    template <Quantity Q>
    float ratio (Q value) {
      return value.numerical_value_in (one);
    }

    float saturate (float value) {
      return std::clamp (value, 0.0f, 1.0f);
    }

    // How much of a pixel a stroke covers, from how far its edge reaches
    // past the pixel's centre.
    float coverage (pixels_t reach) {
      return saturate (pixels_value (reach));
    }

    // How many of the sheet's pixels a ratio of like lengths comes to.
    template <Quantity Q>
    pixels_t pixels (Q value) {
      return ratio (value) * u::px;
    }

    blend_weight_t weight (float value) {
      return value * blend_weight[one];
    }

    constexpr proportion_t share (float value) {
      return value * proportion[one];
    }

    SurfaceElevation elevation (float metres) {
      return terrain::surface_elevation_point (metres * u::m);
    }

    DisplayColor mix (DisplayColor a, DisplayColor b, blend_weight_t t) {
      return mix_display (a, b, t);
    }

    DisplayColor scale_tint (DisplayColor c, scale_factor_t factor) {
      const float k = ratio (factor);
      return DisplayColor (
        saturate (c.red * k), saturate (c.green * k), saturate (c.blue * k));
    }

    // How far `value` has come from `low` to `high`, eased at both ends.
    template <typename Low, typename High, typename Value>
    blend_weight_t smooth (Low low, High high, Value value) {
      if (high == low)
        return weight (value >= high ? 1.0f : 0.0f);
      const float t = saturate (ratio ((value - low) / (high - low)));
      return weight (t * t * (3.0f - 2.0f * t));
    }

    // Fast deterministic integer hash for seamless periodic micro-texture.
    std::uint32_t
    hash_cell (std::uint32_t x, std::uint32_t z, std::uint32_t s) {
      std::uint32_t h = x * 374761393u + z * 668265263u + s * 2246822519u;
      h = (h ^ (h >> 13)) * 1274126177u;
      return h ^ (h >> 16);
    }

    float hash_unit (std::uint32_t x, std::uint32_t z, std::uint32_t s) {
      return static_cast<float> (hash_cell (x, z, s) & 0x00ffffffu) *
             (1.0f / 16777215.0f);
    }

    // One wrapped coordinate for seamless periodic value noise.
    struct NoiseAxis {
      std::uint32_t i0 = 0;
      std::uint32_t i1 = 0;
      blend_weight_t t = weight (0.0f);
    };

    NoiseAxis noise_tap (float coord, std::uint32_t cells) {
      const float f = std::floor (coord);
      const long len = static_cast<long> (cells);
      long i = static_cast<long> (f) % len;
      if (i < 0)
        i += len;
      const std::uint32_t i0 = static_cast<std::uint32_t> (i);
      const std::uint32_t i1 = i0 + 1u < cells ? i0 + 1u : 0u;
      const float u = coord - f;
      return { i0, i1, weight (u * u * (3.0f - 2.0f * u)) };
    }

    proportion_t sample_noise (NoiseAxis x, NoiseAxis z, std::uint32_t seed) {
      const float n00 = hash_unit (x.i0, z.i0, seed);
      const float n10 = hash_unit (x.i1, z.i0, seed);
      const float n01 = hash_unit (x.i0, z.i1, seed);
      const float n11 = hash_unit (x.i1, z.i1, seed);
      const float tx = ratio (x.t);
      const float n0 = n00 + (n10 - n00) * tx;
      const float n1 = n01 + (n11 - n01) * tx;
      return share (n0 + (n1 - n0) * ratio (z.t));
    }

    // Break the wash with small, uneven clusters of ink. Two offset
    // lobes avoid a regular scatter of round bumps at walking scale.
    scale_factor_t canopy_stipple (const NoiseAxis& x,
                                   const NoiseAxis& z,
                                   blend_weight_t detail) {
      const auto seed = hash_cell (x.i0, z.i0, 491u);
      const auto jitter = [seed] (int shift) {
        return share (float ((seed >> shift) & 255) / 255.f);
      };
      const auto radius = share (.13f) + .115f * jitter (16);
      const auto local = [&] (blend_weight_t at, int shift) {
        const auto room = share (.5f) - 1.35f * radius;
        const auto c =
          share (.5f) + room * (2.f * ratio (jitter (shift)) - 1.f);
        return share ((ratio (at) - ratio (c)) / ratio (radius));
      };
      const auto dx = local (x.t, 0), dz = local (z.t, 8);
      const auto dot = [] (proportion_t a, proportion_t b) {
        return smooth (
          share (1.f), share (.09f), share (ratio (a * a + b * b)));
      };
      const auto twig = dot (1.7f * (dx + share ((seed & 1) ? .65f : -.65f)),
                             1.7f * (dz + share ((seed & 2) ? .48f : -.48f)));
      const auto shade = std::max (dot (dx, dz), .78f * twig);
      const auto sun = dot (dx + share (.29f), dz + share (.29f));
      const auto intensity =
        ratio (detail) * std::clamp (ratio (jitter (24)) - .17f, 0.f, .8f);
      return (1.f + intensity * (.078f * ratio (sun) - .165f * ratio (shade))) *
             scale_factor[one];
    }

    // Luminous Swiss/Nordic topographic palette (after Imhof & Lantmäteriet):
    // airy, harmonious relief where contours, roads, rivers, and typography
    // read effortlessly at every zoom level.
    constexpr DisplayColor valley_meadow { 0.880f, 0.898f, 0.778f };
    constexpr DisplayColor pasture_meadow { 0.910f, 0.922f, 0.800f };
    constexpr DisplayColor upland_heath { 0.872f, 0.842f, 0.752f };
    constexpr DisplayColor alpine_fell { 0.848f, 0.836f, 0.812f };
    constexpr DisplayColor summit_scree { 0.815f, 0.810f, 0.802f };
    constexpr DisplayColor bog_peat { 0.818f, 0.838f, 0.742f };
    constexpr DisplayColor bog_wet { 0.742f, 0.822f, 0.788f };
    constexpr DisplayColor heather_moor { 0.848f, 0.788f, 0.742f };
    constexpr DisplayColor lichen_fell { 0.918f, 0.916f, 0.862f };
    constexpr DisplayColor limestone_pale { 0.912f, 0.896f, 0.848f };
    constexpr DisplayColor burn_scar { 0.755f, 0.725f, 0.695f };
    constexpr DisplayColor shore_sand { 0.935f, 0.902f, 0.805f };
    constexpr DisplayColor wet_granite { 0.720f, 0.725f, 0.735f };

    // Boreal forest canopy wash (Nordic sage spruce/pine + golden-ochre birch).
    constexpr DisplayColor spruce_canopy { 0.635f, 0.752f, 0.618f };
    constexpr DisplayColor pine_canopy { 0.692f, 0.790f, 0.632f };
    constexpr DisplayColor birch_green { 0.745f, 0.812f, 0.625f };
    constexpr DisplayColor birch_gold { 0.868f, 0.806f, 0.560f };
    constexpr DisplayColor birch_amber { 0.845f, 0.722f, 0.515f };
    constexpr DisplayColor fell_birch_tint { 0.815f, 0.778f, 0.615f };

    // Exposed granite/limestone cliff and alpine snow inks.
    constexpr DisplayColor granite_dark { 0.625f, 0.632f, 0.652f };
    constexpr DisplayColor granite_light { 0.808f, 0.802f, 0.788f };
    constexpr DisplayColor alpine_snow { 0.972f, 0.982f, 0.994f };
    constexpr DisplayColor snow_shadow_ink { 0.725f, 0.830f, 0.935f };
    constexpr DisplayColor snow_light_ink { 1.000f, 1.000f, 1.000f };

    // Bathymetric water inks (serene Nordic hydrographic blue).
    constexpr DisplayColor sea_shoal { 0.748f, 0.890f, 0.938f };
    constexpr DisplayColor sea_mid { 0.578f, 0.792f, 0.895f };
    constexpr DisplayColor sea_deep { 0.440f, 0.690f, 0.832f };
    constexpr DisplayColor lake_shoal { 0.725f, 0.878f, 0.938f };
    constexpr DisplayColor lake_mid { 0.570f, 0.788f, 0.898f };
    constexpr DisplayColor lake_deep { 0.452f, 0.698f, 0.842f };
    constexpr DisplayColor shore_foam { 0.910f, 0.960f, 0.975f };
    constexpr DisplayColor shore_ink { 0.175f, 0.445f, 0.665f };
    constexpr DisplayColor river_bank_ink { 0.165f, 0.415f, 0.640f };
    constexpr DisplayColor river_ink { 0.155f, 0.495f, 0.820f };
    constexpr DisplayColor sounding_ink { 0.340f, 0.595f, 0.775f };

    // Cartographic line work & Imhof hillshade lighting inks.
    constexpr DisplayColor contour_ink { 0.465f, 0.315f, 0.195f };
    constexpr DisplayColor snow_contour_ink { 0.275f, 0.525f, 0.780f };
    constexpr DisplayColor mire_hatch_ink { 0.365f, 0.555f, 0.665f };
    constexpr DisplayColor grid_ink { 0.180f, 0.295f, 0.435f };
    constexpr DisplayColor trail_halo_ink { 0.975f, 0.960f, 0.915f };
    constexpr DisplayColor trail_ink { 0.805f, 0.145f, 0.120f };
    constexpr DisplayColor road_casing_ink { 0.245f, 0.205f, 0.170f };
    constexpr DisplayColor road_ink { 0.975f, 0.875f, 0.620f };
    constexpr DisplayColor footpath_ink { 0.320f, 0.225f, 0.150f };
    // Ways no longer used: grey-violet, apart from the brown contours.
    constexpr DisplayColor old_way_ink { 0.415f, 0.365f, 0.500f };
    constexpr DisplayColor sanctuary_halo_ink { 0.975f, 0.960f, 0.920f };
    constexpr DisplayColor sanctuary_ink { 0.595f, 0.125f, 0.165f };
    constexpr DisplayColor sightline_ink { 0.815f, 0.435f, 0.185f };
    constexpr DisplayColor shadow_ink { 0.385f, 0.445f, 0.565f };
    constexpr DisplayColor valley_ao_ink { 0.365f, 0.425f, 0.520f };
    constexpr DisplayColor light_ink { 1.000f, 0.992f, 0.935f };

    // Built structure footprints.
    constexpr DisplayColor tarmac_ink { 0.305f, 0.325f, 0.355f };
    constexpr DisplayColor concrete_pad_ink { 0.725f, 0.720f, 0.695f };
    constexpr DisplayColor marking_ink { 0.965f, 0.960f, 0.940f };
    constexpr DisplayColor building_shadow_ink { 0.120f, 0.135f, 0.165f };
    constexpr DisplayColor building_roof_ink { 0.510f, 0.180f, 0.130f };
    constexpr DisplayColor pier_ink { 0.395f, 0.290f, 0.195f };

    // One wrapped bilinear tap along a periodic lattice axis.
    struct AxisTap {
      std::size_t i0 = 0;
      std::size_t i1 = 0;
      blend_weight_t t = weight (0.0f);
      bool operator== (const AxisTap&) const = default;
    };

    AxisTap wrap_axis (float coord, std::size_t n) {
      const float f = std::floor (coord);
      long i = static_cast<long> (f);
      const long len = static_cast<long> (n);
      if (i < 0 || i >= len) {
        i %= len;
        if (i < 0)
          i += len;
      }
      const std::size_t i0 = static_cast<std::size_t> (i);
      const std::size_t i1 = i0 + 1 < n ? i0 + 1 : 0;
      return { i0, i1, weight (coord - f) };
    }

    std::size_t wrap_index (long idx, std::size_t n) {
      const long len = static_cast<long> (n);
      idx %= len;
      if (idx < 0)
        idx += len;
      return static_cast<std::size_t> (idx);
    }

    // One column of a bundle as plain numbers over the periodic lattice,
    // read between its samples: the raster's lanes, addressed in cells.
    struct Lattice {
      std::span<const float> values;
      std::size_t width = 0;
      std::size_t height = 0;

      bool present () const noexcept {
        return values.size () >= width * height && width > 0 && height > 0;
      }

      float nearest_at (AxisTap x, AxisTap z) const {
        if (!present ())
          return 0.0f;
        return values[z.i0 * width + x.i0];
      }

      float sample_at (AxisTap x, AxisTap z) const {
        if (!present ())
          return 0.0f;
        const float* row0 = values.data () + z.i0 * width;
        const float* row1 = values.data () + z.i1 * width;
        const float tx = ratio (x.t);
        const float n0 = row0[x.i0];
        const float north = n0 + (row0[x.i1] - n0) * tx;
        const float s0 = row1[x.i0];
        const float south = s0 + (row1[x.i1] - s0) * tx;
        return north + (south - north) * ratio (z.t);
      }

      float sample_bicubic (AxisTap x, AxisTap z) const {
        if (!present ())
          return 0.0f;
        const auto cr =
          [] (float p0, float p1, float p2, float p3, blend_weight_t w) {
            const float t = ratio (w);
            return 0.5f * ((2.0f * p1) + (-p0 + p2) * t +
                           (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t * t +
                           (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t * t * t);
          };
        const std::size_t xm = x.i0 > 0 ? x.i0 - 1 : width - 1;
        const std::size_t x2 = x.i1 + 1 < width ? x.i1 + 1 : 0;
        const std::size_t zm = z.i0 > 0 ? z.i0 - 1 : height - 1;
        const std::size_t z2 = z.i1 + 1 < height ? z.i1 + 1 : 0;
        const auto row_val = [&] (std::size_t r) {
          const float* row = values.data () + r * width;
          return cr (row[xm], row[x.i0], row[x.i1], row[x2], x.t);
        };
        return cr (
          row_val (zm), row_val (z.i0), row_val (z.i1), row_val (z2), z.t);
      }
    };

    template <typename Quantity, typename Alloc>
    std::span<const float>
    numbers (const std::vector<Quantity, Alloc>& column) {
      static_assert (sizeof (Quantity) == sizeof (float) &&
                     alignof (Quantity) == alignof (float));
      return { reinterpret_cast<const float*> (column.data ()),
               column.size () };
    }

    template <auto Spec, typename Bundle>
    Lattice column_lattice (const Bundle* bundle,
                            std::size_t width,
                            std::size_t height) {
      if (!bundle)
        return {};
      const auto& col = spatial::get<Spec> (*bundle);
      if (col.empty ())
        return {};
      return { numbers (col), width, height };
    }

    meters_t wrap_delta (meters_t delta, meters_t period) {
      return terrain::minimum_image_delta (delta, period);
    }

    plan_displacement_t wrap_delta (const plan_displacement_t& delta,
                                    const plan_extent_t& period) {
      const Vec2& lap = plan_value (period);
      return plan_displacement (wrap_delta (x_of (delta), lap.x () * u::m),
                                wrap_delta (z_of (delta), lap.z () * u::m));
    }

    // A layer of line work or filled footprints: how much of each pixel it
    // covers. Everything is placed and sized in the sheet's own pixels.
    struct Ink {
      int size = 0;
      bool wrap = true;
      spatial::LargeVector<std::uint8_t> cover;
      std::vector<std::uint8_t> row_dirty;

      explicit Ink (int size, bool wrap = true) : size (size), wrap (wrap) {}

      const std::uint8_t* row (std::size_t py) const {
        if (cover.empty () || !row_dirty[py])
          return nullptr;
        return cover.data () + py * static_cast<std::size_t> (size);
      }

      void ensure_allocated () {
        if (cover.empty ()) {
          cover.resize (static_cast<std::size_t> (size) * size);
          row_dirty.assign (static_cast<std::size_t> (size), 0);
        }
      }

      // Fills an anti-aliased oriented rectangle centred at (cx, cz), with
      // local forward direction `forward`, half-length along forward, and
      // half-width perpendicular to it.
      void fill_oriented_rect (pixels_t cx,
                               pixels_t cz,
                               plan_direction_t forward,
                               pixels_t half_width,
                               pixels_t half_length) {
        constexpr pixels_t half_pixel = 0.5f * u::px;
        const plan_direction_t right = plan_unit_direction (
          Vec2 (-plan_value (forward).z (), plan_value (forward).x ()));
        const pixels_t ex =
          std::fabs (plan_value (forward).x ()) * half_length +
          std::fabs (plan_value (right).x ()) * half_width + 1.0f * u::px;
        const pixels_t ez =
          std::fabs (plan_value (forward).z ()) * half_length +
          std::fabs (plan_value (right).z ()) * half_width + 1.0f * u::px;
        const auto index = [] (pixels_t at, float (*round) (float)) {
          return static_cast<int> (round (pixels_value (at)));
        };
        int x0 = index (cx - ex, std::floor);
        int x1 = index (cx + ex, std::ceil);
        int y0 = index (cz - ez, std::floor);
        int y1 = index (cz + ez, std::ceil);
        if (!wrap) {
          x0 = std::max (0, x0);
          x1 = std::min (size - 1, x1);
          y0 = std::max (0, y0);
          y1 = std::min (size - 1, y1);
          if (x0 > x1 || y0 > y1)
            return;
        }
        ensure_allocated ();
        for (int y = y0; y <= y1; ++y) {
          int wy = y;
          if (wrap) {
            wy %= size;
            if (wy < 0)
              wy += size;
          }
          std::uint8_t* row_cover =
            cover.data () + static_cast<std::size_t> (wy) * size;
          const pixels_t dy = static_cast<float> (y) * u::px + half_pixel - cz;
          int wx = x0;
          if (wrap) {
            wx %= size;
            if (wx < 0)
              wx += size;
          }
          bool wrote = false;
          for (int x = x0; x <= x1; ++x) {
            const pixels_t dx =
              static_cast<float> (x) * u::px + half_pixel - cx;
            const pixels_t along = abs (dx * plan_value (forward).x () +
                                        dy * plan_value (forward).z ());
            const pixels_t across =
              abs (dx * plan_value (right).x () + dy * plan_value (right).z ());
            const pixels_t edge_dist =
              std::max (along - half_length, across - half_width);
            const proportion_t covered =
              share (coverage (half_pixel - edge_dist));
            if (covered > share (0.0f)) {
              const auto value = static_cast<std::uint8_t> (
                std::lround (ratio (covered) * 255.0f));
              if (value > row_cover[wx]) {
                row_cover[wx] = value;
                wrote = true;
              }
            }
            if (++wx == size && wrap)
              wx = 0;
          }
          if (wrote)
            row_dirty[static_cast<std::size_t> (wy)] = 1;
        }
      }

      // Fills an anti-aliased disc (or ring when `inner_radius > 0`).
      void fill_disc (pixels_t cx,
                      pixels_t cz,
                      pixels_t radius,
                      pixels_t inner_radius = 0.0f * u::px) {
        constexpr pixels_t half_pixel = 0.5f * u::px;
        const pixels_t reach = radius + 1.0f * u::px;
        const auto index = [] (pixels_t at, float (*round) (float)) {
          return static_cast<int> (round (pixels_value (at)));
        };
        int x0 = index (cx - reach, std::floor);
        int x1 = index (cx + reach, std::ceil);
        int y0 = index (cz - reach, std::floor);
        int y1 = index (cz + reach, std::ceil);
        if (!wrap) {
          x0 = std::max (0, x0);
          x1 = std::min (size - 1, x1);
          y0 = std::max (0, y0);
          y1 = std::min (size - 1, y1);
          if (x0 > x1 || y0 > y1)
            return;
        }
        ensure_allocated ();
        const bool ring = inner_radius > 0.0f * u::px;
        for (int y = y0; y <= y1; ++y) {
          int wy = y;
          if (wrap) {
            wy %= size;
            if (wy < 0)
              wy += size;
          }
          std::uint8_t* row_cover =
            cover.data () + static_cast<std::size_t> (wy) * size;
          const pixels_t dy = static_cast<float> (y) * u::px + half_pixel - cz;
          int wx = x0;
          if (wrap) {
            wx %= size;
            if (wx < 0)
              wx += size;
          }
          bool wrote = false;
          for (int x = x0; x <= x1; ++x) {
            const pixels_t dx =
              static_cast<float> (x) * u::px + half_pixel - cx;
            const pixels_t d = hypot (dx, dy);
            proportion_t covered = share (coverage (radius + half_pixel - d));
            if (ring && covered > share (0.0f))
              covered = share (ratio (covered) *
                               coverage (d - inner_radius + half_pixel));
            if (covered > share (0.0f)) {
              const auto value = static_cast<std::uint8_t> (
                std::lround (ratio (covered) * 255.0f));
              if (value > row_cover[wx]) {
                row_cover[wx] = value;
                wrote = true;
              }
            }
            if (++wx == size && wrap)
              wx = 0;
          }
          if (wrote)
            row_dirty[static_cast<std::size_t> (wy)] = 1;
        }
      }

      // A stroke from a to b in pixels, tapering between two half widths.
      // With a dash length, `along` is how far down the line a lies, and
      // the stroke shows only on the dashes.
      void stroke (pixels_t ax,
                   pixels_t ay,
                   pixels_t bx,
                   pixels_t by,
                   pixels_t half_a,
                   pixels_t half_b,
                   pixels_t along = 0.0f * u::px,
                   pixels_t dash = 0.0f * u::px,
                   pixels_t gap = 0.0f * u::px) {
        constexpr pixels_t none = 0.0f * u::px, half_pixel = 0.5f * u::px;
        const pixels_t reach = std::max (half_a, half_b) + 1.0f * u::px;
        // The pixels' indices are the raster's own integers.
        const auto index = [] (pixels_t at, float (*round) (float)) {
          return static_cast<int> (round (pixels_value (at)));
        };
        int x0 = index (std::min (ax, bx) - reach, std::floor);
        int x1 = index (std::max (ax, bx) + reach, std::ceil);
        int y0 = index (std::min (ay, by) - reach, std::floor);
        int y1 = index (std::max (ay, by) + reach, std::ceil);
        if (!wrap) {
          x0 = std::max (0, x0);
          x1 = std::min (size - 1, x1);
          y0 = std::max (0, y0);
          y1 = std::min (size - 1, y1);
          if (x0 > x1 || y0 > y1)
            return;
        }
        ensure_allocated ();
        const pixels_t dx = bx - ax;
        const pixels_t dy = by - ay;
        const auto length2 = dx * dx + dy * dy;
        const bool has_length = length2 > 0.0f * (u::px * u::px);
        const pixels_t length = sqrt (length2);
        const pixels_t half_diff = half_b - half_a;
        const bool dashed = dash > none;
        const pixels_t dash_period = dash + gap;
        const bool narrow_x =
          (x1 - x0 > 16) && std::fabs (pixels_value (dy)) > 1e-3f;
        for (int y = y0; y <= y1; ++y) {
          const pixels_t cy = static_cast<float> (y) * u::px + half_pixel;
          int rx0 = x0;
          int rx1 = x1;
          if (narrow_x) {
            const auto t0 = (cy - reach - ay) / dy;
            const auto t1 = (cy + reach - ay) / dy;
            const blend_weight_t lo =
              weight (saturate (ratio (std::min (t0, t1))));
            const blend_weight_t hi =
              weight (saturate (ratio (std::max (t0, t1))));
            const pixels_t xa = ax + ratio (lo) * dx;
            const pixels_t xb = ax + ratio (hi) * dx;
            rx0 =
              std::max (x0, index (std::min (xa, xb) - reach, std::floor) - 1);
            rx1 =
              std::min (x1, index (std::max (xa, xb) + reach, std::ceil) + 1);
            if (rx0 > rx1)
              continue;
          }
          int wy = y;
          if (wrap) {
            wy %= size;
            if (wy < 0)
              wy += size;
          }
          std::uint8_t* row_cover =
            cover.data () + static_cast<std::size_t> (wy) * size;
          const pixels_t py = cy - ay;
          const auto py_dy = py * dy;
          int wx = rx0;
          if (wrap) {
            wx %= size;
            if (wx < 0)
              wx += size;
          }
          bool wrote = false;
          for (int x = rx0; x <= rx1; ++x) {
            const pixels_t px =
              static_cast<float> (x) * u::px + half_pixel - ax;
            const float t = has_length
                              ? saturate (ratio ((px * dx + py_dy) / length2))
                              : 0.0f;
            const pixels_t ox = px - t * dx;
            const pixels_t oy = py - t * dy;
            const pixels_t limit = half_a + half_diff * t + half_pixel;
            const auto dist2 = ox * ox + oy * oy;
            if (dist2 < limit * limit) {
              float covered = coverage (limit - sqrt (dist2));
              if (dashed && covered > 0.0f) {
                const pixels_t phase = fmod (along + t * length, dash_period);
                covered *=
                  coverage (std::min (phase, dash - phase) + half_pixel);
              }
              if (covered > 0.0f) {
                const auto value =
                  static_cast<std::uint8_t> (std::lround (covered * 255.0f));
                if (value > row_cover[wx]) {
                  row_cover[wx] = value;
                  wrote = true;
                }
              }
            }
            if (++wx == size && wrap)
              wx = 0;
          }
          if (wrote)
            row_dirty[static_cast<std::size_t> (wy)] = 1;
        }
      }
    };

    // The tops that stand over everything within a few hundred metres,
    // highest first, none crowding another.
    std::vector<ReliefMap::Summit>
    find_summits (const Lattice& ground,
                  const terrain::TerrainDomain& domain,
                  SurfaceElevation sea) {
      const meters_t spacing_x = domain.spacing_x ();
      const meters_t spacing_z = domain.spacing_z ();
      const meters_t period_x = domain.period_x ();
      const meters_t period_z = domain.period_z ();
      const plan_extent_t period = plan_extent (period_x, period_z);
      const std::size_t block =
        std::max<std::size_t> (1,
                               static_cast<std::size_t> (std::lround (
                                 ratio (200.0f * u::m / spacing_x))));
      const std::size_t across =
        std::max<std::size_t> (1, ground.width / block);
      const std::size_t down = std::max<std::size_t> (1, ground.height / block);
      struct Top {
        SurfaceElevation height = elevation (-1e9f);
        std::size_t column = 0, row = 0;
      };
      std::vector<Top> tops (across * down);
      const std::size_t col_limit = std::min (across * block, ground.width);
      parallel_chunks (down, 1, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t by = begin; by < end; ++by) {
          const std::size_t row_end =
            std::min ((by + 1) * block, ground.height);
          for (std::size_t row = by * block; row < row_end; ++row) {
            const std::size_t base = row * ground.width;
            for (std::size_t bx = 0; bx < across; ++bx) {
              const std::size_t col_start = bx * block;
              const std::size_t col_end =
                std::min (col_start + block, col_limit);
              Top& top = tops[by * across + bx];
              for (std::size_t column = col_start; column < col_end; ++column) {
                const SurfaceElevation height =
                  elevation (ground.values[base + column]);
                if (height > top.height)
                  top = { height, column, row };
              }
            }
          }
        }
      });

      std::vector<ReliefMap::Summit> found;
      const long reach = 2;
      for (std::size_t z = 0; z < down; ++z)
        for (std::size_t x = 0; x < across; ++x) {
          const Top& top = tops[z * across + x];
          if (top.height - sea < 30.0f * u::m)
            continue;
          bool highest = true;
          for (long dz = -reach; dz <= reach && highest; ++dz)
            for (long dx = -reach; dx <= reach; ++dx) {
              const std::size_t nx = static_cast<std::size_t> (
                (static_cast<long> (x) + dx + static_cast<long> (across)) %
                static_cast<long> (across));
              const std::size_t nz = static_cast<std::size_t> (
                (static_cast<long> (z) + dz + static_cast<long> (down)) %
                static_cast<long> (down));
              if (tops[nz * across + nx].height > top.height) {
                highest = false;
                break;
              }
            }
          if (highest)
            found.push_back (
              { plan_position (static_cast<float> (top.column) * spacing_x,
                               static_cast<float> (top.row) * spacing_z),
                top.height - sea });
        }
      std::sort (found.begin (),
                 found.end (),
                 [] (const ReliefMap::Summit& a, const ReliefMap::Summit& b) {
                   return a.above_sea != b.above_sea ? a.above_sea > b.above_sea
                          : z_of (a.position) != z_of (b.position)
                            ? z_of (a.position) < z_of (b.position)
                            : x_of (a.position) < x_of (b.position);
                 });
      // About a dozen to the ordinary world, and as thick on a wider one.
      const square_meters_t ordinary_area = 25.0e6f * u::m2;
      const std::size_t limit = static_cast<std::size_t> (
        std::max (3.0f, ratio (12.0f * period_x * period_z / ordinary_area)));
      std::vector<ReliefMap::Summit> kept;
      for (const ReliefMap::Summit& candidate : found) {
        if (kept.size () >= limit)
          break;
        const bool crowded = std::any_of (
          kept.begin (), kept.end (), [&] (const ReliefMap::Summit& other) {
            const plan_displacement_t apart =
              wrap_delta (candidate.position - other.position, period);
            return hypot (x_of (apart), z_of (apart)) < 650.0f * u::m;
          });
        if (!crowded)
          kept.push_back (candidate);
      }
      return kept;
    }

    // At the closest scales a 20 m world cell can occupy hundreds of
    // texels. Sample its corners once. Water and all live habitat fields
    // use this same bilinear stencil, including across the world seam.
    struct SurveyPoint {
      ElevationChange depth {};
      MapEcologySample cover;
    };

    struct SurveyCell {
      const SurveyPoint* north;
      const SurveyPoint* south;
      blend_weight_t x, z;

      auto bilinear (auto a, auto b, auto c, auto d) const {
        const auto n = a + (b - a) * ratio (x);
        const auto s = c + (d - c) * ratio (x);
        return n + (s - n) * ratio (z);
      }

      MapEcologySample ecology () const {
        using E = MapEcologySample;
        const auto read = [&] (auto field) {
          return bilinear (north[0].cover.*field,
                           north[1].cover.*field,
                           south[0].cover.*field,
                           south[1].cover.*field);
        };
        return { read (&E::forest),     read (&E::spruce),
                 read (&E::pine),       read (&E::birch),
                 read (&E::fell_birch), read (&E::dwarf_birch),
                 read (&E::sphagnum),   read (&E::lichen),
                 read (&E::grazing),    read (&E::erosion),
                 read (&E::wetness),    read (&E::snow_support),
                 read (&E::burn) };
      }

      ElevationChange depth () const {
        return bilinear (
          north[0].depth, north[1].depth, south[0].depth, south[1].depth);
      }

      // The derivative of *signed* water depth over one pixel. Taking a
      // central difference at the coarser hillshade spacing misses narrow
      // banks and makes a one-pixel shoreline flicker in and out.
      ElevationChange depth_change (scale_factor_t sx,
                                    scale_factor_t sz) const {
        const auto a = north[0].depth;
        const auto b = north[1].depth;
        const auto c = south[0].depth;
        const auto d = south[1].depth;
        const auto cross = (d - c) - (b - a);
        return hypot (((b - a) + cross * ratio (z)) * ratio (sx),
                      ((c - a) + cross * ratio (x)) * ratio (sz));
      }
    };

    struct SheetSpec {
      plan_position_t center = plan_position (0.0f, 0.0f);
      meters_t span_x = 0.0f * u::m;
      meters_t span_z = 0.0f * u::m;
      int size = 0;
      bool regional = false;
      ElevationChange highest_above_sea = 0.0f * u::m;
      std::shared_ptr<const terrain::FineTerrainSnapshot> fine;
      std::size_t first_row = 0;
      std::size_t strip_rows = 0;
      const std::function<map::ForestCover (plan_position_t)>* forest_fn =
        nullptr;
      const MapEcologySampler* ecology_fn = nullptr;
      const terrain::WaterView* water_view = nullptr;
      const MapStructures* structures = nullptr;
      ReliefMapOptions options {};
      RasterCache* cache = nullptr;
    };

    // Return true on a complete cache hit or after painting the final
    // strip. The caller owns both the pixels and the validated cache key.
    bool paint_sheet_impl (const map::SurfaceGeometry& surface,
                           const map::SurfaceReadings* readings,
                           const terrain::WaterSheets* water_sheets,
                           const terrain::RiverNetwork& rivers,
                           const terrain::TrailNetwork& trails,
                           const terrain::RoadNetwork& roads,
                           SurfaceElevation sea_level,
                           const SheetSpec& spec,
                           ReliefMap& sheet) {
      const terrain::TerrainDomain& domain = surface.domain ();
      const std::size_t width = domain.width ();
      const std::size_t height = domain.height ();
      const meters_t spacing_x = domain.spacing_x ();
      const meters_t spacing_z = domain.spacing_z ();
      const meters_t period_x = domain.period_x ();
      const meters_t period_z = domain.period_z ();
      const plan_extent_t period = plan_extent (period_x, period_z);
      const int size = spec.size;

      // Keep every input to the raster in the same list used for
      // invalidation. In particular grading can change the heights
      // without changing the original world recipe.
      const std::array columns {
        column_lattice<terrain::surface_elevation> (&surface, width, height),
        column_lattice<map::snow_support> (&surface, width, height),
        column_lattice<terrain::surface_elevation> (
          water_sheets, width, height),
        column_lattice<map::forest_cover> (readings, width, height),
        column_lattice<map::spruce_abundance> (readings, width, height),
        column_lattice<map::pine_abundance> (readings, width, height),
        column_lattice<map::birch_abundance> (readings, width, height),
        column_lattice<map::mountain_birch_abundance> (readings, width, height),
        column_lattice<map::sphagnum_abundance> (readings, width, height),
        column_lattice<map::sedge_abundance> (readings, width, height),
        column_lattice<map::heather_abundance> (readings, width, height),
        column_lattice<map::dwarf_birch_abundance> (readings, width, height),
        column_lattice<map::lichen_abundance> (readings, width, height),
        column_lattice<map::limestone_cover> (readings, width, height),
        column_lattice<map::bedrock_exposure> (readings, width, height),
        column_lattice<map::erosion_exposure> (readings, width, height),
        column_lattice<map::grazing_pressure> (readings, width, height),
        column_lattice<terrain::soil_wetness> (readings, width, height),
        column_lattice<map::burn_recency> (readings, width, height),
      };
      const auto& [ground,
                   snow_support_col,
                   level,
                   forest,
                   spruce_col,
                   pine_col,
                   birch_col,
                   fell_birch_col,
                   sphagnum_col,
                   sedge_col,
                   heather_col,
                   dwarf_birch_col,
                   lichen_col,
                   limestone_col,
                   bedrock_col,
                   erosion_col,
                   grazing_col,
                   wetness_col,
                   burn_col] = columns;
      const bool has_ecology = readings != nullptr && spruce_col.present ();

      sheet.size = size;
      sheet.period = period;
      sheet.rgba.resize (static_cast<std::size_t> (size) * size * 4);
      if (spec.regional) {
        sheet.highest_above_sea = spec.highest_above_sea;
      } else if (spec.first_row == 0) {
        std::vector<SurfaceElevation> row_high (height, sea_level);
        parallel_chunks (height, 64, [&] (std::size_t begin, std::size_t end) {
          for (std::size_t row = begin; row < end; ++row) {
            SurfaceElevation best = sea_level;
            const std::size_t base = row * width;
            for (std::size_t col = 0; col < width; ++col)
              best = std::max (best, elevation (ground.values[base + col]));
            row_high[row] = best;
          }
        });
        SurfaceElevation highest = sea_level;
        for (const SurfaceElevation value : row_high)
          highest = std::max (highest, value);
        sheet.highest_above_sea = highest - sea_level;
        sheet.summits = find_summits (ground, domain, sea_level);
      }

      const meters_t span_x = spec.regional ? spec.span_x : period_x;
      const meters_t span_z = spec.regional ? spec.span_z : period_z;
      const meters_t origin_x =
        spec.regional ? x_of (spec.center) - 0.5f * span_x : 0.0f * u::m;
      const meters_t origin_z =
        spec.regional ? z_of (spec.center) - 0.5f * span_z : 0.0f * u::m;
      const meters_t metres_x = span_x / static_cast<float> (size);
      const meters_t metres_z = span_z / static_cast<float> (size);
      const meters_t metres = 0.5f * (metres_x + metres_z);
      const pixels_t pen =
        spec.regional
          ? std::max (0.55f, static_cast<float> (size) / 900.0f) * u::px
          : static_cast<float> (size) / 2048.0f * u::px;
      const pixels_t half_size = 0.5f * static_cast<float> (size) * u::px;
      const auto across_world = [&] (meters_t x) {
        if (!spec.regional)
          return pixels (x / metres_x);
        const meters_t dx = wrap_delta (x - x_of (spec.center), period_x);
        return half_size + pixels (dx / metres_x);
      };
      const auto down_world = [&] (meters_t z) {
        if (!spec.regional)
          return pixels (z / metres_z);
        const meters_t dz = wrap_delta (z - z_of (spec.center), period_z);
        return half_size + pixels (dz / metres_z);
      };
      const auto delta_x_px = [&] (meters_t dx) {
        return pixels (dx / metres_x);
      };
      const auto delta_z_px = [&] (meters_t dz) {
        return pixels (dz / metres_z);
      };
      const meters_t clip_x = 0.5f * span_x + 120.0f * u::m;
      const meters_t clip_z = 0.5f * span_z + 120.0f * u::m;
      const auto segment_visible = [&] (const plan_position_t& a,
                                        const plan_displacement_t& ab,
                                        pixels_t& ax,
                                        pixels_t& az,
                                        pixels_t& bx,
                                        pixels_t& bz) {
        if (!spec.regional) {
          ax = pixels (x_of (a) / metres_x);
          az = pixels (z_of (a) / metres_z);
          bx = ax + delta_x_px (x_of (ab));
          bz = az + delta_z_px (z_of (ab));
          return true;
        }
        const meters_t dax =
          wrap_delta (x_of (a) - x_of (spec.center), period_x);
        const meters_t daz =
          wrap_delta (z_of (a) - z_of (spec.center), period_z);
        const meters_t dbx = dax + x_of (ab);
        const meters_t dbz = daz + z_of (ab);
        if ((dax < -clip_x && dbx < -clip_x) ||
            (dax > clip_x && dbx > clip_x) ||
            (daz < -clip_z && dbz < -clip_z) || (daz > clip_z && dbz > clip_z))
          return false;
        ax = half_size + pixels (dax / metres_x);
        az = half_size + pixels (daz / metres_z);
        bx = half_size + pixels (dbx / metres_x);
        bz = half_size + pixels (dbz / metres_z);
        return true;
      };

      const bool ink_wrap = !spec.regional;
      Ink river_bank_layer (size, ink_wrap);
      Ink river_layer (size, ink_wrap);
      Ink trail_halo_layer (size, ink_wrap);
      Ink trail_layer (size, ink_wrap);
      Ink casing_layer (size, ink_wrap);
      Ink road_layer (size, ink_wrap);
      Ink footpath_layer (size, ink_wrap);
      Ink old_road_layer (size, ink_wrap);
      Ink old_footpath_layer (size, ink_wrap);
      Ink sanctuary_halo_layer (size, ink_wrap);
      Ink sanctuary_layer (size, ink_wrap);
      Ink sightline_layer (size, ink_wrap);
      Ink tarmac_layer (size, ink_wrap);
      Ink pad_layer (size, ink_wrap);
      Ink marking_layer (size, ink_wrap);
      Ink pier_layer (size, ink_wrap);
      Ink building_shadow_layer (size, ink_wrap);
      Ink building_layer (size, ink_wrap);

      const square_meters_t least_area =
        std::max (square_meters_t (1.0f * u::m2), rivers.minimum_area);
      constexpr square_meters_t ordinary_sheet_area = 100.0e6f * u::m2;
      const square_meters_t view_area = span_x * span_z;
      const scale_factor_t sheet_area_scale =
        std::max (1.0f, ratio (view_area / ordinary_sheet_area)) *
        scale_factor[one];
      const square_meters_t ink_minimum_area =
        least_area * sheet_area_scale.numerical_value_in (one);
      const auto river_half = [&] (square_meters_t area) {
        return pen *
               std::clamp (0.42f +
                             0.22f * std::log2 (std::max (
                                       1.0f, ratio (area / ink_minimum_area))),
                           0.42f,
                           2.1f);
      };
      if (spec.options.include_vectors) {
        parallel_for (5, 1, [&] (std::size_t begin, std::size_t end) {
          for (std::size_t task = begin; task < end; ++task) {
            if (task == 0) {
              for (const terrain::RiverReach& reach : rivers.reaches) {
                const auto& points = reach.alignment.points;
                for (std::size_t i = 0; i + 1 < points.size (); ++i) {
                  if (points[i].contributing_area < ink_minimum_area &&
                      points[i + 1].contributing_area < ink_minimum_area)
                    continue;
                  const plan_position_t a = points[i].place;
                  const plan_displacement_t ab =
                    wrap_delta (points[i + 1].place - a, period);
                  pixels_t ax {}, az {}, bx {}, bz {};
                  if (!segment_visible (a, ab, ax, az, bx, bz))
                    continue;
                  const pixels_t ha = river_half (points[i].contributing_area);
                  const pixels_t hb =
                    river_half (points[i + 1].contributing_area);
                  river_layer.stroke (ax, az, bx, bz, ha, hb);
                  if (points[i].contributing_area >= 4.0f * ink_minimum_area ||
                      points[i + 1].contributing_area >=
                        4.0f * ink_minimum_area)
                    river_bank_layer.stroke (
                      ax, az, bx, bz, ha + 0.35f * pen, hb + 0.35f * pen);
                }
              }
            } else if (task == 1) {
              // The trail's circuit, closing on itself, in crisp red dashes.
              const auto& points = trails.alignment.points;
              pixels_t along = 0.0f * u::px;
              for (std::size_t i = 0; i < points.size () && points.size () > 1;
                   ++i) {
                const plan_position_t& a = points[i];
                const plan_position_t& b = points[(i + 1) % points.size ()];
                const plan_displacement_t ab = wrap_delta (b - a, period);
                pixels_t ax {}, az {}, bx {}, bz {};
                if (segment_visible (a, ab, ax, az, bx, bz)) {
                  trail_halo_layer.stroke (ax,
                                           az,
                                           bx,
                                           bz,
                                           1.45f * pen,
                                           1.45f * pen,
                                           along,
                                           6.8f * pen,
                                           4.2f * pen);
                  trail_layer.stroke (ax,
                                      az,
                                      bx,
                                      bz,
                                      0.92f * pen,
                                      0.92f * pen,
                                      along,
                                      6.8f * pen,
                                      4.2f * pen);
                }
                along += hypot (delta_x_px (x_of (ab)), delta_z_px (z_of (ab)));
              }
            } else if (task == 2) {
              // The planned roads: proportionate cased roads; footpaths in
              // dots.
              for (const terrain::Road& road : roads.roads) {
                pixels_t along = 0.0f * u::px;
                for (std::size_t i = 0; i + 1 < road.points.size (); ++i) {
                  const plan_position_t& a = road.points[i];
                  const plan_displacement_t ab =
                    wrap_delta (road.points[i + 1] - a, period);
                  pixels_t ax {}, az {}, bx {}, bz {};
                  const bool vis = segment_visible (a, ab, ax, az, bx, bz);
                  if (vis) {
                    const bool abandoned = road.abandoned > age_t {};
                    if (road.kind == terrain::Road::Kind::Road && abandoned) {
                      old_road_layer.stroke (ax,
                                             az,
                                             bx,
                                             bz,
                                             1.05f * pen,
                                             1.05f * pen,
                                             along,
                                             6.5f * pen,
                                             4.5f * pen);
                    } else if (road.kind == terrain::Road::Kind::Road) {
                      casing_layer.stroke (
                        ax, az, bx, bz, 2.15f * pen, 2.15f * pen);
                      road_layer.stroke (
                        ax, az, bx, bz, 1.32f * pen, 1.32f * pen);
                    } else if (abandoned) {
                      old_footpath_layer.stroke (ax,
                                                 az,
                                                 bx,
                                                 bz,
                                                 0.85f * pen,
                                                 0.85f * pen,
                                                 along,
                                                 4.8f * pen,
                                                 4.2f * pen);
                    } else {
                      footpath_layer.stroke (ax,
                                             az,
                                             bx,
                                             bz,
                                             0.90f * pen,
                                             0.90f * pen,
                                             along,
                                             2.5f * pen,
                                             3.5f * pen);
                    }
                  }
                  along +=
                    hypot (delta_x_px (x_of (ab)), delta_z_px (z_of (ab)));
                }
              }
            } else if (task == 3) {
              // Peak sanctuaries as refined surveyor triangles with subtle
              // intervisibility sightlines.
              for (const auto& [a, b] : roads.sightlines) {
                const terrain::RoadPlace& one = roads.places[a];
                const terrain::RoadPlace& two = roads.places[b];
                const plan_displacement_t one_to_two =
                  wrap_delta (two.at - one.at, period);
                pixels_t ax {}, az {}, bx {}, bz {};
                if (!segment_visible (one.at, one_to_two, ax, az, bx, bz))
                  continue;
                sightline_layer.stroke (ax,
                                        az,
                                        bx,
                                        bz,
                                        0.65f * pen,
                                        0.65f * pen,
                                        0.0f * u::px,
                                        8.0f * pen,
                                        7.0f * pen);
              }
              for (const terrain::RoadPlace& place : roads.places) {
                if (place.kind != terrain::RoadPlace::Kind::Sanctuary)
                  continue;
                const pixels_t cx = across_world (x_of (place.at));
                const pixels_t cz = down_world (z_of (place.at));
                const pixels_t r = 7.4f * pen;
                if (!ink_wrap &&
                    (pixels_value (cx + r) < 0.0f ||
                     pixels_value (cx - r) > static_cast<float> (size) ||
                     pixels_value (cz + r) < 0.0f ||
                     pixels_value (cz - r) > static_cast<float> (size)))
                  continue;
                const pixels_t top_x = cx, top_z = cz - r;
                const pixels_t left_x = cx - 0.87f * r, left_z = cz + 0.5f * r;
                const pixels_t right_x = cx + 0.87f * r,
                               right_z = cz + 0.5f * r;
                const pixels_t hw = 1.75f * pen;
                sanctuary_halo_layer.stroke (
                  top_x, top_z, left_x, left_z, hw, hw);
                sanctuary_halo_layer.stroke (
                  left_x, left_z, right_x, right_z, hw, hw);
                sanctuary_halo_layer.stroke (
                  right_x, right_z, top_x, top_z, hw, hw);
                const pixels_t w = 1.10f * pen;
                sanctuary_layer.stroke (top_x, top_z, left_x, left_z, w, w);
                sanctuary_layer.stroke (left_x, left_z, right_x, right_z, w, w);
                sanctuary_layer.stroke (right_x, right_z, top_x, top_z, w, w);
                sanctuary_layer.stroke (
                  cx, cz, cx, cz, 1.45f * pen, 1.45f * pen);
              }
            } else if (spec.structures &&
                       !spec.structures->footprints.empty ()) {
              // Built infrastructure footprints: farmhouses, barns, mills,
              // trailhead garages, piers, asphalt airstrip, and launch pads.
              for (const MapStructures::Footprint& fp :
                   spec.structures->footprints) {
                const pixels_t cx = across_world (x_of (fp.center));
                const pixels_t cz = down_world (z_of (fp.center));
                const plan_direction_t fwd = fp.forward;
                const pixels_t hw = pixels (fp.half_width / metres);
                const pixels_t hl = pixels (fp.half_length / metres);
                const pixels_t bound = std::max (hw, hl) + 4.0f * pen;
                if (!ink_wrap &&
                    (pixels_value (cx + bound) < 0.0f ||
                     pixels_value (cx - bound) > static_cast<float> (size) ||
                     pixels_value (cz + bound) < 0.0f ||
                     pixels_value (cz - bound) > static_cast<float> (size)))
                  continue;
                using Kind = MapStructures::Footprint::Kind;
                switch (fp.kind) {
                case Kind::Paving:
                  pad_layer.fill_oriented_rect (cx, cz, fwd, hw, hl);
                  break;
                case Kind::Town:
                case Kind::Building: {
                  const pixels_t bhw = std::max (hw, 1.25f * pen);
                  const pixels_t bhl = std::max (hl, 1.45f * pen);
                  building_shadow_layer.fill_oriented_rect (
                    cx + 0.75f * pen, cz + 0.85f * pen, fwd, bhw, bhl);
                  building_layer.fill_oriented_rect (cx, cz, fwd, bhw, bhl);
                  break;
                }
                case Kind::Runway: {
                  const pixels_t rhw = std::max (hw, 1.55f * pen);
                  const pixels_t rhl = std::max (hl, 6.0f * pen);
                  tarmac_layer.fill_oriented_rect (cx, cz, fwd, rhw, rhl);
                  const pixels_t inset = std::min (rhl * 0.14f, 3.0f * pen);
                  const pixels_t line_hl = std::max (0.0f * u::px, rhl - inset);
                  marking_layer.stroke (cx - plan_value (fwd).x () * line_hl,
                                        cz - plan_value (fwd).z () * line_hl,
                                        cx + plan_value (fwd).x () * line_hl,
                                        cz + plan_value (fwd).z () * line_hl,
                                        0.38f * pen,
                                        0.38f * pen,
                                        0.0f * u::px,
                                        3.2f * pen,
                                        2.4f * pen);
                  break;
                }
                case Kind::Helipad:
                case Kind::Pad: {
                  const pixels_t pr = std::max (std::max (hw, hl), 2.1f * pen);
                  pad_layer.fill_disc (cx, cz, pr);
                  if (pr >= 2.8f * pen)
                    marking_layer.fill_disc (
                      cx, cz, pr * 0.76f, std::max (0.4f * pen, pr * 0.62f));
                  break;
                }
                case Kind::Platform:
                case Kind::Pier: {
                  const pixels_t phw = std::max (hw, 0.75f * pen);
                  const pixels_t phl = std::max (hl, 1.8f * pen);
                  pier_layer.fill_oriented_rect (cx, cz, fwd, phw, phl);
                  break;
                }
                }
              }
            }
          }
        });
      }

      // Multidirectional Swiss/Imhof shaded relief combined with local
      // topographic openness and short-range directional NW cast shadows.
      const auto make_sun = [] (displacement_t v) {
        return unit_direction (normalized (displacement_value (v)));
      };
      const direction_t light_nw =
        make_sun (displacement (Vec3 (-0.64f, 0.48f, -0.60f)));
      const direction_t light_w =
        make_sun (displacement (Vec3 (-0.82f, 0.50f, -0.22f)));
      const direction_t light_n =
        make_sun (displacement (Vec3 (-0.22f, 0.50f, -0.82f)));
      const scale_factor_t exaggeration =
        (spec.regional ? 1.40f : 1.60f) * scale_factor[one];

      const ElevationChange relief =
        std::max (ElevationChange (60.0f * u::m), sheet.highest_above_sea);
      const ElevationChange interval =
        spec.regional             ? ElevationChange (10.0f * u::m)
        : relief > 1100.0f * u::m ? ElevationChange (25.0f * u::m)
        : relief > 450.0f * u::m  ? ElevationChange (20.0f * u::m)
                                  : ElevationChange (10.0f * u::m);
      sheet.contour_interval = interval;

      if (spec.first_row == 0 && spec.cache && !spec.cache->files.empty ()) {
        MOPPE_PROFILE_ZONE ("startup.lookup_relief");
        auto& cache = *spec.cache;
        // Bump when changing the base map's shading or sampling.
        constexpr std::uint64_t version = 2;
        cache.key = {
          version,
          static_cast<std::uint64_t> (size),
          width,
          height,
          std::bit_cast<std::uint32_t> (meters_value (period_x)),
          std::bit_cast<std::uint32_t> (meters_value (period_z)),
          std::bit_cast<std::uint32_t> (
            terrain::surface_elevation_value (sea_level)),
        };
        const auto first = cache.key.size ();
        cache.key.resize (first + columns.size ());
        parallel_for (columns.size (), 1, [&] (std::size_t lo, std::size_t hi) {
          for (std::size_t i = lo; i < hi; ++i)
            cache.key[first + i] = RasterCache::digest (columns[i].values);
        });
        {
          MOPPE_PROFILE_ZONE ("startup.read_relief");
          if (cache.load ({ sheet.rgba }))
            return true;
        }
      }

      const ElevationChange index_interval = 5.0f * interval;

      const meters_t max_span = std::max (span_x, span_z);
      const meters_t grid_step =
        spec.regional
          ? (max_span <= 1600.0f * u::m ? 500.0f * u::m : 1000.0f * u::m)
        : max_span > 85000.0f * u::m ? 10000.0f * u::m
        : max_span > 35000.0f * u::m ? 5000.0f * u::m
        : max_span > 15000.0f * u::m ? 2000.0f * u::m
                                     : 1000.0f * u::m;

      const bool use_bicubic = metres < 0.95f * std::max (spacing_x, spacing_z);
      const meters_t step_m = use_bicubic
                                ? std::max (metres, 0.25f * spacing_x)
                                : 0.75f * std::max (metres, spacing_x);
      auto fine = spec.fine;
      if (fine) {
        // A map can be centred far from the player and the refinement
        // window. Check the whole hillshade footprint before attempting
        // five fine lookups per texel, including both slope taps.
        const auto first = plan_position (origin_x - step_m, origin_z - step_m);
        const auto last = plan_position (origin_x + span_x + step_m,
                                         origin_z + span_z + step_m);
        if (!fine->height_revision (first, last).mask)
          fine.reset ();
      }
      const scale_factor_t sx = ratio (step_m / spacing_x) * scale_factor[one];
      const scale_factor_t sz = ratio (step_m / spacing_z) * scale_factor[one];

      // Broad-scale step (~4x local) for macro normal and valley ambient
      // occlusion without extra passes.
      const meters_t wide_step_m =
        std::clamp (4.0f * step_m, 14.0f * u::m, 48.0f * u::m);
      const scale_factor_t wide_sx =
        ratio (wide_step_m / spacing_x) * scale_factor[one];
      const scale_factor_t wide_sz =
        ratio (wide_step_m / spacing_z) * scale_factor[one];

      // 7-step NW cast-shadow raymarch offsets in lattice cells (fractional
      // for smooth regional interpolation, integer for fast whole-world bake).
      struct ShadowTap {
        long dx = 0;
        long dz = 0;
        float fdx = 0.0f;
        float fdz = 0.0f;
        meters_t dist = 0.0f * u::m;
      };
      constexpr std::array<meters_t, 7> shadow_base_m {
        7.0f * u::m,  15.0f * u::m,  27.0f * u::m, 44.0f * u::m,
        68.0f * u::m, 102.0f * u::m, 148.0f * u::m
      };
      const scale_factor_t shadow_scale =
        std::clamp (ratio (metres / (2.4f * u::m)), 0.85f, 3.0f) *
        scale_factor[one];
      std::array<ShadowTap, 7> shadow_taps {};
      for (std::size_t k = 0; k < shadow_taps.size (); ++k) {
        const meters_t dist_m = shadow_base_m[k] * ratio (shadow_scale);
        const meters_t off_x = -0.73f * dist_m;
        const meters_t off_z = -0.68f * dist_m;
        const float fdx = ratio (off_x / spacing_x);
        const float fdz = ratio (off_z / spacing_z);
        const long dx = static_cast<long> (std::lround (fdx));
        const long dz = static_cast<long> (std::lround (fdz));
        const meters_t actual_m =
          use_bicubic ? hypot (off_x, off_z)
                      : hypot (static_cast<float> (dx) * spacing_x,
                               static_cast<float> (dz) * spacing_z);
        shadow_taps[k] = { dx, dz, fdx, fdz, actual_m };
      }

      // Seamless periodic micro-noise cell counts (physically scaled in m).
      const auto woodland_detail = spec.regional
                                     ? smooth (4.1f * u::m, 1.4f * u::m, metres)
                                     : weight (0.f);
      // Mire hachures are chart symbols. At street scale their 25 m
      // dashes would be wider than houses. On the country sheet they
      // alias to single dots. Keep the wash at either extreme.
      const auto mire_detail =
        std::min (smooth (1.1f * u::m, 2.7f * u::m, metres),
                  smooth (8.5f * u::m, 4.f * u::m, metres));
      const auto noise_cells = [&] (meters_t lap, meters_t feature) {
        return static_cast<std::uint32_t> (
          std::clamp<long> (std::lround (ratio (lap / feature)),
                            8,
                            spec.regional ? 16384 : 4096));
      };
      // The broad sheet limits high frequency grain. On an 80 km
      // local survey the same cap made each crown almost 20 m across.
      const auto crown = (spec.regional ? 8.5f : 11.f) * u::m;
      const std::uint32_t crown_nx = noise_cells (period_x, crown);
      const std::uint32_t crown_nz = noise_cells (period_z, crown);
      const std::uint32_t stand_nx = noise_cells (period_x, 38.0f * u::m);
      const std::uint32_t stand_nz = noise_cells (period_z, 38.0f * u::m);
      const std::uint32_t macro_nx = noise_cells (period_x, 160.0f * u::m);
      const std::uint32_t macro_nz = noise_cells (period_z, 160.0f * u::m);
      const std::uint32_t ripple_nx = noise_cells (period_x, 42.0f * u::m);
      const std::uint32_t ripple_nz = noise_cells (period_z, 12.0f * u::m);

      const auto grid = [&] (meters_t along, meters_t metres_per_pixel) {
        const proportion_t t = share (ratio (along / grid_step));
        return weight (
          coverage (0.22f * pen + 0.5f * u::px -
                    pixels (std::fabs (ratio (t) - std::round (ratio (t))) *
                            grid_step / metres_per_pixel)));
      };

      const std::size_t sheet_size = static_cast<std::size_t> (size);
      std::vector<meters_t> x_world (sheet_size);
      std::vector<float> x_grid (sheet_size);
      std::vector<AxisTap> x_center (sheet_size);
      std::vector<AxisTap> x_east (sheet_size);
      std::vector<AxisTap> x_west (sheet_size);
      std::vector<AxisTap> x_wide_e_tap (sheet_size);
      std::vector<AxisTap> x_wide_w_tap (sheet_size);
      std::vector<std::size_t> x_wide_e (sheet_size);
      std::vector<std::size_t> x_wide_w (sheet_size);
      std::vector<NoiseAxis> x_crown (sheet_size);
      std::vector<NoiseAxis> x_crown_se (sheet_size);
      std::vector<NoiseAxis> x_stand (sheet_size);
      std::vector<NoiseAxis> x_macro (sheet_size);
      std::vector<NoiseAxis> x_ripple (sheet_size);
      std::vector<blend_weight_t> grid_x (sheet_size);
      for (int px = 0; px < size; ++px) {
        const meters_t x_m =
          origin_x + (static_cast<float> (px) + 0.5f) * metres_x;
        const scale_factor_t gx = ratio (x_m / spacing_x) * scale_factor[one];
        const std::size_t col = static_cast<std::size_t> (px);
        x_world[col] = x_m;
        x_grid[col] = ratio (gx);
        x_center[col] = wrap_axis (ratio (gx), width);
        x_east[col] = wrap_axis (ratio (gx + sx), width);
        x_west[col] = wrap_axis (ratio (gx - sx), width);
        x_wide_e_tap[col] = wrap_axis (ratio (gx + wide_sx), width);
        x_wide_w_tap[col] = wrap_axis (ratio (gx - wide_sx), width);
        x_wide_e[col] = wrap_index (
          static_cast<long> (std::floor (ratio (gx + wide_sx))), width);
        x_wide_w[col] = wrap_index (
          static_cast<long> (std::floor (ratio (gx - wide_sx))), width);
        const proportion_t ux = share (ratio (x_m / period_x));
        const proportion_t ux_se =
          share (ratio ((x_m + 3.8f * u::m) / period_x));
        x_crown[col] =
          noise_tap (ratio (ux) * static_cast<float> (crown_nx), crown_nx);
        x_crown_se[col] =
          noise_tap (ratio (ux_se) * static_cast<float> (crown_nx), crown_nx);
        x_stand[col] =
          noise_tap (ratio (ux) * static_cast<float> (stand_nx), stand_nx);
        x_macro[col] =
          noise_tap (ratio (ux) * static_cast<float> (macro_nx), macro_nx);
        x_ripple[col] =
          noise_tap (ratio (ux) * static_cast<float> (ripple_nx), ripple_nx);
        grid_x[col] =
          spec.options.include_grid ? grid (x_m, metres_x) : weight (0.0f);
      }

      // The play fields and water share the terrain grid. Only expand
      // the part visible on this page, and only when appreciably smaller
      // than the raster. Keep export-size and dense grids on the direct
      // path so a zoomed-out page never needs a second world-sized buffer.
      const auto step_x = ratio (metres_x / spacing_x) * scale_factor[one];
      const auto step_z = ratio (metres_z / spacing_z) * scale_factor[one];
      const auto columns_x =
        std::size_t (std::ceil (ratio (span_x / spacing_x))) + 2;
      const auto all_rows =
        std::size_t (std::ceil (ratio (span_z / spacing_z))) + 2;
      const auto strip_rows = spec.strip_rows;
      // Use the same interpolation as a single pass, but read only the
      // lattice rows touched by this strip, including its southern edge.
      const auto rows_z =
        std::min (all_rows,
                  std::size_t (std::ceil (
                    ratio (float (strip_rows) * metres_z / spacing_z))) +
                    3);
      const auto first_x = x_center.empty () ? 0u : x_center.front ().i0;
      const auto start_z = origin_z + (float (spec.first_row) + .5f) * metres_z;
      const auto first_z = wrap_axis (ratio (start_z / spacing_z), height).i0;
      std::vector<SurveyPoint> survey;
      if (spec.regional && spec.water_view && *spec.water_view &&
          columns_x <= 512 && all_rows <= 512 &&
          columns_x * all_rows <= sheet_size * sheet_size / 3) {
        survey.resize (columns_x * rows_z);
        parallel_chunks (rows_z, 12, [&] (std::size_t lo, std::size_t hi) {
          for (auto iz = lo; iz < hi; ++iz) {
            const auto z = (first_z + iz) % height;
            for (std::size_t ix = 0; ix < columns_x; ++ix) {
              const auto x = (first_x + ix) % width;
              const auto at =
                plan_position (float (x) * spacing_x, float (z) * spacing_z);
              auto& point = survey[iz * columns_x + ix];
              point.depth =
                spec.water_view->sample<terrain::surface_elevation> (
                  at_height (at, 0.f * u::m)) -
                elevation (ground.values[z * width + x]);
              if (spec.ecology_fn)
                point.cover = (*spec.ecology_fn) (at);
            }
          }
        });
      }
      const auto surveyed_cell = [&] (AxisTap x,
                                      AxisTap z) -> std::optional<SurveyCell> {
        if (survey.empty ())
          return {};
        const auto col = x.i0 + (x.i0 < first_x ? width : 0) - first_x;
        const auto row = z.i0 + (z.i0 < first_z ? height : 0) - first_z;
        if (col + 1 >= columns_x || row + 1 >= rows_z)
          return {};
        const auto north = survey.data () + row * columns_x + col;
        return SurveyCell { north, north + columns_x, x.t, z.t };
      };

      // On the square 2x base sheet each slope sample is the next
      // pixel's centre. Require identical wrapped taps (including their
      // weights) on the common x/z axis before reusing those heights.
      bool reuse = use_bicubic && !spec.regional && !fine && width == height &&
                   spacing_x == spacing_z;
      for (std::size_t i = 0; reuse && i < sheet_size; ++i)
        reuse = x_east[i] == x_center[(i + 1) % sheet_size] &&
                x_west[i] == x_center[i ? i - 1 : sheet_size - 1];

      const auto sample_ground = [&] (meters_t xm,
                                      meters_t zm,
                                      AxisTap xt,
                                      AxisTap zt) -> SurfaceElevation {
        if (fine) {
          if (const auto refined = fine->sample_height (plan_position (xm, zm)))
            return *refined;
        }
        return elevation (use_bicubic ? ground.sample_bicubic (xt, zt)
                                      : ground.sample_at (xt, zt));
      };

      const auto ink_over = [] (DisplayColor base,
                                const std::uint8_t* row,
                                DisplayColor ink,
                                scale_factor_t opacity,
                                std::size_t col) {
        if (!row)
          return base;
        const std::uint8_t c = row[col];
        if (c == 0)
          return base;
        return mix (
          base,
          ink,
          weight (ratio (opacity) * (static_cast<float> (c) / 255.0f)));
      };
      constexpr scale_factor_t full_opacity = 1.0f * scale_factor[one];
      const bool snow_column_ready = snow_support_col.present ();

      parallel_chunks (
        strip_rows, 32, [&] (std::size_t begin, std::size_t end) {
          begin += spec.first_row;
          end += spec.first_row;
          // A three-row rolling stencil per worker, with wrapped edges.
          using Row = std::vector<SurfaceElevation>;
          Row north, middle, south;
          const auto fill = [&] (Row& row, AxisTap z) {
            row.resize (sheet_size + 2);
            for (std::size_t x = 0; x < sheet_size; ++x)
              row[x + 1] = elevation (ground.sample_bicubic (x_center[x], z));
            row[0] = row[sheet_size];
            row[sheet_size + 1] = row[1];
          };
          if (reuse) {
            fill (middle, x_west[begin]);
            fill (south, x_center[begin]);
          }
          for (std::size_t py = begin; py < end; ++py) {
            if (reuse) {
              north.swap (middle);
              middle.swap (south);
              fill (south, x_east[py]);
            }
            const meters_t z_m =
              origin_z + (static_cast<float> (py) + 0.5f) * metres_z;
            const scale_factor_t gz =
              ratio (z_m / spacing_z) * scale_factor[one];
            const AxisTap zc = wrap_axis (ratio (gz), height);
            const AxisTap zs = wrap_axis (ratio (gz + sz), height);
            const AxisTap zn = wrap_axis (ratio (gz - sz), height);
            const AxisTap z_wide_s_tap =
              wrap_axis (ratio (gz + wide_sz), height);
            const AxisTap z_wide_n_tap =
              wrap_axis (ratio (gz - wide_sz), height);
            const std::size_t z_wide_s = wrap_index (
              static_cast<long> (std::floor (ratio (gz + wide_sz))), height);
            const std::size_t z_wide_n = wrap_index (
              static_cast<long> (std::floor (ratio (gz - wide_sz))), height);
            const proportion_t uz = share (ratio (z_m / period_z));
            const proportion_t uz_se =
              share (ratio ((z_m + 3.8f * u::m) / period_z));
            const NoiseAxis z_crown =
              noise_tap (ratio (uz) * static_cast<float> (crown_nz), crown_nz);
            const NoiseAxis z_crown_se = noise_tap (
              ratio (uz_se) * static_cast<float> (crown_nz), crown_nz);
            const NoiseAxis z_stand =
              noise_tap (ratio (uz) * static_cast<float> (stand_nz), stand_nz);
            const NoiseAxis z_macro =
              noise_tap (ratio (uz) * static_cast<float> (macro_nz), macro_nz);
            const NoiseAxis z_ripple = noise_tap (
              ratio (uz) * static_cast<float> (ripple_nz), ripple_nz);
            const blend_weight_t grid_z =
              spec.options.include_grid ? grid (z_m, metres_z) : weight (0.0f);
            const std::size_t row_base = py * sheet_size;
            const std::uint8_t* river_bank_row = river_bank_layer.row (py);
            const std::uint8_t* river_row = river_layer.row (py);
            const std::uint8_t* sightline_row = sightline_layer.row (py);
            const std::uint8_t* footpath_row = footpath_layer.row (py);
            const std::uint8_t* old_footpath_row = old_footpath_layer.row (py);
            const std::uint8_t* old_road_row = old_road_layer.row (py);
            const std::uint8_t* casing_row = casing_layer.row (py);
            const std::uint8_t* road_row = road_layer.row (py);
            const std::uint8_t* trail_halo_row = trail_halo_layer.row (py);
            const std::uint8_t* trail_row = trail_layer.row (py);
            const std::uint8_t* sanctuary_halo_row =
              sanctuary_halo_layer.row (py);
            const std::uint8_t* sanctuary_row = sanctuary_layer.row (py);
            const std::uint8_t* tarmac_row = tarmac_layer.row (py);
            const std::uint8_t* pad_row = pad_layer.row (py);
            const std::uint8_t* marking_row = marking_layer.row (py);
            const std::uint8_t* pier_row = pier_layer.row (py);
            const std::uint8_t* bld_shadow_row = building_shadow_layer.row (py);
            const std::uint8_t* building_row = building_layer.row (py);
            // Pre-wrap shadow-ray row indices and smooth taps for this
            // scanline.
            std::array<std::size_t, 7> shadow_rows {};
            std::array<AxisTap, 7> shadow_ztaps {};
            for (std::size_t k = 0; k < shadow_taps.size (); ++k) {
              shadow_rows[k] =
                wrap_index (static_cast<long> (zc.i0) + shadow_taps[k].dz,
                            height) *
                width;
              if (use_bicubic)
                shadow_ztaps[k] =
                  wrap_axis (ratio (gz) + shadow_taps[k].fdz, height);
            }
            const std::size_t row_zc = zc.i0 * width;
            const std::size_t row_ws = z_wide_s * width;
            const std::size_t row_wn = z_wide_n * width;

            for (int px = 0; px < size; ++px) {
              const std::size_t col = static_cast<std::size_t> (px);
              const meters_t x_m = x_world[col];
              const AxisTap xc = x_center[col];
              const AxisTap xe = x_east[col];
              const AxisTap xw = x_west[col];
              const auto cell = surveyed_cell (xc, zc);
              const SurfaceElevation h =
                reuse ? middle[col + 1] : sample_ground (x_m, z_m, xc, zc);
              const SurfaceElevation h_east =
                reuse ? middle[col + 2]
                      : sample_ground (x_m + step_m, z_m, xe, zc);
              const SurfaceElevation h_west =
                reuse ? middle[col] : sample_ground (x_m - step_m, z_m, xw, zc);
              const SurfaceElevation h_south =
                reuse ? south[col + 1]
                      : sample_ground (x_m, z_m + step_m, xc, zs);
              const SurfaceElevation h_north =
                reuse ? north[col + 1]
                      : sample_ground (x_m, z_m - step_m, xc, zn);
              const grade_t dhdx =
                ratio ((h_east - h_west) / (2.0f * step_m)) * grade[one];
              const grade_t dhdz =
                ratio ((h_south - h_north) / (2.0f * step_m)) * grade[one];
              const terrain::slope_t slope =
                std::sqrt (ratio (dhdx * dhdx + dhdz * dhdz)) *
                terrain::terrain_slope[one];
              const ElevationChange above = h - sea_level;

              // Macro-scale gradient and local topographic openness from 4
              // broader neighbours (interpolated on regional sheets so coarse
              // 20 m lattice squares never show through zoomed hills).
              const SurfaceElevation h_we =
                use_bicubic
                  ? elevation (ground.sample_at (x_wide_e_tap[col], zc))
                  : elevation (ground.values[row_zc + x_wide_e[col]]);
              const SurfaceElevation h_ww =
                use_bicubic
                  ? elevation (ground.sample_at (x_wide_w_tap[col], zc))
                  : elevation (ground.values[row_zc + x_wide_w[col]]);
              const SurfaceElevation h_ws =
                use_bicubic ? elevation (ground.sample_at (xc, z_wide_s_tap))
                            : elevation (ground.values[row_ws + xc.i0]);
              const SurfaceElevation h_wn =
                use_bicubic ? elevation (ground.sample_at (xc, z_wide_n_tap))
                            : elevation (ground.values[row_wn + xc.i0]);
              const grade_t dhdx_wide =
                ratio ((h_we - h_ww) / (2.0f * wide_step_m)) * grade[one];
              const grade_t dhdz_wide =
                ratio ((h_ws - h_wn) / (2.0f * wide_step_m)) * grade[one];
              const SurfaceElevation h_wide_avg =
                elevation (0.25f * (terrain::surface_elevation_value (h_we) +
                                    terrain::surface_elevation_value (h_ww) +
                                    terrain::surface_elevation_value (h_ws) +
                                    terrain::surface_elevation_value (h_wn)));
              const grade_t openness =
                ratio ((h - h_wide_avg) / wide_step_m) * grade[one];

              // Seamless periodic multi-scale earth & canopy grain.
              const proportion_t crown_n =
                sample_noise (x_crown[col], z_crown, 11u);
              const proportion_t crown_se =
                sample_noise (x_crown_se[col], z_crown_se, 11u);
              const proportion_t stand_n =
                sample_noise (x_stand[col], z_stand, 29u);
              const proportion_t macro_n =
                sample_noise (x_macro[col], z_macro, 53u);
              const proportion_t high =
                share (saturate (ratio (above / relief)));

              // ---- 1. Natural ecological ground & forest albedo ----
              DisplayColor open =
                mix (valley_meadow,
                     upland_heath,
                     smooth (share (0.06f), share (0.44f), high));
              open = mix (
                open, alpine_fell, smooth (share (0.38f), share (0.72f), high));
              open = mix (open,
                          summit_scree,
                          smooth (share (0.70f), share (0.98f), high));

              proportion_t spruce_a = share (0.0f);
              proportion_t pine_a = share (0.0f);
              proportion_t birch_a = share (0.0f);
              proportion_t fell_birch_a = share (0.0f);
              proportion_t bedrock_a = share (0.0f);
              proportion_t limestone_a = share (0.0f);
              proportion_t erosion_a = share (0.0f);
              proportion_t bog_a = share (0.0f);
              proportion_t eco_snow_sup = share (-1.0f);
              map::ForestCover cover = 0.0f * map::forest_cover[one];
              bool cover_ready = false;

              if (has_ecology) {
                const auto read_eco = [&] (const Lattice& lat) {
                  return share (saturate (use_bicubic
                                            ? lat.sample_at (xc, zc)
                                            : lat.nearest_at (xc, zc)));
                };
                spruce_a = read_eco (spruce_col);
                pine_a = read_eco (pine_col);
                birch_a = read_eco (birch_col);
                fell_birch_a = read_eco (fell_birch_col);
                const proportion_t sphag = read_eco (sphagnum_col);
                const proportion_t sedge = read_eco (sedge_col);
                const proportion_t wet_s = read_eco (wetness_col);
                bog_a = std::max (sphag, 0.72f * sedge);
                const proportion_t heath =
                  share (saturate (ratio (read_eco (heather_col)) +
                                   0.85f * ratio (read_eco (dwarf_birch_col))));
                const proportion_t lich = read_eco (lichen_col);
                limestone_a = read_eco (limestone_col);
                bedrock_a = read_eco (bedrock_col);
                erosion_a = read_eco (erosion_col);
                const proportion_t graze = read_eco (grazing_col);
                const proportion_t burn = read_eco (burn_col);

                if (graze > share (0.05f))
                  open =
                    mix (open, pasture_meadow, weight (0.70f * ratio (graze)));
                if (heath > share (0.05f))
                  open =
                    mix (open, heather_moor, weight (0.72f * ratio (heath)));
                if (lich > share (0.05f))
                  open = mix (open, lichen_fell, weight (0.68f * ratio (lich)));
                if (limestone_a > share (0.08f))
                  open = mix (
                    open, limestone_pale, weight (0.48f * ratio (limestone_a)));
                if (bog_a > share (0.08f)) {
                  const DisplayColor mire =
                    mix (bog_peat,
                         bog_wet,
                         weight (saturate (0.65f * ratio (wet_s))));
                  open = mix (open, mire, weight (0.78f * ratio (bog_a)));
                }
                if (burn > share (0.05f))
                  open = mix (open, burn_scar, weight (0.55f * ratio (burn)));
              } else if (spec.ecology_fn) {
                const MapEcologySample eco =
                  cell ? cell->ecology ()
                       : (*spec.ecology_fn) (plan_position (x_m, z_m));
                cover = eco.forest;
                cover_ready = true;
                spruce_a = eco.spruce;
                pine_a = eco.pine;
                birch_a = eco.birch;
                fell_birch_a = eco.fell_birch;
                bog_a = eco.sphagnum;
                erosion_a = eco.erosion;
                eco_snow_sup = eco.snow_support;
                if (eco.grazing > share (0.05f))
                  open = mix (
                    open, pasture_meadow, weight (0.70f * ratio (eco.grazing)));
                if (eco.dwarf_birch > share (0.05f))
                  open = mix (open,
                              heather_moor,
                              weight (0.68f * ratio (eco.dwarf_birch)));
                if (eco.lichen > share (0.05f))
                  open = mix (
                    open, lichen_fell, weight (0.68f * ratio (eco.lichen)));
                if (bog_a > share (0.08f)) {
                  const DisplayColor mire =
                    mix (bog_peat,
                         bog_wet,
                         weight (saturate (0.65f * ratio (eco.wetness))));
                  open = mix (open, mire, weight (0.78f * ratio (bog_a)));
                }
                if (eco.burn > share (0.05f))
                  open =
                    mix (open, burn_scar, weight (0.55f * ratio (eco.burn)));
              } else {
                // Regional sheet fallback: organic elevation & noise species.
                const proportion_t dec = share (saturate (
                  0.35f + 0.55f * ratio (macro_n) - 0.30f * ratio (high)));
                spruce_a = share (1.0f) - dec;
                birch_a = 0.75f * dec;
                pine_a = share (0.25f);
                fell_birch_a = share (
                  ratio (smooth (share (0.36f), share (0.64f), high)) * 0.6f);
              }

              // Subtle paper-print earth tone variation on open ground.
              const scale_factor_t earth_grain =
                (0.975f + 0.035f * ratio (stand_n) + 0.015f * ratio (crown_n)) *
                scale_factor[one];
              open = scale_tint (open, earth_grain);

              // Boreal forest canopy: harmonious species wash + subtle grain.
              if (!cover_ready)
                cover = spec.forest_fn
                          ? (*spec.forest_fn) (plan_position (x_m, z_m))
                          : forest.sample_at (xc, zc) * map::forest_cover[one];
              // Organic forest border modulation without gritty speckling.
              const proportion_t crown_edge = share (
                saturate (ratio (cover) + 0.08f * (ratio (crown_n) - 0.5f)));
              const blend_weight_t wooded =
                smooth (share (0.18f), share (0.56f), crown_edge);

              DisplayColor color = open;
              if (wooded > weight (0.002f)) {
                // Autumn birch shifts gently between olive-sage and warm gold.
                const proportion_t ripen = share (saturate (
                  0.32f + 0.45f * ratio (stand_n) + 0.28f * ratio (high) +
                  0.10f * (ratio (crown_n) - 0.5f)));
                DisplayColor birch_tint =
                  mix (birch_green,
                       birch_gold,
                       weight (saturate (ratio (ripen) * 1.35f)));
                birch_tint =
                  mix (birch_tint,
                       birch_amber,
                       weight (saturate ((ratio (ripen) - 0.62f) * 1.8f)));

                const blend_weight_t w_spruce =
                  weight (0.05f + 1.15f * ratio (spruce_a));
                const blend_weight_t w_pine = weight (0.85f * ratio (pine_a));
                const blend_weight_t w_birch = weight (1.05f * ratio (birch_a));
                const blend_weight_t w_fell =
                  weight (0.90f * ratio (fell_birch_a));
                const blend_weight_t w_sum =
                  w_spruce + w_pine + w_birch + w_fell;
                DisplayColor canopy ((spruce_canopy.red * ratio (w_spruce) +
                                      pine_canopy.red * ratio (w_pine) +
                                      birch_tint.red * ratio (w_birch) +
                                      fell_birch_tint.red * ratio (w_fell)) /
                                       ratio (w_sum),
                                     (spruce_canopy.green * ratio (w_spruce) +
                                      pine_canopy.green * ratio (w_pine) +
                                      birch_tint.green * ratio (w_birch) +
                                      fell_birch_tint.green * ratio (w_fell)) /
                                       ratio (w_sum),
                                     (spruce_canopy.blue * ratio (w_spruce) +
                                      pine_canopy.blue * ratio (w_pine) +
                                      birch_tint.blue * ratio (w_birch) +
                                      fell_birch_tint.blue * ratio (w_fell)) /
                                       ratio (w_sum));

                // At walking scale the stipple carries most of the detail.
                // Keep the diagonal light on the wash sufficiently quiet
                // that the crown lattice cannot compete with the contours.
                const auto light = spec.regional ? .05f : .14f;
                const scale_factor_t crown_lift =
                  std::clamp (1.0f +
                                (ratio (crown_n) - ratio (crown_se)) * light +
                                (ratio (crown_n) - 0.5f) * 0.06f +
                                (ratio (stand_n) - 0.5f) * 0.06f,
                              0.93f,
                              1.06f) *
                  scale_factor[one];
                canopy = scale_tint (canopy, crown_lift);
                if (woodland_detail > weight (.002f))
                  canopy = scale_tint (
                    canopy,
                    canopy_stipple (x_crown[col], z_crown, woodland_detail));
                color = mix (open,
                             canopy,
                             (.88f + .065f * ratio (woodland_detail)) * wooded);
              }

              // Subtle Nordic wetland mire-tuft texture on open bogs.
              if (mire_detail > weight (.002f) && bog_a > share (.28f) &&
                  wooded < weight (.45f)) {
                const scale_factor_t bog_band =
                  std::sin (meters_value (z_m) * 0.34f +
                            ratio (stand_n) * 3.1f) *
                  scale_factor[one];
                const scale_factor_t bog_dash =
                  std::sin (meters_value (x_m) * 0.12f +
                            ratio (macro_n) * 6.0f) *
                  scale_factor[one];
                if (bog_band > .87f * scale_factor[one] &&
                    bog_dash > .33f * scale_factor[one])
                  color = mix (color,
                               mire_hatch_ink,
                               weight (.19f * ratio (mire_detail) *
                                       ratio (bog_a) * (1.f - ratio (wooded))));
              }

              // ---- 2. Sculpted granite/limestone cliffs & talus scree ----
              const blend_weight_t cliff_slope =
                smooth (0.34f * terrain::terrain_slope[one],
                        0.88f * terrain::terrain_slope[one],
                        slope);
              const blend_weight_t rock_mix = weight (saturate (
                ratio (cliff_slope) *
                  (0.45f + 0.55f * ratio (smooth (
                                     share (0.10f), share (0.42f), high))) +
                0.65f * ratio (bedrock_a) +
                0.35f * ratio (cliff_slope) * ratio (erosion_a)));
              if (rock_mix > weight (0.01f)) {
                // Strike-aligned bedding & fracture texture across steep walls.
                const proportion_t strata = share (
                  0.5f +
                  0.5f * std::sin (above.numerical_value_in (u::m) * 0.42f +
                                   ratio (crown_n) * 3.4f));
                DisplayColor rock =
                  mix (granite_dark,
                       granite_light,
                       weight (saturate (0.35f + 0.40f * ratio (strata) +
                                         0.25f * ratio (crown_n))));
                if (limestone_a > share (0.1f))
                  rock = mix (
                    rock, limestone_pale, weight (0.55f * ratio (limestone_a)));
                color = mix (color, rock, 0.86f * rock_mix);
              }

              // ---- 3. Climatic alpine snowfields (matching 3D snowline) ----
              const proportion_t snow_sup =
                eco_snow_sup >= share (0.0f) ? eco_snow_sup
                : snow_column_ready
                  ? share (saturate (snow_support_col.sample_at (xc, zc)))
                  : share (ratio (smooth (share (0.54f), share (0.78f), high)));
              const proportion_t lee = share (saturate (
                0.5f + 0.5f * (-0.80f * ratio (dhdz) + 0.60f * ratio (dhdx))));
              const blend_weight_t snow_raw = weight (
                ratio (smooth (share (0.57f),
                               share (0.77f),
                               share (ratio (high) + 0.05f * ratio (lee) +
                                      0.08f * (ratio (stand_n) - 0.5f)))) *
                ratio (smooth (share (0.46f), share (0.74f), snow_sup)));
              const blend_weight_t snow_cliff_cut =
                weight (1.0f) - smooth (0.58f * terrain::terrain_slope[one],
                                        1.02f * terrain::terrain_slope[one],
                                        slope);
              const blend_weight_t snow_w =
                weight (saturate (ratio (snow_raw) * ratio (snow_cliff_cut) *
                                  (1.0f - 0.55f * ratio (wooded))));
              if (snow_w > weight (0.005f))
                color = mix (color, alpine_snow, snow_w);

              // ---- 4. Sample water depth early so coastlines get beaches ----
              const auto sample_water = [&] (meters_t xm,
                                             meters_t zm,
                                             AxisTap xt,
                                             AxisTap zt) -> SurfaceElevation {
                if (spec.water_view && *spec.water_view)
                  return spec.water_view->sample<terrain::surface_elevation> (
                    at_height (plan_position (xm, zm), 0.0f * u::m));
                return elevation (level.sample_at (xt, zt));
              };
              const SurfaceElevation coarse_h =
                elevation (ground.sample_at (xc, zc));
              const SurfaceElevation water_level =
                cell ? coarse_h + cell->depth ()
                     : sample_water (x_m, z_m, xc, zc);
              const ElevationChange depth = water_level - coarse_h;
              pixels_t shore = 0.0f * u::px;
              blend_weight_t wet = weight (0.0f);
              // Cover both sides of the actual bank. Only cells with
              // some water get a shoreline, since a dry flat has equal
              // ground and water levels, hence also zero depth.
              constexpr auto film = .008f * u::m;
              const auto bank = [&] (ElevationChange change) {
                shore =
                  pixels ((depth - film) /
                          std::max (change, ElevationChange (.003f * u::m)));
                wet = smooth (-.78f * u::px, .78f * u::px, shore);
              };
              if (cell) {
                if (std::max ({ cell->north[0].depth,
                                cell->north[1].depth,
                                cell->south[0].depth,
                                cell->south[1].depth }) > film)
                  bank (cell->depth_change (step_x, step_z));
              } else if (depth > 0.12f * u::m ||
                         (spec.regional && abs (depth) > .0005f * u::m)) {
                const ElevationChange d_east =
                  sample_water (x_m + step_m, z_m, xe, zc) -
                  elevation (ground.sample_at (xe, zc));
                const ElevationChange d_west =
                  sample_water (x_m - step_m, z_m, xw, zc) -
                  elevation (ground.sample_at (xw, zc));
                const ElevationChange d_south =
                  sample_water (x_m, z_m + step_m, xc, zs) -
                  elevation (ground.sample_at (xc, zs));
                const ElevationChange d_north =
                  sample_water (x_m, z_m - step_m, xc, zn) -
                  elevation (ground.sample_at (xc, zn));
                const auto slope_depth =
                  hypot (d_east - d_west, d_south - d_north) / (2.0f * step_m);
                if (spec.regional) {
                  if (std::max ({ depth, d_east, d_west, d_south, d_north }) >
                      film)
                    bank (ElevationChange (ratio (slope_depth) * metres));
                } else {
                  // The overview generalises the shallowest streams into
                  // vector strokes at its much coarser scale.
                  const auto slope = std::max (ratio (slope_depth), .02f) *
                                     terrain::terrain_slope[one];
                  shore = pixels ((depth - .06f * u::m) / (slope * metres));
                  wet = weight (coverage (.5f * u::px + shore));
                }
              }

              // Gentle sandy/pebble coast & lakeshore rim right above water.
              if (wet < weight (0.99f) && above > -0.3f * u::m &&
                  above < 2.2f * u::m && depth > -2.2f * u::m) {
                const blend_weight_t near_water =
                  smooth (2.2f * u::m, 0.05f * u::m, -depth);
                const blend_weight_t gentle =
                  weight (1.0f) - smooth (0.14f * terrain::terrain_slope[one],
                                          0.38f * terrain::terrain_slope[one],
                                          slope);
                const DisplayColor beach =
                  mix (wet_granite, shore_sand, gentle);
                color = mix (color,
                             beach,
                             weight (0.68f * ratio (near_water) *
                                     (1.0f - 0.65f * ratio (wooded))));
              }

              // ---- 5. Multi-scale hillshade + valley AO + NW cast shadow ----
              const grade_t nx =
                -(0.72f * dhdx + 0.28f * dhdx_wide) * ratio (exaggeration);
              const grade_t nz =
                -(0.72f * dhdz + 0.28f * dhdz_wide) * ratio (exaggeration);
              const scale_factor_t inv_n =
                (1.0f / std::sqrt (ratio (nx * nx) + 1.0f + ratio (nz * nz))) *
                scale_factor[one];
              const auto shade_for = [&] (const direction_t& dir) {
                const Vec3& s = direction_value (dir);
                return ((ratio (nx) * s[0] + s[1] + ratio (nz) * s[2]) *
                          ratio (inv_n) -
                        s[1]) *
                       scale_factor[one];
              };
              const scale_factor_t lit = 0.68f * shade_for (light_nw) +
                                         0.20f * shade_for (light_w) +
                                         0.12f * shade_for (light_n);

              // Short-to-medium range NW cast shadows (dry land only).
              blend_weight_t cast_shadow = weight (0.0f);
              if (wet < weight (0.99f)) {
                grade_t max_excess = 0.0f * grade[one];
                for (std::size_t k = 0; k < shadow_taps.size (); ++k) {
                  const ShadowTap& tap = shadow_taps[k];
                  if (tap.dist <= 1.0f * u::m)
                    continue;
                  SurfaceElevation h_ray = h;
                  if (use_bicubic) {
                    const AxisTap sxt =
                      wrap_axis (x_grid[col] + tap.fdx, width);
                    h_ray = elevation (ground.sample_at (sxt, shadow_ztaps[k]));
                  } else {
                    const std::size_t sx_idx =
                      wrap_index (static_cast<long> (xc.i0) + tap.dx, width);
                    h_ray = elevation (ground.values[shadow_rows[k] + sx_idx]);
                  }
                  const grade_t excess =
                    ratio ((h_ray - h) / tap.dist) * grade[one] -
                    0.42f * grade[one];
                  if (excess > max_excess)
                    max_excess = excess;
                }
                cast_shadow = weight (saturate (ratio (max_excess) * 2.2f));
              }

              const DisplayColor shade_target =
                mix (shadow_ink, snow_shadow_ink, snow_w);
              const DisplayColor light_target =
                mix (light_ink, snow_light_ink, snow_w);
              if (lit < 0.0f * scale_factor[one]) {
                color = mix (color,
                             shade_target,
                             weight (saturate (-0.34f * ratio (lit))));
              } else {
                const scale_factor_t direct =
                  lit * (1.0f - 0.55f * ratio (cast_shadow));
                color = mix (color,
                             light_target,
                             weight (saturate (0.44f * ratio (direct))));
              }
              if (cast_shadow > weight (0.005f)) {
                const blend_weight_t cs_strength = weight (
                  (0.16f - 0.04f * ratio (snow_w)) * ratio (cast_shadow));
                color = mix (color, shade_target, cs_strength);
              }

              // Subtle valley occlusion & crisp ridge highlight (Imhof
              // clarity).
              if (openness < 0.0f * grade[one]) {
                const blend_weight_t ao =
                  weight (saturate (-ratio (openness) * 1.15f) * 0.11f);
                color = mix (color, valley_ao_ink, ao);
              } else if (openness > 0.02f * grade[one]) {
                const blend_weight_t ridge = weight (
                  saturate ((ratio (openness) - 0.02f) * 1.25f) * 0.14f);
                color = mix (color, light_target, ridge);
              }

              // ---- 6. Crisp engraved contours (sepia land / glacial snow)
              // ----
              const auto line = [&] (ElevationChange value,
                                     ElevationChange every,
                                     terrain::slope_t gradient,
                                     pixels_t half_width) {
                const scale_factor_t t =
                  ratio (value / every) * scale_factor[one];
                const ElevationChange off =
                  std::fabs (ratio (t) - std::round (ratio (t))) * every;
                return coverage (
                  half_width + 0.5f * u::px -
                  pixels (off / std::max<ElevationChange> (gradient * metres,
                                                           1e-4f * u::m)));
              };
              const terrain::slope_t steepness =
                std::max (slope, 0.004f * terrain::terrain_slope[one]);

              if (spec.options.include_contours &&
                  wet < 1.0f * blend_weight[one] && above > 0.5f * interval) {
                const pixels_t between =
                  pixels (interval / (steepness * metres));
                const blend_weight_t cliff_fade =
                  weight (1.0f) - smooth (0.52f * terrain::terrain_slope[one],
                                          0.92f * terrain::terrain_slope[one],
                                          slope);
                const blend_weight_t fine_c =
                  0.32f * ratio (cliff_fade) *
                  line (above, interval, steepness, 0.24f * pen) *
                  smooth (2.8f * pen, 5.6f * pen, between);
                const blend_weight_t heavy_c =
                  0.58f * line (above, index_interval, steepness, 0.48f * pen) *
                  smooth (0.85f * pen, 2.0f * pen, between);
                const DisplayColor c_ink =
                  mix (contour_ink, snow_contour_ink, snow_w);
                color = mix (color, c_ink, std::max (fine_c, heavy_c));
              }

              // ---- 7. Photorealistic bathymetric water & shorelines ----
              if (wet > 0.0f * blend_weight[one]) {
                const bool sea = water_level < sea_level + 0.35f * u::m;
                DisplayColor wash =
                  sea ? mix (mix (sea_shoal,
                                  sea_mid,
                                  smooth (0.0f * u::m, 8.0f * u::m, depth)),
                             sea_deep,
                             smooth (7.0f * u::m, 42.0f * u::m, depth))
                      : mix (mix (lake_shoal,
                                  lake_mid,
                                  smooth (0.0f * u::m, 5.0f * u::m, depth)),
                             lake_deep,
                             smooth (5.0f * u::m, 26.0f * u::m, depth));

                // Subtle submerged bathymetric relief in coastal shallows.
                const blend_weight_t shallow_vis =
                  weight (1.0f) - smooth (0.5f * u::m, 18.0f * u::m, depth);
                if (shallow_vis > weight (0.01f)) {
                  const scale_factor_t sub_shade =
                    (1.0f +
                     std::clamp (ratio (lit) * 0.22f * ratio (shallow_vis),
                                 -0.14f,
                                 0.14f)) *
                    scale_factor[one];
                  wash = scale_tint (wash, sub_shade);
                }

                // Subtle wind-streak ripple texture across open water.
                const proportion_t rip =
                  sample_noise (x_ripple[col], z_ripple, 97u);
                wash = scale_tint (
                  wash, (0.975f + 0.050f * ratio (rip)) * scale_factor[one]);

                // Delicate bathymetric depth contours in deeper water.
                if (depth > 0.5f * interval) {
                  const pixels_t between =
                    pixels (interval / (steepness * metres));
                  wash = mix (
                    wash,
                    sounding_ink,
                    0.26f *
                      line (depth, 2.0f * interval, steepness, 0.28f * pen) *
                      smooth (3.0f * pen, 6.0f * pen, 2.0f * between));
                }

                // Subtle pale shoal foam ribbon right inside open coastlines.
                if (sea && shore > 0.4f * pen && shore < 2.6f * pen) {
                  const blend_weight_t foam = weight (
                    0.22f * ratio (smooth (0.3f * pen, 1.0f * pen, shore)) *
                    (1.0f - ratio (smooth (1.2f * pen, 2.6f * pen, shore))));
                  wash = mix (wash, shore_foam, foam);
                }

                color = mix (color, wash, wet);
                const auto edge =
                  spec.regional
                    ? .38f *
                        (weight (1.f) - smooth (0.f * u::px,
                                                .48f * pen + .58f * u::px,
                                                abs (shore - .36f * u::px)))
                    : weight (0.76f * coverage (0.42f * pen + 0.5f * u::px -
                                                abs (shore)));
                color = mix (color, shore_ink, edge);
              }

              // ---- 8. Rivers, subtle grid, ways, and built structures ----
              color = ink_over (color,
                                river_bank_row,
                                river_bank_ink,
                                0.55f * scale_factor[one],
                                col);
              color = ink_over (
                color, river_row, river_ink, 0.94f * scale_factor[one], col);

              const blend_weight_t grid_w = std::max (grid_x[col], grid_z);
              if (grid_w > 0.0f * blend_weight[one])
                color = mix (color, grid_ink, 0.16f * grid_w);

              color = ink_over (color,
                                sightline_row,
                                sightline_ink,
                                0.62f * scale_factor[one],
                                col);
              color = ink_over (color,
                                footpath_row,
                                footpath_ink,
                                0.92f * scale_factor[one],
                                col);
              color = ink_over (color,
                                old_footpath_row,
                                old_way_ink,
                                0.80f * scale_factor[one],
                                col);
              color = ink_over (color,
                                old_road_row,
                                old_way_ink,
                                0.92f * scale_factor[one],
                                col);
              color =
                ink_over (color, tarmac_row, tarmac_ink, full_opacity, col);
              color =
                ink_over (color, pad_row, concrete_pad_ink, full_opacity, col);
              color = ink_over (color,
                                marking_row,
                                marking_ink,
                                0.85f * scale_factor[one],
                                col);
              color = ink_over (
                color, casing_row, road_casing_ink, full_opacity, col);
              color = ink_over (color, road_row, road_ink, full_opacity, col);
              color = ink_over (color,
                                trail_halo_row,
                                trail_halo_ink,
                                0.40f * scale_factor[one],
                                col);
              color = ink_over (
                color, trail_row, trail_ink, 0.96f * scale_factor[one], col);
              color = ink_over (color, pier_row, pier_ink, full_opacity, col);
              color = ink_over (color,
                                bld_shadow_row,
                                building_shadow_ink,
                                0.45f * scale_factor[one],
                                col);
              color = ink_over (
                color, building_row, building_roof_ink, full_opacity, col);
              color = ink_over (color,
                                sanctuary_halo_row,
                                sanctuary_halo_ink,
                                0.58f * scale_factor[one],
                                col);
              color = ink_over (
                color, sanctuary_row, sanctuary_ink, full_opacity, col);

              std::uint8_t* out = &sheet.rgba[(row_base + col) * 4];
              out[0] = static_cast<std::uint8_t> (
                std::lround (saturate (color.red) * 255.0f));
              out[1] = static_cast<std::uint8_t> (
                std::lround (saturate (color.green) * 255.0f));
              out[2] = static_cast<std::uint8_t> (
                std::lround (saturate (color.blue) * 255.0f));
              out[3] = 255;
            }
          }
        });
      if (spec.first_row + strip_rows < sheet_size)
        return false;
      if (spec.cache && !spec.cache->files.empty ()) {
        MOPPE_PROFILE_ZONE ("startup.save_relief");
        spec.cache->save ({ sheet.rgba });
      }
      return true;
    }
  }

  BaseRelief::BaseRelief (const GeneratedWorld& world, RasterFiles files)
      : m_world (world), m_cache { .files = std::move (files) },
        m_size (2 * world.recipe ().resolution ()) {
#ifdef __EMSCRIPTEN__
    m_size = std::min (2048, m_size);
    // Skip even the field hashes if the browser store isn't ready.
    if (!m_cache.files.empty () &&
        !EM_ASM_INT (
          { return Module['moppeOpenRelief'](UTF8ToString ($0)); },
          m_cache.files.bundled.c_str ()))
      m_cache.files = {};
#else
    m_size = std::min (4096, m_size);
#endif
  }

  BaseRelief::~BaseRelief () {
#ifdef __EMSCRIPTEN__
    // On interruption the partial pixels are still private. The writable
    // slot exists only after a complete miss has been repainted.
    if (!m_cache.files.empty ())
      EM_ASM (
        { Module['moppeCloseRelief'](UTF8ToString ($0), UTF8ToString ($1)); },
        m_cache.files.bundled.c_str (),
        m_cache.files.cache.c_str ());
#endif
  }

  std::optional<ReliefMap> BaseRelief::paint_rows (int rows) {
    MOPPE_PROFILE_ZONE ("startup.paint_map");
    if (rows <= 0 || m_next_row >= m_size)
      throw std::invalid_argument ("invalid base relief strip");
    const int count = std::min (rows, m_size - m_next_row);
    SheetSpec spec;
    spec.size = m_size;
    spec.first_row = m_next_row;
    spec.strip_rows = count;
    spec.options = { .include_vectors = false,
                     .include_contours = true,
                     .include_grid = false };
    spec.cache = &m_cache;
    const auto sea =
      terrain::surface_elevation_point (m_world.params ().water_level);
    if (!paint_sheet_impl (m_world.surface (),
                           &m_world.readings (),
                           &m_world.water_surface (),
                           m_world.rivers (),
                           m_world.trails (),
                           m_world.roads (),
                           sea,
                           spec,
                           m_sheet)) {
      m_next_row += count;
      return std::nullopt;
    }
    m_next_row = m_size;
    return std::move (m_sheet);
  }

  ReliefMap paint_relief_map (const map::SurfaceGeometry& surface,
                              const map::SurfaceReadings& readings,
                              const terrain::WaterSheets& water,
                              const terrain::RiverNetwork& rivers,
                              const terrain::TrailNetwork& trails,
                              const terrain::RoadNetwork& roads,
                              SurfaceElevation sea_level,
                              int size,
                              const MapStructures* structures,
                              ReliefMapOptions options,
                              const RasterFiles& files) {
    SheetSpec spec;
    spec.size = size;
    spec.regional = false;
    spec.structures = structures;
    spec.options = options;
    spec.strip_rows = size;
    RasterCache cache { .files = files };
    if (!options.include_vectors && options.include_contours &&
        !options.include_grid)
      spec.cache = &cache;
    ReliefMap sheet;
    paint_sheet_impl (surface,
                      &readings,
                      &water,
                      rivers,
                      trails,
                      roads,
                      sea_level,
                      spec,
                      sheet);
    return sheet;
  }

  ReliefMap paint_relief_region (
    const map::SurfaceGeometry& surface,
    const std::function<map::ForestCover (plan_position_t)>& forest_sampler,
    const terrain::WaterView& water,
    const terrain::RiverNetwork& rivers,
    const terrain::TrailNetwork& trails,
    const terrain::RoadNetwork& roads,
    SurfaceElevation sea_level,
    plan_position_t center,
    meters_t span,
    int size,
    ElevationChange highest_above_sea,
    const terrain::FineTerrainCache* fine_terrain,
    const MapStructures* structures,
    ReliefMapOptions options,
    const MapEcologySampler* ecology_sampler) {
    RegionalRelief paint (center, span, size, highest_above_sea, fine_terrain);
    return paint
      .paint_rows (size,
                   surface,
                   forest_sampler,
                   water,
                   rivers,
                   trails,
                   roads,
                   sea_level,
                   structures,
                   options,
                   ecology_sampler)
      .value ();
  }

  RegionalRelief::RegionalRelief (plan_position_t center,
                                  meters_t span,
                                  int size,
                                  ElevationChange highest,
                                  const terrain::FineTerrainCache* fine)
      : m_center (center), m_span (span), m_size (size), m_highest (highest),
        m_fine (fine ? fine->snapshot () : nullptr) {}

  std::optional<ReliefMap> RegionalRelief::paint_rows (
    int rows,
    const map::SurfaceGeometry& surface,
    const std::function<map::ForestCover (plan_position_t)>& forest_sampler,
    const terrain::WaterView& water,
    const terrain::RiverNetwork& rivers,
    const terrain::TrailNetwork& trails,
    const terrain::RoadNetwork& roads,
    SurfaceElevation sea_level,
    const MapStructures* structures,
    ReliefMapOptions options,
    const MapEcologySampler* ecology_sampler) {
    if (rows <= 0 || m_next_row >= m_size)
      throw std::invalid_argument ("invalid relief strip");
    const int count = std::min (rows, m_size - m_next_row);
    SheetSpec spec;
    spec.center = m_center;
    spec.span_x = m_span;
    spec.span_z = m_span;
    spec.size = m_size;
    spec.first_row = m_next_row;
    spec.strip_rows = count;
    spec.regional = true;
    spec.highest_above_sea = m_highest;
    spec.fine = m_fine;
    spec.forest_fn = &forest_sampler;
    spec.ecology_fn = ecology_sampler;
    spec.water_view = &water;
    spec.structures = structures;
    spec.options = options;
    const bool ready = paint_sheet_impl (surface,
                                         nullptr,
                                         nullptr,
                                         rivers,
                                         trails,
                                         roads,
                                         sea_level,
                                         spec,
                                         m_sheet);
    m_next_row += count;
    if (!ready)
      return std::nullopt;
    return std::move (m_sheet);
  }
}
