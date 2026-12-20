#include <moppe/game/market_motor.hh>

#include <moppe/game/frame_view.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game::market {
  namespace motor {
    constexpr auto m = u::m;
    constexpr auto s = u::s;
    constexpr auto tyre = .4f * m;
    constexpr auto axle = 1.48f * m;
    constexpr auto track_half = .78f * m;
    constexpr auto pace = m / s;

    template <class Points>
    auto upper (const Points& path, meters_t d) {
      return std::ranges::upper_bound (
        path, d, {}, [] (const auto& p) { return p.along; });
    }

    template <class Points>
    plan_position_t point (const Points& path, meters_t d) {
      if (d <= meters_t {})
        return path.front ().at;
      if (d >= path.back ().along)
        return path.back ().at;
      const auto b = upper (path, d);
      const auto& a = *std::prev (b);
      const auto f = scalar_value ((d - a.along) / (b->along - a.along));
      return a.at + (b->at - a.at) * f;
    }

    template <class Points>
    plan_direction_t tangent (const Points& path, meters_t d) {
      const auto q = std::clamp (d, meters_t {}, path.back ().along);
      const auto v = point (path, q + 2.45f * m) - point (path, q - 2.45f * m);
      if (length (v) > .01f * m)
        return direction_of (v);
      const auto b = std::min (upper (path, q), path.end () - 1);
      return direction_of (b->at - (b - 1)->at);
    }

    direction_t lift (plan_direction_t heading, meters_t rise, meters_t run) {
      const auto d = along (heading, run);
      return direction_of (displacement (x_of (d), rise, z_of (d)));
    }

    // The parking place has to be parallel to the end of the way.
    // Hold that line for the wheelbase, then ease onto the road.
    plan_position_t blend (plan_position_t on_road,
                           const Kerb& kerb,
                           meters_t offset,
                           meters_t run) {
      const auto w = std::clamp (
        scalar_value ((abs (offset) - 3.1f * m) / (run - 3.1f * m)), 0.f, 1.f);
      const auto q = kerb.frame.world ({}, offset);
      return q + (on_road - q) * (w * w * (3.f - 2.f * w));
    }
  }

  std::optional<Alignment>
  trace_run (const Run& run, const Day& day, const terrain::RouteGraph& graph) {
    if (run.cargo.empty () || run.arrive <= run.depart)
      return {};
    Alignment result;
    auto& line = result.route;
    const auto& f = run.cargo.front ();
    if (f.delivery >= day.deliveries.size ())
      return {};
    const auto& legs = day.deliveries[f.delivery].legs;
    if (f.end > legs.size ())
      return {};
    auto node = run.from;
    for (auto k = f.first; k < f.end; ++k) {
      const auto& leg = legs[k];
      if (leg.by != Carrier::van || leg.from != node ||
          leg.way >= graph.ways.size () || leg.finish <= leg.start)
        return {};
      const auto& w = graph.ways[leg.way];
      const bool rev = w.from != node;
      if (w.points.size () < 2 || w.abandoned > age_t {} ||
          (rev ? w.to : w.from) != node || (rev ? w.from : w.to) != leg.to ||
          w.length <= meters_t {})
        return {};
      const auto speed = w.length / (leg.finish - leg.start);
      for (std::size_t j = 0; j < w.points.size (); ++j) {
        auto p = w.points[rev ? w.points.size () - 1 - j : j];
        meters_t along {};
        if (!line.empty ()) {
          const auto& prev = line.back ();
          p = terrain::nearest_image (p, prev.at, graph.period);
          const auto gap = length (p - prev.at);
          if (!j && gap > 4.f * u::m)
            return {};
          if (gap < .045f * u::m)
            continue;
          along = prev.along + gap;
        }
        line.push_back ({ p, along, speed });
      }
      node = leg.to;
    }
    if (node != run.to || line.size () < 2 || line.back ().along < 80.f * u::m)
      return {};
    return result;
  }

  plan_position_t Alignment::point (meters_t along) const {
    return motor::point (route, along);
  }
  spatial::PlanFrame Alignment::bearing (meters_t along) const {
    return { point (along), spatial::left_of (motor::tangent (route, along)) };
  }

  Kerb Alignment::lay_by (bool arrival, meters_t inset, meters_t side) const {
    auto frame = bearing (arrival ? route.back ().along - inset : inset);
    frame.at = frame.world (side, {});
    return { frame, inset };
  }

  std::optional<MotorWay>
  Alignment::join (Kerb start, Kerb end, seconds_t duration) const {
    using namespace motor;
    MotorWay out;
    auto& path = out.track;
    if (route.size () < 2 || duration <= seconds_t {})
      return {};
    const auto span = route.back ().along - start.inset - end.inset;
    if (span < 34.f * m)
      return {};
    const auto ramp = std::min (span / 2, 19.f * m);
    const int steps = int (std::ceil (scalar_value (span / (2.1f * m))));
    for (int i = 0; i <= steps; ++i) {
      const auto t = span * (float (i) / steps);
      const auto d = start.inset + t;
      const auto ref = std::min (upper (route, d), route.end () - 1);
      auto frame = bearing (d);
      // The van cuts a round corner within the formation. On a
      // narrow track it keeps closer to the centre line.
      auto offset =
        (point (d - 4.65f * m) - frame.at) + (point (d + 4.65f * m) - frame.at);
      const auto lane = ref->pace < 6.f * pace ? .22f * m : .976f * m;
      auto p = frame.world (-lane, {}) + offset * .233f;
      if (t <= ramp)
        p = blend (p, start, t, ramp);
      if (span - t <= ramp)
        p = blend (p, end, t - span, ramp);
      meters_t along {};
      if (!path.empty ()) {
        const auto seg = length (p - path.back ().at);
        if (seg < .23f * m || seg > 4.8f * m)
          return {};
        along = path.back ().along + seg;
      }
      path.push_back ({ p, along, ref->pace, {} });
    }

    // Lateral acceleration limits speed through each turn. Work
    // backwards to find the braking points, then forwards to put
    // a bound on acceleration out of each bend and up from rest.
    path.front ().speed = path.back ().speed = {};
    for (std::size_t i = 1; i + 1 < path.size (); ++i) {
      auto& p = path[i];
      const auto a = direction_of (p.at - path[i - 1].at);
      const auto b = direction_of (path[i + 1].at - p.at);
      const auto bend = length (plan_value (a) - plan_value (b));
      if (bend <= .001f)
        continue;
      const auto radius =
        (path[i + 1].along - path[i - 1].along) / (2.f * bend);
      p.speed = std::min (p.speed, speed_t (sqrt (3.3f * m / s / s * radius)));
    }
    auto limit = [] (const auto& a, auto& b, auto acceleration) {
      const speed_t v =
        sqrt (a.speed * a.speed + 2.f * acceleration * abs (b.along - a.along));
      b.speed = std::min (b.speed, v);
    };
    for (auto i = path.size () - 1; i > 0; --i)
      limit (path[i], path[i - 1], 2.85f * m / s / s);
    for (std::size_t i = 1; i < path.size (); ++i) {
      const auto& a = path[i - 1];
      auto& b = path[i];
      limit (a, b, 1.56f * m / s / s);
      b.time = a.time + 2.f * (b.along - a.along) / (a.speed + b.speed);
    }
    const auto rate = scalar_value (path.back ().time / duration);
    if (rate > 1.35f || rate < .65f)
      return {};
    for (auto& p : path) {
      p.time /= rate;
      p.speed *= rate;
    }
    path.back ().time = duration;
    return out;
  }

  MotorWay::Motion MotorWay::drive (seconds_t elapsed) const {
    using namespace motor;
    const auto t = std::clamp (elapsed, seconds_t {}, track.back ().time);
    const auto b =
      std::min (track.end () - 1,
                std::ranges::upper_bound (track, t, {}, &Station::time));
    const auto& a = *std::prev (b);
    const auto dt = t - a.time;
    const auto f = scalar_value (dt / (b->time - a.time));
    const speed_t speed = a.speed + (b->speed - a.speed) * f;
    // Integrate the linear speed between the two stations. Use the
    // exact arc at either end, even on a forty minute service.
    const auto d =
      a.along + (b->along - a.along) *
                  (f * scalar_value ((a.speed + speed) / (a.speed + b->speed)));
    const auto head = tangent (track, d);
    const auto lo = plan_value (tangent (track, d - axle));
    const auto hi = plan_value (tangent (track, d + axle));
    const auto turn = lo.z () * hi.x () - lo.x () * hi.z ();
    return { { point (track, d), spatial::left_of (head) },
             d,
             speed,
             -std::atan (turn) * u::rad };
  }

  CarPose MotorWay::Motion::pose (
    const std::function<meters_t (plan_position_t)>& floor) const {
    using namespace motor;
    std::array<meters_t, 4> levels;
    for (int i = 0; i < 4; i++)
      levels[i] = floor (
        frame.world (i % 2 ? -track_half : track_half, i < 2 ? axle : -axle));
    const auto& [fl, fr, rl, rr] = levels;
    const auto centre = (fl + fr + rl + rr) / 4;
    const auto pitch = (fl + fr - rl - rr) / 4;
    const auto bank = (fl - fr + rl - rr) / 4;
    const auto forward = lift (frame.forward (), pitch, axle);
    const auto left = lift (frame.across, bank, track_half);
    CarPose car;
    car.position = at_height (frame.at, centre + tyre);
    car.forward = forward;
    car.up = unit_direction (
      normalized (cross (direction_value (forward), direction_value (left))));
    car.steer = steer;
    car.wheel_spin = std::fmod (scalar_value (along / tyre), PI2) * u::rad;
    car.velocity = velocity (direction_value (forward) * speed_value (speed) +
                             direction_value (left) * speed_value (lateral));
    for (int i = 0; i < 4; i++)
      car.wheel_drop[i] =
        centre + (i % 2 ? -bank : bank) + (i < 2 ? pitch : -pitch) - levels[i];
    return car;
  }
}
