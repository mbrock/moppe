#include <moppe/terrain/roads.hh>

#include <moppe/correct_math.hh>
#include <moppe/parallel.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/pavement.hh>
#include <moppe/terrain/roadbed.hh>
#include <moppe/terrain/torus.hh>
#include <moppe/terrain/trail.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <limits>
#include <map>
#include <utility>

namespace moppe::terrain {
  namespace {
    // Segment kinds as segment_rows () gives them. An unsealed way is a
    // road where its formation carries it across the hill, a footpath
    // where it follows the hill. How it looks is in its width and ground.
    constexpr float road_row = 0.0f, footpath_row = 1.0f, deck_row = 2.0f,
                    paved_row = 3.0f, tunnel_row = 6.0f;

    // A segment can meet the level deck at either end or both.
    constexpr auto deck_start = 1u << 30, deck_end = 1u << 31;
    constexpr auto deck_gravel = 1u << 30, deck_paved = 2u << 30,
                   deck_thin = 3u << 30;

    float road_smoothstep (meters_t low, meters_t high, meters_t value) {
      const float t = std::clamp (
        ((value - low) / (high - low)).numerical_value_in (mp_units::one),
        0.0f,
        1.0f);
      return t * t * (3.0f - 2.0f * t);
    }

    // Signed pairs for lighting grades, junction axes and grades.
    std::uint32_t pack_slopes (grade_t x, grade_t z) {
      const auto half = [] (grade_t slope) {
        const auto v = std::clamp (slope.numerical_value_in (one), -1.f, 1.f);
        return std::uint32_t (32768 + std::lround (32767 * v));
      };
      return half (x) | (half (z) << 16);
    }

    // The gravel spread on a way. A walk gets none.
    meters_t gravel_depth (meters_t half_width) {
      return RoadSurface::gravel * by_width (half_width, 1.f, .5f, 0.f);
    }

    // Demand is measured in journeys between places. A handful can
    // wear a footpath deeply. The same count is light on a cart road.
    // Room for wheels to pass and to choose another line grows a little
    // faster than the square of the width: 8 journeys on a path of
    // 1.7 m, 64 on a track, 256 on a road of six metres. However narrow
    // the path, all feet follow the same line.
    // Give long use some weight even on the way to a single shrine.
    TreadUse surveyed_use (const Road& road, meters_t half_width) {
      const auto capacity =
        8.f *
        cr::pow (std::max (1.f, scalar_value (half_width / (.85f * u::m))),
                 2.77f);
      const auto pressure =
        std::min (float (road.traffic) / capacity, 1.f) * proportion[one];
      constexpr auto lifetime = 400.f * age[astronomy::Julian_year];
      const auto years =
        std::clamp (road.age - road.abandoned, age_t {}, lifetime);
      const auto history = scalar_value (years / lifetime) * proportion[one];
      // A path a boot wide has no regular blaze crew. Abandoned ways
      // keep the accumulated wear, but nobody pays for clearing them now.
      const auto crew = road_smoothstep (.45f * u::m, .85f * u::m, half_width);
      const auto care = (.10f + .30f * crew) * proportion[one] +
                        (.30f + .30f * crew) * pressure;
      return { .wear = .80f * pressure + .20f * history,
               .upkeep = road.abandoned > age_t {} ? proportion_t {} : care,
               .print = half_width < .6f * u::m    ? TreadPrint::Sole
                        : half_width < 1.3f * u::m ? TreadPrint::Bike
                                                   : TreadPrint::Pair };
    }

    // The soil and its upkeep in one word, what stands on it in another.
    using GroundWords = std::array<std::uint32_t, 2>;

    GroundWords pack_ground (const BedGround& ground) {
      const auto byte = [] (proportion_t share) {
        return std::uint32_t (std::lround (
          255.f * std::clamp (share.numerical_value_in (one), 0.f, 1.f)));
      };
      return { byte (ground.damp) | (byte (ground.stone) << 8) |
                 (byte (ground.care) << 16) | (byte (ground.lime) << 24),
               byte (ground.rock) | (byte (ground.wood) << 8) };
    }

    // Two words for either end of a segment, the start's first.
    BedGround unpack_ground (std::span<const std::uint32_t, 4> ends,
                             blend_weight_t share) {
      const auto lane = [&] (std::size_t word, int shift) {
        const auto from = float ((ends[word] >> shift) & 255u);
        const auto to = float ((ends[word + 2] >> shift) & 255u);
        return (from + (to - from) * share.numerical_value_in (one)) / 255.f *
               proportion[one];
      };
      return { lane (0, 0),  lane (0, 8), lane (0, 16),
               lane (0, 24), lane (1, 0), lane (1, 8) };
    }

    std::uint32_t pack_tread_use (TreadUse use) {
      const auto byte = [] (proportion_t share) {
        return std::uint32_t (std::lround (
          255.f * std::clamp (share.numerical_value_in (one), 0.f, 1.f)));
      };
      return byte (use.wear) | (byte (use.upkeep) << 8) |
             (std::uint32_t (use.print) << 16);
    }

    // Slow plastic flow of the wearing course. What the contact
    // patch squeezes aside remains in two low ridges. Subtracting
    // twice the same profile at half the width conserves the section
    // at every station, even where one wheel works harder than the
    // other. See paved-wheel and paved-flow in pavement.lisp.
    meters_t paved_flow (const RoadSample& lane) {
      constexpr auto tyre = .76f * u::m;
      constexpr auto width = .145f * u::m;
      const auto offset = paved_lane_offset (lane.half_width);
      const auto across =
        offset > meters_t {} ? abs (lane.across) : lane.across;
      if (lane.half_width < 1.32f * u::m ||
          abs (abs (across - offset) - tyre) >= .428f * u::m)
        return {};
      const auto on = meters_value (lane.along);
      const auto drift =
        (.083f * cr::sin (.131f * on) + .055f * cr::sin (1.37f + .236f * on)) *
        u::m;
      const auto from_lane = across - (offset + drift);
      const auto delta = abs (from_lane) - tyre;
      if (abs (delta) >= 2.f * width)
        return {};
      const auto wheel = from_lane < meters_t {} ? -1.f : 1.f;
      const auto side = lane.across < meters_t {} ? -1.f : 1.f;
      const auto depth = (.0042f + .0021f * cr::sin (.405f * on + .73f * side) +
                          .0013f * cr::sin (1.31f * on + 1.74f * wheel)) *
                         u::m;
      const auto x = (delta / width).numerical_value_in (one);
      const auto pool = std::max (0.f, 1.f - x * x);
      const auto ridge = 1.f - .25f * x * x;
      return depth * (ridge * ridge - 2.f * pool * pool);
    }

    // The grader brings some of the stone at the toe back against
    // the pavement. Restore the same amount at every station, even
    // when the width changes. A cubic fall from A to B has the area
    // of a square step ending at their midpoint. See paved-section.
    meters_t paved_section (const RoadSample& lane) {
      constexpr auto base = RoadSurface::pavement_base;
      constexpr auto course = RoadSurface::asphalt;
      constexpr auto lip = .055f * u::m;
      constexpr auto top = .050f * u::m;
      const auto edge = abs (lane.across) - lane.half_width;
      if (edge <= -lip)
        return base + course + paved_flow (lane);
      const auto width = std::max (lane.shoulder, lip);
      if (edge >= width)
        return {};
      const auto knee = top + .38f * (width - top);
      const auto factor =
        ((knee + top) / (width - knee)).numerical_value_in (one);
      const auto on = meters_value (lane.along);
      const auto side = lane.across > meters_t {} ? 1.f : -1.f;
      const auto stone = (.040f + .012f * cr::sin (.73f * on + 2.31f * side) +
                          .006f * cr::sin (2.65f * on + 1.07f * side)) *
                         u::m;
      const auto fill = std::min (stone, .056f * u::m / factor);
      const auto borrow = fill * factor;
      return (base - borrow) * (1.f - road_smoothstep (top, width, edge)) +
             (fill + borrow) * (1.f - road_smoothstep (top, knee, edge)) +
             (course - fill) * (1.f - road_smoothstep (-lip, lip, edge));
    }

    meters_t gravel_section (const RoadSample& sample,
                             const BedGround& ground) {
      return roadbed_height ({ .along = sample.along,
                               .across = sample.across,
                               .half_width = sample.half_width,
                               .shoulder = sample.shoulder,
                               .ground = ground });
    }

    // The even layer spread on the formation, before any traffic.
    meters_t gravel_layer (const RoadSample& sample) {
      return gravel_depth (sample.half_width) *
             (1.f - road_smoothstep ({},
                                     sample.shoulder,
                                     abs (sample.across) - sample.half_width));
    }

    // How far along a segment a point lies, 0 at its start to 1 at its
    // end, measured between the mitres at its ends: `on` metres along it
    // from its start and `aside` metres to its left, on a segment `length`
    // long that bends by angles of half-tangents `bend_a` and `bend_b`
    // there. On the inside of a bend the mitre cuts the segment short; on
    // the outside the segment ends square, and the wedge between it and
    // the next is level at their shared point's height, whichever of the
    // two is taken for the nearer. No further aside than the tread and
    // its blend reach, beyond which nothing is held to the height.
    float mitred (meters_t on,
                  meters_t aside,
                  meters_t length,
                  float bend_a,
                  float bend_b) {
      constexpr meters_t widest = 6.5f * u::m;
      constexpr meters_t zero = 0.0f * u::m;
      const meters_t a = std::clamp (aside, -widest, widest);
      const meters_t cut_a = std::max (a * bend_a, zero);
      const meters_t cut_b = std::max (a * bend_b, zero);
      const meters_t span = std::max (length - cut_a - cut_b, 0.1f * length);
      return span > zero
               ? std::clamp (
                   ((on - cut_a) / span).numerical_value_in (mp_units::one),
                   0.0f,
                   1.0f)
               : 0.0f;
    }

    // A Hermite span through the two survey stations. In the chord's
    // own frame its end slopes are -tan(a/2) and tan(b/2), so adjoining
    // spans share a tangent. Only ease ordinary bends, never a short
    // turning pad or a sharp corner. The last bound keeps even a
    // one-sided bend within half a metre of the original formation.
    // See road-arc and road-coordinates in terrain.lisp.
    struct Sweep {
      meters_t outward;
      grade_t slope;
    };

    struct RoadBend {
      grade_t start, finish;

      bool rounded (meters_t length, bool path) const {
        const auto bend = std::max (abs (start), abs (finish));
        // A bend often comes after a straight. The common part of
        // both tangents has weight t(1-t) <= 1/4. The excess at one
        // end only has weight t²(1-t) <= 4/27. Bound the displacement
        // by 37 cm without throwing away the last turn at a fork.
        // See road-can-bow in terrain.lisp.
        if (path) {
          const auto low = std::min (abs (start), abs (finish));
          const auto bow = .25f * low + (4.f / 27.f) * (bend - low);
          return bend > .0005f * grade[one] && bend < .45f * grade[one] &&
                 length >= .25f * u::m &&
                 length * bow.numerical_value_in (one) < .37f * u::m;
        }
        return bend > .0005f * grade[one] && bend < .18f * grade[one] &&
               length >= 2.25f * u::m &&
               length * bend.numerical_value_in (one) < 2.f * u::m;
      }

      Sweep arc (meters_t length, blend_weight_t station) const {
        const auto t = station.numerical_value_in (one);
        const auto bend = start + (finish - start) * t;
        const auto bow = t * (1.f - t);
        return { length * (-bow * bend.numerical_value_in (one)),
                 (2.f * t - 1.f) * bend - bow * (finish - start) };
      }

      // Start at the section between the signed mitres. A projection on
      // that section's tangent takes us to the nearest point of the bow.
      // Keep the distance to the endpoint past an open road's last row.
      blend_weight_t station (RoadSample& sample,
                              meters_t on,
                              meters_t side,
                              meters_t length) const {
        const auto span =
          std::max (.25f * length,
                    length - side * (start + finish).numerical_value_in (one));
        const auto initial =
          (on - side * start.numerical_value_in (one)) / span;
        const auto t = std::clamp (initial.numerical_value_in (one), 0.f, 1.f);
        const auto first = arc (length, t * blend_weight[one]);
        const auto k = first.slope.numerical_value_in (one);
        const auto advance =
          (on - length * t + (side - first.outward) * k) / (1.f + k * k);
        const auto u = std::clamp (
          t + (advance / length).numerical_value_in (one), 0.f, 1.f);
        const auto section = arc (length, u * blend_weight[one]);
        const auto slope = section.slope.numerical_value_in (one);
        const auto& d = plan_value (sample.direction);
        const auto f = Vec2 (d.x () - slope * d.z (), d.z () + slope * d.x ());
        sample.direction =
          plan_unit_direction (f / std::sqrt (1.f + slope * slope));
        const auto across = side - section.outward;
        sample.across =
          std::copysign (
            cr::hypot (meters_value (on - length * u), meters_value (across)),
            meters_value (across)) *
          u::m;
        return u * blend_weight[one];
      }
    };

    // A coordinate brought into [0, period) as the road surface always
    // has: `value - period * floor (value / period)` (not quite
    // wrap_coordinate, whose product is the other way round and which
    // folds the period itself to zero).
    meters_t into_period (meters_t value, meters_t period) {
      return value -
             period * std::floor ((value / period).numerical_value_in (one));
    }

    plan_position_t into_period (plan_position_t at, plan_extent_t period) {
      return plan_position (
        into_period (x_of (at), plan_value (period).x () * u::m),
        into_period (z_of (at), plan_value (period).z () * u::m));
    }
  }

  std::vector<bool> paved_roads (const RoadNetwork& network) {
    std::uint32_t busiest = 0;
    for (const Road& road : network.roads)
      if (road.kind == Road::Kind::Road && road.tier != WayTier::ForestTrack)
        busiest = std::max (busiest, road.traffic);
    std::vector<bool> paved;
    paved.reserve (network.roads.size ());
    for (const Road& road : network.roads) {
      if (road.tier == WayTier::Highway) {
        paved.push_back (true);
        continue;
      }
      if (road.tier == WayTier::ForestTrack || road.tier == WayTier::Trail ||
          road.tier == WayTier::FaintPath) {
        paved.push_back (false);
        continue;
      }
      paved.push_back (road.loop ||
                       (road.kind == Road::Kind::Road &&
                        road.abandoned == age_t::zero () && busiest > 0 &&
                        2 * road.traffic >= busiest));
    }
    return paved;
  }

  std::vector<RoadTurning> road_turnings (const RoadNetwork& network,
                                          plan_extent_t period) {
    // The outside highway stripe lies almost six metres from the
    // centre. Fifteen degree steps keep its chord error below 6 cm.
    constexpr float half = 0.5f, root = 0.8660254f;
    constexpr float c15 = .96592583f, s15 = .25881905f, diagonal = .70710678f;
    constexpr std::array<std::array<float, 2>, RoadTurning::segments> round { {
      { 1.0f, 0.0f },           { c15, s15 },     { root, half },
      { diagonal, diagonal },   { half, root },   { s15, c15 },
      { 0.0f, 1.0f },           { -s15, c15 },    { -half, root },
      { -diagonal, diagonal },  { -root, half },  { -c15, s15 },
      { -1.0f, 0.0f },          { -c15, -s15 },   { -root, -half },
      { -diagonal, -diagonal }, { -half, -root }, { -s15, -c15 },
      { 0.0f, -1.0f },          { s15, -c15 },    { half, -root },
      { diagonal, -diagonal },  { root, -half },  { c15, -s15 },
    } };
    // Another way within the tread of an end makes it a junction.
    constexpr meters_t junction_reach = 6.0f * u::m;
    // Every end would otherwise be held against every segment on the map.
    // A circle round each stretch of road rules out nearly all of them.
    struct Stretch {
      std::size_t road, first, last;
      plan_position_t centre;
      meters_t radius;
    };
    std::vector<Stretch> stretches;
    for (std::size_t q = 0; q < network.roads.size (); ++q) {
      const auto& points = network.roads[q].points;
      if (network.roads[q].kind != Road::Kind::Road)
        continue;
      for (std::size_t first = 1; first < points.size (); first += 32) {
        const auto last = std::min (first + 31, points.size () - 1);
        const auto centre = points[first + (last - first) / 2];
        meters_t radius {};
        for (std::size_t i = first - 1; i <= last; ++i)
          radius = std::max (radius, hypot (points[i] - centre));
        stretches.push_back ({ q, first, last, centre, radius });
      }
    }
    std::vector<RoadTurning> turnings;
    for (std::size_t r = 0; r < network.roads.size (); ++r) {
      const Road& road = network.roads[r];
      if (road.kind != Road::Kind::Road || road.loop || road.points.size () < 3)
        continue;
      for (const bool back : { false, true }) {
        const std::size_t n = road.points.size ();
        const std::size_t e = back ? n - 1 : 0;
        const std::size_t before = back ? n - 2 : 1;
        const plan_position_t end = road.points[e];
        const plan_displacement_t last = end - road.points[before];
        const meters_t length = hypot (last);
        if (length < 1e-3f * u::m)
          continue;
        bool junction = false;
        for (const auto& near : stretches) {
          if (junction)
            break;
          // A metre more than the reach leaves room for rounding.
          if (near.road == r ||
              hypot (minimum_image (near.centre - end, period)) >
                near.radius + junction_reach + 1.f * u::m)
            continue;
          const Road& other = network.roads[near.road];
          for (auto i = near.first; i <= near.last && !junction; ++i) {
            // From the end to the segment's start, and along the segment.
            const plan_displacement_t a =
              minimum_image (other.points[i - 1] - end, period);
            const plan_displacement_t d = other.points[i] - other.points[i - 1];
            const float length2 = moppe::length2 (plan_value (d));
            const float t =
              length2 > 0.0f
                ? std::clamp (
                    -dot (plan_value (a), plan_value (d)) / length2, 0.0f, 1.0f)
                : 0.0f;
            junction = hypot (a + plan_displacement (plan_value (d) * t)) <
                       junction_reach;
          }
        }
        if (junction)
          continue;
        // The way on past the end, the way to its left, and the ring's
        // centre a radius back along the road.
        const plan_direction_t way =
          plan_unit_direction (plan_value (last) / meters_value (length));
        const plan_direction_t left = plan_unit_direction (
          Vec2 (-plan_value (way).z (), plan_value (way).x ()));
        const plan_position_t centre = end - along (way, RoadTurning::radius);
        const bool solved = road.heights.size () == n;
        const grade_t climb = solved ? (road.heights[e] - road.heights[before])
                                           .numerical_value_in (u::m) /
                                         meters_value (length) * grade[one]
                                     : 0.0f * grade[one];
        RoadTurning turning { r, back, {}, {} };
        for (std::size_t k = 0; k <= RoadTurning::segments; ++k) {
          const auto& [c, s] = round[k % RoadTurning::segments];
          // How far on past the centre, and to the left of it.
          const meters_t on = RoadTurning::radius * c;
          const meters_t aside = RoadTurning::radius * s;
          turning.points.push_back (centre + along (way, on) +
                                    along (left, aside));
          if (solved)
            turning.heights.push_back (road.heights[e] +
                                       climb.numerical_value_in (one) *
                                         (on - RoadTurning::radius));
        }
        turnings.push_back (std::move (turning));
      }
    }
    return turnings;
  }

  void RoadSurface::BucketLists::settle () {
    // Count each list, turn the counts into starts, and let every start
    // advance to the next list's as its own is filled.
    for (const auto& [bucket, value] : m_added)
      ++m_starts[bucket + 1];
    std::uint32_t sum = 0;
    for (auto& start : std::span (m_starts).subspan (1))
      sum += std::exchange (start, sum);
    m_values.resize (sum);
    for (const auto& [bucket, value] : m_added)
      m_values[m_starts[bucket + 1]++] = value;
    m_added = {};
  }

  // The initial survey fills the full directory. A path added by the
  // site planner uses the same packing and visits only its own buckets.
  // `file` takes a bucket and the segment to list there.
  auto RoadSurface::paver (auto file, auto& ramps) {
    const meters_t cell_x = bucket_x ();
    const meters_t cell_z = bucket_z ();
    // Which bucket a coordinate falls in, unwrapped.
    const auto cell = [] (meters_t at, meters_t side) {
      return static_cast<int> (
        std::floor ((at / side).numerical_value_in (one)));
    };
    // One line of segments: its points, their heights (or none), each
    // segment's kind, and its per-tier half-width and shoulder.
    return [this,
            file,
            &ramps,
            cell,
            cell_x,
            cell_z,
            slopes = std::vector<grade_t> {}] (
             std::span<const plan_position_t> points,
             std::span<const SurfaceElevation> heights,
             const auto& kind_of,
             meters_t seg_half_width,
             meters_t seg_shoulder,
             WayTier tier,
             TreadUse use,
             bool closed,
             std::span<const grade_t> outslope = {},
             bool turning = false) mutable {
      const std::size_t n = points.size ();
      if (n < 2)
        return;
      // The tangent of half the bend between two consecutive segment vectors,
      // positive turning left: a row's number for the GPU. Taking the segment
      // vectors directly handles both closed rings and torus-wrapping loops.
      const auto bend = [] (Vec2 u, Vec2 v) {
        const float cross = u.x () * v.z () - u.z () * v.x ();
        const float dot = u.x () * v.x () + u.z () * v.z ();
        const float lengths = moppe::hypot (u) * moppe::hypot (v);
        // tan (t / 2) = sin t / (1 + cos t); a hairpin's is held to that
        // of a right angle.
        return lengths > 0.0f ? std::clamp (cross / std::max (lengths + dot,
                                                              1e-3f * lengths),
                                            -1.0f,
                                            1.0f)
                              : 0.0f;
      };
      const auto step_vec = [&] (std::size_t i) {
        return plan_value (points[i] - points[i - 1]);
      };
      const auto height = [&] (std::size_t i) {
        return heights.empty () ? 0.0f : surface_elevation_value (heights[i]);
      };
      const bool wraps = closed && n >= 3;
      slopes.clear ();
      slopes.reserve (n - 1);
      meters_t along = 0.0f * u::m;
      for (std::size_t i = 1; i < n; ++i) {
        const plan_displacement_t step = points[i] - points[i - 1];
        const meters_t length = hypot (step);
        const plan_position_t a = into_period (points[i - 1], m_period);
        const plan_position_t b = a + step;
        const auto segment =
          static_cast<std::uint32_t> (m_rows.size () / rows_per_segment);
        const float kind = kind_of (i);
        if (kind == deck_row)
          m_has_bridges = true;
        if (kind == tunnel_row)
          m_has_tunnels = true;
        m_rows.push_back ({ plan_value (a).x (),
                            plan_value (a).z (),
                            plan_value (b).x (),
                            plan_value (b).z () });
        // Bed the approach into the bank so the finished surface meets
        // the deck or tunnel portal at its existing elevation. Both render
        // and wheel queries interpolate these same formation heights.
        const auto deck_at = [&] (std::size_t next) {
          return (kind == paved_row || kind == road_row) && next > 0 &&
                 next < n &&
                 (kind_of (next) == deck_row || kind_of (next) == tunnel_row);
        };
        const auto depth =
          meters_value (kind == paved_row ? asphalt + pavement_base
                                          : gravel_depth (seg_half_width));
        const bool start = deck_at (i == 1 && wraps ? n - 1 : i - 1);
        const bool end = deck_at (i + 1 == n && wraps ? 1 : i + 1);
        if (start || end)
          ramps.emplace_back (
            segment, (start ? deck_start : 0u) | (end ? deck_end : 0u));
        const auto h0 = height (i - 1) - (start ? depth : 0);
        const auto h1 = height (i) - (end ? depth : 0);
        slopes.push_back (length > meters_t {}
                            ? (h1 - h0) / meters_value (length) * grade[one]
                            : grade_t {});
        m_rows.push_back ({ h0, h1, meters_value (along), kind });
        const Vec2 cur = plan_value (step);
        const bool footbridge =
          kind == deck_row &&
          (tier == WayTier::Trail || tier == WayTier::FaintPath);
        constexpr meters_t footbridge_half = .78f * u::m;
        const meters_t half = kind == tunnel_row ? tunnel_half_width
                              : footbridge       ? footbridge_half
                                                 : seg_half_width;
        const auto shoulder =
          (footbridge || kind == tunnel_row) ? meters_t {} : seg_shoulder;
        m_rows.push_back ({ i > 1   ? bend (step_vec (i - 1), cur)
                            : wraps ? bend (step_vec (n - 1), cur)
                                    : 0.0f,
                            i + 1 < n ? bend (cur, step_vec (i + 1))
                            : wraps   ? bend (cur, step_vec (1))
                                      : 0.0f,
                            meters_value (half),
                            meters_value (shoulder) });
        along += length;
        const int x0 = cell (std::min (x_of (a), x_of (b)) - reach, cell_x);
        const int x1 = cell (std::max (x_of (a), x_of (b)) + reach, cell_x);
        const int z0 = cell (std::min (z_of (a), z_of (b)) - reach, cell_z);
        const int z1 = cell (std::max (z_of (a), z_of (b)) + reach, cell_z);
        for (int z = z0; z <= z1; ++z)
          for (int x = x0; x <= x1; ++x)
            file (static_cast<std::size_t> (wrap_index (z, m_buckets_z)) *
                      m_buckets_x +
                    static_cast<std::size_t> (wrap_index (x, m_buckets_x)),
                  segment);
      }
      const auto centimetres =
        wraps ? 0u : static_cast<std::uint32_t> (meters_value (along) * 100);
      const auto passage = pack_tread_use (use);
      // Keep the exact planes for contact and shadows. For lighting,
      // both faces at a crest share a tangent. Stop at a bridge or a
      // change of surface. Never read a neighbouring road's stations.
      const auto last = n - 2;
      for (std::size_t edge = 0; edge <= last; ++edge) {
        const auto here = slopes[edge];
        const auto joint = [&] (std::size_t other) {
          return kind_of (edge + 1) == kind_of (other + 1)
                   ? (here + slopes[other]) * .5f
                   : here;
        };
        const auto a = edge ? joint (edge - 1) : wraps ? joint (last) : here;
        const auto b = edge < last ? joint (edge + 1)
                       : wraps     ? joint (0)
                                   : here;
        m_index.push_back (turning ? turning_code : centimetres);
        m_index.push_back (pack_slopes (a, b));
        m_index.push_back (
          outslope.empty () || kind_of (edge + 1) == deck_row
            ? 0u
            : pack_slopes (outslope[edge], outslope[edge + 1]));
        m_index.push_back (passage);
        const auto ground = pack_ground ({ .care = use.upkeep });
        for (int end = 0; end < 2; ++end)
          m_index.insert (m_index.end (), ground.begin (), ground.end ());
      }
    };
  }

  RoadSurface::RoadSurface (const RoadNetwork& network,
                            plan_extent_t period,
                            const RoadFormation& formation)
      : m_formation (formation), m_period (period),
        m_buckets_x (std::clamp (static_cast<int> (std::ceil (
                                   (plan_value (period).x () * u::m / bucket)
                                     .numerical_value_in (one))),
                                 1,
                                 2048)),
        m_buckets_z (std::clamp (static_cast<int> (std::ceil (
                                   (plan_value (period).z () * u::m / bucket)
                                     .numerical_value_in (one))),
                                 1,
                                 2048)) {
    // Each segment begins inside the period, and its end follows it
    // across the seam.
    BucketLists buckets (static_cast<std::size_t> (m_buckets_x) * m_buckets_z);
    // Each bucket points past the per-segment surface readings.
    const std::size_t directory = 2 * buckets.size ();
    m_index.resize (directory);
    std::vector<std::pair<std::uint32_t, std::uint32_t>> ramps;
    auto lay =
      paver ([&] (std::size_t bucket,
                  std::uint32_t segment) { buckets.add (bucket, segment); },
             ramps);
    const std::vector<bool> paved = paved_roads (network);
    const auto width_for = [&] (const Road& road) {
      if (road.tier != WayTier::Count) {
        const TierSpec& sp = tier_spec (road.tier);
        return std::pair { sp.half_width, sp.shoulder };
      }
      if (road.kind == Road::Kind::Footpath)
        return std::pair { m_formation.footpath_half_width, 0.25f * u::m };
      return std::pair { m_formation.half_width, m_formation.shoulder };
    };
    for (std::size_t r = 0; r < network.roads.size (); ++r) {
      const Road& road = network.roads[r];
      const bool heights = road.heights.size () == road.points.size ();
      const auto [hw, sh] = width_for (road);
      std::vector<bool> spans (road.points.size (), false);
      std::vector<bool> tunnels (road.points.size (), false);
      const auto finish = paved[r]                            ? deck_paved
                          : gravel_depth (hw) < .75f * gravel ? deck_thin
                                                              : deck_gravel;
      for (const RoadBridge& bridge : road.bridges)
        for (std::size_t k = bridge.first + 1;
             k <= bridge.last && k < spans.size ();
             ++k) {
          spans[k] = true;
          if (heights && road.kind == Road::Kind::Road)
            ramps.emplace_back (m_rows.size () / rows_per_segment + k - 1,
                                finish);
        }
      for (const RoadTunnel& tunnel : road.tunnels)
        for (std::size_t k = tunnel.first + 1;
             k <= tunnel.last && k < tunnels.size ();
             ++k) {
          tunnels[k] = true;
          std::uint32_t pflags = 0u;
          if (k == tunnel.first + 1)
            pflags |= deck_start;
          if (k == tunnel.last)
            pflags |= deck_end;
          if (heights && pflags != 0u)
            ramps.emplace_back (m_rows.size () / rows_per_segment + k - 1,
                                pflags);
        }
      lay (
        road.points,
        heights ? std::span<const SurfaceElevation> (road.heights)
                : std::span<const SurfaceElevation> (),
        [&] (std::size_t i) {
          if (heights && tunnels[i])
            return tunnel_row;
          if (heights && spans[i])
            return deck_row;
          if (road.kind != Road::Kind::Road || !heights)
            return footpath_row;
          return paved[r] ? paved_row : road_row;
        },
        hw,
        sh,
        road.tier,
        surveyed_use (road, hw),
        road.loop,
        road.outslope);
      m_road_ends.push_back (
        { static_cast<std::uint32_t> (m_rows.size () / rows_per_segment),
          road.tier });
    }
    for (const RoadTurning& turning : road_turnings (network, period))
      if (!turning.heights.empty ()) {
        const Road& road = network.roads[turning.road];
        const auto [hw, sh] = width_for (road);
        lay (
          turning.points,
          turning.heights,
          [&] (std::size_t) {
            return paved[turning.road] ? paved_row : road_row;
          },
          hw,
          sh,
          road.tier,
          surveyed_use (road, hw),
          true,
          {},
          true);
      }
    m_segment_count = m_rows.size () / rows_per_segment;
    buckets.settle ();
    if (m_has_bridges)
      share_crossings (network, buckets, paved);
    std::uint32_t offset = static_cast<std::uint32_t> (m_index.size ());
    for (std::size_t bucket = 0; bucket < buckets.size (); ++bucket) {
      m_index[2 * bucket] = offset;
      // Keep row numbers stable for route links. The CPU and GPU share
      // this same compact index of the surfaces that are actually built.
      for (const auto segment : buckets[bucket])
        if (m_shared.empty () || !m_shared[segment]) {
          m_index.push_back (segment);
          ++offset;
        }
      m_index[2 * bucket + 1] = offset - m_index[2 * bucket];
    }
    if (m_has_bridges)
      cut_parapets ();
    fit_aprons (network);
    // Finish the junction lists before sharing the high bits of the link.
    for (const auto& [segment, flags] : ramps)
      if (m_shared.empty () || !m_shared[segment])
        m_index[directory + segment * words_per_segment + 2] |= flags;
  }

  void RoadSurface::add_footpath (std::span<const plan_position_t> points) {
    // Late site paths have no entry in the public traffic survey.
    // A household walk, a working drive and a club course each have
    // their own assumptions about passage and maintenance.
    add_path (
      points,
      std::min (m_formation.footpath_half_width, .57f * u::m),
      {},
      {},
      { .42f * proportion[one], .50f * proportion[one], TreadPrint::Sole });
  }

  void RoadSurface::add_driveway (std::span<const plan_position_t> points) {
    if (points.size () < 2)
      return;
    const auto first = m_segment_count;
    const auto at = nearest (points.front ());
    add_path (
      points,
      2.f * u::m,
      {},
      {},
      { .80f * proportion[one], .85f * proportion[one], TreadPrint::Pair });

    // A drive begins on the public way. Locate the outer edge along
    // the first chord, allowing for an oblique exit or a start off
    // centre. Never cut a turning across a bridge, a portal or a field.
    if (first == m_segment_count || !at.found || at.bridge || at.tunnel ||
        at.kind != Road::Kind::Road ||
        abs (at.across) > at.half_width + at.shoulder)
      return;
    const auto step = points[1] - points[0];
    const auto run = hypot (step);
    const auto out = meters_t (dot (step, spatial::right_of (at.direction)));
    if (run < .01f * u::m || abs (out) < .5f * run)
      return;
    const auto from_centre = out < meters_t {} ? -at.across : at.across;
    const auto edge = at.half_width + .75f * at.shoulder - from_centre;
    const auto offset = std::clamp (
      meters_t (edge * (run / abs (out))), .03125f * u::m, 7.96875f * u::m);
    const auto code = std::uint32_t (std::lround (32 * meters_value (offset)));
    const auto start =
      2 * m_buckets_x * m_buckets_z + first * words_per_segment;
    m_index[start + 3] |= code << 24;
  }

  void RoadSurface::add_tunnel_bore (std::span<const plan_position_t> points,
                                     std::span<const SurfaceElevation> heights,
                                     meters_t half_width,
                                     meters_t extra_vault) {
    if (points.size () < 2 || heights.size () != points.size () ||
        m_index.empty ())
      return;
    std::map<std::size_t, std::vector<std::uint32_t>> additions;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> ramps;
    const auto first_seg =
      static_cast<std::uint32_t> (m_rows.size () / rows_per_segment);
    const auto tail = m_index.size ();
    const auto file = [&additions] (std::size_t bucket, std::uint32_t segment) {
      additions[bucket].push_back (segment);
    };
    paver (file, ramps) (points,
                         heights,
                         [] (std::size_t) { return tunnel_row; },
                         half_width,
                         extra_vault,
                         WayTier::Highway,
                         {},
                         false,
                         {});
    const auto end_seg =
      static_cast<std::uint32_t> (m_rows.size () / rows_per_segment);
    if (end_seg <= first_seg)
      return;
    for (std::uint32_t s = first_seg; s < end_seg; ++s) {
      m_rows[rows_per_segment * s + 2][2] = meters_value (half_width);
      m_rows[rows_per_segment * s + 2][3] = meters_value (extra_vault);
    }
    m_has_tunnels = true;
    const std::size_t directory = 2 * m_buckets_x * m_buckets_z;
    const auto entries = directory + words_per_segment * m_segment_count;
    const auto shift = static_cast<std::uint32_t> (m_index.size () - tail);
    std::rotate (
      m_index.begin () + entries, m_index.begin () + tail, m_index.end ());
    for (std::size_t i = 0; i < directory; i += 2)
      m_index[i] += shift;
    for (auto i = directory + 2; i < entries; i += words_per_segment) {
      const auto s = (i - directory) / words_per_segment;
      const auto kind = m_rows[rows_per_segment * s + 1][3];
      if (kind != footpath_row && (m_index[i] & ~(deck_start | deck_end)))
        m_index[i] += shift;
    }
    m_segment_count = m_rows.size () / rows_per_segment;
    m_index[directory + words_per_segment * first_seg + 2] |= deck_start;
    m_index[directory + words_per_segment * (end_seg - 1) + 2] |= deck_end;
    for (const auto& [bucket, extra] : additions) {
      auto& start = m_index[2 * bucket];
      auto& count = m_index[2 * bucket + 1];
      const auto from = start;
      start = static_cast<std::uint32_t> (m_index.size ());
      const auto old = count;
      count += static_cast<std::uint32_t> (extra.size ());
      for (std::uint32_t i = 0; i < old; ++i)
        m_index.push_back (m_index[from + i]);
      m_index.insert (m_index.end (), extra.begin (), extra.end ());
    }
  }

  void RoadSurface::add_circuit (std::span<const plan_position_t> line) {
    if (line.size () < 3)
      return;
    // Keep the full circuit at wheel scale, even where one map cell
    // spans the whole clearing. The last station is implicit.
    std::vector path (line.begin (), line.end ());
    const auto end = nearest_image (line.front (), line.back (), m_period);
    if (hypot (end - line.back ()) > .01f * u::m)
      path.push_back (end);
    add_path (
      path,
      1.4f * u::m,
      {},
      {},
      { .90f * proportion[one], .90f * proportion[one], TreadPrint::Bike });
  }

  void RoadSurface::add_downhill (const DownhillRun& run) {
    if (run.points.size () != run.heights.size () ||
        run.points.size () != run.outslope.size ())
      throw std::invalid_argument ("incomplete downhill survey");
    const auto first = m_segment_count;
    add_path (run.points,
              run.half_width,
              run.heights,
              run.outslope,
              { 1.f * proportion[one],
                1.f * proportion[one],
                run.rally ? TreadPrint::Pair : TreadPrint::Bike });
    if (m_segment_count > first)
      m_downhills.push_back ({ first, m_segment_count });
  }

  std::optional<plan_displacement_t> RoadSurface::downhill_aim (
    plan_position_t here, const RoadSample& lane, std::size_t lead) const {
    if (!lane.found || !lane.benched || abs (lane.across) > lane.half_width)
      return {};
    for (const auto& [first, end] : m_downhills) {
      const std::size_t s = lane.segment;
      if (s < first || s >= end)
        continue;
      const auto target = first + (s - first + lead) % (end - first);
      const auto& row = m_rows[rows_per_segment * target];
      return torus_offset (here, plan_position (row[2], row[3]), m_period);
    }
    return {};
  }

  void RoadSurface::add_path (std::span<const plan_position_t> points,
                              meters_t half_width,
                              std::span<const SurfaceElevation> heights,
                              std::span<const grade_t> slopes,
                              TreadUse use) {
    if (points.size () < 2 || m_index.empty ())
      return;
    // A yard can fill a search cell with metre-by-metre ground checks
    // on a handful of straight walks. Keep the two spans meeting each
    // bend and omit redundant samples between them. Graded runs need
    // every station for their heights, banks and steering look-ahead.
    std::vector<plan_position_t> line;
    if (heights.empty () && slopes.empty () && points.size () > 4) {
      line.push_back (points.front ());
      for (std::size_t i = 1; i + 1 < points.size (); ++i) {
        line.push_back (points[i]);
        const auto step = points[i] - points[i - 1];
        if (hypot (step) < .01f * u::m)
          continue;
        const auto way = direction_of (step);
        const auto a = points[i];
        auto last = meters_t {};
        for (auto j = i + 1; j < points.size (); ++j) {
          const auto delta = points[j] - a;
          const auto along = meters_t (dot (delta, way));
          if (along <= last || along > 8.f * u::m ||
              hypot (delta - moppe::along (way, along)) > .012f * u::m)
            break;
          last = along;
          i = j - 1;
        }
      }
      line.push_back (points.back ());
      points = line;
    }
    std::map<std::size_t, std::vector<std::uint32_t>> additions;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> ramps;
    const auto tail = m_index.size ();
    const auto file = [&additions] (std::size_t bucket, std::uint32_t segment) {
      additions[bucket].push_back (segment);
    };
    paver (file, ramps) (
      points,
      heights,
      [] (std::size_t) { return footpath_row; },
      half_width,
      .25f * u::m,
      WayTier::Trail,
      use,
      hypot (torus_offset (points.front (), points.back (), m_period)) <
        .01f * u::m,
      slopes);

    // The paver appended the new metadata. Slide it up next to the
    // other segments, relocating offsets but never segment IDs. The
    // high two bits of a junction link describe ramps, not offsets.
    const std::size_t directory = 2 * m_buckets_x * m_buckets_z;
    const auto entries = directory + words_per_segment * m_segment_count;
    const auto shift = static_cast<std::uint32_t> (m_index.size () - tail);
    std::rotate (
      m_index.begin () + entries, m_index.begin () + tail, m_index.end ());
    for (std::size_t i = 0; i < directory; i += 2)
      m_index[i] += shift;
    for (auto i = directory + 2; i < entries; i += words_per_segment) {
      const auto s = (i - directory) / words_per_segment;
      const auto kind = m_rows[rows_per_segment * s + 1][3];
      if (kind != footpath_row && (m_index[i] & ~(deck_start | deck_end)))
        m_index[i] += shift;
    }
    m_segment_count = m_rows.size () / rows_per_segment;

    for (const auto& [bucket, extra] : additions) {
      auto& start = m_index[2 * bucket];
      auto& count = m_index[2 * bucket + 1];
      const auto from = start;
      start = static_cast<std::uint32_t> (m_index.size ());
      const auto old = count;
      count += static_cast<std::uint32_t> (extra.size ());
      for (std::uint32_t i = 0; i < old; ++i)
        m_index.push_back (m_index[from + i]);
      m_index.insert (m_index.end (), extra.begin (), extra.end ());
    }
  }

  std::size_t RoadSurface::bucket_at (plan_position_t wrapped) const {
    const auto index = [] (meters_t at, meters_t size, int count) {
      const auto i = static_cast<int> ((at / size).numerical_value_in (one));
      return static_cast<std::size_t> (std::clamp (i, 0, count - 1));
    };
    return index (z_of (wrapped), bucket_z (), m_buckets_z) * m_buckets_x +
           index (x_of (wrapped), bucket_x (), m_buckets_x);
  }

  TreadUse RoadSurface::tread_use (const RoadSample& lane) const noexcept {
    if (!lane.found || lane.segment >= m_segment_count)
      return {};
    const auto offset =
      2 * m_buckets_x * m_buckets_z + words_per_segment * lane.segment;
    const auto word = m_index[offset + 3];
    return { float (word & 255u) / 255.f * proportion[one],
             float ((word >> 8) & 255u) / 255.f * proportion[one],
             TreadPrint ((word >> 16) & 255u) };
  }

  BedGround RoadSurface::bed_ground (const RoadSample& lane) const noexcept {
    if (!lane.found || lane.segment >= m_segment_count)
      return {};
    const auto offset =
      2 * m_buckets_x * m_buckets_z + words_per_segment * lane.segment;
    const auto& ends = m_rows[rows_per_segment * lane.segment];
    const auto from = m_rows[rows_per_segment * lane.segment + 1][2] * u::m;
    const meters_t length =
      cr::hypot (ends[2] - ends[0], ends[3] - ends[1]) * u::m;
    const auto share = ((lane.along - from) / std::max (length, .001f * u::m))
                         .numerical_value_in (one);
    return unpack_ground (std::span (m_index).subspan (offset + 4).first<4> (),
                          std::clamp (share, 0.f, 1.f) * blend_weight[one]);
  }

  void RoadSurface::read_ground (
    const std::function<BedGround (plan_position_t)>& survey) {
    const auto words = 2 * std::size_t (m_buckets_x) * m_buckets_z;
    const auto read_segment = [&] (std::size_t s) {
      const auto& ends = m_rows[rows_per_segment * s];
      const auto& levels = m_rows[rows_per_segment * s + 1];
      if (levels[3] != road_row && levels[3] != footpath_row)
        return;
      const auto length = cr::hypot (ends[2] - ends[0], ends[3] - ends[1]);
      const auto grade =
        std::abs (levels[1] - levels[0]) / std::max (length, .001f);
      const auto offset = words + words_per_segment * s;
      const auto words_at =
        std::span (m_index).subspan (offset + 4).first<4> ();
      const auto care = unpack_ground (words_at, {}).care;
      const auto read = [&] (plan_position_t at) {
        auto ground = survey (at);
        // Rain carries the fines off a hill and leaves the stones.
        const auto wash = std::min (1.f, grade / .10f) * proportion[one];
        ground.damp *= 1.f - .45f * wash.numerical_value_in (one);
        ground.stone += .22f * wash;
        ground.care = care;
        return pack_ground (ground);
      };
      std::ranges::copy (read (plan_position (ends[0], ends[1])),
                         words_at.begin ());
      std::ranges::copy (read (plan_position (ends[2], ends[3])),
                         words_at.begin () + 2);
    };
    parallel_chunks (
      m_segment_count, 512, [&] (std::size_t begin, std::size_t end) {
        for (auto s = begin; s < end; ++s)
          read_segment (s);
      });
  }

  bool RoadSurface::boggy_near (plan_position_t centre, meters_t reach) const {
    if (empty ())
      return false;
    constexpr auto soaked = 102u; // of 255
    const auto words = 2 * std::size_t (m_buckets_x) * m_buckets_z;
    const auto steps =
      int (std::ceil ((reach / bucket).numerical_value_in (one)));
    for (int z = -steps; z <= steps; ++z)
      for (int x = -steps; x <= steps; ++x) {
        const auto at =
          into_period (plan_position (x_of (centre) + float (x) * bucket_x (),
                                      z_of (centre) + float (z) * bucket_z ()),
                       m_period);
        const auto slot = 2 * bucket_at (at);
        const auto listed =
          std::span (m_index).subspan (m_index[slot], m_index[slot + 1]);
        for (const auto s : listed) {
          const auto kind = m_rows[rows_per_segment * s + 1][3];
          if ((kind == road_row || kind == footpath_row) &&
              (m_index[words + words_per_segment * s + 4] & 255u) > soaked)
            return true;
        }
      }
    return false;
  }

  std::optional<RoadSurface::Link>
  RoadSurface::link (const RoadSample& sample) const {
    if (!sample.found)
      return {};
    const auto road =
      std::ranges::upper_bound (m_road_ends, sample.segment, {}, &Run::end);
    if (road == m_road_ends.end ())
      return {};
    const auto n = std::size_t (road - m_road_ends.begin ());
    return Link { n, sample.segment - (n ? m_road_ends[n - 1].end : 0) };
  }

  // What the planner called this way. A turning place, a garden walk and
  // a network without tiers go by their build.
  WayTier RoadSurface::way_tier (const RoadSample& lane) const {
    const auto run =
      std::ranges::upper_bound (m_road_ends, lane.segment, {}, &Run::end);
    const auto named = run == m_road_ends.end () ? WayTier::Count : run->tier;
    if (lane.tunnel)
      return WayTier::Highway;
    if (lane.bridge || named != WayTier::Count)
      return named;
    if (lane.kind == Road::Kind::Footpath)
      return WayTier::Trail;
    if (lane.paved)
      return lane.half_width > 3.5f * u::m ? WayTier::Highway
                                           : WayTier::CountryRoad;
    return single_track (lane.half_width) > .5f * proportion[one]
             ? WayTier::ForestTrack
             : WayTier::CountryRoad;
  }

  RoadSurface::Deck RoadSurface::deck (std::uint32_t segment,
                                       plan_position_t here) const {
    const auto base = rows_per_segment * std::size_t (segment);
    const auto& [ax, az, bx, bz] = m_rows.at (base);
    const auto& heights = m_rows.at (base + 1);
    const auto& shape = m_rows.at (base + 2);
    const auto mid = plan_position (.5f * (ax + bx), .5f * (az + bz));
    const auto shift = nearest_image (mid, here, m_period) - mid;
    return { at_height (plan_position (ax, az) + shift, heights[0] * u::m),
             at_height (plan_position (bx, bz) + shift, heights[1] * u::m),
             (shape[2] + shape[3]) * u::m };
  }

  std::optional<RoadSurface::Parapet>
  RoadSurface::DeckPiece::clip (Parapet rail) const {
    if (rail.last <= first || rail.first >= last)
      return {};
    const auto local = [&] (blend_weight_t t) {
      return ((std::clamp (t, first, last) - first) / (last - first))
               .numerical_value_in (one) *
             blend_weight[one];
    };
    return Parapet { rail.side, local (rail.first), local (rail.last) };
  }

  void RoadSurface::append_deck (std::vector<DeckPiece>& pieces,
                                 std::size_t road,
                                 std::size_t first,
                                 plan_position_t here) const {
    if (road >= m_road_ends.size ())
      return;
    const auto start = road ? m_road_ends[road - 1].end : 0u;
    if (first < m_road_ends[road].end - start)
      append_deck (pieces, static_cast<std::uint32_t> (start + first), here);
  }

  void RoadSurface::append_deck (std::vector<DeckPiece>& pieces,
                                 std::uint32_t segment,
                                 plan_position_t here) const {
    const auto span = deck (segment, here);
    const auto run = plan (span.b) - plan (span.a);
    const auto len = hypot (run);
    if (len < .001f * u::m)
      return;
    const auto& row = m_rows[rows_per_segment * segment + 2];
    const RoadBend bend { row[0] * grade[one], row[1] * grade[one] };
    const auto rounded = bend.rounded (len, false);
    const auto way = plan_value (run) / meters_value (len);
    const auto left = Vec2 (-way.z (), way.x ());
    const auto side = [&] (grade_t slope) {
      const auto n = left - way * slope.numerical_value_in (one);
      return unit_direction (normalized (Vec3 (n.x (), 0.f, n.z ())));
    };
    // Keep gentle bows near one centimetre of chord error without
    // subdividing the much more numerous straight spans.
    const auto bow = len * std::max (std::abs (row[0]), std::abs (row[1]));
    const int steps =
      rounded ? std::clamp (
                  int (std::ceil (std::sqrt (meters_value (bow) * 25.f))), 2, 8)
              : 1;
    const auto edges = parapets (segment);
    auto a = span.a;
    auto sa = side (-bend.start);
    blend_weight_t start {};
    for (int i = 1; i <= steps; ++i) {
      const auto t = (float (i) / steps) * blend_weight[one];
      const auto sweep = bend.arc (len, t);
      auto b = span.b;
      if (i < steps) {
        const auto centre = plan (span.a) + run * t.numerical_value_in (one);
        const auto y = y_of (span.a) + (y_of (span.b) - y_of (span.a)) *
                                         t.numerical_value_in (one);
        b = at_height (
          centre + along (plan_unit_direction (left), sweep.outward), y);
      }
      const auto sb = side (sweep.slope);
      pieces.push_back ({ { a, b, span.half_width }, sa, sb, start, t, edges });
      a = b;
      sa = sb;
      start = t;
    }
  }

  namespace {
    // A soft change of grade. Near zero, a parabola with a horizontal
    // tangent; away from the join, nearly |p|. See apron-ramp in terrain.lisp.
    meters_t apron_ramp (meters_t p, meters_t span) {
      return p * (meters_value (p) /
                  cr::hypot (meters_value (p), meters_value (span)));
    }

    meters_t apron_fall (meters_t s, meters_t half) {
      const auto rim = cr::hypot (meters_value (s), .15f) * u::m - .15f * u::m;
      const auto cap = cr::hypot (meters_value (rim - half), .20f) * u::m;
      return .5f * (rim + half - cap);
    }

    constexpr std::size_t apron_words = 5;
    using Apron = std::array<std::uint32_t, apron_words>;

    meters_t apron_depth (float kind, meters_t half_width) {
      if (kind == paved_row)
        return RoadSurface::asphalt + RoadSurface::pavement_base;
      return gravel_depth (half_width);
    }
  }

  // The solver pins the centre of a junction. At the edge of a wide
  // highway two grades can already differ by a metre. Share one crowned
  // apron across the overlap, keeping the winning segment for navigation
  // and paint. Both the ribbon and contact use this small packed survey.
  void RoadSurface::fit_aprons (const RoadNetwork& network) {
    struct Arm {
      std::uint32_t edge;
      int step;
      plan_direction_t axis;
      meters_t half, tread, layer;
      plan_displacement_t goal {};
      meters_t rise {};
    };
    const auto first = [&] (std::size_t road) {
      return road == 0 ? 0u : m_road_ends[road - 1].end;
    };
    const auto built = [] (auto kind) {
      return kind == road_row || kind == paved_row;
    };
    const auto base = 2 * m_buckets_x * m_buckets_z;
    std::vector<bool> used (2 * m_segment_count);
    std::vector<Arm> arms;
    for (std::size_t road = 0; road < network.roads.size (); ++road) {
      const auto& line = network.roads[road];
      if (line.kind != Road::Kind::Road || line.points.size () < 2 ||
          line.loop || line.heights.size () != line.points.size ())
        continue;
      for (const bool back : { false, true }) {
        const auto ref = back ? first (road + 1) - 1 : first (road);
        const auto anchor = 2 * ref + back;
        if (used[anchor] || !built (m_rows[rows_per_segment * ref + 1][3]))
          continue;
        const auto point = into_period (
          back ? line.points.back () : line.points.front (), m_period);
        const auto h = m_rows[rows_per_segment * ref + 1][back] * u::m;
        const auto local = [&] (auto x, auto z) {
          return torus_offset (point, plan_position (x, z), m_period);
        };
        // Require an actual join in plan AND elevation. The through
        // road can go through the pin without a station of its own.
        const auto bucket = 2 * bucket_at (point);
        arms.clear ();
        bool deck = false;
        for (std::uint32_t k = 0; k < m_index[bucket + 1]; ++k) {
          const auto s = m_index[m_index[bucket] + k];
          if (s >= first (network.roads.size ()))
            continue;
          const auto& [ax, az, bx, bz] = m_rows[rows_per_segment * s];
          const auto& [ha, hb, along_a, kind] =
            m_rows[rows_per_segment * s + 1];
          if (kind != deck_row && !built (kind))
            continue;
          const auto a = local (ax, az);
          const auto chord = plan_position (bx, bz) - plan_position (ax, az);
          const auto len = hypot (chord);
          if (len < .01f * u::m)
            continue;
          const auto d = direction_of (chord);
          const auto t = std::clamp (
            -dot (plan_value (d), plan_value (a)) * u::m, meters_t {}, len);
          const auto y = ha * u::m + (hb - ha) * u::m * scalar_value (t / len);
          if (hypot (a + along (d, t)) > .06f * u::m ||
              abs (y - h) > .12f * u::m)
            continue;
          if (kind == deck_row) {
            deck = true;
            break;
          }
          const auto& row = m_rows[rows_per_segment * s + 2];
          for (int step : { 1, -1 }) {
            if ((step == 1 ? len - t : t) <= .06f * u::m)
              continue;
            if ((step == 1 ? t : len - t) < .06f * u::m)
              used[2 * s + (step < 0)] = true;
            const auto axis = d * float (step);
            if (std::ranges::any_of (arms, [&] (const Arm& old) {
                  return dot (plan_value (old.axis), plan_value (axis)) >
                         .9995f;
                }))
              continue;
            arms.push_back ({ s,
                              step,
                              axis,
                              row[2] * u::m,
                              (row[2] + row[3]) * u::m,
                              apron_depth (kind, row[2] * u::m) });
          }
        }
        if (deck || arms.size () < 2)
          continue;
        // The broadest straight-through pair supplies the crowned spine.
        // Reach at least the outside corner of the two widest shoulders.
        auto score = -10.f;
        meters_t radius {};
        std::size_t left = 0, right = 1;
        for (std::size_t i = 0; i < arms.size (); ++i)
          for (std::size_t j = 0; j < i; ++j) {
            const auto& a = arms[i];
            const auto& b = arms[j];
            const auto cosine = dot (plan_value (a.axis), plan_value (b.axis));
            const auto asphalt_arms =
              int (a.layer > gravel) + int (b.layer > gravel);
            const auto rank = -cosine + .32f * asphalt_arms +
                              .04f * meters_value (a.half + b.half);
            if (rank > score) {
              score = rank;
              left = i;
              right = j;
            }
            const auto sine =
              std::sqrt (std::max (.04f, 1.f - cosine * cosine));
            const auto corner =
              cosine > -.3f ? hypot (plan_displacement (
                                a.tread, (b.tread + cosine * a.tread) / sine))
                            : std::max (a.tread, b.tread);
            radius = std::max (radius, corner);
          }
        // Acute forks need a longer overlap and a longer runout.
        radius = std::min (29.f * u::m, radius + .5f * u::m);
        auto outer = radius + std::max (9.f * u::m, .75f * radius);

        // Visit successive stations away from the join. A short approach
        // may bend several times before it clears the other road's verge.
        const auto traverse = [&] (const Arm& arm, auto visit) {
          const auto run =
            std::ranges::upper_bound (m_road_ends, arm.edge, {}, &Run::end);
          const auto lo = first (run - m_road_ends.begin ());
          for (auto s = arm.edge; s >= lo && s < run->end; s += arm.step) {
            const auto& [ax, az, bx, bz] = m_rows[rows_per_segment * s];
            const auto near = arm.step > 0 ? local (ax, az) : local (bx, bz);
            if (s != arm.edge && hypot (near) > outer + 7.f * u::m)
              break;
            if (!visit (s, near))
              break;
          }
        };
        // A deck has an exact height and a separate collision slab.
        // Leave the last metre of its bank and the span untouched.
        for (const auto& arm : arms)
          traverse (arm, [&] (auto s, auto v) {
            if (built (m_rows[rows_per_segment * s + 1][3]))
              return true;
            outer = std::min (outer, hypot (v) - 1.f * u::m);
            return false;
          });
        if (outer < 5.f * u::m)
          continue;
        radius = std::min (radius, outer * .62f);

        // Fit to the real heights in the middle of the transition. A
        // short lead alone can face uphill on a downhill approach.
        const auto& a = arms[left];
        const auto& b = arms[right];
        const auto half =
          std::clamp (std::max (a.half, b.half), .1f * u::m, 15.f * u::m);
        const auto finish = std::max (a.layer, b.layer);
        const auto fit = radius + .46f * (outer - radius);
        for (auto& arm : arms)
          traverse (arm, [&] (auto s, auto v) {
            const auto& [ax, az, bx, bz] = m_rows[rows_per_segment * s];
            const auto& [ha, hb, along_a, kind] =
              m_rows[rows_per_segment * s + 1];
            if (!built (kind))
              return false;
            const auto to = arm.step > 0 ? local (bx, bz) : local (ax, az);
            const auto len = hypot (to);
            const auto start = s == arm.edge ? meters_t {} : hypot (v);
            const auto t =
              std::clamp (scalar_value ((fit - start) /
                                        std::max (.01f * u::m, len - start)),
                          0.f,
                          1.f);
            const auto y = s == arm.edge ? h : (arm.step > 0 ? ha : hb) * u::m;
            arm.goal += (to - arm.goal) * t;
            arm.rise = y - h + t * ((arm.step > 0 ? hb : ha) * u::m - y) +
                       arm.layer - finish;
            return len < fit;
          });
        const auto axis =
          normalized (plan_value (a.axis) - plan_value (b.axis));
        const auto station = [&] (const Arm& arm) {
          return dot (axis, plan_value (arm.goal)) * u::m;
        };
        const auto side = [&] (const Arm& arm) {
          return axis.x () * z_of (arm.goal) - axis.z () * x_of (arm.goal);
        };
        const auto profile = [&] (const Arm& arm) {
          return arm.rise + m_formation.crown.numerical_value_in (one) *
                              apron_fall (side (arm), half);
        };
        const auto ga = quantity_cast<grade> (
          profile (a) / std::max (.5f * u::m, station (a)));
        const auto gb = quantity_cast<grade> (
          profile (b) / std::max (.5f * u::m, -station (b)));
        const auto tilt = .5f * (ga - gb);
        const auto curve = .5f * (ga + gb);
        std::array<grade_t, 2> fan {};
        for (const auto& arm : arms) {
          if (&arm == &a || &arm == &b)
            continue;
          const auto t = station (arm);
          const auto s = side (arm);
          const auto rise =
            profile (arm) - tilt.numerical_value_in (one) * t -
            curve.numerical_value_in (one) * apron_ramp (t, 3.f * u::m);
          const auto q = std::max (meters_t {}, abs (s) - .35f * half);
          const auto run = std::max (2.f * u::m, apron_ramp (q, half));
          fan[s > meters_t {}] = std::clamp (quantity_cast<grade> (rise / run),
                                             -.24f * grade[one],
                                             .24f * grade[one]);
        }

        // 10 bits each for runout (1/16 m), overlap (1/32 m), half-width
        // (1/64 m) and two bits for the finish. See road-apron in terrain.lisp.
        const auto shape =
          (std::uint32_t (std::round (16 * meters_value (outer))) << 22) |
          (std::uint32_t (std::round (32 * meters_value (radius))) << 12) |
          (std::uint32_t (std::round (64 * meters_value (half))) << 2) |
          (finish > gravel   ? 1u
           : finish < gravel ? 2u
                             : 0u);
        const Apron record { anchor,
                             pack_slopes (axis.x () * grade[one],
                                          axis.z () * grade[one]),
                             pack_slopes (tilt, curve),
                             pack_slopes (fan[0], fan[1]),
                             shape };
        const auto begin = std::uint32_t (m_index.size ());
        m_index.push_back (1);
        m_index.insert (m_index.end (), record.begin (), record.end ());
        for (const auto& arm : arms)
          traverse (arm, [&] (std::uint32_t s, auto) {
            if (!built (m_rows[rows_per_segment * s + 1][3]))
              return false;
            auto& word = m_index[base + words_per_segment * s + 2];
            if (word == begin || (word && m_index[word + 1] == anchor))
              return true;
            if (!word) {
              word = begin;
            } else {
              // Short connectors can have a junction at each end.
              const auto old = word;
              const auto n = m_index[old];
              word = std::uint32_t (m_index.size ());
              m_index.push_back (n + 1);
              m_index.insert (m_index.end (), record.begin (), record.end ());
              for (std::size_t k = 1; k <= record.size () * n; ++k)
                m_index.push_back (m_index[old + k]);
            }
            return true;
          });
      }
    }
  }

  void RoadSurface::apply_apron (RoadSample& lane,
                                 plan_position_t here,
                                 std::uint32_t link,
                                 Bed bed) const {
    const auto unpack = [] (std::uint32_t pair) {
      return Vec2 ((float (pair & 65535) - 32768.f) / 32767.f,
                   (float (pair >> 16) - 32768.f) / 32767.f);
    };
    const auto d = abs (lane.across);
    const auto tread = lane.half_width + lane.shoulder;
    if (d >= tread + blend)
      return;
    // The survey already beds the middle of the approach into the
    // deck. Unwind the crown and fill the ruts before the joint too.
    // Use the same station as the bent, mitred approach, not distance
    // to the centre of the abutment. See bridge-approach in terrain.lisp.
    if (link & (deck_start | deck_end)) {
      const auto i = rows_per_segment * lane.segment;
      const auto& [ax, az, bx, bz] = m_rows[i];
      const auto& info = m_rows[i + 1];
      const auto length = cr::hypot (bx - ax, bz - az) * u::m;
      const auto on = lane.along - info[2] * u::m;
      const meters_t from = (link & deck_start) ? on : length - on;
      const auto span = std::clamp (length, .01f * u::m, 4.f * u::m);
      const proportion_t flat = ((link & deck_start) && (link & deck_end)
                                   ? 1.f
                                   : 1.f - road_smoothstep ({}, span, from)) *
                                proportion[one];
      const proportion_t hold =
        (1.f - road_smoothstep (tread, tread + blend, d)) * proportion[one];
      if (flat > proportion_t {} && hold > proportion_t {})
        lane.centre += (lane.centre + apron_depth (info[3], lane.half_width) -
                        tread_height (lane, bed)) *
                       (flat * hold).numerical_value_in (one);
      link &= ~(deck_start | deck_end);
      if (!link)
        return;
    }
    for (std::uint32_t k = 0; k < m_index[link]; ++k) {
      const auto* row = m_index.data () + link + 1 + apron_words * k;
      const auto ref = row[0] / 2;
      const auto back = row[0] % 2;
      const auto& line = m_rows[rows_per_segment * ref];
      const auto pin = plan_position (line[2 * back], line[2 * back + 1]);
      const auto offset = torus_offset (pin, here, m_period);
      const auto reach = float ((row[4] >> 12) & 1023) / 32.f * u::m;
      const auto outer = float (row[4] >> 22) / 16.f * u::m;
      const auto r = hypot (offset);
      if (r >= outer)
        continue;
      const auto amount = (1.f - road_smoothstep (reach, outer, r)) *
                          (1.f - road_smoothstep (tread, tread + blend, d));
      const auto axis = unpack (row[1]);
      const auto slopes = unpack (row[2]);
      const auto fan = unpack (row[3]);
      const auto half = float ((row[4] >> 2) & 1023) / 64.f * u::m;
      const auto depth = row[4] % 4 == 1   ? asphalt + pavement_base
                         : row[4] % 4 == 2 ? .5f * gravel
                                           : gravel;
      const auto t = dot (axis, plan_value (offset)) * u::m;
      const auto s = axis.x () * z_of (offset) - axis.z () * x_of (offset);
      const auto q = std::max (meters_t {}, abs (s) - .35f * half);
      const auto side = s > meters_t {} ? fan.z () : fan.x ();
      const auto crown = m_formation.crown.numerical_value_in (one);
      const auto height =
        m_rows[rows_per_segment * ref + 1][back] * u::m + depth +
        slopes.x () * t + slopes.z () * apron_ramp (t, 3.f * u::m) +
        side * apron_ramp (q, half) - crown * apron_fall (s, half);
      // Correct the formation underneath the finish so both tyre and
      // terrain contact retain the existing crown, verge and ditch logic.
      const auto top = meters_t (tread_height (lane, bed).delta_from_zero ());
      lane.centre += (height - top) * amount;
    }
  }

  RoadSample RoadSurface::nearest (plan_position_t at,
                                   DeckClearance* deck,
                                   Bed bed) const {
    RoadSample best;
    if (deck)
      *deck = {};
    if (empty () || !std::isfinite (meters_value (x_of (at))) ||
        !std::isfinite (meters_value (z_of (at))))
      return best;
    // Per body per frame: the search runs on the rows' own floats.
    const Vec2& period = plan_value (m_period);
    const auto here = into_period (at, m_period);
    const auto wrapped = plan_value (here);
    const float x = wrapped.x ();
    const float z = wrapped.z ();
    const auto bucket = bucket_at (here);
    const std::uint32_t offset = m_index[2 * bucket];
    const std::uint32_t count = m_index[2 * bucket + 1];
    // A route may retrace another in either direction. On their shared
    // stretch, keep the full width of a deck or paved carriageway even
    // when the dirt track's centreline lies nearer. Never extend that
    // priority beyond the end of the segment onto its approaches.
    // Keep in step with road-nearest in terrain.lisp.
    meters_t best_rank = std::numeric_limits<float>::infinity () * u::m;
    meters_t nearest_road = best_rank;
    // A metre-wide tread can cross another at a very different grade.
    // Keep ownership and direction, but fit one continuous walking
    // surface to the nearby arms. See bench-level in terrain.lisp.
    constexpr auto junction = 3.75f * u::m;
    meters_t bench_sum {};
    scale_factor_t bench_weights {};
    for (std::uint32_t k = 0; k < count; ++k) {
      const std::uint32_t s = m_index[offset + k];
      const auto& [ax, az, bx, bz] = m_rows[rows_per_segment * s];
      const auto& [ha, hb, along_a, kind] = m_rows[rows_per_segment * s + 1];
      const auto& [bend_a, bend_b, seg_hw, seg_sh] =
        m_rows[rows_per_segment * s + 2];
      const float px = minimum_image_delta (x - ax, period.x ());
      const float pz = minimum_image_delta (z - az, period.z ());
      const float dx = bx - ax;
      const float dz = bz - az;
      const square_meters_t length2 = (dx * dx + dz * dz) * u::m * u::m;
      const square_meters_t longitudinal = (px * dx + pz * dz) * u::m * u::m;
      const auto zero = square_meters_t::zero ();
      const float t =
        length2 > zero
          ? std::clamp (
              (longitudinal / length2).numerical_value_in (one), 0.0f, 1.0f)
          : 0.0f;
      const meters_t distance = cr::hypot (px - dx * t, pz - dz * t) * u::m;
      if (distance > reach)
        continue;
      const square_meters_t lateral = (dx * pz - dz * px) * u::m * u::m;
      if (deck && (kind == deck_row || kind == tunnel_row) && length2 > zero) {
        // A terrain vertex is shared by six triangles. Its neighbours
        // are one step away along x, z and the (+x,-z) diagonal.
        // Project those three steps onto each axis of the span.
        const meters_t span = std::max (std::abs (dx), std::abs (dz)) * u::m;
        square_meters_t past =
          std::max ({ -longitudinal, longitudinal - length2, zero });
        if (kind == tunnel_row) {
          // A single triangle can otherwise drag the last stretch of
          // pavement up the mountain face. Clear only the cross section
          // at either portal. Leave the roof between them intact.
          const auto flags =
            m_index[2 * m_buckets_x * m_buckets_z + words_per_segment * s + 2];
          past = std::min (flags & deck_start ? abs (longitudinal)
                                              : 1.e6f * u::m * u::m,
                           flags & deck_end ? abs (longitudinal - length2)
                                            : 1.e6f * u::m * u::m);
        }
        const meters_t length =
          std::sqrt (length2.numerical_value_in (u::m * u::m)) * u::m;
        const square_meters_t side =
          abs (lateral) -
          length * ((kind == tunnel_row ? seg_hw : seg_hw + seg_sh) * u::m);
        const meters_t beyond =
          std::max (past / std::max (span, std::abs (dx - dz) * u::m),
                    side / std::max (span, std::abs (dx + dz) * u::m));
        if (beyond < deck->beyond)
          *deck = { beyond,
                    surface_elevation_point ((ha + (hb - ha) * t) * u::m) };
      }
      const bool road = kind != footpath_row;
      // Fill the outside of each bend to its mitre. Square ends
      // alone would give a wedge of the road back to the dirt track.
      const bool inside =
        longitudinal >= std::min (zero, lateral * bend_a) &&
        longitudinal <= length2 - std::min (zero, lateral * bend_b) &&
        distance <= (seg_hw + seg_sh) * u::m;
      const auto slopes =
        road
          ? 0u
          : m_index[2 * m_buckets_x * m_buckets_z + words_per_segment * s + 2];
      meters_t priority = (!inside                          ? 0.0f
                           : (kind == 2.0f || kind == 6.0f) ? 24.0f
                           : kind == 3.0f                   ? 12.0f
                                                            : 0.0f) *
                          u::m;
      // The circuit's paint has no height. At a crossing it must not
      // replace half a jump with the raw hillside. Keep the whole bank
      // through the toe where section() blends back into the field.
      if (slopes && seg_hw * u::m > 2.f * u::m) {
        const auto toe = (seg_hw + seg_sh) * u::m + 1.6f * blend;
        if (distance <= toe)
          priority = toe;
      }
      // A walk worn into an existing hillside can meet another tread
      // anywhere on its cut or fill. Leave all of that bank in place,
      // including its narrow ends. Paint has its own edge test.
      if (kind == footpath_row && !slopes && seg_hw < 2.f)
        priority = -6.f * u::m;
      const meters_t rank = distance + (road ? 0.0f : 7.0f) * u::m - priority;
      if (road)
        nearest_road = std::min (nearest_road, rank);
      const bool wins = rank < best_rank;
      if (!wins && (road || !slopes || seg_hw > 2.f || distance >= junction))
        continue;
      RoadSample sample;
      const float length = std::sqrt (length2.numerical_value_in (u::m * u::m));
      const float way_x = length > 0.0f ? dx / length : 1.0f;
      const float way_z = length > 0.0f ? dz / length : 0.0f;
      sample.found = true;
      sample.segment = s;
      sample.kind = road ? Road::Kind::Road : Road::Kind::Footpath;
      sample.bridge = kind == 2.0f;
      sample.tunnel = kind == 6.0f;
      sample.paved = kind == 3.0f || kind == 6.0f;
      sample.half_width =
        seg_hw > 0.0f ? seg_hw * u::m : m_formation.half_width;
      sample.shoulder = seg_sh > 0.0f || sample.bridge || sample.tunnel
                          ? seg_sh * u::m
                          : m_formation.shoulder;
      sample.direction = plan_unit_direction (Vec2 (way_x, way_z));
      // Past the segment's end the distance is from the end: a road
      // ends rounded where it ends, and no further on.
      sample.across = std::copysign (meters_value (distance),
                                     lateral.numerical_value_in (u::m * u::m)) *
                      u::m;
      const auto on = (px * way_x + pz * way_z) * u::m;
      const auto side = (way_x * pz - way_z * px) * u::m;
      const auto run = length * u::m;
      const RoadBend bend { bend_a * grade[one], bend_b * grade[one] };
      const auto share =
        bend.rounded (run, !road)
          ? bend.station (sample, on, side, run).numerical_value_in (one)
          : mitred (on, side, run, bend_a, bend_b);
      sample.along = (along_a + share * length) * u::m;
      sample.centre = surface_elevation_point ((ha + (hb - ha) * share) * u::m);
      sample.grade = (length > 0.0f ? (hb - ha) / length : 0.0f) * grade[one];
      sample.benched = slopes != 0;
      if (slopes) {
        const auto tilt =
          (std::lerp (float (slopes & 65535), float (slopes >> 16), share) -
           32768.f) /
          32767.f;
        sample.bench_height =
          sample.centre + tilt * std::clamp (sample.across,
                                             -sample.half_width,
                                             sample.half_width);
      }
      // Only walking paths share a junction profile. A racing
      // bend is one bank. Measuring tilt from adjacent segment
      // endpoints would tilt the tread twice, most of all near its
      // centre, where the endpoint distance can change sign.
      if (sample.benched && sample.half_width <= 2.f * u::m &&
          distance < junction) {
        const auto fall = 1.f - road_smoothstep ({}, junction, distance);
        const auto w = fall * fall;
        bench_sum += meters_t (sample.bench_height.delta_from_zero ()) * w;
        bench_weights += w * scale_factor[one];
      }
      if (wins) {
        best = sample;
        best_rank = rank;
      }
    }
    if (best.found) {
      const auto data =
        2 * m_buckets_x * m_buckets_z + words_per_segment * best.segment;
      if (m_index[data] && m_index[data] != turning_code) {
        const auto run = .01f * float (m_index[data]) * u::m;
        best.to_end = std::min (best.along, run - best.along);
      }
      if (best.kind == Road::Kind::Road) {
        const auto link = m_index[data + 2];
        if (best.bridge)
          best.paved = link == deck_paved;
        else if (!best.tunnel && link)
          apply_apron (best, here, link, bed);
      } else if (best.benched) {
        best.bench_clearance = std::min (best.to_end, nearest_road - best_rank);
        if (best.half_width <= 2.f * u::m && abs (best.across) < junction &&
            bench_weights > .0001f * scale_factor[one])
          best.bench_height = surface_elevation_point (
            bench_sum / bench_weights.numerical_value_in (one));
        // Two worn lines, shallow enough to cross while overtaking.
        // Cut after blending the stations, as in bench-level.
        if (best.half_width > 2.f * u::m) {
          const auto rut = abs (abs (best.across) - 1.1f * u::m);
          best.bench_height -=
            .065f * u::m * (1.f - road_smoothstep ({}, .6f * u::m, rut));
        } else if (bed == Bed::Worn)
          best.bench_height += gravel_section (best, bed_ground (best));
      }
      best.tier = way_tier (best);
    }
    return best;
  }

  SurfaceElevation RoadSurface::ground (plan_position_t at,
                                        SurfaceElevation field,
                                        Bed bed) const {
    return section (nearest (at, nullptr, bed), field, bed);
  }

  SurfaceElevation RoadSurface::tread_height (const RoadSample& sample,
                                              Bed bed) const {
    if (sample.benched)
      return sample.bench_height;
    const meters_t d = abs (sample.across);
    const meters_t half = sample.half_width;
    const SurfaceElevation centre = sample.centre;
    const auto surfacing = sample.paved ? paved_section (sample)
                           : bed == Bed::Worn
                             ? gravel_section (sample, bed_ground (sample))
                             : gravel_layer (sample);
    const SurfaceElevation road =
      centre - m_formation.crown.numerical_value_in (one) * std::min (d, half) +
      surfacing;
    return road;
  }

  SurfaceElevation RoadSurface::section (const RoadSample& sample,
                                         SurfaceElevation field,
                                         Bed bed) const {
    if (!sample.found)
      return field;
    const meters_t d = abs (sample.across);
    const SurfaceElevation centre = sample.centre;
    // The deck is level across to its kerbs. Terrain refinement can
    // raise the field at the abutments. The mesh cuts it back under the
    // planks, so never ride that field through the deck.
    const meters_t tread = sample.half_width + sample.shoulder;
    if (sample.tunnel)
      return field;
    if (sample.bridge)
      return d <= tread ? centre : field;
    if (sample.kind != Road::Kind::Road && !sample.benched)
      return field;
    const SurfaceElevation road = tread_height (sample, bed);
    // A diagonal footpath can leave a track's verge well past the end
    // of the survey. Ease the bench out of that very triangle instead of
    // stepping straight from its bank to the full cross-section.
    const auto toe = tread + (sample.benched ? 1.6f : 1.f) * blend;
    const float weight =
      (1.f - road_smoothstep (tread, toe, d)) *
      (sample.benched ? road_smoothstep ({}, blend, sample.bench_clearance)
                      : 1.f);
    return field + (road - field) * weight;
  }

  void RoadSurface::place_guardrails (const RoadNetwork& network,
                                      const ElevationField& field) {
    m_guardrails.clear ();
    m_guardrail_spans.clear ();
    m_guardrail_index.clear ();
    // The field takes the point as it lies along the road, unwrapped.
    const auto drawn = [&] (plan_position_t at) {
      return ground (at, field (at));
    };
    const std::vector<bool> paved = paved_roads (network);
    const auto line_road = [&] (std::size_t r, std::vector<Guardrail>& built) {
      const Road& road = network.roads[r];
      if (!paved[r] || road.heights.size () != road.points.size () ||
          road.points.size () < 2)
        return;
      const bool explicit_tier = road.tier != WayTier::Count;
      const meters_t road_half = explicit_tier
                                   ? tier_spec (road.tier).half_width
                                   : m_formation.half_width;
      const meters_t road_shoulder =
        explicit_tier ? tier_spec (road.tier).shoulder : m_formation.shoulder;
      const meters_t road_tread = road_half + road_shoulder;
      const meters_t rail_offset =
        std::max (guardrail_offset, road_tread + 0.35f * u::m);
      std::vector<bool> spans (road.points.size (), false);
      for (const RoadBridge& bridge : road.bridges)
        for (std::size_t k = bridge.first;
             k <= bridge.last && k < spans.size ();
             ++k)
          spans[k] = true;
      for (const RoadTunnel& tunnel : road.tunnels)
        for (std::size_t k = tunnel.first;
             k <= tunnel.last && k < spans.size ();
             ++k)
          spans[k] = true;
      // A post's place every few metres along the road, on either side.
      struct Station {
        plan_position_t at;
        plan_direction_t left;
        SurfaceElevation edge;
        bool bridge;
      };
      std::vector<Station> stations;
      meters_t next = 0.0f * u::m, walked = 0.0f * u::m;
      for (std::size_t k = 1; k < road.points.size (); ++k) {
        const plan_position_t a = road.points[k - 1];
        const plan_position_t b = road.points[k];
        const plan_displacement_t step = b - a;
        const meters_t length = hypot (step);
        if (length < 1e-3f * u::m)
          continue;
        const Vec2 way = plan_value (step) / meters_value (length);
        const plan_direction_t left =
          plan_unit_direction (Vec2 (-way.z (), way.x ()));
        for (; next <= walked + length; next += guardrail_spacing) {
          const float t = ((next - walked) / length).numerical_value_in (one);
          stations.push_back (
            { a + plan_displacement (plan_value (step) * t),
              left,
              surface_elevation_point (
                std::lerp (surface_elevation_value (road.heights[k - 1]),
                           surface_elevation_value (road.heights[k]),
                           t) *
                u::m) -
                m_formation.crown.numerical_value_in (one) * road_half,
              spans[k - 1] || spans[k] });
        }
        walked += length;
      }
      for (const float side : { -1.0f, 1.0f }) {
        const std::size_t n = stations.size ();
        // Away from the road on this side.
        const auto out = [&] (const Station& s) {
          return plan_unit_direction (plan_value (s.left) * side);
        };
        std::vector<std::uint8_t> valid (n), wanted (n);
        const auto survey = [&] (std::size_t i) {
          const Station& s = stations[i];
          const plan_position_t post = s.at + along (out (s), rail_offset);
          // Not on a tread: inside a tight bend, or across a junction.
          const RoadSample there = nearest (post);
          valid[i] =
            !s.bridge && !(there.found && there.kind == Road::Kind::Road &&
                           abs (there.across) <
                             there.half_width + there.shoulder + 0.2f * u::m);
          // Where the ground a few metres out lies well below the road.
          const plan_position_t beyond =
            s.at + along (out (s), road_tread + 3.0f * u::m);
          wanted[i] = valid[i] && s.edge - drawn (beyond) >= 0.7f * u::m;
        };
        parallel_chunks (n, 256, [&] (std::size_t begin, std::size_t end) {
          for (auto i = begin; i < end; ++i)
            survey (i);
        });
        // One post more at either end of a run, which also closes a gap
        // of one; runs shorter than a car stay unbuilt.
        Guardrail run;
        const auto flush = [&] {
          if (run.posts.size () >= 4)
            built.push_back (std::move (run));
          run.posts.clear ();
        };
        for (std::size_t i = 0; i < n; ++i) {
          const bool prev_wanted =
            i > 0 ? wanted[i - 1] : (road.loop && n > 1 && wanted[n - 1]);
          const bool next_wanted =
            i + 1 < n ? wanted[i + 1] : (road.loop && n > 1 && wanted[0]);
          const bool on = valid[i] && (wanted[i] || prev_wanted || next_wanted);
          if (!on) {
            flush ();
            continue;
          }
          const Station& s = stations[i];
          const plan_position_t post = s.at + along (out (s), rail_offset);
          run.posts.push_back (
            { post, s.edge + guardrail_height, drawn (post), out (s) });
        }
        flush ();
      }
    };
    std::vector<std::vector<Guardrail>> built (network.roads.size ());
    parallel_chunks (
      built.size (), 1, [&] (std::size_t begin, std::size_t end) {
        for (auto r = begin; r < end; ++r)
          line_road (r, built[r]);
      });
    for (auto& rails : built)
      std::ranges::move (rails, std::back_inserter (m_guardrails));
    if (m_guardrails.empty () || m_buckets_x <= 0 || m_buckets_z <= 0)
      return;
    BucketLists buckets (static_cast<std::size_t> (m_buckets_x) * m_buckets_z);
    const meters_t cell_x = bucket_x ();
    const meters_t cell_z = bucket_z ();
    const auto cell = [] (meters_t at, meters_t side) {
      return static_cast<int> (
        std::floor ((at / side).numerical_value_in (one)));
    };
    for (std::size_t r = 0; r < m_guardrails.size (); ++r) {
      const Guardrail& run = m_guardrails[r];
      for (std::size_t i = 1; i < run.posts.size (); ++i) {
        const auto span_index =
          static_cast<std::uint32_t> (m_guardrail_spans.size ());
        m_guardrail_spans.push_back (
          { static_cast<std::uint32_t> (r), static_cast<std::uint32_t> (i) });
        const plan_position_t a = into_period (run.posts[i - 1].at, m_period);
        const plan_position_t b = a + (run.posts[i].at - run.posts[i - 1].at);
        const int x0 =
          cell (std::min (x_of (a), x_of (b)) - guardrail_spacing, cell_x);
        const int x1 =
          cell (std::max (x_of (a), x_of (b)) + guardrail_spacing, cell_x);
        const int z0 =
          cell (std::min (z_of (a), z_of (b)) - guardrail_spacing, cell_z);
        const int z1 =
          cell (std::max (z_of (a), z_of (b)) + guardrail_spacing, cell_z);
        for (int z = z0; z <= z1; ++z)
          for (int x = x0; x <= x1; ++x)
            buckets.add (
              static_cast<std::size_t> (wrap_index (z, m_buckets_z)) *
                  m_buckets_x +
                static_cast<std::size_t> (wrap_index (x, m_buckets_x)),
              span_index);
      }
    }
    buckets.settle ();
    m_guardrail_index.resize (2 * buckets.size ());
    for (std::size_t bucket = 0; bucket < buckets.size (); ++bucket) {
      const auto spans = buckets[bucket];
      m_guardrail_index[2 * bucket] =
        static_cast<std::uint32_t> (m_guardrail_index.size ());
      m_guardrail_index[2 * bucket + 1] =
        static_cast<std::uint32_t> (spans.size ());
      if (!spans.empty ())
        m_guardrail_index.insert (
          m_guardrail_index.end (), spans.begin (), spans.end ());
    }
  }

  std::vector<std::uint32_t>
  RoadSurface::bridge_segments_near (plan_position_t centre,
                                     meters_t half_extent) const {
    std::vector<std::uint32_t> result;
    if (!m_has_bridges || empty () || m_buckets_x <= 0 || m_buckets_z <= 0 ||
        !std::isfinite (meters_value (x_of (centre))) ||
        !std::isfinite (meters_value (z_of (centre))) ||
        std::isnan (meters_value (half_extent)))
      return result;
    const meters_t extent = std::max (half_extent, 0.0f * u::m);
    const plan_position_t wrapped = into_period (centre, m_period);
    const meters_t cell_x = bucket_x ();
    const meters_t cell_z = bucket_z ();
    int x0 = 0;
    int x1 = m_buckets_x - 1;
    if (extent < 0.5f * x_of (m_period)) {
      x0 = static_cast<int> (std::floor (
        ((x_of (wrapped) - extent) / cell_x).numerical_value_in (one)));
      x1 = static_cast<int> (std::floor (
        ((x_of (wrapped) + extent) / cell_x).numerical_value_in (one)));
      if (x1 - x0 + 1 >= m_buckets_x) {
        x0 = 0;
        x1 = m_buckets_x - 1;
      }
    }
    int z0 = 0;
    int z1 = m_buckets_z - 1;
    if (extent < 0.5f * z_of (m_period)) {
      z0 = static_cast<int> (std::floor (
        ((z_of (wrapped) - extent) / cell_z).numerical_value_in (one)));
      z1 = static_cast<int> (std::floor (
        ((z_of (wrapped) + extent) / cell_z).numerical_value_in (one)));
      if (z1 - z0 + 1 >= m_buckets_z) {
        z0 = 0;
        z1 = m_buckets_z - 1;
      }
    }
    for (int z = z0; z <= z1; ++z) {
      const std::size_t row =
        static_cast<std::size_t> (wrap_index (z, m_buckets_z)) * m_buckets_x;
      for (int x = x0; x <= x1; ++x) {
        const std::size_t slot =
          row + static_cast<std::size_t> (wrap_index (x, m_buckets_x));
        const std::uint32_t offset = m_index[2 * slot];
        const std::uint32_t count = m_index[2 * slot + 1];
        for (std::uint32_t k = 0; k < count; ++k) {
          const std::uint32_t s = m_index[offset + k];
          if (m_rows[rows_per_segment * s + 1][3] == 2.0f)
            result.push_back (s);
        }
      }
    }
    std::sort (result.begin (), result.end ());
    result.erase (std::unique (result.begin (), result.end ()), result.end ());
    return result;
  }

  std::vector<RoadSurface::GuardrailSpan>
  RoadSurface::guardrail_spans_near (plan_position_t centre,
                                     meters_t half_extent) const {
    std::vector<GuardrailSpan> result;
    if (m_guardrail_spans.empty () || m_buckets_x <= 0 || m_buckets_z <= 0 ||
        !std::isfinite (meters_value (x_of (centre))) ||
        !std::isfinite (meters_value (z_of (centre))) ||
        std::isnan (meters_value (half_extent)))
      return result;
    const meters_t extent = std::max (half_extent, 0.0f * u::m);
    const plan_position_t wrapped = into_period (centre, m_period);
    const meters_t cell_x = bucket_x ();
    const meters_t cell_z = bucket_z ();
    int x0 = 0;
    int x1 = m_buckets_x - 1;
    if (extent < 0.5f * x_of (m_period)) {
      x0 = static_cast<int> (std::floor (
        ((x_of (wrapped) - extent) / cell_x).numerical_value_in (one)));
      x1 = static_cast<int> (std::floor (
        ((x_of (wrapped) + extent) / cell_x).numerical_value_in (one)));
      if (x1 - x0 + 1 >= m_buckets_x) {
        x0 = 0;
        x1 = m_buckets_x - 1;
      }
    }
    int z0 = 0;
    int z1 = m_buckets_z - 1;
    if (extent < 0.5f * z_of (m_period)) {
      z0 = static_cast<int> (std::floor (
        ((z_of (wrapped) - extent) / cell_z).numerical_value_in (one)));
      z1 = static_cast<int> (std::floor (
        ((z_of (wrapped) + extent) / cell_z).numerical_value_in (one)));
      if (z1 - z0 + 1 >= m_buckets_z) {
        z0 = 0;
        z1 = m_buckets_z - 1;
      }
    }
    std::vector<std::uint32_t> ids;
    for (int z = z0; z <= z1; ++z) {
      const std::size_t row =
        static_cast<std::size_t> (wrap_index (z, m_buckets_z)) * m_buckets_x;
      for (int x = x0; x <= x1; ++x) {
        const std::size_t slot =
          row + static_cast<std::size_t> (wrap_index (x, m_buckets_x));
        const std::uint32_t offset = m_guardrail_index[2 * slot];
        const std::uint32_t count = m_guardrail_index[2 * slot + 1];
        for (std::uint32_t k = 0; k < count; ++k)
          ids.push_back (m_guardrail_index[offset + k]);
      }
    }
    std::sort (ids.begin (), ids.end ());
    ids.erase (std::unique (ids.begin (), ids.end ()), ids.end ());
    result.reserve (ids.size ());
    for (const std::uint32_t id : ids)
      result.push_back (m_guardrail_spans[id]);
    return result;
  }

  std::vector<std::uint32_t>
  RoadSurface::tunnel_segments_near (plan_position_t centre,
                                     meters_t half_extent) const {
    std::vector<std::uint32_t> result;
    if (!m_has_tunnels || empty () || m_buckets_x <= 0 || m_buckets_z <= 0 ||
        !std::isfinite (meters_value (x_of (centre))) ||
        !std::isfinite (meters_value (z_of (centre))) ||
        std::isnan (meters_value (half_extent)))
      return result;
    const meters_t extent = std::max (half_extent, 0.0f * u::m);
    const plan_position_t wrapped = into_period (centre, m_period);
    const meters_t cell_x = bucket_x ();
    const meters_t cell_z = bucket_z ();
    int x0 = 0, x1 = m_buckets_x - 1;
    if (extent < 0.5f * x_of (m_period)) {
      x0 = static_cast<int> (std::floor (
        ((x_of (wrapped) - extent) / cell_x).numerical_value_in (one)));
      x1 = static_cast<int> (std::floor (
        ((x_of (wrapped) + extent) / cell_x).numerical_value_in (one)));
      if (x1 - x0 + 1 >= m_buckets_x) {
        x0 = 0;
        x1 = m_buckets_x - 1;
      }
    }
    int z0 = 0, z1 = m_buckets_z - 1;
    if (extent < 0.5f * z_of (m_period)) {
      z0 = static_cast<int> (std::floor (
        ((z_of (wrapped) - extent) / cell_z).numerical_value_in (one)));
      z1 = static_cast<int> (std::floor (
        ((z_of (wrapped) + extent) / cell_z).numerical_value_in (one)));
      if (z1 - z0 + 1 >= m_buckets_z) {
        z0 = 0;
        z1 = m_buckets_z - 1;
      }
    }
    for (int z = z0; z <= z1; ++z) {
      const std::size_t row =
        static_cast<std::size_t> (wrap_index (z, m_buckets_z)) * m_buckets_x;
      for (int x = x0; x <= x1; ++x) {
        const std::size_t slot =
          row + static_cast<std::size_t> (wrap_index (x, m_buckets_x));
        const std::uint32_t offset = m_index[2 * slot];
        const std::uint32_t count = m_index[2 * slot + 1];
        for (std::uint32_t k = 0; k < count; ++k) {
          const std::uint32_t s = m_index[offset + k];
          if (m_rows[rows_per_segment * s + 1][3] == tunnel_row)
            result.push_back (s);
        }
      }
    }
    std::sort (result.begin (), result.end ());
    result.erase (std::unique (result.begin (), result.end ()), result.end ());
    return result;
  }

  void RoadSurface::append_tunnel (std::vector<TunnelPiece>& pieces,
                                   std::uint32_t segment,
                                   plan_position_t here) const {
    if (segment >= m_segment_count)
      return;
    const auto& [ha, hb, along_a, kind] =
      m_rows[rows_per_segment * segment + 1];
    (void)ha;
    (void)hb;
    if (kind != tunnel_row)
      return;
    const std::size_t directory =
      2u * static_cast<std::size_t> (m_buckets_x) * m_buckets_z;
    const std::uint32_t flags =
      m_index[directory + words_per_segment * segment + 2];
    pieces.push_back ({ deck (segment, here),
                        along_a * u::m,
                        (flags & deck_start) != 0u,
                        (flags & deck_end) != 0u });
  }

  std::optional<RoadSurface::TunnelInterior>
  RoadSurface::inside_tunnel (position_t at) const {
    if (!m_has_tunnels || empty ())
      return std::nullopt;
    const RoadSample s = nearest (plan (at));
    if (!s.found || !s.tunnel)
      return std::nullopt;
    const meters_t half =
      s.half_width > 0.0f * u::m ? s.half_width : tunnel_half_width;
    if (abs (s.across) > half + 0.8f * u::m)
      return std::nullopt;
    // The nearest-road test has round end caps. In front of a portal
    // its signed distance includes the approach along the track. Only
    // the transverse component sets headroom under the arch.
    const Deck segment = deck (s.segment, plan (at));
    const plan_displacement_t offset = plan (at) - plan (segment.a);
    const auto& way = plan_value (s.direction);
    const meters_t across = way.x () * z_of (offset) - way.z () * x_of (offset);
    const SurfaceElevation floor = s.centre;
    const SurfaceElevation ceiling =
      floor + tunnel_vault_height (across, half) + s.shoulder;
    const SurfaceElevation py = surface_elevation_point (y_of (at));
    // Trigger only when inside the bore envelope (well below the intact
    // mountain roof overhead).
    if (py < floor - 2.5f * u::m || py > ceiling + 1.2f * u::m)
      return std::nullopt;
    return TunnelInterior {
      floor, ceiling, across, half, s.direction, s.to_end
    };
  }

  bool RoadSurface::portal_hole (plan_position_t at,
                                 SurfaceElevation field) const {
    if (!m_has_tunnels || empty ())
      return false;
    const RoadSample s = nearest (at);
    if (!s.found || !s.tunnel)
      return false;
    const meters_t half =
      s.half_width > 0.0f * u::m ? s.half_width : tunnel_half_width;
    if (abs (s.across) > half + 0.45f * u::m)
      return false;
    const SurfaceElevation floor = s.centre;
    const SurfaceElevation ceiling =
      floor + tunnel_vault_height (s.across, half) + s.shoulder;
    return field >= floor - 2.2f * u::m && field <= ceiling + 0.65f * u::m;
  }
}
