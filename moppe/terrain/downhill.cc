#include <moppe/correct_math.hh>
#include <moppe/terrain/downhill.hh>

#include <algorithm>
#include <cmath>

namespace moppe::terrain {
  namespace downhill {
    using Survey = std::function<RidingGround (plan_position_t)>;
    constexpr auto cube = u::m * u::m * u::m;
    constexpr auto pitch = DownhillRun::pitch;

    meters_t level (SurfaceElevation h) {
      return meters_t (h.delta_from_zero ());
    }

    struct Bid {
      DownhillRun run;
      cubic_meters_t work {};
      meters_t merit {};
    };

    // A compacted tabletop can be rolled at walking speed. The rising
    // parabola feeds the suspension progressively. Round off the lip,
    // hold the deck, then descend into the natural grade.
    meters_t mound (meters_t s, meters_t height) {
      if (s < -12.f * u::m || s >= 26.f * u::m)
        return {};
      if (s <= meters_t {}) {
        const auto t = (s + 12.f * u::m) / (12.f * u::m);
        return height * t * t;
      }
      if (s < 9.f * u::m)
        return height;
      const auto t = (s - 9.f * u::m) / (17.f * u::m);
      return height * (1.f - t * t * (3.f - 2.f * t));
    }

    // Test the launch against this particular hillside. A ballistic
    // point rider must clear the deck and find the back slope before
    // the next bend. The actual rider still has two sprung wheels.
    std::optional<DownhillRun::Jump>
    flight (const DownhillRun& run, std::size_t lip, meters_t height) {
      // Allow for the speed lost climbing the face. The first
      // approach is shorter, from rest at the start gate.
      const speed_t entry = (run.jumps.empty () ? 16.f : 17.f) * u::m / u::s;
      const auto speed =
        mp_units::sqrt (entry * entry - 2.f * standard_gravity * height);
      const auto at = [&] (std::size_t i) {
        return level (run.heights[i]) +
               mound ((float (i) - float (lip)) * pitch, height);
      };
      const auto& p = run.points;
      const auto chord = p[lip] - p[lip - 2];
      const auto vertical = speed * ((at (lip) - at (lip - 2)) / hypot (chord));
      const auto tangent = direction_of (chord);
      if (vertical < .6f * u::m / u::s)
        return {};
      for (auto k = lip + 1; k <= lip + 13; ++k) {
        const auto travel = p[k] - p[lip];
        const auto t = hypot (travel) / speed;
        const auto y = at (lip) + t * (vertical - .5f * standard_gravity * t);
        if (y > at (k))
          continue;
        // The airborne bike keeps its tangent through a banked turn.
        if (k < lip + 6 || k > lip + 12 ||
            hypot (travel - along (tangent, speed * t)) > 1.65f * u::m)
          return {};
        const auto slope = (at (k) - at (k - 1)) / hypot (p[k] - p[k - 1]);
        const auto hit = speed * slope - (vertical - standard_gravity * t);
        if (hit > 5.5f * u::m / u::s)
          return {};
        return DownhillRun::Jump { lip, k };
      }
      return {};
    }

    void shape_jumps (DownhillRun& run) {
      // Leave space to gather speed, settle after each landing and
      // stop before joining the public way. Seek a natural knuckle.
      const auto n = run.points.size ();
      for (std::size_t i = 32; i + 34 < n;) {
        std::optional<DownhillRun::Jump> best;
        meters_t lift {};
        for (auto h : { 2.3f * u::m, 2.05f * u::m, 1.8f * u::m }) {
          for (auto k = i; k < i + 15 && k + 34 < n; ++k) {
            const auto jump = flight (run, k, h);
            if (!jump)
              continue;
            if (!best || jump->landing - k > best->landing - best->lip) {
              best = jump;
              lift = h;
            }
          }
          if (best && best->landing - best->lip >= 9)
            break;
        }
        if (!best) {
          i += 15;
          continue;
        }
        const auto lip = best->lip;
        for (auto k = lip - 6; k <= lip + 13; ++k)
          run.heights[k] += mound ((float (k) - float (lip)) * pitch, lift);
        run.jumps.push_back (*best);
        i = lip + 46;
      }
    }

    // Try both sides of the old line. The chord and bow fix the
    // endpoints on the club circuit, which supplies the climb back.
    Bid bid (plan_position_t a,
             plan_position_t b,
             proportion_t bow,
             const RoadSurface& roads,
             const Survey& survey) {
      const auto chord = b - a;
      const auto span = hypot (chord);
      const auto cross = plan_displacement (-z_of (chord), x_of (chord));
      const int steps = static_cast<int> (std::round (float (span / pitch)));
      Bid offer;
      auto& run = offer.run;
      std::vector<meters_t> field;
      for (int i = 0; i <= steps; ++i) {
        const auto t = float (i) / steps;
        // Reverse the bend between the two traverses. The shorter
        // inside line trades speed against the cost of benching.
        const auto bend = 4.f * t * (1.f - t) + .22f * cr::sin (3.f * PI * t);
        const auto p =
          i == steps
            ? b
            : a + chord * t + cross * (bow.numerical_value_in (one) * bend);
        const auto site = survey (p);
        if (site.water > site.ground + .01f * u::m)
          return {};
        if (i % 2 == 0) {
          const auto way = roads.nearest (p);
          if (way.found && abs (way.across) < way.half_width + 6.f * u::m)
            return {};
        }
        if (i)
          run.length += hypot (p - run.points.back ());
        run.points.push_back (p);
        field.push_back (level (site.ground));
      }
      // Smooth over the wheelbase and across survey cell boundaries.
      // Keep the merges flush. Reject rock steps and blind hollows.
      auto profile = field;
      for (int pass = 0; pass < 12; ++pass) {
        auto previous = profile.front ();
        for (int i = 1; i < steps; ++i) {
          auto next = .25f * (previous + 2.f * profile[i] + profile[i + 1]);
          previous = profile[i];
          profile[i] = next;
        }
      }
      meters_t climb {};
      for (int i = 0; i <= steps; ++i) {
        if (abs (profile[i] - field[i]) > 1.f * u::m)
          return {};
        if (i) {
          const auto dh = profile[i] - profile[i - 1];
          if (dh < -.24f * pitch || dh > .095f * pitch)
            return {};
          climb += std::max (meters_t {}, dh);
        }
        run.heights.push_back (surface_elevation_point (profile[i]));
      }
      const auto drop = field.front () - field.back ();
      if (climb > .12f * drop)
        return {};
      shape_jumps (run);
      if (run.jumps.empty ())
        return {};

      // Source fill locally. Lower the bed by the mean thickness of
      // the proposed jumps, up to 25 cm of recoverable mineral soil.
      // Ease back to the untouched surface at each end.
      meters_t sum {};
      for (int i = 0; i <= steps; ++i)
        sum += level (run.heights[i]) - field[i];
      const auto scrape =
        std::clamp (sum / float (steps - 12), meters_t {}, .25f * u::m);
      for (int i = 0; i <= steps; ++i)
        run.heights[i] -= scrape * (std::min ({ i, steps - i, 12 }) / 12.f);

      // Price the full bench, including its high edge. Three strips
      // distinguish sidehill cut from fill even on a level centreline.
      for (int i = 0; i <= steps; ++i) {
        const auto d =
          run.points[std::min (steps, i + 1)] - run.points[std::max (0, i - 1)];
        const auto side = plan_displacement (-z_of (d), x_of (d)) *
                          float (run.half_width / hypot (d));
        // Bank for half the lateral acceleration of the turn at
        // riding speed. The tyres supply the rest. Read an arc, not
        // two short edges whose rounding would shake the suspension.
        const auto k = std::clamp (i, 5, steps - 5);
        const auto in = run.points[k] - run.points[k - 5];
        const auto out = run.points[k + 5] - run.points[k];
        const auto sine = (x_of (in) * z_of (out) - z_of (in) * x_of (out)) /
                          (hypot (in) * hypot (out));
        constexpr auto speed = 17.f * u::m / u::s;
        const auto lean = -sine * speed * speed /
                          (standard_gravity * (hypot (in) + hypot (out)));
        const auto bank =
          std::clamp (lean.numerical_value_in (one), -.17f, .17f);
        run.outslope.push_back (bank * grade[one]);
        const auto width = run.half_width * 2.f;
        const auto area = width * .5f * hypot (d);
        for (int sign : { -1, 0, 1 }) {
          const auto at = survey (run.points[i] + side * float (sign));
          if (at.water > at.ground + .01f * u::m)
            return {};
          const auto delta = level (run.heights[i]) +
                             float (sign) * bank * run.half_width -
                             level (at.ground);
          if (delta > 3.f * u::m || delta < -1.5f * u::m)
            return {};
          const auto volume = delta * area * (sign ? .25f : .5f);
          run.fill += std::max (volume, cubic_meters_t {});
          run.cut += std::max (-volume, cubic_meters_t {});
        }
      }
      // Reuse excavated soil first. Trucking in borrow costs twice as
      // much as shifting local earth. Charge for clearing and upkeep.
      offer.work = run.cut + run.fill +
                   std::max (run.fill - run.cut, cubic_meters_t {}) +
                   run.length * (.35f * u::m * u::m);
      offer.merit = drop - 2.f * climb +
                    float (run.jumps.size ()) * 6.f * u::m -
                    offer.work / (36.f * u::m * u::m);
      return offer;
    }

    // Both ends of every bid lie on the formed loop. Walk it outwards
    // from the high fork, keeping the shorter ride from a public road.
    // On a trail-only island start at the club's home instead.
    std::vector<plan_position_t>
    approach (const DownhillRun& run,
              std::span<const plan_position_t> circuit,
              plan_extent_t period,
              auto entry) {
      std::vector<plan_position_t> path;
      const auto fork = std::size_t (
        std::ranges::find (circuit, run.points.front ()) - circuit.begin ());
      bool connected = false;
      meters_t best {};
      for (auto step : { std::size_t (1), circuit.size () - 1 }) {
        std::vector line { run.points.front () };
        meters_t distance {};
        auto i = fork;
        for (std::size_t n = 0; n < circuit.size (); ++n) {
          const bool crossing = entry (circuit[i]);
          if ((crossing || (!connected && i == 0)) &&
              (path.empty () || (crossing && !connected) || distance < best)) {
            best = distance;
            connected = crossing;
            path.assign (line.rbegin (), line.rend ());
          }
          if (crossing || (connected && distance >= best))
            break;
          i = (i + step) % circuit.size ();
          const auto next = nearest_image (circuit[i], line.back (), period);
          distance += hypot (next - line.back ());
          line.push_back (next);
        }
      }
      path.insert (path.end (),
                   run.points.begin () + 1,
                   run.points.begin () + run.start + 1);
      return path;
    }
  }

  std::vector<plan_position_t> circuit_to_start (const TrailNetwork& trails,
                                                 plan_position_t here,
                                                 plan_position_t start,
                                                 plan_extent_t period) {
    const auto& circuit = trails.alignment.points;
    const auto distance = [&] (plan_position_t p) {
      return hypot (torus_offset (p, here, period));
    };
    for (const auto& run : trails.downhills) {
      if (hypot (torus_offset (run.points[run.start], start, period)) >
          .1f * u::m)
        continue;
      const auto nearest = *std::ranges::min_element (circuit, {}, distance);
      if (distance (nearest) <= 24.f * u::m)
        return downhill::approach (
          run, circuit, period, [nearest] (auto p) { return p == nearest; });
    }
    return {};
  }

  ClubWorks plan_downhills (std::span<const plan_position_t> circuit,
                            const RoadNetwork& access,
                            const RoadSurface& roads,
                            plan_extent_t period,
                            const downhill::Survey& survey) {
    using namespace downhill;
    ClubWorks club;
    if (circuit.size () < 2)
      return club;
    // The association can maintain a small line on its dues. The
    // busiest kept approach to camp supplies additional visiting riders.
    std::uint32_t traffic = 0;
    for (const auto& road : access.roads) {
      if (road.abandoned > age_t {} || road.traffic <= traffic)
        continue;
      for (const auto& p : road.points)
        if (hypot (torus_offset (p, circuit.front (), period)) < 600.f * u::m) {
          traffic = road.traffic;
          break;
        }
    }
    club.budget = (1100.f + 100.f * std::min (traffic, 18u)) * cube;
    std::vector<Bid> bids;
    meters_t next {};
    for (std::size_t i = 0; i + 1 < circuit.size (); ++i) {
      next -= hypot (circuit[i + 1] - circuit[i]);
      if (next > meters_t {})
        continue;
      next = 54.f * u::m;
      const auto a = circuit[i];
      const auto h = level (survey (a).ground);
      auto target = 285.f * u::m;
      meters_t back {};
      for (auto j = i + 1; j < circuit.size (); ++j) {
        back += hypot (circuit[j] - circuit[j - 1]);
        if (back > 790.f * u::m)
          break;
        const auto b = circuit[j];
        const auto span = hypot (b - a);
        if (span < target)
          continue;
        target += 135.f * u::m;
        const auto drop = h - level (survey (b).ground);
        if (abs (drop) < .045f * span || abs (drop) > .18f * span)
          continue;
        const bool forward = drop > meters_t {};
        for (float bow : { -.11f, .11f, -.06f, .06f }) {
          auto offer = bid (forward ? a : b,
                            forward ? b : a,
                            bow * proportion[one],
                            roads,
                            survey);
          if (offer.merit > meters_t {} && offer.work <= club.budget)
            bids.push_back (std::move (offer));
        }
      }
    }
    std::stable_sort (
      bids.begin (), bids.end (), [] (const Bid& a, const Bid& b) {
        return a.merit > b.merit;
      });
    for (auto& offer : bids) {
      if (club.spent + offer.work > club.budget)
        continue;
      const auto overlaps = [&] (const DownhillRun& built) {
        for (std::size_t i = 0; i < built.points.size (); i += 5)
          for (std::size_t j = 0; j < offer.run.points.size (); j += 5)
            if (hypot (torus_offset (
                  built.points[i], offer.run.points[j], period)) < 35.f * u::m)
              return true;
        return false;
      };
      if (std::ranges::any_of (club.runs, overlaps))
        continue;
      offer.run.approach = approach (offer.run, circuit, period, [&] (auto p) {
        const auto lane = roads.nearest (p);
        const auto link = roads.link (lane);
        return link && !lane.bridge && lane.kind == Road::Kind::Road &&
               abs (lane.across) <= lane.half_width &&
               access.roads[link->road].abandoned <= age_t {};
      });
      club.spent += offer.work;
      club.runs.push_back (std::move (offer.run));
    }
    return club;
  }
}
