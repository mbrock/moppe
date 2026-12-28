#include <moppe/terrain/roads.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::terrain {
  // Routes can retrace a bus road with different sample spacing or in
  // reverse. Both still have their own itinerary and chainage. If a
  // complete crossing fits on the same wider road, share its physical
  // deck, including the approaches and parapets. A fork partway across,
  // parallel roads and a mere intersection keep separate structures.
  void RoadSurface::share_crossings (const RoadNetwork& network,
                                     const BucketLists& buckets,
                                     const std::vector<bool>& paved) {
    std::vector<std::size_t> order;
    for (std::size_t i = 0; i < network.roads.size (); ++i) {
      const auto& road = network.roads[i];
      if (road.kind == Road::Kind::Road && !road.bridges.empty () &&
          road.heights.size () == road.points.size ())
        order.push_back (i);
    }
    const auto width = [&] (std::size_t i) {
      const auto tier = network.roads[i].tier;
      return tier == WayTier::Count
               ? m_formation.half_width + m_formation.shoulder
               : tier_spec (tier).half_width + tier_spec (tier).shoulder;
    };
    std::stable_sort (order.begin (), order.end (), [&] (auto a, auto b) {
      return width (a) == width (b) ? paved[a] && !paved[b]
                                    : width (a) > width (b);
    });
    const auto start = [&] (std::size_t i) {
      return i ? m_road_ends[i - 1].end : 0u;
    };
    const auto joined = [&] (plan_position_t p,
                             std::uint32_t s,
                             meters_t margin,
                             plan_displacement_t step) {
      const auto& [ax, az, bx, bz] = m_rows[rows_per_segment * s];
      const auto v = plan_position (bx, bz) - plan_position (ax, az);
      const auto length = hypot (v);
      if (length < .001f * u::m ||
          abs (dot (step, v)) < .85f * hypot (step) * length)
        return false;
      const auto d = torus_offset (plan_position (ax, az), p, m_period);
      const auto t = std::clamp (
        (dot (v, d) / dot (v, v)).numerical_value_in (one), 0.f, 1.f);
      return hypot (d - v * t) <= margin;
    };
    const auto follows = [&] (const Road& road,
                              const RoadBridge& b,
                              std::size_t host) {
      // The centreline must stay inside the kerbs, all the way to
      // both banks. Sample long edges too, even over a world seam.
      const auto margin = width (host) - .65f * u::m;
      for (auto k = b.first; k < b.last; ++k) {
        const auto step = road.points[k + 1] - road.points[k];
        const int steps =
          std::max (1,
                    int (std::ceil (
                      (hypot (step) / (3.f * u::m)).numerical_value_in (one))));
        for (int j = k == b.first ? 0 : 1; j <= steps; ++j) {
          const auto p = road.points[k] + step * (float (j) / float (steps));
          const auto& near = buckets[bucket_at (wrap (p, m_period))];
          if (!std::ranges::any_of (near, [&] (auto s) {
                return s >= start (host) && s < m_road_ends[host].end &&
                       joined (p, s, margin, step);
              }))
            return false;
        }
      }
      return true;
    };
    std::vector<bool> built (network.roads.size ());
    for (auto i : order) {
      const auto& road = network.roads[i];
      for (const auto& b : road.bridges) {
        if (b.last <= b.first || b.last >= road.points.size ())
          continue;
        // A single span can replace two short bridges with dry land
        // in between. The midpoint alone can miss both structures.
        bool shared = false;
        for (auto k = b.first; !shared && k < b.last; ++k) {
          const auto axis = road.points[k + 1] - road.points[k];
          const auto mid = road.points[k] + axis * .5f;
          for (auto s : buckets[bucket_at (wrap (mid, m_period))]) {
            if (m_rows[rows_per_segment * s + 1][3] != 2.f ||
                (!m_shared.empty () && m_shared[s]))
              continue;
            const auto other = link ({ .found = true, .segment = s });
            if (other && built[other->road] &&
                joined (mid, s, width (other->road), axis) &&
                follows (road, b, other->road)) {
              shared = true;
              break;
            }
          }
        }
        if (shared) {
          if (m_shared.empty ())
            m_shared.resize (m_segment_count);
          std::fill (m_shared.begin () + start (i) + b.first,
                     m_shared.begin () + start (i) + b.last,
                     true);
        }
      }
      built[i] = true;
    }
  }

  std::span<const RoadSurface::Parapet>
  RoadSurface::parapets (std::uint32_t segment) const {
    static constexpr std::array<Parapet, 2> both { { { .side = -1 },
                                                     { .side = 1 } } };
    const auto p =
      std::ranges::lower_bound (m_junctions, segment, {}, &Junction::segment);
    if (p != m_junctions.end () && p->segment == segment)
      return p->rails;
    return both;
  }

  std::span<const RoadSurface::Parapet>
  RoadSurface::parapets (std::size_t road, std::size_t first) const {
    if (road >= m_road_ends.size ())
      return {};
    const auto start = road ? m_road_ends[road - 1].end : 0u;
    if (first >= m_road_ends[road].end - start)
      return {};
    return parapets (static_cast<std::uint32_t> (start + first));
  }

  // Some tracks join partway across a river. Clip each rail against
  // the other deck's sides, ends and height. This leaves an opening
  // at a level junction. Only split spans need an entry in the table.
  void RoadSurface::cut_parapets () {
    for (std::uint32_t s = 0; s < m_segment_count; ++s) {
      const auto base = rows_per_segment * s;
      if (m_rows[base + 1][3] != 2.f || (!m_shared.empty () && m_shared[s]))
        continue;
      const auto owner = link ({ .found = true, .segment = s });
      if (!owner)
        continue;
      const auto& ends = m_rows[base];
      const auto span = deck (s, plan_position (ends[0], ends[1]));
      const auto a = plan (span.a), b = plan (span.b);
      const auto length = hypot (b - a);
      if (length < .001f * u::m)
        continue;
      const auto mid = a + (b - a) * .5f;
      const auto edge = span.half_width + .30f * u::m;
      const auto side = plan_unit_direction (
        Vec2 (-meters_value (z_of (b - a)), meters_value (x_of (b - a))) /
        meters_value (length));
      std::vector<Parapet> rails;
      bool clipped = false;
      for (const auto other : bridge_segments_near (mid, .5f * length + edge)) {
        const auto host = link ({ .found = true, .segment = other });
        if (!host || host->road == owner->road)
          continue;
        const auto joining = deck (other, mid);
        const auto run = plan (joining.b) - plan (joining.a);
        const auto len = hypot (run);
        if (len < .001f * u::m)
          continue;
        const auto way = plan_value (run) / meters_value (len);
        const auto rise = ((y_of (joining.b) - y_of (joining.a)) / len)
                            .numerical_value_in (one);
        for (const int sign : { -1, 1 }) {
          const auto offset = along (side, static_cast<float> (sign) * edge);
          const auto va = plan_value (a + offset - plan (joining.a));
          const auto vb = plan_value (b + offset - plan (joining.a));
          const meters_t x0 = dot (way, va) * u::m, x1 = dot (way, vb) * u::m;
          const auto normal = Vec2 (-way.z (), way.x ());
          auto lo = 0.f * blend_weight[one], hi = 1.f * blend_weight[one];
          const auto clip =
            [&] (meters_t p, meters_t q, meters_t min, meters_t max) {
              if (abs (q - p) < .001f * u::m)
                return p >= min && p <= max;
              auto f = ((min - p) / (q - p)).numerical_value_in (one) *
                       blend_weight[one];
              auto g = ((max - p) / (q - p)).numerical_value_in (one) *
                       blend_weight[one];
              lo = std::max (lo, std::min (f, g));
              hi = std::min (hi, std::max (f, g));
              return hi > lo;
            };
          const auto half = joining.half_width + .5f * u::m;
          if (!clip (x0, x1, -.5f * u::m, len + .5f * u::m) ||
              !clip (dot (normal, va) * u::m,
                     dot (normal, vb) * u::m,
                     -half,
                     half) ||
              !clip (y_of (span.a) - y_of (joining.a) - rise * x0,
                     y_of (span.b) - y_of (joining.a) - rise * x1,
                     -.45f * u::m,
                     .45f * u::m))
            continue;

          if (!clipped) {
            rails = { { .side = -1 }, { .side = 1 } };
            clipped = true;
          }
          // Subtract the opening. The adjoining segment may have
          // already cut one or both of its ends.
          const auto n = rails.size ();
          for (std::size_t i = 0; i < n; ++i) {
            auto& rail = rails[i];
            if (rail.side != sign || hi <= rail.first || lo >= rail.last)
              continue;
            const auto last = rail.last;
            rail.last = lo;
            if (hi < last)
              rails.push_back ({ sign, hi, last });
          }
        }
      }
      if (clipped) {
        std::erase_if (rails, [&] (const auto& r) {
          return (r.last - r.first).numerical_value_in (one) * length <
                 .35f * u::m;
        });
        m_junctions.push_back ({ s, std::move (rails) });
      }
    }
  }

  bool RoadSurface::shared_deck (std::size_t road, std::size_t first) const {
    if (m_shared.empty () || road >= m_road_ends.size ())
      return false;
    const auto begin = road ? m_road_ends[road - 1].end : 0u;
    return first < m_road_ends[road].end - begin && m_shared[begin + first];
  }
}
