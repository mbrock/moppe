#include <moppe/correct_math.hh>
#include <moppe/terrain/trail.hh>

#include <moppe/parallel.hh>
#include <moppe/profile.hh>
#include <moppe/terrain/drainage.hh>
#include <moppe/terrain/flood.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <exception>
#include <limits>
#include <numbers>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace moppe::terrain {
  namespace {
    using planning_score_t = quantity<planning_score[one], float>;

    // The plain number behind a dimensionless value, for std::lerp, the
    // correctly rounded functions, and lattice arithmetic.
    template <Quantity Q>
    float in_one (Q value) {
      return value.numerical_value_in (one);
    }

    // An elevation difference as a plain length, to weigh against distances.
    meters_t as_length (ElevationChange change) {
      return quantity_cast<isq::length> (change);
    }

    // The rise of a path over its run.
    grade_t grade_of (ElevationChange rise, meters_t run) {
      return quantity_cast<grade> (quantity_cast<isq::height> (rise) / run);
    }

    // The height a grade climbs over a run.
    ElevationChange rise_over (grade_t slope, meters_t run) {
      return meters_t (quantity_cast<isq::length> (slope * run));
    }

    ElevationChange elevation_change (float metres) {
      return metres * surface_elevation[u::m];
    }

    SurfaceElevation elevation_between (SurfaceElevation from,
                                        SurfaceElevation to,
                                        blend_weight_t t) {
      return surface_elevation_point (std::lerp (surface_elevation_value (from),
                                                 surface_elevation_value (to),
                                                 in_one (t)) *
                                      u::m);
    }

    blend_weight_t
    shoulder_ramp (meters_t distance, meters_t half_width, meters_t blend) {
      if (distance <= half_width)
        return 1.0f * blend_weight[one];
      if (blend <= 0.0f * u::m)
        return 0.0f * blend_weight[one];
      const magnitude_t ratio = (distance - half_width) / blend;
      const magnitude_t t = std::min (ratio, 1.0f * one);
      const magnitude_t smooth = t * t * (3.0f * one - 2.0f * t);
      return quantity_cast<blend_weight> (1.0f * one - smooth);
    }

    // How far apart two alignment points are, measured as cr::hypot.
    meters_t distance (const plan_position_t& a, const plan_position_t& b) {
      return moppe::hypot (a - b);
    }

    plan_extent_t period_of (const TerrainDomain& grid) {
      return plan_extent (grid.period_x (), grid.period_z ());
    }

    plan_position_t alignment_closure (const TrailAlignment& alignment,
                                       const TerrainDomain& grid) {
      if (alignment.points.empty ())
        return plan_position (0.0f, 0.0f);
      return nearest_image (
        alignment.points.front (), alignment.points.back (), period_of (grid));
    }

    struct AlignmentRaster {
      std::vector<meters_t> distance;
      std::vector<meters_t> signed_distance;
      std::vector<std::size_t> segment;
      std::vector<blend_weight_t> segment_t;
    };

    AlignmentRaster rasterize_alignment (const TerrainDomain& grid,
                                         const TrailAlignment& alignment,
                                         meters_t radius) {
      const int width = static_cast<int> (grid.width ());
      const int height = static_cast<int> (grid.height ());
      const std::size_t count = grid.width () * grid.height ();
      const std::size_t no_segment = alignment.points.size ();
      const meters_t spacing_x = grid.spacing_x ();
      const meters_t spacing_z = grid.spacing_z ();
      AlignmentRaster result {
        .distance = std::vector<meters_t> (
          count, std::numeric_limits<float>::infinity () * u::m),
        .signed_distance = std::vector<meters_t> (count, 0.0f * u::m),
        .segment = std::vector<std::size_t> (count, no_segment),
        .segment_t =
          std::vector<blend_weight_t> (count, 0.0f * blend_weight[one])
      };
      if (alignment.points.size () < 2)
        return result;

      const square_meters_t loose_radius2 = radius * radius * 1.001f;
      const plan_position_t closure = alignment_closure (alignment, grid);
      for (std::size_t segment = 0; segment < alignment.points.size ();
           ++segment) {
        const plan_position_t a = alignment.points[segment];
        const plan_position_t b = segment + 1 < alignment.points.size ()
                                    ? alignment.points[segment + 1]
                                    : closure;
        const plan_displacement_t ab = b - a;
        const meters_t ab_x = x_of (ab);
        const meters_t ab_z = z_of (ab);
        const square_meters_t length2 = ab_x * ab_x + ab_z * ab_z;
        if (length2 <= 1e-8f * u::m * u::m)
          continue;
        const int min_x = static_cast<int> (std::floor (
          in_one ((std::min (x_of (a), x_of (b)) - radius) / spacing_x)));
        const int max_x = static_cast<int> (std::ceil (
          in_one ((std::max (x_of (a), x_of (b)) + radius) / spacing_x)));
        const int min_y = static_cast<int> (std::floor (
          in_one ((std::min (z_of (a), z_of (b)) - radius) / spacing_z)));
        const int max_y = static_cast<int> (std::ceil (
          in_one ((std::max (z_of (a), z_of (b)) + radius) / spacing_z)));
        for (int unwrapped_y = min_y; unwrapped_y <= max_y; ++unwrapped_y) {
          const int y = wrap_index (unwrapped_y, height);
          const std::size_t row_offset = static_cast<std::size_t> (y) * width;
          const meters_t point_z = static_cast<float> (unwrapped_y) * spacing_z;
          for (int unwrapped_x = min_x; unwrapped_x <= max_x; ++unwrapped_x) {
            const plan_position_t point = plan_position (
              static_cast<float> (unwrapped_x) * spacing_x, point_z);
            const plan_displacement_t ap = point - a;
            const magnitude_t projection =
              (x_of (ap) * ab_x + z_of (ap) * ab_z) / length2;
            const blend_weight_t t = quantity_cast<blend_weight> (
              std::clamp (projection, 0.0f * one, 1.0f * one));
            const plan_position_t nearest = a + ab * in_one (t);
            const plan_displacement_t off = point - nearest;
            if (x_of (off) * x_of (off) + z_of (off) * z_of (off) >
                loose_radius2)
              continue;
            const meters_t candidate = moppe::hypot (off);
            if (candidate > radius)
              continue;
            const int x = wrap_index (unwrapped_x, width);
            const std::size_t cell = row_offset + x;
            if (candidate < result.distance[cell]) {
              result.distance[cell] = candidate;
              const per_metre_t inverse_length = 1.0f / sqrt (length2);
              result.signed_distance[cell] =
                (x_of (off) * -ab_z + z_of (off) * ab_x) * inverse_length;
              result.segment[cell] = segment;
              result.segment_t[cell] = t;
            }
          }
        }
      }
      return result;
    }

    void rasterize_trail_influence (
      const TerrainDomain& grid,
      const TrailAlignment& alignment,
      const FloodField& flood,
      meters_t radius,
      spatial::LargeVector<TrailInfluence>& influence) {
      if (alignment.points.size () < 2 || radius <= 0.0f * u::m)
        return;
      const int width = static_cast<int> (grid.width ());
      const int height = static_cast<int> (grid.height ());
      const meters_t spacing_x = grid.spacing_x ();
      const meters_t spacing_z = grid.spacing_z ();
      const square_meters_t loose_radius2 = radius * radius * 1.001f;
      const plan_position_t closure = alignment_closure (alignment, grid);
      for (std::size_t segment = 0; segment < alignment.points.size ();
           ++segment) {
        const plan_position_t a = alignment.points[segment];
        const plan_position_t b = segment + 1 < alignment.points.size ()
                                    ? alignment.points[segment + 1]
                                    : closure;
        const plan_displacement_t ab = b - a;
        const meters_t ab_x = x_of (ab);
        const meters_t ab_z = z_of (ab);
        const square_meters_t length2 = ab_x * ab_x + ab_z * ab_z;
        if (length2 <= 1e-8f * u::m * u::m)
          continue;
        const int min_x = static_cast<int> (std::floor (
          in_one ((std::min (x_of (a), x_of (b)) - radius) / spacing_x)));
        const int max_x = static_cast<int> (std::ceil (
          in_one ((std::max (x_of (a), x_of (b)) + radius) / spacing_x)));
        const int min_y = static_cast<int> (std::floor (
          in_one ((std::min (z_of (a), z_of (b)) - radius) / spacing_z)));
        const int max_y = static_cast<int> (std::ceil (
          in_one ((std::max (z_of (a), z_of (b)) + radius) / spacing_z)));
        for (int unwrapped_y = min_y; unwrapped_y <= max_y; ++unwrapped_y) {
          const int y = wrap_index (unwrapped_y, height);
          const std::size_t row_offset = static_cast<std::size_t> (y) * width;
          const meters_t point_z = static_cast<float> (unwrapped_y) * spacing_z;
          for (int unwrapped_x = min_x; unwrapped_x <= max_x; ++unwrapped_x) {
            const plan_position_t point = plan_position (
              static_cast<float> (unwrapped_x) * spacing_x, point_z);
            const plan_displacement_t ap = point - a;
            const magnitude_t projection =
              (x_of (ap) * ab_x + z_of (ap) * ab_z) / length2;
            const blend_weight_t t = quantity_cast<blend_weight> (
              std::clamp (projection, 0.0f * one, 1.0f * one));
            const plan_position_t nearest = a + ab * in_one (t);
            const plan_displacement_t off = point - nearest;
            if (x_of (off) * x_of (off) + z_of (off) * z_of (off) >
                loose_radius2)
              continue;
            const meters_t candidate = moppe::hypot (off);
            if (candidate >= radius)
              continue;
            const int x = wrap_index (unwrapped_x, width);
            const std::size_t cell = row_offset + x;
            if (flood.water_depth_m (cell) <= 1e-7f) {
              const TrailInfluence value =
                (1.0f - in_one (candidate / radius)) * trail_influence[one];
              if (value > influence[cell])
                influence[cell] = value;
            }
          }
        }
      }
    }

    // Bilinear in the lattice: x and y are positions counted in cells.
    SurfaceElevation
    sample_height (std::span<const SurfaceElevation> elevations,
                   const TerrainDomain& grid,
                   const plan_position_t& point) {
      const std::span<const float> heights =
        surface_elevation_values (elevations);
      const int width = static_cast<int> (grid.width ());
      const int height = static_cast<int> (grid.height ());
      float x = in_one (x_of (point) / grid.spacing_x ());
      float y = in_one (z_of (point) / grid.spacing_z ());
      x = wrap_coordinate (x, static_cast<float> (width));
      y = wrap_coordinate (y, static_cast<float> (height));
      const int x0 = static_cast<int> (std::floor (x));
      const int y0 = static_cast<int> (std::floor (y));
      const int x1 = wrap_index (x0 + 1, width);
      const int y1 = wrap_index (y0 + 1, height);
      const blend_weight_t tx = (x - x0) * blend_weight[one];
      const blend_weight_t ty = (y - y0) * blend_weight[one];
      const meters_t h0 =
        std::lerp (heights[static_cast<std::size_t> (y0) * width + x0],
                   heights[static_cast<std::size_t> (y0) * width + x1],
                   in_one (tx)) *
        u::m;
      const meters_t h1 =
        std::lerp (heights[static_cast<std::size_t> (y1) * width + x0],
                   heights[static_cast<std::size_t> (y1) * width + x1],
                   in_one (tx)) *
        u::m;
      return surface_elevation_point (
        std::lerp (meters_value (h0), meters_value (h1), in_one (ty)) * u::m);
    }

    constexpr int heading_count = 8;
    constexpr int no_heading = heading_count;
    constexpr int states_per_node = heading_count + 1;
    constexpr std::array<int, heading_count> heading_x = { -1, 0, 1,  1,
                                                           1,  0, -1, -1 };
    constexpr std::array<int, heading_count> heading_y = { -1, -1, -1, 0,
                                                           1,  1,  1,  0 };

    struct PlanningGrid {
      struct RawEdgeProfile {
        grade_t mean_grade;
        grade_t maximum_grade;
        grade_t maximum_achievable_grade;
        SurfaceElevation maximum_elevation;
      };

      struct EdgeProfile {
        grade_t maximum_achievable_grade;
        scale_factor_t base_multiplier;
        scale_factor_t alpine_term;
      };

      const TerrainDomain& domain;
      std::span<const SurfaceElevation> elevations;
      const DrainageGraph& drainage;
      const FloodField& flood;
      int source_width;
      int source_height;
      int width;
      int height;
      meters_t spacing_x;
      meters_t spacing_y;
      std::vector<int> source_xs;
      std::vector<int> source_ys;
      std::vector<SurfaceElevation> node_elevation;
      std::vector<std::uint8_t> node_wet;
      std::vector<scale_factor_t> node_valley_term;
      std::vector<scale_factor_t> node_chart_edge;
      std::array<meters_t, heading_count> neighbor_run {};
      std::array<std::int64_t, heading_count> interior_offsets {};
      std::array<std::array<scale_factor_t, heading_count>, states_per_node>
        turn_term {};
      // A* revisits a directed edge for each incoming heading and candidate
      // circuit. Its fine-grid earthwork profile is identical on each visit.
      spatial::LargeVector<std::array<EdgeProfile, heading_count>> edges;

      int wrap_x (int x) const {
        return wrap_index (x, width);
      }

      int wrap_y (int y) const {
        return wrap_index (y, height);
      }

      std::size_t node (int x, int y) const {
        return static_cast<std::size_t> (wrap_y (y)) * width + wrap_x (x);
      }

      int x (std::size_t node) const {
        return static_cast<int> (node % width);
      }

      int y (std::size_t node) const {
        return static_cast<int> (node / width);
      }

      int source_x (int x) const {
        return source_xs[static_cast<std::size_t> (x)];
      }

      int source_y (int y) const {
        return source_ys[static_cast<std::size_t> (y)];
      }

      std::size_t source_cell (std::size_t node) const {
        return static_cast<std::size_t> (source_y (y (node))) * source_width +
               source_x (x (node));
      }

      SurfaceElevation elevation (std::size_t node) const {
        return node_elevation[node];
      }

      bool wet (std::size_t node) const {
        return node_wet[node] != 0;
      }

      // Lattice offsets, in planning cells, the short way round.
      float delta_x (int from, int to) const {
        int delta = to - from;
        if (delta > width / 2)
          delta -= width;
        if (delta < -width / 2)
          delta += width;
        return static_cast<float> (delta);
      }

      float delta_y (int from, int to) const {
        int delta = to - from;
        if (delta > height / 2)
          delta -= height;
        if (delta < -height / 2)
          delta += height;
        return static_cast<float> (delta);
      }

      meters_t distance (std::size_t a, std::size_t b) const {
        return moppe::hypot (
          plan_displacement (delta_x (x (a), x (b)) * spacing_x,
                             delta_y (y (a), y (b)) * spacing_y));
      }

      // The ground's steepest fall to any of the eight neighbours.
      slope_t steepness (std::size_t node) const {
        slope_t maximum = 0.0f * terrain_slope[one];
        const int nx = x (node);
        const int ny = y (node);
        const bool interior =
          nx > 0 && nx + 1 < width && ny > 0 && ny + 1 < height;
        const SurfaceElevation center = node_elevation[node];
        for (int heading = 0; heading < heading_count; ++heading) {
          const std::size_t neighbor =
            interior
              ? static_cast<std::size_t> (static_cast<std::int64_t> (node) +
                                          interior_offsets[heading])
              : this->node (nx + heading_x[heading], ny + heading_y[heading]);
          const meters_t run = neighbor_run[heading];
          if (run > 0.0f * u::m)
            maximum =
              std::max (maximum,
                        quantity_cast<terrain_slope> (
                          abs (node_elevation[neighbor] - center) / run));
        }
        return maximum;
      }

      RawEdgeProfile raw_edge_profile (
        std::size_t from,
        std::size_t to,
        ElevationChange earthwork_budget,
        const std::array<std::array<meters_t, 3>, 3>& step_run) const {
        const int x0 = source_x (x (from));
        const int y0 = source_y (y (from));
        int dx = source_x (x (to)) - x0;
        int dy = source_y (y (to)) - y0;
        if (dx > source_width / 2)
          dx -= source_width;
        if (dx < -source_width / 2)
          dx += source_width;
        if (dy > source_height / 2)
          dy -= source_height;
        if (dy < -source_height / 2)
          dy += source_height;
        const int steps = std::max (std::abs (dx), std::abs (dy));
        ElevationChange accumulated_rise = elevation_change (0.0f);
        meters_t accumulated_run = 0.0f * u::m;
        grade_t maximum_grade = 0.0f * grade[one];
        grade_t maximum_achievable = 0.0f * grade[one];
        int previous_x = x0;
        int previous_y = y0;
        const auto elevation_at = [this] (int px, int py) {
          const int sx =
            px >= 0 && px < source_width ? px : wrap_index (px, source_width);
          const int sy =
            py >= 0 && py < source_height ? py : wrap_index (py, source_height);
          return elevations[static_cast<std::size_t> (sy) * source_width + sx];
        };
        SurfaceElevation previous_elevation = elevation_at (x0, y0);
        SurfaceElevation maximum_elevation = previous_elevation;
        for (int step = 1; step <= steps; ++step) {
          const blend_weight_t t =
            static_cast<float> (step) / steps * blend_weight[one];
          const int current_x =
            x0 + static_cast<int> (std::round (dx * in_one (t)));
          const int current_y =
            y0 + static_cast<int> (std::round (dy * in_one (t)));
          const SurfaceElevation current_elevation =
            elevation_at (current_x, current_y);
          maximum_elevation = std::max (maximum_elevation, current_elevation);
          const int step_dx = current_x - previous_x;
          const int step_dy = current_y - previous_y;
          const meters_t run =
            step_dx >= -1 && step_dx <= 1 && step_dy >= -1 && step_dy <= 1
              ? step_run[static_cast<std::size_t> (step_dy + 1)]
                        [static_cast<std::size_t> (step_dx + 1)]
              : moppe::hypot (plan_displacement (
                  static_cast<float> (step_dx) * domain.spacing_x (),
                  static_cast<float> (step_dy) * domain.spacing_z ()));
          if (run > 0.0f * u::m) {
            const ElevationChange rise =
              abs (current_elevation - previous_elevation);
            accumulated_rise += rise;
            accumulated_run += run;
            maximum_grade = std::max (maximum_grade, grade_of (rise, run));
            maximum_achievable =
              std::max (maximum_achievable,
                        grade_of (std::max (elevation_change (0.0f),
                                            rise - earthwork_budget),
                                  run));
          }
          previous_x = current_x;
          previous_y = current_y;
          previous_elevation = current_elevation;
        }
        return { .mean_grade = accumulated_run > 0.0f * u::m
                                 ? grade_of (accumulated_rise, accumulated_run)
                                 : 0.0f * grade[one],
                 .maximum_grade = maximum_grade,
                 .maximum_achievable_grade = maximum_achievable,
                 .maximum_elevation = maximum_elevation };
      }
    };

    SurfaceElevation sea_elevation (const PlanningGrid& grid,
                                    const TrailFormation& parameters) {
      (void)grid;
      return parameters.sea_level;
    }

    SurfaceElevation
    preferred_route_elevation (const PlanningGrid& grid,
                               const TrailFormation& parameters) {
      return sea_elevation (grid, parameters) +
             parameters.highland_preference_height_above_sea;
    }

    SurfaceElevation
    alpine_avoidance_elevation (const PlanningGrid& grid,
                                const TrailFormation& parameters) {
      return sea_elevation (grid, parameters) +
             parameters.alpine_avoidance_height_above_sea;
    }

    // How far an elevation reaches into the band between the preferred and
    // the avoided heights: nothing below it, one at its top, more above.
    scale_factor_t highland_ratio (SurfaceElevation elevation,
                                   const PlanningGrid& grid,
                                   const TrailFormation& parameters) {
      const SurfaceElevation preferred =
        preferred_route_elevation (grid, parameters);
      const SurfaceElevation avoidance =
        alpine_avoidance_elevation (grid, parameters);
      return quantity_cast<scale_factor> (
        std::max (elevation_change (0.0f), elevation - preferred) /
        std::max (avoidance - preferred, elevation_change (1.0f)));
    }

    PlanningGrid planning_grid (const TerrainDomain& domain,
                                std::span<const SurfaceElevation> elevations,
                                const DrainageGraph& drainage,
                                const FloodField& flood,
                                const TrailFormation& parameters) {
      const TerrainDomain& source = domain;
      const int source_width = static_cast<int> (source.width ());
      const int source_height = static_cast<int> (source.height ());
      constexpr meters_t planning_spacing = 16.0f * u::m;
      // Keep the trail planning grid within 2048 cells per side so 40–160 km
      // worlds stay within bounded memory while 10–20 km stay at 16 m.
      constexpr int max_planning_side = 2048;
      const int width = std::clamp (static_cast<int> (std::round (in_one (
                                      static_cast<float> (source_width) *
                                      source.spacing_x () / planning_spacing))),
                                    std::min (8, source_width),
                                    std::min (source_width, max_planning_side));
      const int height =
        std::clamp (static_cast<int> (std::round (
                      in_one (static_cast<float> (source_height) *
                              source.spacing_z () / planning_spacing))),
                    std::min (8, source_height),
                    std::min (source_height, max_planning_side));
      const std::size_t node_count = static_cast<std::size_t> (width) * height;
      PlanningGrid grid {
        .domain = domain,
        .elevations = elevations,
        .drainage = drainage,
        .flood = flood,
        .source_width = source_width,
        .source_height = source_height,
        .width = width,
        .height = height,
        .spacing_x = static_cast<float> (source_width) * source.spacing_x () /
                     static_cast<float> (width),
        .spacing_y = static_cast<float> (source_height) * source.spacing_z () /
                     static_cast<float> (height),
        .source_xs = std::vector<int> (width),
        .source_ys = std::vector<int> (height),
        .node_elevation = std::vector<SurfaceElevation> (node_count),
        .node_wet = std::vector<std::uint8_t> (node_count),
        .node_valley_term = std::vector<scale_factor_t> (node_count),
        .node_chart_edge = std::vector<scale_factor_t> (node_count),
        .edges = {}
      };
      for (int x = 0; x < width; ++x)
        grid.source_xs[static_cast<std::size_t> (x)] =
          std::min (source_width - 1, x * source_width / width);
      for (int y = 0; y < height; ++y)
        grid.source_ys[static_cast<std::size_t> (y)] =
          std::min (source_height - 1, y * source_height / height);
      for (int heading = 0; heading < heading_count; ++heading) {
        grid.neighbor_run[heading] =
          grid.distance (0, grid.node (heading_x[heading], heading_y[heading]));
        grid.interior_offsets[heading] =
          static_cast<std::int64_t> (heading_y[heading]) * width +
          heading_x[heading];
      }
      for (int prev = 0; prev < states_per_node; ++prev)
        for (int next = 0; next < heading_count; ++next) {
          scale_factor_t turn = 0.0f * scale_factor[one];
          if (prev != no_heading) {
            // The cosine between two lattice headings.
            const scale_factor_t dot = (heading_x[prev] * heading_x[next] +
                                        heading_y[prev] * heading_y[next]) /
                                       std::sqrt (static_cast<float> (
                                         (heading_x[prev] * heading_x[prev] +
                                          heading_y[prev] * heading_y[prev]) *
                                         (heading_x[next] * heading_x[next] +
                                          heading_y[next] * heading_y[next]))) *
                                       scale_factor[one];
            turn = (1.0f - in_one (dot)) * scale_factor[one];
          }
          grid.turn_term[prev][next] =
            2.5f * in_one (turn) * in_one (turn) * scale_factor[one];
        }

      const square_meters_t target_catchment = sqrt (
        parameters.minimum_catchment_area * parameters.maximum_catchment_area);
      const auto flood_depths = flood.water_depths ();
      const auto drainage_areas = drainage.contributing_areas ();
      parallel_for (
        static_cast<std::size_t> (height),
        16,
        [&] (std::size_t first_row, std::size_t last_row) {
          for (std::size_t row = first_row; row < last_row; ++row) {
            const int y = static_cast<int> (row);
            const std::size_t sy_offset =
              static_cast<std::size_t> (grid.source_ys[row]) * source_width;
            const std::size_t node_row = row * width;
            for (int x = 0; x < width; ++x) {
              const std::size_t node = node_row + x;
              const std::size_t cell =
                sy_offset + grid.source_xs[static_cast<std::size_t> (x)];
              grid.node_elevation[node] = elevations[cell];
              grid.node_wet[node] =
                flood_depths[cell].numerical_value_in (u::m) > 1e-7f ? 1 : 0;
              const scale_factor_t valley =
                std::fabs (cr::log (
                  in_one (std::max (square_meters_t (drainage_areas[cell]),
                                    square_meters_t (1.0f * u::m * u::m)) /
                          target_catchment))) *
                scale_factor[one];
              grid.node_valley_term[node] =
                0.10f * in_one (valley) * scale_factor[one];
              const int chart_edge_distance =
                std::min ({ x, width - 1 - x, y, height - 1 - y });
              grid.node_chart_edge[node] =
                (chart_edge_distance < 4
                   ? static_cast<float> (4 - chart_edge_distance) * 8.0f
                   : 0.0f) *
                scale_factor[one];
            }
          }
        });

      std::array<std::array<meters_t, 3>, 3> step_run {};
      for (int sdy = -1; sdy <= 1; ++sdy)
        for (int sdx = -1; sdx <= 1; ++sdx)
          step_run[static_cast<std::size_t> (sdy + 1)]
                  [static_cast<std::size_t> (sdx + 1)] =
                    moppe::hypot (plan_displacement (
                      static_cast<float> (sdx) * domain.spacing_x (),
                      static_cast<float> (sdy) * domain.spacing_z ()));

      const ElevationChange earthwork_budget =
        parameters.maximum_cut + parameters.maximum_fill;
      const grade_t maximum_grade = parameters.maximum_grade;
      const grade_t designed_grade = parameters.designed_grade;
      const grade_t maximum_grade_scale =
        std::max (maximum_grade, 0.01f * grade[one]);
      const grade_t grade_scale = std::max (designed_grade, 0.01f * grade[one]);
      // Construction capacity is a feasibility limit, not a discount. A
      // larger cut/fill allowance must not make a steep edge more attractive
      // than a contour-following edge that needs less work.
      constexpr ElevationChange preferred_earthwork =
        4.0f * surface_elevation[u::m];

      grid.edges.resize (node_count);
      parallel_for (node_count, 1024, [&] (std::size_t begin, std::size_t end) {
        for (std::size_t from = begin; from < end; ++from) {
          const int fx = grid.x (from);
          const int fy = grid.y (from);
          const bool interior =
            fx > 0 && fx + 1 < width && fy > 0 && fy + 1 < height;
          const SurfaceElevation from_elevation = grid.node_elevation[from];
          for (int heading = 0; heading < heading_count; ++heading) {
            const std::size_t to =
              interior
                ? static_cast<std::size_t> (static_cast<std::int64_t> (from) +
                                            grid.interior_offsets[heading])
                : grid.node (fx + heading_x[heading], fy + heading_y[heading]);
            const PlanningGrid::RawEdgeProfile raw =
              grid.raw_edge_profile (from, to, earthwork_budget, step_run);
            const meters_t run = grid.neighbor_run[heading];
            const ElevationChange rise =
              abs (grid.node_elevation[to] - from_elevation);
            const grade_t route_grade =
              std::max (raw.mean_grade, 0.55f * raw.maximum_grade);
            const grade_t achievable_grade = raw.maximum_achievable_grade;
            const scale_factor_t maximum_excess = quantity_cast<scale_factor> (
              std::max (0.0f * grade[one], achievable_grade - maximum_grade) /
              maximum_grade_scale);
            const scale_factor_t grade_ratio =
              quantity_cast<scale_factor> (route_grade / grade_scale);
            const ElevationChange earthwork = std::max (
              elevation_change (0.0f), rise - rise_over (designed_grade, run));
            const scale_factor_t earthwork_ratio =
              quantity_cast<scale_factor> (earthwork / preferred_earthwork);
            const scale_factor_t alpine =
              highland_ratio (raw.maximum_elevation, grid, parameters);
            grid.edges[from][heading] = {
              .maximum_achievable_grade = achievable_grade,
              .base_multiplier =
                (1.0f + 0.70f * in_one (grade_ratio) * in_one (grade_ratio) +
                 12.0f * in_one (earthwork_ratio) * in_one (earthwork_ratio) +
                 30.0f * in_one (maximum_excess) * in_one (maximum_excess)) *
                scale_factor[one],
              .alpine_term =
                8.0f * in_one (alpine) * in_one (alpine) * scale_factor[one]
            };
          }
        }
      });
      return grid;
    }

    TrailAlignment
    make_alignment (const PlanningGrid& planner,
                    const std::vector<std::size_t>& coarse_circuit) {
      const TerrainDomain& source = planner.domain;
      const meters_t source_spacing_x = source.spacing_x ();
      const meters_t source_spacing_z = source.spacing_z ();
      const plan_extent_t period = period_of (source);
      std::vector<plan_position_t> raw;
      raw.reserve (coarse_circuit.size ());
      for (const std::size_t node : coarse_circuit) {
        plan_position_t point = plan_position (
          static_cast<float> (planner.source_x (planner.x (node))) *
            source_spacing_x,
          static_cast<float> (planner.source_y (planner.y (node))) *
            source_spacing_z);
        if (!raw.empty ())
          point = nearest_image (point, raw.back (), period);
        if (raw.empty () || distance (raw.back (), point) > 1e-4f * u::m)
          raw.push_back (point);
      }
      if (raw.size () < 4)
        throw std::runtime_error (
          "trail circuit is too short for a smooth alignment");

      // A damped periodic cubic Hermite curve passes through the A* route
      // while rounding its eight-way corners. Short handles keep the curve
      // close to the searched corridor instead of producing Catmull-Rom-style
      // loops or large overshoots at alternating turns.
      constexpr scale_factor_t tangent_scale = 0.34f * scale_factor[one];
      const meters_t sample_spacing =
        std::clamp (0.4f * std::min (source_spacing_x, source_spacing_z),
                    0.75f * u::m,
                    2.0f * u::m);
      const plan_position_t closure =
        nearest_image (raw.front (), raw.back (), period);
      TrailAlignment alignment;
      for (std::size_t segment = 0; segment < raw.size (); ++segment) {
        const plan_position_t a = raw[segment];
        const plan_position_t b =
          segment + 1 < raw.size () ? raw[segment + 1] : closure;
        const plan_position_t before =
          segment > 0 ? raw[segment - 1]
                      : nearest_image (raw.back (), a, period);
        const plan_position_t after =
          segment + 2 < raw.size ()   ? raw[segment + 2]
          : segment + 1 < raw.size () ? closure
                                      : nearest_image (raw[1], b, period);
        const plan_displacement_t tangent_a =
          (b - before) * in_one (tangent_scale);
        const plan_displacement_t tangent_b =
          (after - a) * in_one (tangent_scale);
        const int subdivisions =
          std::max (1,
                    static_cast<int> (
                      std::ceil (in_one (distance (a, b) / sample_spacing))));
        for (int step = 0; step < subdivisions; ++step) {
          // The Hermite basis: weights that may fall below zero.
          const float t = static_cast<float> (step) / subdivisions;
          const float t2 = t * t;
          const float t3 = t2 * t;
          const float h00 = 2.0f * t3 - 3.0f * t2 + 1.0f;
          const float h10 = t3 - 2.0f * t2 + t;
          const float h01 = -2.0f * t3 + 3.0f * t2;
          const float h11 = t3 - t2;
          const plan_position_t point =
            plan_position (plan_value (a) * h00 + plan_value (tangent_a) * h10 +
                           plan_value (b) * h01 + plan_value (tangent_b) * h11);
          if (alignment.points.empty () ||
              distance (alignment.points.back (), point) > 1e-4f * u::m)
            alignment.points.push_back (point);
        }
      }
      if (alignment.points.size () < 4)
        throw std::runtime_error (
          "trail alignment sampling produced too few points");
      meters_f64_t length = 0.0 * u::m;
      for (std::size_t i = 1; i < alignment.points.size (); ++i)
        length += distance (alignment.points[i - 1], alignment.points[i]);
      length += distance (alignment.points.back (),
                          alignment_closure (alignment, source));
      alignment.length = length;
      return alignment;
    }

    struct WaterSearchOffset {
      int dx, dy;
      meters_t distance;
    };

    int water_search_reach (const PlanningGrid& grid,
                            meters_t search_distance) {
      return std::max (
        1,
        static_cast<int> (std::ceil (in_one (
          search_distance / std::min (grid.spacing_x, grid.spacing_y)))));
    }

    std::vector<WaterSearchOffset>
    water_search_offsets (const PlanningGrid& grid, int reach) {
      std::vector<WaterSearchOffset> offsets;
      offsets.reserve (static_cast<std::size_t> (2 * reach + 1) *
                       (2 * reach + 1));
      for (int dy = -reach; dy <= reach; ++dy)
        for (int dx = -reach; dx <= reach; ++dx)
          offsets.push_back ({ dx, dy, grid.distance (0, grid.node (dx, dy)) });
      std::ranges::sort (offsets, {}, &WaterSearchOffset::distance);
      return offsets;
    }

    meters_t nearest_water (const PlanningGrid& grid,
                            std::size_t node,
                            std::span<const WaterSearchOffset> offsets) {
      const int x = grid.x (node), y = grid.y (node);
      for (const auto& offset : offsets)
        if (grid.wet (grid.node (x + offset.dx, y + offset.dy)))
          return offset.distance;
      return std::numeric_limits<float>::infinity () * u::m;
    }

    struct HomeBaseSite {
      std::size_t node;
      planning_score_t score;
    };

    std::vector<HomeBaseSite>
    choose_home_bases (const PlanningGrid& grid,
                       const TrailFormation& parameters) {
      const SurfaceElevation sea = sea_elevation (grid, parameters);
      const meters_t target_water = parameters.home_base_water_distance;
      const int reach = water_search_reach (grid, target_water * 2.5f);
      const auto water_offsets = water_search_offsets (grid, reach);
      const int shelter_reach = std::clamp (
        static_cast<int> (std::round (
          in_one (120.0f * u::m / std::min (grid.spacing_x, grid.spacing_y)))),
        2,
        8);
      constexpr int directions = 12;
      struct DirectionOffset {
        int dx;
        int dy;
      };
      std::array<DirectionOffset, directions> shelter_offsets {};
      for (int direction = 0; direction < directions; ++direction) {
        const radians_t angle =
          2.0f * std::numbers::pi_v<float> * direction / directions * u::rad;
        shelter_offsets[static_cast<std::size_t> (direction)] = {
          .dx = static_cast<int> (
            std::round (cr::cos (radians_value (angle)) * shelter_reach)),
          .dy = static_cast<int> (
            std::round (cr::sin (radians_value (angle)) * shelter_reach))
        };
      }

      // A padded 2D prefix sum over wet planning nodes lets us skip any dry
      // cell whose water-search square contains no wet node at all.
      const int padded_width = grid.width + 2 * reach;
      const int padded_height = grid.height + 2 * reach;
      const std::size_t prefix_stride =
        static_cast<std::size_t> (padded_width) + 1;
      std::vector<std::uint32_t> wet_prefix (
        static_cast<std::size_t> (padded_height + 1) * prefix_stride, 0);
      for (int py = 0; py < padded_height; ++py) {
        const int gy = grid.wrap_y (py - reach);
        const std::size_t grid_row = static_cast<std::size_t> (gy) * grid.width;
        const std::size_t prev_row =
          static_cast<std::size_t> (py) * prefix_stride;
        const std::size_t curr_row =
          static_cast<std::size_t> (py + 1) * prefix_stride;
        std::uint32_t row_sum = 0;
        for (int px = 0; px < padded_width; ++px) {
          const int gx = grid.wrap_x (px - reach);
          row_sum += grid.node_wet[grid_row + gx];
          wet_prefix[curr_row + px + 1] =
            wet_prefix[prev_row + px + 1] + row_sum;
        }
      }
      const int box_span = 2 * reach + 1;

      std::vector<std::vector<HomeBaseSite>> row_candidates (
        static_cast<std::size_t> (grid.height));
      parallel_for (
        static_cast<std::size_t> (grid.height),
        16,
        [&] (std::size_t first_row, std::size_t last_row) {
          for (std::size_t row = first_row; row < last_row; ++row) {
            const int y = static_cast<int> (row);
            // Keep the visible circuit away from the arbitrary cut in the
            // canonical periodic chart.
            if (y < grid.height * 0.12f || y > grid.height * 0.88f)
              continue;
            auto& local = row_candidates[row];
            const std::size_t row_offset = row * grid.width;
            const std::size_t y0_row = row * prefix_stride;
            const std::size_t y1_row = (row + box_span) * prefix_stride;
            for (int x = 0; x < grid.width; ++x) {
              if (x < grid.width * 0.12f || x > grid.width * 0.88f)
                continue;
              const std::size_t node = row_offset + x;
              if (grid.wet (node))
                continue;
              const SurfaceElevation elevation = grid.elevation (node);
              const ElevationChange above_sea = elevation - sea;
              if (above_sea < parameters.minimum_height_above_sea)
                continue;
              const std::uint32_t wet_in_box =
                wet_prefix[y1_row + x + box_span] -
                wet_prefix[y0_row + x + box_span] - wet_prefix[y1_row + x] +
                wet_prefix[y0_row + x];
              if (wet_in_box == 0)
                continue;
              const slope_t slope = grid.steepness (node);
              if (slope > 0.75f * terrain_slope[one])
                continue;
              const meters_t water = nearest_water (grid, node, water_offsets);
              if (!std::isfinite (meters_value (water)))
                continue;

              ElevationChange shelter = elevation_change (0.0f);
              ElevationChange distant_relief = elevation_change (0.0f);
              for (const DirectionOffset offset : shelter_offsets) {
                const ElevationChange rise =
                  grid.elevation (grid.node (x + offset.dx, y + offset.dy)) -
                  elevation;
                shelter = std::max (shelter, rise);
                const int far_dx = offset.dx * 4;
                const int far_dy = offset.dy * 4;
                distant_relief = std::max (
                  distant_relief,
                  grid.elevation (grid.node (x + far_dx, y + far_dy)) -
                    elevation);
              }
              const planning_score_t water_score =
                (36.0f - 0.20f * meters_value (abs (water - target_water))) *
                planning_score[one];
              const planning_score_t flat_score =
                (30.0f - 110.0f * in_one (slope)) * planning_score[one];
              const meters_t sheltered = as_length (std::clamp (
                shelter, elevation_change (0.0f), elevation_change (40.0f)));
              const planning_score_t shelter_score =
                (12.0f -
                 0.35f * meters_value (abs (sheltered - 16.0f * u::m))) *
                planning_score[one];
              const planning_score_t view_score =
                meters_value (
                  as_length (std::clamp (distant_relief,
                                         elevation_change (0.0f),
                                         elevation_change (180.0f)))) *
                0.08f * planning_score[one];
              const scale_factor_t alpine =
                highland_ratio (elevation, grid, parameters);
              const planning_score_t alpine_penalty =
                45.0f * in_one (alpine) * in_one (alpine) * planning_score[one];
              const planning_score_t score = water_score + flat_score +
                                             shelter_score + view_score -
                                             alpine_penalty;
              local.push_back ({ node, score });
            }
          }
        });

      std::size_t total_candidates = 0;
      for (const auto& local : row_candidates)
        total_candidates += local.size ();
      std::vector<HomeBaseSite> candidates;
      candidates.reserve (total_candidates);
      for (const auto& local : row_candidates)
        candidates.insert (candidates.end (), local.begin (), local.end ());
      if (candidates.empty ())
        throw std::runtime_error ("no dry home-base site near water");
      std::ranges::sort (
        candidates, [] (const HomeBaseSite& a, const HomeBaseSite& b) {
          return a.score != b.score ? a.score > b.score : a.node < b.node;
        });
      std::vector<HomeBaseSite> sites;
      const meters_t separation =
        std::max (120.0f * u::m, 0.22f * parameters.desired_circuit_radius);
      for (const HomeBaseSite candidate : candidates) {
        const bool distinct =
          std::ranges::all_of (sites, [&] (const HomeBaseSite site) {
            return grid.distance (candidate.node, site.node) >= separation;
          });
        if (distinct)
          sites.push_back (candidate);
        if (sites.size () == 8)
          break;
      }
      return sites;
    }

    struct ScenicCandidate {
      std::size_t node;
      planning_score_t score;
    };

    meters_t desired_planning_radius (const PlanningGrid& grid,
                                      const TrailFormation& parameters) {
      const meters_t world_span =
        std::min (static_cast<float> (grid.width) * grid.spacing_x,
                  static_cast<float> (grid.height) * grid.spacing_y);
      return std::clamp (parameters.desired_circuit_radius,
                         0.12f * world_span,
                         0.36f * world_span);
    }

    std::vector<std::size_t>
    choose_scenic_focuses (const PlanningGrid& grid,
                           std::size_t base,
                           const TrailFormation& parameters) {
      const meters_t desired = desired_planning_radius (grid, parameters);
      const int relief_reach = std::clamp (
        static_cast<int> (std::round (in_one (
          desired * 0.28f / std::min (grid.spacing_x, grid.spacing_y)))),
        2,
        12);
      const int base_x = grid.x (base);
      const int base_y = grid.y (base);
      const meters_t min_distance = 0.52f * desired;
      const meters_t max_distance = 1.48f * desired;
      const meters_t loose_min = 0.51f * desired;
      const meters_t loose_max = 1.49f * desired;
      std::vector<ScenicCandidate> candidates;
      for (int y = 0; y < grid.height; ++y) {
        if (y < grid.height * 0.07f || y > grid.height * 0.93f)
          continue;
        const meters_t ady = abs (grid.delta_y (base_y, y) * grid.spacing_y);
        if (ady > loose_max)
          continue;
        const std::size_t row_offset =
          static_cast<std::size_t> (y) * grid.width;
        for (int x = 0; x < grid.width; ++x) {
          if (x < grid.width * 0.07f || x > grid.width * 0.93f)
            continue;
          const meters_t adx = abs (grid.delta_x (base_x, x) * grid.spacing_x);
          if (adx > loose_max || adx + ady < loose_min)
            continue;
          const std::size_t node = row_offset + x;
          const meters_t distance = grid.distance (base, node);
          if (distance < min_distance || distance > max_distance)
            continue;
          const SurfaceElevation elevation = grid.elevation (node);
          SurfaceElevation low = elevation;
          SurfaceElevation high = low;
          for (int dy : { -relief_reach, 0, relief_reach })
            for (int dx : { -relief_reach, 0, relief_reach }) {
              const SurfaceElevation height =
                grid.elevation (grid.node (x + dx, y + dy));
              low = std::min (low, height);
              high = std::max (high, height);
            }
          const planning_score_t distance_score =
            30.0f * (1.0f - in_one (abs (distance - desired) / desired)) *
            planning_score[one];
          const planning_score_t feature_score =
            ((grid.wet (node) ? 38.0f : 0.0f) +
             meters_value (as_length (std::clamp (high - low,
                                                  elevation_change (0.0f),
                                                  elevation_change (160.0f)))) *
               0.22f) *
            planning_score[one];
          // Relief is scenery, not an instruction to put the trail on its
          // summit. Prefer a low viewpoint beside the feature and progressively
          // distrust alpine focuses as they approach the avoidance height.
          const scale_factor_t alpine =
            highland_ratio (elevation, grid, parameters);
          const planning_score_t score =
            distance_score + feature_score -
            55.0f * in_one (alpine) * in_one (alpine) * planning_score[one];
          candidates.push_back ({ node, score });
        }
      }
      if (candidates.empty ())
        throw std::runtime_error ("no scenic focus for trail circuit");
      // One expedition gets a few genuinely different circuits to try:
      // routing around the best focus can fail on a single blocked pass
      // that a focus in another quarter of the annulus never meets.
      std::ranges::sort (
        candidates, [] (const ScenicCandidate& a, const ScenicCandidate& b) {
          return a.score != b.score ? a.score > b.score : a.node < b.node;
        });
      const meters_t separation = 0.4f * desired;
      std::vector<std::size_t> focuses;
      for (const ScenicCandidate candidate : candidates) {
        const bool distinct =
          std::ranges::all_of (focuses, [&] (const std::size_t focus) {
            return grid.distance (candidate.node, focus) >= separation;
          });
        if (distinct)
          focuses.push_back (candidate.node);
        if (focuses.size () == 4)
          break;
      }
      return focuses;
    }

    // Feasibility leaves a small slack above the authored maximum grade so
    // discretization noise cannot sever an otherwise buildable corridor. The
    // desperate slack is the last resort for closing a loop on heavily
    // dissected terrain: eroded valley networks are dendritic, and when no
    // second disjoint arm exists at the leisurely limit, a short technical
    // pitch over a spur ridge beats abandoning the circuit.
    constexpr grade_t feasible_grade_slack = 0.04f * grade[one];
    constexpr grade_t desperate_grade_slack = 0.12f * grade[one];

    struct SearchWorkspace {
      struct Candidate {
        meters_t estimate;
        std::uint32_t state;
        bool operator< (const Candidate& other) const {
          return estimate != other.estimate ? estimate < other.estimate
                                            : state < other.state;
        }
      };

      struct State {
        meters_t cost;
        std::uint32_t previous;
      };

      struct NodeCache {
        meters_t dist_to_goal;
        scale_factor_t corridor_term;
        std::uint32_t seen;
      };

      spatial::LargeVector<State> states;
      std::vector<std::uint32_t> touched_states;
      spatial::LargeVector<NodeCache> node_cache;
      std::vector<Candidate> heap;
      std::vector<std::uint8_t> reachable;
      std::vector<std::uint32_t> bfs_queue;
      std::vector<std::uint8_t> outbound_avoid;
      std::vector<std::uint8_t> inbound_avoid;
      std::vector<std::uint8_t> outbound_nodes;
      std::uint32_t node_generation = 0;

      explicit SearchWorkspace (std::size_t node_count)
          : states (node_count * states_per_node,
                    { std::numeric_limits<float>::infinity () * u::m, 0 }),
            node_cache (node_count,
                        { 0.0f * u::m, 0.0f * scale_factor[one], 0 }),
            reachable (node_count, 0), outbound_avoid (node_count, 0),
            inbound_avoid (node_count, 0), outbound_nodes (node_count, 0) {
        if (node_count * states_per_node >=
            std::numeric_limits<std::uint32_t>::max ())
          throw std::overflow_error (
            "planning grid exceeds 32-bit state space");
        heap.reserve (std::min<std::size_t> (node_count / 4, 65536));
      }

      std::uint32_t next_node_generation () {
        if (++node_generation == 0) {
          for (NodeCache& entry : node_cache)
            entry.seen = 0;
          node_generation = 1;
        }
        return node_generation;
      }

      void reset_states () {
        const meters_t infinity =
          std::numeric_limits<float>::infinity () * u::m;
        for (const std::uint32_t state : touched_states)
          states[state].cost = infinity;
        touched_states.clear ();
      }
    };

    void heap_push (std::vector<SearchWorkspace::Candidate>& heap,
                    SearchWorkspace::Candidate item) {
      std::size_t index = heap.size ();
      heap.push_back (item);
      while (index > 0) {
        const std::size_t parent = (index - 1) >> 2;
        if (!(item < heap[parent]))
          break;
        heap[index] = heap[parent];
        index = parent;
      }
      heap[index] = item;
    }

    SearchWorkspace::Candidate
    heap_pop (std::vector<SearchWorkspace::Candidate>& heap) {
      const SearchWorkspace::Candidate top = heap[0];
      const SearchWorkspace::Candidate last = heap.back ();
      heap.pop_back ();
      if (!heap.empty ()) {
        const std::size_t size = heap.size ();
        std::size_t index = 0;
        while (true) {
          const std::size_t first_child = (index << 2) + 1;
          if (first_child >= size)
            break;
          std::size_t best = first_child;
          const std::size_t end_child = std::min (first_child + 4, size);
          for (std::size_t child = first_child + 1; child < end_child; ++child)
            if (heap[child] < heap[best])
              best = child;
          if (!(heap[best] < last))
            break;
          heap[index] = heap[best];
          index = best;
        }
        heap[index] = last;
      }
      return top;
    }

    void routable_land (const PlanningGrid& grid,
                        std::size_t start,
                        const TrailFormation& parameters,
                        SearchWorkspace& workspace) {
      std::vector<std::uint8_t>& reachable = workspace.reachable;
      std::ranges::fill (reachable, std::uint8_t { 0 });
      if (grid.wet (start))
        return;
      const grade_t grade_limit =
        parameters.maximum_grade + feasible_grade_slack;
      const int width = grid.width;
      const int height = grid.height;
      std::vector<std::uint32_t>& frontier = workspace.bfs_queue;
      frontier.clear ();
      reachable[start] = 1;
      frontier.push_back (static_cast<std::uint32_t> (start));
      for (std::size_t head = 0; head < frontier.size (); ++head) {
        const std::size_t current = frontier[head];
        const int cx = grid.x (current);
        const int cy = grid.y (current);
        const bool interior =
          cx > 0 && cx + 1 < width && cy > 0 && cy + 1 < height;
        const auto& node_edges = grid.edges[current];
        for (int heading = 0; heading < heading_count; ++heading) {
          const std::size_t next =
            interior
              ? static_cast<std::size_t> (static_cast<std::int64_t> (current) +
                                          grid.interior_offsets[heading])
              : grid.node (cx + heading_x[heading], cy + heading_y[heading]);
          if (reachable[next] || grid.node_wet[next])
            continue;
          if (grid.neighbor_run[heading] <= 0.0f * u::m)
            continue;
          if (node_edges[heading].maximum_achievable_grade > grade_limit)
            continue;
          reachable[next] = 1;
          frontier.push_back (static_cast<std::uint32_t> (next));
        }
      }
    }

    // ideal_x and ideal_y are a place on the planning lattice, in cells.
    std::size_t
    nearest_buildable_site (const PlanningGrid& grid,
                            float ideal_x,
                            float ideal_y,
                            int search_radius,
                            const std::vector<std::uint8_t>& reachable,
                            const TrailFormation& parameters) {
      planning_score_t best_score =
        std::numeric_limits<float>::infinity () * planning_score[one];
      const std::size_t count =
        static_cast<std::size_t> (grid.width) * grid.height;
      std::size_t best = count;
      for (int dy = -search_radius; dy <= search_radius; ++dy)
        for (int dx = -search_radius; dx <= search_radius; ++dx) {
          const std::size_t node =
            grid.node (static_cast<int> (std::round (ideal_x)) + dx,
                       static_cast<int> (std::round (ideal_y)) + dy);
          if (!reachable[node])
            continue;
          const scale_factor_t alpine =
            highland_ratio (grid.elevation (node), grid, parameters);
          const planning_score_t score =
            (cr::hypot (static_cast<float> (dx), static_cast<float> (dy)) +
             12.0f * in_one (grid.steepness (node)) +
             18.0f * in_one (alpine) * in_one (alpine)) *
            planning_score[one];
          if (score < best_score) {
            best_score = score;
            best = node;
          }
        }
      if (best != count)
        return best;

      const std::size_t ideal =
        grid.node (static_cast<int> (std::round (ideal_x)),
                   static_cast<int> (std::round (ideal_y)));
      for (std::size_t node = 0; node < count; ++node) {
        if (!reachable[node])
          continue;
        const scale_factor_t alpine =
          highland_ratio (grid.elevation (node), grid, parameters);
        const planning_score_t score =
          (in_one (grid.distance (ideal, node) /
                   std::min (grid.spacing_x, grid.spacing_y)) +
           12.0f * in_one (grid.steepness (node)) +
           18.0f * in_one (alpine) * in_one (alpine)) *
          planning_score[one];
        if (score < best_score) {
          best_score = score;
          best = node;
        }
      }
      if (best == count)
        throw std::runtime_error (
          "no buildable trail control site on home-base land");
      return best;
    }

    // A* over (node, heading) states. A ride's cost is its length weighted
    // by how hard each metre of it is to build and to ride.
    std::vector<std::size_t>
    shortest_ride (const PlanningGrid& grid,
                   std::size_t start,
                   std::size_t goal,
                   const TrailFormation& parameters,
                   SearchWorkspace& workspace,
                   std::span<const std::uint8_t> avoid = {},
                   grade_t grade_slack = feasible_grade_slack) {
      const std::size_t node_count =
        static_cast<std::size_t> (grid.width) * grid.height;
      const std::uint32_t state_count =
        static_cast<std::uint32_t> (node_count * states_per_node);
      const meters_t infinity = std::numeric_limits<float>::infinity () * u::m;
      workspace.reset_states ();
      const std::uint32_t node_gen = workspace.next_node_generation ();
      workspace.heap.clear ();
      const std::uint32_t start_state =
        static_cast<std::uint32_t> (start * states_per_node + no_heading);
      const meters_t start_to_goal = grid.distance (start, goal);
      const meters_t direct_distance = std::max (start_to_goal, grid.spacing_x);
      workspace.states[start_state].cost = 0.0f * u::m;
      workspace.touched_states.push_back (start_state);
      {
        const scale_factor_t detour_ratio = quantity_cast<scale_factor> (
          (grid.distance (start, start) + start_to_goal) / direct_distance);
        const scale_factor_t corridor = std::max (
          0.0f * scale_factor[one], detour_ratio - 1.12f * scale_factor[one]);
        workspace.node_cache[start] = { .dist_to_goal = start_to_goal,
                                        .corridor_term =
                                          20.0f * in_one (corridor) *
                                          in_one (corridor) * scale_factor[one],
                                        .seen = node_gen };
      }
      heap_push (workspace.heap, { start_to_goal, start_state });

      const grade_t grade_limit = parameters.maximum_grade + grade_slack;
      const bool has_avoid = !avoid.empty ();
      const int width = grid.width;
      const int height = grid.height;
      std::uint32_t goal_state = state_count;
      while (!workspace.heap.empty ()) {
        const SearchWorkspace::Candidate current = heap_pop (workspace.heap);
        const std::size_t current_node = current.state / states_per_node;
        const int previous_heading =
          static_cast<int> (current.state % states_per_node);
        if (current_node == goal) {
          goal_state = current.state;
          break;
        }
        const meters_t current_cost = workspace.states[current.state].cost;
        if (current.estimate >
            current_cost + workspace.node_cache[current_node].dist_to_goal +
              1e-4f * u::m)
          continue;
        const int cx = grid.x (current_node);
        const int cy = grid.y (current_node);
        const bool interior =
          cx > 0 && cx + 1 < width && cy > 0 && cy + 1 < height;
        const auto& node_edges = grid.edges[current_node];
        const auto& heading_turn = grid.turn_term[previous_heading];
        for (int next_heading = 0; next_heading < heading_count;
             ++next_heading) {
          const std::size_t next =
            interior ? static_cast<std::size_t> (
                         static_cast<std::int64_t> (current_node) +
                         grid.interior_offsets[next_heading])
                     : grid.node (cx + heading_x[next_heading],
                                  cy + heading_y[next_heading]);
          if (grid.node_wet[next] && next != goal)
            continue;
          if (has_avoid && avoid[next] && next != goal)
            continue;
          const meters_t run = grid.neighbor_run[next_heading];
          if (run <= 0.0f * u::m)
            continue;
          const PlanningGrid::EdgeProfile& profile = node_edges[next_heading];
          if (profile.maximum_achievable_grade > grade_limit)
            continue;
          SearchWorkspace::NodeCache& cached = workspace.node_cache[next];
          if (cached.seen != node_gen) {
            const meters_t d_goal = grid.distance (next, goal);
            const scale_factor_t detour_ratio = quantity_cast<scale_factor> (
              (grid.distance (start, next) + d_goal) / direct_distance);
            const scale_factor_t corridor =
              std::max (0.0f * scale_factor[one],
                        detour_ratio - 1.12f * scale_factor[one]);
            cached = { .dist_to_goal = d_goal,
                       .corridor_term = 20.0f * in_one (corridor) *
                                        in_one (corridor) * scale_factor[one],
                       .seen = node_gen };
          }
          const meters_t edge = run * (in_one (profile.base_multiplier) +
                                       in_one (heading_turn[next_heading]) +
                                       in_one (cached.corridor_term) +
                                       in_one (grid.node_valley_term[next]) +
                                       in_one (profile.alpine_term) +
                                       in_one (grid.node_chart_edge[next]));
          const meters_t next_cost = current_cost + edge;
          const std::uint32_t next_state = static_cast<std::uint32_t> (
            next * states_per_node + static_cast<std::size_t> (next_heading));
          SearchWorkspace::State& next_entry = workspace.states[next_state];
          if (next_cost < next_entry.cost) {
            if (next_entry.cost == infinity)
              workspace.touched_states.push_back (next_state);
            next_entry.cost = next_cost;
            next_entry.previous = current.state;
            heap_push (workspace.heap,
                       { next_cost + cached.dist_to_goal, next_state });
          }
        }
      }
      if (goal_state == state_count)
        return {};
      std::vector<std::size_t> path;
      for (std::uint32_t cursor = goal_state;;
           cursor = workspace.states[cursor].previous) {
        path.push_back (cursor / states_per_node);
        if (cursor == start_state)
          break;
      }
      std::reverse (path.begin (), path.end ());
      return path;
    }

    void append_path (std::vector<std::size_t>& target,
                      const std::vector<std::size_t>& path) {
      if (path.empty ())
        return;
      const std::size_t first =
        !target.empty () && target.back () == path[0] ? 1 : 0;
      target.insert (target.end (), path.begin () + first, path.end ());
    }

    void avoid_path (const PlanningGrid& grid,
                     const std::vector<std::size_t>& path,
                     std::size_t open_start,
                     std::size_t open_end,
                     int padding,
                     std::vector<std::uint8_t>& avoid) {
      const meters_t open_radius =
        1.75f * std::max (grid.spacing_x, grid.spacing_y);
      for (const std::size_t node : path) {
        if (grid.distance (node, open_start) < open_radius ||
            grid.distance (node, open_end) < open_radius)
          continue;
        for (int dy = -padding; dy <= padding; ++dy)
          for (int dx = -padding; dx <= padding; ++dx)
            avoid[grid.node (grid.x (node) + dx, grid.y (node) + dy)] = 1;
      }
    }

    struct CoarseCircuitPlan {
      std::size_t home_base;
      std::size_t scenic_focus;
      std::size_t left;
      std::size_t far;
      std::size_t right;
      std::vector<std::size_t> circuit;
      planning_score_t score;
      // A home base in a small routable pocket snaps every anchor inward
      // and closes a courtyard loop whose accumulated cost undercuts any
      // real excursion. Collapse is judged against the desired radius so
      // such a loop only ships when no expedition managed better.
      bool collapsed;
    };

    // Route the two arms of one circuit: the outbound home-left-far ride is
    // free, while the inbound home-right-far ride must stay off it so the
    // loop encloses the focus instead of retracing itself.
    std::optional<std::vector<std::size_t>>
    route_circuit_arms (const PlanningGrid& planner,
                        std::size_t home_base,
                        std::size_t left,
                        std::size_t far,
                        std::size_t right,
                        const TrailFormation& parameters,
                        SearchWorkspace& workspace,
                        std::string& failure) {
      const std::vector<std::size_t> home_to_left =
        shortest_ride (planner, home_base, left, parameters, workspace);
      if (home_to_left.empty ()) {
        failure = "home base could not reach the left control site";
        return std::nullopt;
      }
      // Prefer a full coarse cell of space between arms. Narrow passes may
      // not have 48 metres to spare, so retry while forbidding only actual
      // centerline reuse; the last attempt also accepts short technical
      // pitches so a spur ridge can carry the second arm.
      struct Attempt {
        int padding;
        grade_t grade_slack;
      };
      constexpr Attempt attempts[] = {
        { .padding = 1, .grade_slack = feasible_grade_slack },
        { .padding = 0, .grade_slack = feasible_grade_slack },
        { .padding = 0, .grade_slack = desperate_grade_slack },
      };
      for (const Attempt attempt : attempts) {
        std::vector<std::size_t> outbound = home_to_left;
        std::ranges::fill (workspace.outbound_avoid, std::uint8_t { 0 });
        avoid_path (planner,
                    outbound,
                    left,
                    far,
                    attempt.padding,
                    workspace.outbound_avoid);
        const std::vector<std::size_t> left_to_far =
          shortest_ride (planner,
                         left,
                         far,
                         parameters,
                         workspace,
                         workspace.outbound_avoid,
                         attempt.grade_slack);
        if (left_to_far.empty ()) {
          failure = "left control site could not reach the far control site";
          continue;
        }
        append_path (outbound, left_to_far);
        if (outbound.front () != home_base || outbound.back () != far) {
          failure = "outbound route did not join its control sites";
          continue;
        }

        std::ranges::fill (workspace.inbound_avoid, std::uint8_t { 0 });
        avoid_path (planner,
                    outbound,
                    home_base,
                    far,
                    attempt.padding,
                    workspace.inbound_avoid);
        std::vector<std::size_t> inbound =
          shortest_ride (planner,
                         home_base,
                         right,
                         parameters,
                         workspace,
                         workspace.inbound_avoid,
                         attempt.grade_slack);
        if (inbound.empty ()) {
          failure = "home base could not reach the right control site";
          continue;
        }
        avoid_path (planner,
                    inbound,
                    right,
                    far,
                    attempt.padding,
                    workspace.inbound_avoid);
        const std::vector<std::size_t> right_to_far =
          shortest_ride (planner,
                         right,
                         far,
                         parameters,
                         workspace,
                         workspace.inbound_avoid,
                         attempt.grade_slack);
        if (right_to_far.empty ()) {
          failure = "right control site could not reach the far control site";
          continue;
        }
        append_path (inbound, right_to_far);
        if (inbound.front () != home_base || inbound.back () != far) {
          failure = "inbound route did not join its control sites";
          continue;
        }

        // The avoidance openings around the shared endpoints let the arms
        // approach on any bearing, but a node used by both arms would later
        // splice the scenic head out of the fine-grid circuit. Treat that
        // as a failed attempt rather than a routing success.
        for (const std::size_t node : outbound)
          workspace.outbound_nodes[node] = 1;
        bool arms_share_ground = false;
        for (std::size_t i = 1; i + 1 < inbound.size (); ++i)
          arms_share_ground |= workspace.outbound_nodes[inbound[i]] != 0;
        for (const std::size_t node : outbound)
          workspace.outbound_nodes[node] = 0;
        if (arms_share_ground) {
          failure = "circuit arms could not enclose the focus apart";
          continue;
        }

        std::vector<std::size_t> circuit = std::move (outbound);
        if (inbound.size () > 2)
          for (std::size_t i = inbound.size () - 1; i-- > 1;)
            circuit.push_back (inbound[i]);
        return circuit;
      }
      return std::nullopt;
    }

    std::optional<CoarseCircuitPlan>
    explore_circuit (const PlanningGrid& planner,
                     HomeBaseSite site,
                     const TrailFormation& parameters,
                     SearchWorkspace& workspace,
                     std::string& failure) {
      const std::size_t home_base = site.node;
      routable_land (planner, home_base, parameters, workspace);
      const std::vector<std::size_t> focuses =
        choose_scenic_focuses (planner, home_base, parameters);
      // The anchors' frame is laid out on the planning lattice, in cells.
      const float flank = std::clamp (
        0.12f * std::min (planner.width, planner.height), 2.0f, 18.0f);
      const int anchor_search = std::max (2, static_cast<int> (flank * 0.55f));
      const meters_t desired = desired_planning_radius (planner, parameters);
      std::optional<CoarseCircuitPlan> pocket_loop;
      for (const std::size_t focus : focuses) {
        float forward_x =
          planner.delta_x (planner.x (home_base), planner.x (focus));
        float forward_y =
          planner.delta_y (planner.y (home_base), planner.y (focus));
        const float forward_length = cr::hypot (forward_x, forward_y);
        forward_x /= std::max (forward_length, 1.0f);
        forward_y /= std::max (forward_length, 1.0f);
        const float focus_x = static_cast<float> (planner.x (focus));
        const float focus_y = static_cast<float> (planner.y (focus));
        const std::size_t left =
          nearest_buildable_site (planner,
                                  focus_x - forward_y * flank,
                                  focus_y + forward_x * flank,
                                  anchor_search,
                                  workspace.reachable,
                                  parameters);
        const std::size_t far =
          nearest_buildable_site (planner,
                                  focus_x + forward_x * flank,
                                  focus_y + forward_y * flank,
                                  anchor_search,
                                  workspace.reachable,
                                  parameters);
        const std::size_t right =
          nearest_buildable_site (planner,
                                  focus_x + forward_y * flank,
                                  focus_y - forward_x * flank,
                                  anchor_search,
                                  workspace.reachable,
                                  parameters);
        std::optional<std::vector<std::size_t>> circuit = route_circuit_arms (
          planner, home_base, left, far, right, parameters, workspace, failure);
        if (!circuit)
          continue;

        // Effort-weighted metres, as shortest_ride weighs them.
        meters_t route_cost = 0.0f * u::m;
        meters_t length = 0.0f * u::m;
        for (std::size_t i = 0; i < circuit->size (); ++i) {
          const std::size_t from = (*circuit)[i];
          const std::size_t to = (*circuit)[(i + 1) % circuit->size ()];
          const meters_t run = planner.distance (from, to);
          const grade_t step_grade =
            run > 0.0f * u::m
              ? grade_of (
                  abs (planner.elevation (to) - planner.elevation (from)), run)
              : 0.0f * grade[one];
          const scale_factor_t alpine =
            highland_ratio (planner.elevation (to), planner, parameters);
          length += run;
          route_cost +=
            run * (1.0f + 8.0f * in_one (step_grade) * in_one (step_grade) +
                   4.0f * in_one (alpine) * in_one (alpine));
        }
        // A metre of effort costs one point of the home base's score.
        CoarseCircuitPlan plan { .home_base = home_base,
                                 .scenic_focus = focus,
                                 .left = left,
                                 .far = far,
                                 .right = right,
                                 .circuit = std::move (*circuit),
                                 .score = (meters_value (route_cost) -
                                           24.0f * in_one (site.score)) *
                                          planning_score[one],
                                 .collapsed = length < 2.0f * desired };
        if (!plan.collapsed)
          return plan;
        // A pocketed home base collapses every focus the same way; keep the
        // first courtyard loop as a last resort and keep looking.
        if (!pocket_loop)
          pocket_loop = std::move (plan);
        failure = "circuit collapsed far short of the desired radius";
      }
      return pocket_loop;
    }

    std::vector<CellIndex>
    expand_circuit (const PlanningGrid& grid,
                    const std::vector<std::size_t>& coarse_circuit) {
      std::vector<CellIndex> circuit;
      std::unordered_map<std::uint32_t, std::size_t> position;
      position.reserve (coarse_circuit.size () * 8);
      const auto append_cell = [&circuit, &position, &grid] (int x, int y) {
        x = wrap_index (x, grid.source_width);
        y = wrap_index (y, grid.source_height);
        const std::uint32_t cell = static_cast<std::uint32_t> (
          static_cast<std::size_t> (y) * grid.source_width + x);
        if (!circuit.empty () && circuit.back ().value == cell)
          return;
        if (const auto it = position.find (cell); it != position.end ()) {
          const std::size_t retained = it->second + 1;
          for (std::size_t i = retained; i < circuit.size (); ++i)
            position.erase (circuit[i].value);
          circuit.resize (retained);
          return;
        }
        position.emplace (cell, circuit.size ());
        circuit.emplace_back (cell);
      };
      for (std::size_t segment = 0; segment < coarse_circuit.size ();
           ++segment) {
        const std::size_t from = coarse_circuit[segment];
        const std::size_t to =
          coarse_circuit[(segment + 1) % coarse_circuit.size ()];
        const int x0 = grid.source_x (grid.x (from));
        const int y0 = grid.source_y (grid.y (from));
        int dx = grid.source_x (grid.x (to)) - x0;
        int dy = grid.source_y (grid.y (to)) - y0;
        if (dx > grid.source_width / 2)
          dx -= grid.source_width;
        if (dx < -grid.source_width / 2)
          dx += grid.source_width;
        if (dy > grid.source_height / 2)
          dy -= grid.source_height;
        if (dy < -grid.source_height / 2)
          dy += grid.source_height;
        const int steps = std::max (std::abs (dx), std::abs (dy));
        for (int step = 0; step < steps; ++step) {
          const blend_weight_t t =
            (steps ? static_cast<float> (step) / steps : 0.0f) *
            blend_weight[one];
          append_cell (x0 + static_cast<int> (std::round (dx * in_one (t))),
                       y0 + static_cast<int> (std::round (dy * in_one (t))));
        }
      }
      return circuit;
    }

    bool circuit_is_contiguous (const TerrainDomain& grid,
                                const std::vector<CellIndex>& circuit) {
      if (circuit.size () < 2)
        return false;
      const int width = static_cast<int> (grid.width ());
      const int height = static_cast<int> (grid.height ());
      for (std::size_t i = 0; i < circuit.size (); ++i) {
        const CellIndex from = circuit[i];
        const CellIndex to = circuit[(i + 1) % circuit.size ()];
        int dx = std::abs (static_cast<int> (from.value % width) -
                           static_cast<int> (to.value % width));
        int dy = std::abs (static_cast<int> (from.value / width) -
                           static_cast<int> (to.value / width));
        dx = std::min (dx, width - dx);
        dy = std::min (dy, height - dy);
        if ((dx == 0 && dy == 0) || dx > 1 || dy > 1)
          return false;
      }
      return true;
    }
    std::pair<DrainageGraph, FloodField>
    analyze_hydrology_pair (const TerrainDomain& domain,
                            std::span<const SurfaceElevation> elevations,
                            SurfaceElevation sea_level) {
      std::optional<DrainageGraph> drainage;
      std::optional<FloodField> flood;
      if (parallel_width () > 1) {
        std::exception_ptr flood_error;
        {
          std::jthread flood_worker ([&] {
            try {
              flood.emplace (
                detail::analyze_standing_water (domain, elevations, sea_level));
            } catch (...) {
              flood_error = std::current_exception ();
            }
          });
          drainage.emplace (detail::analyze_drainage (domain, elevations));
        }
        if (flood_error)
          std::rethrow_exception (flood_error);
      } else {
        drainage.emplace (detail::analyze_drainage (domain, elevations));
        flood.emplace (
          detail::analyze_standing_water (domain, elevations, sea_level));
      }
      return { std::move (*drainage), std::move (*flood) };
    }
  }

  void TrailFormation::validate () const {
    if (!std::isfinite (surface_elevation_value (sea_level)) ||
        !std::isfinite ((minimum_catchment_area)
                          .numerical_value_in (moppe::u::m * moppe::u::m)) ||
        !std::isfinite ((maximum_catchment_area)
                          .numerical_value_in (moppe::u::m * moppe::u::m)) ||
        minimum_catchment_area <=
          0.0f * mp_units::si::metre * mp_units::si::metre ||
        maximum_catchment_area < minimum_catchment_area ||
        !std::isfinite (
          (minimum_height_above_sea).numerical_value_in (moppe::u::m)) ||
        minimum_height_above_sea < 0.0f * mp_units::si::metre ||
        !std::isfinite ((width).numerical_value_in (moppe::u::m)) ||
        width <= 0.0f * mp_units::si::metre ||
        !std::isfinite ((shoulder_blend).numerical_value_in (moppe::u::m)) ||
        shoulder_blend < 0.0f * mp_units::si::metre ||
        !std::isfinite ((maximum_cut).numerical_value_in (moppe::u::m)) ||
        maximum_cut < 0.0f * mp_units::si::metre ||
        !std::isfinite ((maximum_fill).numerical_value_in (moppe::u::m)) ||
        maximum_fill < 0.0f * mp_units::si::metre ||
        !std::isfinite (maximum_grade.numerical_value_in (mp_units::one)) ||
        maximum_grade < 0.0f * grade[mp_units::one] ||
        !std::isfinite (designed_grade.numerical_value_in (mp_units::one)) ||
        designed_grade < 0.0f * grade[mp_units::one] ||
        designed_grade > maximum_grade ||
        !std::isfinite (crossfall.numerical_value_in (mp_units::one)) ||
        crossfall < 0.0f * grade[mp_units::one] ||
        crossfall > 0.1f * grade[mp_units::one] || grading_iterations < 0 ||
        !std::isfinite (
          (home_base_water_distance).numerical_value_in (moppe::u::m)) ||
        home_base_water_distance <= 0.0f * mp_units::si::metre ||
        !std::isfinite (
          (home_base_pad_radius).numerical_value_in (moppe::u::m)) ||
        home_base_pad_radius <= 0.0f * mp_units::si::metre ||
        !std::isfinite (
          (desired_circuit_radius).numerical_value_in (moppe::u::m)) ||
        desired_circuit_radius <= 0.0f * mp_units::si::metre ||
        !std::isfinite ((highland_preference_height_above_sea)
                          .numerical_value_in (moppe::u::m)) ||
        highland_preference_height_above_sea <= 0.0f * mp_units::si::metre ||
        !std::isfinite ((alpine_avoidance_height_above_sea)
                          .numerical_value_in (moppe::u::m)) ||
        alpine_avoidance_height_above_sea <
          highland_preference_height_above_sea)
      throw std::invalid_argument ("trail formation parameters are invalid");
  }

  TrailNetwork
  detail::analyze_trail_network (const TerrainDomain& grid,
                                 std::span<const SurfaceElevation> elevations,
                                 const TrailFormation& parameters,
                                 const DrainageGraph& drainage,
                                 const FloodField& flood) {
    MOPPE_PROFILE_ZONE ("analyze_trail_network");
    parameters.validate ();
    if (drainage.width () != grid.width () ||
        drainage.height () != grid.height () ||
        flood.width () != grid.width () || flood.height () != grid.height ())
      throw std::invalid_argument (
        "trail network readings do not match terrain");

    PlanningGrid planner =
      planning_grid (grid, elevations, drainage, flood, parameters);
    std::optional<CoarseCircuitPlan> chosen;
    std::vector<CellIndex> chosen_cells;
    const std::vector<HomeBaseSite> sites =
      choose_home_bases (planner, parameters);
    struct SiteExploration {
      std::optional<CoarseCircuitPlan> expedition;
      std::string failure;
      std::exception_ptr unexpected_error;
    };
    std::vector<SiteExploration> site_results (sites.size ());
    const std::size_t planner_nodes =
      static_cast<std::size_t> (planner.width) * planner.height;
    // Bound concurrent SearchWorkspaces to ~1 GiB total so 40–160 km worlds
    // never spike multi-gigabyte per-thread state tables while 10 km keeps
    // full thread width.
    const std::size_t bytes_per_workspace =
      planner_nodes * (static_cast<std::size_t> (states_per_node) *
                         sizeof (SearchWorkspace::State) +
                       sizeof (SearchWorkspace::NodeCache) + 4);
    constexpr std::size_t workspace_budget = std::size_t { 1024 } * 1024 * 1024;
    const std::size_t memory_threads = std::max<std::size_t> (
      1, workspace_budget / std::max<std::size_t> (1, bytes_per_workspace));
    const std::size_t site_threads =
      std::min ({ parallel_width (), sites.size (), memory_threads });
    const auto run_site = [&] (std::size_t index, SearchWorkspace& workspace) {
      try {
        site_results[index].expedition =
          explore_circuit (planner,
                           sites[index],
                           parameters,
                           workspace,
                           site_results[index].failure);
      } catch (const std::runtime_error& error) {
        // An expedition can fail to find a focus while another base succeeds.
        site_results[index].failure = error.what ();
      } catch (...) {
        site_results[index].unexpected_error = std::current_exception ();
      }
    };
    if (site_threads <= 1) {
      SearchWorkspace workspace (planner_nodes);
      for (std::size_t i = 0; i < sites.size (); ++i)
        run_site (i, workspace);
    } else {
      std::atomic<std::size_t> next_site { 0 };
      const auto worker = [&] {
        SearchWorkspace workspace (planner_nodes);
        for (std::size_t i = next_site.fetch_add (1, std::memory_order_relaxed);
             i < sites.size ();
             i = next_site.fetch_add (1, std::memory_order_relaxed))
          run_site (i, workspace);
      };
      std::vector<std::jthread> workers;
      workers.reserve (site_threads - 1);
      for (std::size_t t = 1; t < site_threads; ++t)
        workers.emplace_back (worker);
      worker ();
    }
    std::vector<std::string> failures;
    for (std::size_t i = 0; i < sites.size (); ++i) {
      SiteExploration& result = site_results[i];
      if (result.unexpected_error)
        std::rethrow_exception (result.unexpected_error);
      if (!result.expedition) {
        failures.push_back (std::move (result.failure));
        continue;
      }
      if (chosen) {
        const bool better = result.expedition->collapsed == chosen->collapsed
                              ? result.expedition->score < chosen->score
                              : chosen->collapsed;
        if (!better)
          continue;
      }
      std::vector<CellIndex> cells =
        expand_circuit (planner, result.expedition->circuit);
      if (cells.size () >= 4 && circuit_is_contiguous (grid, cells)) {
        chosen = std::move (result.expedition);
        chosen_cells = std::move (cells);
      } else {
        failures.emplace_back (
          "coarse route did not expand to a contiguous fine-grid circuit");
      }
    }
    if (!chosen) {
      std::ostringstream message;
      message << "no home-base expedition found a complete trail circuit";
      bool first = true;
      for (std::size_t i = 0; i < failures.size (); ++i) {
        if (std::find (failures.begin (), failures.begin () + i, failures[i]) !=
            failures.begin () + i)
          continue;
        const std::size_t repetitions = static_cast<std::size_t> (
          std::count (failures.begin (), failures.end (), failures[i]));
        message << (first ? ": " : "; ") << repetitions << "x " << failures[i];
        first = false;
      }
      throw std::runtime_error (message.str ());
    }
    const std::size_t home_base = chosen->home_base;
    const std::size_t focus = chosen->scenic_focus;
    const std::size_t left = chosen->left;
    const std::size_t far = chosen->far;
    const std::size_t right = chosen->right;
    TrailAlignment alignment = make_alignment (planner, chosen->circuit);

    const CellIndex home_base_cell { static_cast<std::uint32_t> (
      planner.source_cell (home_base)) };
    const CellIndex focus_cell { static_cast<std::uint32_t> (
      planner.source_cell (focus)) };
    const auto source_cell = [&planner] (std::size_t node) {
      return CellIndex { static_cast<std::uint32_t> (
        planner.source_cell (node)) };
    };
    TrailPlan plan { .home_base = home_base_cell,
                     .scenic_focus = focus_cell,
                     .control_sites = { home_base_cell,
                                        source_cell (left),
                                        source_cell (far),
                                        source_cell (right) },
                     .circuit = std::move (chosen_cells) };

    // Release the planning lattice and its edge table before allocating the
    // full-resolution trail influence and earthwork fields.
    planner.edges.clear ();
    planner.edges.shrink_to_fit ();
    planner.node_elevation.clear ();
    planner.node_elevation.shrink_to_fit ();
    planner.node_wet.clear ();
    planner.node_wet.shrink_to_fit ();
    planner.node_valley_term.clear ();
    planner.node_valley_term.shrink_to_fit ();
    planner.node_chart_edge.clear ();
    planner.node_chart_edge.shrink_to_fit ();

    return trace_trail_plan (
      grid, parameters, flood, std::move (plan), std::move (alignment));
  }

  TrailNetwork trace_trail_plan (const TerrainDomain& grid,
                                 const TrailFormation& parameters,
                                 const FloodField& flood,
                                 TrailPlan plan,
                                 TrailAlignment alignment) {
    parameters.validate ();
    const int width = static_cast<int> (grid.width ());
    const int height = static_cast<int> (grid.height ());
    const std::size_t count = grid.width () * grid.height ();
    const CellIndex home_base_cell = plan.home_base;
    if (flood.width () != grid.width () || flood.height () != grid.height () ||
        home_base_cell.value >= count)
      throw std::invalid_argument ("trail plan does not match terrain");

    spatial::LargeVector<TrailInfluence> influence (
      count, 0.0f * trail_influence[one]);
    spatial::LargeVector<HomeBaseInfluence> home_base_influence (
      count, 0.0f * terrain::home_base_influence[one]);
    // Unlike the constructed height stamp, the material footprint is a
    // distance to the continuous alignment: one on the centreline, falling
    // linearly to nothing at the formed width plus its shoulder. Each
    // consumer then cuts its own width from the same field -- a narrow dirt
    // tread, a grass verge, a wider forest corridor -- and bilinear sampling
    // of a distance keeps even a tread narrower than a grid cell legible.
    const meters_t half_width = 0.5f * parameters.width;
    const meters_t blend = parameters.shoulder_blend;
    const meters_t radius = half_width + blend;
    rasterize_trail_influence (grid, alignment, flood, radius, influence);

    const meters_t base_radius = parameters.home_base_pad_radius;
    const meters_t base_blend = std::max (6.0f * u::m, 0.45f * base_radius);
    const int base_reach_x =
      static_cast<int> (
        std::ceil (in_one ((base_radius + base_blend) / grid.spacing_x ()))) +
      1;
    const int base_reach_y =
      static_cast<int> (
        std::ceil (in_one ((base_radius + base_blend) / grid.spacing_z ()))) +
      1;
    const int base_x = static_cast<int> (home_base_cell.value % width);
    const int base_y = static_cast<int> (home_base_cell.value / width);
    for (int dy = -base_reach_y; dy <= base_reach_y; ++dy)
      for (int dx = -base_reach_x; dx <= base_reach_x; ++dx) {
        const int x = wrap_index (base_x + dx, width);
        const int y = wrap_index (base_y + dy, height);
        const meters_t distance = moppe::hypot (
          plan_displacement (static_cast<float> (dx) * grid.spacing_x (),
                             static_cast<float> (dy) * grid.spacing_z ()));
        const std::size_t cell = static_cast<std::size_t> (y) * width + x;
        if (flood.water_depth_m (cell) <= 1e-7f)
          home_base_influence[cell] =
            in_one (shoulder_ramp (distance, base_radius, base_blend)) *
            terrain::home_base_influence[one];
      }

    return { .domain = grid,
             .plan = std::move (plan),
             .alignment = std::move (alignment),
             .formed_width = parameters.width,
             .earthwork_delta =
               std::vector<ElevationChange> (count, elevation_change (0.0f)),
             .use = TrailUseMap (
               grid, std::move (influence), std::move (home_base_influence)) };
  }

  TrailNetwork
  detail::analyze_trail_network (const TerrainDomain& domain,
                                 std::span<const SurfaceElevation> elevations,
                                 const TrailFormation& parameters) {
    const auto [drainage, flood] =
      analyze_hydrology_pair (domain, elevations, parameters.sea_level);
    return analyze_trail_network (
      domain, elevations, parameters, drainage, flood);
  }

  TrailFormationResult
  detail::form_trails (const TerrainDomain& grid,
                       std::span<const SurfaceElevation> elevations,
                       const TrailFormation& parameters) {
    MOPPE_PROFILE_ZONE ("form_trails");
    parameters.validate ();
    const int width = static_cast<int> (grid.width ());
    const int height = static_cast<int> (grid.height ());
    const std::size_t count = grid.width () * grid.height ();
    const square_meters_t cell_area = grid.cell_area ();

    spatial::LargeVector<SurfaceElevation> original (count);
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < width; ++x)
        original[static_cast<std::size_t> (y) * width + x] =
          elevations[grid.offset ({ .column = static_cast<std::size_t> (x),
                                    .row = static_cast<std::size_t> (y) })];

    const auto [drainage, flood] =
      analyze_hydrology_pair (grid, elevations, parameters.sea_level);
    TrailNetwork network =
      analyze_trail_network (grid, elevations, parameters, drainage, flood);

    // Solve the vertical profile along arc-length samples of the continuous
    // alignment. Horizontal intent and longitudinal grade are deliberately
    // separate: the former says where the trail goes, while this pass says
    // what the bulldozer can build there within bounded cut and fill.
    const std::size_t alignment_count = network.alignment.points.size ();
    std::vector<SurfaceElevation> original_profile (alignment_count);
    for (std::size_t point = 0; point < alignment_count; ++point)
      original_profile[point] =
        sample_height (original, grid, network.alignment.points[point]);
    std::vector<SurfaceElevation> profile = original_profile;
    const grade_t maximum_grade = parameters.maximum_grade;
    const meters_t maximum_cut = parameters.maximum_cut;
    const meters_t maximum_fill = parameters.maximum_fill;
    for (int iteration = 0;
         iteration < count_value (parameters.grading_iterations);
         ++iteration) {
      for (std::size_t point = 0; point < alignment_count; ++point) {
        const std::size_t next = (point + 1) % alignment_count;
        const plan_position_t next_position =
          next ? network.alignment.points[next]
               : alignment_closure (network.alignment, grid);
        const ElevationChange allowed =
          rise_over (maximum_grade,
                     distance (network.alignment.points[point], next_position));
        const ElevationChange difference = profile[point] - profile[next];
        if (abs (difference) <= allowed)
          continue;
        const ElevationChange excess = abs (difference) - allowed;
        // Which way the excess runs: down from this point, or up to it.
        const float direction =
          difference > elevation_change (0.0f) ? 1.0f : -1.0f;
        profile[point] -= direction * 0.5f * excess;
        profile[next] += direction * 0.5f * excess;
        profile[point] = std::clamp (profile[point],
                                     original_profile[point] - maximum_cut,
                                     original_profile[point] + maximum_fill);
        profile[next] = std::clamp (profile[next],
                                    original_profile[next] - maximum_cut,
                                    original_profile[next] + maximum_fill);
      }
    }

    // Raster construction is derived from the nearest point on that same
    // alignment. The geometric core still grows to one source cell at coarse
    // resolutions so collision remains a continuous formed surface; the
    // independently generated material footprint retains the authored width.
    const meters_t authored_half_width = 0.5f * parameters.width;
    const meters_t half_width =
      std::max (authored_half_width,
                1.01f * std::max (grid.spacing_x (), grid.spacing_z ()));
    const meters_t blend = parameters.shoulder_blend;
    const meters_t radius = half_width + blend;
    const AlignmentRaster formation_raster =
      rasterize_alignment (grid, network.alignment, radius);

    // Pick the naturally lower side along the alignment, falling back to the
    // loop exterior where the ground is effectively level. The crossfall is
    // clamped to the authored tread width; a coarse preview may widen the
    // construction stamp for continuity, but must not magnify a
    // three-centimetres-per-metre drainage slope into a large terrace.
    const grade_t crossfall = parameters.crossfall;
    const meters_t probe_distance =
      std::max (authored_half_width,
                0.5f * std::min (grid.spacing_x (), grid.spacing_z ()));
    // Which side of the centreline each segment's tread falls toward: +1
    // along its left-hand normal, -1 against it, blended in between.
    std::vector<float> downhill_side (alignment_count, 1.0f);
    quantity<u::m * u::m, double> signed_area = 0.0 * u::m * u::m;
    for (std::size_t segment = 0; segment < alignment_count; ++segment) {
      const plan_position_t a = network.alignment.points[segment];
      const plan_position_t b = segment + 1 < alignment_count
                                  ? network.alignment.points[segment + 1]
                                  : alignment_closure (network.alignment, grid);
      signed_area += value_cast<double> (x_of (a)) * z_of (b) -
                     value_cast<double> (x_of (b)) * z_of (a);
    }
    const float exterior_side = signed_area >= 0.0 * u::m * u::m ? -1.0f : 1.0f;
    for (std::size_t segment = 0; segment < alignment_count; ++segment) {
      const plan_position_t a = network.alignment.points[segment];
      const plan_position_t b = segment + 1 < alignment_count
                                  ? network.alignment.points[segment + 1]
                                  : alignment_closure (network.alignment, grid);
      const plan_displacement_t along_segment = b - a;
      const meters_t segment_length = distance (a, b);
      if (segment_length <= 1e-5f * u::m)
        continue;
      const plan_position_t midpoint = a + along_segment * 0.5f;
      const plan_direction_t normal = plan_unit_direction (
        Vec2 (in_one (-z_of (along_segment) / segment_length),
              in_one (x_of (along_segment) / segment_length)));
      const SurfaceElevation positive_height = sample_height (
        original, grid, midpoint + along (normal, probe_distance));
      const SurfaceElevation negative_height = sample_height (
        original, grid, midpoint + along (normal, -probe_distance));
      const ElevationChange natural_difference =
        negative_height - positive_height;
      const float natural_side =
        natural_difference >= elevation_change (0.0f) ? 1.0f : -1.0f;
      const magnitude_t steepness =
        (abs (natural_difference) - elevation_change (0.05f)) /
        elevation_change (0.20f);
      const blend_weight_t transition = quantity_cast<blend_weight> (
        std::clamp (steepness, 0.0f * one, 1.0f * one));
      const blend_weight_t smooth_transition =
        in_one (transition) * in_one (transition) *
        (3.0f - 2.0f * in_one (transition)) * blend_weight[one];
      // On an unambiguously sloped sidehill, drain with gravity. Around a
      // ridge, saddle, or nearly level patch, ease toward the loop exterior
      // instead of letting tiny height noise flip the crossfall every couple
      // of metres.
      downhill_side[segment] =
        std::lerp (exterior_side, natural_side, in_one (smooth_transition));
    }

    spatial::LargeVector<SurfaceElevation> shaped = original;
    std::vector<ElevationChange> earthwork_delta (count,
                                                  elevation_change (0.0f));
    TrailFormationReport report;
    report.centerline_cells = cell_count (network.plan.circuit.size ());
    report.circuit_length = network.alignment.length;
    meters_f64_t absolute_change = 0.0 * u::m;
    meters_f64_t maximum_change = 0.0 * u::m;
    cubic_meters_f64_t cut_volume = 0.0 * u::m * u::m * u::m;
    cubic_meters_f64_t fill_volume = 0.0 * u::m * u::m * u::m;
    for (std::size_t cell = 0; cell < count; ++cell) {
      if (formation_raster.segment[cell] >= alignment_count ||
          flood.water_depth_m (cell) > 1e-7f)
        continue;
      const SurfaceElevation natural = original[cell];
      const std::size_t segment = formation_raster.segment[cell];
      const std::size_t next = (segment + 1) % alignment_count;
      const SurfaceElevation centerline = elevation_between (
        profile[segment], profile[next], formation_raster.segment_t[cell]);
      const meters_t across =
        std::clamp (formation_raster.signed_distance[cell],
                    -authored_half_width,
                    authored_half_width);
      const SurfaceElevation target =
        centerline - rise_over (crossfall * downhill_side[segment], across);
      const blend_weight_t influence =
        shoulder_ramp (formation_raster.distance[cell], half_width, blend);
      const SurfaceElevation formed =
        std::clamp (natural + in_one (influence) * (target - natural),
                    natural - maximum_cut,
                    natural + maximum_fill);
      const ElevationChange difference = formed - natural;
      const meters_f64_t change = as_length (difference);
      if (abs (change) <= 1e-6 * u::m)
        continue;
      shaped[cell] = formed;
      earthwork_delta[cell] = difference;
      ++report.shaped_cells;
      absolute_change += abs (change);
      maximum_change = std::max (maximum_change, abs (change));
      if (change < 0.0 * u::m)
        cut_volume += -change * cell_area;
      else
        fill_volume += change * cell_area;
    }
    report.cut_volume = cut_volume;
    report.fill_volume = fill_volume;
    report.maximum_absolute_change = maximum_change;
    if (report.shaped_cells)
      report.mean_absolute_change =
        absolute_change /
        static_cast<double> (count_value (report.shaped_cells));
    meters_f64_t grade_distance = 0.0 * u::m;
    meters_f64_t accumulated_rise = 0.0 * u::m;
    meters_f64_t maximum_height_above_sea = 0.0 * u::m;
    const meters_f64_t sea =
      static_cast<double> (surface_elevation_value (parameters.sea_level)) *
      u::m;
    for (std::size_t point = 0; point < alignment_count; ++point) {
      const std::size_t next = (point + 1) % alignment_count;
      const plan_position_t next_position =
        next ? network.alignment.points[next]
             : alignment_closure (network.alignment, grid);
      const meters_f64_t run =
        distance (network.alignment.points[point], next_position);
      const meters_f64_t elevation =
        static_cast<double> (surface_elevation_value (
          sample_height (shaped, grid, network.alignment.points[point]))) *
        u::m;
      maximum_height_above_sea =
        std::max (maximum_height_above_sea, elevation - sea);
      if (run <= 0.0 * u::m)
        continue;
      const meters_f64_t rise = as_length (
        abs (sample_height (shaped, grid, network.alignment.points[point]) -
             sample_height (shaped, grid, next_position)));
      const grade_f64_t segment_grade = quantity_cast<grade> (rise / run);
      grade_distance += run;
      accumulated_rise += rise;
      report.maximum_centerline_step =
        std::max (report.maximum_centerline_step, run);
      report.maximum_centerline_grade =
        std::max (report.maximum_centerline_grade, segment_grade);
      if (segment_grade > maximum_grade + 1e-5f * grade[one])
        ++report.grade_exceptions;
    }
    if (grade_distance > 0.0 * u::m)
      report.mean_centerline_grade =
        quantity_cast<grade> (accumulated_rise / grade_distance);
    report.maximum_centerline_height_above_sea = maximum_height_above_sea;
    network.earthwork_delta = std::move (earthwork_delta);
    return { .heights = std::move (shaped),
             .network = std::move (network),
             .report = report };
  }
}
