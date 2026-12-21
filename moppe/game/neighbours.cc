#include <moppe/game/neighbours.hh>

#include <moppe/game/convivial_places.hh>
#include <moppe/game/market.hh>
#include <moppe/game/market_motion.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <tuple>

namespace moppe::game::market {
  namespace visits {
    using namespace company;
    constexpr auto reach = Neighbours::reach;
    constexpr auto flowers = 1.32f * m / s;
    constexpr auto bread = 1.12f * m / s;
    constexpr auto climb = 5.3f * s / m;
    meters_t height (const PlaceGround& land, plan_position_t p) {
      return meters_t (
        land.ground (terrain::wrap (p, land.period)).delta_from_zero ());
    }
  }

  bool Neighbours::at_seat (position_t at, plan_extent_t period) const {
    return bench &&
           length (terrain::torus_offset (
             plan (bench->at), plan (at), period)) <= .47f * u::m &&
           abs (y_of (at) - y_of (bench->at)) <= .74f * u::m;
  }

  meters_t SeatRoof::top (meters_t x) {
    const auto t = scalar_value (x / half_width);
    return height - rise * (t * t);
  }

  bool Neighbours::covered (position_t at, plan_extent_t period) const {
    if (!bench || !roof)
      return false;
    const auto q = bench->local (at, period);
    return abs (x_of (q)) < SeatRoof::half_width && z_of (q) > SeatRoof::rear &&
           z_of (q) < roof->front && y_of (q) > roof->lowest - .42f * u::m &&
           y_of (q) < SeatRoof::top (x_of (q)) - .117f * u::m;
  }

  std::optional<SeatRoof>
  shelter (const Neighbours& n, plan_extent_t period, const GroundLevel& fine) {
    using namespace visits;
    if (!n.worn || !n.bench || !fine || n.walk.points.size () < 2)
      return {};
    const auto& seat = *n.bench;
    const Track line { n.walk, n.stations, {} };
    const auto offset =
      terrain::torus_offset (plan (seat.at), line.at (n.meeting), period);
    // One 2.5 m sheet from rear to drip. Keep an open strip between
    // the lip and the passing feet even with the longest projection.
    SeatRoof hood;
    hood.front = std::min (1.81f * m, length (offset) - .88f * m);
    if (hood.front < 1.07f * m)
      return {};
    const auto level = [&] (meters_t x, meters_t z) {
      return fine (seat.ground ().world (x, z)) - y_of (seat.at);
    };
    for (int i = 0; i < 2; ++i) {
      const auto x = (i ? 1 : -1) * SeatRoof::radius;
      const auto foot = level (x, SeatRoof::post);
      if (abs (foot) > .27f * m)
        return {};
      hood.feet[i] = foot;
    }
    // A tall bank can carry the seat but leave no standing room at
    // the front. Pull back the overhang before losing it entirely.
    for (; hood.front >= 1.07f * m; hood.front -= .12f * m) {
      bool clear = true;
      // The passing feet can be a step or two below the floorboard.
      // Measure the lower end of the dry space on this slope too.
      hood.lowest = std::min (hood.feet[0], hood.feet[1]);
      for (int a : { -1, 0, 1 }) {
        const auto x = a * SeatRoof::half_width;
        for (auto z :
             { .75f * m, std::min (SeatRoof::row, hood.front), hood.front }) {
          const auto y = level (x, z);
          hood.lowest = std::min (hood.lowest, y);
          if (SeatRoof::top (x) - y < 2.08f * m)
            clear = false;
        }
      }
      if (clear)
        return hood;
    }
    return {};
  }

  const Neighbours*
  lane_by (const MarketDay* day, position_t feet, plan_extent_t period) {
    if (!day)
      return nullptr;
    auto best = 342.f * u::m;
    const Neighbours* found = nullptr;
    for (const auto& pair : day->neighbours) {
      const auto a = plan (pair.gate.at), b = plan (pair.door.at);
      const auto mid = a + terrain::torus_offset (a, b, period) / 2;
      const auto gap =
        length (terrain::torus_offset (plan (feet), mid, period));
      if (gap < best) {
        best = gap;
        found = &pair;
      }
    }
    return found;
  }

  bool arrange (Neighbours& n,
                const PlaceGround& land,
                std::optional<meters_t> meeting) {
    using namespace visits;
    auto& walk = n.walk;
    const auto& path = walk.points;
    if (path.size () < 2)
      return false;
    n.stations.assign (1, meters_t {});
    walk.distance = {};
    for (std::size_t k = 1; k < path.size (); ++k) {
      const auto step = length (path[k] - path[k - 1]);
      if (step < .01f * m)
        return false;
      walk.distance += step;
      n.stations.push_back (walk.distance);
    }
    const auto total = walk.distance;
    if (total < 18.f * m || total > 320.f * m)
      return false;

    // Integrate ascent in either direction. On rising ground two
    // neighbours can meet well below the geometric halfway point.
    Track line { walk, n.stations, {} };
    const int count = int (std::ceil (meters_value (total)));
    const auto pitch = total / count;
    // A fitted pair of standing places may be halfway between the
    // metre samples. Include that exact station in the ascent integral.
    if (meeting && !(*meeting >= 5 * pitch && *meeting <= total - 5 * pitch))
      return false;
    const int fixed =
      meeting ? int (std::lround (scalar_value (*meeting / pitch))) : -1;

    const auto station = [&] (int i) {
      return i == fixed ? *meeting : pitch * i;
    };
    std::vector<meters_t> up (count + 1), down (count + 1);
    auto previous = height (land, path.front ());
    for (int i = 1; i <= count; ++i) {
      const auto h = height (land, line.at (station (i)));
      up[i] = up[i - 1] + std::max (h - previous, meters_t {});
      down[i] = down[i - 1] + std::max (previous - h, meters_t {});
      previous = h;
    }
    auto best = 10000.f * s;
    for (int i = 5; i + 5 <= count; ++i) {
      if (meeting && i != fixed)
        continue;
      const auto at = station (i);
      const auto a = at - reach;
      const auto b = total - at - reach;
      const auto t = a / flowers + climb * up[i] + .93f * s;
      const auto u = b / bread + climb * (down.back () - down[i]) + .93f * s;
      auto cost = std::max (t, u) + .21f * abs (t - u);
      if (n.pause) {
        const auto gap = length (line.at (at) - *n.pause);
        cost += std::min (gap, 13.f * m) * (1.51f * s / m);
      }
      if (cost >= best)
        continue;
      const auto q = terrain::wrap (line.at (at), land.period);
      if (land.roads) {
        const auto lane = land.roads->nearest (q);
        if (lane.found && lane.kind == terrain::Road::Kind::Road &&
            abs (lane.across) < lane.half_width + 1.5f * m)
          continue;
      }
      const auto p = line.point (a);
      const auto z = line.point (at + reach);
      const auto rise = abs (height (land, p) - height (land, z));
      if (rise > .112f * m || length (p - z) < .99f * m)
        continue;
      // Stand where both baskets can be set down level.
      cost += rise * (28.f * s / m);
      if (cost >= best)
        continue;
      best = cost;
      n.meeting = at;
      n.leave = 8.f * s;
      n.outward = { t, u };
      n.back = { a / bread + climb * down[i] + .93f * s,
                 b / flowers + climb * (up.back () - up[i]) + .93f * s };
      n.join = n.leave + std::max (t, u);
      n.separate = n.join + 9.45f * s;
    }
    return best < 10000.f * s;
  }

  std::vector<Neighbours> neighbours (const MarketDay& day,
                                      const ConvivialPlacesPlan& built,
                                      const PlacesPlan& places,
                                      const PlaceGround& land) {
    using namespace visits;
    std::vector<Neighbours> options;
    for (const auto& plot : built.props) {
      if (plot.kind != ConvivialPropKind::Garden)
        continue;
      // The beds behind a house are private. Only a named,
      // working garden without a call on the van has a basket to spare.
      const auto match = std::ranges::find (day.doors, plot.at);
      if (match == day.doors.end ())
        continue;
      const auto id = std::size_t (match - day.doors.begin ());
      if (std::ranges::find (day.traffic.deliveries, id, &Delivery::origin) !=
          day.traffic.deliveries.end ())
        continue;
      const auto beyond = 3.74f * m * plot.scale.numerical_value_in (one);
      const SiteFrame gate { moved (plot.at, plot.forward, beyond + 1.09f * m),
                             plot.forward };
      for (std::size_t i = 0; i < places.farms.size (); ++i) {
        const auto& farm = places.farms[i];
        if (!farm.kept || farm.ruined)
          continue;
        for (const auto& b : farm.buildings) {
          if (b.kind != Building::Kind::house)
            continue;
          const SiteFrame h { b.at, b.forward };
          const auto step = h.world (displacement (-.9f * m, {}, 4.27f * m));
          const auto pos = terrain::nearest_image (step, gate.at, land.period);
          if (length (plan (pos) - plan (gate.at)) > 266.f * m)
            continue;
          Neighbours n {
            .garden = id, .farm = i, .gate = gate, .door = { pos, b.forward }
          };
          if (find_lane (n, day, built, places, land))
            options.push_back (std::move (n));
        }
      }
    }

    // One claim on each kitchen and each garden. Prefer the least
    // time away from both, including the trip with the other's load.
    std::ranges::sort (options, {}, [] (const Neighbours& n) {
      return std::tuple { 2 * n.join + n.back[0] + n.back[1],
                          n.garden,
                          n.farm };
    });
    std::vector<Neighbours> out;
    for (auto& pair : options) {
      const auto taken = [&] (const Neighbours& old) {
        return old.garden == pair.garden || old.farm == pair.farm;
      };
      if (std::ranges::none_of (out, taken))
        out.push_back (std::move (pair));
    }
    return out;
  }
}

namespace moppe::game::market {
  namespace visits {
    Receiver neighbour (const Neighbours& n,
                        int index,
                        seconds_t now,
                        const GroundLevel& ground) {
      Receiver fellow;
      auto& w = fellow.walker;
      const auto& home = index ? n.door : n.gate;
      const auto dir = index ? -1 : 1;
      const auto distance =
        index ? n.walk.distance - n.meeting - reach : n.meeting - reach;
      const auto out = std::max (n.leave, n.join - n.outward[index] - 2.f * s);
      const auto there = walk (distance, n.outward[index], now - out);
      const auto back = walk (distance, n.back[index], now - n.separate);
      const auto d = there.distance - back.distance;
      const auto station = index ? n.walk.distance - d : d;
      const Track line { n.walk, n.stations, {} };
      const auto q = line.point (station);
      auto forward = line.tangent (station);
      if (index)
        forward = -forward;
      const auto to = line.point (n.meeting + reach);
      const auto from = line.point (n.meeting - reach);
      const auto facing =
        spatial::level_dir (at_height (to, {}) - at_height (from, {}));
      const auto stop = now - n.join;
      const auto gone = now - n.separate;
      const auto home_time = gone - n.back[index];
      const auto wait = ease (distance - .85f * m, distance - .1f * m, d);
      forward =
        turn (forward, index ? -facing : facing, wait * blend_weight[one]);
      const auto pivot = ease (-1.71f * s, .16f * s, gone);
      w.heading = turn (forward, -forward, pivot * blend_weight[one]);
      w.heading =
        turn (w.heading,
              home.forward,
              ease (1.42f * s, 2.92f * s, home_time) * blend_weight[one]);
      w.stride_speed = there.speed + back.speed;
      const auto cycles =
        scalar_value ((there.distance + back.distance) / (1.405f * m));
      w.stride_phase = (cycles - std::floor (cycles)) * proportion[one];
      w.velocity = velocity (direction_value (line.tangent (station)) *
                             speed_value (there.speed - back.speed) * dir);
      const auto half = std::min (.27f * m, .21f * s * w.stride_speed);
      auto y = ground (q);
      if (half > meters_t {})
        y = .5f * y + .25f * (ground (line.point (station - half)) +
                              ground (line.point (station + half)));
      w.position = at_height (q, y);
      const auto nod = stop - (index ? 5.61f : 6.42f) * s;
      const auto incline =
        ease (-.41f * s, .03f * s, nod) * ease (.69f * s, .03f * s, nod);
      const auto look =
        ease (.81f * s, 1.96f * s, stop) * ease (4.72f * s, 3.64f * s, stop);
      w.look_pitch = (-.31f * incline - .25f * look) * inclination[u::rad];
      // The outside of the threshold. On the way home it is on
      // the left, exactly where the full basket came to rest.
      const auto origin =
        index ? n.walk.points.back () : n.walk.points.front ();
      const auto post =
        origin + plan (along (home.across (), Neighbours::hook_side));
      fellow.peg = { at_height (post, ground (post)), home.forward };
      return fellow;
    }

    SiteFrame
    carry (const Receiver& who, int hand, seconds_t lead, proportion_t phase) {
      const auto& w = who.walker;
      const auto across = spatial::left_of (w.heading);
      const auto swing = std::sin (phase.numerical_value_in (one) * 6.283185f) *
                         std::min (1.f, speed_value (w.stride_speed));
      const auto side = hand ? 1 : -1;
      const SiteFrame frame { w.position, w.heading };
      const auto held =
        frame.world (displacement (side * .399f * m,
                                   (.902f + .022f * swing) * m,
                                   (.145f + .073f * swing * side) * m));
      const auto hook = moved (who.peg.at, up, Neighbours::hook_height);
      const auto lift = ease (1.16f * s, .23f * s, lead);
      const auto at = moved (hook,
                             (held - hook) * lift +
                               along (up, .47f * m * lift * (1.f - lift)));
      return { at,
               lead > 1.16f * s
                 ? (hand ? who.peg.across () : -who.peg.across ())
                 : across };
    }
  }

  std::optional<SiteFrame>
  passing_basket (const Neighbours& n, Gift gift, seconds_t now) {
    if (now <= n.leave || (now >= n.join && now <= n.separate))
      return {};
    // Each basket continues towards the other door after the exchange.
    const int who = (gift == Gift::bread) != (now > n.separate);
    if (now >= n.separate + n.back[who])
      return {};
    const auto flat = [] (plan_position_t) { return meters_t {}; };
    const auto w = visits::neighbour (n, who, now, flat).walker;
    if (w.stride_speed <= speed_t {})
      return {};
    return SiteFrame { w.position, w.heading };
  }

  Exchange
  exchange (const Neighbours& n, seconds_t now, const GroundLevel& ground) {
    using namespace visits;
    Exchange e;
    for (int i = 0; i < 2; ++i)
      e.people[i] = neighbour (n, i, now, ground);
    const auto t = now - n.join;
    // Two baskets. Each one's giver holds it by the right, and the
    // other's left hand closes around the same handle before release.
    for (int i = 0; i < 2; ++i) {
      auto& from = e.people[i];
      auto& to = e.people[1 - i];
      auto& b = e.baskets[i];
      b.gift = i ? Gift::bread : Gift::flowers;
      const auto arrive = now - (n.separate + n.back[1 - i]);
      const auto start =
        std::max (n.leave, n.join - n.outward[i] - 2.f * s) - now;
      const auto a = carry (from, 1, start, from.walker.stride_phase);
      const auto z = carry (to, 0, arrive, to.walker.stride_phase);
      const auto take = t - (i ? 2.83f : 3.74f) * s;
      const auto offer = ease (-1.43f * s, -.26f * s, take);
      const auto accept = ease (.34f * s, 1.52f * s, take);
      // A shared reference survives the change of hands. The two
      // walkers remain an arm's length apart through the whole bow.
      const auto near = from.walker.position;
      const auto axis = spatial::left_of (from.walker.heading);
      const auto mid = moved (near, (to.walker.position - near) * .5f);
      const auto share =
        moved (mid, along (axis, .302f * m) + along (up, 1.178f * m));
      const auto giving = moved (a.at, (share - a.at) * offer);
      const auto taking = moved (share, (z.at - share) * accept);
      b.handle = { take < seconds_t {} ? giving : taking,
                   take < seconds_t {} ? a.forward : -z.forward };
      const auto grip = b.handle.at;
      const auto touch =
        ease (-.77f * s, -.26f * s, take) * ease (.94f * s, .34f * s, take);
      const auto offset = along (axis, .047f * m * touch);
      from.grip[1] = (grip - near) + offset;
      from.grasp[1] =
        (ease (1.86f * s, 1.16f * s, start) * ease (.84f * s, .27f * s, take)) *
        blend_weight[one];
      to.grip[0] = (grip - to.walker.position) - offset;
      to.grasp[0] = (ease (-.93f * s, -.21f * s, take) *
                     ease (1.62f * s, 1.16f * s, arrive)) *
                    blend_weight[one];
    }
    return e;
  }
}
