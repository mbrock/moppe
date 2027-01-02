#include <moppe/correct_math.hh>
#include <moppe/parallel.hh>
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

    struct Shape {
      meters_t deck;
      meters_t toe;
      meters_t dip {};
      int scoops = 1;
      meters_t step {};
    };

    // Tabletop, double and triple. Shorten the gaps on the slower
    // uphill traverse and lead with a raised landing.
    constexpr Shape descent[] = {
      { 10.f * u::m, 26.f * u::m },
      { 10.f * u::m, 26.f * u::m, .85f * u::m },
      { 12.f * u::m, 26.f * u::m, .46f * u::m, 2 }
    };
    constexpr Shape climb[] = {
      { 6.f * u::m, 20.f * u::m, .46f * u::m, 1, .28f * u::m },
      { 6.f * u::m, 20.f * u::m },
      { 6.f * u::m, 20.f * u::m, .46f * u::m }
    };

    // Keep a rollable spine between the crests. A faster rider can
    // clear the scoops and meet the long downslope on the last crest.
    meters_t mound (meters_t s, meters_t height, Shape shape) {
      if (s < -12.f * u::m || s >= shape.toe)
        return {};
      if (s <= meters_t {}) {
        const auto t = (s + 12.f * u::m) / (12.f * u::m);
        return height * t * t;
      }
      if (s < shape.deck) {
        const auto t = float (s / shape.deck);
        const auto wave = cr::sin (shape.scoops * PI * t);
        return height + shape.step * t - shape.dip * wave * wave;
      }
      const auto t = (s - shape.deck) / (shape.toe - shape.deck);
      return (height + shape.step) * (1.f - t * t * (3.f - 2.f * t));
    }

    // Test the launch against this particular hillside. A ballistic
    // point rider must clear the deck and find the back slope before
    // the next bend. The actual rider still has two sprung wheels.
    std::optional<DownhillRun::Jump> flight (const DownhillRun& run,
                                             std::size_t lip,
                                             meters_t height,
                                             Shape shape,
                                             speed_t entry) {
      const auto speed =
        mp_units::sqrt (entry * entry - 2.f * standard_gravity * height);
      const auto at = [&] (std::size_t i) {
        return level (run.heights[i]) +
               mound ((float (i) - float (lip)) * pitch, height, shape);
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
        if (k < lip + 4 || k > lip + 12 ||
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

    void shape_jumps (DownhillRun& run, int start, int steps, bool uphill) {
      // Leave both hairpins clear. Put a rhythm section on the way
      // out of each, followed by a succession of bigger flights.
      for (int i = 0; i < (uphill ? 24 : 18); ++i) {
        const auto wave = cr::sin (PI * i / (uphill ? 4.f : 6.f));
        run.heights[start + (uphill ? 5 : 13) + i] +=
          (uphill ? .32f : .58f) * u::m * wave * wave;
      }
      const auto& sequence = uphill ? climb : descent;
      const auto n = start + steps;
      for (int i = start + 36, index = 0; i + 21 < n; ++index) {
        const auto shape = sequence[index % std::size (sequence)];
        // The bike loses speed on the climb and coming out of the grid.
        const speed_t entry = (uphill               ? 14.f
                               : run.jumps.empty () ? 16.f
                                                    : 17.f) *
                              u::m / u::s;
        std::optional<DownhillRun::Jump> best;
        meters_t lift {};
        for (auto h : { 2.3f * u::m, 2.05f * u::m, 1.8f * u::m }) {
          for (auto k = i; k < i + 7 && k + 21 < n; ++k) {
            const auto jump = flight (run, k, h, shape, entry);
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
          i += 7;
          continue;
        }
        const auto lip = best->lip;
        for (auto k = lip - 6; k <= lip + 13; ++k)
          run.heights[k] +=
            mound ((float (k) - float (lip)) * pitch, lift, shape);
        run.jumps.push_back (*best);
        i = lip + 29;
      }
    }

    // A pair of winding traverses joined by tangent half circles.
    // Only the upper fork needs to meet the club's approach trail.
    Bid bid (plan_position_t a,
             plan_position_t b,
             proportion_t bow,
             const RoadSurface& roads,
             const Survey& survey,
             bool rally = false) {
      const auto chord = b - a;
      const auto span = hypot (chord);
      const auto side =
        direction_of (plan_displacement (-z_of (chord), x_of (chord)));
      const auto forward = direction_of (chord);
      const auto radius = (bow > proportion_t {} ? 1.f : -1.f) * 43.f * u::m;
      const int leg = int (std::round (float (span / pitch)));
      const int turn = int (std::round (float (PI * abs (radius) / pitch)));
      const int half = leg + turn;
      const int steps = 2 * half;
      Bid offer;
      auto& run = offer.run;
      run.rally = rally;
      if (rally)
        run.half_width = 4.8f * u::m;
      std::vector<meters_t> field;
      for (int i = 0; i < steps; ++i) {
        const auto j = i % half;
        const auto sign = i < half ? 1.f : -1.f;
        auto p = i < half ? a : b + along (side, 2.f * radius);
        if (j < leg) {
          const auto t = float (j) / leg;
          const auto wave = cr::sin (PI * t);
          const auto bend = wave * wave * cr::sin (2.f * PI * t);
          p += chord * (sign * t) +
               along (side, span * bow.numerical_value_in (one) * bend);
        } else {
          const auto angle = PI * float (j - leg) / turn;
          p += chord * sign +
               along (forward, sign * abs (radius) * cr::sin (angle)) +
               along (side, sign * radius * (1.f - cr::cos (angle)));
        }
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
      run.length += hypot (a - run.points.back ());
      // Smooth through the seam as well as over survey cell boundaries.
      auto profile = field;
      for (int pass = 0; pass < 24; ++pass) {
        const auto prev = profile;
        for (int i = 0; i < steps; ++i)
          profile[i] = .25f * (prev[(i + steps - 1) % steps] + 2.f * prev[i] +
                               prev[(i + 1) % steps]);
      }
      for (int i = 0; i < steps; ++i) {
        if (abs (profile[i] - field[i]) > 1.5f * u::m ||
            abs (profile[i] - profile[(i + 1) % steps]) > .24f * pitch)
          return {};
        run.heights.push_back (surface_elevation_point (profile[i]));
      }
      const auto drop = field.front () - field[leg];
      if (rally) {
        // A rolling crest on each straight, with level entries and exits.
        for (int base : { 0, half })
          for (int k = -12; k <= 12; ++k)
            run.heights[base + leg / 3 + k] +=
              .37f * (1.f + cr::cos (PI * k / 12.f)) * u::m;
      } else {
        shape_jumps (run, 0, leg, false);
        const auto down = run.jumps.size ();
        shape_jumps (run, half, leg, true);
        if (down < 3 || run.jumps.size () - down < 3)
          return {};
      }

      // Source fill locally. Lower the bed by the mean thickness of
      // the proposed jumps, up to 25 cm of recoverable mineral soil.
      // Ease back to the untouched surface at each end.
      meters_t sum {};
      for (int i = 0; i < steps; ++i)
        sum += level (run.heights[i]) - field[i];
      const auto scrape =
        std::clamp (sum / float (steps - 12), meters_t {}, .25f * u::m);
      for (int i = 0; i < steps; ++i)
        run.heights[i] -= scrape * (std::min ({ i, steps - i, 12 }) / 12.f);

      // Price the full bench, including its high edge. Three strips
      // distinguish sidehill cut from fill even on a level centreline.
      for (int i = 0; i < steps; ++i) {
        const auto point = [&] (int offset) {
          return run.points[(i + steps + offset) % steps];
        };
        const auto d = point (1) - point (-1);
        const auto side = plan_displacement (-z_of (d), x_of (d)) *
                          float (run.half_width / hypot (d));
        // Bank for half the lateral acceleration of the turn at
        // riding speed. The tyres supply the rest. Read an arc, not
        // two short edges whose rounding would shake the suspension.
        const auto in = point (0) - point (-5);
        const auto out = point (5) - point (0);
        const auto sine = (x_of (in) * z_of (out) - z_of (in) * x_of (out)) /
                          (hypot (in) * hypot (out));
        constexpr auto speed = 17.f * u::m / u::s;
        const auto lean = -sine * speed * speed /
                          (standard_gravity * (hypot (in) + hypot (out)));
        // Reverse camber on the gentler return weave. Build up the
        // outside wall on the two full-speed hairpins.
        const auto bank =
          rally ? std::clamp (lean.numerical_value_in (one), -.12f, .12f)
                : std::clamp (lean.numerical_value_in (one), -.26f, .26f) *
                    (i > half + 5 && i < half + leg - 5 ? -.32f : 1.f);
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
          if (delta > 4.f * u::m || delta < -2.5f * u::m)
            return {};
          const auto volume = delta * area * (sign ? .25f : .5f);
          run.fill += std::max (volume, cubic_meters_t {});
          run.cut += std::max (-volume, cubic_meters_t {});
        }
      }
      run.points.push_back (a);
      run.heights.push_back (run.heights.front ());
      run.outslope.push_back (run.outslope.front ());
      // Reuse excavated soil first. Trucking in borrow costs twice as
      // much as shifting local earth. Charge for clearing and upkeep.
      offer.work = run.cut + run.fill +
                   std::max (run.fill - run.cut, cubic_meters_t {}) +
                   run.length * (.35f * u::m * u::m);
      offer.merit = drop + float (run.jumps.size ()) * 6.f * u::m -
                    offer.work / (140.f * u::m * u::m);
      if (rally)
        offer.merit = span - offer.work / (100.f * u::m * u::m);
      return offer;
    }

    // The starting fork lies on the formed loop. Walk it outwards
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
                            const downhill::Survey& survey,
                            bool include_rally) {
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
    club.budget = (14500.f + 1000.f * std::min (traffic, 18u)) * cube;
    struct Proposal {
      plan_position_t a, b;
      proportion_t bow;
      bool rally;
    };
    std::vector<Proposal> proposals, gentle;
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
        if (back > 650.f * u::m)
          break;
        const auto b = circuit[j];
        const auto span = hypot (b - a);
        if (span < target)
          continue;
        target += 135.f * u::m;
        const auto drop = h - level (survey (b).ground);
        if (include_rally && abs (drop) < .14f * span) {
          for (const auto bend :
               { -.065f * proportion[one], .065f * proportion[one] }) {
            proposals.push_back ({ a, b, bend, true });
          }
        }
        if (abs (drop) < .01f * span || abs (drop) > .18f * span)
          continue;
        auto& sites = abs (drop) < .045f * span ? gentle : proposals;
        const bool forward = drop > meters_t {};
        for (float bow : { -.055f, .055f, -.032f, .032f }) {
          sites.push_back (
            { forward ? a : b, forward ? b : a, bow * proportion[one], false });
        }
      }
    }
    std::vector<Bid> bids, stages;
    const auto price = [&] (std::span<const Proposal> sites) {
      std::vector<Bid> offers (sites.size ());
      parallel_chunks (
        offers.size (), 8, [&] (std::size_t begin, std::size_t end) {
          for (auto i = begin; i < end; ++i) {
            const auto& p = sites[i];
            offers[i] = bid (p.a, p.b, p.bow, roads, survey, p.rally);
          }
        });
      for (auto& offer : offers)
        if (offer.merit > meters_t {} &&
            (offer.run.rally || offer.work <= club.budget))
          (offer.run.rally ? stages : bids).push_back (std::move (offer));
    };
    price (proposals);
    // Keep established courses. On low coastal ground a gentler descent
    // can still pass the same flight, earthwork and clearance tests.
    const bool fallback = bids.empty ();
    if (fallback)
      price (gentle);
    std::stable_sort (
      bids.begin (), bids.end (), [] (const Bid& a, const Bid& b) {
        return a.merit > b.merit;
      });
    // Give the existing bike courses first choice of land.
    std::stable_sort (stages.begin (), stages.end (), [] (auto& a, auto& b) {
      return a.merit > b.merit;
    });
    const auto first_stage = bids.size ();
    for (auto& stage : stages)
      bids.push_back (std::move (stage));
    for (auto& offer : bids) {
      if (!offer.run.rally && club.spent + offer.work > club.budget)
        continue;
      const auto overlaps = [&] (const DownhillRun& built) {
        for (std::size_t i = 0; i < built.points.size (); i += 5)
          for (std::size_t j = 0; j < offer.run.points.size (); j += 5)
            if (hypot (torus_offset (
                  built.points[i], offer.run.points[j], period)) < 35.f * u::m)
              return true;
        return false;
      };
      // A new lowland loop must not displace the existing rally.
      if (fallback && !offer.run.rally && first_stage < bids.size () &&
          overlaps (bids[first_stage].run))
        continue;
      if (std::ranges::any_of (club.runs, overlaps))
        continue;
      offer.run.approach = approach (offer.run, circuit, period, [&] (auto p) {
        const auto lane = roads.nearest (p);
        const auto link = roads.link (lane);
        return link && !lane.bridge && lane.kind == Road::Kind::Road &&
               abs (lane.across) <= lane.half_width &&
               access.roads[link->road].abandoned <= age_t {};
      });
      if (offer.run.rally)
        club.budget += offer.work;
      club.spent += offer.work;
      club.runs.push_back (std::move (offer.run));
      if (club.runs.back ().rally)
        break;
    }
    return club;
  }
}
