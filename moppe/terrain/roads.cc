#include <moppe/terrain/roads.hh>

#include <moppe/correct_math.hh>
#include <moppe/environment.hh>
#include <moppe/parallel.hh>
#include <moppe/profile.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <numbers>

namespace moppe::terrain {
  namespace {
    // Dynamic chunked scheduling on top of parallel_for so heterogeneous cores
    // and uneven per-item work finish together without changing any item's
    // result.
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
    constexpr float infinite = std::numeric_limits<float>::infinity ();
    // What a step no mover may take costs, and a place not reached.
    constexpr meters_t unreachable = infinite * u::m;
    constexpr auto years = age[astronomy::Julian_year];

    using ForestCover = quantity<map::forest_cover[one], float>;
    using MireCover = quantity<map::sphagnum_abundance[one], float>;

    // How far one height stands above or below another.
    meters_t rise (SurfaceElevation from, SurfaceElevation to) {
      return quantity_cast<isq::height> (abs (to - from));
    }

    // A rise over its run, as a way's grade.
    grade_t grade_of (meters_t rise, meters_t run) {
      return quantity_cast<grade> (rise / run);
    }

    // The height a fraction `t` of the way from `a` to `b`, by std::lerp.
    SurfaceElevation
    interpolate (SurfaceElevation a, SurfaceElevation b, float t) {
      return surface_elevation_point (std::lerp (surface_elevation_value (a),
                                                 surface_elevation_value (b),
                                                 t) *
                                      u::m);
    }

    // A whole number of years, rounded half away from zero.
    age_t whole_years (age_t value) {
      return std::round (value.numerical_value_in (astronomy::Julian_year)) *
             years;
    }

    // How far a line turns from the way `from` to the way `to`, radians,
    // positive to the left.
    float turning (const Vec2& from, const Vec2& to) {
      return cr::atan2 (from.x () * to.z () - from.z () * to.x (),
                        from.x () * to.x () + from.z () * to.z ());
    }

    // The ground at full resolution, as the roads are built on it.
    struct FineGround {
      std::span<const SurfaceElevation> heights;
      const FloodField& flood;
      int width;
      int height;
      meters_t spacing_x;
      meters_t spacing_z;

      std::size_t cell (int x, int z) const {
        return static_cast<std::size_t> (wrap_index (z, height)) * width +
               static_cast<std::size_t> (wrap_index (x, width));
      }

      // Bilinear over the cells, wrapping.
      SurfaceElevation at (plan_position_t p) const {
        const float gx = static_cast<float> (x_of (p) / spacing_x);
        const float gz = static_cast<float> (z_of (p) / spacing_z);
        const float fx = std::floor (gx);
        const float fz = std::floor (gz);
        const int x = static_cast<int> (fx);
        const int z = static_cast<int> (fz);
        const float tx = gx - fx;
        const float tz = gz - fz;
        const int x0 = (x >= 0 && x < width) ? x : wrap_index (x, width);
        const int x1 = x0 + 1 < width ? x0 + 1 : 0;
        const int z0 = (z >= 0 && z < height) ? z : wrap_index (z, height);
        const int z1 = z0 + 1 < height ? z0 + 1 : 0;
        const std::size_t row0 = static_cast<std::size_t> (z0) * width;
        const std::size_t row1 = static_cast<std::size_t> (z1) * width;
        return interpolate (
          interpolate (heights[row0 + x0], heights[row0 + x1], tx),
          interpolate (heights[row1 + x0], heights[row1 + x1], tx),
          tz);
      }

      meters_t depth (plan_position_t p) const {
        return flood.water_depths ()[cell (
          static_cast<int> (
            std::lround (static_cast<float> (x_of (p) / spacing_x))),
          static_cast<int> (
            std::lround (static_cast<float> (z_of (p) / spacing_z))))];
      }
    };

    // The planning lattice: the world read every twenty metres or so, with
    // what a road needs to know of each node.
    struct Lattice {
      enum Water : std::uint8_t { Dry, Shallow, Deep, Sea };

      int width = 0;
      int height = 0;
      meters_t spacing_x {};
      meters_t spacing_z {};
      std::vector<SurfaceElevation> elevation;
      std::vector<std::uint8_t> water;
      // Zero off the rivers; on them, how dear a bridge is, growing with
      // the country the river drains.
      std::vector<scale_factor_t> river;
      std::vector<square_meters_t> catchment;
      // The steepest fall to a dry neighbour.
      std::vector<slope_t> steepness;
      // Per node and step (steps, below), how far the ground between the
      // two nodes stands off the straight line joining them, on average:
      // the cut and fill a road along that step would need, which the
      // nodes alone do not see (a spur crossing between them).
      std::vector<meters_t> earthwork;
      // What stands on the ground and how wet it is (RoadGround).
      std::vector<ForestCover> forest;
      std::vector<MireCover> mire;
      std::vector<SoilWetness> wetness;

      std::size_t node (int x, int y) const {
        return static_cast<std::size_t> (wrap_index (y, height)) * width +
               static_cast<std::size_t> (wrap_index (x, width));
      }

      std::size_t step_node (int x, int y, int dx, int dy) const {
        int nx = x + dx;
        if (nx < 0 || nx >= width)
          nx = wrap_index (nx, width);
        int ny = y + dy;
        if (ny < 0 || ny >= height)
          ny = wrap_index (ny, height);
        return static_cast<std::size_t> (ny) * width +
               static_cast<std::size_t> (nx);
      }

      int x (std::size_t node) const {
        return static_cast<int> (node % static_cast<std::size_t> (width));
      }

      int y (std::size_t node) const {
        return static_cast<int> (node / static_cast<std::size_t> (width));
      }

      std::size_t size () const {
        return elevation.size ();
      }

      int delta (int from, int to, int period) const {
        int d = to - from;
        if (d > period / 2)
          d -= period;
        if (d < -period / 2)
          d += period;
        return d;
      }

      meters_t distance (std::size_t a, std::size_t b) const {
        return hypot (
          plan_displacement (delta (x (a), x (b), width) * spacing_x,
                             delta (y (a), y (b), height) * spacing_z));
      }

      bool dry (std::size_t node) const {
        return water[node] == Dry && river[node] == 0.0f * scale_factor[one];
      }

      // The world's period, as the lattice covers it.
      plan_extent_t period () const {
        return plan_extent (width * spacing_x, height * spacing_z);
      }

      // Where a node stands.
      plan_position_t at (std::size_t node) const {
        return plan_position (x (node) * spacing_x, y (node) * spacing_z);
      }
    };

    // Past half cover a mire swallows a road, and a road keeps out of it.
    constexpr MireCover impassable_mire = 0.5f * map::sphagnum_abundance[one];
    constexpr square_meters_t square_kilometre = 1.0e6f * u::m * u::m;

    // How far `level` stands above `base` (below, if negative).
    meters_t above (SurfaceElevation level, SurfaceElevation base) {
      return quantity_cast<isq::height> (level - base);
    }

    // Half way between two heights.
    SurfaceElevation midway (SurfaceElevation a, SurfaceElevation b) {
      return SurfaceElevation (0.5f *
                               (a.delta_from_zero () + b.delta_from_zero ()));
    }

    // `wa` of the way to `a` and `wb` of the way to `b`, from the origin.
    plan_position_t
    weighted (float wa, plan_position_t a, float wb, plan_position_t b) {
      return plan_position_t (wa * a.delta_from_zero () +
                              wb * b.delta_from_zero ());
    }

    // The steps a search may take: the eight neighbours and the eight
    // knight's moves, so that a route may hold a grade across a slope
    // without a staircase of right angles.
    constexpr std::array<std::array<int, 2>, 16> steps { {
      { 1, 0 },
      { -1, 0 },
      { 0, 1 },
      { 0, -1 },
      { 1, 1 },
      { 1, -1 },
      { -1, 1 },
      { -1, -1 },
      { 2, 1 },
      { 2, -1 },
      { -2, 1 },
      { -2, -1 },
      { 1, 2 },
      { 1, -2 },
      { -1, 2 },
      { -1, -2 },
    } };
    // For each step k with displacement (dx, dy), opposite_step[k] is the step
    // with (-dx, -dy). Used by backward searches to read the exact directed
    // forward price mover.price[prev * steps.size() + k].
    constexpr std::array<std::size_t, steps.size ()> opposite_step {
      1, 0, 3, 2, 7, 6, 5, 4, 10, 11, 8, 9, 14, 15, 12, 13,
    };

    Lattice read_lattice (const TerrainDomain& domain,
                          std::span<const SurfaceElevation> elevations,
                          const FloodField& flood,
                          const DrainageGraph& drainage,
                          const RoadGround& ground,
                          square_meters_t river_area,
                          SurfaceElevation sea_level) {
      const int source_width = static_cast<int> (domain.width ());
      const int source_height = static_cast<int> (domain.height ());
      const meters_t source_x = domain.spacing_x ();
      const meters_t source_z = domain.spacing_z ();
      constexpr meters_t spacing = 20.0f * u::m;
      // Keep the planning lattice within 2048 cells per side so 80+ km worlds
      // stay within fixed memory (~4M nodes) while 10–40 km stay at 20 m.
      constexpr int max_lattice_side = 2048;
      Lattice lattice;
      lattice.width =
        std::clamp (static_cast<int> (std::round (
                      static_cast<float> (source_width * source_x / spacing))),
                    std::min (8, source_width),
                    std::min (source_width, max_lattice_side));
      lattice.height =
        std::clamp (static_cast<int> (std::round (
                      static_cast<float> (source_height * source_z / spacing))),
                    std::min (8, source_height),
                    std::min (source_height, max_lattice_side));
      lattice.spacing_x = source_width * source_x / lattice.width;
      lattice.spacing_z = source_height * source_z / lattice.height;
      const std::size_t count =
        static_cast<std::size_t> (lattice.width) * lattice.height;
      lattice.elevation.resize (count);
      lattice.water.resize (count);
      lattice.river.assign (count, 0.0f * scale_factor[one]);
      lattice.catchment.resize (count);
      lattice.steepness.resize (count);
      lattice.forest.assign (count, 0.0f * map::forest_cover[one]);
      lattice.mire.assign (count, 0.0f * map::sphagnum_abundance[one]);
      lattice.wetness.assign (count, 0.0f * soil_wetness[one]);

      const auto source_cell = [&] (int x, int y) {
        return static_cast<std::size_t> (y * source_height / lattice.height) *
                 source_width +
               static_cast<std::size_t> (x * source_width / lattice.width);
      };
      parallel_for (
        static_cast<std::size_t> (lattice.height),
        16,
        [&] (std::size_t begin, std::size_t end) {
          for (std::size_t uy = begin; uy < end; ++uy) {
            const int y = static_cast<int> (uy);
            const int cy0 = y * source_height / lattice.height;
            const int cy1 =
              std::max (cy0 + 1, (y + 1) * source_height / lattice.height);
            const std::size_t row_base = uy * lattice.width;
            for (int x = 0; x < lattice.width; ++x) {
              const std::size_t node = row_base + static_cast<std::size_t> (x);
              const std::size_t cell = source_cell (x, y);
              lattice.elevation[node] = elevations[cell];
              // Aggregate standing water across every source cell in this
              // lattice footprint so coarse sampling never misses a cove, pond,
              // or narrow lake bay.
              const int cx0 = x * source_width / lattice.width;
              const int cx1 =
                std::max (cx0 + 1, (x + 1) * source_width / lattice.width);
              Lattice::Water water = Lattice::Dry;
              for (int cy = cy0; cy < cy1 && water != Lattice::Sea; ++cy) {
                const std::size_t src_row =
                  static_cast<std::size_t> (cy) * source_width;
                for (int cx = cx0; cx < cx1; ++cx) {
                  const std::size_t sample = src_row + cx;
                  const StandingWaterDepth depth =
                    flood.water_depths ()[sample];
                  if (depth <= 1e-3f * u::m)
                    continue;
                  const Lattice::Water kind =
                    flood.water_levels ()[sample] < sea_level + 0.35f * u::m
                      ? Lattice::Sea
                    : depth > 0.5f * u::m ? Lattice::Deep
                                          : Lattice::Shallow;
                  if (kind > water) {
                    water = kind;
                    if (water == Lattice::Sea)
                      break;
                  }
                }
              }
              lattice.water[node] = water;
              lattice.catchment[node] = drainage.contributing_area_at (cell);
              const auto read =
                [cell]<typename Cover> (std::span<const Cover> field) {
                  return cell < field.size ()
                           ? std::clamp (field[cell],
                                         0.0f * Cover::reference,
                                         1.0f * Cover::reference)
                           : 0.0f * Cover::reference;
                };
              lattice.forest[node] = read (ground.forest_cover);
              lattice.mire[node] = read (ground.mire);
              lattice.wetness[node] = read (ground.wetness);
            }
          }
        });

      // Every river cell marks the node it falls in, and the band is
      // widened by a node either side so that no step of the search can
      // leap a river without paying for its bridge.
      std::vector<scale_factor_t> marked (count, 0.0f * scale_factor[one]);
      parallel_for (
        static_cast<std::size_t> (lattice.height),
        16,
        [&] (std::size_t begin, std::size_t end) {
          const std::int64_t lh = lattice.height;
          const std::int64_t sh = source_height;
          for (std::size_t ly = begin; ly < end; ++ly) {
            const int cy_begin = static_cast<int> (
              (static_cast<std::int64_t> (ly) * sh + lh - 1) / lh);
            const int cy_end = std::min (
              source_height,
              static_cast<int> (
                (static_cast<std::int64_t> (ly + 1) * sh + lh - 1) / lh));
            const std::size_t row_base = ly * lattice.width;
            for (int cy = cy_begin; cy < cy_end; ++cy) {
              const std::size_t src_row =
                static_cast<std::size_t> (cy) * source_width;
              for (int cx = 0; cx < source_width; ++cx) {
                const std::size_t cell = src_row + cx;
                const square_meters_t area =
                  drainage.contributing_area_at (cell);
                if (area < river_area ||
                    flood.water_depths ()[cell] > 1e-3f * u::m)
                  continue;
                const std::size_t node =
                  row_base +
                  static_cast<std::size_t> (cx * lattice.width / source_width);
                marked[node] = std::max (
                  marked[node],
                  (1.0f +
                   0.5f * cr::log2 (static_cast<float> (area / river_area))) *
                    scale_factor[one]);
              }
            }
          }
        });
      parallel_for (
        static_cast<std::size_t> (lattice.height),
        16,
        [&] (std::size_t begin, std::size_t end) {
          for (std::size_t uy = begin; uy < end; ++uy) {
            const int y = static_cast<int> (uy);
            const std::size_t row_base = uy * lattice.width;
            for (int x = 0; x < lattice.width; ++x) {
              scale_factor_t strongest = 0.0f * scale_factor[one];
              for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                  strongest = std::max (
                    strongest, marked[lattice.step_node (x, y, dx, dy)]);
              lattice.river[row_base + static_cast<std::size_t> (x)] =
                strongest;
            }
          }
        });

      const meters_t run_x = lattice.spacing_x;
      const meters_t run_z = lattice.spacing_z;
      const meters_t run_diag =
        hypot (plan_displacement (lattice.spacing_x, lattice.spacing_z));
      parallel_for (
        static_cast<std::size_t> (lattice.height),
        16,
        [&] (std::size_t begin, std::size_t end) {
          for (std::size_t uy = begin; uy < end; ++uy) {
            const int y = static_cast<int> (uy);
            const std::size_t row_base = uy * lattice.width;
            for (int x = 0; x < lattice.width; ++x) {
              const std::size_t node = row_base + static_cast<std::size_t> (x);
              const SurfaceElevation h0 = lattice.elevation[node];
              slope_t steepest = 0.0f * terrain_slope[one];
              for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                  if (dx == 0 && dy == 0)
                    continue;
                  const std::size_t other = lattice.step_node (x, y, dx, dy);
                  // The ground's own slope: a shore is not steep for the bed
                  // beneath the water beside it.
                  if (lattice.water[other] != Lattice::Dry)
                    continue;
                  const meters_t dist = lattice.width > 2 && lattice.height > 2
                                          ? (dx == 0   ? run_z
                                             : dy == 0 ? run_x
                                                       : run_diag)
                                          : lattice.distance (node, other);
                  steepest =
                    std::max (steepest,
                              quantity_cast<terrain_slope> (
                                rise (h0, lattice.elevation[other]) / dist));
                }
              lattice.steepness[node] = steepest;
            }
          }
        });

      // Bilinear over the source, wrapping.
      const FineGround source { elevations,    flood,    source_width,
                                source_height, source_x, source_z };
      std::array<plan_displacement_t, steps.size ()> step_d;
      std::array<meters_t, steps.size ()> step_run;
      std::array<int, steps.size ()> step_samples;
      const meters_t max_source = std::max (source_x, source_z);
      for (std::size_t k = 0; k < steps.size (); ++k) {
        step_d[k] = plan_displacement (steps[k][0] * lattice.spacing_x,
                                       steps[k][1] * lattice.spacing_z);
        step_run[k] = hypot (step_d[k]);
        step_samples[k] =
          std::max (2,
                    static_cast<int> (std::ceil (
                      static_cast<float> (step_run[k] / max_source))));
      }
      lattice.earthwork.assign (count * steps.size (), 0.0f * u::m);
      // Earthwork is only read by cart steps that pass the water, mire, and
      // grade gates; skipping edges a cart cannot take leaves the cost field
      // identical.
      parallel_chunks (count, 1024, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t node = begin; node < end; ++node) {
          if (lattice.water[node] >= Lattice::Deep)
            continue;
          const int nx = lattice.x (node);
          const int ny = lattice.y (node);
          const meters_t ax =
            static_cast<float> (nx * source_width / lattice.width) * source_x;
          const meters_t az =
            static_cast<float> (ny * source_height / lattice.height) * source_z;
          const plan_position_t a = plan_position (ax, az);
          const SurfaceElevation h0 = lattice.elevation[node];
          for (std::size_t k = 0; k < steps.size (); ++k) {
            const std::size_t other =
              lattice.step_node (nx, ny, steps[k][0], steps[k][1]);
            const SurfaceElevation h1 = lattice.elevation[other];
            if (lattice.water[other] >= Lattice::Deep ||
                lattice.mire[other] > impassable_mire ||
                grade_of (rise (h0, h1), step_run[k]) > 0.16f * grade[one])
              continue;
            const plan_displacement_t d = step_d[k];
            const int samples = step_samples[k];
            meters_t off = 0.0f * u::m;
            for (int i = 1; i < samples; ++i) {
              const float t = static_cast<float> (i) / samples;
              const SurfaceElevation line = interpolate (h0, h1, t);
              off += rise (line, source.at (a + d * t));
            }
            lattice.earthwork[node * steps.size () + k] = off / (samples - 1);
          }
        }
      });
      return lattice;
    }

    enum Way : std::uint8_t { None, Path, Built };

    // How dear each mover finds a step from a to b of the given run, as
    // the length of easy road it is worth.
    struct Mover {
      enum class Kind { Cart, Walker } kind;
      // How much less an existing way costs to follow than to build.
      proportion_t reuse = 1.0f * proportion[one];

      // The terrain price of a directed edge is shared by every search.
      // Only the reuse discount changes as roads are laid.
      std::vector<meters_t> price;
      Mover (const Lattice& lattice, Kind kind, proportion_t reuse);

      meters_t step (const Lattice& lattice,
                     std::size_t a,
                     std::size_t b,
                     meters_t run,
                     meters_t earthwork = 0.0f * u::m) const {
        // Each metre the ground stands off the step's line costs a metre.
        constexpr per_metre_t per_earthwork = 1.0f / u::m;
        const grade_t pitch =
          grade_of (rise (lattice.elevation[a], lattice.elevation[b]), run);
        meters_t cost = 0.0f * u::m;
        if (kind == Kind::Cart) {
          if (lattice.water[a] >= Lattice::Deep ||
              lattice.water[b] >= Lattice::Deep || pitch > 0.16f * grade[one])
            return unreachable;
          // A mire swallows a road: past half cover it is not built on,
          // and below that it is dear (Galin et al. 2010's terms, with
          // forest for their tree density).
          if (lattice.mire[b] > impassable_mire)
            return unreachable;
          const auto steep = pitch / (0.06f * grade[one]);
          cost = run * (1.0f + steep * steep);
          // Shallow water and rivers are crossed cleanly on short bridges,
          // never followed lengthwise down a channel or lake edge.
          if (lattice.water[b] == Lattice::Shallow)
            cost *= 60.0f;
          cost += quantity_cast<isq::length> (run * 14.0f * lattice.river[b]);
          cost += meters_t (
            run * (1.5f * lattice.forest[b] + 6.0f * lattice.mire[b] +
                   1.0f * lattice.wetness[b] + per_earthwork * earthwork));
        } else {
          if (lattice.water[b] != Lattice::Dry || pitch > 0.5f * grade[one])
            return unreachable;
          const auto steep = pitch / (0.2f * grade[one]);
          cost = run * (1.0f + steep * steep);
          cost += quantity_cast<isq::length> (run * 1.5f * lattice.river[b]);
          cost +=
            meters_t (run * (0.4f * lattice.forest[b] + 2.0f * lattice.mire[b] +
                             0.3f * lattice.wetness[b]));
        }
        return cost;
      }
    };

    struct Search {
      std::vector<meters_t> cost;
      std::vector<std::uint32_t> from;
    };

    // The open list of a search: the cheapest node reached first, in a 4-ary
    // min-heap whose total order on (cost, node) matches std::priority_queue.
    using Entry = std::pair<meters_t, std::uint32_t>;
    struct MinHeap {
      std::vector<Entry> data;

      void reserve (std::size_t n) {
        data.reserve (n);
      }
      bool empty () const {
        return data.empty ();
      }
      void push (Entry item) {
        std::size_t i = data.size ();
        data.push_back (item);
        while (i > 0) {
          const std::size_t parent = (i - 1) >> 2;
          if (!(item < data[parent]))
            break;
          data[i] = data[parent];
          i = parent;
        }
        data[i] = item;
      }
      Entry pop () {
        const Entry top = data[0];
        const Entry last = data.back ();
        data.pop_back ();
        const std::size_t n = data.size ();
        if (n > 0) {
          std::size_t i = 0;
          for (;;) {
            const std::size_t first = (i << 2) + 1;
            if (first >= n)
              break;
            std::size_t best = first;
            const std::size_t end = std::min (first + 4, n);
            for (std::size_t c = first + 1; c < end; ++c)
              if (data[c] < data[best])
                best = c;
            if (!(data[best] < last))
              break;
            data[i] = data[best];
            i = best;
          }
          data[i] = last;
        }
        return top;
      }
    };

    std::array<meters_t, steps.size ()> step_runs (const Lattice& lattice) {
      std::array<meters_t, steps.size ()> runs {};
      for (std::size_t k = 0; k < steps.size (); ++k)
        runs[k] = hypot (plan_displacement (steps[k][0] * lattice.spacing_x,
                                            steps[k][1] * lattice.spacing_z));
      return runs;
    }

    // What the mover pays for step k (of steps) from a node, unreachable
    // where it may not go.
    meters_t terrain_cost (const Lattice& lattice,
                           const Mover& mover,
                           std::size_t node,
                           int x,
                           int y,
                           std::size_t k,
                           meters_t run) {
      const auto [dx, dy] = steps[k];
      const std::size_t next = lattice.step_node (x, y, dx, dy);
      const meters_t ew =
        mover.kind == Mover::Kind::Cart && !lattice.earthwork.empty ()
          ? lattice.earthwork[node * steps.size () + k]
          : 0.0f * u::m;
      meters_t step = mover.step (lattice, node, next, run, ew);
      // A knight's move passes over two cells on its way: both must be
      // passable too, or it would cut the corner of a mire or a lake.
      if (step < unreachable && (std::abs (dx) == 2 || std::abs (dy) == 2)) {
        const int mx = std::abs (dx) == 2 ? dx / 2 : 0;
        const int my = std::abs (dy) == 2 ? dy / 2 : 0;
        for (const std::size_t over :
             { lattice.step_node (x, y, mx, my),
               lattice.step_node (x, y, mx ? mx : dx, my ? my : dy) })
          if (!(mover.step (lattice, node, over, 0.5f * run) < unreachable))
            step = unreachable;
      }
      return step;
    }

    Mover::Mover (const Lattice& lattice, Kind type, proportion_t discount)
        : kind (type), reuse (discount),
          price (lattice.size () * steps.size ()) {
      const auto runs = step_runs (lattice);
      parallel_for (lattice.size (), 2048, [&] (size_t begin, size_t end) {
        const int w = lattice.width;
        for (size_t node = begin; node < end; ++node) {
          const int y = static_cast<int> (node) / w;
          const int x = static_cast<int> (node) - y * w;
          for (size_t k = 0; k < steps.size (); ++k)
            price[node * steps.size () + k] =
              terrain_cost (lattice, *this, node, x, y, k, runs[k]);
        }
      });
    }

    struct SearchScratch {
      Search result;
      std::vector<std::uint32_t> touched;
      MinHeap open;

      explicit SearchScratch (std::size_t count)
          : result { std::vector<meters_t> (count, unreachable),
                     std::vector<std::uint32_t> (count) } {
        open.reserve (std::min<std::size_t> (count, 65536));
      }

      void reset () {
        for (const std::uint32_t node : touched)
          result.cost[node] = unreachable;
        touched.clear ();
        open.data.clear ();
      }
    };

    enum class WayMode { None, Cart, Walker };

    template <WayMode Mode, typename Stop>
    void search_into_mode (SearchScratch& scratch,
                           const Lattice& lattice,
                           const std::uint8_t* way_data,
                           const std::vector<std::size_t>& sources,
                           const Mover& mover,
                           Stop&& stop) {
      const int w = lattice.width;
      const int h = lattice.height;
      const proportion_t reuse = mover.reuse;
      std::array<std::ptrdiff_t, steps.size ()> offsets;
      for (std::size_t k = 0; k < steps.size (); ++k)
        offsets[k] =
          static_cast<std::ptrdiff_t> (steps[k][1]) * w + steps[k][0];

      scratch.reset ();
      Search& result = scratch.result;
      std::vector<std::uint32_t>& touched = scratch.touched;
      MinHeap& open = scratch.open;
      for (const std::size_t source : sources) {
        if (!(result.cost[source] < unreachable))
          touched.push_back (static_cast<std::uint32_t> (source));
        result.cost[source] = 0.0f * u::m;
        result.from[source] = static_cast<std::uint32_t> (source);
        open.push ({ 0.0f * u::m, static_cast<std::uint32_t> (source) });
      }
      const auto relax = [&] (std::uint32_t node,
                              meters_t cost,
                              std::size_t next,
                              meters_t base) {
        meters_t step = base;
        if constexpr (Mode == WayMode::Cart) {
          if (way_data[next] == Built)
            step = meters_t (base * reuse);
        } else if constexpr (Mode == WayMode::Walker) {
          if (way_data[next] != None)
            step = meters_t (base * reuse);
        }
        const meters_t reached = cost + step;
        if (reached < result.cost[next]) {
          if (!(result.cost[next] < unreachable))
            touched.push_back (static_cast<std::uint32_t> (next));
          result.cost[next] = reached;
          result.from[next] = node;
          open.push ({ reached, static_cast<std::uint32_t> (next) });
        }
      };
      while (!open.empty ()) {
        const auto [cost, node] = open.pop ();
        if (cost > result.cost[node])
          continue;
        if (stop (cost, node))
          break;
        const int y = static_cast<int> (node) / w;
        const int x = static_cast<int> (node) - y * w;
        const meters_t* price_row =
          mover.price.data () + static_cast<std::size_t> (node) * steps.size ();
        if (x >= 2 && x < w - 2 && y >= 2 && y < h - 2) {
          const auto base_node = static_cast<std::ptrdiff_t> (node);
          for (std::size_t k = 0; k < steps.size (); ++k) {
            const meters_t base = price_row[k];
            if (!(base < unreachable))
              continue;
            relax (node,
                   cost,
                   static_cast<std::size_t> (base_node + offsets[k]),
                   base);
          }
        } else {
          for (std::size_t k = 0; k < steps.size (); ++k) {
            const meters_t base = price_row[k];
            if (!(base < unreachable))
              continue;
            relax (node,
                   cost,
                   lattice.step_node (x, y, steps[k][0], steps[k][1]),
                   base);
          }
        }
      }
    }

    template <typename Stop>
    void search_into (SearchScratch& scratch,
                      const Lattice& lattice,
                      const std::vector<std::uint8_t>* ways,
                      const std::vector<std::size_t>& sources,
                      const Mover& mover,
                      Stop&& stop) {
      if (!ways)
        search_into_mode<WayMode::None> (
          scratch, lattice, nullptr, sources, mover, stop);
      else if (mover.kind == Mover::Kind::Cart)
        search_into_mode<WayMode::Cart> (
          scratch, lattice, ways->data (), sources, mover, stop);
      else
        search_into_mode<WayMode::Walker> (
          scratch, lattice, ways->data (), sources, mover, stop);
    }

    template <typename Stop>
    Search search_until (const Lattice& lattice,
                         const std::vector<std::uint8_t>* ways,
                         const std::vector<std::size_t>& sources,
                         const Mover& mover,
                         Stop&& stop) {
      SearchScratch scratch (lattice.size ());
      search_into (scratch, lattice, ways, sources, mover, stop);
      return std::move (scratch.result);
    }

    // Backward single- or multi-seed Dijkstra using exact directed forward edge
    // costs mover.price[prev * steps.size() + k], stopping as soon as any node
    // with ways[node] == Built is popped. Since no optimal path from Built to a
    // seed passes through another Built node, the reuse discount never applies
    // on interior steps and this finds the exact same shortest path as a
    // forward multi-source search from all Built nodes — while touching only a
    // local disk around the seeds instead of flooding the entire road network.
    // Returns the path ordered from the winning seed to the reached Built node
    // (empty if unreachable).
    std::vector<std::size_t> search_back_to_built (
      SearchScratch& scratch,
      const Lattice& lattice,
      const std::vector<std::uint8_t>& ways,
      std::span<const std::pair<std::size_t, meters_t>> seeds,
      const Mover& mover) {
      const int w = lattice.width;
      const int h = lattice.height;
      const std::uint8_t* way_data = ways.data ();
      std::array<std::ptrdiff_t, steps.size ()> back_offsets;
      for (std::size_t k = 0; k < steps.size (); ++k) {
        const auto [dx, dy] = steps[opposite_step[k]];
        back_offsets[k] = static_cast<std::ptrdiff_t> (dy) * w + dx;
      }

      scratch.reset ();
      Search& result = scratch.result;
      std::vector<std::uint32_t>& touched = scratch.touched;
      MinHeap& open = scratch.open;
      for (const auto& [seed, init_cost] : seeds) {
        if (init_cost < result.cost[seed]) {
          if (!(result.cost[seed] < unreachable))
            touched.push_back (static_cast<std::uint32_t> (seed));
          result.cost[seed] = init_cost;
          result.from[seed] = static_cast<std::uint32_t> (seed);
          open.push ({ init_cost, static_cast<std::uint32_t> (seed) });
        }
      }

      std::size_t reached_built = lattice.size ();
      const meters_t* prices = mover.price.data ();
      const auto relax = [&] (std::uint32_t node,
                              meters_t cost,
                              std::size_t prev,
                              std::size_t k) {
        const meters_t step = prices[prev * steps.size () + k];
        if (!(step < unreachable))
          return;
        const meters_t total = cost + step;
        if (total < result.cost[prev]) {
          if (!(result.cost[prev] < unreachable))
            touched.push_back (static_cast<std::uint32_t> (prev));
          result.cost[prev] = total;
          result.from[prev] = node;
          open.push ({ total, static_cast<std::uint32_t> (prev) });
        }
      };

      while (!open.empty ()) {
        const auto [cost, node] = open.pop ();
        if (cost > result.cost[node])
          continue;
        if (way_data[node] == Built) {
          reached_built = node;
          break;
        }
        const int y = static_cast<int> (node) / w;
        const int x = static_cast<int> (node) - y * w;
        if (x >= 2 && x < w - 2 && y >= 2 && y < h - 2) {
          const auto base_node = static_cast<std::ptrdiff_t> (node);
          for (std::size_t k = 0; k < steps.size (); ++k)
            relax (node,
                   cost,
                   static_cast<std::size_t> (base_node + back_offsets[k]),
                   k);
        } else {
          for (std::size_t k = 0; k < steps.size (); ++k) {
            const auto [bdx, bdy] = steps[opposite_step[k]];
            relax (node, cost, lattice.step_node (x, y, bdx, bdy), k);
          }
        }
      }

      if (reached_built == lattice.size ())
        return {};
      std::vector<std::size_t> path;
      std::size_t cur = reached_built;
      path.push_back (cur);
      while (result.from[cur] != cur) {
        cur = result.from[cur];
        path.push_back (cur);
      }
      std::ranges::reverse (path);
      return path;
    }

    // Forward fresh-terrain Dijkstra from a single origin confined to nodes
    // within Euclidean torus distance `max_radius` of `origin`. Any path whose
    // total length is < max_radius can never leave that disk (triangle
    // inequality).
    template <typename Stop>
    void search_into_disk (SearchScratch& scratch,
                           const Lattice& lattice,
                           std::size_t origin,
                           meters_t max_radius,
                           const Mover& mover,
                           Stop&& stop) {
      const int w = lattice.width;
      const int h = lattice.height;
      const int ox = lattice.x (origin);
      const int oy = lattice.y (origin);
      const meters_t sx = lattice.spacing_x;
      const meters_t sz = lattice.spacing_z;
      const square_meters_t r2 = max_radius * max_radius;
      const int max_dx = static_cast<int> (std::ceil (
        static_cast<float> (max_radius / std::max (sx, 1e-3f * u::m))));
      const int max_dy = static_cast<int> (std::ceil (
        static_cast<float> (max_radius / std::max (sz, 1e-3f * u::m))));
      std::array<std::ptrdiff_t, steps.size ()> offsets;
      for (std::size_t k = 0; k < steps.size (); ++k)
        offsets[k] =
          static_cast<std::ptrdiff_t> (steps[k][1]) * w + steps[k][0];

      scratch.reset ();
      Search& result = scratch.result;
      std::vector<std::uint32_t>& touched = scratch.touched;
      MinHeap& open = scratch.open;
      touched.push_back (static_cast<std::uint32_t> (origin));
      result.cost[origin] = 0.0f * u::m;
      result.from[origin] = static_cast<std::uint32_t> (origin);
      open.push ({ 0.0f * u::m, static_cast<std::uint32_t> (origin) });

      const auto inside = [&] (int nx, int ny) {
        const int dx = lattice.delta (ox, nx, w);
        if (std::abs (dx) > max_dx)
          return false;
        const int dy = lattice.delta (oy, ny, h);
        if (std::abs (dy) > max_dy)
          return false;
        const meters_t fx = dx * sx;
        const meters_t fz = dy * sz;
        return fx * fx + fz * fz < r2;
      };

      while (!open.empty ()) {
        const auto [cost, node] = open.pop ();
        if (cost > result.cost[node])
          continue;
        if (stop (cost, node))
          break;
        const int y = static_cast<int> (node) / w;
        const int x = static_cast<int> (node) - y * w;
        const meters_t* price_row =
          mover.price.data () + static_cast<std::size_t> (node) * steps.size ();
        const bool interior = x >= 2 && x < w - 2 && y >= 2 && y < h - 2;
        for (std::size_t k = 0; k < steps.size (); ++k) {
          const meters_t base = price_row[k];
          if (!(base < unreachable))
            continue;
          const std::size_t next =
            interior ? static_cast<std::size_t> (
                         static_cast<std::ptrdiff_t> (node) + offsets[k])
                     : lattice.step_node (x, y, steps[k][0], steps[k][1]);
          const int ny = static_cast<int> (next) / w;
          const int nx = static_cast<int> (next) - ny * w;
          if (!inside (nx, ny))
            continue;
          const meters_t reached = cost + base;
          if (reached < result.cost[next]) {
            if (!(result.cost[next] < unreachable))
              touched.push_back (static_cast<std::uint32_t> (next));
            result.cost[next] = reached;
            result.from[next] = node;
            open.push ({ reached, static_cast<std::uint32_t> (next) });
          }
        }
      }
    }

    // From a reached node back to the source the search came from.
    std::vector<std::size_t> trace (const Search& found, std::size_t node) {
      std::vector<std::size_t> path { node };
      while (found.from[node] != node) {
        node = found.from[node];
        path.push_back (node);
      }
      return path;
    }

    // Scale factor relative to the reference 10 km x 10 km (100 km^2) world:
    // 1.0 up to 100 km^2, growing as sqrt(area / 100 km^2) (= side / 10 km) on
    // larger continents so place counts scale linearly with side length rather
    // than exploding quadratically.
    scale_factor_t world_scale (const Lattice& lattice) {
      const square_meters_t area =
        lattice.width * lattice.spacing_x * lattice.height * lattice.spacing_z;
      const auto ratio = area / (100.0f * square_kilometre);
      return (ratio > 1.0f * one ? std::sqrt (static_cast<float> (ratio))
                                 : 1.0f) *
             scale_factor[one];
    }

    scale_factor_t spacing_factor (scale_factor_t scale) {
      return std::sqrt (static_cast<float> (scale)) * scale_factor[one];
    }

    // The cheapest way once round the world from `source` back to it, the
    // way round `axis` (0 across x, 1 across z) and back: an A* search over two
    // copies of the lattice joined end to end round that axis, where a step
    // over the seam passes from one copy to the other, from the source on
    // the first to the source on the second. Its nodes in order, the source
    // at both ends, and its cost; no nodes if there is no way round.
    std::pair<std::vector<std::size_t>, meters_t>
    search_round (const Lattice& lattice,
                  const std::vector<std::uint8_t>& ways,
                  std::size_t source,
                  const Mover& mover,
                  int axis) {
      const std::size_t size = lattice.size ();
      const int w = lattice.width;
      const int h = lattice.height;
      const int period = axis == 0 ? w : h;
      const bool is_cart = mover.kind == Mover::Kind::Cart;
      const proportion_t reuse = mover.reuse;
      const std::uint8_t* way_data = ways.data ();
      const int sx = lattice.x (source);
      const int sy = lattice.y (source);
      const meters_t spx = lattice.spacing_x;
      const meters_t spz = lattice.spacing_z;
      std::size_t reused_nodes = 0;
      for (std::size_t i = 0; i < size && reused_nodes <= 1; ++i)
        if (is_cart ? way_data[i] == Built : way_data[i] != None)
          ++reused_nodes;
      const meters_t max_step_run =
        std::max (hypot (plan_displacement (2.0f * spx, spz)),
                  hypot (plan_displacement (spx, 2.0f * spz)));
      const proportion_t h_scale =
        reused_nodes <= 1 ? 1.0f * proportion[one] : reuse;
      const meters_t h_margin =
        reused_nodes <= 1 ? 2.0f * max_step_run : 0.0f * u::m;
      const auto heuristic = [&] (int nx, int ny, std::size_t lap) -> meters_t {
        const meters_t dx_t = std::abs (lattice.delta (nx, sx, w)) * spx;
        const meters_t dy_t = std::abs (lattice.delta (ny, sy, h)) * spz;
        meters_t dist = 0.0f * u::m;
        if (lap == 1) {
          dist = hypot (plan_displacement (dx_t, dy_t));
        } else if (axis == 0) {
          const meters_t dx_need =
            std::min (nx + (w - sx), (w - nx) + sx) * spx;
          dist = hypot (plan_displacement (dx_need, dy_t));
        } else {
          const meters_t dy_need =
            std::min (ny + (h - sy), (h - ny) + sy) * spz;
          dist = hypot (plan_displacement (dx_t, dy_need));
        }
        return std::max (0.0f * u::m, meters_t (dist * h_scale) - h_margin);
      };

      std::array<std::ptrdiff_t, steps.size ()> offsets;
      for (std::size_t k = 0; k < steps.size (); ++k)
        offsets[k] =
          static_cast<std::ptrdiff_t> (steps[k][1]) * w + steps[k][0];

      std::vector<meters_t> cost (2 * size, unreachable);
      std::vector<std::uint32_t> from (2 * size);
      struct AStarEntry {
        meters_t f;
        meters_t g;
        std::uint32_t node;
        bool operator< (const AStarEntry& other) const {
          if (f != other.f)
            return f < other.f;
          if (g != other.g)
            return g < other.g;
          return node < other.node;
        }
      };
      std::vector<AStarEntry> open;
      open.reserve (std::min<std::size_t> (size, 65536));
      const auto push = [&] (AStarEntry item) {
        std::size_t i = open.size ();
        open.push_back (item);
        while (i > 0) {
          const std::size_t parent = (i - 1) >> 2;
          if (!(item < open[parent]))
            break;
          open[i] = open[parent];
          i = parent;
        }
        open[i] = item;
      };
      const auto pop = [&] () -> AStarEntry {
        const AStarEntry top = open[0];
        const AStarEntry last = open.back ();
        open.pop_back ();
        const std::size_t n = open.size ();
        if (n > 0) {
          std::size_t i = 0;
          for (;;) {
            const std::size_t first = (i << 2) + 1;
            if (first >= n)
              break;
            std::size_t best = first;
            const std::size_t end = std::min (first + 4, n);
            for (std::size_t c = first + 1; c < end; ++c)
              if (open[c] < open[best])
                best = c;
            if (!(open[best] < last))
              break;
            open[i] = open[best];
            i = best;
          }
          open[i] = last;
        }
        return top;
      };

      const std::size_t target = source + size;
      cost[source] = 0.0f * u::m;
      from[source] = static_cast<std::uint32_t> (source);
      push ({ heuristic (sx, sy, 0),
              0.0f * u::m,
              static_cast<std::uint32_t> (source) });
      while (!open.empty ()) {
        const auto [f_cost, reached_cost, lifted] = pop ();
        (void)f_cost;
        if (reached_cost > cost[lifted])
          continue;
        if (lifted == target)
          break;
        const std::size_t lap = lifted >= size ? 1 : 0;
        const std::size_t node = lap ? lifted - size : lifted;
        const int y = static_cast<int> (node) / w;
        const int x = static_cast<int> (node) - y * w;
        const bool interior = x >= 2 && x < w - 2 && y >= 2 && y < h - 2;
        const std::size_t same_lap = size * lap;
        const meters_t* price_row = mover.price.data () + node * steps.size ();
        for (std::size_t k = 0; k < steps.size (); ++k) {
          const meters_t base = price_row[k];
          if (!(base < unreachable))
            continue;
          std::size_t base_next;
          std::size_t next_lap = lap;
          std::size_t next;
          if (interior) {
            base_next = static_cast<std::size_t> (
              static_cast<std::ptrdiff_t> (node) + offsets[k]);
            next = base_next + same_lap;
          } else {
            const int along = axis == 0 ? x + steps[k][0] : y + steps[k][1];
            base_next = lattice.step_node (x, y, steps[k][0], steps[k][1]);
            next_lap = (along < 0 || along >= period) ? 1 - lap : lap;
            next = base_next + size * next_lap;
          }
          const std::uint8_t way = way_data[base_next];
          const bool reused = is_cart ? way == Built : way != None;
          const meters_t step = reused ? meters_t (base * reuse) : base;
          const meters_t reached = reached_cost + step;
          if (reached < cost[next]) {
            cost[next] = reached;
            from[next] = lifted;
            const int ny = static_cast<int> (base_next) / w;
            const int nx = static_cast<int> (base_next) - ny * w;
            push ({ reached + heuristic (nx, ny, next_lap),
                    reached,
                    static_cast<std::uint32_t> (next) });
          }
        }
      }
      if (!(cost[target] < unreachable))
        return { {}, unreachable };
      std::vector<std::size_t> path;
      for (std::size_t lifted = target;; lifted = from[lifted]) {
        path.push_back (lifted >= size ? lifted - size : lifted);
        if (lifted == source)
          break;
      }
      std::ranges::reverse (path);
      return { std::move (path), cost[target] };
    }

    meters_t path_length (const Lattice& lattice,
                          const std::vector<std::size_t>& path) {
      meters_t length = 0.0f * u::m;
      for (std::size_t i = 1; i < path.size (); ++i)
        length += lattice.distance (path[i - 1], path[i]);
      return length;
    }

    std::vector<plan_position_t> unwrap (const Lattice& lattice,
                                         const std::vector<std::size_t>& nodes,
                                         bool loop = false) {
      std::vector<plan_position_t> points;
      int x = lattice.x (nodes.front ());
      int y = lattice.y (nodes.front ());
      for (std::size_t i = 0; i < nodes.size (); ++i) {
        if (i > 0) {
          x += lattice.delta (
            lattice.x (nodes[i - 1]), lattice.x (nodes[i]), lattice.width);
          y += lattice.delta (
            lattice.y (nodes[i - 1]), lattice.y (nodes[i]), lattice.height);
        }
        points.push_back (
          plan_position (x * lattice.spacing_x, y * lattice.spacing_z));
      }
      // Two rounds of corner cutting take the lattice's angles off.
      for (int round = 0; round < 2 && points.size () > 2; ++round) {
        std::vector<plan_position_t> smooth;
        if (loop) {
          const plan_displacement_t wrap = points.back () - points.front ();
          const std::size_t span = points.size () - 1;
          for (std::size_t i = 0; i < span; ++i) {
            const plan_position_t a = points[i];
            const plan_position_t b = points[i + 1];
            smooth.push_back (weighted (0.75f, a, 0.25f, b));
            smooth.push_back (weighted (0.25f, a, 0.75f, b));
          }
          smooth.push_back (smooth.front () + wrap);
        } else {
          smooth.push_back (points.front ());
          for (std::size_t i = 0; i + 1 < points.size (); ++i) {
            const plan_position_t a = points[i];
            const plan_position_t b = points[i + 1];
            smooth.push_back (weighted (0.75f, a, 0.25f, b));
            smooth.push_back (weighted (0.25f, a, 0.75f, b));
          }
          smooth.push_back (points.back ());
        }
        points = std::move (smooth);
      }
      return points;
    }

    struct Planner {
      const Lattice& lattice;
      std::vector<std::uint8_t> ways;
      RoadNetwork network;
      // Each way's lattice nodes, beside network.roads.
      std::vector<std::vector<std::size_t>> road_nodes;

      std::vector<std::size_t> built () const {
        std::vector<std::size_t> nodes;
        for (std::size_t node = 0; node < ways.size (); ++node)
          if (ways[node] == Built)
            nodes.push_back (node);
        return nodes;
      }

      // Lays a traced path as a way of the given kind: the stretches that
      // are new, each with the old node it leaves from or joins.
      void lay (const std::vector<std::size_t>& path, Road::Kind kind) {
        const std::uint8_t mark = kind == Road::Kind::Road ? Built : Path;
        std::vector<std::size_t> piece;
        const auto emit = [&] {
          if (piece.size () >= 2) {
            network.roads.push_back ({ kind, unwrap (lattice, piece) });
            road_nodes.push_back (piece);
          }
          piece.clear ();
        };
        for (std::size_t i = 0; i < path.size (); ++i) {
          const bool old = ways[path[i]] >= mark;
          if (!old) {
            if (piece.empty () && i > 0)
              piece.push_back (path[i - 1]);
            piece.push_back (path[i]);
          } else if (!piece.empty ()) {
            piece.push_back (path[i]);
            emit ();
          }
        }
        emit ();
        for (const std::size_t node : path)
          ways[node] = std::max (ways[node], mark);
      }

      // Lays a way round the world (search_round's) whole, as the loop.
      void lay_round (const std::vector<std::size_t>& path) {
        Road road { Road::Kind::Road, unwrap (lattice, path, true) };
        road.loop = true;
        network.roads.push_back (std::move (road));
        road_nodes.push_back (path);
        for (const std::size_t node : path)
          ways[node] = Built;
      }

      RoadPlace place (RoadPlace::Kind kind, std::size_t node) const {
        return { kind, lattice.at (node), lattice.elevation[node] };
      }

      // Builds a road from the network to the node; false if none reaches.
      bool connect (std::size_t node, const Search& from_network) {
        if (!(from_network.cost[node] < unreachable))
          return false;
        lay (trace (from_network, node), Road::Kind::Road);
        return true;
      }
    };

    meters_t torus_distance (const Lattice& lattice, RoadPlace a, RoadPlace b) {
      return hypot (minimum_image (a.at - b.at, lattice.period ()));
    }

    // The node nearest a point.
    std::size_t node_at (const Lattice& lattice, plan_position_t at) {
      return lattice.node (
        static_cast<int> (
          std::lround (static_cast<float> (x_of (at) / lattice.spacing_x))),
        static_cast<int> (
          std::lround (static_cast<float> (z_of (at) / lattice.spacing_z))));
    }

    // Walks the line from a point some way above one node toward another
    // and says whether the ground keeps out of it.
    bool sees (const Lattice& lattice,
               std::size_t from,
               meters_t eye,
               std::size_t to,
               meters_t target) {
      const float dx = static_cast<float> (
        lattice.delta (lattice.x (from), lattice.x (to), lattice.width));
      const float dy = static_cast<float> (
        lattice.delta (lattice.y (from), lattice.y (to), lattice.height));
      const SurfaceElevation a = lattice.elevation[from] + eye;
      const SurfaceElevation b = lattice.elevation[to] + target;
      const int count = static_cast<int> (
        std::ceil (std::max (std::fabs (dx), std::fabs (dy))));
      for (int i = 1; i < count; ++i) {
        const float t = static_cast<float> (i) / count;
        const std::size_t node = lattice.node (
          lattice.x (from) + static_cast<int> (std::lround (dx * t)),
          lattice.y (from) + static_cast<int> (std::lround (dy * t)));
        if (lattice.elevation[node] > a + (b - a) * t + 0.5f * u::m)
          return false;
      }
      return true;
    }

    // Precomputed ray offsets and weights shared across all candidate
    // sanctuary sites on one lattice.
    struct RegardTable {
      static constexpr int rays = 64;
      struct Sample {
        int dx = 0;
        int dy = 0;
        meters_t d = 0.0f * u::m;
        meters_t weight = 0.0f * u::m;
      };
      std::array<std::vector<Sample>, rays> samples;

      explicit RegardTable (const Lattice& lattice) {
        constexpr meters_t step = 40.0f * u::m;
        constexpr meters_t reach = 4500.0f * u::m;
        for (int ray = 0; ray < rays; ++ray) {
          const radians_t angle = 2.0f * std::numbers::pi_v<float> *
                                  static_cast<float> (ray) / rays * u::rad;
          const per_metre_t ux = moppe::cos (angle) / lattice.spacing_x;
          const per_metre_t uy = moppe::sin (angle) / lattice.spacing_z;
          for (meters_t d = 60.0f * u::m; d < reach; d += step)
            samples[ray].push_back (
              { static_cast<int> (std::lround (static_cast<float> (ux * d))),
                static_cast<int> (std::lround (static_cast<float> (uy * d))),
                d,
                d * (1.0f - d / reach) });
        }
      }
    };

    // How much low, workable country a sanctuary here would see and be
    // seen from: Peatfield's rule that a peak sanctuary sees the region it
    // serves, whose fires are lit to be seen from the homes below, mostly
    // within an hour's walk. In millions of metres of country, each ray's
    // reach weighed toward its middle.
    scale_factor_t regard (const Lattice& lattice,
                           const RegardTable& table,
                           std::size_t site) {
      const int sx = lattice.x (site);
      const int sy = lattice.y (site);
      const SurfaceElevation eye = lattice.elevation[site] + 4.0f * u::m;
      const SurfaceElevation low_ground = eye - 30.0f * u::m;
      meters_t score = 0.0f * u::m;
      for (int ray = 0; ray < RegardTable::rays; ++ray) {
        grade_t horizon = -infinite * grade[one];
        for (const RegardTable::Sample& s : table.samples[ray]) {
          const std::size_t node = lattice.step_node (sx, sy, s.dx, s.dy);
          const SurfaceElevation ground = lattice.elevation[node];
          const bool served =
            lattice.water[node] == Lattice::Dry &&
            lattice.steepness[node] < 0.08f * terrain_slope[one] &&
            ground < low_ground;
          if (served &&
              grade_of (above (ground + 1.5f * u::m, eye), s.d) >= horizon)
            score += s.weight;
          horizon = std::max (horizon, grade_of (above (ground, eye), s.d));
        }
      }
      return quantity_cast<scale_factor> (score / (1.0e6f * u::m));
    }

    struct Sanctuary {
      std::size_t node;
      scale_factor_t score;
    };

    std::vector<Sanctuary> site_sanctuaries (const Lattice& lattice,
                                             SurfaceElevation sea_level) {
      const scale_factor_t scale = world_scale (lattice);
      const scale_factor_t spacing_scale = spacing_factor (scale);
      // The highest node of each 200 m block (widening gently on >10 km
      // worlds), and those blocks higher than every other within five blocks:
      // the summits.
      const int block = std::max (
        1,
        static_cast<int> (std::lround (static_cast<float> (
          meters_t (200.0f * u::m * spacing_scale) / lattice.spacing_x))));
      const int across = std::max (1, lattice.width / block);
      const int down = std::max (1, lattice.height / block);
      std::vector<std::size_t> tops (static_cast<std::size_t> (across) * down,
                                     0);
      std::vector<SurfaceElevation> top_height (
        tops.size (), surface_elevation_point (-infinite * u::m));
      for (int y = 0; y < down * block; ++y)
        for (int x = 0; x < across * block; ++x) {
          const std::size_t b = static_cast<std::size_t> (y / block) * across +
                                static_cast<std::size_t> (x / block);
          const std::size_t node = lattice.node (x, y);
          if (lattice.elevation[node] > top_height[b]) {
            top_height[b] = lattice.elevation[node];
            tops[b] = node;
          }
        }
      std::vector<std::size_t> summits;
      for (int by = 0; by < down; ++by)
        for (int bx = 0; bx < across; ++bx) {
          const std::size_t b = static_cast<std::size_t> (by) * across + bx;
          if (top_height[b] - sea_level < 40.0f * u::m)
            continue;
          bool highest = true;
          for (int dy = -2; dy <= 2 && highest; ++dy)
            for (int dx = -2; dx <= 2 && highest; ++dx) {
              const std::size_t other =
                static_cast<std::size_t> (wrap_index (by + dy, down)) * across +
                static_cast<std::size_t> (wrap_index (bx + dx, across));
              highest = other == b || top_height[other] < top_height[b] ||
                        (top_height[other] == top_height[b] && other > b);
            }
          if (!highest)
            continue;
          // A summit that stands over its country, not a bump on a plateau.
          SurfaceElevation lowest = surface_elevation_point (infinite * u::m);
          const int reach = static_cast<int> (
            static_cast<float> (1500.0f * u::m / lattice.spacing_x));
          for (int dy = -reach; dy <= reach; dy += 5)
            for (int dx = -reach; dx <= reach; dx += 5)
              lowest = std::min (
                lowest,
                lattice.elevation[lattice.node (lattice.x (tops[b]) + dx,
                                                lattice.y (tops[b]) + dy)]);
          if (top_height[b] - lowest >= 50.0f * u::m)
            summits.push_back (tops[b]);
        }

      // Each summit's best site: the top itself or a shoulder up to 500 m
      // off and 45 m down, as Petsopha stands on the peak that overlooks its
      // town rather than the highest of three.
      const RegardTable regard_table (lattice);
      std::vector<Sanctuary> sites (summits.size ());
      parallel_chunks (
        summits.size (), 1, [&] (std::size_t begin, std::size_t end) {
          for (std::size_t i = begin; i < end; ++i) {
            const std::size_t summit = summits[i];
            const int reach = static_cast<int> (
              static_cast<float> (500.0f * u::m / lattice.spacing_x));
            Sanctuary best { summit, regard (lattice, regard_table, summit) };
            for (int dy = -reach; dy <= reach; dy += 3)
              for (int dx = -reach; dx <= reach; dx += 3) {
                if (dx * dx + dy * dy > reach * reach || (dx == 0 && dy == 0))
                  continue;
                const std::size_t node = lattice.node (lattice.x (summit) + dx,
                                                       lattice.y (summit) + dy);
                if (lattice.water[node] != Lattice::Dry ||
                    lattice.elevation[node] <
                      lattice.elevation[summit] - 45.0f * u::m)
                  continue;
                const scale_factor_t score =
                  regard (lattice, regard_table, node);
                if (score > best.score)
                  best = { node, score };
              }
            sites[i] = best;
          }
        });
      std::sort (sites.begin (), sites.end (), [] (Sanctuary a, Sanctuary b) {
        return a.score != b.score ? a.score > b.score : a.node < b.node;
      });

      // The best of them, spread out: about one to every twelve square
      // kilometres. A fire is lit to be answered, so a site in sight of
      // one already kept counts for more than one that sees none of them
      // (Peatfield's intervisible sanctuaries): each next site is the best
      // by its regard, a site out of sight of every other taken at a
      // third of it.
      const square_meters_t area =
        lattice.width * lattice.spacing_x * lattice.height * lattice.spacing_z;
      const std::size_t limit = static_cast<std::size_t> (std::max (
        2.0f,
        std::round (area <= 100.0f * square_kilometre
                      ? static_cast<float> (area / square_kilometre / 12.0f)
                      : static_cast<float> (8.0f * scale))));
      const meters_t min_apart = meters_t (1400.0f * u::m * spacing_scale);
      const meters_t sight_reach = meters_t (6000.0f * u::m * spacing_scale);
      constexpr proportion_t alone = 0.35f * proportion[one];
      std::vector<Sanctuary> kept;
      std::vector<bool> taken (sites.size (), false);
      while (kept.size () < limit) {
        std::size_t best = sites.size ();
        scale_factor_t best_worth = 0.0f * scale_factor[one];
        for (std::size_t i = 0; i < sites.size (); ++i) {
          const Sanctuary& site = sites[i];
          if (taken[i] ||
              (!kept.empty () && site.score < 0.1f * kept.front ().score))
            continue;
          bool crowded = false;
          bool answered = kept.empty ();
          for (const Sanctuary& other : kept) {
            const meters_t apart = lattice.distance (site.node, other.node);
            crowded = crowded || apart < min_apart;
            answered =
              answered ||
              (apart < sight_reach &&
               sees (lattice, site.node, 4.0f * u::m, other.node, 4.0f * u::m));
          }
          const scale_factor_t worth = quantity_cast<scale_factor> (
            site.score * (answered ? 1.0f * proportion[one] : alone));
          if (!crowded && worth > best_worth) {
            best = i;
            best_worth = worth;
          }
        }
        if (best == sites.size () ||
            (!kept.empty () && best_worth < 0.3f * kept.front ().score))
          break;
        taken[best] = true;
        kept.push_back (sites[best]);
      }
      return kept;
    }

    // Lakes worth a road, largest first, each by the dry node where its
    // water leaves: the neighbour draining the most country. A lake of a
    // few hectares is worth one, and so is a pond where a river leaves
    // it, which is a millpond made.
    std::vector<std::size_t> lake_outlets (const Lattice& lattice,
                                           square_meters_t river_area) {
      std::vector<std::int32_t> label (lattice.size (), -1);
      struct Lake {
        std::size_t cells = 0;
        std::size_t outlet = 0;
        square_meters_t outlet_area = -1.0f * u::m * u::m;
      };
      std::vector<Lake> lakes;
      std::vector<std::size_t> stack;
      for (std::size_t start = 0; start < lattice.size (); ++start) {
        if (label[start] >= 0 || lattice.water[start] == Lattice::Dry ||
            lattice.water[start] == Lattice::Sea)
          continue;
        Lake lake;
        const auto id = static_cast<std::int32_t> (lakes.size ());
        label[start] = id;
        stack.push_back (start);
        while (!stack.empty ()) {
          const std::size_t node = stack.back ();
          stack.pop_back ();
          ++lake.cells;
          for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
              const std::size_t next =
                lattice.node (lattice.x (node) + dx, lattice.y (node) + dy);
              if (lattice.water[next] == Lattice::Dry) {
                if (lattice.catchment[next] > lake.outlet_area &&
                    lattice.steepness[next] < 0.2f * terrain_slope[one]) {
                  lake.outlet_area = lattice.catchment[next];
                  lake.outlet = next;
                }
              } else if (lattice.water[next] != Lattice::Sea &&
                         label[next] < 0) {
                label[next] = id;
                stack.push_back (next);
              }
            }
        }
        lakes.push_back (lake);
      }
      std::sort (
        lakes.begin (), lakes.end (), [] (const Lake& a, const Lake& b) {
          return a.cells != b.cells ? a.cells > b.cells : a.outlet < b.outlet;
        });
      const square_meters_t node_area = lattice.spacing_x * lattice.spacing_z;
      const square_meters_t world_area =
        static_cast<float> (lattice.size ()) * node_area;
      const scale_factor_t scale = world_scale (lattice);
      const std::size_t limit = static_cast<std::size_t> (
        std::max (2.0f,
                  std::round (world_area <= 100.0f * square_kilometre
                                ? static_cast<float> (world_area /
                                                      square_kilometre / 10.0f)
                                : static_cast<float> (10.0f * scale))));
      // On worlds larger than 10 km, space lake outlets out so adjacent
      // flood-basin puddles never pile multiple hamlets on the same shore.
      const meters_t min_apart =
        world_area > 100.0f * square_kilometre
          ? meters_t (400.0f * u::m * spacing_factor (scale))
          : 0.0f * u::m;
      std::vector<std::size_t> outlets;
      for (const Lake& lake : lakes) {
        if (outlets.size () >= limit)
          break;
        const square_meters_t area =
          static_cast<float> (lake.cells) * node_area;
        if (lake.outlet_area >= 0.0f * u::m * u::m &&
            (area >= 4.0e4f * u::m * u::m ||
             (area >= 8.0e3f * u::m * u::m &&
              lake.outlet_area >= river_area))) {
          bool crowded = false;
          for (const std::size_t kept : outlets) {
            if (kept == lake.outlet ||
                (min_apart > 0.0f * u::m &&
                 lattice.distance (kept, lake.outlet) < min_apart)) {
              crowded = true;
              break;
            }
          }
          if (!crowded)
            outlets.push_back (lake.outlet);
        }
      }
      return outlets;
    }

    // A well-mixed hash of a few numbers (lowbias32), read as [0, 1).
    proportion_t
    roll (std::uint32_t seed, std::size_t node, std::uint32_t salt) {
      std::uint32_t x = seed ^
                        (static_cast<std::uint32_t> (node) * 0x9e3779b9U) ^
                        (salt * 0x85ebca6bU);
      for (int round = 0; round < 2; ++round) {
        x ^= x >> 16;
        x *= 0x7feb352dU;
        x ^= x >> 15;
        x *= 0x846ca68bU;
        x ^= x >> 16;
      }
      return static_cast<float> (x >> 8) / static_cast<float> (1u << 24) *
             proportion[one];
    }

    // When a place of each kind was founded and how likely, and how long
    // ago, it went quiet. The sanctuaries are older than any farm and
    // outlive the people who lit their fires (Peatfield 1983); the
    // trailhead is this century's.
    void roll_history (RoadPlace& place, std::size_t node, std::uint32_t seed) {
      struct History {
        age_t founded_low, founded_high;
        probability_t abandon_chance;
        age_t abandoned_low, abandoned_high;
      };
      constexpr auto chance = probability[one];
      History history {};
      switch (place.kind) {
      case RoadPlace::Kind::Trailhead:
        history = {
          25.0f * years, 60.0f * years, 0.0f * chance,
          0.0f * years,  0.0f * years,
        };
        break;
      case RoadPlace::Kind::Landing:
        history = {
          250.0f * years, 600.0f * years, 0.25f * chance,
          15.0f * years,  150.0f * years,
        };
        break;
      case RoadPlace::Kind::LakeOutlet:
        history = {
          150.0f * years, 500.0f * years, 0.4f * chance,
          10.0f * years,  120.0f * years,
        };
        break;
      case RoadPlace::Kind::Sanctuary:
        history = {
          1500.0f * years, 3500.0f * years, 0.6f * chance,
          150.0f * years,  1500.0f * years,
        };
        break;
      }
      const auto between = [&] (age_t low, age_t high, std::uint32_t salt) {
        return whole_years (low +
                            age_t ((high - low) * roll (seed, node, salt)));
      };
      place.founded = between (history.founded_low, history.founded_high, 1);
      place.abandoned =
        // The roll, drawn against the chance the place was given up.
        quantity_cast<probability> (quantity_cast<dimensionless> (
          roll (seed, node, 2))) < history.abandon_chance
          ? std::min (
              between (history.abandoned_low, history.abandoned_high, 3),
              whole_years (0.9f * place.founded))
          : 0.0f * years;
    }

    // The polyline again at about `step` between points, its ends kept.
    std::vector<plan_position_t>
    resample (const std::vector<plan_position_t>& line, meters_t step) {
      meters_t length = 0.0f * u::m;
      for (std::size_t i = 1; i < line.size (); ++i)
        length += hypot (line[i] - line[i - 1]);
      const int count = std::max (
        1, static_cast<int> (std::ceil (static_cast<float> (length / step))));
      const meters_t spacing = length / static_cast<float> (count);
      std::vector<plan_position_t> result { line.front () };
      std::size_t segment = 1;
      meters_t segment_start = 0.0f * u::m;
      for (int k = 1; k < count; ++k) {
        const meters_t at = spacing * static_cast<float> (k);
        meters_t segment_length = 0.0f * u::m;
        while (segment < line.size ()) {
          segment_length = hypot (line[segment] - line[segment - 1]);
          if (segment_start + segment_length >= at)
            break;
          segment_start += segment_length;
          ++segment;
        }
        if (segment >= line.size ())
          break;
        const proportion_t t =
          segment_length > 0.0f * u::m
            ? quantity_cast<proportion> ((at - segment_start) / segment_length)
            : 0.0f * proportion[one];
        const plan_position_t a = line[segment - 1];
        const plan_position_t b = line[segment];
        result.push_back (a + plan_displacement_t ((b - a) * t));
      }
      result.push_back (line.back ());
      return result;
    }

    // A periodic point along a closed loop whose last point is its first
    // shifted by `wrap`.
    plan_position_t loop_point (std::span<const plan_position_t> line,
                                plan_displacement_t wrap,
                                int k) {
      const int span = static_cast<int> (line.size ()) - 1;
      int q = 0;
      int r = k;
      while (r < 0) {
        r += span;
        --q;
      }
      while (r >= span) {
        r -= span;
        ++q;
      }
      return line[static_cast<std::size_t> (r)] + wrap * static_cast<float> (q);
    }

    // Eases the lattice's turns into curves: each point moves to the mean
    // of its neighbours within `radius`, the window narrowing toward the
    // ends, which stay put; a closed loop wraps across its seam instead.
    template <typename Passable>
    void ease (std::vector<plan_position_t>& line,
               int radius,
               int passes,
               const Passable& passable,
               bool loop = false) {
      const int n = static_cast<int> (line.size ());
      if (n < 3)
        return;
      const int span = n - 1;
      const plan_displacement_t wrap = line.back () - line.front ();
      for (int pass = 0; pass < passes; ++pass) {
        std::vector<plan_position_t> eased = line;
        if (loop) {
          const int r = std::min (radius, span / 2);
          for (int i = 0; i < span; ++i) {
            plan_displacement_t sum = plan_displacement (Vec2 (0.0f, 0.0f));
            for (int j = i - r; j <= i + r; ++j)
              sum +=
                loop_point (line, wrap, j) - line[static_cast<std::size_t> (i)];
            const plan_position_t point = line[static_cast<std::size_t> (i)] +
                                          sum / static_cast<float> (2 * r + 1);
            // A curve may not cut a corner into water or mire.
            if (passable (point))
              eased[static_cast<std::size_t> (i)] = point;
          }
          eased[static_cast<std::size_t> (span)] = eased[0] + wrap;
        } else {
          for (int i = 1; i + 1 < n; ++i) {
            const int r = std::min ({ radius, i, n - 1 - i });
            plan_displacement_t sum = plan_displacement (Vec2 (0.0f, 0.0f));
            for (int j = i - r; j <= i + r; ++j)
              sum += line[static_cast<std::size_t> (j)] -
                     line[static_cast<std::size_t> (i)];
            const plan_position_t point = line[static_cast<std::size_t> (i)] +
                                          sum / static_cast<float> (2 * r + 1);
            // A curve may not cut a corner into water or mire.
            if (passable (point))
              eased[static_cast<std::size_t> (i)] = point;
          }
        }
        line = std::move (eased);
      }
    }

    // The nearest point to `at` on an earlier road, across the seam, and
    // how far it lies.
    std::pair<plan_position_t, meters_t>
    nearest_on (const Road& road, plan_position_t at, plan_extent_t period) {
      plan_position_t best = at;
      meters_t best_distance = unreachable;
      for (std::size_t i = 1; i < road.points.size (); ++i) {
        const plan_displacement_t a =
          minimum_image (road.points[i - 1] - at, period);
        const plan_displacement_t d = road.points[i] - road.points[i - 1];
        const square_meters_t length2 =
          x_of (d) * x_of (d) + z_of (d) * z_of (d);
        const proportion_t t =
          length2 > 0.0f * u::m * u::m
            ? std::clamp (
                quantity_cast<proportion> (
                  -(x_of (a) * x_of (d) + z_of (a) * z_of (d)) / length2),
                0.0f * proportion[one],
                1.0f * proportion[one])
            : 0.0f * proportion[one];
        const plan_displacement_t p = a + plan_displacement_t (d * t);
        const meters_t distance = hypot (p);
        if (distance < best_distance) {
          best_distance = distance;
          best = at + p;
        }
      }
      return { best, best_distance };
    }

    // Moves a line's end onto `target`, carrying the first stretch of the
    // line with it and less the further from the end.
    void shift_end (std::vector<plan_position_t>& line,
                    bool back,
                    plan_position_t target) {
      const plan_position_t end = back ? line.back () : line.front ();
      const plan_displacement_t shift = target - end;
      // A long way to move is eased over a longer stretch.
      const meters_t reach = std::max (40.0f * u::m, 2.0f * hypot (shift));
      meters_t along = 0.0f * u::m;
      const std::size_t n = line.size ();
      for (std::size_t k = 0; k < n; ++k) {
        plan_position_t& point = line[back ? n - 1 - k : k];
        if (k > 0) {
          const plan_position_t& previous = line[back ? n - k : k - 1];
          along += hypot (point - previous);
        }
        if (along >= reach)
          break;
        const auto t = 1.0f - along / reach;
        const proportion_t weight = t * t * (3.0f - 2.0f * t);
        point += plan_displacement_t (shift * weight);
      }
    }

    // How far apart follow_contours takes its stations along the line.
    constexpr meters_t contour_station = 8.0f * u::m;

    // Precomputed corridor geometry and ground samples shared across the
    // contour-following passes of one road.
    struct ContourCorridor {
      static constexpr int half = 40;
      static constexpr int offsets = 2 * half + 1;
      int n = 0;
      int span = 0;
      plan_displacement_t wrap = plan_displacement (Vec2 (0.0f, 0.0f));
      std::vector<plan_position_t> pos;
      std::vector<SurfaceElevation> elevation;
      std::vector<std::uint32_t> node;
      std::vector<std::uint8_t> flags;
    };

    ContourCorridor build_corridor (const Lattice& lattice,
                                    const FineGround& ground,
                                    const std::vector<plan_position_t>& spine,
                                    bool loop) {
      constexpr meters_t station = contour_station;
      constexpr meters_t across = 1.5f * u::m;
      constexpr int half = ContourCorridor::half;
      constexpr int offsets = ContourCorridor::offsets;
      ContourCorridor corridor;
      corridor.n = static_cast<int> (spine.size ());
      if (corridor.n < 4)
        return corridor;
      const int n = corridor.n;
      const int span = n - 1;
      corridor.span = span;
      corridor.wrap = spine.back () - spine.front ();

      // The way across at each station, from the line's direction over
      // some forty metres, and how sharply it turns, so that no offset
      // lies beyond the centre of the bend where the stations' offsets
      // would fold over one another.
      std::vector<plan_direction_t> normal (n);
      if (loop) {
        const int reach = std::min (5, std::max (1, span / 2));
        for (int i = 0; i < span; ++i) {
          const plan_displacement_t d =
            loop_point (spine, corridor.wrap, i + reach) -
            loop_point (spine, corridor.wrap, i - reach);
          const meters_t length = std::max (hypot (d), 1e-3f * u::m);
          normal[i] =
            plan_unit_direction (Vec2 (static_cast<float> (-z_of (d) / length),
                                       static_cast<float> (x_of (d) / length)));
        }
        normal[span] = normal[0];
      } else {
        for (int i = 0; i < n; ++i) {
          const plan_displacement_t d =
            spine[std::min (n - 1, i + 5)] - spine[std::max (0, i - 5)];
          const meters_t length = std::max (hypot (d), 1e-3f * u::m);
          normal[i] =
            plan_unit_direction (Vec2 (static_cast<float> (-z_of (d) / length),
                                       static_cast<float> (x_of (d) / length)));
        }
      }
      std::vector<int> lowest (n, -half);
      std::vector<int> highest (n, half);
      const auto limit_bend = [&] (int i, int prev, int next) {
        const per_metre_t curvature =
          turning (plan_value (normal[prev]), plan_value (normal[next])) /
          (2.0f * station);
        if (abs (curvature) > 1e-4f / u::m) {
          const int limit = static_cast<int> (
            static_cast<float> (0.5f / (abs (curvature) * across)));
          // The bend's centre lies to the side the normal turns away from.
          if (curvature > 0.0f / u::m)
            highest[i] = std::min (half, limit);
          else
            lowest[i] = std::max (-half, -limit);
        }
      };
      if (loop) {
        for (int i = 0; i < span; ++i)
          limit_bend (i, (i + span - 1) % span, (i + 1) % span);
        lowest[span] = lowest[0];
        highest[span] = highest[0];
      } else {
        for (int i = 1; i + 1 < n; ++i)
          limit_bend (i, i - 1, i + 1);
      }
      const std::size_t total = static_cast<std::size_t> (n) * offsets;
      corridor.pos.resize (total);
      corridor.elevation.resize (total);
      corridor.node.resize (total);
      corridor.flags.resize (total);
      parallel_chunks (
        static_cast<std::size_t> (n),
        32,
        [&] (std::size_t begin, std::size_t end) {
          for (std::size_t ui = begin; ui < end; ++ui) {
            const int i = static_cast<int> (ui);
            const plan_displacement_t step = along (normal[i], across);
            for (int j = -half; j <= half; ++j) {
              const plan_position_t p =
                spine[i] + step * static_cast<float> (j);
              const std::size_t k =
                ui * offsets + static_cast<std::size_t> (j + half);
              corridor.pos[k] = p;
              corridor.elevation[k] = ground.at (p);
              const std::size_t node = node_at (lattice, p);
              corridor.node[k] = static_cast<std::uint32_t> (node);
              const meters_t depth = ground.depth (p);
              const bool blocked = j < lowest[i] || j > highest[i] ||
                                   depth > 0.5f * u::m ||
                                   lattice.mire[node] > impassable_mire;
              corridor.flags[k] = static_cast<std::uint8_t> (
                (blocked ? 0u : 1u) | (depth > 1e-3f * u::m ? 2u : 0u));
            }
          }
        });
      return corridor;
    }

    // Lays a cart road's line again over the ground at full resolution,
    // within a corridor either side of the line the lattice found: the
    // way along it that climbs least, so that it winds into a gully to
    // cross it where it is shallow and round a spur rather than through
    // it, as a road holding its grade along a hillside does. The line is
    // taken in stations along the old one, each with offsets across it; a
    // step goes from one station to the next, turning by at most one
    // offset's slope at a time, and the ends stay where they were.
    // `target`, if given, is the height the road can hold at each station,
    // and the line is drawn toward ground at that height.
    std::vector<plan_position_t>
    follow_contours (const Lattice& lattice,
                     const ContourCorridor& corridor,
                     const std::vector<plan_position_t>& spine,
                     std::span<const SurfaceElevation> target,
                     bool loop,
                     std::vector<scale_factor_t>& place,
                     std::vector<meters_t>& cost,
                     std::vector<std::int8_t>& came) {
      constexpr int half = ContourCorridor::half;
      constexpr int lean = 5;
      // The tightest bend a cart takes.
      constexpr meters_t radius = 15.0f * u::m;
      // A turn costs as a little more road.
      constexpr auto turn_cost = 10.0f * u::m / (u::rad * u::rad);
      constexpr int states = 2 * lean + 1;
      constexpr int offsets = ContourCorridor::offsets;
      const int n = corridor.n;
      if (n < 4)
        return spine;
      const int span = corridor.span;
      const plan_displacement_t wrap = corridor.wrap;
      const auto position = [&] (int i, int j) {
        return corridor.pos[static_cast<std::size_t> (i) * offsets +
                            static_cast<std::size_t> (j + half)];
      };
      // What standing at an offset costs per metre, or impassable.
      constexpr scale_factor_t impassable = infinite * scale_factor[one];
      const std::size_t total = static_cast<std::size_t> (n) * offsets;
      place.resize (total);
      for (int i = 0; i < n; ++i)
        for (int j = -half; j <= half; ++j) {
          const std::size_t k = static_cast<std::size_t> (i) * offsets +
                                static_cast<std::size_t> (j + half);
          const std::uint8_t fl = corridor.flags[k];
          if ((fl & 1u) == 0u) {
            place[k] = impassable;
            continue;
          }
          const std::size_t node = corridor.node[k];
          // Ground standing off the height the road can hold there asks
          // for a cutting or a bank: by each two metres, squared.
          const auto off =
            target.empty ()
              ? 0.0f * one
              : rise (target[i], corridor.elevation[k]) / (2.0f * u::m);
          place[k] = quantity_cast<scale_factor> (
            ((fl & 2u) != 0u ? 200.0f : 0.0f) + off * off +
            14.0f *
              quantity_cast<mp_units::dimensionless> (lattice.river[node]) +
            1.5f *
              quantity_cast<mp_units::dimensionless> (lattice.forest[node]) +
            6.0f * quantity_cast<mp_units::dimensionless> (lattice.mire[node]) +
            1.0f *
              quantity_cast<mp_units::dimensionless> (lattice.wetness[node]));
        }

      // Over the stations: the cheapest way to each offset arriving with
      // each lean, the offsets it moved across in its last step.
      const std::size_t width = static_cast<std::size_t> (offsets) * states;
      cost.assign (static_cast<std::size_t> (n) * width, unreachable);
      came.assign (cost.size (), std::int8_t { 0 });
      if (loop)
        for (int d = -lean; d <= lean; ++d)
          cost[static_cast<std::size_t> (half) * states + (d + lean)] =
            0.0f * u::m;
      else
        cost[static_cast<std::size_t> (half) * states + lean] = 0.0f * u::m;
      for (int i = 0; i + 1 < n; ++i) {
        const std::size_t row_cur = static_cast<std::size_t> (i) * width;
        const std::size_t row_nxt = static_cast<std::size_t> (i + 1) * width;
        const std::size_t off_cur = static_cast<std::size_t> (i) * offsets;
        const std::size_t off_nxt = static_cast<std::size_t> (i + 1) * offsets;
        for (int j = -half; j <= half; ++j) {
          const std::size_t j_idx = static_cast<std::size_t> (j + half);
          const meters_t* here_row = cost.data () + row_cur + j_idx * states;
          bool any_here = false;
          for (int d = 0; d < states; ++d)
            if (here_row[d] < unreachable) {
              any_here = true;
              break;
            }
          if (!any_here)
            continue;
          const plan_position_t a = corridor.pos[off_cur + j_idx];
          const SurfaceElevation ha = corridor.elevation[off_cur + j_idx];
          for (int e = -lean; e <= lean; ++e) {
            const int to = j + e;
            if (to < -half || to > half)
              continue;
            const std::size_t k =
              off_nxt + static_cast<std::size_t> (to + half);
            if (!(place[k] < impassable))
              continue;
            const int d_lo = std::max (-lean, e - 2);
            const int d_hi = std::min (lean, e + 2);
            bool any_d = false;
            for (int d = d_lo; d <= d_hi; ++d)
              if (here_row[d + lean] < unreachable) {
                any_d = true;
                break;
              }
            if (!any_d)
              continue;
            const plan_position_t b = corridor.pos[k];
            const plan_displacement_t ba = b - a;
            const meters_t run = std::max (hypot (ba), 0.5f * u::m);
            const radians_t max_turn = run / radius * u::rad;
            const grade_t pitch =
              grade_of (rise (ha, corridor.elevation[k]), run);
            const auto steep = pitch / (0.06f * grade[one]);
            // A turn costs as a little more road, and the ground's
            // grade as the planner's carts find it.
            const meters_t base_step =
              run * (1.0f + steep * steep +
                     quantity_cast<mp_units::dimensionless> (place[k]));
            const std::size_t dst =
              row_nxt + static_cast<std::size_t> (to + half) * states +
              static_cast<std::size_t> (e + lean);
            meters_t& there = cost[dst];
            int best_d = std::numeric_limits<int>::max ();
            const std::array<int, 5> order { e, e - 1, e + 1, e - 2, e + 2 };
            const Vec2& ba_v = plan_value (ba);
            for (const int d : order) {
              if (d < d_lo || d > d_hi)
                continue;
              const meters_t here = here_row[d + lean];
              if (!(here < unreachable))
                continue;
              const meters_t lower = here + base_step;
              if (lower > there || (lower == there && d >= best_d))
                continue;
              radians_t turn = 0.0f * u::rad;
              if (i > 0) {
                const plan_position_t before = position (i - 1, j - d);
                const Vec2& prev_v = plan_value (a - before);
                if (max_turn < 1.5f * u::rad &&
                    prev_v.x () * ba_v.x () + prev_v.z () * ba_v.z () <= 0.0f)
                  continue;
                turn = std::fabs (turning (prev_v, ba_v)) * u::rad;
                if (turn > max_turn)
                  continue;
              }
              const meters_t step = base_step + quantity_cast<isq::length> (
                                                  turn_cost * turn * turn);
              const meters_t cand = here + step;
              if (cand < there || (cand == there && d < best_d)) {
                there = cand;
                best_d = d;
                came[dst] = static_cast<std::int8_t> (d);
              }
            }
          }
        }
      }
      // Back from the last station's centre, by the cheapest lean.
      int d = 0;
      meters_t best = unreachable;
      for (int e = -lean; e <= lean; ++e) {
        const meters_t c =
          cost[static_cast<std::size_t> (n - 1) * width +
               static_cast<std::size_t> (half) * states + (e + lean)];
        if (c < best) {
          best = c;
          d = e;
        }
      }
      if (!(best < unreachable))
        return spine;
      std::vector<plan_position_t> result (n);
      int j = 0;
      const int mid = span / 2;
      int mid_j = 0, mid_d = 0;
      for (int i = n - 1; i >= 0; --i) {
        result[i] = position (i, j);
        if (i == mid) {
          mid_j = j;
          mid_d = d;
        }
        if (i == 0)
          break;
        const int previous =
          came[static_cast<std::size_t> (i) * width +
               static_cast<std::size_t> (j + half) * states + (d + lean)];
        j -= d;
        d = previous;
      }
      if (!loop)
        return result;
      // Second pass around the loop starting and ending at the interior
      // midpoint's offset and incoming lean, so station 0 lies in the middle
      // of the pass and the seam at `mid` closes with exact lean and turning
      // continuity.
      const int pin_step = span - mid;
      const auto station_of = [&] (int s) { return (mid + s) % span; };
      const auto pos_at = [&] (int s, int off) {
        const int idx = mid + s;
        const int st = idx % span;
        const int lap = idx / span;
        return position (st, off) + wrap * static_cast<float> (lap);
      };
      std::ranges::fill (cost, unreachable);
      std::ranges::fill (came, std::int8_t { 0 });
      cost[static_cast<std::size_t> (mid_j + half) * states + (mid_d + lean)] =
        0.0f * u::m;
      for (int s = 0; s < span; ++s) {
        const int st_a = station_of (s);
        const int st_b = station_of (s + 1);
        const std::size_t row_cur = static_cast<std::size_t> (s) * width;
        const std::size_t row_nxt = static_cast<std::size_t> (s + 1) * width;
        const std::size_t off_a = static_cast<std::size_t> (st_a) * offsets;
        const std::size_t off_b = static_cast<std::size_t> (st_b) * offsets;
        for (int off = -half; off <= half; ++off) {
          const std::size_t j_idx = static_cast<std::size_t> (off + half);
          const meters_t* here_row = cost.data () + row_cur + j_idx * states;
          bool any_here = false;
          for (int cur = 0; cur < states; ++cur)
            if (here_row[cur] < unreachable) {
              any_here = true;
              break;
            }
          if (!any_here)
            continue;
          const plan_position_t a = pos_at (s, off);
          const SurfaceElevation ha = corridor.elevation[off_a + j_idx];
          for (int e = -lean; e <= lean; ++e) {
            const int to = off + e;
            if (to < -half || to > half)
              continue;
            // Keep the loop passing through its landing station.
            if (s + 1 == pin_step && to != 0)
              continue;
            const std::size_t k = off_b + static_cast<std::size_t> (to + half);
            if (!(place[k] < impassable))
              continue;
            const int c_lo = std::max (-lean, e - 2);
            const int c_hi = std::min (lean, e + 2);
            bool any_c = false;
            for (int cur = c_lo; cur <= c_hi; ++cur)
              if (here_row[cur + lean] < unreachable) {
                any_c = true;
                break;
              }
            if (!any_c)
              continue;
            const plan_position_t b = pos_at (s + 1, to);
            const plan_displacement_t ba = b - a;
            const meters_t run = std::max (hypot (ba), 0.5f * u::m);
            const radians_t max_turn = run / radius * u::rad;
            const grade_t pitch =
              grade_of (rise (ha, corridor.elevation[k]), run);
            const auto steep = pitch / (0.06f * grade[one]);
            const meters_t base_step =
              run * (1.0f + steep * steep +
                     quantity_cast<mp_units::dimensionless> (place[k]));
            const std::size_t dst =
              row_nxt + static_cast<std::size_t> (to + half) * states +
              static_cast<std::size_t> (e + lean);
            meters_t& there = cost[dst];
            int best_cur = std::numeric_limits<int>::max ();
            const std::array<int, 5> order { e, e - 1, e + 1, e - 2, e + 2 };
            const Vec2& ba_v = plan_value (ba);
            for (const int cur : order) {
              if (cur < c_lo || cur > c_hi)
                continue;
              const meters_t here = here_row[cur + lean];
              if (!(here < unreachable))
                continue;
              const meters_t lower = here + base_step;
              if (lower > there || (lower == there && cur >= best_cur))
                continue;
              const plan_position_t before =
                s > 0 ? pos_at (s - 1, off - cur)
                      : position (mid - 1, mid_j - mid_d);
              const Vec2& prev_v = plan_value (a - before);
              if (max_turn < 1.5f * u::rad &&
                  prev_v.x () * ba_v.x () + prev_v.z () * ba_v.z () <= 0.0f)
                continue;
              const radians_t turn =
                std::fabs (turning (prev_v, ba_v)) * u::rad;
              if (turn > max_turn)
                continue;
              const meters_t step = base_step + quantity_cast<isq::length> (
                                                  turn_cost * turn * turn);
              const meters_t cand = here + step;
              if (cand < there || (cand == there && cur < best_cur)) {
                there = cand;
                best_cur = cur;
                came[dst] = static_cast<std::int8_t> (cur);
              }
            }
          }
        }
      }
      const meters_t closed_best =
        cost[static_cast<std::size_t> (span) * width +
             static_cast<std::size_t> (mid_j + half) * states + (mid_d + lean)];
      if (!(closed_best < unreachable))
        return result;
      int cj = mid_j, cd = mid_d;
      for (int s = span; s >= 1; --s) {
        const int st = station_of (s);
        result[static_cast<std::size_t> (st)] = position (st, cj);
        const int previous =
          came[static_cast<std::size_t> (s) * width +
               static_cast<std::size_t> (cj + half) * states + (cd + lean)];
        cj -= cd;
        cd = previous;
      }
      result[static_cast<std::size_t> (span)] = result[0] + wrap;
      return result;
    }

    // The planned lines as built: eased into curves at four metres between
    // points, each end that leaves an earlier way moved onto it, and each
    // cart road's laid over the ground at full resolution.
    void finish_lines (const Lattice& lattice,
                       const FineGround& ground,
                       const std::vector<RoadPlace>& places,
                       std::vector<Road>& roads) {
      const plan_extent_t period = lattice.period ();
      constexpr meters_t spacing = 4.0f * u::m;
      for (std::size_t r = 0; r < roads.size (); ++r) {
        const bool built = roads[r].kind == Road::Kind::Road;
        const bool loop = roads[r].loop;
        std::vector<plan_position_t> line = resample (roads[r].points, spacing);
        ease (
          line,
          5,
          3,
          [&] (plan_position_t point) {
            const std::size_t node = node_at (lattice, point);
            return built ? lattice.water[node] == Lattice::Dry &&
                             lattice.mire[node] <= impassable_mire
                         : lattice.water[node] == Lattice::Dry;
          },
          loop);
        // Each end that leaves an earlier way is moved onto it before the
        // line is laid along the contours, which keeps its ends.
        if (!loop)
          for (const bool back : { false, true }) {
            const plan_position_t end = back ? line.back () : line.front ();
            // An end at a place stays there.
            if (std::ranges::any_of (places, [&] (const RoadPlace& place) {
                  return hypot (minimum_image (place.at - end, period)) <
                         15.0f * u::m;
                }))
              continue;
            plan_position_t best = end;
            // An earlier road may since have been laid up to its corridor's
            // width from the line this one was planned off.
            meters_t best_distance = 70.0f * u::m;
            for (std::size_t earlier = 0; earlier < r; ++earlier) {
              const auto [point, distance] =
                nearest_on (roads[earlier], end, period);
              if (distance < best_distance) {
                best_distance = distance;
                best = point;
              }
            }
            shift_end (line, back, best);
          }
        if (built) {
          // Laid again three times, each toward the profile the last line
          // could hold at a cart road's grade.
          const std::vector<plan_position_t> spine =
            resample (line, contour_station);
          const ContourCorridor corridor =
            build_corridor (lattice, ground, spine, loop);
          std::vector<scale_factor_t> place;
          std::vector<meters_t> cost;
          std::vector<std::int8_t> came;
          std::vector<SurfaceElevation> target;
          std::vector<plan_position_t> laid;
          for (int round = 0; round < 3; ++round) {
            laid = follow_contours (
              lattice, corridor, spine, target, loop, place, cost, came);
            const std::size_t n = laid.size ();
            std::vector<SurfaceElevation> lower (n);
            for (std::size_t i = 0; i < n; ++i)
              lower[i] = ground.at (laid[i]);
            std::vector<SurfaceElevation> upper = lower;
            const auto sync_loop = [&] {
              if (!loop || n < 2)
                return;
              lower[0] = lower[n - 1] = std::max (lower[0], lower[n - 1]);
              upper[0] = upper[n - 1] = std::min (upper[0], upper[n - 1]);
            };
            const int passes = loop ? 2 : 1;
            for (int p = 0; p < passes; ++p) {
              sync_loop ();
              for (std::size_t i = 1; i < n; ++i) {
                const meters_t climb = 0.1f * hypot (laid[i] - laid[i - 1]);
                lower[i] = std::max (lower[i], lower[i - 1] - climb);
                upper[i] = std::min (upper[i], upper[i - 1] + climb);
              }
            }
            for (int p = 0; p < passes; ++p) {
              sync_loop ();
              for (std::size_t i = n - 1; i-- > 0;) {
                const meters_t climb = 0.1f * hypot (laid[i + 1] - laid[i]);
                lower[i] = std::max (lower[i], lower[i + 1] - climb);
                upper[i] = std::min (upper[i], upper[i + 1] + climb);
              }
            }
            sync_loop ();
            target.resize (n);
            for (std::size_t i = 0; i < n; ++i)
              target[i] = midway (lower[i], upper[i]);
          }
          line = resample (laid, spacing);
          ease (
            line,
            3,
            2,
            [&] (plan_position_t point) {
              const std::size_t node = node_at (lattice, point);
              return ground.depth (point) <= 1e-3f * u::m &&
                     lattice.mire[node] <= impassable_mire;
            },
            loop);
          // Easing draws the points together round the bends; the profile
          // is eased by them in turn, which keeps its grade only where they
          // stand evenly.
          line = resample (line, spacing);
        }
        roads[r].points = std::move (line);
      }
    }
  }

  RoadNetwork plan_roads (const TerrainDomain& domain,
                          std::span<const SurfaceElevation> elevations,
                          const FloodField& flood,
                          const DrainageGraph& drainage,
                          const RoadGround& ground,
                          square_meters_t river_area,
                          CellIndex home_base,
                          SurfaceElevation sea_level,
                          std::uint32_t seed) {
    MOPPE_PROFILE_ZONE ("plan_roads");
    const bool log_timings =
      moppe::environment ("MOPPE_ROAD_TIMINGS") != nullptr;
    using Clock = std::chrono::steady_clock;
    auto stage_start = Clock::now ();
    const auto log_stage = [&] (const char* name, std::size_t extra = 0) {
      if (!log_timings)
        return;
      const auto now = Clock::now ();
      const double s =
        std::chrono::duration<double> (now - stage_start).count ();
      stage_start = now;
      std::cerr << "moppe: plan_roads[" << name << "]: " << s << "s";
      if (extra > 0)
        std::cerr << " (n=" << extra << ")";
      std::cerr << std::endl;
    };
    Lattice lattice = read_lattice (
      domain, elevations, flood, drainage, ground, river_area, sea_level);
    log_stage ("read_lattice", lattice.size ());
    Planner planner {
      lattice, std::vector<std::uint8_t> (lattice.size (), None), {}, {}
    };
    const Mover cart { lattice, Mover::Kind::Cart, 0.3f * proportion[one] };
    // Earthwork is only read when pricing cart steps; drop it before building
    // the walker and running searches so peak RAM stays tight on large worlds.
    lattice.earthwork.clear ();
    lattice.earthwork.shrink_to_fit ();
    const Mover walker { lattice, Mover::Kind::Walker, 0.5f * proportion[one] };
    log_stage ("movers");

    // The trailhead roots the network.
    std::size_t trailhead =
      lattice.node (lattice.width / 2, lattice.height / 2);
    if (home_base != no_cell) {
      const std::size_t width = domain.width ();
      trailhead =
        lattice.node (static_cast<int> (home_base.value % width) *
                        lattice.width / static_cast<int> (width),
                      static_cast<int> (home_base.value / width) *
                        lattice.height / static_cast<int> (domain.height ()));
    }
    planner.ways[trailhead] = Built;
    planner.network.places.push_back (
      planner.place (RoadPlace::Kind::Trailhead, trailhead));

    // The landing: the gentle shore the road reaches the sea at most
    // cheaply.
    {
      std::size_t best = lattice.size ();
      const Search found = search_until (
        lattice,
        &planner.ways,
        planner.built (),
        cart,
        [&] (meters_t, std::uint32_t node) {
          if (!lattice.dry (node) ||
              lattice.steepness[node] > 0.1f * terrain_slope[one])
            return false;
          const int x = lattice.x (node);
          const int y = lattice.y (node);
          for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
              if (lattice.water[lattice.step_node (x, y, dx, dy)] ==
                  Lattice::Sea) {
                best = node;
                return true;
              }
          return false;
        });
      // Inland country can carry a bus even without a gentle landing.
      // Try the same winding route from the trailhead in that case.
      const bool has_landing = best != lattice.size ();
      const auto terminus = has_landing ? best : trailhead;
      std::array<std::pair<std::vector<std::size_t>, meters_t>, 2> rounds;
      parallel_for (2, 1, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t axis = begin; axis < end; ++axis)
          rounds[axis] = search_round (
            lattice, planner.ways, terminus, cart, static_cast<int> (axis));
      });
      std::vector<std::size_t> round;
      meters_t cheapest = unreachable;
      for (std::size_t axis = 0; axis < 2; ++axis) {
        auto& [path, cost] = rounds[axis];
        if (!path.empty () && cost < cheapest) {
          cheapest = cost;
          round = std::move (path);
        }
      }
      if (!round.empty ()) {
        planner.lay_round (round);
        if (has_landing)
          planner.connect (trailhead,
                           search_until (lattice,
                                         &planner.ways,
                                         round,
                                         cart,
                                         [&] (meters_t, std::uint32_t node) {
                                           return node == trailhead;
                                         }));
      }
      if (has_landing && (!round.empty () || planner.connect (best, found)))
        planner.network.places.push_back (
          planner.place (RoadPlace::Kind::Landing, best));
    }
    log_stage ("landing+round");

    SearchScratch road_scratch (lattice.size ());
    const auto outlets = lake_outlets (lattice, river_area);
    log_stage ("find_outlets", outlets.size ());
    for (const std::size_t outlet : outlets) {
      const std::array<std::pair<std::size_t, meters_t>, 1> seed { {
        { outlet, 0.0f * u::m },
      } };
      const std::vector<std::size_t> path =
        search_back_to_built (road_scratch, lattice, planner.ways, seed, cart);
      if (!path.empty ()) {
        planner.lay (path, Road::Kind::Road);
        planner.network.places.push_back (
          planner.place (RoadPlace::Kind::LakeOutlet, outlet));
      }
    }
    log_stage ("connect_outlets", outlets.size ());

    // Each sanctuary is reached by a road to the foot of its climb and a
    // footpath up: the foot is where building road on stops paying for
    // itself against walking.
    std::vector<std::size_t> sanctuaries;
    std::vector<std::size_t> sanctuary_feet;
    SearchScratch foot_scratch (lattice.size ());
    std::vector<std::pair<std::size_t, meters_t>> foot_seeds;
    const auto sanctuary_sites = site_sanctuaries (lattice, sea_level);
    log_stage ("site_sanctuaries", sanctuary_sites.size ());
    for (const Sanctuary& site : sanctuary_sites) {
      meters_t built_bound = unreachable;
      search_into (foot_scratch,
                   lattice,
                   &planner.ways,
                   { site.node },
                   walker,
                   [&] (meters_t cost, std::uint32_t node) {
                     if (cost > built_bound)
                       return true;
                     if (planner.ways[node] == Built && cost < built_bound)
                       built_bound = cost;
                     return false;
                   });
      const Search& on_foot = foot_scratch.result;
      foot_seeds.clear ();
      foot_seeds.reserve (foot_scratch.touched.size ());
      for (const std::uint32_t node : foot_scratch.touched)
        if (on_foot.cost[node] < unreachable)
          foot_seeds.push_back ({ node, 3.0f * on_foot.cost[node] });
      const std::vector<std::size_t> road_path = search_back_to_built (
        road_scratch, lattice, planner.ways, foot_seeds, cart);
      if (road_path.empty ())
        continue;
      const std::size_t foot = road_path.front ();
      planner.lay (road_path, Road::Kind::Road);
      std::vector<std::size_t> climb = trace (on_foot, foot);
      if (climb.size () >= 2)
        planner.lay (climb, Road::Kind::Footpath);
      sanctuaries.push_back (planner.network.places.size ());
      sanctuary_feet.push_back (foot);
      planner.network.places.push_back (
        planner.place (RoadPlace::Kind::Sanctuary, site.node));
    }
    log_stage ("connect_sanctuaries", sanctuaries.size ());

    // A tree of roads makes long ways round between neighbours. Where the
    // network's way between two places near each other is more than twice
    // as long as a road straight between them would be, build that road,
    // a few times over, the worst first (Emilien et al. 2012's cycles).
    const scale_factor_t scale = world_scale (lattice);
    const scale_factor_t spacing_scale = spacing_factor (scale);
    const meters_t shortcut_pair_reach =
      std::min (12000.0f * u::m, meters_t (5000.0f * u::m * spacing_scale));
    const meters_t shortcut_direct_limit =
      std::min (11000.0f * u::m, meters_t (4500.0f * u::m * spacing_scale));
    std::vector<std::size_t> ends;
    ends.reserve (planner.network.places.size ());
    std::size_t sanctuary_cursor = 0;
    for (const RoadPlace& place : planner.network.places) {
      std::size_t node = node_at (lattice, place.at);
      if (place.kind == RoadPlace::Kind::Sanctuary &&
          sanctuary_cursor < sanctuary_feet.size ())
        node = sanctuary_feet[sanctuary_cursor++];
      ends.push_back (node);
    }
    struct DirectCandidate {
      std::size_t j = 0;
      meters_t direct = 0.0f * u::m;
      std::vector<std::size_t> path;
    };
    std::vector<std::vector<DirectCandidate>> direct_candidates (ends.size ());
    {
      const std::size_t workers =
        std::min (parallel_width (), std::max<std::size_t> (1, ends.size ()));
      std::atomic<std::size_t> next_end { 0 };
      parallel_for (workers, 1, [&] (std::size_t, std::size_t) {
        SearchScratch scratch (lattice.size ());
        std::vector<std::uint8_t> target_mask (lattice.size (), 0);
        for (;;) {
          const std::size_t i =
            next_end.fetch_add (1, std::memory_order_relaxed);
          if (i >= ends.size ())
            break;
          std::vector<std::size_t> near_js;
          std::size_t remaining = 0;
          for (std::size_t j = 0; j < ends.size (); ++j) {
            if (j == i || ends[j] == ends[i] ||
                torus_distance (lattice,
                                planner.network.places[i],
                                planner.network.places[j]) >
                  shortcut_pair_reach)
              continue;
            near_js.push_back (j);
            if (!target_mask[ends[j]]) {
              target_mask[ends[j]] = 1;
              ++remaining;
            }
          }
          if (remaining == 0)
            continue;
          search_into_disk (scratch,
                            lattice,
                            ends[i],
                            shortcut_direct_limit,
                            cart,
                            [&] (meters_t, std::uint32_t node) {
                              if (target_mask[node]) {
                                target_mask[node] = 0;
                                if (--remaining == 0)
                                  return true;
                              }
                              return false;
                            });
          for (const std::size_t j : near_js)
            target_mask[ends[j]] = 0;
          const Search& fresh = scratch.result;
          for (const std::size_t j : near_js) {
            if (!(fresh.cost[ends[j]] < unreachable))
              continue;
            std::vector<std::size_t> path = trace (fresh, ends[j]);
            const meters_t direct = path_length (lattice, path);
            if (direct < shortcut_direct_limit)
              direct_candidates[i].push_back ({ j, direct, std::move (path) });
          }
        }
      });
    }
    log_stage ("direct_candidates", ends.size ());
    const auto runs = step_runs (lattice);
    const int lattice_w = lattice.width;
    const int lattice_h = lattice.height;
    std::array<std::ptrdiff_t, steps.size ()> lattice_offsets;
    for (std::size_t k = 0; k < steps.size (); ++k)
      lattice_offsets[k] =
        static_cast<std::ptrdiff_t> (steps[k][1]) * lattice_w + steps[k][0];
    for (int round = 0; round < 3; ++round) {
      struct Shortcut {
        scale_factor_t ratio = 2.0f * scale_factor[one];
        std::vector<std::size_t> path;
      };
      std::vector<Shortcut> best (ends.size ());
      parallel_for (ends.size (), 1, [&] (std::size_t begin, std::size_t end) {
        std::vector<meters_t> along_cost (lattice.size (), unreachable);
        std::vector<std::uint8_t> target_mask (lattice.size (), 0);
        std::vector<std::uint32_t> touched;
        MinHeap open;
        for (std::size_t i = begin; i < end; ++i) {
          if (direct_candidates[i].empty ())
            continue;
          for (const std::uint32_t node : touched)
            along_cost[node] = unreachable;
          touched.clear ();
          open.data.clear ();
          std::size_t remaining = 0;
          for (const DirectCandidate& candidate : direct_candidates[i]) {
            const std::size_t target = ends[candidate.j];
            if (!target_mask[target]) {
              target_mask[target] = 1;
              ++remaining;
            }
          }
          along_cost[ends[i]] = 0.0f * u::m;
          touched.push_back (static_cast<std::uint32_t> (ends[i]));
          open.push ({ 0.0f * u::m, static_cast<std::uint32_t> (ends[i]) });
          while (!open.empty ()) {
            const auto [cost, node] = open.pop ();
            if (cost > along_cost[node])
              continue;
            if (target_mask[node]) {
              target_mask[node] = 0;
              if (--remaining == 0)
                break;
            }
            const int y = static_cast<int> (node) / lattice_w;
            const int x = static_cast<int> (node) - y * lattice_w;
            const bool interior =
              x >= 2 && x < lattice_w - 2 && y >= 2 && y < lattice_h - 2;
            for (std::size_t k = 0; k < steps.size (); ++k) {
              const std::size_t next =
                interior
                  ? static_cast<std::size_t> (
                      static_cast<std::ptrdiff_t> (node) + lattice_offsets[k])
                  : lattice.step_node (x, y, steps[k][0], steps[k][1]);
              if (planner.ways[next] != Built)
                continue;
              const meters_t reached =
                cost + (lattice_w > 4 && lattice_h > 4
                          ? runs[k]
                          : lattice.distance (node, next));
              if (reached < along_cost[next]) {
                if (!(along_cost[next] < unreachable))
                  touched.push_back (static_cast<std::uint32_t> (next));
                along_cost[next] = reached;
                open.push ({ reached, static_cast<std::uint32_t> (next) });
              }
            }
          }
          for (const DirectCandidate& candidate : direct_candidates[i]) {
            target_mask[ends[candidate.j]] = 0;
            const meters_t travelled = along_cost[ends[candidate.j]];
            const scale_factor_t ratio = quantity_cast<scale_factor> (
              travelled / std::max (candidate.direct, 1.0f * u::m));
            if (ratio > best[i].ratio)
              best[i] = { ratio, candidate.path };
          }
        }
      });
      const auto worst = std::max_element (
        best.begin (), best.end (), [] (const Shortcut& a, const Shortcut& b) {
          return a.ratio < b.ratio;
        });
      if (worst == best.end () || worst->path.empty ())
        break;
      planner.lay (worst->path, Road::Kind::Road);
    }
    log_stage ("cycle_closing");

    const meters_t sight_reach = meters_t (6000.0f * u::m * spacing_scale);
    for (std::size_t a = 0; a < sanctuaries.size (); ++a)
      for (std::size_t b = a + 1; b < sanctuaries.size (); ++b) {
        const RoadPlace& one = planner.network.places[sanctuaries[a]];
        const RoadPlace& two = planner.network.places[sanctuaries[b]];
        if (torus_distance (lattice, one, two) < sight_reach &&
            sees (lattice,
                  node_at (lattice, one.at),
                  4.0f * u::m,
                  node_at (lattice, two.at),
                  4.0f * u::m))
          planner.network.sightlines.push_back (
            { sanctuaries[a], sanctuaries[b] });
      }

    // Each place's history, and each way's from the journeys along it:
    // every pair of places, by the network's shortest way between them
    // (footpaths counted twice as long, being slower).
    for (RoadPlace& place : planner.network.places)
      roll_history (place, node_at (lattice, place.at), seed);
    // A journey goes along a way when it passes through a node only that
    // way holds. The search may step across from node to node of the
    // network by any of its steps, so no single edge of a way need lie on
    // a journey along it, but the nodes it holds alone do.
    constexpr std::uint32_t shared = std::numeric_limits<std::uint32_t>::max ();
    constexpr std::uint32_t unheld = shared - 1;
    std::vector<std::uint32_t> holder (lattice.size (), unheld);
    for (std::size_t road = 0; road < planner.road_nodes.size (); ++road)
      for (const std::size_t node : planner.road_nodes[road]) {
        std::uint32_t& held = holder[node];
        held = held == unheld || held == road
                 ? static_cast<std::uint32_t> (road)
                 : shared;
      }
    std::vector<bool> held_alone (planner.road_nodes.size (), false);
    for (const std::uint32_t held : holder)
      if (held < held_alone.size ())
        held_alone[held] = true;
    std::vector<RoadPlace>& places = planner.network.places;
    std::vector<Road>& roads = planner.network.roads;
    constexpr age_t never = infinite * years;
    std::vector<std::size_t> place_nodes (places.size ());
    for (std::size_t i = 0; i < places.size (); ++i)
      place_nodes[i] = node_at (lattice, places[i].at);
    std::vector<std::size_t> unheld_roads;
    for (std::size_t r = 0; r < roads.size (); ++r)
      if (!held_alone[r])
        unheld_roads.push_back (r);
    struct TrafficAccum {
      std::vector<std::uint32_t> traffic;
      std::vector<age_t> age;
      std::vector<bool> lived_on;
      std::vector<age_t> last_used;
    };
    const std::size_t traffic_workers =
      std::min (parallel_width (), std::max<std::size_t> (1, places.size ()));
    std::vector<TrafficAccum> accums (traffic_workers);
    for (TrafficAccum& acc : accums) {
      acc.traffic.assign (roads.size (), 0);
      acc.age.assign (roads.size (), 0.0f * years);
      acc.lived_on.assign (roads.size (), false);
      acc.last_used.assign (roads.size (), never);
    }
    std::atomic<std::size_t> next_place { 0 };
    parallel_for (traffic_workers, 1, [&] (std::size_t worker, std::size_t) {
      TrafficAccum& acc = accums[worker];
      Search along { std::vector<meters_t> (lattice.size (), unreachable),
                     std::vector<std::uint32_t> (lattice.size ()) };
      std::vector<std::uint8_t> target_mask (lattice.size (), 0);
      std::vector<std::uint32_t> touched;
      std::vector<bool> taken (roads.size (), false);
      MinHeap open;
      for (;;) {
        const std::size_t i =
          next_place.fetch_add (1, std::memory_order_relaxed);
        if (i + 1 >= places.size ())
          break;
        const std::size_t from = place_nodes[i];
        for (const std::uint32_t node : touched)
          along.cost[node] = unreachable;
        touched.clear ();
        open.data.clear ();
        std::size_t remaining = 0;
        for (std::size_t j = i + 1; j < places.size (); ++j) {
          const std::size_t to = place_nodes[j];
          if (!target_mask[to]) {
            target_mask[to] = 1;
            ++remaining;
          }
        }
        along.cost[from] = 0.0f * u::m;
        along.from[from] = static_cast<std::uint32_t> (from);
        touched.push_back (static_cast<std::uint32_t> (from));
        open.push ({ 0.0f * u::m, static_cast<std::uint32_t> (from) });
        while (!open.empty ()) {
          const auto [cost, node] = open.pop ();
          if (cost > along.cost[node])
            continue;
          if (target_mask[node]) {
            target_mask[node] = 0;
            if (--remaining == 0)
              break;
          }
          const int y = static_cast<int> (node) / lattice_w;
          const int x = static_cast<int> (node) - y * lattice_w;
          const bool interior =
            x >= 2 && x < lattice_w - 2 && y >= 2 && y < lattice_h - 2;
          for (std::size_t k = 0; k < steps.size (); ++k) {
            const std::size_t next =
              interior
                ? static_cast<std::size_t> (static_cast<std::ptrdiff_t> (node) +
                                            lattice_offsets[k])
                : lattice.step_node (x, y, steps[k][0], steps[k][1]);
            if (planner.ways[next] == None)
              continue;
            // A footpath is slower: its length counts twice.
            const meters_t reached =
              cost + (planner.ways[next] == Path ? 2.0f : 1.0f) *
                       (lattice_w > 4 && lattice_h > 4
                          ? runs[k]
                          : lattice.distance (node, next));
            if (reached < along.cost[next]) {
              if (!(along.cost[next] < unreachable))
                touched.push_back (static_cast<std::uint32_t> (next));
              along.cost[next] = reached;
              along.from[next] = node;
              open.push ({ reached, static_cast<std::uint32_t> (next) });
            }
          }
        }
        for (std::size_t j = i + 1; j < places.size (); ++j) {
          const std::size_t to = place_nodes[j];
          target_mask[to] = 0;
          if (!(along.cost[to] < unreachable))
            continue;
          const age_t since = std::min (places[i].founded, places[j].founded);
          const bool alive = places[i].abandoned == 0.0f * years &&
                             places[j].abandoned == 0.0f * years;
          const age_t ended =
            std::max (places[i].abandoned, places[j].abandoned);
          const std::vector<std::size_t> path = trace (along, to);
          std::ranges::fill (taken, false);
          for (const std::size_t node : path)
            if (holder[node] < roads.size ())
              taken[holder[node]] = true;
          // A short way between two others may hold no node alone; a
          // journey through all its nodes goes along it.
          for (const std::size_t r : unheld_roads)
            taken[r] = std::ranges::all_of (
              planner.road_nodes[r], [&] (std::size_t node) {
                return std::ranges::find (path, node) != path.end ();
              });
          for (std::size_t r = 0; r < roads.size (); ++r) {
            if (!taken[r])
              continue;
            ++acc.traffic[r];
            acc.age[r] = std::max (acc.age[r], since);
            acc.lived_on[r] = acc.lived_on[r] || alive;
            acc.last_used[r] = std::min (acc.last_used[r], ended);
          }
        }
      }
    });
    std::vector<bool> lived_on (roads.size (), false);
    std::vector<age_t> last_used (roads.size (), never);
    for (const TrafficAccum& acc : accums)
      for (std::size_t r = 0; r < roads.size (); ++r) {
        roads[r].traffic += acc.traffic[r];
        roads[r].age = std::max (roads[r].age, acc.age[r]);
        lived_on[r] = lived_on[r] || acc.lived_on[r];
        last_used[r] = std::min (last_used[r], acc.last_used[r]);
      }
    for (std::size_t road = 0; road < roads.size (); ++road)
      roads[road].abandoned = lived_on[road] || !(last_used[road] < never)
                                ? 0.0f * years
                                : last_used[road];
    // The bus timetable keeps its road in service from the terminus.
    auto landing =
      std::ranges::find (places, RoadPlace::Kind::Landing, &RoadPlace::kind);
    const auto& terminus =
      landing == places.end () ? places.front () : *landing;
    for (Road& road : roads)
      if (road.loop) {
        ++road.traffic;
        road.age = std::max (road.age, terminus.founded);
        road.abandoned = 0.0f * years;
      }
    const FineGround fine { elevations,
                            flood,
                            static_cast<int> (domain.width ()),
                            static_cast<int> (domain.height ()),
                            domain.spacing_x (),
                            domain.spacing_z () };
    log_stage ("traffic_history", places.size ());
    finish_lines (lattice, fine, planner.network.places, planner.network.roads);
    log_stage ("finish_lines", roads.size ());
    return std::move (planner.network);
  }
}
