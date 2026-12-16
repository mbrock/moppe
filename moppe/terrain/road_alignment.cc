#include <moppe/terrain/road_alignment.hh>

#include <moppe/correct_math.hh>
#include <moppe/terrain/route_graph.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace moppe::terrain {
  namespace {
    // A circular fillet represented by a rational quadratic. With the
    // control point at the intersection of the two tangents, its weight
    // is cos(turn / 2). Work in local offsets even near a world seam.
    struct RoadBend {
      plan_position_t corner;
      plan_displacement_t in {}, out {};
      scale_factor_t weight = 1.0f * scale_factor[one];
      scale_factor_t samples = 0.0f * scale_factor[one];

      plan_position_t at (blend_weight_t fraction) const {
        const auto t = fraction.numerical_value_in (one);
        const auto a = (1 - t) * (1 - t), b = t * t;
        const auto w =
          a + b + 2 * t * (1 - t) * weight.numerical_value_in (one);
        return corner + (in * a + out * b) / w;
      }
    };

    // At a proposed corner of radius R, the distance to either tangent
    // point is R tan(turn / 2). Reserve the other half of the segment for
    // the next bend. Compare squared lengths to avoid dividing by a very
    // small cosine at a hairpin.
    bool fits_turn (plan_position_t a,
                    plan_position_t b,
                    plan_position_t c,
                    meters_t radius) {
      const auto in = b - a, out = c - b;
      const auto before = hypot (in), after = hypot (out);
      const auto cut = 0.5f * std::min (before, after);
      if (cut < 0.01f * u::m)
        return false;
      const auto cosine = static_cast<float> (
        (x_of (in) * x_of (out) + z_of (in) * z_of (out)) / (before * after));
      return radius * radius * (1 - cosine) <= cut * cut * (1 + cosine);
    }

    RoadBend fit_bend (plan_position_t before,
                       plan_position_t at,
                       plan_position_t after,
                       meters_t radius,
                       meters_t spacing) {
      const auto a = at - before, b = after - at;
      const auto incoming = hypot (a), outgoing = hypot (b);
      if (std::min (incoming, outgoing) < 0.01f * u::m)
        return { at };
      const auto product = x_of (a) * x_of (b) + z_of (a) * z_of (b);
      const auto c = std::clamp (
        static_cast<float> (product / (incoming * outgoing)), -1.0f, 1.0f);
      if (c > 0.99999f)
        return { at };
      const auto sin_half = std::sqrt (0.5f * (1 - c));
      const auto cos_half = std::sqrt (std::max (0.5f * (1 + c), 0.00001f));
      const auto tangent = sin_half / cos_half;
      // Reserving at most half of either approach keeps consecutive
      // switchbacks in order. A long approach buys a more generous bend.
      const auto cut =
        std::min (radius * tangent, 0.5f * std::min (incoming, outgoing));
      const radians_t half = cr::atan2 (sin_half, cos_half) * si::radian;
      constexpr radians_t step = 0.21f * si::radian;
      const auto arc = (cut / tangent) * half.numerical_value_in (si::radian);
      return { at,
               -a * static_cast<float> (cut / incoming),
               b * static_cast<float> (cut / outgoing),
               cos_half * scale_factor[one],
               std::max (static_cast<float> (arc / spacing),
                         static_cast<float> (half / step)) *
                 scale_factor[one] };
    }

    // Fit the winding road as one line, including the closing bend.
    // Cut it back into logical ways at the new centres and carry each
    // new junction position over to every side road that uses it.
    void align_circuit (RouteGraph& graph) {
      const auto count = graph.circuit_ways;
      if (count) {
        std::vector<plan_position_t> line;
        for (std::size_t i = 0; i < count; ++i) {
          const auto& arc = graph.ways[i].points;
          if (line.empty ())
            line.push_back (arc.front ());
          const auto shift = line.back () - arc.front ();
          for (std::size_t j = 1; j < arc.size (); ++j)
            line.push_back (arc[j] + shift);
        }
        const auto road = align_road (line, WayTier::Highway, true);
        std::size_t start = 0;
        for (std::size_t i = 0; i < count; ++i) {
          auto& way = graph.ways[i];
          const auto end = start + way.points.size () - 1;
          auto& node = graph.nodes[way.from];
          const auto first = road.points[road.knots[start]];
          node.at = wrap (first, graph.period);
          way.points.assign (road.points.begin () + road.knots[start],
                             road.points.begin () + road.knots[end] + 1);
          for (auto& p : way.points)
            p = p + (node.at - first);
          start = end;
        }
      }
    }
    radians_t bearing_of (plan_displacement_t d) {
      return cr::atan2 (meters_value (z_of (d)), meters_value (x_of (d))) *
             si::radian;
    }
  }

  void align_roads (RouteGraph& graph) {
    struct Arm {
      std::size_t way;
      bool back;
      radians_t survey, heading, target;
      meters_t lead;
      scale_factor_t freedom;
    };
    std::vector<std::vector<Arm>> junctions (graph.nodes.size ());
    for (std::size_t i = 0; i < graph.ways.size (); ++i) {
      auto& w = graph.ways[i];
      auto& p = w.points;
      const auto n = p.size ();
      if (n < 2)
        continue;
      const auto freedom = (i < graph.circuit_ways           ? 0.0f
                            : w.tier == WayTier::Highway     ? 0.3f
                            : w.tier == WayTier::CountryRoad ? 0.65f
                                                             : 1.0f) *
                           scale_factor[one];
      for (const bool back : { false, true }) {
        const auto d = p[back ? n - 2 : 1] - p[back ? n - 1 : 0];
        junctions[back ? w.to : w.from].push_back (
          { i, back, bearing_of (d), {}, {}, {}, freedom });
      }
    }

    // Sort by the surveyed exits, before rounding. On the outside of a
    // hairpin the new highway tangent can sweep past an approach. Sorting
    // by that tangent would turn the approach across the highway.
    align_circuit (graph);
    for (std::size_t i = graph.circuit_ways; i < graph.ways.size (); ++i) {
      auto& w = graph.ways[i];
      auto& p = w.points;
      if (p.size () < 2)
        continue;
      p.front () =
        nearest_image (graph.nodes[w.from].at, p.front (), graph.period);
      p.back () = nearest_image (graph.nodes[w.to].at, p.back (), graph.period);
    }
    constexpr auto turn = (2.0f * std::numbers::pi_v<float>)*si::radian;
    for (auto& arms : junctions) {
      for (auto& arm : arms) {
        const auto& p = graph.ways[arm.way].points;
        const auto d =
          arm.back ? p[p.size () - 2] - p.back () : p[1] - p.front ();
        auto angle = bearing_of (d);
        if (angle - arm.survey > 0.5f * turn)
          angle -= turn;
        if (angle - arm.survey < -0.5f * turn)
          angle += turn;
        arm.heading = arm.target = angle;
        arm.lead = std::min (34.0f * u::m, hypot (d) * 0.36f);
      }
    }
    // Open shallow merges without rotating the through highway. Spread
    // adjacent arms in angular order, sharing a correction according to the
    // road class. Several light passes allow room for a third or fourth arm.
    for (auto& arms : junctions) {
      const auto n = arms.size ();
      if (n < 2)
        continue;
      std::stable_sort (
        arms.begin (), arms.end (), [] (const auto& a, const auto& b) {
          return a.survey < b.survey;
        });
      const auto gap = std::min ((n == 2 ? 2.45f : 1.04f) * si::radian,
                                 turn / static_cast<float> (n));
      for (int pass = 0; pass < 6; ++pass) {
        for (std::size_t i = 0; i < n; ++i) {
          auto& a = arms[i];
          auto& b = arms[(i + 1) % n];
          const auto sum = a.freedom + b.freedom;
          if (sum == 0.0f * scale_factor[one])
            continue;
          const auto between =
            b.target - a.target + (i + 1 == n ? turn : 0.0f * si::radian);
          if (between >= gap)
            continue;
          const auto adjust = gap - between;
          a.target -= adjust * static_cast<float> (a.freedom / sum);
          b.target += adjust * static_cast<float> (b.freedom / sum);
        }
      }
      for (const auto& arm : arms) {
        auto change = std::clamp (
          arm.target - arm.heading, -0.98f * si::radian, 0.98f * si::radian);
        auto& way = graph.ways[arm.way];
        auto& p = way.points;
        const auto point = [&] (std::size_t i) {
          return p[arm.back ? p.size () - 1 - i : i];
        };
        const auto& spec = tier_spec (way.tier);
        const auto room =
          std::max (2.0f * (spec.half_width + spec.shoulder),
                    0.75f * tier_spec (WayTier::ForestTrack).min_turn_radius);
        // A short approach can only flare so much before its inner
        // shoulder folds back. Check the lead and the next bend together.
        for (; abs (change) >= 0.04f * si::radian; change *= 0.8f) {
          const auto angle = arm.heading + change;
          const auto lead =
            point (0) +
            plan_displacement (cos (angle) * arm.lead, sin (angle) * arm.lead);
          if (fits_turn (point (0), lead, point (1), room) &&
              (p.size () == 2 ||
               fits_turn (lead, point (1), point (2), room))) {
            p.insert (arm.back ? p.end () - 1 : p.begin () + 1, lead);
            break;
          }
        }
      }
    }
    for (std::size_t i = graph.circuit_ways; i < graph.ways.size (); ++i) {
      auto& w = graph.ways[i];
      w.points = align_road (w.points, w.tier, false).points;
    }
  }

  RoadAlignment align_road (std::span<const plan_position_t> line,
                            WayTier tier,
                            bool circuit) {
    RoadAlignment result;
    if (line.empty ())
      return result;
    const auto winding = line.back () - line.front ();
    const auto spacing = (tier == WayTier::Highway ? 16.0f : 24.0f) * u::m;
    const auto radius = 4.0f * tier_spec (tier).min_turn_radius;
    const auto bend = [&] (std::size_t i) -> RoadBend {
      if (line.size () < 3 || (!circuit && (i == 0 || i + 1 == line.size ())))
        return { line[i] };
      const auto previous = i ? line[i - 1] : line[line.size () - 2] - winding;
      const auto next = i + 1 < line.size () ? line[i + 1] : line[1] + winding;
      return fit_bend (previous, line[i], next, radius, spacing);
    };
    result.knots.reserve (line.size ());
    RoadBend left = bend (0);
    for (std::size_t i = 1; i < line.size (); ++i) {
      const auto right = bend (i);
      // Sample the outgoing half-arc, straight and incoming half-arc as
      // one interval. No tiny chord or duplicate at two touching tangents.
      const auto from = left.corner + left.out, to = right.corner + right.in;
      const auto straight = static_cast<float> (hypot (to - from) / spacing);
      const auto a = left.samples.numerical_value_in (one);
      const auto b = right.samples.numerical_value_in (one);
      const auto total = a + straight + b;
      const int count = std::max (1, static_cast<int> (std::ceil (total)));
      result.knots.push_back (result.points.size ());
      result.points.push_back (left.at (0.5f * blend_weight[one]));
      for (int j = 1; j < count; ++j) {
        const auto t = total * (static_cast<float> (j) / count);
        if (t < a)
          result.points.push_back (
            left.at ((0.5f + 0.5f * t / a) * blend_weight[one]));
        else if (t < a + straight || b == 0.0f)
          result.points.push_back (from + (to - from) * ((t - a) / straight));
        else
          result.points.push_back (
            right.at ((0.5f * (t - a - straight) / b) * blend_weight[one]));
      }
      left = right;
    }
    result.knots.push_back (result.points.size ());
    result.points.push_back (circuit && !result.points.empty ()
                               ? result.points.front () + winding
                               : line.back ());
    return result;
  }
}
