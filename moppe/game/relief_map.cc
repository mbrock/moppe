#include <moppe/game/relief_map.hh>

#include <moppe/color.hh>
#include <moppe/parallel.hh>
#include <moppe/spatial/large_allocator.hh>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <span>

namespace moppe::game {
  namespace {
    using terrain::ElevationChange;
    using terrain::SurfaceElevation;

    // Dynamic chunked scheduling over parallel_for so P-cores and E-cores
    // finish together with identical per-row output.
    template <typename Body>
    void
    parallel_chunks (std::size_t count, std::size_t chunk, const Body& body) {
      if (count == 0)
        return;
      const std::size_t workers =
        std::min (parallel_width (),
                  std::max<std::size_t> (1, (count + chunk - 1) / chunk));
      if (workers <= 1) {
        body (std::size_t { 0 }, count);
        return;
      }
      std::atomic<std::size_t> next { 0 };
      parallel_for (workers, 1, [&] (std::size_t, std::size_t) {
        for (;;) {
          const std::size_t begin =
            next.fetch_add (chunk, std::memory_order_relaxed);
          if (begin >= count)
            break;
          body (begin, std::min (count, begin + chunk));
        }
      });
    }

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

    // How far `value` has come from `low` to `high`, eased at both ends.
    template <typename Low, typename High, typename Value>
    blend_weight_t smooth (Low low, High high, Value value) {
      const float t = saturate (ratio ((value - low) / (high - low)));
      return weight (t * t * (3.0f - 2.0f * t));
    }

    // The sheet's inks.
    constexpr DisplayColor lowland { 0.955f, 0.930f, 0.800f };
    constexpr DisplayColor upland { 0.925f, 0.870f, 0.730f };
    constexpr DisplayColor fell { 0.900f, 0.860f, 0.790f };
    constexpr DisplayColor summit { 0.965f, 0.960f, 0.945f };
    constexpr DisplayColor woodland { 0.730f, 0.835f, 0.610f };
    constexpr DisplayColor high_woodland { 0.790f, 0.850f, 0.660f };
    constexpr DisplayColor shallows { 0.730f, 0.865f, 0.940f };
    constexpr DisplayColor deeps { 0.520f, 0.720f, 0.880f };
    constexpr DisplayColor fresh_water { 0.640f, 0.815f, 0.945f };
    constexpr DisplayColor shore_ink { 0.180f, 0.400f, 0.660f };
    constexpr DisplayColor river_ink { 0.215f, 0.470f, 0.760f };
    constexpr DisplayColor contour_ink { 0.560f, 0.360f, 0.200f };
    constexpr DisplayColor sounding_ink { 0.330f, 0.540f, 0.760f };
    constexpr DisplayColor grid_ink { 0.150f, 0.200f, 0.300f };
    constexpr DisplayColor trail_ink { 0.800f, 0.130f, 0.110f };
    constexpr DisplayColor road_casing_ink { 0.300f, 0.200f, 0.120f };
    constexpr DisplayColor road_ink { 0.985f, 0.800f, 0.380f };
    constexpr DisplayColor footpath_ink { 0.330f, 0.220f, 0.140f };
    // Ways no longer used: grey-violet, apart from the brown contours.
    constexpr DisplayColor old_way_ink { 0.380f, 0.320f, 0.460f };
    constexpr DisplayColor sanctuary_ink { 0.560f, 0.120f, 0.160f };
    constexpr DisplayColor sightline_ink { 0.850f, 0.420f, 0.150f };
    constexpr DisplayColor shadow_ink { 0.250f, 0.295f, 0.420f };
    constexpr DisplayColor light_ink { 1.000f, 0.985f, 0.915f };
    constexpr DisplayColor crag_ink { 0.460f, 0.440f, 0.425f };

    // One wrapped bilinear tap along a periodic lattice axis.
    struct AxisTap {
      std::size_t i0 = 0;
      std::size_t i1 = 0;
      blend_weight_t t = weight (0.0f);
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

    // One column of a bundle as plain numbers over the periodic lattice,
    // read between its samples: the raster's lanes, addressed in cells.
    struct Lattice {
      std::span<const float> values;
      std::size_t width = 0;
      std::size_t height = 0;

      float sample_at (AxisTap x, AxisTap z) const {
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

    meters_t wrap_delta (meters_t delta, meters_t period) {
      if (delta > 0.5f * period)
        delta -= period;
      if (delta < -0.5f * period)
        delta += period;
      return delta;
    }

    plan_displacement_t wrap_delta (const plan_displacement_t& delta,
                                    const plan_extent_t& period) {
      const Vec2& lap = plan_value (period);
      return plan_displacement (wrap_delta (x_of (delta), lap.x () * u::m),
                                wrap_delta (z_of (delta), lap.z () * u::m));
    }

    // A layer of line work: how much of each pixel its strokes cover. Its
    // strokes are placed and sized in the sheet's own pixels.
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
        if (cover.empty ()) {
          cover.resize (static_cast<std::size_t> (size) * size);
          row_dirty.assign (static_cast<std::size_t> (size), 0);
        }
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

    struct SheetSpec {
      plan_position_t center = plan_position (0.0f, 0.0f);
      meters_t span_x = 0.0f * u::m;
      meters_t span_z = 0.0f * u::m;
      int size = 0;
      bool regional = false;
      ElevationChange highest_above_sea = 0.0f * u::m;
      const terrain::FineTerrainCache* fine_terrain = nullptr;
      const std::function<map::ForestCover (plan_position_t)>* forest_fn =
        nullptr;
      const terrain::WaterView* water_view = nullptr;
    };

    ReliefMap paint_sheet_impl (const map::SurfaceGeometry& surface,
                                const map::SurfaceReadings* readings,
                                const terrain::WaterSheets* water_sheets,
                                const terrain::RiverNetwork& rivers,
                                const terrain::TrailNetwork& trails,
                                const terrain::RoadNetwork& roads,
                                SurfaceElevation sea_level,
                                const SheetSpec& spec) {
      const terrain::TerrainDomain& domain = surface.domain ();
      const std::size_t width = domain.width ();
      const std::size_t height = domain.height ();
      const meters_t spacing_x = domain.spacing_x ();
      const meters_t spacing_z = domain.spacing_z ();
      const meters_t period_x = domain.period_x ();
      const meters_t period_z = domain.period_z ();
      const plan_extent_t period = plan_extent (period_x, period_z);
      const int size = spec.size;

      const Lattice ground { numbers (spatial::get<terrain::surface_elevation> (
                               surface)),
                             width,
                             height };
      const Lattice level {
        water_sheets
          ? numbers (spatial::get<terrain::surface_elevation> (*water_sheets))
          : std::span<const float> {},
        width,
        height
      };
      const Lattice forest {
        readings ? numbers (spatial::get<map::forest_cover> (*readings))
                 : std::span<const float> {},
        width,
        height
      };

      ReliefMap sheet;
      sheet.size = size;
      sheet.period = period;
      sheet.rgba.resize (static_cast<std::size_t> (size) * size * 4);
      if (spec.regional) {
        sheet.highest_above_sea = spec.highest_above_sea;
      } else {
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
      Ink river_layer (size, ink_wrap);
      Ink trail_layer (size, ink_wrap);
      Ink casing_layer (size, ink_wrap);
      Ink road_layer (size, ink_wrap);
      Ink footpath_layer (size, ink_wrap);
      Ink old_road_layer (size, ink_wrap);
      Ink old_footpath_layer (size, ink_wrap);
      Ink sanctuary_layer (size, ink_wrap);
      Ink sightline_layer (size, ink_wrap);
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
               std::clamp (0.45f +
                             0.24f * std::log2 (std::max (
                                       1.0f, ratio (area / ink_minimum_area))),
                           0.45f,
                           2.4f);
      };
      parallel_for (4, 1, [&] (std::size_t begin, std::size_t end) {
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
                river_layer.stroke (
                  ax,
                  az,
                  bx,
                  bz,
                  river_half (points[i].contributing_area),
                  river_half (points[i + 1].contributing_area));
              }
            }
          } else if (task == 1) {
            // The trail's circuit, closing on itself, in dashes.
            const auto& points = trails.alignment.points;
            pixels_t along = 0.0f * u::px;
            for (std::size_t i = 0; i < points.size () && points.size () > 1;
                 ++i) {
              const plan_position_t& a = points[i];
              const plan_position_t& b = points[(i + 1) % points.size ()];
              const plan_displacement_t ab = wrap_delta (b - a, period);
              pixels_t ax {}, az {}, bx {}, bz {};
              if (segment_visible (a, ab, ax, az, bx, bz))
                trail_layer.stroke (ax,
                                    az,
                                    bx,
                                    bz,
                                    1.6f * pen,
                                    1.6f * pen,
                                    along,
                                    9.0f * pen,
                                    5.0f * pen);
              along += hypot (delta_x_px (x_of (ab)), delta_z_px (z_of (ab)));
            }
          } else if (task == 2) {
            // The planned roads: each a pale band in a dark casing; footpaths
            // in dots.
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
                                           1.6f * pen,
                                           1.6f * pen,
                                           along,
                                           8.0f * pen,
                                           5.0f * pen);
                  } else if (road.kind == terrain::Road::Kind::Road) {
                    casing_layer.stroke (
                      ax, az, bx, bz, 4.2f * pen, 4.2f * pen);
                    road_layer.stroke (ax, az, bx, bz, 2.6f * pen, 2.6f * pen);
                  } else if (abandoned) {
                    old_footpath_layer.stroke (ax,
                                               az,
                                               bx,
                                               bz,
                                               1.3f * pen,
                                               1.3f * pen,
                                               along,
                                               6.0f * pen,
                                               5.0f * pen);
                  } else {
                    footpath_layer.stroke (ax,
                                           az,
                                           bx,
                                           bz,
                                           1.5f * pen,
                                           1.5f * pen,
                                           along,
                                           3.5f * pen,
                                           4.5f * pen);
                  }
                }
                along += hypot (delta_x_px (x_of (ab)), delta_z_px (z_of (ab)));
              }
            }
          } else {
            // The sanctuaries as triangles, with a faint dashed line to each
            // other one whose fire they would see.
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
                                      1.0f * pen,
                                      1.0f * pen,
                                      0.0f * u::px,
                                      10.0f * pen,
                                      8.0f * pen);
            }
            for (const terrain::RoadPlace& place : roads.places) {
              if (place.kind != terrain::RoadPlace::Kind::Sanctuary)
                continue;
              const pixels_t cx = across_world (x_of (place.at));
              const pixels_t cz = down_world (z_of (place.at));
              const pixels_t r = 12.0f * pen;
              if (!ink_wrap &&
                  (pixels_value (cx + r) < 0.0f ||
                   pixels_value (cx - r) > static_cast<float> (size) ||
                   pixels_value (cz + r) < 0.0f ||
                   pixels_value (cz - r) > static_cast<float> (size)))
                continue;
              const pixels_t top_x = cx, top_z = cz - r;
              const pixels_t left_x = cx - 0.87f * r, left_z = cz + 0.5f * r;
              const pixels_t right_x = cx + 0.87f * r, right_z = cz + 0.5f * r;
              const pixels_t w = 2.0f * pen;
              sanctuary_layer.stroke (top_x, top_z, left_x, left_z, w, w);
              sanctuary_layer.stroke (left_x, left_z, right_x, right_z, w, w);
              sanctuary_layer.stroke (right_x, right_z, top_x, top_z, w, w);
              sanctuary_layer.stroke (cx, cz, cx, cz, 2.6f * pen, 2.6f * pen);
            }
          }
        }
      });

      // Swiss/Imhof multidirectional shaded relief: primary NW key light with
      // subtle W and N fills so ridges parallel to NW-SE still model crisply.
      const auto make_sun = [] (displacement_t v) {
        return unit_direction (normalized (displacement_value (v)));
      };
      const direction_t light_nw =
        make_sun (displacement (Vec3 (-0.62f, 0.52f, -0.62f)));
      const direction_t light_w =
        make_sun (displacement (Vec3 (-0.82f, 0.54f, -0.18f)));
      const direction_t light_n =
        make_sun (displacement (Vec3 (-0.18f, 0.54f, -0.82f)));
      const scale_factor_t exaggeration =
        (spec.regional ? 1.30f : 1.45f) * scale_factor[one];

      const ElevationChange relief =
        std::max (ElevationChange (60.0f * u::m), sheet.highest_above_sea);
      const ElevationChange interval =
        spec.regional             ? ElevationChange (10.0f * u::m)
        : relief > 1100.0f * u::m ? ElevationChange (25.0f * u::m)
        : relief > 450.0f * u::m  ? ElevationChange (20.0f * u::m)
                                  : ElevationChange (10.0f * u::m);
      sheet.contour_interval = interval;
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
      const terrain::FineTerrainCache* fine = spec.fine_terrain;
      const meters_t step_m = use_bicubic
                                ? std::max (metres, 0.25f * spacing_x)
                                : 0.75f * std::max (metres, spacing_x);
      const scale_factor_t sx = ratio (step_m / spacing_x) * scale_factor[one];
      const scale_factor_t sz = ratio (step_m / spacing_z) * scale_factor[one];
      const auto grid = [&] (meters_t along, meters_t metres_per_pixel) {
        const float t = ratio (along / grid_step);
        return weight (coverage (0.25f * pen + 0.5f * u::px -
                                 pixels (std::fabs (t - std::round (t)) *
                                         grid_step / metres_per_pixel)));
      };
      const std::size_t sheet_size = static_cast<std::size_t> (size);
      std::vector<meters_t> x_world (sheet_size);
      std::vector<AxisTap> x_center (sheet_size);
      std::vector<AxisTap> x_east (sheet_size);
      std::vector<AxisTap> x_west (sheet_size);
      std::vector<blend_weight_t> grid_x (sheet_size);
      for (int px = 0; px < size; ++px) {
        const meters_t x_m =
          origin_x + (static_cast<float> (px) + 0.5f) * metres_x;
        const float gx = ratio (x_m / spacing_x);
        const std::size_t col = static_cast<std::size_t> (px);
        x_world[col] = x_m;
        x_center[col] = wrap_axis (gx, width);
        x_east[col] = wrap_axis (gx + ratio (sx), width);
        x_west[col] = wrap_axis (gx - ratio (sx), width);
        grid_x[col] = grid (x_m, metres_x);
      }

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

      parallel_chunks (
        sheet_size, 32, [&] (std::size_t begin, std::size_t end) {
          for (std::size_t py = begin; py < end; ++py) {
            const meters_t z_m =
              origin_z + (static_cast<float> (py) + 0.5f) * metres_z;
            const float gz = ratio (z_m / spacing_z);
            const AxisTap zc = wrap_axis (gz, height);
            const AxisTap zs = wrap_axis (gz + ratio (sz), height);
            const AxisTap zn = wrap_axis (gz - ratio (sz), height);
            const blend_weight_t grid_z = grid (z_m, metres_z);
            const std::size_t row_base = py * sheet_size;
            const std::uint8_t* river_row = river_layer.row (py);
            const std::uint8_t* sightline_row = sightline_layer.row (py);
            const std::uint8_t* footpath_row = footpath_layer.row (py);
            const std::uint8_t* old_footpath_row = old_footpath_layer.row (py);
            const std::uint8_t* old_road_row = old_road_layer.row (py);
            const std::uint8_t* casing_row = casing_layer.row (py);
            const std::uint8_t* road_row = road_layer.row (py);
            const std::uint8_t* trail_row = trail_layer.row (py);
            const std::uint8_t* sanctuary_row = sanctuary_layer.row (py);
            for (int px = 0; px < size; ++px) {
              const std::size_t col = static_cast<std::size_t> (px);
              const meters_t x_m = x_world[col];
              const AxisTap xc = x_center[col];
              const AxisTap xe = x_east[col];
              const AxisTap xw = x_west[col];
              const SurfaceElevation h = sample_ground (x_m, z_m, xc, zc);
              const SurfaceElevation h_east =
                sample_ground (x_m + step_m, z_m, xe, zc);
              const SurfaceElevation h_west =
                sample_ground (x_m - step_m, z_m, xw, zc);
              const SurfaceElevation h_south =
                sample_ground (x_m, z_m + step_m, xc, zs);
              const SurfaceElevation h_north =
                sample_ground (x_m, z_m - step_m, xc, zn);
              const grade_t dhdx =
                ratio ((h_east - h_west) / (2.0f * step_m)) * grade[one];
              const grade_t dhdz =
                ratio ((h_south - h_north) / (2.0f * step_m)) * grade[one];
              const terrain::slope_t slope =
                std::sqrt (ratio (dhdx * dhdx + dhdz * dhdz)) *
                terrain::terrain_slope[one];
              const ElevationChange above = h - sea_level;

              // The ground's tint: by height, and by what grows on it.
              const proportion_t high =
                share (saturate (ratio (above / relief)));
              DisplayColor open = mix (
                lowland, upland, smooth (share (0.05f), share (0.45f), high));
              open =
                mix (open, fell, smooth (share (0.40f), share (0.75f), high));
              open =
                mix (open, summit, smooth (share (0.72f), share (1.0f), high));
              const map::ForestCover cover =
                spec.forest_fn
                  ? (*spec.forest_fn) (plan_position (x_m, z_m))
                  : forest.sample_at (xc, zc) * map::forest_cover[one];
              const blend_weight_t wooded =
                smooth (share (0.22f), share (0.58f), cover);
              DisplayColor color =
                mix (open,
                     mix (woodland,
                          high_woodland,
                          smooth (share (0.3f), share (0.8f), high)),
                     0.92f * wooded);

              // Exposed rocky crags on steep mountain flanks.
              const blend_weight_t crag =
                weight (ratio (smooth (0.45f * terrain::terrain_slope[one],
                                       1.15f * terrain::terrain_slope[one],
                                       slope)) *
                        ratio (smooth (share (0.22f), share (0.55f), high)));
              if (crag > 0.0f * blend_weight[one])
                color = mix (color, crag_ink, 0.34f * crag);

              // Multidirectional Swiss/Imhof shaded relief.
              const grade_t nx = -dhdx * exaggeration.numerical_value_in (one);
              const grade_t nz = -dhdz * exaggeration.numerical_value_in (one);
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
              color = lit < 0.0f * scale_factor[one]
                        ? mix (color,
                               shadow_ink,
                               weight (saturate (-0.58f * ratio (lit))))
                        : mix (color,
                               light_ink,
                               weight (saturate (0.66f * ratio (lit))));

              const auto line = [&] (ElevationChange value,
                                     ElevationChange every,
                                     terrain::slope_t gradient,
                                     pixels_t half_width) {
                const float t = ratio (value / every);
                const ElevationChange off =
                  std::fabs (t - std::round (t)) * every;
                return coverage (
                  half_width + 0.5f * u::px -
                  pixels (off / std::max<ElevationChange> (gradient * metres,
                                                           1e-4f * u::m)));
              };
              const terrain::slope_t steepness =
                std::max (slope, 0.004f * terrain::terrain_slope[one]);

              const auto sample_water = [&] (meters_t xm,
                                             meters_t zm,
                                             AxisTap xt,
                                             AxisTap zt) -> SurfaceElevation {
                if (spec.water_view && *spec.water_view)
                  return spec.water_view->sample<terrain::surface_elevation> (
                    at_height (plan_position (xm, zm), 0.0f * u::m));
                return elevation (level.sample_at (xt, zt));
              };
              const SurfaceElevation water_level =
                sample_water (x_m, z_m, xc, zc);
              const SurfaceElevation coarse_h =
                elevation (ground.sample_at (xc, zc));
              // Compute standing water depth against the matching bilinear
              // coarse ground so bicubic/fine relief never triggers phantom
              // speckles on dry slopes, and filter out thin steep valley
              // ribbons that `river_layer` already draws smoothly.
              const ElevationChange depth = water_level - coarse_h;
              pixels_t shore = 0.0f * u::px;
              blend_weight_t wet = weight (0.0f);
              if (depth > 0.12f * u::m) {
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
                const terrain::slope_t depth_slope =
                  std::max (ratio (hypot (d_east - d_west, d_south - d_north) /
                                   (2.0f * step_m)) *
                              terrain::terrain_slope[one],
                            0.02f * terrain::terrain_slope[one]);
                shore =
                  pixels ((depth - 0.06f * u::m) / (depth_slope * metres));
                wet = weight (coverage (0.5f * u::px + shore));
              }

              if (wet < 1.0f * blend_weight[one] && above > 0.5f * interval) {
                const pixels_t between =
                  pixels (interval / (steepness * metres));
                const blend_weight_t fine_c =
                  0.50f * line (above, interval, steepness, 0.42f * pen) *
                  smooth (2.2f * pen, 4.5f * pen, between);
                const blend_weight_t heavy_c =
                  0.80f * line (above, index_interval, steepness, 0.85f * pen) *
                  smooth (0.45f * pen, 1.0f * pen, between);
                color = mix (color, contour_ink, std::max (fine_c, heavy_c));
              }

              if (wet > 0.0f * blend_weight[one]) {
                const bool sea = water_level < sea_level + 0.35f * u::m;
                DisplayColor wash =
                  sea ? mix (shallows,
                             deeps,
                             smooth (0.0f * u::m, 45.0f * u::m, depth))
                      : fresh_water;
                if (sea && depth > 0.5f * interval) {
                  const pixels_t between =
                    pixels (interval / (steepness * metres));
                  wash = mix (
                    wash,
                    sounding_ink,
                    0.32f *
                      line (depth, 2.0f * interval, steepness, 0.35f * pen) *
                      smooth (3.0f * pen, 6.0f * pen, 2.0f * between));
                }
                color = mix (color, wash, wet);
                color =
                  mix (color,
                       shore_ink,
                       weight (0.85f * coverage (0.55f * pen + 0.5f * u::px -
                                                 abs (shore))));
              }

              color = ink_over (
                color, river_row, river_ink, 0.92f * scale_factor[one], col);

              const blend_weight_t grid_w = std::max (grid_x[col], grid_z);
              if (grid_w > 0.0f * blend_weight[one])
                color = mix (color, grid_ink, 0.24f * grid_w);

              color = ink_over (color,
                                sightline_row,
                                sightline_ink,
                                0.7f * scale_factor[one],
                                col);
              color =
                ink_over (color, footpath_row, footpath_ink, full_opacity, col);
              color = ink_over (color,
                                old_footpath_row,
                                old_way_ink,
                                0.85f * scale_factor[one],
                                col);
              color =
                ink_over (color, old_road_row, old_way_ink, full_opacity, col);
              color = ink_over (
                color, casing_row, road_casing_ink, full_opacity, col);
              color = ink_over (color, road_row, road_ink, full_opacity, col);
              color = ink_over (color, trail_row, trail_ink, full_opacity, col);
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
      return sheet;
    }
  }

  ReliefMap paint_relief_map (const map::SurfaceGeometry& surface,
                              const map::SurfaceReadings& readings,
                              const terrain::WaterSheets& water,
                              const terrain::RiverNetwork& rivers,
                              const terrain::TrailNetwork& trails,
                              const terrain::RoadNetwork& roads,
                              SurfaceElevation sea_level,
                              int size) {
    SheetSpec spec;
    spec.size = size;
    spec.regional = false;
    return paint_sheet_impl (
      surface, &readings, &water, rivers, trails, roads, sea_level, spec);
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
    const terrain::FineTerrainCache* fine_terrain) {
    SheetSpec spec;
    spec.center = center;
    spec.span_x = span;
    spec.span_z = span;
    spec.size = size;
    spec.regional = true;
    spec.highest_above_sea = highest_above_sea;
    spec.fine_terrain = fine_terrain;
    spec.forest_fn = &forest_sampler;
    spec.water_view = &water;
    return paint_sheet_impl (
      surface, nullptr, nullptr, rivers, trails, roads, sea_level, spec);
  }
}
