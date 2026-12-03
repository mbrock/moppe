#include <moppe/terrain/waterline.hh>

#include <moppe/parallel.hh>
#include <moppe/profile.hh>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <vector>

namespace moppe::terrain {
  namespace {
    // Every lattice edge crosses the waterline at most once (the
    // bilinear difference is linear along an edge), so a crossing is
    // identified by its edge: 2 * node + 0 horizontal (toward +x),
    // 2 * node + 1 vertical (toward +y).
    struct WaterlineCrossing {
      std::uint64_t key = 0;
      plan_position_t at;
      std::uint32_t link[2] = { no_link, no_link };
      WaterBodyId body = no_water_body;
      std::uint8_t degree = 0;
      bool has_body = false;
      bool visited = false;

      static constexpr std::uint32_t no_link =
        std::numeric_limits<std::uint32_t>::max ();
    };

    struct RawSegment {
      std::uint64_t a;
      std::uint64_t b;
      WaterBodyId body;
    };
  }

  Waterline
  detail::extract_waterline (const TerrainDomain& grid,
                             std::span<const SurfaceElevation> elevations,
                             std::span<const SurfaceElevation> surface,
                             const WaterBodyMembership& water_bodies,
                             ElevationChange wet_epsilon) {
    MOPPE_PROFILE_ZONE ("extract_waterline");
    if (!isfinite (wet_epsilon) || wet_epsilon < ElevationChange::zero ())
      throw std::invalid_argument ("waterline epsilon must be non-negative");
    const std::size_t width = grid.width ();
    const std::size_t height = grid.height ();
    const std::size_t count = width * height;
    if (surface.size () != count)
      throw std::invalid_argument ("water surface does not match terrain");
    if (water_bodies.size () != count)
      throw std::invalid_argument ("lake census does not match terrain");
    // Signed wetness at each lattice node; positive is wet.  The
    // painted sheet holds ground height in dry cells, so this field is
    // clamped on the dry side: it decides topology (which corners are
    // wet), while crossing positions come from extending the wet
    // side's level across the edge below.
    const auto ground = [&] (std::size_t x, std::size_t y) {
      return elevations[y * width + x];
    };
    const auto sheet = [&] (std::size_t x, std::size_t y) {
      return surface[y * width + x];
    };
    const auto field = [&] (std::size_t x, std::size_t y) -> ElevationChange {
      return sheet (x, y) - ground (x, y) - wet_epsilon;
    };
    const ElevationChange dry = ElevationChange::zero ();
    const meters_t spacing_x = grid.spacing_x ();
    const meters_t spacing_y = grid.spacing_z ();
    const std::span<const WaterBodyId> body_values = water_bodies.values ();

    constexpr std::uint64_t no_key = std::numeric_limits<std::uint64_t>::max ();
    const auto crossing_key =
      [&] (std::size_t x, std::size_t y, bool vertical) -> std::uint64_t {
      return 2 * static_cast<std::uint64_t> (y * width + x) +
             (vertical ? 1 : 0);
    };
    // The crossing along a mixed edge: water is locally flat, so the
    // wet corner's level extends across the edge and meets the ground
    // slope where the shoreline actually sits.  A clamped dry-side
    // sheet (ground height in dry cells) carries no gradient of its
    // own, so interpolating the raw difference would pin every
    // crossing onto the dry lattice node -- the staircase this
    // extraction exists to remove.
    const auto make_crossing = [&] (std::size_t ax,
                                    std::size_t ay,
                                    std::size_t bx,
                                    std::size_t by,
                                    bool vertical,
                                    ElevationChange fa,
                                    ElevationChange fb) -> WaterlineCrossing {
      const std::uint64_t key = crossing_key (ax, ay, vertical);
      const bool a_wet = fa > dry;
      const SurfaceElevation level_wet =
        a_wet ? sheet (ax, ay) : sheet (bx, by);
      const SurfaceElevation dry_z = a_wet ? ground (bx, by) : ground (ax, ay);
      // Extended field at the dry end; a dry corner sitting below the
      // wet level (a steep undercut) keeps a token negative value so
      // the crossing stays on the edge.
      const ElevationChange dry_extended = std::min (
        level_wet - dry_z - wet_epsilon, -1e-9f * surface_elevation[u::m]);
      const ElevationChange fa_extended = a_wet ? fa : dry_extended;
      const ElevationChange fb_extended = a_wet ? dry_extended : fb;
      // How far along the edge from a to b.
      const proportion_t s =
        quantity_cast<proportion> (fa_extended / (fa_extended - fb_extended));
      const proportion_t none = 0.0f * proportion[one];
      return WaterlineCrossing {
        .key = key,
        .at = plan_position (
          meters_t ((static_cast<float> (ax) * one + (vertical ? none : s)) *
                    spacing_x),
          meters_t ((static_cast<float> (ay) * one + (vertical ? s : none)) *
                    spacing_y)),
      };
    };

    // Scan fixed row blocks in parallel. Each lattice edge on the torus is the
    // bottom (horizontal) or left (vertical) edge of a unique cell (x, y), so
    // emitting those two crossings in row-major order produces every crossing
    // exactly once and already sorted by edge key.
    constexpr std::size_t rows_per_block = 64;
    const std::size_t block_count =
      (height + rows_per_block - 1) / rows_per_block;
    std::vector<std::vector<WaterlineCrossing>> block_crossings (block_count);
    std::vector<std::vector<RawSegment>> block_segments (block_count);
    std::vector<std::uint32_t> row_crossing_counts (height, 0);

    parallel_for (block_count, 1, [&] (std::size_t b_begin, std::size_t b_end) {
      for (std::size_t block = b_begin; block < b_end; ++block) {
        const std::size_t y_begin = block * rows_per_block;
        const std::size_t y_end = std::min (height, y_begin + rows_per_block);
        auto& local_crossings = block_crossings[block];
        auto& local_segments = block_segments[block];
        for (std::size_t y = y_begin; y < y_end; ++y) {
          const std::size_t y1 = y + 1 < height ? y + 1 : 0;
          const std::size_t row0 = y * width;
          const std::size_t row1 = y1 * width;
          const std::size_t before_row = local_crossings.size ();
          ElevationChange f00 = field (0, y);
          ElevationChange f01 = field (0, y1);
          const ElevationChange f00_first = f00;
          const ElevationChange f01_first = f01;
          bool wet00 = f00 > dry;
          bool wet01 = f01 > dry;
          const bool wet00_first = wet00;
          const bool wet01_first = wet01;
          for (std::size_t x = 0; x < width; ++x) {
            const std::size_t x1 = x + 1 < width ? x + 1 : 0;
            const ElevationChange f10 = x1 != 0 ? field (x1, y) : f00_first;
            const ElevationChange f11 = x1 != 0 ? field (x1, y1) : f01_first;
            const bool wet10 = x1 != 0 ? (f10 > dry) : wet00_first;
            const bool wet11 = x1 != 0 ? (f11 > dry) : wet01_first;
            const unsigned mask = (wet00 ? 1u : 0u) | (wet10 ? 2u : 0u) |
                                  (wet01 ? 4u : 0u) | (wet11 ? 8u : 0u);
            if (mask != 0u && mask != 15u) {
              const bool has_bottom = wet00 != wet10;
              const bool has_left = wet00 != wet01;
              const std::uint64_t bottom =
                has_bottom ? crossing_key (x, y, false) : no_key;
              const std::uint64_t right =
                wet10 != wet11 ? crossing_key (x1, y, true) : no_key;
              const std::uint64_t top =
                wet01 != wet11 ? crossing_key (x, y1, false) : no_key;
              const std::uint64_t left =
                has_left ? crossing_key (x, y, true) : no_key;

              if (has_bottom)
                local_crossings.push_back (
                  make_crossing (x, y, x1, y, false, f00, f10));
              if (has_left)
                local_crossings.push_back (
                  make_crossing (x, y, x, y1, true, f00, f01));

              // The wet body beside this stretch: the smallest wet corner.
              WaterBodyId body = no_water_body;
              const std::size_t corner_nodes[4] = {
                row0 + x, row0 + x1, row1 + x, row1 + x1
              };
              for (int corner = 0; corner < 4; ++corner)
                if ((mask & (1u << corner)) != 0 &&
                    body_values[corner_nodes[corner]] != no_water_body) {
                  body = body_values[corner_nodes[corner]];
                  break;
                }

              const auto emit = [&] (std::uint64_t a, std::uint64_t b) {
                local_segments.push_back ({ a, b, body });
              };

              switch (mask) {
              case 1u:
              case 14u:
                emit (left, bottom);
                break;
              case 2u:
              case 13u:
                emit (bottom, right);
                break;
              case 4u:
              case 11u:
                emit (left, top);
                break;
              case 8u:
              case 7u:
                emit (top, right);
                break;
              case 3u:
              case 12u:
                emit (left, right);
                break;
              case 5u:
              case 10u:
                emit (bottom, top);
                break;
              case 6u:
              case 9u: {
                // Saddle: resolve by the bilinear center, matching the sign
                // convention of the corners it joins.
                const ElevationChange center = 0.25f * (f00 + f10 + f01 + f11);
                const bool center_wet = center > dry;
                const bool corners_00_11_wet = mask == 9u;
                // The boundary isolates whichever corner pair disagrees with
                // the center: dry corners when the middle is wet, wet
                // corners when it is dry.
                if (center_wet != corners_00_11_wet) {
                  emit (left, bottom);
                  emit (top, right);
                } else {
                  emit (left, top);
                  emit (bottom, right);
                }
                break;
              }
              default:
                break;
              }
            }
            f00 = f10;
            f01 = f11;
            wet00 = wet10;
            wet01 = wet11;
          }
          row_crossing_counts[y] =
            static_cast<std::uint32_t> (local_crossings.size () - before_row);
        }
      }
    });

    std::vector<std::uint32_t> row_offset (height + 1, 0);
    for (std::size_t y = 0; y < height; ++y)
      row_offset[y + 1] = row_offset[y] + row_crossing_counts[y];
    const std::size_t total_crossings = row_offset[height];

    std::vector<WaterlineCrossing> crossings;
    crossings.reserve (total_crossings);
    for (auto& local : block_crossings)
      crossings.insert (crossings.end (), local.begin (), local.end ());

    // Link crossings through their segments in exact row-major cell order;
    // every crossing meets at most two segments (one per adjacent cell side).
    const std::uint64_t row_stride = 2 * static_cast<std::uint64_t> (width);
    const auto find_crossing = [&] (std::uint64_t key) -> std::uint32_t {
      const std::size_t row = static_cast<std::size_t> (key / row_stride);
      const auto first = crossings.begin () + row_offset[row];
      const auto last = crossings.begin () + row_offset[row + 1];
      const auto it = std::lower_bound (
        first,
        last,
        key,
        [] (const WaterlineCrossing& crossing, std::uint64_t target) {
          return crossing.key < target;
        });
      return static_cast<std::uint32_t> (it - crossings.begin ());
    };

    for (const auto& local_segments : block_segments)
      for (const RawSegment& segment : local_segments) {
        const std::uint32_t a = find_crossing (segment.a);
        const std::uint32_t b = find_crossing (segment.b);
        WaterlineCrossing& ca = crossings[a];
        WaterlineCrossing& cb = crossings[b];
        if (ca.degree < 2)
          ca.link[ca.degree++] = b;
        if (cb.degree < 2)
          cb.link[cb.degree++] = a;
        if (!ca.has_body) {
          ca.body = segment.body;
          ca.has_body = true;
        }
        if (!cb.has_body) {
          cb.body = segment.body;
          cb.has_body = true;
        }
      }

    // Deterministic chains: crossings are already in ascending edge-key order,
    // open chains claimed before loops.
    Waterline waterline { .domain = grid };

    const auto walk = [&] (std::uint32_t start, bool closed) {
      WaterlineContour contour { .closed = closed };
      contour.body = crossings[start].body;
      std::uint32_t previous = WaterlineCrossing::no_link;
      std::uint32_t current = start;
      while (current != WaterlineCrossing::no_link) {
        WaterlineCrossing& node = crossings[current];
        if (node.visited)
          break;
        node.visited = true;
        contour.points.push_back (node.at);
        const std::uint32_t next =
          node.link[0] != previous ? node.link[0] : node.link[1];
        previous = current;
        current = next;
        if (closed && current == start)
          break;
      }
      if (contour.size () >= 2)
        waterline.contours.push_back (std::move (contour));
    };

    for (std::uint32_t index = 0; index < total_crossings; ++index)
      if (!crossings[index].visited && crossings[index].degree == 1)
        walk (index, false);
    for (std::uint32_t index = 0; index < total_crossings; ++index)
      if (!crossings[index].visited)
        walk (index, true);

    return waterline;
  }

  WaterlineProximity waterline_proximity (const Waterline& waterline,
                                          meters_t band) {
    MOPPE_PROFILE_ZONE ("waterline_proximity");
    if (!isfinite (band) || band <= 0.0f * u::m)
      throw std::invalid_argument ("waterline band must be positive");
    const TerrainDomain& grid = waterline.domain;
    const std::size_t width = grid.width ();
    const std::size_t height = grid.height ();
    const std::size_t count = width * height;
    const int width_i = static_cast<int> (width);
    const int height_i = static_cast<int> (height);
    const meters_t spacing_x = grid.spacing_x ();
    const meters_t spacing_y = grid.spacing_z ();
    const meters_t world_x = spacing_x * static_cast<float> (width);
    const meters_t world_y = spacing_y * static_cast<float> (height);

    spatial::LargeVector<WaterlineDistance> distance (count,
                                                      WaterlineDistance (band));

    // Bucket segments by lattice cell in flat row-major CSR storage so each
    // output row band can be computed in parallel without heap-per-bucket
    // allocations or hash lookups.
    struct ShoreSegment {
      meters_t ax, ay, bx, by, mid_x, mid_y;
    };
    struct PlacedSegment {
      int bx;
      int by;
      ShoreSegment segment;
    };
    std::size_t total_stretches = 0;
    for (const WaterlineContour& contour : waterline.contours)
      if (contour.size () > 0)
        total_stretches +=
          contour.closed ? contour.size () : contour.size () - 1;
    if (total_stretches == 0)
      return WaterlineProximity (grid, std::move (distance));

    std::vector<PlacedSegment> placed;
    placed.reserve (total_stretches);
    std::vector<std::uint32_t> row_counts (height, 0);
    for (const WaterlineContour& contour : waterline.contours) {
      const std::size_t points = contour.size ();
      if (points == 0)
        continue;
      const std::size_t stretches = contour.closed ? points : points - 1;
      for (std::size_t i = 0; i < stretches; ++i) {
        const std::size_t j = (i + 1) % points;
        ShoreSegment segment { x_of (contour.points[i]),
                               z_of (contour.points[i]),
                               x_of (contour.points[j]),
                               z_of (contour.points[j]),
                               0.0f * u::m,
                               0.0f * u::m };
        // A closed contour's return stretch may cross the torus seam;
        // minimum-image its far end next to the near one.
        if (segment.bx - segment.ax > 0.5f * world_x)
          segment.bx -= world_x;
        if (segment.ax - segment.bx > 0.5f * world_x)
          segment.bx += world_x;
        if (segment.by - segment.ay > 0.5f * world_y)
          segment.by -= world_y;
        if (segment.ay - segment.by > 0.5f * world_y)
          segment.by += world_y;
        segment.mid_x = 0.5f * (segment.ax + segment.bx);
        segment.mid_y = 0.5f * (segment.ay + segment.by);
        const int bx =
          wrap_index (static_cast<int> (std::floor (
                        (segment.mid_x / spacing_x).numerical_value_in (one))),
                      width_i);
        const int by =
          wrap_index (static_cast<int> (std::floor (
                        (segment.mid_y / spacing_y).numerical_value_in (one))),
                      height_i);
        ++row_counts[static_cast<std::size_t> (by)];
        placed.push_back ({ bx, by, segment });
      }
    }

    std::vector<std::uint32_t> row_seg_offset (height + 1, 0);
    for (std::size_t y = 0; y < height; ++y)
      row_seg_offset[y + 1] = row_seg_offset[y] + row_counts[y];
    std::vector<std::uint32_t> row_write = row_seg_offset;
    std::vector<PlacedSegment> by_row (placed.size ());
    for (const PlacedSegment& item : placed)
      by_row[row_write[static_cast<std::size_t> (item.by)]++] = item;

    struct CellBucket {
      int bx;
      std::uint32_t begin;
      std::uint32_t end;
    };
    std::vector<ShoreSegment> shore (by_row.size ());
    std::vector<CellBucket> buckets;
    buckets.reserve (by_row.size ());
    std::vector<std::uint32_t> row_bucket_offset (height + 1, 0);
    for (std::size_t y = 0; y < height; ++y) {
      const std::uint32_t begin = row_seg_offset[y];
      const std::uint32_t end = row_seg_offset[y + 1];
      if (begin < end) {
        std::sort (by_row.begin () + begin,
                   by_row.begin () + end,
                   [] (const PlacedSegment& lhs, const PlacedSegment& rhs) {
                     return lhs.bx < rhs.bx;
                   });
        std::uint32_t cursor = begin;
        while (cursor < end) {
          const int bx = by_row[cursor].bx;
          const std::uint32_t group_begin = cursor;
          while (cursor < end && by_row[cursor].bx == bx) {
            shore[cursor] = by_row[cursor].segment;
            ++cursor;
          }
          buckets.push_back ({ bx, group_begin, cursor });
        }
      }
      row_bucket_offset[y + 1] = static_cast<std::uint32_t> (buckets.size ());
    }

    const int reach_x = static_cast<int> (std::ceil (
                          (band / spacing_x).numerical_value_in (one))) +
                        1;
    const int reach_y = static_cast<int> (std::ceil (
                          (band / spacing_y).numerical_value_in (one))) +
                        1;

    const auto point_segment_distance =
      [&] (meters_t px, meters_t py, const ShoreSegment& segment) -> meters_t {
      meters_t ax = segment.ax, ay = segment.ay;
      meters_t bx = segment.bx, by = segment.by;
      // Bring the segment into the node's minimum image.
      const meters_t shift_x =
        std::round (((px - segment.mid_x) / world_x).numerical_value_in (one)) *
        world_x;
      const meters_t shift_y =
        std::round (((py - segment.mid_y) / world_y).numerical_value_in (one)) *
        world_y;
      ax += shift_x;
      bx += shift_x;
      ay += shift_y;
      by += shift_y;
      const meters_t dx = bx - ax, dy = by - ay;
      const square_meters_t length2 = dx * dx + dy * dy;
      // How far along the stretch the nearest point lies.
      const proportion_t t =
        length2 > square_meters_t::zero ()
          ? std::clamp (
              proportion_t (((px - ax) * dx + (py - ay) * dy) / length2),
              0.0f * proportion[one],
              1.0f * proportion[one])
          : 0.0f * proportion[one];
      const meters_t cx = meters_t (ax + t * dx) - px;
      const meters_t cy = meters_t (ay + t * dy) - py;
      return sqrt (cx * cx + cy * cy);
    };

    // Exact distances for every node within the band of a bucketed
    // cell; everything farther keeps the clamp. Each worker owns a disjoint
    // strip of output rows [y_begin, y_end).
    parallel_for (height, 16, [&] (std::size_t y_begin, std::size_t y_end) {
      const auto process_bucket_row = [&] (int by) {
        const std::uint32_t b_begin =
          row_bucket_offset[static_cast<std::size_t> (by)];
        const std::uint32_t b_end =
          row_bucket_offset[static_cast<std::size_t> (by) + 1];
        if (b_begin == b_end)
          return;
        for (int dy = -reach_y; dy <= reach_y; ++dy) {
          const int ny = wrap_index (by + dy, height_i);
          const std::size_t ny_u = static_cast<std::size_t> (ny);
          if (ny_u < y_begin || ny_u >= y_end)
            continue;
          const meters_t py = static_cast<float> (ny) * spacing_y;
          WaterlineDistance* const row_dist = distance.data () + ny_u * width;
          for (std::uint32_t bi = b_begin; bi < b_end; ++bi) {
            const CellBucket& bucket = buckets[bi];
            const int bx = bucket.bx;
            const bool inside_x = bx >= reach_x && bx + reach_x < width_i;
            for (int dx = -reach_x; dx <= reach_x; ++dx) {
              const int nx = inside_x ? bx + dx : wrap_index (bx + dx, width_i);
              const meters_t px = static_cast<float> (nx) * spacing_x;
              WaterlineDistance best = row_dist[nx];
              for (std::uint32_t si = bucket.begin; si < bucket.end; ++si)
                best = std::min (best,
                                 WaterlineDistance (
                                   point_segment_distance (px, py, shore[si])));
              row_dist[nx] = best;
            }
          }
        }
      };

      const std::size_t span_rows = y_end - y_begin;
      if (span_rows + 2 * static_cast<std::size_t> (reach_y) >= height) {
        for (int by = 0; by < height_i; ++by)
          process_bucket_row (by);
      } else {
        const int last_offset = static_cast<int> (span_rows) - 1 + reach_y;
        for (int offset = -reach_y; offset <= last_offset; ++offset)
          process_bucket_row (
            wrap_index (static_cast<int> (y_begin) + offset, height_i));
      }
    });

    return WaterlineProximity (grid, std::move (distance));
  }
}
