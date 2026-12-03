#include <moppe/correct_math.hh>
#include <moppe/terrain/moisture.hh>

#include <moppe/parallel.hh>
#include <moppe/profile.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace moppe::terrain {
  MoistureMap analyze_moisture (const FloodField& flood,
                                const WaterBodyMembership& water_bodies,
                                const DrainageGraph& drainage,
                                const MoistureParameters& parameters) {
    MOPPE_PROFILE_ZONE ("analyze_moisture");
    const TerrainDomain& grid = flood.domain ();
    const int width = static_cast<int> (grid.width ());
    const int height = static_cast<int> (grid.height ());
    const std::size_t count = grid.width () * grid.height ();
    const meters_t spacing = 0.5f * (grid.spacing_x () + grid.spacing_z ());

    // Exact 8-neighbor Chebyshev distance (in grid steps) from every
    // standing-water cell on the periodic torus, bounded by max_step where
    // step * spacing <= 4 * water_reach. Separable into a periodic 1D
    // horizontal distance pass followed by a vertical min-max envelope sweep.
    constexpr std::uint16_t far_away = 0xffff;
    const std::uint16_t max_torus_step =
      static_cast<std::uint16_t> (std::min<std::size_t> (
        far_away - 1, std::max (grid.width (), grid.height ()) / 2));
    std::uint16_t max_step = 0;
    while (max_step < max_torus_step &&
           static_cast<std::uint16_t> (max_step + 1) * spacing <=
             4.0f * parameters.water_reach)
      ++max_step;

    spatial::LargeVector<std::uint16_t> steps (count);
    {
      MOPPE_PROFILE_ZONE ("moisture.distance_from_water");
      const std::span<const WaterBodyId> body_values = water_bodies.values ();
      parallel_for (grid.height (), 16, [&] (std::size_t y0, std::size_t y1) {
        for (std::size_t y = y0; y < y1; ++y) {
          const std::size_t row_base = y * grid.width ();
          std::uint16_t* const row = steps.data () + row_base;
          std::uint16_t dist = max_step;
          bool any_water = false;
          for (int x = 0; x < width; ++x) {
            const std::size_t cell = row_base + static_cast<std::size_t> (x);
            if (body_values[cell] != WaterBodyMembership::dry ||
                flood.ocean[cell]) {
              row[x] = 0;
              dist = 0;
              any_water = true;
            } else if (dist < max_step) {
              row[x] = ++dist;
            } else {
              row[x] = far_away;
            }
          }
          if (!any_water || max_step == 0)
            continue;
          for (int x = 0; x < width && dist < max_step; ++x) {
            ++dist;
            if (dist < row[x])
              row[x] = dist;
            else
              break;
          }
          dist = max_step;
          for (int x = width; x-- > 0;) {
            if (row[x] == 0) {
              dist = 0;
            } else if (dist < max_step) {
              ++dist;
              if (dist < row[x])
                row[x] = dist;
            }
          }
          for (int x = width; x-- > 0 && dist < max_step;) {
            ++dist;
            if (dist < row[x])
              row[x] = dist;
            else
              break;
          }
        }
      });

      if (max_step > 0) {
        constexpr std::size_t strip_width = 64;
        const std::size_t strips =
          (grid.width () + strip_width - 1) / strip_width;
        const std::uint16_t limit = static_cast<std::uint16_t> (max_step + 1);
        const int pad = std::min<int> (height, static_cast<int> (max_step));
        struct DequeEntry {
          int pos;
          std::uint16_t val;
        };
        parallel_for (strips, 1, [&] (std::size_t s0, std::size_t s1) {
          std::vector<std::uint16_t> tile (strip_width * grid.height ());
          std::vector<std::uint16_t> forward_dist (grid.height ());
          std::vector<DequeEntry> deque;
          deque.reserve (grid.height () + static_cast<std::size_t> (pad));
          for (std::size_t strip = s0; strip < s1; ++strip) {
            const std::size_t x0 = strip * strip_width;
            const std::size_t cols = std::min (strip_width, grid.width () - x0);
            std::array<std::uint8_t, strip_width> active {};
            for (std::size_t y = 0; y < grid.height (); ++y) {
              const std::uint16_t* const src =
                steps.data () + y * grid.width () + x0;
              for (std::size_t c = 0; c < cols; ++c) {
                const std::uint16_t v = src[c];
                tile[c * grid.height () + y] = v;
                if (v <= max_step)
                  active[c] = 1;
              }
            }
            bool any_active = false;
            for (std::size_t c = 0; c < cols; ++c) {
              if (!active[c])
                continue;
              any_active = true;
              std::uint16_t* const col = tile.data () + c * grid.height ();

              deque.clear ();
              std::size_t head = 0;
              std::uint16_t best = limit;
              for (int i = -pad; i < height; ++i) {
                const int y = i < 0 ? i + height : i;
                const std::uint16_t v = col[y];
                if (v <= max_step) {
                  while (deque.size () > head && deque.back ().val >= v)
                    deque.pop_back ();
                  deque.push_back ({ i, v });
                }
                if (v < best) {
                  best = v;
                } else if (best <= max_step) {
                  const int min_pos = i - static_cast<int> (best);
                  while (head < deque.size () && deque[head].pos < min_pos)
                    ++head;
                  if (head == deque.size () || deque[head].val > best)
                    ++best;
                }
                if (i >= 0)
                  forward_dist[static_cast<std::size_t> (i)] = best;
              }

              deque.clear ();
              head = 0;
              best = limit;
              for (int i = height - 1 + pad; i >= 0; --i) {
                const int y = i >= height ? i - height : i;
                const std::uint16_t v = col[y];
                if (v <= max_step) {
                  while (deque.size () > head && deque.back ().val >= v)
                    deque.pop_back ();
                  deque.push_back ({ i, v });
                }
                if (v < best) {
                  best = v;
                } else if (best <= max_step) {
                  const int max_pos = i + static_cast<int> (best);
                  while (head < deque.size () && deque[head].pos > max_pos)
                    ++head;
                  if (head == deque.size () || deque[head].val > best)
                    ++best;
                }
                if (i < height) {
                  const std::uint16_t combined =
                    std::min (forward_dist[static_cast<std::size_t> (i)], best);
                  col[i] = combined <= max_step ? combined : far_away;
                }
              }
            }
            if (!any_active)
              continue;
            for (std::size_t y = 0; y < grid.height (); ++y) {
              std::uint16_t* const dst = steps.data () + y * grid.width () + x0;
              for (std::size_t c = 0; c < cols; ++c)
                if (active[c])
                  dst[c] = tile[c * grid.height () + y];
            }
          }
        });
      }
    }

    const square_meters_t cell_area = grid.cell_area ();
    std::vector<proportion_t> near_water_lut (
      static_cast<std::size_t> (max_step) + 1);
    for (std::uint32_t step = 0; step <= max_step; ++step) {
      const meters_t distance = static_cast<std::uint16_t> (step) * spacing;
      near_water_lut[step] =
        cr::exp (
          (-distance / parameters.water_reach).numerical_value_in (one)) *
        proportion[one];
    }
    const meters_t far_distance = 4.0f * parameters.water_reach;
    const proportion_t far_near_water =
      cr::exp (
        (-far_distance / parameters.water_reach).numerical_value_in (one)) *
      proportion[one];

    const std::span<const ContributingArea> areas =
      drainage.contributing_areas ();
    const std::span<const slope_t> slopes = drainage.slopes ();
    spatial::LargeVector<SurfaceMoisture> moisture (count);
    spatial::LargeVector<SoilWetness> wetness (count);
    {
      MOPPE_PROFILE_ZONE ("moisture.combine_water_and_drainage");
      const blend_weight_t weight = parameters.drainage_weight;
      parallel_for (count, 16384, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t cell = begin; cell < end; ++cell) {
          const std::uint16_t step = steps[cell];
          const proportion_t near_water =
            step == far_away ? far_near_water : near_water_lut[step];
          const ContributingArea area = areas[cell];
          // How many cells' worth of ground drains through this one. A cell
          // that drains only itself counts once, which is where the logarithm
          // starts.
          const scale_factor_t upstream =
            std::max ((area / cell_area).numerical_value_in (one), 1.0f) *
            scale_factor[one];
          const OctaveSpan gathered =
            cr::log2 (upstream.numerical_value_in (one)) * octave_span[one];
          const proportion_t damp =
            std::clamp (
              (gathered / parameters.drainage_span).numerical_value_in (one),
              0.0f,
              1.0f) *
            proportion[one];
          moisture[cell] =
            std::clamp (
              ((1.0f * blend_weight[one] - weight) * near_water + weight * damp)
                .numerical_value_in (one),
              0.0f,
              1.0f) *
            surface_moisture[one];

          const slope_t fall =
            std::max (slopes[cell], parameters.flattest_believable_slope);
          const OctaveSpan index =
            gathered -
            cr::log2 (fall.numerical_value_in (one)) * octave_span[one];
          wetness[cell] =
            std::clamp (
              (index / parameters.wetness_span).numerical_value_in (one),
              0.0f,
              1.0f) *
            soil_wetness[one];
        }
      });
    }
    return MoistureMap (grid, std::move (moisture), std::move (wetness));
  }
}
