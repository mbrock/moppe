#include <moppe/terrain/roads.hh>

#include <moppe/correct_math.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/parallel.hh>
#include <moppe/profile.hh>
#include <moppe/terrain/bilinear_ground.hh>
#include <moppe/terrain/river.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

// Building the planned roads into the ground. Each road's tread follows a
// height profile solved along its line, and the ground round it is set by
// its cross-section at the distance from the line: the formation where the
// tread is, the batters beyond, the natural ground where they meet it. The
// river beds (channel.cc) are cut the same way.
namespace moppe::terrain {
  namespace {
    // No distance yet: nothing claims the cell, no culvert is near.
    constexpr meters_t far = std::numeric_limits<float>::infinity () * u::m;
    // Over and under every height: no pin, no floor.
    constexpr SurfaceElevation above_all { far };
    constexpr SurfaceElevation below_all { -far };

    bool finite (SurfaceElevation height) {
      return std::isfinite (surface_elevation_value (height));
    }

    // Half way between two heights, as 0.5 (a + b).
    SurfaceElevation midpoint (SurfaceElevation a, SurfaceElevation b) {
      return SurfaceElevation (0.5f *
                               (a.delta_from_zero () + b.delta_from_zero ()));
    }

    // How far a grade climbs over a run: a grade is height over length,
    // so over a length it is a height, here in the ground's frame.
    ElevationChange rise (grade_t grade, meters_t run) {
      return quantity_cast<surface_elevation> (isq::height (grade * run));
    }

    // Bounds every value within `grade` per metre of each bound given:
    // below by the highest of `lower`'s cones, above by the lowest of
    // `upper`'s. Two passes, as each cone only widens along the line; a
    // closed loop runs each direction twice across its seam so cones wrap
    // cleanly.
    void cones (std::span<const meters_t> along,
                std::vector<SurfaceElevation>& lower,
                std::vector<SurfaceElevation>& upper,
                grade_t grade,
                bool loop = false,
                std::span<const grade_t> limits = {}) {
      const std::size_t n = along.size ();
      if (n < 2)
        return;
      const auto allowed = [&] (std::size_t i) {
        return rise (limits.empty () ? grade : limits[i],
                     along[i] - along[i - 1]);
      };
      const auto sync = [&] {
        if (!loop)
          return;
        lower[0] = lower[n - 1] = std::max (lower[0], lower[n - 1]);
        upper[0] = upper[n - 1] = std::min (upper[0], upper[n - 1]);
      };
      const int passes = loop ? 2 : 1;
      for (int pass = 0; pass < passes; ++pass) {
        sync ();
        for (std::size_t i = 1; i < n; ++i) {
          const ElevationChange climb = allowed (i);
          lower[i] = std::max (lower[i], lower[i - 1] - climb);
          upper[i] = std::min (upper[i], upper[i - 1] + climb);
        }
      }
      for (int pass = 0; pass < passes; ++pass) {
        sync ();
        for (std::size_t i = n - 1; i-- > 0;) {
          const ElevationChange climb = allowed (i + 1);
          lower[i] = std::max (lower[i], lower[i + 1] - climb);
          upper[i] = std::min (upper[i], upper[i + 1] + climb);
        }
      }
      sync ();
    }

    // Average the piecewise-linear profile over a fixed length. Counting
    // samples instead gives a short bend a disproportionate vote, and
    // can double the slope as samples enter and leave the window.
    std::vector<SurfaceElevation>
    ease_profile (std::span<const meters_t> along,
                  std::span<const SurfaceElevation> values,
                  meters_t half,
                  bool loop) {
      const auto n = values.size ();
      if (n < 2)
        return { values.begin (), values.end () };
      const auto reach =
        std::min (half, 0.5f * (along.back () - along.front ()));
      if (reach <= 0.0f * u::m)
        return { values.begin (), values.end () };
      std::vector<SurfaceElevation> result (n);
      for (std::size_t i = 0; i < n; ++i) {
        ElevationChange shift {};
        for (const bool back : { false, true }) {
          auto j = i;
          auto left = reach;
          while (left > 0.0f * u::m) {
            if (back ? j == 0 : j + 1 == n) {
              if (!loop) {
                // Extend the terminal level beyond the road.
                shift +=
                  (values[j] - values[i]) * static_cast<float> (left / reach);
                break;
              }
              j = back ? n - 1 : 0;
            }
            const auto k = back ? j - 1 : j + 1;
            const auto length = abs (along[k] - along[j]);
            if (length > 0.0f * u::m) {
              const auto take = std::min (left, length);
              const auto end =
                lerp (values[j],
                      values[k],
                      static_cast<float> (take / length) * blend_weight[one]);
              shift += (midpoint (values[j], end) - values[i]) *
                       static_cast<float> (take / reach);
              left -= take;
            }
            j = k;
          }
        }
        result[i] = values[i] + 0.5f * shift;
      }
      return result;
    }

    // The survey says which side of a hill to go round. Set out a turn
    // between its legs before cutting a bench or solving the grade.
    // A cart road already has a fitted centre line. A footbridge has
    // fixed abutments and its spans refer to the original stations.
    void set_out_trails (RoadNetwork& network,
                         const BilinearGround& bed,
                         const FloodField& flood,
                         plan_extent_t period) {
      const auto key = [period] (plan_position_t p) {
        p = wrap (p, period);
        return std::pair { x_of (p), z_of (p) };
      };
      std::set<std::pair<meters_t, meters_t>> fixed;
      for (const auto& road : network.roads)
        if (road.points.size () > 1) {
          fixed.insert (key (road.points.front ()));
          fixed.insert (key (road.points.back ()));
        }
      for (const auto& place : network.places)
        fixed.insert (key (place.at));

      for (auto& path : network.roads) {
        if (path.kind != Road::Kind::Footpath || path.points.size () < 3 ||
            !path.bridges.empty () || !path.culverts.empty () ||
            !path.tunnels.empty ())
          continue;
        const auto& spec =
          tier_spec (path.tier == WayTier::FaintPath ? WayTier::FaintPath
                                                     : WayTier::Trail);
        const auto& knots = path.points;
        std::vector<plan_position_t> line { knots.front () };
        line.reserve (knots.size ());
        const auto turn = [&] (std::size_t i) {
          const auto p = knots[i];
          const auto in = p - knots[i - 1], out = knots[i + 1] - p;
          const auto leg = std::min (hypot (in), hypot (out));
          if (leg < 2.f * u::m || fixed.contains (key (p)))
            return false;
          const auto a = direction_of (in), b = direction_of (out);
          const auto sine = .5f * hypot (plan_value (b) - plan_value (a));
          if (sine < .095f)
            return false;
          const auto cosine = .5f * hypot (plan_value (b) + plan_value (a));
          if (cosine < .16f)
            return false;

          // A rational quadratic of weight cos(turn / 2) is a circle.
          // Trim at most 44 percent of each leg so even the two noses
          // of a switchback have a common tangent between them. The
          // tip moves by trim * tan(turn / 4) at most.
          const auto quarter = sine / (1.f + cosine);
          const auto radius = 6.f * u::m + 2.f * spec.min_turn_radius;
          const auto trim = std::min<meters_t> (
            { .44f * leg, radius * (sine / cosine), 5.f * u::m / quarter });
          for (const auto scale : { 1.f, .65f, .4f, .30f, .23f }) {
            // A steep rock face may leave room only for a very tight
            // turn. Both edges need to fit inside its radius. Don't
            // bunch stations together where the arc is shortest.
            const auto r = trim * scale * (cosine / sine);
            if (r < spec.half_width + spec.shoulder ||
                trim * scale < .8f * u::m)
              break;
            const auto steps = std::min (16.f, 8.f + 4.f * meters_value (r));
            const int count = std::max (2, int (std::ceil (steps * quarter)));
            const auto back = along (a, -trim * scale);
            const auto ahead = along (b, trim * scale);
            // Read the new ground against the nearest part of the old
            // survey. Don't spend more than the bench cut on the turn,
            // or shortcut the bank of a pond. Try a tighter radius.
            const auto first = line.size ();
            for (int j = 0; j <= count; ++j) {
              const auto t = float (j) / count, u = 1.f - t;
              const auto offset = (back * (u * u) + ahead * (t * t)) /
                                  (u * u + 2.f * cosine * t * u + t * t);
              const auto q = p + offset;
              const auto leg_dir = 2 * j < count ? a : b;
              const auto old =
                p + along (leg_dir, meters_t (dot (offset, leg_dir)));
              if (flood.water_depths ()[bed.nearest_cell (q)] > .01f * u::m ||
                  abs (bed.at (q) - bed.at (old)) > spec.half_width * .75f)
                break;
              line.push_back (q);
            }
            if (line.size () == first + count + 1)
              return true;
            line.resize (first);
          }
          return false;
        };
        for (std::size_t i = 1; i + 1 < knots.size (); ++i)
          if (!turn (i))
            line.push_back (knots[i]);
        line.push_back (knots.back ());
        path.points = std::move (line);
      }
    }

    // Work in metres along the trail, not in terrain cells. A single
    // survey chord can cross several hollows on the large maps.
    void bench_trail (Road& path, const BilinearGround& bed) {
      constexpr auto station = 6.f * u::m;
      constexpr auto probe = 2.f * u::m;
      constexpr auto drainage = .05f * grade[one];
      constexpr auto landing = .03f * grade[one];
      const auto& spec = tier_spec (
        path.tier == WayTier::FaintPath ? WayTier::FaintPath : WayTier::Trail);
      std::vector<plan_position_t> line { path.points.front () };
      for (std::size_t i = 1; i < path.points.size (); ++i) {
        const auto a = path.points[i - 1];
        const auto step = path.points[i] - a;
        const int pieces = static_cast<int> (
          std::ceil (static_cast<float> (hypot (step) / station)));
        for (int k = 1; k < pieces; ++k)
          line.push_back (a + step * (static_cast<float> (k) / pieces));
        line.push_back (path.points[i]);
      }
      path.points = std::move (line);
      const auto& p = path.points;
      const auto n = p.size ();
      std::vector<meters_t> along (n);
      std::vector<grade_t> limits (n, spec.maximum_grade);
      path.outslope.resize (n);
      path.heights.resize (n);
      for (std::size_t i = 0; i < n; ++i) {
        path.heights[i] = bed.at (p[i]);
        if (i)
          along[i] = along[i - 1] + hypot (p[i] - p[i - 1]);
        const auto chord = p[std::min (i + 1, n - 1)] - p[i ? i - 1 : i];
        const auto side =
          plan_displacement (-z_of (chord), x_of (chord)) *
          static_cast<float> (probe / std::max (hypot (chord), .001f * u::m));
        const auto tilt =
          quantity_cast<grade> (quantity_cast<isq::length> (
                                  bed.at (p[i] + side) - bed.at (p[i] - side)) /
                                (2.f * probe));
        path.outslope[i] = std::clamp (tilt, -drainage, drainage);
        // Look through the rounded nose of a climbing turn. Neither
        // individual deflection need be as much as a right angle.
        const auto before = p[i > 2 ? i - 3 : 0];
        const auto after = p[std::min (i + 3, n - 1)];
        if (dot (p[i] - before, after - p[i]) < square_meters_t {})
          limits[i] = limits[i + 1] = landing;
      }
      auto lower = ease_profile (along, path.heights, 3.f * u::m, path.loop);
      auto upper = lower;
      cones (along, lower, upper, spec.maximum_grade, path.loop, limits);
      // Keep natural grade reversals. A remote summit cannot force an
      // unlimited embankment through the valley below it.
      const auto work = spec.half_width * .75f;
      for (std::size_t i = 0; i < n; ++i) {
        const auto level = midpoint (lower[i], upper[i]);
        path.heights[i] =
          std::clamp (level, path.heights[i] - work, path.heights[i] + work);
      }
    }

    // The profile of one cart road over its ground: as near the ground as
    // a grade of `maximum_grade` allows (the midpoint of the tightest
    // bounds from above and below, which is the nearest such profile in
    // its worst point), eased over the vertical curves, held within the
    // cut and fill allowed, no lower than its floors, and through every
    // pinned height. Hard junction pins always win so intersecting roads
    // never meet with a vertical cliff step.
    std::vector<SurfaceElevation>
    solve_profile (std::span<const meters_t> along,
                   std::span<const SurfaceElevation> ground,
                   std::span<const SurfaceElevation> pins,
                   std::span<const SurfaceElevation> junction_pins,
                   std::span<const SurfaceElevation> floors,
                   const RoadFormation& parameters,
                   const std::vector<bool>& spanned,
                   bool loop = false) {
      const std::size_t n = ground.size ();
      const grade_t grade = parameters.maximum_grade;
      std::vector<SurfaceElevation> lower (ground.begin (), ground.end ());
      std::vector<SurfaceElevation> upper (ground.begin (), ground.end ());
      cones (along, lower, upper, grade, loop);
      std::vector<SurfaceElevation> profile (n);
      for (std::size_t i = 0; i < n; ++i)
        profile[i] = midpoint (lower[i], upper[i]);
      profile =
        ease_profile (along, profile, 0.5f * parameters.vertical_curve, loop);
      // The cut and fill allowed, as bounds that themselves keep the
      // grade: clamping into them keeps it too. Where a hump or a hollow
      // asks for more than they allow, the two cross, and the road cuts or
      // fills between them, deeper than allowed but at its grade.
      std::vector<SurfaceElevation> deepest (n);
      std::vector<SurfaceElevation> highest (n);
      for (std::size_t i = 0; i < n; ++i) {
        deepest[i] = ground[i] - parameters.maximum_cut;
        highest[i] = ground[i] + parameters.maximum_fill;
      }
      cones (along, deepest, highest, grade, loop);
      for (std::size_t i = 0; i < n; ++i)
        profile[i] = std::clamp (profile[i],
                                 std::min (deepest[i], highest[i]),
                                 std::max (deepest[i], highest[i]));

      // No lower than its floors, come up to at the road's grade.
      std::vector<SurfaceElevation> least (floors.begin (), floors.end ());
      {
        std::vector<SurfaceElevation> unbounded (n, above_all);
        cones (along, least, unbounded, grade, loop);
        for (std::size_t i = 0; i < n; ++i)
          profile[i] = std::max (profile[i], least[i]);
      }

      std::vector<SurfaceElevation> pin_lower (n, below_all);
      std::vector<SurfaceElevation> pin_upper (n, above_all);
      bool pinned = false;
      bool has_junction = false;
      for (std::size_t i = 0; i < n; ++i) {
        if (finite (junction_pins[i])) {
          pin_lower[i] = pin_upper[i] = junction_pins[i];
          pinned = true;
          has_junction = true;
        } else if (finite (pins[i])) {
          const SurfaceElevation target = std::max (pins[i], least[i]);
          pin_lower[i] = pin_upper[i] = target;
          pinned = true;
        }
      }
      if (pinned) {
        cones (along, pin_lower, pin_upper, grade, loop);
        for (std::size_t i = 0; i < n; ++i) {
          profile[i] = pin_lower[i] <= pin_upper[i]
                         ? std::clamp (profile[i], pin_lower[i], pin_upper[i])
                         : midpoint (pin_lower[i], pin_upper[i]);
          if (!finite (junction_pins[i]))
            profile[i] = std::max (profile[i], least[i]);
        }
      }
      // Cap extreme mountain earthwork: when a sustained slope steeper than
      // maximum_grade forces a towering fill (> 3.5 m) or deep chasm cut
      // (> 11.5 m) that no embankment batter can reach, relax the grade
      // locally just enough to stay inside a buildable earthwork envelope
      // while preserving water floors, bridges, and flush junctions.
      const meters_t hard_fill_limit =
        std::max (parameters.maximum_fill + 1.0f * u::m, 3.5f * u::m);
      const meters_t hard_cut_limit =
        std::max (parameters.maximum_cut + 7.5f * u::m, 11.5f * u::m);
      // A deck has clearance beneath it instead of an embankment.
      // Let a short hollow which can be spanned between its banks keep
      // the same grade too. The formation below builds those spans.
      auto span = spanned;
      const auto high_fill = [&] (std::size_t k) {
        return !finite (junction_pins[k]) &&
               profile[k] > ground[k] + 1.25f * u::m;
      };
      for (std::size_t i = 0; i < n;) {
        if (!high_fill (i)) {
          ++i;
          continue;
        }
        const auto first = i;
        while (i < n && high_fill (i))
          ++i;
        if (first > 1 && i + 1 < n &&
            along[i] - along[first - 1] <= parameters.longest_bridge)
          std::fill (span.begin () + first, span.begin () + i, true);
      }
      const auto bank = [&] (std::size_t k) {
        return span[k] ? above_all : ground[k] + hard_fill_limit;
      };
      bool exceeds_envelope = false;
      for (std::size_t i = 0; i < n; ++i) {
        if (finite (pins[i]) || finite (junction_pins[i]))
          continue;
        const SurfaceElevation floor_i =
          finite (floors[i]) ? floors[i] : below_all;
        const SurfaceElevation env_hi = std::max (bank (i), floor_i);
        const SurfaceElevation env_lo =
          std::max (ground[i] - hard_cut_limit, floor_i);
        if (profile[i] > env_hi + 0.05f * u::m ||
            profile[i] < env_lo - 0.05f * u::m) {
          exceeds_envelope = true;
          break;
        }
      }
      if (exceeds_envelope) {
        std::vector<SurfaceElevation> env_lo (n);
        std::vector<SurfaceElevation> env_hi (n);
        for (std::size_t i = 0; i < n; ++i) {
          if (finite (junction_pins[i])) {
            env_lo[i] = env_hi[i] = junction_pins[i];
          } else if (finite (pins[i])) {
            const SurfaceElevation target =
              finite (floors[i]) ? std::max (pins[i], floors[i]) : pins[i];
            env_lo[i] = env_hi[i] = target;
          } else {
            const SurfaceElevation floor_i =
              finite (floors[i]) ? floors[i] : below_all;
            env_lo[i] = std::max (ground[i] - hard_cut_limit, floor_i);
            env_hi[i] = std::max (bank (i), floor_i);
          }
        }
        // If two bounds require more climb than the road can make
        // between them, their cones cross along that whole interval.
        // Steepen only links inside such an interval. Otherwise a single
        // difficult pass can set the grade for an entire bus circuit.
        std::vector<grade_t> limits (n, grade);
        auto r_lo = env_lo;
        auto r_hi = env_hi;
        cones (along, r_lo, r_hi, grade, loop);
        constexpr std::array<float, 6> relaxed_grades { 0.14f, 0.18f, 0.22f,
                                                        0.28f, 0.36f, 0.50f };
        for (const float cand_val : relaxed_grades) {
          const grade_t cand = cand_val * moppe::grade[one];
          if (cand <= grade)
            continue;
          const auto conflict = [&] (std::size_t i) {
            return r_lo[i] > r_hi[i] + 1e-3f * u::m;
          };
          bool changed = false;
          for (std::size_t i = 1; i < n; ++i)
            if (conflict (i - 1) && conflict (i)) {
              limits[i] = cand;
              changed = true;
            }
          if (!changed)
            break;
          r_lo = env_lo;
          r_hi = env_hi;
          cones (along, r_lo, r_hi, grade, loop, limits);
        }
        {
          std::vector<SurfaceElevation> r_least (floors.begin (),
                                                 floors.end ());
          {
            std::vector<SurfaceElevation> unbounded (n, above_all);
            cones (along, r_least, unbounded, grade, loop, limits);
          }
          for (std::size_t i = 0; i < n; ++i) {
            profile[i] = std::clamp (profile[i],
                                     std::min (r_lo[i], r_hi[i]),
                                     std::max (r_lo[i], r_hi[i]));
            if (!finite (junction_pins[i]))
              profile[i] = std::max (profile[i], r_least[i]);
          }
          if (pinned) {
            std::vector<SurfaceElevation> rp_lo (n, below_all);
            std::vector<SurfaceElevation> rp_hi (n, above_all);
            for (std::size_t i = 0; i < n; ++i) {
              if (finite (junction_pins[i])) {
                rp_lo[i] = rp_hi[i] = junction_pins[i];
              } else if (finite (pins[i])) {
                const SurfaceElevation target = std::max (pins[i], r_least[i]);
                rp_lo[i] = rp_hi[i] = target;
              }
            }
            cones (along, rp_lo, rp_hi, grade, loop, limits);
            for (std::size_t i = 0; i < n; ++i) {
              profile[i] = rp_lo[i] <= rp_hi[i]
                             ? std::clamp (profile[i], rp_lo[i], rp_hi[i])
                             : midpoint (rp_lo[i], rp_hi[i]);
              if (!finite (junction_pins[i]))
                profile[i] = std::max (profile[i], r_least[i]);
            }
          }
        }
      }
      // Guarantee exact junction height even when two hard pins conflict at
      // maximum_grade: ramp smoothly at the minimum grade needed between
      // junctions rather than slicing a cliff across an intersection.
      if (has_junction) {
        bool missed = false;
        for (std::size_t i = 0; i < n; ++i)
          if (finite (junction_pins[i]) &&
              abs (profile[i] - junction_pins[i]) > 1e-3f * u::m) {
            missed = true;
            break;
          }
        if (missed) {
          std::vector<std::size_t> jidx;
          for (std::size_t i = 0; i < n; ++i)
            if (finite (junction_pins[i]))
              jidx.push_back (i);
          grade_t jgrade = grade;
          const meters_t total =
            n >= 2 ? along.back () - along.front () : 0.0f * u::m;
          for (std::size_t a = 0; a < jidx.size (); ++a)
            for (std::size_t b = a + 1; b < jidx.size (); ++b) {
              meters_t run = along[jidx[b]] - along[jidx[a]];
              if (loop && total > 0.0f * u::m)
                run = std::min (run, total - run);
              if (run > 1e-3f * u::m) {
                const meters_t drop = quantity_cast<isq::length> (
                  abs (junction_pins[jidx[b]] - junction_pins[jidx[a]]));
                const grade_t needed =
                  quantity_cast<moppe::grade> (drop / run) +
                  1e-3f * moppe::grade[one];
                jgrade = std::max (jgrade, needed);
              }
            }
          std::vector<SurfaceElevation> j_lower (n, below_all);
          std::vector<SurfaceElevation> j_upper (n, above_all);
          for (const std::size_t idx : jidx)
            j_lower[idx] = j_upper[idx] = junction_pins[idx];
          cones (along, j_lower, j_upper, jgrade, loop);
          for (std::size_t i = 0; i < n; ++i)
            profile[i] = j_lower[i] <= j_upper[i]
                           ? std::clamp (profile[i], j_lower[i], j_upper[i])
                           : midpoint (j_lower[i], j_upper[i]);
        }
      }
      if (loop && n >= 2)
        profile[n - 1] = profile[0];
      return profile;
    }

    // Where along a segment, from 0 at its start to 1 at its end, lies
    // its point nearest a point, given the segment's start from it.
    blend_weight_t nearest_along (plan_displacement_t start,
                                  plan_displacement_t step) {
      const square_meters_t length2 = dot (step, step);
      return (length2 > 0.0f * u::m * u::m
                ? std::clamp (
                    (-dot (start, step) / length2).numerical_value_in (one),
                    0.0f,
                    1.0f)
                : 0.0f) *
             blend_weight[one];
    }

    // Drainage follows links between cells. A fixed stencil at the
    // stations missed streams between widely spaced stations and, on
    // coarse maps, put bridges over rivers 40 m down the hillside.
    // Intersect each channel with the actual width of the road. Charge
    // the closest station so the abutment search works in metres.
    std::vector<square_meters_t>
    crossed_streams (const BilinearGround& ground,
                     const DrainageGraph& drainage,
                     std::span<const plan_position_t> points,
                     meters_t tread,
                     square_meters_t threshold) {
      std::vector<square_meters_t> drains (points.size (),
                                           square_meters_t::zero ());
      // A receiver can lie one cell beyond its source, including across
      // the world seam. Look in the road's own unwrapped chart.
      const int pad_x =
        1 +
        static_cast<int> (std::ceil (scalar_value (ground.steps_x (tread))));
      const int pad_z =
        1 +
        static_cast<int> (std::ceil (scalar_value (ground.steps_z (tread))));
      const auto period = plan_extent (ground.width * ground.spacing_x,
                                       ground.height * ground.spacing_z);
      for (std::size_t i = 1; i < points.size (); ++i) {
        const auto start = points[i - 1];
        const auto step = points[i] - start;
        const auto [x0, z0] = ground.nearest (start);
        const auto [x1, z1] = ground.nearest (points[i]);
        const auto side = [&] (plan_displacement_t p) {
          return x_of (step) * z_of (p) - z_of (step) * x_of (p);
        };
        for (int z = std::min (z0, z1) - pad_z; z <= std::max (z0, z1) + pad_z;
             ++z)
          for (int x = std::min (x0, x1) - pad_x;
               x <= std::max (x0, x1) + pad_x;
               ++x) {
            const auto cell = ground.cell (x, z);
            const auto area = drainage.contributing_area_at (cell);
            if (area < threshold)
              continue;

            const auto source =
              plan_position (x * ground.spacing_x, z * ground.spacing_z);
            auto offset = source - start;
            if (cell < drainage.receiver.size ()) {
              const auto next = drainage.receiver[cell];
              if (next != no_cell && next != cell) {
                const auto downstream = plan_position (
                  static_cast<int> (next % ground.width) * ground.spacing_x,
                  static_cast<int> (next / ground.width) * ground.spacing_z);
                const auto link = torus_offset (source, downstream, period);
                // Zero signed distance on the road line, clamped to
                // the stream segment for channels grazing the verge.
                const auto delta = side (link);
                if (delta != square_meters_t::zero ()) {
                  const auto t = std::clamp (
                    (-side (offset) / delta).numerical_value_in (one),
                    0.0f,
                    1.0f);
                  offset += link * t;
                }
              }
            }
            const auto at =
              nearest_along (-offset, step).numerical_value_in (one);
            const auto gap = offset - step * at;
            if (dot (gap, gap) <= tread * tread) {
              auto& peak = drains[at < 0.5f ? i - 1 : i];
              peak = std::max (peak, area);
            }
          }
      }
      return drains;
    }

    // Index unwrapped segments in every wrapped bucket within search_pad.
    struct RoadIndex {
      struct SegmentRef {
        std::uint32_t road = 0;
        std::uint32_t seg = 0;
      };

      plan_extent_t period {};
      meters_t step_x = 1.0f * u::m;
      meters_t step_z = 1.0f * u::m;
      meters_t pad = 16.0f * u::m;
      int buckets_x = 1;
      int buckets_z = 1;
      std::vector<std::vector<SegmentRef>> buckets;

      RoadIndex (plan_extent_t domain_period, meters_t search_pad)
          : period (domain_period), pad (search_pad) {
        const meters_t cell_target = std::max (32.0f * u::m, 2.0f * search_pad);
        const meters_t px = x_of (period);
        const meters_t pz = z_of (period);
        buckets_x = std::clamp (static_cast<int> (std::ceil (
                                  (px / cell_target).numerical_value_in (one))),
                                1,
                                256);
        buckets_z = std::clamp (static_cast<int> (std::ceil (
                                  (pz / cell_target).numerical_value_in (one))),
                                1,
                                256);
        step_x = px / static_cast<float> (buckets_x);
        step_z = pz / static_cast<float> (buckets_z);
        buckets.resize (static_cast<std::size_t> (buckets_x) *
                        static_cast<std::size_t> (buckets_z));
      }

      void add_road (std::uint32_t road_id, const Road& road) {
        for (std::size_t i = 1; i < road.points.size (); ++i) {
          const plan_position_t a = road.points[i - 1];
          const plan_position_t b = road.points[i];
          const int x0 = static_cast<int> (
            std::floor (((std::min (x_of (a), x_of (b)) - pad) / step_x)
                          .numerical_value_in (one)));
          const int x1 =
            std::min (x0 + buckets_x - 1,
                      static_cast<int> (std::floor (
                        ((std::max (x_of (a), x_of (b)) + pad) / step_x)
                          .numerical_value_in (one))));
          const int z0 = static_cast<int> (
            std::floor (((std::min (z_of (a), z_of (b)) - pad) / step_z)
                          .numerical_value_in (one)));
          const int z1 =
            std::min (z0 + buckets_z - 1,
                      static_cast<int> (std::floor (
                        ((std::max (z_of (a), z_of (b)) + pad) / step_z)
                          .numerical_value_in (one))));
          const SegmentRef ref { road_id, static_cast<std::uint32_t> (i) };
          for (int bz = z0; bz <= z1; ++bz) {
            const std::size_t row =
              static_cast<std::size_t> (wrap_index (bz, buckets_z)) *
              static_cast<std::size_t> (buckets_x);
            for (int bx = x0; bx <= x1; ++bx) {
              const std::size_t col =
                static_cast<std::size_t> (wrap_index (bx, buckets_x));
              buckets[row + col].push_back (ref);
            }
          }
        }
      }

      const std::vector<SegmentRef>& nearby (plan_position_t at) const {
        const int bx =
          wrap_index (static_cast<int> (std::floor (
                        (x_of (at) / step_x).numerical_value_in (one))),
                      buckets_x);
        const int bz =
          wrap_index (static_cast<int> (std::floor (
                        (z_of (at) / step_z).numerical_value_in (one))),
                      buckets_z);
        return buckets[static_cast<std::size_t> (bz) * buckets_x + bx];
      }

      bool near_other (const RoadNetwork& network,
                       std::size_t self,
                       plan_position_t at,
                       meters_t reach) const {
        for (const auto& [road, i] : nearby (at)) {
          if (road == self)
            continue;
          const auto& points = network.roads[road].points;
          const auto start = minimum_image (points[i - 1] - at, period);
          const auto step = points[i] - points[i - 1];
          const auto t = nearest_along (start, step);
          if (hypot (start + step * t.numerical_value_in (one)) < reach)
            return true;
        }
        return false;
      }

      SurfaceElevation nearest_height (const RoadNetwork& network,
                                       plan_position_t at,
                                       meters_t reach) const {
        meters_t best = far;
        SurfaceElevation height = above_all;
        for (const SegmentRef& ref : nearby (at)) {
          const Road& road = network.roads[ref.road];
          const plan_displacement_t start =
            minimum_image (road.points[ref.seg - 1] - at, period);
          const plan_displacement_t step =
            road.points[ref.seg] - road.points[ref.seg - 1];
          const blend_weight_t t = nearest_along (start, step);
          const meters_t distance =
            hypot (start + step * t.numerical_value_in (one));
          if (distance < best) {
            best = distance;
            height = lerp (road.heights[ref.seg - 1], road.heights[ref.seg], t);
          }
        }
        return best <= reach ? height : above_all;
      }
    };

    // How near a road's line passes a point.
    meters_t
    offset_from (const Road& road, plan_position_t at, plan_extent_t period) {
      meters_t best = far;
      for (std::size_t i = 1; i < road.points.size (); ++i) {
        const plan_displacement_t start =
          minimum_image (road.points[i - 1] - at, period);
        const plan_displacement_t step = road.points[i] - road.points[i - 1];
        const blend_weight_t t = nearest_along (start, step);
        best =
          std::min (best, hypot (start + step * t.numerical_value_in (one)));
      }
      return best;
    }

    // What the nearest road makes of one cell.
    struct FormationClaim {
      std::size_t cell = 0;
      meters_t distance = far;
      SurfaceElevation height {};
      bool built = false;
      // Under a bridge's span, which leaves the ground as it is.
      bool bridge = false;
      // Under a tunnel's bore, which leaves the mountain overburden untouched.
      bool tunnel = false;
      // How far along the road from its nearest culvert's line.
      meters_t culvert = far;
    };
  }

  RoadNetwork consolidate_trails (RoadNetwork network, plan_extent_t period) {
    MOPPE_PROFILE_ZONE ("consolidate_trails");
    // The survey lays the busier trunks first. Index only stations a
    // later leg could start or end at. Close parallel trails are fine
    // unless BOTH their junctions are on the same earlier tread.
    const auto key = [period] (plan_position_t p) {
      p = wrap (p, period);
      return std::pair { x_of (p), z_of (p) };
    };
    struct Station {
      std::size_t road, point;
    };
    std::map<std::pair<meters_t, meters_t>, std::vector<Station>> junctions;
    for (const auto& road : network.roads)
      if (road.points.size () > 1) {
        junctions.try_emplace (key (road.points.front ()));
        junctions.try_emplace (key (road.points.back ()));
      }

    // Compare both polylines at the union of their knots in normalized
    // arc length. Looking only at the shorter list misses switchbacks.
    struct Leg {
      std::vector<plan_position_t> line;
      std::vector<meters_t> along;
      Leg (const Road& r, std::size_t a, std::size_t b) {
        line.push_back (r.points[a]);
        along.push_back ({});
        while (a != b) {
          a = a < b ? a + 1 : a - 1;
          const auto step = hypot (r.points[a] - line.back ());
          if (step > meters_t {}) {
            along.push_back (along.back () + step);
            line.push_back (r.points[a]);
          }
        }
      }

      bool follows (const Leg& other, plan_extent_t period) const {
        if (along.back () > 1.25f * other.along.back ())
          return false;
        // Allow the 9 m approach used to square a trail at a junction,
        // but scale the tolerance down for short legs.
        const auto limit = std::min (9.f * u::m, along.back () * .15f);
        std::size_t j = 1;
        for (std::size_t i = 1; i < line.size (); ++i) {
          const auto d =
            other.along.back () * static_cast<float> (along[i] / along.back ());
          while (j + 1 < other.line.size () && other.along[j] < d)
            ++j;
          const auto t = static_cast<float> (
            (d - other.along[j - 1]) / (other.along[j] - other.along[j - 1]));
          const auto p =
            other.line[j - 1] + (other.line[j] - other.line[j - 1]) * t;
          if (hypot (torus_offset (p, line[i], period)) > limit)
            return false;
        }
        return true;
      }
    };

    const auto bench = [] (const Road& r) {
      return r.kind == Road::Kind::Footpath && !r.loop && r.bridges.empty () &&
             r.culverts.empty () && r.points.size () > 1 &&
             r.points.size () == r.outslope.size ();
    };
    std::vector<Road> kept;
    kept.reserve (network.roads.size ());
    const auto shared = [&] (const Road& r) {
      const auto& p = r.points;
      for (const auto [i, a] : junctions.at (key (p.front ()))) {
        if (kept[i].tier != r.tier)
          continue;
        for (const auto [j, b] : junctions.at (key (p.back ()))) {
          if (i != j || a == b)
            continue;
          // Do not strand a side trail attached to a distinct interior
          // station, even if the two lines are very close.
          const auto spur = [&] (plan_position_t at) {
            const auto it = junctions.find (key (at));
            return it != junctions.end () &&
                   std::ranges::none_of (
                     it->second, [i] (Station s) { return s.road == i; });
          };
          if (std::any_of (p.begin () + 1, p.end () - 1, spur))
            continue;
          const Leg earlier (kept[i], a, b), later (r, 0, p.size () - 1);
          if (earlier.line.size () > 1 && later.line.size () > 1 &&
              later.follows (earlier, period) &&
              earlier.follows (later, period))
            return true;
        }
      }
      return false;
    };
    for (auto& road : network.roads) {
      if (bench (road)) {
        if (shared (road))
          continue;
        for (std::size_t j = 0; j < road.points.size (); ++j)
          if (auto it = junctions.find (key (road.points[j]));
              it != junctions.end ())
            it->second.push_back ({ kept.size (), j });
      }
      kept.push_back (std::move (road));
    }
    network.roads = std::move (kept);
    return network;
  }

  RoadFormationResult form_roads (const TerrainDomain& domain,
                                  std::span<const SurfaceElevation> elevations,
                                  RoadNetwork& network,
                                  const FloodField& flood,
                                  const DrainageGraph& drainage,
                                  const RoadFormation& parameters) {
    MOPPE_PROFILE_ZONE ("form_roads");
    const BilinearGround ground { domain, elevations };
    const plan_extent_t period = plan_extent (ground.width * ground.spacing_x,
                                              ground.height * ground.spacing_z);
    // The water standing in a cell, as a depth.
    const auto standing = [&] (std::size_t cell) -> meters_t {
      return flood.water_depths ()[cell];
    };
    const auto crosses_water = [&] (std::size_t cell) {
      return standing (cell) > 1e-3f * u::m ||
             drainage.contributing_area_at (cell) >= parameters.culvert_area;
    };

    RoadFormationResult result;
    // A cart road ends on dry ground. One planned to a lake's outlet ends
    // on the stream that leaves it, where it would stand as a stub of
    // embankment out in the water: it is cut back to the bank, unless
    // another way meets it there.
    for (std::size_t r = 0; r < network.roads.size (); ++r) {
      Road& road = network.roads[r];
      if (road.kind != Road::Kind::Road || road.loop)
        continue;
      for (const bool back : { false, true }) {
        constexpr std::size_t shortest = 8, most = 15;
        for (std::size_t cut = 0; cut < most && road.points.size () > shortest;
             ++cut) {
          const plan_position_t end =
            back ? road.points.back () : road.points.front ();
          if (!crosses_water (ground.nearest_cell (end)))
            break;
          if (cut == 0) {
            bool met = false;
            for (std::size_t q = 0; q < network.roads.size () && !met; ++q)
              met = q != r &&
                    offset_from (network.roads[q], end, period) < 6.0f * u::m;
            if (met)
              break;
          }
          if (back)
            road.points.pop_back ();
          else
            road.points.erase (road.points.begin ());
        }
      }
    }
    // The ends that will be turning places, whose last few metres are
    // made level.
    // Civil-engineering tunnel planning: major roads (highways and country
    // roads) may bore straight through steep granite mountain spurs or coastal
    // headlands when a true mountain mass rises well above both portals and the
    // saved detour plus eliminated wasted climb outweigh rock-boring cost.
    {
      constexpr meters_t min_bore = 70.0f * u::m;
      constexpr meters_t max_bore = 950.0f * u::m;
      constexpr meters_t max_surface_detour = 3400.0f * u::m;
      constexpr meters_t portal_mobilization = 220.0f * u::m;
      constexpr scale_factor_t bore_multiplier = 1.25f * scale_factor[one];
      constexpr scale_factor_t climb_factor = 10.0f * scale_factor[one];
      constexpr scale_factor_t ridge_factor = 14.0f * scale_factor[one];
      constexpr meters_t min_peak_cover = 16.0f * u::m;
      constexpr meters_t min_peak_above_portals = 14.0f * u::m;
      constexpr meters_t min_mid_cover = 8.5f * u::m;
      constexpr meters_t bore_station_step = 14.0f * u::m;
      constexpr meters_t min_tunnel_spacing = 750.0f * u::m;
      constexpr meters_t junction_margin = 36.0f * u::m;
      constexpr grade_t max_bore_grade = 0.068f * grade[one];

      struct Candidate {
        std::size_t road = 0;
        std::size_t a = 0;
        std::size_t b = 0;
        meters_t length {};
        meters_t peak_cover {};
        meters_t score {};
      };

      const auto water_near = [&] (plan_position_t at, meters_t radius) {
        const int rx =
          static_cast<int> (std::ceil (scalar_value (ground.steps_x (radius))));
        const int rz =
          static_cast<int> (std::ceil (scalar_value (ground.steps_z (radius))));
        const int cx = static_cast<int> (
          std::floor (scalar_value (ground.steps_x (x_of (at)))));
        const int cz = static_cast<int> (
          std::floor (scalar_value (ground.steps_z (z_of (at)))));
        for (int dz = -rz; dz <= rz; dz += std::max (1, rz / 3))
          for (int dx = -rx; dx <= rx; dx += std::max (1, rx / 3)) {
            const std::size_t cell =
              static_cast<std::size_t> (wrap_index (cz + dz, ground.height)) *
                ground.width +
              static_cast<std::size_t> (wrap_index (cx + dx, ground.width));
            if (standing (cell) > 0.25f * u::m ||
                drainage.contributing_area_at (cell) >= parameters.bridge_area)
              return true;
          }
        return false;
      };

      std::vector<Candidate> candidates;
      meters_t major_road_length = 0.0f * u::m;
      // End trimming is finished. All lines, including footpaths, stay
      // fixed until we apply the accepted bores after the candidate scan.
      RoadIndex junctions (period, junction_margin + 2.0f * u::m);
      for (std::size_t r = 0; r < network.roads.size (); ++r)
        junctions.add_road (static_cast<std::uint32_t> (r), network.roads[r]);
      for (std::size_t r = 0; r < network.roads.size (); ++r) {
        Road& road = network.roads[r];
        road.tunnels.clear ();
        if (road.kind != Road::Kind::Road || road.points.size () < 12)
          continue;
        const bool major = road.loop || road.tier == WayTier::Highway ||
                           road.tier == WayTier::CountryRoad;
        if (!major)
          continue;
        const std::size_t n = road.points.size ();
        std::vector<meters_t> along (n, 0.0f * u::m);
        std::vector<SurfaceElevation> nat (n);
        std::vector<bool> blocked (n, false);
        for (std::size_t i = 0; i < n; ++i) {
          if (i > 0)
            along[i] =
              along[i - 1] + hypot (road.points[i] - road.points[i - 1]);
          nat[i] = ground.at (road.points[i]);
          if (crosses_water (ground.nearest_cell (road.points[i])))
            blocked[i] = true;
        }
        major_road_length += along.back ();
        // Protect endpoints and any station near another road junction so a
        // tunnel never swallows an intersection or a turning pad.
        for (std::size_t i = 0; i < n; ++i) {
          if (!road.loop && (along[i] < 50.0f * u::m ||
                             along.back () - along[i] < 50.0f * u::m)) {
            blocked[i] = true;
            continue;
          }
          if (road.loop && (along[i] < 30.0f * u::m ||
                            along.back () - along[i] < 30.0f * u::m)) {
            blocked[i] = true;
            continue;
          }
          if (!blocked[i] && junctions.near_other (
                               network, r, road.points[i], junction_margin))
            blocked[i] = true;
        }
        // Scan chords on a coarse stride (every 2 stations) to keep O(N) fast.
        for (std::size_t a = 3; a + 6 < n; a += 2) {
          if (blocked[a])
            continue;
          const plan_position_t pa = road.points[a];
          const SurfaceElevation ha = nat[a];
          meters_t climb = 0.0f * u::m;
          SurfaceElevation max_surf = ha;
          for (std::size_t b = a + 3; b + 3 < n; ++b) {
            climb += quantity_cast<isq::length> (abs (nat[b] - nat[b - 1]));
            max_surf = std::max (max_surf, nat[b]);
            if (blocked[b])
              break;
            const meters_t surf_len = along[b] - along[a];
            if (surf_len > max_surface_detour)
              break;
            if ((b - a) % 2 != 0 && b + 4 < n)
              continue;
            const plan_position_t pb = road.points[b];
            const meters_t bore_len = hypot (pb - pa);
            if (bore_len < min_bore || bore_len > max_bore)
              continue;
            const SurfaceElevation hb = nat[b];
            const meters_t end_diff =
              quantity_cast<isq::length> (abs (hb - ha));
            const grade_t bore_grade =
              (end_diff / bore_len).numerical_value_in (one) * grade[one];
            if (bore_grade > max_bore_grade)
              continue;
            // Honest civil-engineering bound: only count *wasted* climb
            // eliminated (subtracting the net portal-to-portal elevation
            // change) and real detour saved, before probing overburden.
            const meters_t climb_saved =
              std::max (0.0f * u::m, climb - end_diff);
            const meters_t detour_saved =
              std::max (0.0f * u::m, surf_len - bore_len);
            const meters_t route_ridge =
              std::max (0.0f * u::m,
                        meters_t (quantity_cast<isq::length> (
                          max_surf - std::max (ha, hb))));
            const meters_t bore_cost =
              portal_mobilization +
              bore_multiplier.numerical_value_in (one) * bore_len;
            // Quick lower-bound filter: even if the straight chord cuts under a
            // taller mountain peak than the detouring road climbed, require at
            // least some meaningful climb or detour saving on the surface.
            if (detour_saved +
                  climb_factor.numerical_value_in (one) * climb_saved +
                  ridge_factor.numerical_value_in (one) *
                    std::max (route_ridge, 40.0f * u::m) <=
                bore_cost)
              continue;
            // Sample natural mountain overburden and water along the chord.
            const int probes = std::max (
              10,
              static_cast<int> (std::ceil (meters_value (bore_len) / 8.0f)));
            meters_t peak_cover = 0.0f * u::m;
            SurfaceElevation peak_chord_surf = std::max (ha, hb);
            meters_t mid_min = 1e6f * u::m;
            bool ok = true;
            for (int p = 1; p < probes; ++p) {
              const blend_weight_t u_w =
                (static_cast<float> (p) / static_cast<float> (probes)) *
                blend_weight[one];
              const plan_position_t pt =
                pa + plan_displacement (plan_value (pb - pa) *
                                        u_w.numerical_value_in (one));
              const SurfaceElevation bore_h = lerp (ha, hb, u_w);
              const SurfaceElevation surf_h = ground.at (pt);
              const std::size_t cell = ground.nearest_cell (pt);
              const meters_t cover =
                quantity_cast<isq::length> (surf_h - bore_h);
              if (standing (cell) > 0.1f * u::m && cover < 8.0f * u::m) {
                ok = false;
                break;
              }
              if (drainage.contributing_area_at (cell) >=
                    parameters.bridge_area &&
                  cover < 9.0f * u::m) {
                ok = false;
                break;
              }
              if (cover < -0.5f * u::m) {
                ok = false;
                break;
              }
              peak_cover = std::max (peak_cover, cover);
              peak_chord_surf = std::max (peak_chord_surf, surf_h);
              if (u_w >= 0.22f * blend_weight[one] &&
                  u_w <= 0.78f * blend_weight[one])
                mid_min = std::min (mid_min, cover);
            }
            const meters_t peak_above_portals =
              std::max (0.0f * u::m,
                        meters_t (quantity_cast<isq::length> (
                          peak_chord_surf - std::max (ha, hb))));
            if (!ok || peak_cover < min_peak_cover ||
                peak_above_portals < min_peak_above_portals ||
                mid_min < min_mid_cover)
              continue;
            const meters_t surf_cost =
              detour_saved +
              climb_factor.numerical_value_in (one) * climb_saved +
              ridge_factor.numerical_value_in (one) *
                std::max (route_ridge, peak_above_portals);
            if (surf_cost <= bore_cost)
              continue;
            // Anti-sky-portal check: right behind BOTH concrete headwalls,
            // solid mountainside must rise above the portal cornice on the
            // centreline AND on both lateral flanks so a tunnel never sticks
            // up out of a flat hilltop or open cliff edge.
            const plan_displacement_t chord_vec = pb - pa;
            const plan_displacement_t flank_vec = plan_displacement (
              -z_of (chord_vec) *
                (10.0f * u::m / bore_len).numerical_value_in (one),
              x_of (chord_vec) *
                (10.0f * u::m / bore_len).numerical_value_in (one));
            const auto portal_embedded = [&] (bool end_b,
                                              meters_t& face_out) -> bool {
              const meters_t d1 = std::min (18.0f * u::m, 0.22f * bore_len);
              const meters_t d2 = std::min (34.0f * u::m, 0.36f * bore_len);
              const auto check_at = [&] (meters_t dist,
                                         meters_t min_center,
                                         meters_t min_flank) -> meters_t {
                const blend_weight_t w =
                  (end_b ? (1.0f - (dist / bore_len).numerical_value_in (one))
                         : (dist / bore_len).numerical_value_in (one)) *
                  blend_weight[one];
                const plan_position_t pt =
                  pa + plan_displacement (plan_value (chord_vec) *
                                          w.numerical_value_in (one));
                const SurfaceElevation bh = lerp (ha, hb, w);
                const meters_t c =
                  quantity_cast<isq::length> (ground.at (pt) - bh);
                const meters_t cl =
                  quantity_cast<isq::length> (ground.at (pt + flank_vec) - bh);
                const meters_t cr =
                  quantity_cast<isq::length> (ground.at (pt - flank_vec) - bh);
                if (c < min_center || std::min (cl, cr) < min_flank)
                  return -1.0f * u::m;
                return c;
              };
              const meters_t c1 = check_at (d1, 4.0f * u::m, 2.8f * u::m);
              if (c1 < 0.0f * u::m)
                return false;
              const meters_t c2 = check_at (d2, 6.8f * u::m, 4.8f * u::m);
              if (c2 < 0.0f * u::m)
                return false;
              face_out = c2;
              return true;
            };
            meters_t face_a = 0.0f * u::m;
            meters_t face_b = 0.0f * u::m;
            if (!portal_embedded (false, face_a) ||
                !portal_embedded (true, face_b))
              continue;
            // Ensure portals do not duplicate another road close to the bore.
            const plan_position_t mid_pt =
              pa + plan_displacement (plan_value (pb - pa) * 0.5f);
            if (junctions.near_other (network, r, mid_pt, 18.0f * u::m))
              continue;
            // Alexandrian drama score: genuine civil-engineering savings +
            // towering mountain overburden above both portals + steep rock
            // portal faces + coastal/lake reveal at a portal.
            meters_t score =
              (surf_cost - bore_cost) +
              10.0f * std::min (peak_above_portals, 55.0f * u::m) +
              6.0f * std::min (std::min (face_a, face_b), 20.0f * u::m);
            if (road.tier == WayTier::Highway || road.loop)
              score += 120.0f * u::m;
            if (water_near (pa, 130.0f * u::m) ||
                water_near (pb, 130.0f * u::m))
              score += 160.0f * u::m;
            candidates.push_back ({ r, a, b, bore_len, peak_cover, score });
          }
        }
      }
      // Pick the most dramatic, economically justified non-overlapping bores.
      std::ranges::sort (candidates,
                         [] (const Candidate& x, const Candidate& y) {
                           if (x.score != y.score)
                             return x.score > y.score;
                           if (x.road != y.road)
                             return x.road < y.road;
                           return x.a < y.a;
                         });
      const std::size_t budget = std::clamp<std::size_t> (
        static_cast<std::size_t> (
          std::ceil (meters_value (major_road_length) / 14000.0f)),
        2,
        10);
      std::vector<Candidate> chosen;
      for (const Candidate& c : candidates) {
        if (chosen.size () >= budget)
          break;
        const plan_position_t ca = network.roads[c.road].points[c.a];
        const plan_position_t cb = network.roads[c.road].points[c.b];
        const plan_position_t mid =
          ca + plan_displacement (plan_value (cb - ca) * 0.5f);
        bool clash = false;
        for (const Candidate& kept : chosen) {
          if (kept.road == c.road && !(c.b + 6 < kept.a || kept.b + 6 < c.a)) {
            clash = true;
            break;
          }
          const plan_position_t ka = network.roads[kept.road].points[kept.a];
          const plan_position_t kb = network.roads[kept.road].points[kept.b];
          const plan_position_t kmid =
            ka + plan_displacement (plan_value (kb - ka) * 0.5f);
          if (hypot (torus_offset (mid, kmid, period)) < min_tunnel_spacing) {
            clash = true;
            break;
          }
        }
        if (!clash)
          chosen.push_back (c);
      }
      // Rewrite each affected road in descending index order so earlier
      // indices stay valid while resampling the straight bore chord.
      std::vector<std::vector<Candidate>> by_road (network.roads.size ());
      for (const Candidate& c : chosen)
        by_road[c.road].push_back (c);
      for (std::size_t r = 0; r < network.roads.size (); ++r) {
        auto& list = by_road[r];
        if (list.empty ())
          continue;
        std::ranges::sort (list, {}, &Candidate::a);
        Road& road = network.roads[r];
        std::vector<plan_position_t> rebuilt;
        rebuilt.reserve (road.points.size ());
        std::size_t cursor = 0;
        for (const Candidate& c : list) {
          while (cursor <= c.a)
            rebuilt.push_back (road.points[cursor++]);
          const std::uint32_t first =
            static_cast<std::uint32_t> (rebuilt.size () - 1);
          const plan_position_t pa = road.points[c.a];
          const plan_position_t pb = road.points[c.b];
          const std::size_t steps = std::max<std::size_t> (
            4,
            static_cast<std::size_t> (std::ceil (
              (c.length / bore_station_step).numerical_value_in (one))));
          for (std::size_t s = 1; s < steps; ++s) {
            const blend_weight_t u_w =
              (static_cast<float> (s) / static_cast<float> (steps)) *
              blend_weight[one];
            rebuilt.push_back (
              pa + plan_displacement (plan_value (pb - pa) *
                                      u_w.numerical_value_in (one)));
          }
          rebuilt.push_back (pb);
          const std::uint32_t last =
            static_cast<std::uint32_t> (rebuilt.size () - 1);
          road.tunnels.push_back ({ first, last });
          cursor = c.b + 1;
        }
        while (cursor < road.points.size ())
          rebuilt.push_back (road.points[cursor++]);
        road.points = std::move (rebuilt);
      }
    }

    // The ends that will be turning places, whose last few metres are
    // made level.
    std::vector<std::array<bool, 2>> turns (network.roads.size (),
                                            { false, false });
    for (const RoadTurning& turning : road_turnings (network, period))
      turns[turning.road][turning.back ? 1 : 0] = true;
    const meters_t tread = parameters.half_width + parameters.shoulder;
    // Precompute the disk of cell offsets around a road point for the
    // water-freeboard check so hypot is not repeated for every station.
    struct FloorOffset {
      int dx = 0;
      int dz = 0;
      bool within_standing = false;
      bool within_tread = false;
    };
    std::vector<FloorOffset> floor_offsets;
    {
      const meters_t reach = tread + 10.0f * u::m;
      const meters_t standing_reach = tread + 6.0f * u::m;
      const meters_t tread_reach = tread + 1.0f * u::m;
      const int rx =
        static_cast<int> (std::ceil (scalar_value (ground.steps_x (reach))));
      const int rz =
        static_cast<int> (std::ceil (scalar_value (ground.steps_z (reach))));
      for (int dz = -rz; dz <= rz; ++dz)
        for (int dx = -rx; dx <= rx; ++dx) {
          const meters_t dist = hypot (
            plan_displacement (dx * ground.spacing_x, dz * ground.spacing_z));
          if (dist <= reach)
            floor_offsets.push_back (
              { dx, dz, dist <= standing_reach, dist <= tread_reach });
        }
    }
    const std::size_t count = domain.size ();
    // Sparse claim map: 0 = unclaimed, index + 1 into compact `claims`.
    std::vector<std::uint32_t> claim_index (count, 0);
    std::vector<FormationClaim> claims;
    // Extra standing-water levels discovered if a road cut or embankment
    // dams a hollow after the first pass; empty on the first pass.
    std::vector<SurfaceElevation> extra_water;
    const auto build_once = [&] () {
      result = {};
      for (const FormationClaim& c : claims)
        claim_index[c.cell] = 0;
      claims.clear ();
      std::vector<std::vector<meters_t>> road_along (network.roads.size ());
      // Only pin treads which touch. On a coarse heightfield a terrain
      // sample can be twenty metres across, several lanes away.
      const meters_t cross_junction_reach = 2.0f * tread;
      const meters_t end_junction_reach =
        std::max (cross_junction_reach, 6.0f * u::m);
      RoadIndex earlier_roads (period, end_junction_reach + 2.0f * u::m);
      // The profiles, in order.
      for (std::size_t r = 0; r < network.roads.size (); ++r) {
        Road& road = network.roads[r];
        const std::size_t n = road.points.size ();
        std::vector<meters_t>& along = road_along[r];
        along.assign (n, 0.0f * u::m);
        std::vector<SurfaceElevation> natural (n);
        for (std::size_t i = 0; i < n; ++i) {
          if (i > 0)
            along[i] =
              along[i - 1] + hypot (road.points[i] - road.points[i - 1]);
          natural[i] = ground.at (road.points[i]);
        }
        if (road.kind == Road::Kind::Footpath || n < 2) {
          road.heights = std::move (natural);
          continue;
        }
        // A bridge or a pipe sets minimum clearance. Treating its top as
        // an exact height made the road dive into every narrow ravine.
        std::vector<SurfaceElevation> floors (n, below_all);

        const auto drains = crossed_streams (
          ground,
          drainage,
          road.points,
          tread,
          std::min (parameters.culvert_area, parameters.bridge_area));
        road.bridges.clear ();
        std::vector<bool> in_tunnel (n, false);
        for (const RoadTunnel& tunnel : road.tunnels)
          for (std::size_t k = tunnel.first; k <= tunnel.last && k < n; ++k)
            in_tunnel[k] = true;
        for (std::size_t i = 0; i < n;) {
          if (in_tunnel[i] || drains[i] < parameters.bridge_area) {
            ++i;
            continue;
          }
          std::size_t j = i;
          while (j + 1 < n && drains[j + 1] >= parameters.bridge_area)
            ++j;
          square_meters_t area = 0.0f * u::m * u::m;
          SurfaceElevation bed = above_all;
          for (std::size_t k = i; k <= j; ++k) {
            area = std::max (area, drains[k]);
            bed = std::min (bed, natural[k]);
          }
          // A road that keeps beside a river for longer than it takes to
          // cross it (even obliquely across a wide glacial trunk) runs along
          // its bank, not over it.
          if (along[j] - along[i] >
              1.5f * river_width (area) + 24.0f * u::m +
                4.0f * std::max (ground.spacing_x, ground.spacing_z)) {
            i = j + 1;
            continue;
          }
          // Clear of the spate (with boat headroom over navigable rivers), its
          // banks a little beyond its bed's width and wherever the ground still
          // lies below the deck.
          const auto bridge_clearance = [&] (square_meters_t catchment) {
            const proportion_t navigable =
              band (parameters.navigable_area,
                    3.0f * parameters.navigable_area,
                    catchment);
            return moppe::lerp (
              parameters.clearance, parameters.navigable_clearance, navigable);
          };
          const SurfaceElevation deck =
            bed + river_depth (area) + bridge_clearance (area);
          const meters_t bank = 0.5f * river_width (area) + 2.0f * u::m;
          // Over a floodplain lower than the deck, too wide for one span,
          // the bridge keeps to the river and its banks, and the road comes
          // to it on embankments.
          const auto abutments = [&] (bool low_ground) {
            const auto reaches = [&] (std::size_t k, std::size_t from) {
              return abs (along[k] - along[from]) < bank ||
                     (low_ground && natural[k] < deck - 0.3f * u::m);
            };
            std::size_t a = i;
            while (a > 0 &&
                   along[i] - along[a - 1] <= parameters.bridge_reach &&
                   reaches (a, i))
              --a;
            std::size_t b = j;
            while (b + 1 < n &&
                   along[b + 1] - along[j] <= parameters.bridge_reach &&
                   reaches (b, j))
              ++b;
            return std::pair (a, b);
          };
          auto [a, b] = abutments (true);
          const bool chained =
            !road.bridges.empty () && a <= road.bridges.back ().last;
          if (along[b] - along[a] > parameters.longest_bridge ||
              (chained && along[b] - along[road.bridges.back ().first] >
                            parameters.longest_bridge))
            std::tie (a, b) = abutments (false);
          if (a == 0 || b + 1 == n) {
            // A river at the road's very end is the place it leads to, not
            // a crossing.
            i = b + 1;
            continue;
          }
          // Two crossings close together (a meander's) share one span, if
          // one span can reach over both.
          if (!road.bridges.empty () && a <= road.bridges.back ().last &&
              along[b] - along[road.bridges.back ().first] <=
                parameters.longest_bridge)
            road.bridges.back ().last = static_cast<std::uint32_t> (b);
          else if (!road.bridges.empty () && a <= road.bridges.back ().last)
            road.bridges.push_back (
              { road.bridges.back ().last, static_cast<std::uint32_t> (b) });
          else
            road.bridges.push_back ({ static_cast<std::uint32_t> (a),
                                      static_cast<std::uint32_t> (b) });
          i = b + 1;
        }
        // Short stretches beside a river joined into one span are the road
        // keeping to its bank; no cart road bridges further than the widest
        // river and its banks.
        std::erase_if (road.bridges, [&] (const RoadBridge& bridge) {
          return along[bridge.last] - along[bridge.first] >
                 parameters.longest_bridge;
        });
        // Each deck runs straight between its abutments, held clear of the
        // spate but never below a bank that stands higher; and where the
        // ground at an end already stands at the deck, the bank is reached
        // there and the road is cut on through it, so no hill stands up
        // through the planks.
        for (RoadBridge& bridge : road.bridges) {
          SurfaceElevation lowest = above_all;
          for (std::size_t k = bridge.first; k <= bridge.last; ++k)
            lowest = std::min (lowest, natural[k]);
          square_meters_t widest = 0.0f * u::m * u::m;
          for (std::size_t k = bridge.first; k <= bridge.last; ++k)
            widest = std::max (widest, drains[k]);
          const proportion_t navigable = band (parameters.navigable_area,
                                               3.0f * parameters.navigable_area,
                                               widest);
          const meters_t headroom = moppe::lerp (
            parameters.clearance, parameters.navigable_clearance, navigable);
          const SurfaceElevation deck =
            lowest + river_depth (widest) + headroom;
          while (bridge.last > bridge.first + 1 &&
                 natural[bridge.last - 1] >= deck - 0.3f * u::m)
            --bridge.last;
          while (bridge.first + 1 < bridge.last &&
                 natural[bridge.first + 1] >= deck - 0.3f * u::m)
            ++bridge.first;
          const SurfaceElevation from = std::max (deck, natural[bridge.first]);
          const SurfaceElevation to = std::max (deck, natural[bridge.last]);
          const meters_t span = along[bridge.last] - along[bridge.first];
          for (std::size_t k = bridge.first; k <= bridge.last; ++k)
            floors[k] = lerp (from,
                              to,
                              (span > 0.0f * u::m
                                 ? ((along[k] - along[bridge.first]) / span)
                                     .numerical_value_in (one)
                                 : 0.0f) *
                                blend_weight[one]);
          ++result.bridges;
        }
        // Each stretch over smaller water, a stream or a pond, is an
        // embankment over a culvert: the tread held a freeboard over the
        // water in spate, and over the pipe laid on the lowest of its bed.
        // A short crossing is level over its water; a long one follows it.
        road.culverts.clear ();
        std::vector<bool> spanned (n, false);
        for (const RoadBridge& bridge : road.bridges)
          for (std::size_t k = bridge.first; k <= bridge.last; ++k)
            spanned[k] = true;
        for (const RoadTunnel& tunnel : road.tunnels)
          for (std::size_t k = tunnel.first; k <= tunnel.last && k < n; ++k)
            spanned[k] = true;
        const auto pond = [&] (std::size_t k) {
          return standing (ground.nearest_cell (road.points[k]));
        };
        const auto crosses_near = [&] (std::size_t k) {
          return pond (k) > 1e-3f * u::m ||
                 drains[k] >= parameters.culvert_area;
        };
        const auto depth_at = [&] (std::size_t k) {
          const auto depth = pond (k);
          return depth <= 1e-3f * u::m && drains[k] >= parameters.culvert_area
                   ? river_depth (drains[k])
                   : depth;
        };
        for (std::size_t i = 0; i < n;) {
          if (spanned[i] || !crosses_near (i)) {
            ++i;
            continue;
          }
          std::size_t j = i;
          while (j + 1 < n && !spanned[j + 1] && crosses_near (j + 1))
            ++j;
          std::size_t lowest = i;
          SurfaceElevation surface = below_all;
          square_meters_t drains_most = 0.0f * u::m * u::m;
          for (std::size_t k = i; k <= j; ++k) {
            if (natural[k] < natural[lowest])
              lowest = k;
            surface = std::max (surface, natural[k] + depth_at (k));
            drains_most = std::max (drains_most, drains[k]);
          }
          const meters_t diameter = std::clamp (
            1.2f * river_depth (drains_most), 0.6f * u::m, 1.8f * u::m);
          const SurfaceElevation pipe_top =
            natural[lowest] + diameter + 0.3f * u::m;
          const bool level = along[j] - along[i] <= 40.0f * u::m;
          for (std::size_t k = i; k <= j; ++k)
            floors[k] =
              level
                ? std::max (surface + parameters.freeboard, pipe_top)
                : std::max (natural[k] + depth_at (k) + parameters.freeboard,
                            natural[k] + 0.9f * u::m);
          road.culverts.push_back (
            { static_cast<std::uint32_t> (lowest), natural[lowest], diameter });
          i = j + 1;
        }
        // Pin every endpoint junction and any interior crossing/overlap where
        // this road enters an earlier built road's formation so intersecting
        // roads meet flush with zero vertical cliff step.
        std::vector<SurfaceElevation> junction_pins (n, above_all);
        if (r > 0) {
          for (std::size_t i = 0; i < n; ++i) {
            const bool is_end = (i == 0 || i + 1 == n);
            const meters_t reach =
              is_end ? end_junction_reach : cross_junction_reach;
            const SurfaceElevation height =
              earlier_roads.nearest_height (network, road.points[i], reach);
            if (finite (height))
              junction_pins[i] = height;
          }
        }
        // The loop's ends are one point, sharing any pin.
        if (road.loop && n >= 2) {
          if (finite (junction_pins[0]) && finite (junction_pins[n - 1]))
            junction_pins[0] = junction_pins[n - 1] =
              midpoint (junction_pins[0], junction_pins[n - 1]);
          else if (finite (junction_pins[0]))
            junction_pins[n - 1] = junction_pins[0];
          else if (finite (junction_pins[n - 1]))
            junction_pins[0] = junction_pins[n - 1];
        }
        // The tread keeps a freeboard over standing water beside it too: a
        // lake a few metres off, behind a bank no higher than the road, is
        // let in when the formation cuts that bank down. It also holds clear
        // of nearby running river stage so painted channels do not spill onto
        // the carriageway, and of any closed hollow flooded by a prior pass.
        {
          const bool has_extra = !extra_water.empty ();
          for (std::size_t i = 0; i < n; ++i) {
            if (spanned[i])
              continue;
            const auto [cx, cz] = ground.nearest (road.points[i]);
            SurfaceElevation floor_i = floors[i];
            const SurfaceElevation nat_i = natural[i];
            for (const FloorOffset& off : floor_offsets) {
              int wx = cx + off.dx;
              if (wx < 0 || wx >= ground.width)
                wx = wrap_index (wx, ground.width);
              int wz = cz + off.dz;
              if (wz < 0 || wz >= ground.height)
                wz = wrap_index (wz, ground.height);
              const std::size_t cell =
                static_cast<std::size_t> (wz) * ground.width +
                static_cast<std::size_t> (wx);
              if (off.within_standing) {
                const meters_t depth = standing (cell);
                if (depth > 1e-3f * u::m) {
                  const SurfaceElevation level = elevations[cell] + depth;
                  // On the tread itself, never ignore deep water; off the
                  // tread, water standing well above the road is held by its
                  // own ground, and is no business of the road's.
                  if (off.within_tread || level < nat_i + 1.5f * u::m)
                    floor_i = std::max (floor_i, level + parameters.freeboard);
                }
                if (has_extra && finite (extra_water[cell]))
                  floor_i = std::max (floor_i,
                                      extra_water[cell] + parameters.freeboard);
              }
              const square_meters_t area = drainage.contributing_area_at (cell);
              if (area >= parameters.culvert_area) {
                const SurfaceElevation stage =
                  elevations[cell] + river_depth (area) + 0.35f * u::m;
                if (stage < nat_i + 2.0f * u::m)
                  floor_i = std::max (floor_i, stage + parameters.freeboard);
              }
            }
            floors[i] = floor_i;
          }
        }
        std::vector<SurfaceElevation> pins (n, above_all);
        // A turning place is level, and so is the road for the pad's length
        // before it. Clamp its level into the feasible cone of the road's hard
        // pins (junctions, bridges, culverts) so a high hillside dead end
        // yields cleanly instead of pulling a road junction off its meeting
        // road and slicing a vertical cliff across the intersection.
        if ((turns[r][0] || turns[r][1]) && n >= 3) {
          std::vector<SurfaceElevation> hard_lo (n, below_all);
          std::vector<SurfaceElevation> hard_hi (n, above_all);
          bool any_hard = false;
          for (std::size_t i = 0; i < n; ++i) {
            if (finite (junction_pins[i])) {
              hard_lo[i] = hard_hi[i] = junction_pins[i];
              any_hard = true;
            } else if (finite (pins[i])) {
              hard_lo[i] = hard_hi[i] = std::max (pins[i], floors[i]);
              any_hard = true;
            }
          }
          if (any_hard)
            cones (
              along, hard_lo, hard_hi, parameters.maximum_grade, road.loop);
          for (const bool back : { false, true }) {
            if (!turns[r][back ? 1 : 0])
              continue;
            const std::array<std::size_t, 3> last =
              back ? std::array<std::size_t, 3> { n - 1, n - 2, n - 3 }
                   : std::array<std::size_t, 3> { 0, 1, 2 };
            SurfaceElevation natural_level =
              SurfaceElevation ((natural[last[0]].delta_from_zero () +
                                 natural[last[1]].delta_from_zero () +
                                 natural[last[2]].delta_from_zero ()) /
                                3.0f);
            SurfaceElevation floor_level = below_all;
            for (const std::size_t k : last)
              floor_level = std::max (floor_level, floors[k]);
            SurfaceElevation level = below_all;
            for (const std::size_t k : last)
              if (finite (pins[k]))
                level = std::max (level, pins[k]);
            if (!finite (level))
              level = std::max (natural_level, floor_level);
            if (any_hard) {
              SurfaceElevation lo = below_all;
              SurfaceElevation hi = above_all;
              for (const std::size_t k : last) {
                lo = std::max (lo, hard_lo[k]);
                hi = std::min (hi, hard_hi[k]);
              }
              SurfaceElevation clamped =
                lo <= hi ? std::clamp (level, lo, hi) : midpoint (lo, hi);
              // Keep the turning pad within buildable earthwork of its natural
              // ground so a long mountain descent never lifts a dead-end pad
              // tens of metres into the sky just to satisfy 10% from a far
              // junction.
              const meters_t pad_fill =
                std::max (parameters.maximum_fill + 1.0f * u::m, 3.5f * u::m);
              const meters_t pad_cut =
                std::max (parameters.maximum_cut + 7.5f * u::m, 11.5f * u::m);
              const SurfaceElevation min_pad =
                std::max (natural_level - pad_cut, floor_level);
              const SurfaceElevation max_pad =
                std::max (natural_level + pad_fill, floor_level);
              level = std::clamp (clamped, min_pad, max_pad);
            }
            for (const std::size_t k : last)
              if (!finite (pins[k]) && !finite (junction_pins[k]))
                pins[k] = level;
          }
        }
        if (road.loop && n >= 2)
          floors[0] = floors[n - 1] = std::max (floors[0], floors[n - 1]);
        road.heights = solve_profile (along,
                                      natural,
                                      pins,
                                      junction_pins,
                                      floors,
                                      parameters,
                                      spanned,
                                      road.loop);
        // Set each rock tunnel bore to a smooth drained grade between its
        // approach entries, then trim both portals inward until the natural
        // mountainside already rises >= 6.8 m above the road. The untunneled
        // approach stations keep the bore grade so the earthworks pass
        // automatically carves an open-air rock-cut trench into the slope right
        // up to a mountain-buried portal headwall.
        std::vector<RoadTunnel> buried_tunnels;
        buried_tunnels.reserve (road.tunnels.size ());
        for (RoadTunnel tunnel : road.tunnels) {
          if (tunnel.first >= tunnel.last || tunnel.last >= n)
            continue;
          const meters_t span = along[tunnel.last] - along[tunnel.first];
          const SurfaceElevation from = road.heights[tunnel.first];
          const SurfaceElevation to = road.heights[tunnel.last];
          for (std::size_t k = tunnel.first; k <= tunnel.last; ++k) {
            const blend_weight_t u_w =
              (span > 0.0f * u::m ? ((along[k] - along[tunnel.first]) / span)
                                      .numerical_value_in (one)
                                  : 0.0f) *
              blend_weight[one];
            const meters_t drain_crown =
              0.30f * u::m *
              cr::sin (3.14159265f * u_w.numerical_value_in (one));
            road.heights[k] = lerp (from, to, u_w) + drain_crown;
          }
          constexpr meters_t portal_face_cover = 6.8f * u::m;
          while (tunnel.first + 2 < tunnel.last &&
                 quantity_cast<isq::length> (natural[tunnel.first] -
                                             road.heights[tunnel.first]) <
                   portal_face_cover)
            ++tunnel.first;
          while (tunnel.last > tunnel.first + 2 &&
                 quantity_cast<isq::length> (natural[tunnel.last] -
                                             road.heights[tunnel.last]) <
                   portal_face_cover)
            --tunnel.last;
          if (along[tunnel.last] - along[tunnel.first] >= 48.0f * u::m) {
            buried_tunnels.push_back (tunnel);
            ++result.tunnels;
          }
        }
        road.tunnels = std::move (buried_tunnels);
        // Promote deep stream/ravine crossings (too tall for a pipe culvert,
        // or sailing > 3.5 m over a gorge) to real timber bridges so the road
        // spans the canyon cleanly instead of erecting a sheer grass dam wall
        // across the water.
        {
          constexpr meters_t culvert_bridge_drop = 2.4f * u::m;
          constexpr meters_t dry_gorge_drop = 3.6f * u::m;
          constexpr meters_t abutment_drop = 1.25f * u::m;
          std::vector<bool> already_bridged (n, false);
          for (const RoadBridge& b : road.bridges)
            for (std::size_t k = b.first; k <= b.last && k < n; ++k)
              already_bridged[k] = true;
          for (const RoadTunnel& t : road.tunnels)
            for (std::size_t k = t.first; k <= t.last && k < n; ++k)
              already_bridged[k] = true;
          const auto near_junction = [&] (std::size_t k) {
            if (finite (junction_pins[k]))
              return true;
            if (r > 0 &&
                finite (earlier_roads.nearest_height (
                  network, road.points[k], cross_junction_reach + 6.0f * u::m)))
              return true;
            return false;
          };
          bool promoted = false;
          for (std::size_t i = 1; i + 1 < n;) {
            if (already_bridged[i] || near_junction (i)) {
              ++i;
              continue;
            }
            const meters_t clearance_i =
              quantity_cast<isq::length> (road.heights[i] - natural[i]);
            const bool wet_gorge =
              clearance_i > culvert_bridge_drop && crosses_near (i);
            const bool deep_gorge = clearance_i > dry_gorge_drop;
            if (!wet_gorge && !deep_gorge) {
              ++i;
              continue;
            }
            std::size_t j = i;
            while (j + 1 < n - 1 && !already_bridged[j + 1] &&
                   !near_junction (j + 1)) {
              const meters_t cl = quantity_cast<isq::length> (
                road.heights[j + 1] - natural[j + 1]);
              if ((cl > culvert_bridge_drop && crosses_near (j + 1)) ||
                  cl > dry_gorge_drop)
                ++j;
              else
                break;
            }
            std::size_t a = i;
            while (a > 1 && !already_bridged[a - 1] && !near_junction (a - 1) &&
                   quantity_cast<isq::length> (road.heights[a] - natural[a]) >
                     abutment_drop &&
                   along[j] - along[a - 1] <= parameters.longest_bridge)
              --a;
            std::size_t b = j;
            while (b + 1 < n - 1 && !already_bridged[b + 1] &&
                   !near_junction (b + 1) &&
                   quantity_cast<isq::length> (road.heights[b] - natural[b]) >
                     abutment_drop &&
                   along[b + 1] - along[a] <= parameters.longest_bridge)
              ++b;
            if (a > 0 && b + 1 < n && b > a &&
                along[b] - along[a] <= parameters.longest_bridge) {
              road.bridges.push_back ({ static_cast<std::uint32_t> (a),
                                        static_cast<std::uint32_t> (b) });
              for (std::size_t k = a; k <= b; ++k)
                already_bridged[k] = true;
              ++result.bridges;
              promoted = true;
              i = b + 1;
            } else {
              i = j + 1;
            }
          }
          if (promoted) {
            std::ranges::sort (road.bridges, {}, &RoadBridge::first);
            std::vector<RoadBridge> merged;
            for (const RoadBridge& b : road.bridges) {
              if (!merged.empty () && b.first <= merged.back ().last &&
                  along[b.last] - along[merged.back ().first] <=
                    parameters.longest_bridge)
                merged.back ().last = std::max (merged.back ().last, b.last);
              else
                merged.push_back (b);
            }
            road.bridges = std::move (merged);
            std::erase_if (road.culverts, [&] (const RoadCulvert& c) {
              return std::ranges::any_of (
                road.bridges, [&] (const RoadBridge& b) {
                  return c.at >= b.first && c.at <= b.last;
                });
            });
            for (const RoadBridge& b : road.bridges) {
              const meters_t span = along[b.last] - along[b.first];
              const SurfaceElevation from = road.heights[b.first];
              const SurfaceElevation to = road.heights[b.last];
              for (std::size_t k = b.first; k <= b.last; ++k) {
                const blend_weight_t share =
                  (span > 0.0f * u::m ? ((along[k] - along[b.first]) / span)
                                          .numerical_value_in (one)
                                      : 0.0f) *
                  blend_weight[one];
                road.heights[k] =
                  std::max (road.heights[k], lerp (from, to, share));
              }
            }
          }
        }
        earlier_roads.add_road (static_cast<std::uint32_t> (r), road);
        for (std::size_t i = 1; i < n; ++i) {
          ++result.points;
          if (abs (road.heights[i] - road.heights[i - 1]) >
              rise (parameters.maximum_grade + 1e-3f * grade[one],
                    along[i] - along[i - 1]))
            ++result.steep_points;
        }
      }

      // Each cell takes the cross-section of the nearest road at its
      // distance from that road's line. On a coarse lattice the formation
      // keeps at least a cell's width, so the tread stays continuous.
      const meters_t spacing = std::max (ground.spacing_x, ground.spacing_z);
      const meters_t formation = std::max (tread, 1.01f * spacing);
      const meters_t path_reach =
        std::max (parameters.footpath_half_width, 0.75f * spacing) +
        1.2f * u::m;
      const meters_t batter_reach = std::max (24.0f * u::m, 2.0f * spacing);
      const meters_t blend = std::max (4.0f * u::m, 0.5f * spacing);
      // One line's claims: its points and their heights, whether it is
      // built, which of its points end a segment of a bridge's span, and
      // how far along it its culverts lie.
      const auto claim_line = [&] (std::span<const plan_position_t> points,
                                   std::span<const SurfaceElevation> heights,
                                   std::span<const meters_t> along,
                                   bool built,
                                   const std::vector<bool>& spans,
                                   const std::vector<bool>& tunnels,
                                   std::span<const meters_t> culverts) {
        const meters_t reach = built ? formation + batter_reach : path_reach;
        const meters_t reach_guard = reach + 1e-3f * u::m;
        const square_meters_t reach_guard2 = reach_guard * reach_guard;
        for (std::size_t i = 1; i < points.size (); ++i) {
          const plan_position_t a = points[i - 1];
          const plan_position_t b = points[i];
          const plan_displacement_t step = b - a;
          const square_meters_t length2 = dot (step, step);
          const bool has_length = length2 > 0.0f * u::m * u::m;
          const meters_t ax = x_of (a);
          const meters_t az = z_of (a);
          const meters_t sx = x_of (step);
          const meters_t sz = z_of (step);
          const int x0 = static_cast<int> (std::floor (
            scalar_value (ground.steps_x (std::min (ax, x_of (b)) - reach))));
          const int x1 = static_cast<int> (std::ceil (
            scalar_value (ground.steps_x (std::max (ax, x_of (b)) + reach))));
          const int z0 = static_cast<int> (std::floor (
            scalar_value (ground.steps_z (std::min (az, z_of (b)) - reach))));
          const int z1 = static_cast<int> (std::ceil (
            scalar_value (ground.steps_z (std::max (az, z_of (b)) + reach))));
          const int wx0 = wrap_index (x0, ground.width);
          int wz = wrap_index (z0, ground.height);
          for (int z = z0; z <= z1; ++z) {
            const std::size_t row_base =
              static_cast<std::size_t> (wz) * ground.width;
            const meters_t fz = z * ground.spacing_z - az;
            const square_meters_t fz_sz = fz * sz;
            int wx = wx0;
            for (int x = x0; x <= x1; ++x) {
              const std::size_t cell = row_base + static_cast<std::size_t> (wx);
              if (++wx == ground.width)
                wx = 0;
              const std::uint32_t existing = claim_index[cell];
              if (existing != 0 && !built && claims[existing - 1].built)
                continue;
              const meters_t fx = x * ground.spacing_x - ax;
              const blend_weight_t t =
                (has_length
                   ? std::clamp (
                       ((fx * sx + fz_sz) / length2).numerical_value_in (one),
                       0.0f,
                       1.0f)
                   : 0.0f) *
                blend_weight[one];
              const meters_t dx = fx - sx * t.numerical_value_in (one);
              const meters_t dz = fz - sz * t.numerical_value_in (one);
              const square_meters_t dist2 = dx * dx + dz * dz;
              if (dist2 > reach_guard2)
                continue;
              if (existing != 0) {
                const FormationClaim& prev = claims[existing - 1];
                if (built == prev.built) {
                  const meters_t prev_guard = prev.distance + 1e-3f * u::m;
                  if (dist2 > prev_guard * prev_guard)
                    continue;
                }
              }
              const meters_t distance = hypot (plan_displacement (dx, dz));
              if (distance > reach)
                continue;
              if (existing == 0) {
                const meters_t here = lerp (along[i - 1], along[i], t);
                meters_t culvert = far;
                for (const meters_t at : culverts)
                  culvert = std::min (culvert, abs (here - at));
                claims.push_back ({ cell,
                                    distance,
                                    lerp (heights[i - 1], heights[i], t),
                                    built,
                                    spans[i],
                                    tunnels[i],
                                    culvert });
                claim_index[cell] = static_cast<std::uint32_t> (claims.size ());
              } else {
                FormationClaim& claim = claims[existing - 1];
                // A built road's claim outranks a footpath's however near.
                if ((built && !claim.built) ||
                    (built == claim.built && distance < claim.distance)) {
                  const meters_t here = lerp (along[i - 1], along[i], t);
                  meters_t culvert = far;
                  for (const meters_t at : culverts)
                    culvert = std::min (culvert, abs (here - at));
                  claim = {
                    cell,   distance, lerp (heights[i - 1], heights[i], t),
                    built,  spans[i], tunnels[i],
                    culvert
                  };
                }
              }
            }
            if (++wz == ground.height)
              wz = 0;
          }
        }
      };
      for (std::size_t r = 0; r < network.roads.size (); ++r) {
        const Road& road = network.roads[r];
        std::vector<bool> spans (road.points.size (), false);
        std::vector<bool> tunnels (road.points.size (), false);
        for (const RoadBridge& bridge : road.bridges)
          for (std::size_t k = bridge.first + 1; k <= bridge.last; ++k)
            spans[k] = true;
        for (const RoadTunnel& tunnel : road.tunnels)
          for (std::size_t k = tunnel.first + 1;
               k <= tunnel.last && k < tunnels.size ();
               ++k)
            tunnels[k] = true;
        const std::vector<meters_t>& along = road_along[r];
        std::vector<meters_t> culverts;
        for (const RoadCulvert& c : road.culverts)
          culverts.push_back (along[c.at]);
        claim_line (road.points,
                    road.heights,
                    along,
                    road.kind == Road::Kind::Road,
                    spans,
                    tunnels,
                    culverts);
      }
      // The turning places at the roads' ends, built as the roads are.
      for (const RoadTurning& turning : road_turnings (network, period))
        if (turning.heights.size () == turning.points.size ()) {
          std::vector<meters_t> along (turning.points.size (), 0.0f * u::m);
          for (std::size_t i = 1; i < turning.points.size (); ++i)
            along[i] =
              along[i - 1] + hypot (turning.points[i] - turning.points[i - 1]);
          const std::vector<bool> none (turning.points.size (), false);
          claim_line (
            turning.points, turning.heights, along, true, none, none, {});
        }

      const std::span<const SurfaceElevation> original = elevations;
      result.heights.assign (elevations.begin (), elevations.end ());
      result.change.assign (count, ElevationChange (0.0f * u::m));
      result.influence.assign (count, 0.0f * proportion[one]);
      const square_meters_t cell_area = ground.spacing_x * ground.spacing_z;
      // Smoothstep over a span's fraction, clamped to it.
      const auto smooth = [] (quantity<one, float> fraction) {
        const float t =
          std::clamp (fraction.numerical_value_in (one), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t) * blend_weight[one];
      };
      // How much of a cell the tread covers, as its edge fades out.
      const auto covered = [] (blend_weight_t fade) {
        return (1.0f - fade.numerical_value_in (one)) * proportion[one];
      };
      // Shape claimed cells in parallel (disjoint cell writes), then sum cut
      // and fill in ascending cell order so floating-point totals match
      // single-threaded evaluation bit for bit.
      std::ranges::sort (claims, {}, &FormationClaim::cell);
      parallel_for (
        claims.size (), 1024, [&] (std::size_t begin, std::size_t end) {
          const auto shape = [&] (std::size_t cell, SurfaceElevation shaped) {
            const ElevationChange change = shaped - original[cell];
            if (abs (change) < 1e-4f * u::m)
              return;
            result.heights[cell] = shaped;
            result.change[cell] = change;
          };
          for (std::size_t idx = begin; idx < end; ++idx) {
            const FormationClaim& claim = claims[idx];
            const std::size_t cell = claim.cell;
            const meters_t d = claim.distance;
            // Inside a rock tunnel the mountain overburden stays completely
            // untouched, keeping its ridge, forest, boulders, and snow intact.
            if (claim.tunnel)
              continue;
            // Under a bridge's span the ground is left as it is, but for a
            // knoll of the floodplain that would stand up through the planks:
            // out to a lattice step past the tread it is cut down clear of the
            // deck's underside, so the deck rides level over it.
            if (claim.bridge) {
              if (claim.built && d <= tread + spacing)
                shape (cell,
                       std::min (original[cell],
                                 claim.height - parameters.deck_depth));
              // Under the deck the ground is trodden bare: nothing grows up
              // through the planks.
              if (claim.built)
                result.influence[cell] = covered (
                  smooth ((d - (parameters.deck_half_width + 0.5f * u::m)) /
                          (1.2f * u::m)));
              continue;
            }
            if (!claim.built && standing (cell) > 1e-3f * u::m)
              continue;
            if (!claim.built) {
              const meters_t half =
                std::max (parameters.footpath_half_width, 0.75f * spacing);
              result.influence[cell] =
                covered (smooth ((d - half) / (1.2f * u::m)));
              continue;
            }
            result.influence[cell] = covered (
              smooth ((d - std::max (tread, 0.75f * spacing)) / (1.5f * u::m)));
            // The embankment is built through standing water and over a
            // stream, but along a culvert's line and on any stream cell the
            // ground is left as it was, so the water passes under the tread
            // without being dammed by the embankment.
            if (claim.culvert < 0.75f * spacing ||
                drainage.contributing_area_at (cell) >= parameters.culvert_area)
              continue;
            const SurfaceElevation g = original[cell];
            const SurfaceElevation edge =
              claim.height - parameters.crown * parameters.half_width;
            SurfaceElevation shaped;
            if (d <= formation) {
              shaped = claim.height -
                       parameters.crown * std::min (d, parameters.half_width);
            } else {
              const meters_t out = d - formation;
              const SurfaceElevation fill = edge - parameters.fill_slope * out;
              // On a cut side, drop from the shoulder into a roadside ditch
              // before climbing the cut batter, so hillside runoff stays off
              // the tread.
              const meters_t ditch_drop =
                parameters.ditch_depth > 0.0f * u::m
                  ? meters_t (parameters.ditch_depth / parameters.fill_slope)
                  : 0.0f * u::m;
              const SurfaceElevation ditch_floor =
                edge - parameters.ditch_depth;
              const SurfaceElevation cut =
                out <= ditch_drop ? fill
                : out <= ditch_drop + parameters.ditch_width
                  ? ditch_floor
                  : ditch_floor + parameters.cut_slope *
                                    (out - ditch_drop - parameters.ditch_width);
              shaped = std::clamp (g, fill, cut);
              // The last few metres of reach ease_profile back to the ground,
              // so where a batter has not met it no step is left.
              shaped = lerp (
                shaped, g, smooth ((out - (batter_reach - blend)) / blend));
            }
            shape (cell, shaped);
          }
        });
      for (const FormationClaim& claim : claims) {
        const ElevationChange change = result.change[claim.cell];
        if (change != 0.0f * u::m)
          (change < 0.0f * u::m ? result.cut : result.fill) +=
            isq::height (abs (change)) * cell_area;
      }
    };

    // Form the roads once, then verify that no road cut or embankment
    // created a closed depression that floods an unbridged cart road. If any
    // does, lift those flooded stretches above the ponded level and re-form.
    build_once ();
    for (int pass = 0; pass < 2; ++pass) {
      const FloodField post_flood = detail::analyze_standing_water (
        domain, result.heights, flood.sea_level);
      bool any_flooded = false;
      for (const Road& road : network.roads) {
        if (road.kind != Road::Kind::Road ||
            road.heights.size () != road.points.size ())
          continue;
        std::vector<bool> bridged (road.points.size (), false);
        for (const RoadBridge& bridge : road.bridges)
          for (std::size_t k = bridge.first;
               k <= bridge.last && k < bridged.size ();
               ++k)
            bridged[k] = true;
        for (const RoadTunnel& tunnel : road.tunnels)
          for (std::size_t k = tunnel.first;
               k <= tunnel.last && k < bridged.size ();
               ++k)
            bridged[k] = true;
        for (std::size_t i = 0; i < road.points.size (); ++i) {
          if (bridged[i])
            continue;
          const auto [cx, cz] = ground.nearest (road.points[i]);
          const std::size_t cell = ground.cell (cx, cz);
          const meters_t depth = post_flood.water_depths ()[cell];
          if (depth <= 0.05f * u::m)
            continue;
          const SurfaceElevation level = post_flood.water_levels ()[cell];
          if (level <= road.heights[i] - 0.05f * u::m)
            continue;
          any_flooded = true;
          if (extra_water.empty ())
            extra_water.assign (domain.size (), below_all);
          // The freeboard check already searches around the tread. Spreading
          // this reading another two cells would raise a road in the next
          // valley to this pond's level on a coarse heightfield.
          extra_water[cell] = std::max (extra_water[cell], level);
        }
      }
      if (!any_flooded)
        break;
      build_once ();
    }
    // Seat the approaches on the finished road batters. At sub-cell
    // widths the analytic section is the earthwork, not a raised cell
    // across a drainage channel.
    auto bed = ground;
    bed.elevations = result.heights;
    set_out_trails (network, bed, flood, period);
    for (auto& road : network.roads)
      if (road.kind == Road::Kind::Footpath && road.points.size () >= 2 &&
          road.bridges.empty ())
        bench_trail (road, bed);
    return result;
  }

  std::size_t bridge_wet_roads (const TerrainDomain& domain,
                                std::span<const SurfaceElevation> ground,
                                std::span<const SurfaceElevation> water,
                                RoadNetwork& network,
                                const RoadFormation& parameters) {
    MOPPE_PROFILE_ZONE ("bridge_wet_roads");
    const BilinearGround bed { domain, ground };
    const BilinearGround sheet { domain, water };
    std::size_t added = 0;
    for (Road& road : network.roads) {
      if (road.kind != Road::Kind::Road ||
          road.heights.size () != road.points.size () ||
          road.points.size () < 2)
        continue;
      const std::size_t n = road.points.size ();
      std::vector<meters_t> along (n, 0.0f * u::m);
      for (std::size_t i = 1; i < n; ++i)
        along[i] = along[i - 1] + hypot (road.points[i] - road.points[i - 1]);
      std::vector<bool> bridged (n, false);
      for (const RoadBridge& b : road.bridges)
        for (std::size_t k = b.first; k <= b.last && k < n; ++k)
          bridged[k] = true;
      std::vector<bool> tunneled (n, false);
      for (const RoadTunnel& t : road.tunnels)
        for (std::size_t k = t.first; k <= t.last && k < n; ++k)
          tunneled[k] = true;

      std::vector<bool> wet (n, false);
      std::vector<SurfaceElevation> wet_level (n, below_all);
      std::vector<SurfaceElevation> bridge_floor (n, below_all);
      bool any = false;
      bool any_bridge_lift = false;
      // Check both road vertices and intermediate samples every ~4 m along
      // each segment so narrow rivers on macro-scale worlds (where vertices
      // can sit 20-40 m apart) never slip between consecutive points. Also
      // verify existing bridges clear the final painted water sheet.
      constexpr meters_t wet_probe_step = 4.0f * u::m;
      auto mark_wet = [&] (std::size_t idx, SurfaceElevation w) {
        if (tunneled[idx])
          return;
        wet_level[idx] = std::max (wet_level[idx], w);
        if (!bridged[idx] && w > road.heights[idx] - 0.10f * u::m) {
          wet[idx] = true;
          any = true;
        }
      };
      for (std::size_t i = 0; i < n; ++i) {
        const SurfaceElevation g = bed.at (road.points[i]);
        const SurfaceElevation w = sheet.at (road.points[i]);
        if (w - g > 0.02f * u::m) {
          mark_wet (i, w);
          if (bridged[i] && road.heights[i] < w + 0.50f * u::m) {
            bridge_floor[i] =
              std::max (bridge_floor[i], w + parameters.clearance);
            any_bridge_lift = true;
          }
        }
        if (i == 0)
          continue;
        const plan_displacement_t seg = road.points[i] - road.points[i - 1];
        const meters_t len = hypot (seg);
        const int steps = static_cast<int> (
          std::ceil ((len / wet_probe_step).numerical_value_in (one)));
        for (int s = 1; s < steps; ++s) {
          const blend_weight_t frac =
            (static_cast<float> (s) / static_cast<float> (steps)) *
            blend_weight[one];
          const plan_position_t mid =
            road.points[i - 1] + seg * frac.numerical_value_in (one);
          const SurfaceElevation mg = bed.at (mid);
          const SurfaceElevation mw = sheet.at (mid);
          if (mw - mg <= 0.02f * u::m)
            continue;
          const SurfaceElevation mh =
            lerp (road.heights[i - 1], road.heights[i], frac);
          if ((!bridged[i - 1] || !bridged[i]) && mw > mh - 0.10f * u::m) {
            mark_wet (i - 1, mw);
            mark_wet (i, mw);
          } else if (bridged[i - 1] && bridged[i] && mh < mw + 0.50f * u::m) {
            const SurfaceElevation needed = mw + parameters.clearance;
            bridge_floor[i - 1] = std::max (bridge_floor[i - 1], needed);
            bridge_floor[i] = std::max (bridge_floor[i], needed);
            any_bridge_lift = true;
          }
        }
      }
      if (!any && !any_bridge_lift)
        continue;

      std::vector<SurfaceElevation> floors = bridge_floor;
      for (std::size_t i = 0; i < n;) {
        if (!wet[i]) {
          ++i;
          continue;
        }
        std::size_t j = i;
        // Merge closely spaced wet touches separated by at most 3 points.
        while (j + 1 < n) {
          std::size_t next = j + 1;
          while (next < n && next <= j + 4 && !wet[next] && !bridged[next])
            ++next;
          if (next < n && next <= j + 4 && wet[next])
            j = next;
          else
            break;
        }
        SurfaceElevation peak_water = below_all;
        meters_t deepest = 0.0f * u::m;
        for (std::size_t k = i; k <= j; ++k)
          if (finite (wet_level[k])) {
            peak_water = std::max (peak_water, wet_level[k]);
            deepest = std::max (deepest,
                                meters_t (quantity_cast<isq::length> (
                                  wet_level[k] - road.heights[k])));
          }
        // Expand outward until each abutment sits on dry ground (plus up to
        // 12 m of ramp seating on fine-spaced roads) so bridges land cleanly
        // on the banks without inflating macro-spaced crossings past
        // longest_bridge.
        constexpr meters_t ramp_reach = 12.0f * u::m;
        const auto point_wet = [&] (std::size_t idx) {
          return sheet.at (road.points[idx]) - bed.at (road.points[idx]) >
                 0.02f * u::m;
        };
        std::size_t a = i;
        while (a > 0 && !bridged[a - 1] && i - a < 2 &&
               (point_wet (a) || along[i] - along[a - 1] <= ramp_reach))
          --a;
        std::size_t b = j;
        while (b + 1 < n && !bridged[b + 1] && b - j < 2 &&
               (point_wet (b) || along[b + 1] - along[j] <= ramp_reach))
          ++b;
        const bool bridge_worthy = deepest > 0.12f * u::m;
        const meters_t margin =
          bridge_worthy ? parameters.clearance : parameters.freeboard;
        const SurfaceElevation deck = peak_water + margin;
        if (bridge_worthy && a > 0 && b + 1 < n &&
            along[b] - along[a] <= parameters.longest_bridge) {
          const SurfaceElevation from = std::max (deck, road.heights[a]);
          const SurfaceElevation to = std::max (deck, road.heights[b]);
          const meters_t span = along[b] - along[a];
          for (std::size_t k = a; k <= b; ++k) {
            const blend_weight_t share =
              (span > 0.0f * u::m
                 ? ((along[k] - along[a]) / span).numerical_value_in (one)
                 : 0.0f) *
              blend_weight[one];
            floors[k] = std::max (floors[k], lerp (from, to, share));
          }
          road.bridges.push_back (
            { static_cast<std::uint32_t> (a), static_cast<std::uint32_t> (b) });
          ++added;
        } else {
          for (std::size_t k = i; k <= j; ++k)
            if (finite (wet_level[k]))
              floors[k] =
                std::max (floors[k], wet_level[k] + parameters.freeboard);
        }
        i = j + 1;
      }

      // Merge overlapping bridges BEFORE propagating floors so every merged
      // span's abutments sit at least as high as the highest water clearance
      // needed anywhere under the deck.
      std::ranges::sort (road.bridges, {}, &RoadBridge::first);
      std::vector<RoadBridge> merged;
      for (const RoadBridge& b : road.bridges) {
        if (!merged.empty () && b.first <= merged.back ().last)
          merged.back ().last = std::max (merged.back ().last, b.last);
        else
          merged.push_back (b);
      }
      road.bridges = std::move (merged);
      for (const RoadBridge& b : road.bridges) {
        SurfaceElevation peak_floor = below_all;
        for (std::size_t k = b.first; k <= b.last; ++k)
          peak_floor = std::max (peak_floor, floors[k]);
        if (finite (peak_floor)) {
          floors[b.first] = std::max (floors[b.first], peak_floor);
          floors[b.last] = std::max (floors[b.last], peak_floor);
        }
      }

      // Propagate lifted heights smoothly along the road within maximum_grade.
      if (road.loop && n >= 2)
        floors[0] = floors[n - 1] = std::max (floors[0], floors[n - 1]);
      std::vector<SurfaceElevation> unbounded (n, above_all);
      cones (along, floors, unbounded, parameters.maximum_grade, road.loop);
      for (std::size_t i = 0; i < n; ++i)
        road.heights[i] = std::max (road.heights[i], floors[i]);
      if (road.loop && n >= 2)
        road.heights[0] = road.heights[n - 1] =
          std::max (road.heights[0], road.heights[n - 1]);

      // Keep every bridge deck straight between its final abutments.
      for (const RoadBridge& b : road.bridges) {
        const meters_t span = along[b.last] - along[b.first];
        const SurfaceElevation from = road.heights[b.first];
        const SurfaceElevation to = road.heights[b.last];
        for (std::size_t k = b.first; k <= b.last; ++k) {
          const blend_weight_t share =
            (span > 0.0f * u::m
               ? ((along[k] - along[b.first]) / span).numerical_value_in (one)
               : 0.0f) *
            blend_weight[one];
          road.heights[k] = lerp (from, to, share);
        }
      }
    }
    return added;
  }
}
