#include <moppe/terrain/flood.hh>

#include <moppe/parallel.hh>
#include <moppe/profile.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <span>
#include <stdexcept>
#include <utility>

namespace moppe::terrain {
  namespace {
    std::array<std::int64_t, 8> interior_neighbor_offsets (std::size_t width) {
      const std::int64_t stride = static_cast<std::int64_t> (width);
      return { { -stride - 1,
                 -stride,
                 -stride + 1,
                 -1,
                 1,
                 stride - 1,
                 stride,
                 stride + 1 } };
    }

    std::array<std::uint32_t, 8> border_neighbors (std::size_t x,
                                                   std::size_t y,
                                                   std::size_t width,
                                                   std::size_t height) {
      const std::size_t x_prev = x > 0 ? x - 1 : width - 1;
      const std::size_t x_next = x + 1 < width ? x + 1 : 0;
      const std::size_t row_prev = (y > 0 ? y - 1 : height - 1) * width;
      const std::size_t row_curr = y * width;
      const std::size_t row_next = (y + 1 < height ? y + 1 : 0) * width;
      return { { static_cast<std::uint32_t> (row_prev + x_prev),
                 static_cast<std::uint32_t> (row_prev + x),
                 static_cast<std::uint32_t> (row_prev + x_next),
                 static_cast<std::uint32_t> (row_curr + x_prev),
                 static_cast<std::uint32_t> (row_curr + x_next),
                 static_cast<std::uint32_t> (row_next + x_prev),
                 static_cast<std::uint32_t> (row_next + x),
                 static_cast<std::uint32_t> (row_next + x_next) } };
    }

    struct Cell {
      SurfaceElevation level;
      std::uint32_t index;
    };

    // A radix heap over cells by level: a priority queue for keys that never
    // fall below the last one taken, which a priority-flood's are. Levels
    // map bijectively to unsigned keys in the same order; bucket b holds the
    // cells whose key first differs from the last taken in bit b - 1, so
    // taking the least is a bit-scan of 33 buckets and a redistribution of
    // one. Cells at the current level leave in the order they came, so the
    // flood is deterministic and the first reached is the first flooded.
    class LevelHeap {
    public:
      LevelHeap () {
        m_buckets[0].reserve (256);
      }

      bool empty () const {
        return m_size == 0;
      }

      void push (Cell cell) {
        const std::uint32_t key = level_key (cell.level);
        const std::size_t bucket = bucket_of (key);
        m_buckets[bucket].push_back ({ key, cell.index });
        m_nonempty |= (std::uint64_t { 1 } << bucket);
        ++m_size;
      }

      Cell pop () {
        if (m_head == m_buckets[0].size ()) {
          m_buckets[0].clear ();
          m_head = 0;
          m_nonempty &= ~std::uint64_t { 1 };
          const std::size_t bucket =
            static_cast<std::size_t> (std::countr_zero (m_nonempty >> 1)) + 1;
          std::vector<Entry>& spill = m_buckets[bucket];
          m_nonempty &= ~(std::uint64_t { 1 } << bucket);
          std::uint32_t minimum = spill[0].key;
          for (const Entry& entry : spill)
            if (entry.key < minimum)
              minimum = entry.key;
          m_last = minimum;
          for (const Entry& entry : spill) {
            const std::size_t dst = bucket_of (entry.key);
            m_buckets[dst].push_back (entry);
            m_nonempty |= (std::uint64_t { 1 } << dst);
          }
          spill.clear ();
        }
        --m_size;
        const Entry entry = m_buckets[0][m_head++];
        return { key_to_level (entry.key), entry.index };
      }

    private:
      struct Entry {
        std::uint32_t key;
        std::uint32_t index;
      };

      static std::uint32_t level_key (SurfaceElevation level) {
        const std::uint32_t bits =
          std::bit_cast<std::uint32_t> (surface_elevation_value (level));
        return bits & 0x80000000u ? ~bits : bits | 0x80000000u;
      }

      static SurfaceElevation key_to_level (std::uint32_t key) {
        const std::uint32_t bits = key & 0x80000000u ? key & 0x7fffffffu : ~key;
        return surface_elevation_point (std::bit_cast<float> (bits) * u::m);
      }

      std::size_t bucket_of (std::uint32_t key) const {
        return static_cast<std::size_t> (std::bit_width (key ^ m_last));
      }

      std::array<std::vector<Entry>, 33> m_buckets;
      std::uint64_t m_nonempty = 0;
      std::uint32_t m_last = 0;
      std::size_t m_size = 0;
      // The first cell of bucket 0 not yet taken.
      std::size_t m_head = 0;
    };
  }

  std::vector<std::uint32_t>
  ocean_component (const TerrainDomain& grid,
                   std::span<const SurfaceElevation> elevations,
                   SurfaceElevation sea_level) {
    const std::size_t width = grid.width ();
    const std::size_t height = grid.height ();
    const std::size_t count = width * height;
    const auto offsets = interior_neighbor_offsets (width);

    // A torus has no exterior boundary that identifies the ocean. Treat the
    // largest connected below-sea component as the global ocean; enclosed
    // low components must earn their own higher spill level. Scan order
    // breaks equal-size ties deterministically.
    spatial::LargeVector<std::uint8_t> submerged_seen (count, 0);
    std::vector<std::uint32_t> component;
    std::vector<std::uint32_t> global_ocean;
    {
      MOPPE_PROFILE_ZONE ("flood.find_ocean_components");
      for (std::uint32_t origin = 0; origin < count; ++origin) {
        if (submerged_seen[origin] || elevations[origin] > sea_level)
          continue;
        component.clear ();
        submerged_seen[origin] = 1;
        component.push_back (origin);
        for (std::size_t head = 0; head < component.size (); ++head) {
          const std::uint32_t cell = component[head];
          const std::size_t y = cell / width;
          const std::size_t x = cell - y * width;
          if (x > 0 && x + 1 < width && y > 0 && y + 1 < height) {
            const std::int64_t base = static_cast<std::int64_t> (cell);
            for (const std::int64_t delta : offsets) {
              const std::uint32_t next =
                static_cast<std::uint32_t> (base + delta);
              if (submerged_seen[next] || elevations[next] > sea_level)
                continue;
              submerged_seen[next] = 1;
              component.push_back (next);
            }
          } else {
            for (const std::uint32_t next :
                 border_neighbors (x, y, width, height)) {
              if (submerged_seen[next] || elevations[next] > sea_level)
                continue;
              submerged_seen[next] = 1;
              component.push_back (next);
            }
          }
        }
        if (component.size () > global_ocean.size ())
          std::swap (global_ocean, component);
      }
    }

    return global_ocean;
  }

  FloodField
  detail::analyze_standing_water (const TerrainDomain& grid,
                                  std::span<const SurfaceElevation> elevations,
                                  SurfaceElevation sea_level) {
    MOPPE_PROFILE_ZONE ("analyze_standing_water");
    if (!std::isfinite (surface_elevation_value (sea_level)))
      throw std::invalid_argument ("standing-water sea level must be finite");

    const std::size_t width = grid.width ();
    const std::size_t height = grid.height ();
    const std::size_t count = width * height;
    const auto offsets = interior_neighbor_offsets (width);

    spatial::LargeVector<SurfaceElevation> water (
      count,
      surface_elevation_point (std::numeric_limits<float>::infinity () * u::m));
    std::vector<CellIndex> receiver (count, CellIndex { 0 });
    spatial::LargeVector<std::uint8_t> visited (count, 0);
    LevelHeap frontier;

    const auto global_ocean = ocean_component (grid, elevations, sea_level);
    std::vector<std::uint8_t> ocean_cell (count, 0);
    if (!global_ocean.empty ()) {
      MOPPE_PROFILE_ZONE ("flood.seed_global_ocean");
      for (const std::uint32_t cell : global_ocean)
        ocean_cell[cell] = 1;
      spatial::LargeVector<std::uint32_t> sea_frontier;
      sea_frontier.reserve (global_ocean.size ());
      const std::uint32_t root = global_ocean.front ();
      water[root] = sea_level;
      receiver[root] = root;
      visited[root] = 1;
      sea_frontier.push_back (root);
      for (std::size_t head = 0; head < sea_frontier.size (); ++head) {
        const std::uint32_t cell = sea_frontier[head];
        frontier.push ({ sea_level, cell });
        const std::size_t y = cell / width;
        const std::size_t x = cell - y * width;
        if (x > 0 && x + 1 < width && y > 0 && y + 1 < height) {
          const std::int64_t base = static_cast<std::int64_t> (cell);
          for (const std::int64_t delta : offsets) {
            const std::uint32_t next =
              static_cast<std::uint32_t> (base + delta);
            if (!ocean_cell[next] || visited[next])
              continue;
            water[next] = sea_level;
            receiver[next] = cell;
            visited[next] = 1;
            sea_frontier.push_back (next);
          }
        } else {
          for (const std::uint32_t next :
               border_neighbors (x, y, width, height)) {
            if (!ocean_cell[next] || visited[next])
              continue;
            water[next] = sea_level;
            receiver[next] = cell;
            visited[next] = 1;
            sea_frontier.push_back (next);
          }
        }
      }
    }
    const bool has_ocean = !global_ocean.empty ();

    // An all-land torus has no geometric boundary. Root its minimax water
    // surface at the deterministic global minimum so the analysis remains
    // defined.
    if (!has_ocean) {
      MOPPE_PROFILE_ZONE ("flood.seed_endorheic_minimum");
      std::uint32_t minimum_cell = 0;
      SurfaceElevation minimum = elevations[0];
      for (std::uint32_t cell = 1; cell < count; ++cell) {
        const SurfaceElevation value = elevations[cell];
        if (value < minimum) {
          minimum = value;
          minimum_cell = cell;
        }
      }
      water[minimum_cell] = minimum;
      receiver[minimum_cell] = minimum_cell;
      visited[minimum_cell] = 1;
      frontier.push ({ minimum, minimum_cell });
    }

    {
      // Barnes, Lehman, and Mulla's improved priority-flood (2014): a cell
      // the water rises over -- a pit, a flat, the sea -- floods at its
      // neighbour's level, which is already the lowest in the frontier, so
      // it waits in a plain queue drained before the heap. The levels are
      // the classic algorithm's.
      MOPPE_PROFILE_ZONE ("flood.priority_flood");
      spatial::LargeVector<Cell> pit;
      std::size_t pit_head = 0;
      const auto visit_neighbor = [&] (Cell current, std::uint32_t next) {
        if (visited[next])
          return;
        visited[next] = 1;
        receiver[next] = current.index;
        const SurfaceElevation ground = elevations[next];
        if (ground <= current.level) {
          water[next] = current.level;
          pit.push_back ({ current.level, next });
        } else {
          water[next] = ground;
          frontier.push ({ ground, next });
        }
      };
      while (pit_head < pit.size () || !frontier.empty ()) {
        Cell current;
        if (pit_head < pit.size ()) {
          current = pit[pit_head++];
          if (pit_head == pit.size ()) {
            pit.clear ();
            pit_head = 0;
          }
        } else {
          current = frontier.pop ();
        }
        const std::size_t y = current.index / width;
        const std::size_t x = current.index - y * width;
        // Away from the seam a neighbour is a fixed step through the
        // lattice; only the edge cells wrap.
        if (x > 0 && x + 1 < width && y > 0 && y + 1 < height) {
          const std::int64_t base = static_cast<std::int64_t> (current.index);
          for (const std::int64_t delta : offsets)
            visit_neighbor (current, static_cast<std::uint32_t> (base + delta));
        } else {
          for (const std::uint32_t next :
               border_neighbors (x, y, width, height))
            visit_neighbor (current, next);
        }
      }
    }

    spatial::LargeVector<StandingWaterDepth> depths (count);
    {
      MOPPE_PROFILE_ZONE ("flood.compute_water_depth");
      parallel_for (count, 16384, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t cell = begin; cell < end; ++cell)
          depths[cell] =
            std::max (0.0f,
                      surface_elevation_value (water[cell]) -
                        surface_elevation_value (elevations[cell])) *
            standing_water_depth[u::m];
      });
    }
    FloodSurface surface (grid, std::move (water), std::move (depths));
    return { .surface = std::move (surface),
             .sea_level = sea_level,
             .has_ocean = has_ocean,
             .ocean = std::move (ocean_cell),
             .spill_receiver = std::move (receiver) };
  }

  WaterBodyMembership::WaterBodyMembership (
    std::vector<WaterBodyId> body_at_cell, WaterBodyDomain bodies)
      : m_bodies (bodies), m_body_at_cell (std::move (body_at_cell)) {
    for (const WaterBodyId body : m_body_at_cell)
      if (body != dry && !m_bodies.contains (body))
        throw std::invalid_argument (
          "water-body membership targets an unknown body");
  }

  LakeCensus::LakeCensus (std::vector<WaterBodyId> body_at_cell,
                          std::vector<WaterBody> water_bodies)
      : m_domain (water_bodies.size ()),
        m_membership (std::move (body_at_cell), m_domain),
        m_water_bodies (std::move (water_bodies)) {
    for (std::size_t offset = 0; offset < m_water_bodies.size (); ++offset)
      if (m_water_bodies[offset].id != m_domain.index (offset))
        throw std::invalid_argument (
          "water-body row identity does not match its domain");
  }

  LakeCensus census_lakes (const FloodField& flood, meters_t wet_epsilon) {
    MOPPE_PROFILE_ZONE ("census_lakes");
    if (!std::isfinite (meters_value (wet_epsilon)) ||
        wet_epsilon < 0.0f * u::m)
      throw std::invalid_argument ("lake census epsilon must be non-negative");
    const std::size_t width = flood.width ();
    const std::size_t height = flood.height ();
    const std::size_t count = width * height;
    const auto offsets = interior_neighbor_offsets (width);
    const std::span<const StandingWaterDepth> depth = flood.water_depths ();
    const std::span<const SurfaceElevation> level = flood.water_levels ();
    std::vector<WaterBodyId> body_at_cell (count, LakeCensus::dry);
    std::vector<WaterBody> bodies;
    spatial::LargeVector<std::uint32_t> frontier;
    const square_meters_t cell_area = flood.domain ().cell_area ();

    for (std::uint32_t origin = 0; origin < count; ++origin) {
      if (depth[origin] <= wet_epsilon ||
          body_at_cell[origin] != LakeCensus::dry)
        continue;
      const WaterBodyId id { static_cast<std::uint32_t> (bodies.size ()) };
      const SurfaceElevation origin_level = level[origin];
      const std::uint8_t origin_ocean = flood.ocean[origin];
      WaterBody body { .id = id,
                       .cells = cell_count (0),
                       .area = 0.0f * mp_units::si::metre * mp_units::si::metre,
                       .maximum_depth = 0.0f * mp_units::si::metre,
                       .mean_depth = 0.0f * mp_units::si::metre,
                       .volume = 0.0f * mp_units::si::metre *
                                 mp_units::si::metre * mp_units::si::metre,
                       .surface_level =
                         surface_elevation_value (origin_level) * u::m,
                       .ocean_connected = origin_ocean != 0,
                       .outlet_cell = WaterBody::no_cell,
                       .spill_cell = WaterBody::no_cell,
                       .classification = WaterBodyClass::Puddle,
                       .inradius = 0.0f * mp_units::si::metre,
                       .channel_like = false };
      body_at_cell[origin] = id;
      frontier.clear ();
      frontier.push_back (origin);
      const auto try_enqueue = [&] (std::uint32_t next) {
        if (depth[next] > wet_epsilon && level[next] == origin_level &&
            flood.ocean[next] == origin_ocean &&
            body_at_cell[next] == LakeCensus::dry) {
          body_at_cell[next] = id;
          frontier.push_back (next);
        }
      };
      for (std::size_t head = 0; head < frontier.size (); ++head) {
        const std::uint32_t cell = frontier[head];
        const std::size_t y = cell / width;
        const std::size_t x = cell - y * width;
        const meters_t depth_m = depth[cell];
        ++body.cells;
        body.maximum_depth = std::max (body.maximum_depth, depth_m);
        body.volume += depth_m * cell_area;
        if (x > 0 && x + 1 < width && y > 0 && y + 1 < height) {
          const std::int64_t base = static_cast<std::int64_t> (cell);
          for (const std::int64_t delta : offsets)
            try_enqueue (static_cast<std::uint32_t> (base + delta));
        } else {
          for (const std::uint32_t next :
               border_neighbors (x, y, width, height))
            try_enqueue (next);
        }
      }
      body.area = static_cast<float> (body.cells) * cell_area;
      body.mean_depth = body.volume / body.area;
      if (!body.ocean_connected) {
        // A priority-flood path can leave a connected flat, cross a dry
        // saddle, and re-enter the same flat.  Use its final departure as the
        // body's spill; rebuilding the body as one drainage tree at an earlier
        // departure would point that tree back into itself. A cell's level
        // is never below its spill receiver's, so once the path is below
        // the body's lowest level it cannot come back, and the walk ends.
        std::uint32_t cell = origin;
        std::size_t steps = 0;
        while (flood.spill_receiver[cell] != cell && steps < count &&
               !(level[cell] < origin_level)) {
          const std::uint32_t next = flood.spill_receiver[cell];
          if (body_at_cell[cell] == id && body_at_cell[next] != id) {
            body.outlet_cell = cell;
            body.spill_cell = next;
          }
          cell = next;
          ++steps;
        }
        if (steps == count)
          throw std::logic_error (
            "standing-water spill routing contains a cycle");
      }
      if (body.ocean_connected)
        body.classification = WaterBodyClass::Sea;
      else if (!water_body_is_permanent (body))
        body.classification = WaterBodyClass::Puddle;
      else if (body.area < 50000.0f * mp_units::si::metre * mp_units::si::metre)
        body.classification = WaterBodyClass::Pond;
      else
        body.classification = WaterBodyClass::Lake;
      bodies.push_back (body);
    }

    // Shape reading: a multi-source sweep from every dry cell measures each
    // wet cell's distance to shore in cell steps, and a body's largest such
    // distance is its flooded inradius. A permanent inland body no wider
    // than a few cells is a flooded channel segment, not a terminating lake:
    // the running field can carry current through it without flattening the
    // rest of the reach into a chain of body-owned plates.
    {
      MOPPE_PROFILE_ZONE ("census.measure_body_shape");
      // Two cells of inradius limits channel classification to pools four to
      // five cells wide. Wider flooded reaches can hide arms the alignment
      // never visits and should remain terminating standing bodies.
      const meters_t cell_step =
        std::min (flood.domain ().spacing_x (), flood.domain ().spacing_z ());
      const meters_t channel_inradius_limit = 2.05f * cell_step;
      // Start one step inside each body's boundary and propagate inward.
      spatial::LargeVector<std::int32_t> shore_distance (count, -1);
      constexpr std::size_t rows_per_block = 64;
      const std::size_t block_count =
        (height + rows_per_block - 1) / rows_per_block;
      std::vector<std::vector<std::uint32_t>> block_seeds (block_count);
      parallel_for (
        block_count, 1, [&] (std::size_t b_begin, std::size_t b_end) {
          for (std::size_t block = b_begin; block < b_end; ++block) {
            const std::size_t y_begin = block * rows_per_block;
            const std::size_t y_end =
              std::min (height, y_begin + rows_per_block);
            auto& seeds = block_seeds[block];
            for (std::size_t y = y_begin; y < y_end; ++y) {
              const std::size_t row = y * width;
              const bool inner_y = y > 0 && y + 1 < height;
              for (std::size_t x = 0; x < width; ++x) {
                const std::uint32_t cell = static_cast<std::uint32_t> (row + x);
                const WaterBodyId id = body_at_cell[cell];
                if (id == LakeCensus::dry)
                  continue;
                bool on_shore = false;
                if (inner_y && x > 0 && x + 1 < width) {
                  const std::int64_t base = static_cast<std::int64_t> (cell);
                  for (const std::int64_t delta : offsets)
                    if (body_at_cell[static_cast<std::uint32_t> (
                          base + delta)] != id) {
                      on_shore = true;
                      break;
                    }
                } else {
                  for (const std::uint32_t next :
                       border_neighbors (x, y, width, height))
                    if (body_at_cell[next] != id) {
                      on_shore = true;
                      break;
                    }
                }
                if (on_shore) {
                  shore_distance[cell] = 1;
                  seeds.push_back (cell);
                }
              }
            }
          }
        });

      std::size_t seed_count = 0;
      for (const auto& seeds : block_seeds)
        seed_count += seeds.size ();
      spatial::LargeVector<std::uint32_t> current_wave;
      spatial::LargeVector<std::uint32_t> next_wave;
      current_wave.reserve (seed_count);
      std::vector<std::int32_t> max_distance (bodies.size (), 0);
      for (const auto& seeds : block_seeds)
        for (const std::uint32_t cell : seeds) {
          current_wave.push_back (cell);
          max_distance[body_at_cell[cell].value] = 1;
        }

      std::int32_t wave_distance = 1;
      while (!current_wave.empty ()) {
        const std::int32_t next_distance = wave_distance + 1;
        next_wave.clear ();
        for (const std::uint32_t cell : current_wave) {
          const WaterBodyId id = body_at_cell[cell];
          const std::size_t y = cell / width;
          const std::size_t x = cell - y * width;
          if (x > 0 && x + 1 < width && y > 0 && y + 1 < height) {
            const std::int64_t base = static_cast<std::int64_t> (cell);
            for (const std::int64_t delta : offsets) {
              const std::uint32_t next =
                static_cast<std::uint32_t> (base + delta);
              if (shore_distance[next] < 0 && body_at_cell[next] == id) {
                shore_distance[next] = next_distance;
                next_wave.push_back (next);
                max_distance[id.value] = next_distance;
              }
            }
          } else {
            for (const std::uint32_t next :
                 border_neighbors (x, y, width, height)) {
              if (shore_distance[next] < 0 && body_at_cell[next] == id) {
                shore_distance[next] = next_distance;
                next_wave.push_back (next);
                max_distance[id.value] = next_distance;
              }
            }
          }
        }
        std::swap (current_wave, next_wave);
        wave_distance = next_distance;
      }

      for (std::size_t idx = 0; idx < bodies.size (); ++idx) {
        WaterBody& body = bodies[idx];
        if (max_distance[idx] > 0)
          body.inradius = static_cast<float> (max_distance[idx]) * cell_step;
        body.channel_like = !body.ocean_connected &&
                            water_body_is_permanent (body) &&
                            body.inradius <= channel_inradius_limit;
      }
    }
    return LakeCensus (std::move (body_at_cell), std::move (bodies));
  }

  bool water_body_is_permanent (const WaterBody& body,
                                const WaterPermanence& permanence) {
    return body.classification == WaterBodyClass::Sea ||
           (body.area >= permanence.minimum_area &&
            body.maximum_depth >= permanence.minimum_depth &&
            body.volume >= permanence.minimum_volume);
  }

  bool water_body_terminates_rivers (const WaterBody& body,
                                     const WaterPermanence& permanence) {
    return body.classification == WaterBodyClass::Sea ||
           (water_body_is_permanent (body, permanence) && !body.channel_like);
  }

  ElevationMap permanent_water_surface (const FloodField& flood,
                                        const LakeCensus& census,
                                        const WaterPermanence& permanence) {
    const std::size_t count = flood.width () * flood.height ();
    if (census.cell_count () != count)
      throw std::invalid_argument ("lake census does not match flood field");
    if (permanence.minimum_area <
          0.0f * mp_units::si::metre * mp_units::si::metre ||
        permanence.minimum_depth < 0.0f * mp_units::si::metre ||
        permanence.minimum_volume < 0.0f * mp_units::si::metre *
                                      mp_units::si::metre * mp_units::si::metre)
      throw std::invalid_argument ("water permanence must be non-negative");
    const std::span<const SurfaceElevation> level = flood.water_levels ();
    const std::span<const StandingWaterDepth> depth = flood.water_depths ();
    const std::span<const WaterBodyId> body_ids =
      census.membership ().values ();
    const std::size_t body_count = census.domain ().size ();
    std::vector<std::uint8_t> is_permanent (body_count, 0);
    for (std::size_t idx = 0; idx < body_count; ++idx)
      is_permanent[idx] =
        water_body_is_permanent (
          census.water_body (census.domain ().index (idx)), permanence)
          ? 1
          : 0;
    ElevationMap surface (flood.domain ());
    auto& elevations = spatial::get<surface_elevation> (surface);
    parallel_for (count, 16384, [&] (std::size_t begin, std::size_t end) {
      for (std::size_t cell = begin; cell < end; ++cell) {
        const WaterBodyId id = body_ids[cell];
        const bool permanent =
          id != LakeCensus::dry && is_permanent[id.value] != 0;
        elevations[cell] =
          permanent
            ? level[cell]
            : SurfaceElevation ((surface_elevation_value (level[cell]) -
                                 depth[cell].numerical_value_in (u::m)) *
                                surface_elevation[u::m]);
      }
    });
    return surface;
  }
}
