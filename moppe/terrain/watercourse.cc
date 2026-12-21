#include <moppe/correct_math.hh>
#include <moppe/terrain/watercourse.hh>

#include <moppe/gfx/signal.hh>
#include <moppe/parallel.hh>
#include <moppe/profile.hh>
#include <moppe/terrain/river.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <span>
#include <stdexcept>
#include <vector>

namespace moppe::terrain {
  namespace {
    using discharge_t = cubic_meters_per_second_t;
    using pace_t = root_metre_per_second_t;
    // The integral of depth^(3/2) across a section.
    using conveyance_t = quantity<pow<5, 2> (mp_units::si::metre), float>;

    constexpr meters_t no_length = 0.0f * u::m;
    const SurfaceElevation nowhere_still =
      surface_elevation_point (std::numeric_limits<float>::infinity () * u::m);

    // Halfway between two levels, as 0.5 (a + b): the bisections' middle.
    SurfaceElevation halfway (SurfaceElevation low, SurfaceElevation high) {
      return SurfaceElevation (
        0.5f * (low.delta_from_zero () + high.delta_from_zero ()));
    }

    // The valley across one alignment point: the ground a step apart from
    // left to right, the alignment's own sample at CENTRE and the lowest
    // near it at THALWEG. Running water may spread SPREAD samples either
    // side; the profile runs on beyond for water a pit or a sill holds
    // wider than that.
    struct Section {
      std::span<const SurfaceElevation> ground;
      // The level of the sea or lake each sample lies in; infinite on land.
      std::span<const SurfaceElevation> still;
      meters_t step = 1.0f * u::m;
      int centre = 0;
      int thalweg = 0;
      int spread = 0;
    };

    // The water a level holds in a section: what joins the thalweg without
    // crossing dry ground.
    struct Wetted {
      // How far it reaches either side of the alignment.
      meters_t left = no_length;
      meters_t right = no_length;
      // The integral of depth^(3/2) across it: by Chezy's law the discharge
      // it carries over the root of its slope and the roughness, and at a
      // given Froude number the discharge over that number's pace.
      conveyance_t conveyance = 0.0f * pow<5, 2> (u::m);
      meters_t deepest = no_length;
      // Wet as far as the water may spread.
      bool open_left = false;
      bool open_right = false;
      // Wet as far as the section goes: ground that falls away rather than
      // a bank.
      bool unbanked = false;
      // The level of the still water it runs out into, if it meets any
      // lower than itself; otherwise infinite.
      SurfaceElevation drains = nowhere_still;
    };

    Wetted wetted (const Section& section, SurfaceElevation level) {
      Wetted water;
      const int count = static_cast<int> (section.ground.size ());
      water.deepest = meters_t (level - section.ground[section.thalweg]);
      if (!(water.deepest > no_length))
        return { .deepest = no_length };
      const auto carry = [&] (int sample) {
        const meters_t depth (level - section.ground[sample]);
        water.conveyance += depth * sqrt (depth) * section.step;
      };
      int first = section.thalweg;
      int last = section.thalweg;
      carry (first);
      // Lower still water ends the river's own surface as a bank does.
      while (first > 0 && section.ground[first - 1] < level &&
             !(section.still[first - 1] < level))
        carry (--first);
      while (last + 1 < count && section.ground[last + 1] < level &&
             !(section.still[last + 1] < level))
        carry (++last);
      if (first > 0 && section.still[first - 1] < level)
        water.drains = section.still[first - 1];
      if (last + 1 < count && section.still[last + 1] < level)
        water.drains = std::min (water.drains, section.still[last + 1]);
      water.open_left = first <= section.centre - section.spread;
      water.open_right = last >= section.centre + section.spread;
      water.unbanked = first == 0 || last + 1 == count;
      water.left = std::max (
        no_length,
        (static_cast<float> (section.centre - first) + 0.5f) * section.step);
      water.right = std::max (
        no_length,
        (static_cast<float> (last - section.centre) + 0.5f) * section.step);
      return water;
    }

    // The pace the water runs at when it holds itself to the critical
    // Froude number: Fr sqrt(g).
    pace_t critical_pace (const WatercoursePaint& parameters) {
      return pace_t (parameters.critical_froude * sqrt (standard_gravity));
    }

    // The least stage that passes a discharge through a section: one that
    // carries it at no more than the critical pace, and that stands above
    // the water DOWN, RUN metres below, by the head the bed's friction
    // takes on the way. Both ask more of a higher stage, so they bisect.
    SurfaceElevation stage (const Section& section,
                            discharge_t discharge,
                            SurfaceElevation down,
                            meters_t run,
                            const WatercoursePaint& parameters) {
      const pace_t pace = critical_pace (parameters);
      SurfaceElevation low = std::max (down, section.ground[section.thalweg]);
      if (!(discharge > 0.0f * u::m * u::m * u::m / u::s))
        return low;
      SurfaceElevation high = low + 8.0f * u::m;
      for (int step = 0; step < 16; ++step) {
        const SurfaceElevation middle = halfway (low, high);
        const conveyance_t conveyance = wetted (section, middle).conveyance;
        bool passes = conveyance * pace >= discharge;
        if (passes) {
          // The friction slope that passes it, by Chezy.
          const grade_t slope (discharge / (parameters.roughness * conveyance));
          passes = middle - down >= meters_t (slope * slope * run);
        }
        (passes ? high : low) = middle;
      }
      return high;
    }

    WaveAmplitude wave_factor (WaterBodyClass classification) {
      switch (classification) {
      case WaterBodyClass::Sea:
        return 1.0f * wave_amplitude[one];
      case WaterBodyClass::Lake:
        return 0.10f * wave_amplitude[one];
      case WaterBodyClass::Pond:
        return 0.04f * wave_amplitude[one];
      case WaterBodyClass::Puddle:
        return 0.0f * wave_amplitude[one];
      }
      return 0.0f * wave_amplitude[one];
    }

    struct RunningPoint {
      plan_position_t at;
      SurfaceElevation level;
      // How far its water reaches to the left and right of the alignment.
      meters_t left;
      meters_t right;
      // The depth of the pit it stands in, if it stands in one.
      meters_t depth;
      pace_t pace;
      grade_t grade;
      discharge_t discharge;
      proportion_t waterfall;
      proportion_t source_profile;
      proportion_t standing_water;
    };
    using RunningReaches = std::vector<std::vector<RunningPoint>>;
    constexpr meters_t wet_margin = 0.005f * u::m;

    // The current's direction, its pace (speed over the root of depth), the
    // grade of the surface it runs down, and the falls it passes, each
    // summed under the stamps' weights: the discharge each stamp brings.
    using paced_discharge_t = decltype (discharge_t {} * pace_t {});
    using graded_discharge_t = decltype (discharge_t {} * grade_t {});
    using falling_discharge_t = decltype (discharge_t {} * proportion_t {});
    constexpr discharge_t no_discharge = 0.0f * u::m * u::m * u::m / u::s;

    struct Currents {
      spatial::LargeVector<discharge_t> flow_x, flow_z;
      spatial::LargeVector<paced_discharge_t> flow_pace;
      spatial::LargeVector<graded_discharge_t> flow_grade;
      spatial::LargeVector<falling_discharge_t> flow_fall;
      spatial::LargeVector<discharge_t> flow_weight;

      explicit Currents (std::size_t count)
          : flow_x (count, no_discharge), flow_z (count, no_discharge),
            flow_pace (count, paced_discharge_t {}),
            flow_grade (count, graded_discharge_t {}),
            flow_fall (count, falling_discharge_t {}),
            flow_weight (count, no_discharge) {}
    };

    velocity_t velocity_of (speed_t x, speed_t y, speed_t z) {
      return velocity (
        Vec3 (speed_value (x), speed_value (y), speed_value (z)));
    }
    const velocity_t still_water = velocity (Vec3 (0.0f, 0.0f, 0.0f));

    struct WaterSurface {
      const TerrainDomain& grid;
      std::span<const SurfaceElevation> elevations;
      spatial::LargeVector<SurfaceElevation> surface;
      const int width = static_cast<int> (grid.width ());
      const int height = static_cast<int> (grid.height ());
      const std::size_t count = grid.width () * grid.height ();
      const meters_t spacing_x = grid.spacing_x ();
      const meters_t spacing_z = grid.spacing_z ();
      spatial::LargeVector<WaveAmplitude> amplitude =
        spatial::LargeVector<WaveAmplitude> (count);
      // Where the sea or a sheet-drawn body stands: a river running into one
      // brings it a current, never a level of its own.
      spatial::LargeVector<std::uint8_t> still =
        spatial::LargeVector<std::uint8_t> (count);

      bool wet (std::size_t cell) const {
        return surface[cell] > elevations[cell] + wet_margin;
      }

      void stamp_reaches (const RunningReaches& reach_points,
                          const RiverNetwork& rivers,
                          const WatercoursePaint& parameters,
                          Currents& currents) {
        // The running surface at a cell is the stage of the section it lies in:
        // the nearest of each reach that covers it. Where reaches lie
        // alongside, on the inside of a bend or at a confluence, it is a level
        // between theirs, each weighed by its nearness, since taking either's
        // would leave a step.
        const meters_t cell_reach = std::max (spacing_x, spacing_z);
        // The distance over which one reach's say gives way to another's.
        constexpr meters_t blend_reach = 2.5f * u::m;
        // A stamp's say at a distance: the square of its nearness.
        const auto say = [&] (meters_t distance) {
          const blend_weight_t near (
            blend_reach * blend_reach /
            (distance * distance + blend_reach * blend_reach));
          return blend_weight_t (near * near);
        };
        spatial::LargeVector<blend_weight_t> running_weight (
          count, 0.0f * blend_weight[one]);
        // The levels summed under their says.
        spatial::LargeVector<ElevationChange> running_level (
          count, 0.0f * surface_elevation[u::m]);
        struct Nearest {
          meters_t distance;
          SurfaceElevation level;
          RiverReachId reach = RiverReach::no_id;
        };
        spatial::LargeVector<Nearest> nearest (count);
        const auto settle_nearest = [&] (std::size_t cell) {
          Nearest& found = nearest[cell];
          if (found.reach == RiverReach::no_id)
            return;
          const blend_weight_t weight = say (found.distance);
          running_level[cell] +=
            ElevationChange (weight * found.level.delta_from_zero ());
          running_weight[cell] += weight;
          found.reach = RiverReach::no_id;
        };
        {
          MOPPE_PROFILE_ZONE ("watercourse.paint_running_surface");
          const meters_t margin = parameters.bank_margin;
          for (const RiverReach& reach : rivers.reaches) {
            const auto& points = reach_points[reach.id];
            for (std::size_t point = 0; point + 1 < points.size (); ++point) {
              const RunningPoint& start = points[point];
              const RunningPoint& end = points[point + 1];
              const meters_t start_x = x_of (start.at);
              const meters_t start_z = z_of (start.at);
              const meters_t end_x = x_of (end.at);
              const meters_t end_z = z_of (end.at);
              const meters_t run_x = end_x - start_x;
              const meters_t run_z = end_z - start_z;
              const square_meters_t run2 = run_x * run_x + run_z * run_z;
              if (run2 < 1e-6f * u::m * u::m)
                continue;
              const meters_t run = sqrt (run2);
              const auto direction_x = run_x / run;
              const auto direction_z = run_z / run;
              const bool falling = std::max (start.waterfall, end.waterfall) >
                                   0.5f * proportion[one];
              const meters_t radius =
                std::max (std::max (start.left, start.right) +
                            meters_t (margin * start.source_profile),
                          std::max (end.left, end.right) +
                            meters_t (margin * end.source_profile));
              if (radius <= 0.01f * u::m)
                continue;
              const int minimum_x = static_cast<int> (
                std::floor (((std::min (start_x, end_x) - radius) / spacing_x)
                              .numerical_value_in (one)));
              const int maximum_x = static_cast<int> (
                std::ceil (((std::max (start_x, end_x) + radius) / spacing_x)
                             .numerical_value_in (one)));
              const int minimum_z = static_cast<int> (
                std::floor (((std::min (start_z, end_z) - radius) / spacing_z)
                              .numerical_value_in (one)));
              const int maximum_z = static_cast<int> (
                std::ceil (((std::max (start_z, end_z) + radius) / spacing_z)
                             .numerical_value_in (one)));
              const bool inside_x = minimum_x >= 0 && maximum_x < width;
              for (int unwrapped_z = minimum_z; unwrapped_z <= maximum_z;
                   ++unwrapped_z) {
                const meters_t world_z =
                  static_cast<float> (unwrapped_z) * spacing_z;
                const int z = wrap_index (unwrapped_z, height);
                const std::size_t row_offset =
                  static_cast<std::size_t> (z) * width;
                for (int unwrapped_x = minimum_x; unwrapped_x <= maximum_x;
                     ++unwrapped_x) {
                  const meters_t world_x =
                    static_cast<float> (unwrapped_x) * spacing_x;
                  // The cell's place in the segment's own frame: how far
                  // along it, and how far to its left (negative) or right. A
                  // segment owns the strip beside itself and a cell's reach
                  // past its ends, where its neighbours' strips part at a bend.
                  const meters_t along_run = ((world_x - start_x) * run_x +
                                              (world_z - start_z) * run_z) /
                                             run;
                  if (along_run < -cell_reach || along_run > run + cell_reach)
                    continue;
                  const blend_weight_t t =
                    std::clamp (
                      (along_run / run).numerical_value_in (one), 0.0f, 1.0f) *
                    blend_weight[one];
                  const meters_t center_x = lerp (start_x, end_x, t);
                  const meters_t center_z = lerp (start_z, end_z, t);
                  const meters_t from_x = world_x - center_x;
                  const meters_t from_z = world_z - center_z;
                  const meters_t side =
                    from_z * direction_x - from_x * direction_z;
                  const proportion_t profile =
                    lerp (start.source_profile, end.source_profile, t);
                  const meters_t wetted_side =
                    side < no_length ? lerp (start.left, end.left, t)
                                     : lerp (start.right, end.right, t);
                  const meters_t reach_m =
                    wetted_side + meters_t (margin * profile);
                  if (abs (side) >= reach_m)
                    continue;
                  const meters_t distance =
                    sqrt (from_x * from_x + from_z * from_z);
                  const int x =
                    inside_x ? unwrapped_x : wrap_index (unwrapped_x, width);
                  const std::size_t cell =
                    row_offset + static_cast<std::size_t> (x);
                  const SurfaceElevation ground = elevations[cell];
                  const SurfaceElevation wanted =
                    lerp (start.level, end.level, t);
                  const meters_t section_limit =
                    lerp (start.depth, end.depth, t);
                  const meters_t allowed_depth =
                    abs (side) > wetted_side
                      ? std::min (section_limit, 0.25f * u::m)
                      : section_limit;
                  // Skip non-still cells that lie far below the river's own
                  // channel: a stamp reaching across a rim into a cliff drop or
                  // lower valley must not paint a hovering shelf or corrupt its
                  // current. Still bodies (sea, lakes) keep receiving the
                  // river's current without taking its level.
                  if (!falling && !still[cell] &&
                      wanted - ground > allowed_depth)
                    continue;
                  const blend_weight_t weight = say (distance);
                  // Where currents meet they mix by the water each brings: a
                  // brook does not turn the river it joins.
                  const discharge_t flowing (
                    weight * lerp (start.discharge, end.discharge, t));
                  currents.flow_x[cell] += discharge_t (flowing * direction_x);
                  currents.flow_z[cell] += discharge_t (flowing * direction_z);
                  currents.flow_pace[cell] +=
                    flowing * lerp (start.pace, end.pace, t);
                  currents.flow_grade[cell] +=
                    flowing * lerp (start.grade, end.grade, t);
                  currents.flow_fall[cell] +=
                    flowing * lerp (start.waterfall, end.waterfall, t);
                  currents.flow_weight[cell] += flowing;

                  const proportion_t standing =
                    lerp (start.standing_water, end.standing_water, t);
                  // A height field cannot own the vertical part of a waterfall.
                  // Keep its current for the adjoining lip and plunge pool, but
                  // leave the falling span to the explicit nickpoint curtain.
                  if (falling || standing >= 0.99f * proportion[one])
                    continue;
                  const SurfaceElevation candidate = wanted;
                  Nearest& found = nearest[cell];
                  if (found.reach != reach.id) {
                    settle_nearest (cell);
                    found = { distance, candidate, reach.id };
                  } else if (distance < found.distance) {
                    found.distance = distance;
                    found.level = candidate;
                  }
                }
              }
            }
          }
        }

        parallel_for (count, 16384, [&] (std::size_t begin, std::size_t end) {
          for (std::size_t cell = begin; cell < end; ++cell) {
            settle_nearest (cell);
            if (!(running_weight[cell] > 0.0f * blend_weight[one]))
              continue;
            // A current through still water calms its swell.
            if (still[cell]) {
              amplitude[cell] = 0.0f * wave_amplitude[one];
              continue;
            }
            const SurfaceElevation stands = surface_elevation_point (
              meters_t (running_level[cell] / running_weight[cell]));
            if (stands > elevations[cell] + wet_margin) {
              surface[cell] = std::max (surface[cell], stands);
              amplitude[cell] = 0.0f * wave_amplitude[one];
            }
          }
        });
      }

      // Unbanked running water cannot stand metres deep beside a lower dry
      // cell: where a river stamp overhangs a steep cross-slope or bench rim
      // without a bank holding it in, clamp its surface to a thin bed-hugging
      // film and ease adjacent running cells smoothly down to it.
      void clamp_unbanked_rims () {
        MOPPE_PROFILE_ZONE ("watercourse.rim_clamp");
        constexpr meters_t rim_film = 0.12f * u::m;
        constexpr grade_t rim_fall = 0.12f * grade[one];
        constexpr std::uint8_t rim_reach = 3;
        const meters_t stride = std::min (spacing_x, spacing_z);
        const meters_t step_rise = meters_t (rim_fall * stride);
        struct RimNode {
          std::uint32_t cell;
          SurfaceElevation level;
        };
        constexpr std::size_t rows_per_block = 64;
        const std::size_t block_count =
          (grid.height () + rows_per_block - 1) / rows_per_block;
        std::vector<std::vector<RimNode>> block_seeds (block_count);
        parallel_for (
          block_count, 1, [&] (std::size_t b_begin, std::size_t b_end) {
            for (std::size_t block = b_begin; block < b_end; ++block) {
              const int z_begin = static_cast<int> (block * rows_per_block);
              const int z_end = std::min (height, z_begin + 64);
              auto& seeds = block_seeds[block];
              for (int z = z_begin; z < z_end; ++z) {
                const std::size_t row = static_cast<std::size_t> (z) * width;
                const int z_prev = z > 0 ? z - 1 : height - 1;
                const int z_next = z + 1 < height ? z + 1 : 0;
                const std::size_t row_z[3] = {
                  static_cast<std::size_t> (z_prev) * width,
                  row,
                  static_cast<std::size_t> (z_next) * width
                };
                for (int x = 0; x < width; ++x) {
                  const std::size_t cell = row + static_cast<std::size_t> (x);
                  if (still[cell] || !wet (cell))
                    continue;
                  const int x_prev = x > 0 ? x - 1 : width - 1;
                  const int x_next = x + 1 < width ? x + 1 : 0;
                  const int cols[3] = { x_prev, x, x_next };
                  SurfaceElevation lowest_dry = nowhere_still;
                  for (int dz = 0; dz < 3; ++dz)
                    for (int dx = 0; dx < 3; ++dx) {
                      if (dx == 1 && dz == 1)
                        continue;
                      const std::size_t near =
                        row_z[dz] + static_cast<std::size_t> (cols[dx]);
                      if (!wet (near) && elevations[near] < surface[cell])
                        lowest_dry = std::min (lowest_dry, elevations[near]);
                    }
                  if (!std::isfinite (surface_elevation_value (lowest_dry)))
                    continue;
                  const SurfaceElevation ceiling =
                    std::max (elevations[cell], lowest_dry) + rim_film;
                  if (ceiling < surface[cell])
                    seeds.push_back (
                      { static_cast<std::uint32_t> (cell), ceiling });
                }
              }
            }
          });

        std::size_t seed_count = 0;
        for (const auto& seeds : block_seeds)
          seed_count += seeds.size ();
        if (seed_count > 0) {
          spatial::LargeVector<std::uint8_t> steps (count, 0);
          spatial::LargeVector<RimNode> front;
          front.reserve (seed_count * 4);
          for (const auto& seeds : block_seeds)
            for (const RimNode& node : seeds) {
              surface[node.cell] = std::min (surface[node.cell], node.level);
              steps[node.cell] = 1;
              front.push_back (node);
            }
          for (std::size_t next = 0; next < front.size (); ++next) {
            const RimNode node = front[next];
            const std::uint8_t depth_step = steps[node.cell];
            if (depth_step > rim_reach)
              continue;
            const std::uint8_t next_step =
              static_cast<std::uint8_t> (depth_step + 1);
            const meters_t rise = step_rise * static_cast<float> (depth_step);
            const int z = static_cast<int> (node.cell / width);
            const int x = static_cast<int> (
              node.cell - static_cast<std::size_t> (z) * width);
            const bool inside =
              x > 0 && x + 1 < width && z > 0 && z + 1 < height;
            for (int dz = -1; dz <= 1; ++dz) {
              const int nz = inside ? z + dz : wrap_index (z + dz, height);
              const std::size_t nz_row = static_cast<std::size_t> (nz) * width;
              for (int dx = -1; dx <= 1; ++dx) {
                const int nx = inside ? x + dx : wrap_index (x + dx, width);
                const std::size_t near = nz_row + static_cast<std::size_t> (nx);
                if (still[near] || steps[near] || !wet (near))
                  continue;
                const SurfaceElevation eased =
                  std::max (node.level, elevations[near] + rim_film) + rise;
                if (eased >= surface[near])
                  continue;
                steps[near] = next_step;
                surface[near] = eased;
                if (next_step <= rim_reach)
                  front.push_back (
                    { static_cast<std::uint32_t> (near), node.level });
              }
            }
          }
        }
      }

      // Beside still water a river's surface draws down to it: within a few
      // cells of a lake or the sea it stands no higher over that level than
      // an easy fall from there allows, so the two meet on a slope, not a
      // step.
      void draw_down_to_still_water () {
        MOPPE_PROFILE_ZONE ("watercourse.draw_down");
        constexpr grade_t fall = 0.12f * grade[one];
        constexpr std::uint8_t reach = 4;
        const meters_t stride = std::min (spacing_x, spacing_z);
        const meters_t step_rise = meters_t (fall * stride);
        struct DrawDownNode {
          std::uint32_t cell;
          SurfaceElevation beside;
        };
        // Only still wet cells adjacent to non-still wet water can seed the
        // draw-down; skipping interior ocean cells avoids millions of no-op
        // pops while preserving the exact wave-0 order.
        constexpr std::size_t rows_per_block = 64;
        const std::size_t block_count =
          (grid.height () + rows_per_block - 1) / rows_per_block;
        std::vector<std::vector<DrawDownNode>> block_seeds (block_count);
        parallel_for (
          block_count, 1, [&] (std::size_t b_begin, std::size_t b_end) {
            for (std::size_t block = b_begin; block < b_end; ++block) {
              const int z_begin = static_cast<int> (block * rows_per_block);
              const int z_end = std::min (height, z_begin + 64);
              auto& seeds = block_seeds[block];
              for (int z = z_begin; z < z_end; ++z) {
                const std::size_t row = static_cast<std::size_t> (z) * width;
                const int z_prev = z > 0 ? z - 1 : height - 1;
                const int z_next = z + 1 < height ? z + 1 : 0;
                const std::size_t row_z[3] = {
                  static_cast<std::size_t> (z_prev) * width,
                  row,
                  static_cast<std::size_t> (z_next) * width
                };
                for (int x = 0; x < width; ++x) {
                  const std::size_t cell = row + static_cast<std::size_t> (x);
                  if (!still[cell] || !wet (cell))
                    continue;
                  const int x_prev = x > 0 ? x - 1 : width - 1;
                  const int x_next = x + 1 < width ? x + 1 : 0;
                  const int cols[3] = { x_prev, x, x_next };
                  bool borders_running = false;
                  for (int dz = 0; dz < 3 && !borders_running; ++dz)
                    for (int dx = 0; dx < 3; ++dx) {
                      const std::size_t near =
                        row_z[dz] + static_cast<std::size_t> (cols[dx]);
                      if (!still[near] && wet (near)) {
                        borders_running = true;
                        break;
                      }
                    }
                  if (borders_running)
                    seeds.push_back (
                      { static_cast<std::uint32_t> (cell), surface[cell] });
                }
              }
            }
          });

        std::size_t seed_count = 0;
        for (const auto& seeds : block_seeds)
          seed_count += seeds.size ();
        if (seed_count > 0) {
          spatial::LargeVector<std::uint8_t> steps (count, 0);
          spatial::LargeVector<DrawDownNode> front;
          front.reserve (seed_count * 4);
          for (const auto& seeds : block_seeds)
            front.insert (front.end (), seeds.begin (), seeds.end ());
          for (std::size_t next = 0; next < front.size (); ++next) {
            const DrawDownNode node = front[next];
            const std::uint8_t depth_step = steps[node.cell];
            if (depth_step == reach)
              continue;
            const std::uint8_t next_step =
              static_cast<std::uint8_t> (depth_step + 1);
            const meters_t rise = step_rise * static_cast<float> (next_step);
            const int z = static_cast<int> (node.cell / width);
            const int x = static_cast<int> (
              node.cell - static_cast<std::size_t> (z) * width);
            const bool inside =
              x > 0 && x + 1 < width && z > 0 && z + 1 < height;
            for (int dz = -1; dz <= 1; ++dz) {
              const int nz = inside ? z + dz : wrap_index (z + dz, height);
              const std::size_t nz_row = static_cast<std::size_t> (nz) * width;
              for (int dx = -1; dx <= 1; ++dx) {
                const int nx = inside ? x + dx : wrap_index (x + dx, width);
                const std::size_t near = nz_row + static_cast<std::size_t> (nx);
                if (still[near] || steps[near] || !wet (near))
                  continue;
                steps[near] = next_step;
                if (next_step < reach)
                  front.push_back (
                    { static_cast<std::uint32_t> (near), node.beside });
                // Over ground that stands above the still water it is the
                // depth that eases off, so a cascade keeps its bed wet down
                // to the shore.
                const SurfaceElevation ground = elevations[near];
                surface[near] = std::min (
                  surface[near], std::max (node.beside, ground) + rise);
              }
            }
          }
        }
      }

      // The current: along the stamps' blended direction at the pace times
      // the root of the depth, quicker past a fall, and descending as fast as
      // its surface's grade takes it.
      spatial::LargeVector<velocity_t>
      current_velocity (const Currents& currents,
                        const WatercoursePaint& parameters) const {
        spatial::LargeVector<velocity_t> flow (count, still_water);
        const speed_t fall_speed = parameters.waterfall_speed;
        parallel_for (count, 16384, [&] (std::size_t begin, std::size_t end) {
          for (std::size_t cell = begin; cell < end; ++cell) {
            const meters_t depth (surface[cell] - elevations[cell]);
            if (!(currents.flow_weight[cell] > no_discharge) ||
                !(depth > wet_margin))
              continue;
            const auto share = 1.0f / currents.flow_weight[cell];
            const speed_t speed =
              speed_t (currents.flow_pace[cell] * share * sqrt (depth)) +
              speed_t (fall_speed * currents.flow_fall[cell] * share);
            flow[cell] =
              velocity_of (speed_t (currents.flow_x[cell] * share * speed),
                           speed_t (-currents.flow_grade[cell] * share * speed),
                           speed_t (currents.flow_z[cell] * share * speed));
          }
        });
        return flow;
      }

      // Where still water stands a step above the water next to it, over a
      // lake's rim or off a perched pool, it spills: it runs toward the lower
      // water as fast as the drop makes it, and sheds that drop.
      void spill_over_lips (std::span<velocity_t> flow) const {
        // The upward part of a velocity.
        const auto rising_of = [] (const velocity_t& velocity) {
          return speed_t (velocity_value (velocity)[1] * (u::m / u::s));
        };
        // Horizontal speed across the plan, using correctly rounded hypot for
        // cross-platform determinism.
        const auto horizontal_speed = [] (const velocity_t& velocity) {
          const Vec3& value = velocity_value (velocity);
          return cr::hypot (value[0], value[2]) * (u::m / u::s);
        };
        MOPPE_PROFILE_ZONE ("watercourse.spills");
        constexpr meters_t least_drop = 0.12f * u::m;
        struct SpillEvent {
          std::uint32_t cell;
          std::uint32_t below;
          velocity_t spill;
        };
        constexpr std::size_t rows_per_block = 64;
        const std::size_t block_count =
          (grid.height () + rows_per_block - 1) / rows_per_block;
        std::vector<std::vector<SpillEvent>> block_events (block_count);
        parallel_for (
          block_count, 1, [&] (std::size_t b_begin, std::size_t b_end) {
            for (std::size_t block = b_begin; block < b_end; ++block) {
              const int z_begin = static_cast<int> (block * rows_per_block);
              const int z_end = std::min (height, z_begin + 64);
              auto& events = block_events[block];
              for (int z = z_begin; z < z_end; ++z) {
                const std::size_t row = static_cast<std::size_t> (z) * width;
                const int z_prev = z > 0 ? z - 1 : height - 1;
                const int z_next = z + 1 < height ? z + 1 : 0;
                const std::size_t row_z[3] = {
                  static_cast<std::size_t> (z_prev) * width,
                  row,
                  static_cast<std::size_t> (z_next) * width
                };
                for (int x = 0; x < width; ++x) {
                  const std::size_t cell = row + static_cast<std::size_t> (x);
                  // Running water that already moves briskly keeps its own
                  // current; still or sluggish water above a steep drop gets
                  // gravity-driven spill speed.
                  if (!wet (cell) ||
                      horizontal_speed (flow[cell]) >= 0.5f * (u::m / u::s))
                    continue;
                  const int x_prev = x > 0 ? x - 1 : width - 1;
                  const int x_next = x + 1 < width ? x + 1 : 0;
                  const int cols[3] = { x_prev, x, x_next };
                  meters_t drop = least_drop;
                  int toward_x = 0;
                  int toward_z = 0;
                  std::size_t below = cell;
                  for (int dz = -1; dz <= 1; ++dz) {
                    const std::size_t nz_row = row_z[dz + 1];
                    for (int dx = -1; dx <= 1; ++dx) {
                      const std::size_t near =
                        nz_row + static_cast<std::size_t> (cols[dx + 1]);
                      if (near == cell || !wet (near) ||
                          !(surface[cell] - surface[near] > drop))
                        continue;
                      drop = meters_t (surface[cell] - surface[near]);
                      toward_x = dx;
                      toward_z = dz;
                      below = near;
                    }
                  }
                  if (toward_x == 0 && toward_z == 0)
                    continue;
                  const meters_t run_x =
                    static_cast<float> (toward_x) * spacing_x;
                  const meters_t run_z =
                    static_cast<float> (toward_z) * spacing_z;
                  const meters_t run = sqrt (run_x * run_x + run_z * run_z);
                  const speed_t speed =
                    std::min (speed_t (sqrt (2.0f * standard_gravity * drop)),
                              5.0f * u::m / u::s);
                  const velocity_t spill = velocity_of (
                    speed_t (speed * run_x / run),
                    speed_t (-speed * std::min (grade_t (drop / run),
                                                1.0f * grade[one])),
                    speed_t (speed * run_z / run));
                  events.push_back ({ static_cast<std::uint32_t> (cell),
                                      static_cast<std::uint32_t> (below),
                                      spill });
                }
              }
            }
          });

        std::size_t event_count = 0;
        for (const auto& events : block_events)
          event_count += events.size ();
        if (event_count > 0) {
          std::vector<std::uint32_t> touched;
          touched.reserve (event_count * 2);
          for (const auto& events : block_events)
            for (const SpillEvent& event : events) {
              touched.push_back (event.cell);
              touched.push_back (event.below);
            }
          std::sort (touched.begin (), touched.end ());
          touched.erase (std::unique (touched.begin (), touched.end ()),
                         touched.end ());
          std::vector<velocity_t> touched_spills (touched.size (), still_water);
          const auto index_of = [&] (std::uint32_t cell) -> std::size_t {
            return static_cast<std::size_t> (
              std::lower_bound (touched.begin (), touched.end (), cell) -
              touched.begin ());
          };
          for (const auto& events : block_events)
            for (const SpillEvent& event : events) {
              // The lip and the water it lands in both.
              touched_spills[index_of (event.cell)] = event.spill;
              velocity_t& landing_slot = touched_spills[index_of (event.below)];
              const speed_t landing = rising_of (landing_slot);
              const speed_t falling = rising_of (event.spill);
              if (landing > 0.5f * falling)
                landing_slot = event.spill * 0.5f;
            }
          for (std::size_t i = 0; i < touched.size (); ++i) {
            const velocity_t& spill = touched_spills[i];
            const speed_t falling = rising_of (spill);
            if (falling >= 0.0f * u::m / u::s)
              continue;
            const std::size_t cell = touched[i];
            // A brisk current already there keeps its heading and takes the
            // fall; sluggish or still water takes the spill vector itself.
            const velocity_t current = flow[cell];
            if (horizontal_speed (current) >= horizontal_speed (spill)) {
              const Vec3& across = velocity_value (current);
              flow[cell] = velocity_of (across[0] * (u::m / u::s),
                                        std::min (rising_of (current), falling),
                                        across[2] * (u::m / u::s));
            } else {
              flow[cell] = spill;
            }
          }
        }
      }

      // Sign the still-water shoreline. A dry cell beside water stores a
      // neighboring level just below its ground so bilinear consumers find a
      // true sub-cell zero crossing instead of a cell-edge staircase. It
      // stores the LOWEST wet neighbor: on an ordinary shore every neighbor
      // shares one body level, while on a sill between terraced bodies the
      // higher plate then ends at its own waterline instead of extending
      // across the sill and hanging in the air over the lower body.
      void sign_shoreline (std::span<const discharge_t> flow_weight) {
        constexpr meters_t dry_margin = 1e-6f * u::m;
        spatial::LargeVector<SurfaceElevation> signed_surface (count);
        parallel_for (
          grid.height (), 16, [&] (std::size_t y_begin, std::size_t y_end) {
            for (std::size_t y = y_begin; y < y_end; ++y) {
              const std::size_t row = y * width;
              const std::size_t y_prev = y > 0 ? y - 1 : grid.height () - 1;
              const std::size_t y_next = y + 1 < grid.height () ? y + 1 : 0;
              const std::size_t row_y[3] = { y_prev * width,
                                             row,
                                             y_next * width };
              for (int x = 0; x < width; ++x) {
                const std::size_t cell = row + static_cast<std::size_t> (x);
                const SurfaceElevation ground = elevations[cell];
                if (surface[cell] - ground > dry_margin) {
                  signed_surface[cell] = surface[cell];
                  continue;
                }
                const int x_prev = x > 0 ? x - 1 : width - 1;
                const int x_next = x + 1 < width ? x + 1 : 0;
                const int cols[3] = { x_prev, x, x_next };
                SurfaceElevation lowest_wet = nowhere_still;
                for (int dy = 0; dy < 3; ++dy) {
                  const std::size_t ny_row = row_y[dy];
                  for (int dx = 0; dx < 3; ++dx) {
                    if (dx == 1 && dy == 1)
                      continue;
                    const std::size_t neighbor =
                      ny_row + static_cast<std::size_t> (cols[dx]);
                    if (surface[neighbor] - elevations[neighbor] > dry_margin)
                      lowest_wet = std::min (lowest_wet, surface[neighbor]);
                  }
                }
                signed_surface[cell] =
                  std::isfinite (surface_elevation_value (lowest_wet))
                    ? std::min (lowest_wet, ground - dry_margin)
                    : surface[cell];
              }
            }
          });
        // Running water that steps diagonally from one wet cell to the next
        // passes between two dry ones, and read from their levels below their
        // banks the bilinear field pinches shut at the corner: a stream no
        // wider than a cell would be a string of pools. There both banks
        // stand their water just under their own ground instead, and the
        // stream crosses the corner as a thin sheet.
        const auto above_dry_margin = [&] (std::size_t cell) {
          return surface[cell] - elevations[cell] > dry_margin;
        };
        const auto running = [&] (std::size_t cell) {
          return above_dry_margin (cell) && flow_weight[cell] > no_discharge &&
                 !still[cell];
        };
        constexpr meters_t max_bank_lift = 0.8f * u::m;
        constexpr std::size_t rows_per_block = 64;
        const std::size_t block_count =
          (grid.height () + rows_per_block - 1) / rows_per_block;
        std::vector<std::vector<std::uint32_t>> block_lifts (block_count);
        parallel_for (
          block_count, 1, [&] (std::size_t b_begin, std::size_t b_end) {
            for (std::size_t block = b_begin; block < b_end; ++block) {
              const int z_begin = static_cast<int> (block * rows_per_block);
              const int z_end = std::min (height, z_begin + 64);
              auto& lifts = block_lifts[block];
              for (int z = z_begin; z < z_end; ++z) {
                const std::size_t row = static_cast<std::size_t> (z) * width;
                const std::size_t below_row =
                  static_cast<std::size_t> (z + 1 < height ? z + 1 : 0) * width;
                for (int x = 0; x < width; ++x) {
                  const std::size_t right =
                    static_cast<std::size_t> (x + 1 < width ? x + 1 : 0);
                  const std::size_t corner[4] = {
                    row + static_cast<std::size_t> (x),
                    row + right,
                    below_row + right,
                    below_row + static_cast<std::size_t> (x)
                  };
                  for (int diagonal = 0; diagonal < 2; ++diagonal) {
                    const std::size_t a = corner[diagonal];
                    const std::size_t b = corner[diagonal + 2];
                    const std::size_t c = corner[diagonal + 1];
                    const std::size_t d = corner[(diagonal + 3) % 4];
                    if (!running (a) || !running (b) || above_dry_margin (c) ||
                        above_dry_margin (d))
                      continue;
                    if (abs (meters_t (surface[a] - surface[b])) >
                        2.0f * max_bank_lift)
                      continue;
                    const SurfaceElevation mid =
                      halfway (surface[a], surface[b]);
                    const SurfaceElevation floor_wet =
                      std::min (surface[a], surface[b]);
                    for (const std::size_t bank : { c, d })
                      if (elevations[bank] <= mid + max_bank_lift &&
                          signed_surface[bank] >= floor_wet - max_bank_lift)
                        lifts.push_back (static_cast<std::uint32_t> (bank));
                  }
                }
              }
            }
          });
        for (const auto& lifts : block_lifts)
          for (const std::uint32_t bank : lifts)
            signed_surface[bank] =
              std::max (signed_surface[bank], elevations[bank] - dry_margin);
        surface = std::move (signed_surface);
      }

      WaterSheets finish (std::span<const velocity_t> flow) && {
        spatial::LargeVector<WaterVelocity> velocities (count);
        parallel_for (count, 16384, [&] (std::size_t begin, std::size_t end) {
          for (std::size_t cell = begin; cell < end; ++cell)
            velocities[cell] =
              velocity_value (flow[cell]) * water_velocity[u::m / u::s];
        });
        return WaterSheets (grid,
                            std::move (surface),
                            std::move (amplitude),
                            std::move (velocities));
      }
    };

    constexpr meters_t spill_head = 0.045f * u::m;
    constexpr meters_t minimum_thread_depth = 0.035f * u::m;

    // Sections borrow the sampled ground and water until all junctions agree.
    // Only running points survive into the raster passes.
    struct ReachSolver {
      WaterSurface& water;
      const FloodField& flood;
      const LakeCensus& census;
      const RiverNetwork& rivers;
      const WatercoursePaint& parameters;
      const TerrainDomain& grid = water.grid;
      const int width = static_cast<int> (grid.width ());
      const int height = static_cast<int> (grid.height ());
      const std::size_t count = grid.width () * grid.height ();
      const meters_t spacing_x = grid.spacing_x ();
      const meters_t spacing_z = grid.spacing_z ();
      const std::size_t body_count = census.domain ().size ();
      const std::span<const WaterBodyId> body_ids =
        census.membership ().values ();
      std::vector<std::uint8_t> body_permanent =
        std::vector<std::uint8_t> (body_count);
      std::vector<std::vector<RiverReachId>> upstream_reaches =
        std::vector<std::vector<RiverReachId>> (rivers.reaches.size ());
      std::vector<RiverReachId> outlet =
        std::vector<RiverReachId> (body_count, RiverReach::no_id);
      const SurfaceElevation unraised = nowhere_still;
      std::vector<SurfaceElevation> raised =
        std::vector<SurfaceElevation> (body_count, unraised);
      std::vector<std::vector<std::uint32_t>> members =
        std::vector<std::vector<std::uint32_t>> (body_count);
      spatial::LargeVector<std::uint32_t> reached =
        spatial::LargeVector<std::uint32_t> (count, 0);
      std::uint32_t reaching = 0;
      spatial::LargeVector<std::uint32_t> reach_mark =
        spatial::LargeVector<std::uint32_t> (count, 0);
      std::uint32_t reach_stamp = 0;
      RunningReaches reach_points = RunningReaches (rivers.reaches.size ());

      struct CrossSections {
        std::vector<SurfaceElevation> ground, still;
        std::vector<Section> sections;
      };

      std::vector<CrossSections> profiles =
        std::vector<CrossSections> (rivers.reaches.size ());
      const meters_t max_section_step =
        std::max (grid.period_x (), grid.period_z ()) > 40000.0f * u::m
          ? 4.0f * u::m
          : 1.0f * u::m;
      const meters_t section_step = std::clamp (
        0.4f * std::min (spacing_x, spacing_z), 0.5f * u::m, max_section_step);
      // Half the five metres a visible river begins at (river.hh).
      const int thread_samples =
        std::max (1,
                  static_cast<int> (std::lround (
                    (2.5f * u::m / section_step).numerical_value_in (one))));
      const int thalweg_reach =
        std::max (1,
                  static_cast<int> (std::lround (
                    (std::min (spacing_x, spacing_z) / section_step)
                      .numerical_value_in (one))));

      SurfaceElevation ground_at (int x, int z) const {
        return water.elevations[static_cast<std::size_t> (z) * width +
                                static_cast<std::size_t> (x)];
      }

      SurfaceElevation sample_ground (plan_position_t world) const {
        const float gx =
          wrap_coordinate ((x_of (world) / spacing_x).numerical_value_in (one),
                           static_cast<float> (width));
        const float gz =
          wrap_coordinate ((z_of (world) / spacing_z).numerical_value_in (one),
                           static_cast<float> (height));
        const int x0 = static_cast<int> (std::floor (gx));
        const int z0 = static_cast<int> (std::floor (gz));
        const int x1 = wrap_index (x0 + 1, width);
        const int z1 = wrap_index (z0 + 1, height);
        const auto tx = (gx - x0) * one;
        const auto tz = (gz - z0) * one;
        return lerp (lerp (ground_at (x0, z0), ground_at (x1, z0), tx),
                     lerp (ground_at (x0, z1), ground_at (x1, z1), tx),
                     tz);
      }

      std::size_t cell_at (plan_position_t world) const {
        const int x =
          wrap_index (static_cast<int> (std::lround (
                        (x_of (world) / spacing_x).numerical_value_in (one))),
                      width);
        const int z =
          wrap_index (static_cast<int> (std::lround (
                        (z_of (world) / spacing_z).numerical_value_in (one))),
                      height);
        return static_cast<std::size_t> (z) * width + x;
      }

      // A sheet-drawn body: its level is drawn to its whole shore, beyond any
      // stamp, so a river through it must raise all of it or none.
      bool sheet_drawn (WaterBodyId body) const {
        return census.domain ().contains (body) &&
               body_permanent[body.value] != 0;
      }

      void initialize_bodies () {
        std::vector<WaveAmplitude> body_wave (body_count,
                                              0.0f * wave_amplitude[one]);
        for (std::size_t idx = 0; idx < body_count; ++idx) {
          const WaterBody& record =
            census.water_body (census.domain ().index (idx));
          body_permanent[idx] =
            water_body_is_permanent (record, parameters.permanence) ? 1 : 0;
          body_wave[idx] = wave_factor (record.classification);
        }
        parallel_for (count, 16384, [&] (std::size_t begin, std::size_t end) {
          for (std::size_t cell = begin; cell < end; ++cell) {
            const bool is_ocean = flood.ocean[cell] != 0;
            const WaterBodyId body = body_ids[cell];
            const bool has_body = census.domain ().contains (body);
            water.amplitude[cell] = is_ocean   ? 1.0f * wave_amplitude[one]
                                    : has_body ? body_wave[body.value]
                                               : 0.0f * wave_amplitude[one];
            water.still[cell] =
              (is_ocean || (has_body && body_permanent[body.value] != 0)) ? 1
                                                                          : 0;
          }
        });
        for (std::size_t idx = 0; idx < body_count; ++idx) {
          const WaterBody& record =
            census.water_body (census.domain ().index (idx));
          if (!record.ocean_connected && body_permanent[idx] != 0)
            members[idx].reserve (count_value (record.cells));
        }
        for (std::size_t cell = 0; cell < count; ++cell) {
          if (flood.ocean[cell])
            continue;
          const WaterBodyId body = body_ids[cell];
          if (sheet_drawn (body))
            members[body.value].push_back (static_cast<std::uint32_t> (cell));
        }
      }

      std::vector<RiverReachId> order_reaches () {
        for (const RiverReach& reach : rivers.reaches)
          if (reach.downstream_reach != RiverReach::no_id)
            upstream_reaches[reach.downstream_reach].push_back (reach.id);
        // The reach a lake spills into.
        for (const RiverReach& reach : rivers.reaches)
          if (sheet_drawn (reach.upstream_body) &&
              outlet[census.domain ().offset (reach.upstream_body)] ==
                RiverReach::no_id)
            outlet[census.domain ().offset (reach.upstream_body)] = reach.id;

        // A river's surface is found from its mouth upward, so each reach
        // follows the one it runs into, or the one its lake spills into.
        std::vector<RiverReachId> mouth_first;
        mouth_first.reserve (rivers.reaches.size ());
        const auto below = [&] (const RiverReach& reach) {
          if (reach.downstream_reach != RiverReach::no_id)
            return reach.downstream_reach;
          if (!reach.downstream_ocean && sheet_drawn (reach.downstream_body))
            return outlet[census.domain ().offset (reach.downstream_body)];
          return RiverReach::no_id;
        };
        std::vector<std::uint8_t> listed (rivers.reaches.size (), 0);
        std::vector<RiverReachId> chain;
        for (const RiverReach& reach : rivers.reaches) {
          chain.clear ();
          for (RiverReachId id = reach.id;
               id != RiverReach::no_id && !listed[id];
               id = below (rivers.reaches[id])) {
            listed[id] = 1;
            chain.push_back (id);
          }
          mouth_first.insert (
            mouth_first.end (), chain.rbegin (), chain.rend ());
        }
        return mouth_first;
      }

      std::uint32_t mark_outlet_reach (const RiverReach& current,
                                       WaterBodyId body) {
        ++reach_stamp;
        const auto stamp_one = [&] (RiverReachId id) {
          if (id == RiverReach::no_id)
            return;
          for (const CellIndex cell : rivers.reaches[id].cells)
            reach_mark[cell.value] = reach_stamp;
          for (const Waterfall& fall : rivers.waterfalls)
            if (fall.reach_id == id)
              reach_mark[fall.foot_cell.value] = 0;
        };
        stamp_one (current.id);
        stamp_one (current.downstream_reach);
        if (census.domain ().contains (body))
          stamp_one (outlet[census.domain ().offset (body)]);
        return reach_stamp;
      }

      // Where a river leaves a lake or runs through a pool, the body stands
      // above the level it would only just spill at, by the head its outflow
      // needs. The river's own profile says how high its channel would hold
      // the body; but a rim may be low elsewhere too, and water that high
      // would pour over it there as well. So the rising water is followed
      // out over the shore, a pour height for every place it reaches, and
      // wherever such a place away from the river's channel looks down on
      // ground beyond the body it is a weir, passing water at the critical
      // pace. The body stands at the level where the channel and the weirs
      // together pass the outflow.
      // Stands BODY at the level it passes DISCHARGE at, no higher than HELD,
      // the level the river's channel would hold it to alone; paints it and
      // the shore it rises over, and returns the level. The channel is the
      // rim within CHANNEL of the body's spill.
      SurfaceElevation settle (WaterBodyId body,
                               SurfaceElevation held,
                               discharge_t discharge,
                               meters_t channel,
                               std::uint32_t outlet_stamp) {
        // What a weir a cell wide passes per metre^(3/2) of head over it.
        const auto weir_pace =
          critical_pace (parameters) * std::min (spacing_x, spacing_z);
        using weir_head_t = quantity<pow<3, 2> (mp_units::si::metre), float>;
        const WaterBody& record = census.water_body (body);
        const SurfaceElevation spilled =
          surface_elevation_point (record.surface_level);
        const SurfaceElevation least = spilled + spill_head;
        if (!(held > least))
          return least;
        const auto within_channel = [&] (int x, int z) {
          if (record.spill_cell == WaterBody::no_cell)
            return false;
          const meters_t away_x = minimum_image_delta (
            static_cast<float> (x -
                                static_cast<int> (record.spill_cell % width)) *
              spacing_x,
            static_cast<float> (width) * spacing_x);
          const meters_t away_z = minimum_image_delta (
            static_cast<float> (z -
                                static_cast<int> (record.spill_cell / width)) *
              spacing_z,
            static_cast<float> (height) * spacing_z);
          return away_x * away_x + away_z * away_z <= channel * channel;
        };
        struct Reached {
          SurfaceElevation pour;
          std::uint32_t cell;
          bool operator> (const Reached& other) const {
            return pour != other.pour ? pour > other.pour : cell > other.cell;
          }
        };
        std::vector<Reached> rising;
        std::vector<Reached> shore;
        std::vector<SurfaceElevation> weirs;
        SurfaceElevation rim_ceiling = held;
        ++reaching;
        for (const std::uint32_t cell :
             members[census.domain ().offset (body)]) {
          reached[cell] = reaching;
          rising.push_back ({ spilled, cell });
        }
        std::ranges::make_heap (rising, std::greater<> ());
        while (!rising.empty ()) {
          std::ranges::pop_heap (rising, std::greater<> ());
          const Reached here = rising.back ();
          rising.pop_back ();
          if (here.pour >= rim_ceiling)
            break;
          const int z = static_cast<int> (here.cell / width);
          const int x =
            static_cast<int> (here.cell - static_cast<std::size_t> (z) * width);
          const bool in_channel = within_channel (x, z);
          const bool inside = x > 0 && x + 1 < width && z > 0 && z + 1 < height;
          bool weir = false;
          for (int dz = -1; dz <= 1; ++dz) {
            const int nz = inside ? z + dz : wrap_index (z + dz, height);
            const std::size_t nz_row = static_cast<std::size_t> (nz) * width;
            for (int dx = -1; dx <= 1; ++dx) {
              const int nx = inside ? x + dx : wrap_index (x + dx, width);
              const std::uint32_t next =
                static_cast<std::uint32_t> (nz_row + nx);
              if (reached[next] == reaching)
                continue;
              const SurfaceElevation ground = water.elevations[next];
              // Lower than the body ever stood and yet outside it: the far
              // side of its rim. Only the body's own outlet reach (or a
              // gentle sill right beside it) continues into the channel; any
              // other drop caps the rise so water never perches over a cliff
              // rim or dry pit.
              if (ground < spilled - 1e-4f * u::m) {
                const bool outlet_cell =
                  in_channel && (reach_mark[next] == outlet_stamp ||
                                 here.pour - ground <= 0.5f * u::m);
                if (!outlet_cell) {
                  weir = true;
                  rim_ceiling = std::min (rim_ceiling, here.pour);
                }
                continue;
              }
              const SurfaceElevation pour = std::max (here.pour, ground);
              if (pour >= rim_ceiling)
                continue;
              reached[next] = reaching;
              shore.push_back ({ pour, next });
              rising.push_back ({ pour, next });
              std::ranges::push_heap (rising, std::greater<> ());
            }
          }
          if (weir)
            weirs.push_back (here.pour);
        }
        // The channel's share falls off as the square of its stage, between
        // a notch's and a broad sill's.
        const auto passes = [&] (SurfaceElevation level) {
          const auto risen = (level - spilled) / (held - spilled);
          weir_head_t carried = 0.0f * pow<3, 2> (u::m);
          for (const SurfaceElevation crest : weirs)
            if (level > crest) {
              const meters_t over (level - crest);
              carried += over * sqrt (over);
            }
          return discharge * risen * risen + carried * weir_pace >= discharge;
        };
        SurfaceElevation stands = std::min (held, rim_ceiling);
        if (!weirs.empty () && stands > spilled) {
          SurfaceElevation low = spilled;
          for (int step = 0; step < 16; ++step) {
            const SurfaceElevation middle = halfway (low, stands);
            (passes (middle) ? stands : low) = middle;
          }
        }
        stands = std::min (std::max (stands, least), rim_ceiling);
        for (const std::uint32_t cell : members[census.domain ().offset (body)])
          water.surface[cell] = std::max (water.surface[cell], stands);
        for (const Reached& place : shore)
          if (place.pour < stands && water.surface[place.cell] < stands) {
            water.surface[place.cell] = stands;
            water.amplitude[place.cell] = wave_factor (record.classification);
            water.still[place.cell] = 1;
          }
        return stands;
      }

      // The spate's share a river carries, through a catchment.
      discharge_t carried (const RiverAlignmentPoint& point) const {
        return discharge_t (parameters.flow *
                            river_discharge (point.contributing_area));
      }

      struct Profile {
        std::vector<discharge_t> discharge;
        std::vector<SurfaceElevation> bed, thread;
        std::vector<WaterBodyId> body;
      };

      Profile sample_sections (const RiverReach& reach) {
        const auto& points = reach.alignment.points;
        const std::size_t length = points.size ();
        // The valley across each point: as far as its water may spread, and
        // as far again and more for what a pit or a sill holds beyond that.
        std::vector<std::size_t> first (length + 1, 0);
        std::vector<int> spread_samples (length);
        std::vector<int> reach_samples (length);
        for (std::size_t point = 0; point < length; ++point) {
          const meters_t river = river_width (points[point].contributing_area);
          const meters_t spread =
            meters_t (0.5f * parameters.spread * river) + 1.5f * u::m;
          spread_samples[point] = static_cast<int> (
            std::ceil ((spread / section_step).numerical_value_in (one)));
          reach_samples[point] = static_cast<int> (
            std::ceil (((2.0f * spread + 12.0f * u::m) / section_step)
                         .numerical_value_in (one)));
          first[point + 1] = first[point] + 2 * reach_samples[point] + 1;
        }
        auto& [ground_samples, still_samples, sections] = profiles[reach.id];
        ground_samples.resize (first[length]);
        still_samples.assign (first[length], unraised);
        sections.resize (length);
        Profile samples;
        auto& [discharge, bed, thread, body] = samples;
        discharge.resize (length);
        bed.resize (length);
        thread.resize (length);
        body.assign (length, no_water_body);
        parallel_for (length, 64, [&] (std::size_t p_begin, std::size_t p_end) {
          for (std::size_t point = p_begin; point < p_end; ++point) {
            const RiverAlignmentPoint& center = points[point];
            const RiverAlignmentPoint& before =
              points[point ? point - 1 : point];
            const RiverAlignmentPoint& after =
              points[point + 1 < length ? point + 1 : point];
            const plan_displacement_t run_way = after.place - before.place;
            const meters_t run = hypot (run_way);
            const plan_direction_t tangent =
              run > 1e-5f * u::m ? plan_unit_direction (plan_value (run_way) /
                                                        meters_value (run))
                                 : plan_unit_direction (Vec2 (0.0f, 1.0f));
            const plan_direction_t across_way = plan_unit_direction (
              Vec2 (-plan_value (tangent).z (), plan_value (tangent).x ()));
            const int reach_n = reach_samples[point];
            const std::span<SurfaceElevation> across (
              ground_samples.data () + first[point], 2 * reach_n + 1);
            for (int sample = -reach_n; sample <= reach_n; ++sample) {
              const meters_t offset =
                static_cast<float> (sample) * section_step;
              const plan_position_t world =
                center.place + along (across_way, offset);
              across[sample + reach_n] = sample_ground (world);
              const std::size_t cell = cell_at (world);
              if (water.still[cell])
                still_samples[first[point] + sample + reach_n] =
                  water.surface[cell];
            }
            int thalweg = reach_n;
            const int search = std::min (thalweg_reach, spread_samples[point]);
            for (int sample = reach_n - search; sample <= reach_n + search;
                 ++sample)
              if (across[sample] < across[thalweg])
                thalweg = sample;
            sections[point] = {
              .ground = across,
              .still = std::span<const SurfaceElevation> (still_samples)
                         .subspan (first[point], 2 * reach_n + 1),
              .step = section_step,
              .centre = reach_n,
              .thalweg = thalweg,
              .spread = spread_samples[point]
            };
            bed[point] = across[thalweg];
            // A river is at least a thread wide enough to see: the stage that
            // wets the visible width about its thalweg, though in a cleft too
            // narrow for that no deeper than a wader's knee.
            thread[point] = std::clamp (
              std::min (
                across[std::max (0, thalweg - thread_samples)],
                across[std::min (2 * reach_n, thalweg + thread_samples)]) -
                0.08f * u::m,
              bed[point] + minimum_thread_depth,
              bed[point] + 0.35f * u::m);
            discharge[point] = carried (center);
            if (center.standing_water > 0.0f * proportion[one] ||
                center.pooled > 0.25f * proportion[one])
              body[point] = body_ids[cell_at (center.place)];
          }
        });
        return samples;
      }

      std::vector<SurfaceElevation> solve_levels (const RiverReach& reach,
                                                  const Profile& samples) {
        const auto& points = reach.alignment.points;
        const std::size_t length = points.size ();
        const auto& [discharge, bed, thread, body] = samples;
        const auto& sections = profiles[reach.id].sections;
        // The levels, from the mouth upward. Each stands at the stage its
        // discharge needs over the water below; then a floor too flat to
        // hold that lets it go, a pit keeps its fill, the bed stays wet, and
        // water never stands lower than the water it runs into. The sea,
        // and a lake the river ends in, it meets at their own level. The
        // lake it leaves, and a pool on its way, stand where it holds them
        // until their rims have had their say; then it meets those too, and
        // below one starts no higher than it stands.
        std::vector<SurfaceElevation> level (length);
        std::vector<std::uint8_t> met (length);
        const bool joins = reach.downstream_reach != RiverReach::no_id &&
                           !reach_points[reach.downstream_reach].empty ();
        // A reach born at a lake begins in it: the points before its first
        // wholly dry one.
        std::size_t leaving_points = 0;
        if (sheet_drawn (reach.upstream_body))
          while (leaving_points < length &&
                 points[leaving_points].standing_water > 0.0f * proportion[one])
            ++leaving_points;
        const auto holds = [&] (std::size_t point) {
          return sheet_drawn (body[point]) &&
                 (points[point].pooled > 0.25f * proportion[one] ||
                  (point < leaving_points &&
                   body[point] == reach.upstream_body));
        };
        const auto sweep = [&] {
          std::ranges::fill (met, 0);
          for (std::size_t point = length; point-- > 0;) {
            const RiverAlignmentPoint& center = points[point];
            const bool sheet = sheet_drawn (body[point]);
            const SurfaceElevation stands =
              sheet ? raised[census.domain ().offset (body[point])] : unraised;
            const bool leaving = point < leaving_points;
            // The level the alignment found standing water at.
            const SurfaceElevation found = center.water_level;
            SurfaceElevation still_level = found + spill_head;
            if (stands != unraised)
              still_level = std::max (found, stands);
            if (stands != unraised
                  ? holds (point) ||
                      center.standing_water >= 0.5f * proportion[one]
                  : center.standing_water >= 0.5f * proportion[one] &&
                      !leaving) {
              level[point] = still_level;
              met[point] = 1;
              continue;
            }
            const bool last = point + 1 == length;
            if (last && joins) {
              level[point] =
                reach_points[reach.downstream_reach].front ().level;
              continue;
            }
            const Section& section = sections[point];
            SurfaceElevation stood =
              last ? stage (section,
                            discharge[point],
                            section.ground[section.thalweg],
                            no_length,
                            parameters)
                   : stage (
                       section,
                       discharge[point],
                       level[point + 1],
                       std::max (0.25f * u::m,
                                 points[point + 1].distance - center.distance),
                       parameters);
            if (!sheet && !leaving) {
              const Wetted water = wetted (section, stood);
              // Water that reaches lower still water across its section
              // has no bank there to stand against: it runs off into it.
              if (water.drains < stood)
                stood = water.drains + spill_head;
              if (water.open_left)
                stood =
                  std::min (stood,
                            section.ground[section.centre - section.spread] -
                              0.08f * u::m);
              if (water.open_right)
                stood =
                  std::min (stood,
                            section.ground[section.centre + section.spread] -
                              0.08f * u::m);
            }
            if (center.pooled > 0.25f * proportion[one] || leaving)
              stood = std::max (stood, found + spill_head);
            stood = std::max (stood, thread[point]);
            if (!last)
              stood = std::max (stood, level[point + 1]);
            level[point] =
              leaving
                ? stood
                : lerp (stood,
                        still_level,
                        smoothstep (
                          0.0f,
                          1.0f,
                          center.standing_water.numerical_value_in (one)) *
                          blend_weight[one]);
          }
          for (std::size_t point = 1; point < length; ++point)
            if (met[point - 1] && !met[point] &&
                level[point] > level[point - 1]) {
              level[point] =
                std::max (level[point - 1], bed[point] + minimum_thread_depth);
              met[point] = level[point] <= level[point - 1];
            }
        };
        sweep ();
        bool settled = false;
        for (std::size_t point = length; point-- > 0;) {
          if (!holds (point))
            continue;
          SurfaceElevation& stands =
            raised[census.domain ().offset (body[point])];
          if (stands != unraised)
            continue;
          const std::uint32_t outlet_stamp =
            mark_outlet_reach (reach, body[point]);
          // The river holds the body to its lowest level across it, which
          // is where it leaves: the first of its points from below.
          stands = settle (body[point],
                           level[point],
                           discharge[point],
                           1.5f * static_cast<float> (sections[point].spread) *
                             section_step,
                           outlet_stamp);
          settled = true;
        }
        if (settled)
          sweep ();
        // A body whose rim holds it lower than the river's channel would
        // sends the rest of its water another way, and the channel below
        // stands no higher than the body: on down the river until its own
        // profile has fallen under that.
        if (joins && met[length - 1] &&
            level[length - 1] <
              reach_points[reach.downstream_reach].front ().level) {
          const SurfaceElevation ceiling = level[length - 1];
          bool higher = true;
          for (RiverReachId next = reach.downstream_reach;
               higher && next != RiverReach::no_id;
               next = rivers.reaches[next].downstream_reach) {
            auto& below = reach_points[next];
            const auto& ground = profiles[next].sections;
            for (std::size_t point = 0; higher && point < below.size ();
                 ++point) {
              higher = below[point].level > ceiling;
              if (higher)
                below[point].level =
                  std::max (ceiling,
                            ground[point].ground[ground[point].thalweg] +
                              minimum_thread_depth);
            }
          }
        }
        return level;
      }

      void prepare_reach (const RiverReach& reach) {
        const auto& points = reach.alignment.points;
        const std::size_t length = points.size ();
        auto& prepared = reach_points[reach.id];
        if (length == 0)
          return;
        const auto samples = sample_sections (reach);
        const auto level = solve_levels (reach, samples);
        const bool fade_source =
          upstream_reaches[reach.id].empty () &&
          points.front ().standing_water < 0.99f * proportion[one];
        const meters_t source_width =
          river_width (points.front ().contributing_area);
        const meters_t source_length =
          std::max (14.0f * u::m, 3.0f * source_width);
        prepared.reserve (length);
        for (std::size_t point = 0; point < length; ++point) {
          const RiverAlignmentPoint& center = points[point];
          const SurfaceElevation ground = samples.bed[point];
          const proportion_t source_profile =
            fade_source ? band (0.0f * u::m, source_length, center.distance)
                        : 1.0f * proportion[one];
          prepared.push_back (
            { .at = center.place,
              .level =
                ground + 0.01f * u::m +
                meters_t (source_profile *
                          meters_t (level[point] - ground - 0.01f * u::m)),
              .left = no_length,
              .right = no_length,
              .depth = no_length,
              .pace = pace_t {},
              .grade = 0.0f * grade[one],
              .discharge = samples.discharge[point],
              .waterfall = center.waterfall,
              .source_profile = source_profile,
              .standing_water = center.standing_water });
        }
        // The running surface is a monotone downstream profile. Raise the
        // upstream sample over a shoulder; never lower downstream water into
        // the terrain to manufacture that monotonicity.
        for (std::size_t point = prepared.size (); point > 1; --point)
          prepared[point - 2].level =
            std::max (prepared[point - 2].level, prepared[point - 1].level);
      }

      void join_confluences () {
        // A confluence owns one level. Tributaries and the trunk meet at the
        // highest of their independently sampled sections, avoiding a crack
        // without assigning a junction polygon to any reach.
        for (const RiverReach& downstream : rivers.reaches) {
          if (reach_points[downstream.id].empty () ||
              upstream_reaches[downstream.id].empty ())
            continue;
          SurfaceElevation junction_level =
            reach_points[downstream.id].front ().level;
          for (RiverReachId upstream : upstream_reaches[downstream.id])
            if (!reach_points[upstream].empty ())
              junction_level =
                std::max (junction_level, reach_points[upstream].back ().level);
          reach_points[downstream.id].front ().level = junction_level;
          for (RiverReachId upstream : upstream_reaches[downstream.id])
            if (!reach_points[upstream].empty ())
              reach_points[upstream].back ().level = junction_level;
        }
      }

      // With the levels final, read what each section holds: how far the
      // water reaches, the pace that passes the discharge through it, and the
      // grade its surface falls at.
      void read_sections () {
        MOPPE_PROFILE_ZONE ("watercourse.read_running_sections");
        const pace_t steepest = critical_pace (parameters);
        parallel_for (
          rivers.reaches.size (),
          1,
          [&] (std::size_t r_begin, std::size_t r_end) {
            for (std::size_t ri = r_begin; ri < r_end; ++ri) {
              const RiverReach& reach = rivers.reaches[ri];
              auto& prepared = reach_points[reach.id];
              const auto& points = reach.alignment.points;
              const auto& sections = profiles[reach.id].sections;
              const std::size_t length = prepared.size ();
              for (std::size_t point = 0; point < length; ++point) {
                RunningPoint& running = prepared[point];
                Wetted water = wetted (sections[point], running.level);
                // Water with no bank to hold it is not standing there: it is
                // the river only as far as a river spreads.
                if (water.unbanked) {
                  Section within = sections[point];
                  const int margin = within.centre - within.spread;
                  within.ground =
                    within.ground.subspan (margin, 2 * within.spread + 1);
                  within.still =
                    within.still.subspan (margin, 2 * within.spread + 1);
                  within.centre -= margin;
                  within.thalweg -= margin;
                  water = wetted (within, running.level);
                }
                const discharge_t discharge = carried (points[point]);
                running.left = water.left;
                running.right = water.right;
                // In a lake or the sea the river is a current, not a surface:
                // it keeps the width it came with.
                if (points[point].standing_water >= 0.5f * proportion[one]) {
                  const meters_t spread =
                    static_cast<float> (sections[point].spread) *
                    sections[point].step;
                  running.left = std::min (running.left, spread);
                  running.right = std::min (running.right, spread);
                }
                // How deep a stamped cell may stand over its ground: a modest
                // margin over the section's own thalweg depth (bounded by
                // depth_limit) so stamps never bridge a cliff or lower valley,
                // while pooled basins keep their full pit depth.
                running.depth = points[point].pooled > 0.25f * proportion[one]
                                  ? water.deepest + 0.5f * u::m
                                  : std::min (parameters.depth_limit,
                                              water.deepest + 0.75f * u::m);
                running.pace =
                  water.conveyance > 0.0f * pow<5, 2> (u::m)
                    ? std::min (pace_t (discharge / water.conveyance), steepest)
                    : steepest;
                const std::size_t above = point >= 2 ? point - 2 : 0;
                const std::size_t below = std::min (point + 2, length - 1);
                const meters_t run =
                  points[below].distance - points[above].distance;
                running.grade =
                  run > 0.25f * u::m
                    ? std::clamp (grade_t ((prepared[above].level -
                                            prepared[below].level) /
                                           run),
                                  0.0f * grade[one],
                                  2.0f * grade[one])
                    : 0.0f * grade[one];
              }
              // A stamp covers the widest water near it, so a section that
              // opens into a hollow is covered from the narrower ones beside it
              // too.
              std::vector<std::array<meters_t, 2>> wet (length);
              for (std::size_t point = 0; point < length; ++point)
                wet[point] = { prepared[point].left, prepared[point].right };
              for (std::size_t point = 0; point < length; ++point) {
                std::array<meters_t, 2> widest { no_length, no_length };
                for (std::size_t other = point >= 3 ? point - 3 : 0;
                     other < std::min (point + 4, length);
                     ++other) {
                  widest[0] = std::max (widest[0], wet[other][0]);
                  widest[1] = std::max (widest[1], wet[other][1]);
                }
                prepared[point].left =
                  meters_t (widest[0] * prepared[point].source_profile);
                prepared[point].right =
                  meters_t (widest[1] * prepared[point].source_profile);
              }
            }
          });
      }

      RunningReaches solve () && {
        initialize_bodies ();
        {
          MOPPE_PROFILE_ZONE ("watercourse.prepare_running_surface");
          for (const RiverReachId id : order_reaches ())
            prepare_reach (rivers.reaches[id]);
        }
        join_confluences ();
        read_sections ();
        return std::move (reach_points);
      }
    };
  }
  // The final drawdown to a lake or the sea can leave only centimetres
  // over a sill. Cut below the settled sheet, never raising its stage.
  bool clear_river_bed (std::span<SurfaceElevation> bed,
                        const WaterSheets& water,
                        const DrainageGraph& drainage,
                        const RiverNetwork& rivers) {
    const auto& level = spatial::get<surface_elevation> (water);
    const int width = water.domain ().width ();
    const int height = water.domain ().height ();
    // A diagonal crossing blends two wet samples with two dry corners.
    // Aim for 40 cm at the midpoint even on these narrow crossings.
    constexpr meters_t clearance = 0.8f * u::m;
    bool changed = false;
    for (const auto& reach : rivers.reaches) {
      for (const auto cell : reach.cells) {
        const auto i = cell.value;
        if (drainage.contributing_area_at (i) < navigable_throat_area ||
            level[i] <= bed[i])
          continue;
        const int x = i % width, z = i / width;
        // Include the wet shelf just inside the mouth, but not another
        // pool across a drop or the exposed gravel along the bank.
        for (int dz = -1; dz <= 1; ++dz)
          for (int dx = -1; dx <= 1; ++dx) {
            const auto j = std::size_t (wrap_index (z + dz, height)) * width +
                           wrap_index (x + dx, width);
            if (abs (level[j] - level[i]) > clearance || level[j] <= bed[j] ||
                bed[j] <= level[j] - clearance)
              continue;
            bed[j] = level[j] - clearance;
            changed = true;
          }
      }
    }
    return changed;
  }

  bool clear_lake_outlets (std::span<SurfaceElevation> bed,
                           WaterSheets& water,
                           const FloodField& flood,
                           const LakeCensus& lakes,
                           const DrainageGraph& drainage,
                           const RiverNetwork& rivers) {
    // Reach cells stop at pools. Follow the actual spill route across
    // them, including the first shelf in the sea. Leave closed basins
    // and lakes with no river alone.
    if (!flood.has_ocean)
      return false;
    auto& level = spatial::get<surface_elevation> (water);
    const auto stage = flood.water_levels ();
    const auto& grid = water.domain ();
    std::vector<bool> visited (bed.size ());
    std::vector<bool> connected (lakes.water_bodies ().size ());
    std::vector<CellIndex> channel;
    constexpr auto depth = 1.2f * u::m;
    bool changed = false;
    const auto cut = [&] (std::size_t i, meters_t clearance) {
      if (bed[i] > level[i] - clearance) {
        bed[i] = level[i] - clearance;
        changed = true;
      }
    };
    // A cliff one sample away can close the inside of a bend within a
    // metre of the centre. Leave a dry lip beside the wet shoulder.
    const auto bank = [&] (std::size_t i) {
      grid.visit_neighbourhood (grid.index (i), [&] (TerrainIndex at, auto) {
        const auto j = grid.offset (at);
        if (level[j] <= bed[j] && bed[j] > level[i] + .5f * u::m) {
          level[j] = level[i];
          cut (j, -.5f * u::m);
        }
      });
    };
    // A shallow delta can run well past the last flowing sample.
    const auto apron = [&] (CellIndex centre) {
      const auto radius = std::min (
        12, int (std::ceil (scalar_value (150.f * u::m / grid.spacing_x ()))));
      for (int z = -radius; z <= radius; ++z)
        for (int x = -radius; x <= radius; ++x) {
          if (x * x + z * z > radius * radius)
            continue;
          const CellIndex j { static_cast<std::uint32_t> (
            grid.offset (grid.shifted (grid.index (centre), x, z))) };
          if (!flood.ocean[j])
            continue;
          if (stage[j] >= bed[j]) {
            level[j] = std::max (level[j], stage[j]);
            cut (j, .85f * u::m);
            bank (j.value);
          }
        }
    };
    for (const auto& reach : rivers.reaches) {
      if (reach.upstream_body == no_water_body)
        continue;
      const auto& lake = lakes.water_body (reach.upstream_body);
      if (lake.channel_like || lake.classification != WaterBodyClass::Lake)
        continue;
      auto i = lake.outlet_cell;
      if (i == no_cell)
        continue;
      connected[lake.id.value] = true;
      const auto first = channel.size ();
      while (i != no_cell && !visited[i]) {
        visited[i] = true;
        channel.push_back (i);
        // A signed dry bank is not a water level. At a break in the
        // painted thread use the flood's spill elevation instead.
        if (level[i] <= bed[i])
          level[i] = stage[i];
        if (flood.ocean[i])
          break;
        i = drainage.receiver[i];
      }
      // Spread abrupt drops over the approach. Work back from the
      // mouth or the already graded trunk. Keep lake levels fixed.
      const auto rise = .14f * grid.spacing_x ();
      for (auto n = channel.size (); n > first; --n) {
        const auto cell = channel[n - 1], down = drainage.receiver[cell];
        const auto body = lakes.body_at (cell);
        if (!flood.ocean[cell] && down != no_cell &&
            (body == no_water_body ||
             lakes.water_body (body).classification != WaterBodyClass::Lake))
          level[cell] = std::min (level[cell], level[down] + rise);
        cut (cell, depth);
      }
    }
    // A sill can separate the landing from the outlet even inside a
    // single lake. Keep the census shoreline and the deep bed intact.
    for (std::size_t i = 0; i < bed.size (); ++i) {
      const auto body = lakes.body_at (CellIndex { std::uint32_t (i) });
      if (body != no_water_body && connected[body.value] &&
          stage[i] >= bed[i]) {
        level[i] = std::max (level[i], stage[i]);
        cut (i, .85f * u::m);
      }
    }
    // At a diagonal crossing the sampler gives half the weight to the
    // two banks. Cut those corners at the halfway stage, even on a
    // steep reach. Otherwise two deep soundings can hide a dry sill.
    for (auto i : channel) {
      const auto j = drainage.receiver[i];
      if (flood.ocean[i] || j == no_cell)
        continue;
      const auto [x, z] = grid.index (i);
      const auto [a, b] = grid.index (j);
      if (x == a || z == b)
        continue;
      for (auto k : { grid.offset ({ x, b }), grid.offset ({ a, z }) }) {
        if (visited[k])
          continue;
        if (level[k] <= bed[k])
          level[k] = level[i] + .5f * (level[j] - level[i]);
        cut (k, .85f * u::m);
      }
    }
    // Widen low banks for the hull's swing on bends.
    for (auto i : channel) {
      if (flood.ocean[i])
        apron (i);
      bank (i.value);
      grid.visit_neighbourhood (grid.index (i), [&] (TerrainIndex at, auto) {
        const auto j = grid.offset (at);
        if (visited[j])
          return;
        if (abs (stage[j] - stage[i]) <= 2.f * u::m) {
          if (level[j] <= bed[j])
            level[j] = std::min (bed[j], level[i]);
          cut (j, .7f * u::m);
        }
        if (level[j] > bed[j])
          bank (j);
      });
    }
    return changed;
  }

  WaterSheets
  detail::paint_watercourses (const TerrainDomain& terrain_domain,
                              std::span<const SurfaceElevation> elevations,
                              const FloodField& flood,
                              const LakeCensus& census,
                              const DrainageGraph& drainage,
                              const RiverNetwork& rivers,
                              const WatercoursePaint& parameters) {
    MOPPE_PROFILE_ZONE ("paint_watercourses");
    const TerrainDomain& grid = flood.domain ();
    if (terrain_domain != grid)
      throw std::invalid_argument (
        "watercourse terrain does not match hydrology");
    const std::size_t count = grid.width () * grid.height ();
    if (census.cell_count () != count || drainage.receiver.size () != count)
      throw std::invalid_argument (
        "watercourse painting inputs do not share a grid");
    // Standing bodies establish the first surface. Running alignments are
    // painted into this same field below; the renderer's exact cell clipper
    // turns the signed field into geometry without reach seams or dry-corner
    // flaps.
    ElevationMap permanent =
      permanent_water_surface (flood, census, parameters.permanence);
    WaterSurface water {
      grid, elevations, std::move (spatial::get<surface_elevation> (permanent))
    };
    auto reaches =
      ReachSolver { water, flood, census, rivers, parameters }.solve ();
    Currents currents { count };
    water.stamp_reaches (reaches, rivers, parameters, currents);
    water.clamp_unbanked_rims ();
    water.draw_down_to_still_water ();
    auto flow = water.current_velocity (currents, parameters);
    water.spill_over_lips (flow);
    water.sign_shoreline (currents.flow_weight);
    return std::move (water).finish (flow);
  }
}
