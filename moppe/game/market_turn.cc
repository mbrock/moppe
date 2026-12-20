#include <moppe/game/market_turn.hh>

#include <moppe/game/convivial_places.hh>
#include <moppe/game/market.hh>
#include <moppe/game/market_company.hh>
#include <moppe/game/market_motion.hh>
#include <moppe/game/trail_bridges.hh>
#include <moppe/mov/road_top.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game::market {
  namespace turning {
    constexpr auto m = u::m;
    constexpr auto s = u::s;
    constexpr auto half_turn = 3.14159265359f * u::rad;
    constexpr auto ease = .774f * s;
    constexpr auto lock = .83f * s;
    constexpr auto gear = 1.08f * s;
    constexpr auto pace = 1.84f * m / s;
    constexpr auto slow = 1.19f * m / s;
    struct Times {
      meters_t go, back;
      seconds_t run, reverse, total;
      explicit Times (const Turn& t)
          : go (t.radius * radians_value (t.first)),
            back (t.radius * radians_value (half_turn - t.first * 2)),
            run (go / pace + ease), reverse (back / slow + ease),
            total (2 * lock + 2 * run + 2 * gear + reverse) {}
    };
  }

  std::optional<Turn> Turn::between (spatial::PlanFrame parking,
                                     bool leaving,
                                     meters_t across,
                                     meters_t radius) {
    // At lock angle a, the displacement across the road is
    // 2R (1 - 2 cos a). The rear axle ends on the same station.
    if (radius < 4.18f * u::m || abs (across) < 1.f * u::m ||
        abs (across) > 1.59f * radius)
      return {};
    const auto c = .5f - .25f * scalar_value (abs (across) / radius);
    const auto a = cr::atan2 (std::sqrt (1.f - c * c), c) * u::rad;
    const spatial::PlanFrame opposite { parking.world (across, -wheelbase),
                                        -parking.across };
    return Turn { leaving ? parking : opposite,
                  leaving ? opposite : parking,
                  radius,
                  across < meters_t {} ? -1 : 1,
                  a };
  }

  seconds_t Turn::duration () const {
    return turning::Times (*this).total;
  }

  MotorWay::Motion Turn::drive (seconds_t elapsed) const {
    using namespace turning;
    const Times times (*this);
    const auto t = std::clamp (elapsed, seconds_t {}, times.total);
    const auto a = t - lock;
    const auto b = a - times.run - gear;
    const auto c = b - times.reverse - gear;
    const auto out = company::walk (times.go, times.run, a);
    const auto back = company::walk (times.back, times.reverse, b);
    const auto home = company::walk (times.go, times.run, c);
    const auto sweep = out.distance + back.distance + home.distance;
    const auto angle = scalar_value (sweep / radius) * u::rad;
    const auto ca = moppe::cos (angle), sa = moppe::sin (angle);
    auto x = radius * (1.f - ca);
    auto z = radius * sa;
    if (c >= seconds_t {})
      x -= radius * (4.f * moppe::cos (first));
    else if (b >= seconds_t {}) {
      x = radius * (1.f - 2.f * moppe::cos (first) + ca);
      z = radius * (2.f * moppe::sin (first) - sa);
    }
    const auto speed = out.speed - back.speed + home.speed;
    const auto d = out.distance - back.distance + home.distance;
    const auto start = company::ease (seconds_t {}, lock, t);
    const auto turn = company::ease (-gear, seconds_t {}, b);
    const auto shift = company::ease (-gear, seconds_t {}, c);
    const auto end = company::ease (times.total - lock, times.total, t);
    const auto wheel =
      (start - 2.f * turn + 2.f * shift - end) *
      cr::atan2 (meters_value (wheelbase), meters_value (radius)) * u::rad;
    spatial::PlanFrame frame = from;
    if (c >= times.run)
      frame = to;
    else if (a > seconds_t {}) {
      frame.at = from.world (side * (x + axle * sa), z + axle * (ca - 1.f));
      frame.across = direction_of (along (from.across, ca * m) -
                                   along (from.forward (), side * sa * m));
    }
    return { frame,
             d,
             speed,
             -side * wheel,
             side * abs (speed) * scalar_value (axle / radius) };
  }

  MotorWay::Motion Homeward::drive (seconds_t now) const {
    const auto elapsed = now - depart;
    if (elapsed < leaving.duration ())
      return leaving.drive (elapsed);
    const auto t = elapsed - leaving.duration ();
    const auto end = road.track.back ().time;
    const auto d = leaving.drive (leaving.duration ()).along;
    if (t <= end) {
      auto pose = road.drive (t);
      pose.along += d;
      return pose;
    }
    auto pose = parking.drive (now >= arrive ? parking.duration () : t - end);
    pose.along += d + road.track.back ().along;
    return pose;
  }

  Haul::Leg Haul::leg (const Run& service, seconds_t now) const {
    const auto alight = unload.back + 8.f * u::s;
    if (homeward && now >= alight + 1.f * u::s)
      return { unload,
               load,
               homeward->depart,
               homeward->arrive,
               homeward->arrive + 12.f * u::s,
               homeward->leaving.duration (),
               homeward->parking.duration () };
    return { load, unload, service.depart, service.arrive, alight };
  }

  MotorWay::Motion Haul::at (const Run& service, seconds_t now) const {
    if (!homeward || now < homeward->depart)
      return road.drive (now - service.depart);
    auto pose = homeward->drive (now);
    pose.along += road.track.back ().along;
    return pose;
  }

  namespace turning {
    // Work in one continuous image of this junction. Test the actual
    // envelope of the hall, rather than a circle around its first post.
    struct Apron {
      const PlaceGround& land;
      const PlacesPlan& places;
      Levels level;
      std::vector<std::pair<plan_position_t, meters_t>> posts;
      std::vector<spatial::Footprint> halls;

      Apron (plan_position_t origin,
             const MarketDay& day,
             const ConvivialPlacesPlan& built,
             const PlacesPlan& layout,
             const PlaceGround& ground,
             const Survey& survey)
          : land (ground), places (layout), level (survey (origin)) {
        const auto reserve = [&] (plan_position_t at, meters_t radius) {
          auto q = terrain::nearest_image (at, origin, land.period);
          if (length (q - origin) < 16.f * m + radius)
            posts.emplace_back (q, radius + .18f * m);
        };
        for (const auto& k : built.props)
          reserve (plan (k.at), k.clearing_radius);
        for (const auto& farm : places.farms)
          for (const auto& b : farm.buildings)
            reserve (plan (b.at),
                     length (plan_value (footing_half_size (b.kind))) * m);
        for (const auto& port : day.ports)
          reserve (port.walk.post, .22f * m);
        for (const auto& p : day.suppers)
          if (p.cupboard)
            reserve (plan (p.cupboard->shelf.at), 1.12f * m);
        for (const auto& h : day.halls) {
          if (h.bay.bents.empty ())
            continue;
          auto axis = h.frame.ground ();
          const auto mid = (h.bay.front + h.bay.back ()) / 2;
          axis.at =
            terrain::nearest_image (axis.world ({}, mid), origin, land.period);
          if (length (axis.at - origin) < 22.f * m)
            halls.push_back ({ axis,
                               h.bay.span + .74f * m,
                               h.bay.front - h.bay.back () + .74f * m });
        }
      }

      bool fits (const Turn& arc) const {
        std::array<meters_t, 4> last {};
        const int steps =
          int (std::ceil (scalar_value (arc.duration () / (.135f * s))));
        for (int i = 0; i <= steps; ++i) {
          const auto frame =
            arc.drive (arc.duration () * (float (i) / steps)).frame;
          const spatial::Footprint truck { frame, 2.1f * m, 5.12f * m };
          for (const auto& [p, r] : posts)
            if (truck.distance_squared (p) < r * r)
              return false;
          for (const auto& hall : halls)
            if (truck.overlaps (hall))
              return false;
          std::array<meters_t, 4> tyres;
          for (int j = 0; j < 4; ++j) {
            const auto q =
              terrain::wrap (frame.world ((j < 2 ? -.78f : .78f) * m,
                                          (j % 2 ? Turn::axle : -Turn::axle)),
                             land.period);
            const auto h = mov::road_top (land.roads, q, level (q).surface);
            if (h < land.water (q).delta_from_zero () + .16f * m ||
                (i && abs (last[j] - h) > .17f * m) ||
                (places.footbridges && places.footbridges->floor (q)))
              return false;
            tyres[j] = h;
          }
          // Limit twist independently from the pitch and roll.
          const auto& [a, b, c, d] = tyres;
          if (abs ((a + d) - (b + c)) > .45f * m ||
              std::max (abs (a - b), abs (c - d)) > .56f * m ||
              std::max (abs (a - c), abs (b - d)) > .34f * m)
            return false;
          last = tyres;
        }
        return true;
      }
    };
  }

  std::optional<Homeward> plan_return (const Haul& job,
                                       const MarketDay& day,
                                       const terrain::RouteGraph& graph,
                                       const ConvivialPlacesPlan& built,
                                       const PlacesPlan& places,
                                       const PlaceGround& land,
                                       const Survey& survey) {
    using namespace turning;
    const auto& run = day.traffic.runs[job.run];
    const auto duration = run.arrive - run.depart;
    const auto earliest = job.unload.back + 120.f * s;
    if (earliest + duration >= round_time)
      return {};
    const auto route = trace_run (run, day.traffic, graph);
    if (!route)
      return {};
    const auto span = route->route.back ().along;
    const auto turn = [&] (const Kerb& p, bool leaving) -> std::optional<Turn> {
      const Apron apron (p.frame.at, day, built, places, land, survey);
      auto centre = route->bearing (leaving ? span - p.inset : p.inset);
      const auto offset = x_of (centre.local (p.frame.at));
      for (auto radius : { 5.36f, 4.87f, 4.39f, 4.21f })
        for (auto lane : { .976f, .0f, 1.56f }) {
          auto arc =
            Turn::between (p.frame, leaving, lane * m - offset, radius * m);
          if (arc && apron.fits (*arc))
            return arc;
        }
      return {};
    };
    const auto leaving = turn (job.unload.parking, true);
    if (!leaving)
      return {};
    const auto parking = turn (job.load.parking, false);
    if (!parking)
      return {};
    Alignment back;
    for (auto i = route->route.rbegin (); i != route->route.rend (); ++i)
      back.route.push_back ({ i->at, span - i->along, i->pace });
    auto road =
      back.join ({ leaving->to, job.unload.parking.inset + Turn::wheelbase },
                 { parking->from, job.load.parking.inset - Turn::wheelbase },
                 duration);
    if (!road)
      return {};
    const auto travel = leaving->duration () + duration + parking->duration ();
    const auto latest = round_time - travel - 45.f * s;
    if (latest < earliest)
      return {};
    // Allow time to eat and walk back, when the road home permits.
    auto depart = earliest;
    for (const auto& p : day.suppers)
      if (p.hall == job.unload.hall)
        depart = std::max (
          depart, p.home + 90.f * s + p.walk.distance / (1.37f * m / s));
    depart = std::min (depart, latest);
    return Homeward {
      *leaving, *parking, std::move (*road), depart, depart + travel
    };
  }
}
