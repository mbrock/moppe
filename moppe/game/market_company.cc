#include <moppe/game/market_company.hh>

#include <moppe/game/market.hh>
#include <moppe/game/market_driver.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game::market {
  seconds_t phase (play_time_t clock) {
    const auto t = seconds_into_play (clock);
    if (!std::isfinite (t))
      return {};
    const auto period = double (seconds_value (round_time));
    return float (t - period * std::floor (t / period)) * u::s;
  }

  namespace company {
    using spatial::moved;
    constexpr auto m = u::m;
    constexpr auto s = u::s;
    const auto up = unit_direction (Vec3 (0, 1, 0));

    template <typename Q>
    auto ease (Q a, Q b, Q x) {
      auto f = std::clamp (scalar_value ((x - a) / (b - a)), 0.f, 1.f);
      return f * f * (3.f - 2.f * f);
    }

    direction_t turn (direction_t a, direction_t b, blend_weight_t weight) {
      const auto& d = direction_value (a);
      const auto& z = direction_value (b);
      const auto angle =
        std::atan2 (d[2] * z[0] - d[0] * z[2], d[0] * z[0] + d[2] * z[2]);
      const auto sweep = angle * weight.numerical_value_in (one);
      return unit_direction (d * std::cos (sweep) +
                             direction_value (spatial::left_of (a)) *
                               std::sin (sweep));
    }

    struct Progress {
      meters_t distance {};
      speed_t speed {};
    };
    Progress walk (meters_t length, seconds_t duration, seconds_t elapsed) {
      // A moment to get the load up to pace. Integrating the speed
      // exactly puts the feet at the bench on the scheduled beat.
      const auto edge = std::min (.91f * s, duration / 3);
      const auto peak = length / (duration - edge);
      const auto t = std::clamp (elapsed, seconds_t {}, duration);
      const auto ramp = std::min ({ t, duration - t, edge });
      const auto fraction = scalar_value (ramp / edge);
      const auto area = .5f * ramp * fraction;
      const auto into = t < edge ? area
                                 : (t > duration - edge ? duration - edge - area
                                                        : t - edge / 2);
      return { std::clamp (meters_t (peak * into), meters_t {}, length),
               peak * fraction };
    }

    struct Track {
      const SiteTrail& walk;
      const std::vector<meters_t>& stations;
      direction_t facing;
      plan_position_t at (meters_t d) const {
        const auto& path = walk.points;
        if (d <= meters_t {})
          return path.front ();
        if (d >= walk.distance)
          return path.back ();
        const auto& t = stations;
        const auto k =
          std::size_t (std::ranges::upper_bound (t, d) - t.begin ());
        auto a = path[k - 1], z = path[k];
        return a + (z - a) * scalar_value ((d - t[k - 1]) / (t[k] - t[k - 1]));
      }
      plan_position_t point (meters_t d) const {
        // Round the kink within a boot's width. Use a short chord
        // for the turn so shoulders start to follow before the feet.
        const auto r =
          std::clamp (std::min (d, walk.distance - d), meters_t {}, .416f * m);
        const auto here = at (d);
        return here + ((at (d - r) - here) + (at (d + r) - here)) * .25f;
      }
      direction_t tangent (meters_t d) const {
        const auto a = at (d - .51f * m), b = at (d + .55f * m);
        return spatial::level_dir (at_height (b, {}) - at_height (a, {}));
      }
      direction_t heading (meters_t d) const {
        auto h = tangent (d);
        return turn (
          h,
          facing,
          ease (walk.distance - .89f * m, walk.distance - .05f * m, d) *
            blend_weight[one]);
      }
    };

    // The crateful rises between the forearms. Fingers slip under
    // the two rails, then follow the box until its feet bear weight.
    void handle (Visit& pose,
                 const Errand& e,
                 seconds_t now,
                 plan_extent_t period,
                 const GroundLevel& ground) {
      auto& w = pose.walker;
      const auto shelf = terrain::nearest_image (e.shelf, w.position, period);
      if (now >= e.depart) {
        pose.support = Support::freight;
        return;
      }
      if (now >= e.arrive + 1.24f * s) {
        pose.support = Support::table;
        pose.box = SiteFrame { shelf, e.facing };
        return;
      }

      const auto lift = ease (e.leave - 1.42f * s, e.leave - .26f * s, now);
      const auto set = ease (e.arrive - .25f * s, e.arrive + .79f * s, now);
      const auto pace = std::min (1.f, speed_value (w.stride_speed));
      const auto breath =
        (.012f * pace *
         std::sin (12.56637f * w.stride_phase.numerical_value_in (one))) *
        m;
      const auto held = moved (
        moved (w.position, w.heading, .407f * m), up, .879f * m + breath);
      auto at = held;
      if (lift < 1.f) {
        const auto low = moved (w.position, w.heading, .417f * m);
        const auto home = at_height (
          plan (low), pose.on_deck ? e.deck_height : ground (plan (low)));
        at = moved (home, displacement_t (held - home) * lift);
      }
      if (set > 0.f)
        at = moved (held, displacement_t (shelf - held) * set);
      const auto direction =
        turn (w.heading, e.facing, set * blend_weight[one]);
      pose.box = SiteFrame { at, direction };
      pose.support = lift == 0.f  ? Support::source
                     : set == 1.f ? Support::table
                                  : Support::hands;
      if (now < e.leave - 1.97f * s)
        return;

      const auto reach = ease (e.leave - 1.97f * s, e.leave - 1.42f * s, now) *
                         ease (e.arrive + 1.24f * s, e.arrive + .79f * s, now);
      const auto grip =
        displacement_t (at - w.position) + along (up, .191f * m);
      const auto rest = along (up, .934f * m) + along (w.heading, .19f * m);
      w.lift = WalkerPose::Lift { .centre = rest + (grip - rest) * reach,
                                  .span = (.235f + .038f * reach) * m };
    }
  }

  Visit visit (const MarketDay& day,
               const Errand& e,
               seconds_t now,
               plan_extent_t period,
               const GroundLevel& ground) {
    using namespace company;
    Visit pose;
    auto& w = pose.walker;
    const auto& hall = day.halls[e.hall];
    const auto length = e.walk.distance;
    const Track line { e.walk, e.stations, e.facing };
    const auto outward = walk (length, e.arrive - e.leave, now - e.leave);
    // Stand clear of the second place. Wait for a supplier who is
    // booked on our departure. Their actual arrival sets our return.
    const Errand* friend_at = nullptr;
    for (const auto& other : day.errands)
      if (other.hall == e.hall && other.slot != e.slot)
        friend_at = &other;
    const auto both =
      friend_at ? std::max (e.arrive, friend_at->arrive) : e.arrive;
    const auto homeward = both + (e.slot ? 15.f : 8.f) * s;
    const auto duration = length / (1.422f * m / s);
    const auto back = walk (length, duration, now - homeward);
    const auto distance = outward.distance - back.distance;
    auto q = line.point (distance);
    const auto t = now - e.arrive;
    const auto end = now - homeward;
    const auto offset =
      along (hall.frame.forward, (e.slot ? -.97f : 1.16f) * m) -
      along (e.facing, .338f * m);
    const auto aside = direction_of (offset);
    const auto across = offset.magnitude ();
    const auto step_out = walk (across, 1.76f * s, t - 1.42f * s);
    const auto step_in = walk (across, 1.78f * s, end + 1.92f * s);
    q = q + plan (along (aside, step_out.distance - step_in.distance));

    // Each pivot interpolates between two stable bearings. Blending
    // two turning frames can swap the shorter arc at 180 degrees.
    const auto normal = line.heading (distance);
    auto facing = normal;
    if (t > 1.f * s && end < .16f * s) {
      auto pivot = [&] (direction_t to, seconds_t a, seconds_t b) {
        facing = turn (facing, to, ease (a, b, now) * blend_weight[one]);
      };
      pivot (aside, e.arrive + 1.02f * s, e.arrive + 2.34f * s);
      pivot (-e.facing, e.arrive + 2.35f * s, e.arrive + 3.99f * s);
      const auto door = hall.frame.forward;
      if (friend_at)
        pivot (e.slot ? door : -door, both + 4.0f * s, both + 5.23f * s);
      const auto hello = now - both;
      pose.greeting = friend_at && hello > 2.65f * s && hello < 6.12f * s;
      if (pose.greeting) {
        const auto beat = hello - (e.slot ? 5.44f : 4.59f) * s;
        const auto nod =
          ease (-.35f * s, .01f * s, beat) * ease (.56f * s, .01f * s, beat);
        w.look_pitch = (-.35f * nod) * inclination[u::rad];
      }
      pivot (-aside, homeward - 2.68f * s, homeward - 1.42f * s);
      pivot (-e.facing, homeward - .86f * s, homeward + .16f * s);
    } else if (end >= .16f * s) {
      facing = -normal;
    }
    const auto finished = ease (duration + .33f * s, duration + 2.36f * s, end);
    w.heading = turn (facing, normal, finished * blend_weight[one]);
    w.stride_speed =
      outward.speed + back.speed + step_out.speed + step_in.speed;
    const auto carry = 1.12f * m + .23f * s * (length / (e.arrive - e.leave));
    const auto cycles =
      scalar_value (outward.distance / carry) +
      scalar_value (back.distance / (1.447f * m)) +
      scalar_value ((step_out.distance + step_in.distance) / across);
    w.stride_phase = (cycles - std::floor (cycles)) * proportion[one];
    w.velocity = velocity (
      direction_value (normal) * speed_value (outward.speed - back.speed) +
      direction_value (aside) * speed_value (step_out.speed - step_in.speed));
    auto level = ground (q);
    // Each foot still sees the exact triangle. Let the pelvis follow
    // the mean support between them, including the step off the pier.
    const auto span = std::min (.31f * m, .25f * s * w.stride_speed);
    if (span > meters_t {}) {
      const auto d = plan (along (w.heading, span));
      level = level * .5f + (ground (q + d) + ground (q - d)) * .25f;
    }
    pose.on_deck =
      e.deck_length > meters_t {} && distance <= e.deck_length + .13f * m;
    if (e.deck_length > meters_t {} && distance < e.deck_length + .415f * m) {
      const auto off =
        ease (e.deck_length - .216f * m, e.deck_length + .415f * m, distance);
      level = e.deck_height + (level - e.deck_height) * off;
    }
    w.position = at_height (q, level);
    handle (pose, e, now, period, ground);
    return pose;
  }

  namespace company {
    // At the door, then in front of one support at a time. A driver
    // can put both hands on one load. Their empty return has weight
    // in the timetable, even if nobody is there to watch.
    WalkerPose
    on_foot (const Handling& stop, seconds_t now, const GroundLevel& ground) {
      meters_t carried {}, empty {};
      std::size_t k = 0;
      for (; k + 1 < stop.legs.size (); ++k) {
        if (now < stop.legs[k + 1].start - .92f * s)
          break;
        (k % 2 ? carried : empty) += stop.legs[k].walk.distance;
      }
      const auto& leg = stop.legs[k];
      const auto length = leg.walk.distance;
      const auto motion =
        walk (length, leg.finish - leg.start, now - leg.start);
      const auto d = motion.distance;
      (k % 2 ? carried : empty) += d;
      const Track line { leg.walk, leg.stations, leg.to };

      // A part step back from the rail can run against the direction
      // of travel. Look along the next stretch instead of turning to
      // face the first or the last few centimetres of footwork.
      const auto reach = std::min (length / 3, .47f * m);
      const auto f = std::clamp (d, reach, length - reach);
      auto heading = line.tangent (f);
      if (now < leg.start)
        heading = turn (leg.from,
                        heading,
                        ease (leg.start - .92f * s, leg.start, now) *
                          blend_weight[one]);
      if (now > leg.finish)
        heading = turn (heading,
                        leg.to,
                        ease (leg.finish, leg.finish + .84f * s, now) *
                          blend_weight[one]);

      WalkerPose w;
      w.heading = heading;
      const auto q = line.point (d);
      const auto span = std::min (.31f * m, motion.speed * .27f * s);
      const auto boot = plan (along (heading, span));
      const auto level =
        ground (q) * .5f + (ground (q + boot) + ground (q - boot)) * .25f;
      w.position = at_height (q, level);
      w.stride_speed = motion.speed;
      const auto phase = scalar_value (carried / (1.41f * m)) +
                         scalar_value (empty / (1.52f * m));
      w.stride_phase = (phase - std::floor (phase)) * proportion[one];
      w.velocity =
        velocity (direction_value (heading) * speed_value (motion.speed));
      return w;
    }

    // Centre of the box base. Leave the wheel arches and timber
    // side rails clear. The pickup origin is at axle height.
    LoadPose bed (const CarPose& car, std::size_t slot) {
      const auto crossbar = unit_direction (normalized (
        cross (direction_value (car.up), direction_value (car.forward))));
      const auto p = moved (car.position,
                            along (crossbar, bay_offset (slot)) +
                              along (car.up, load_height) +
                              along (car.forward, load_station));
      return { Custody::truck, { p, car.forward }, car.up };
    }

    LoadPose counter (const Hall& h, std::size_t slot) {
      return { Custody::receiver,
               { shelf (h, slot),
                 h.bay.side () > 0 ? h.frame.across () : -h.frame.across () } };
    }

    seconds_t take (const Handling& stop, std::size_t i) {
      return stop.legs[2 * i].finish + .84f * s;
    }
    seconds_t release (const Handling& stop, std::size_t i) {
      return stop.legs[2 * i + 1].finish + 2.67f * s;
    }

    LoadPose handle (WalkerPose& w,
                     const Handling& stop,
                     std::size_t i,
                     seconds_t now,
                     plan_extent_t period,
                     LoadPose from,
                     LoadPose to) {
      const auto lift =
        ease (take (stop, i) + .49f * s, take (stop, i) + 1.58f * s, now);
      const auto set =
        ease (release (stop, i) - 1.68f * s, release (stop, i) - .52f * s, now);
      const auto reach =
        ease (take (stop, i), take (stop, i) + .49f * s, now) *
        ease (release (stop, i), release (stop, i) - .52f * s, now);
      const auto pulse =
        .012f * std::min (1.f, speed_value (w.stride_speed)) *
        std::sin (12.56637f * w.stride_phase.numerical_value_in (one));
      const auto& walk = stop.legs[2 * i + 1];
      const bool receiving = from.by == Custody::truck;
      const auto& tail = receiving ? from : to;
      // Lift on approach while there is still room to move freely.
      // Keep the edge clear even during the turn out of the bay.
      const auto high =
        receiving ? ease (walk.start + 1.3f * s, walk.start + .16f * s, now)
                  : ease (walk.finish - 1.42f * s, walk.finish - .27f * s, now);
      const auto low = y_of (w.position) + (.905f + pulse) * m;
      const auto rest_height = y_of (tail.frame.at) + .075f * m;
      const auto hold = low + (rest_height - low) * high;
      const auto hand =
        at_height (plan (moved (w.position, w.heading, .407f * m)), hold);
      LoadPose box { Custody::driver, { hand, w.heading } };
      if (lift < 1.f || set > 0.f) {
        const auto& support = lift < 1.f ? from : to;
        const auto q =
          terrain::nearest_image (support.frame.at, w.position, period);
        const auto f = lift < 1.f ? 1.f - lift : set;
        const bool over_gate = support.by == Custody::truck;
        const auto t = over_gate ? ease (0.f, .94f, f) : f;
        const auto arc = (over_gate ? .074f : .031f) * (4.f * f * (1.f - f));
        box.frame.at =
          moved (hand, displacement_t (q - hand) * t + along (up, arc * m));
        box.frame.forward = turn (w.heading,
                                  spatial::level_dir (support.frame.forward),
                                  t * blend_weight[one]);
        if (over_gate) {
          const auto tilt = ease (.73f, 1.f, f);
          const auto incline = [&] (direction_t a, direction_t b) {
            return unit_direction (normalized (
              direction_value (a) * (1.f - tilt) + direction_value (b) * tilt));
          };
          box.up = incline (up, support.up);
          box.frame.forward =
            incline (box.frame.forward, support.frame.forward);
        }
      }
      const auto grip =
        displacement_t (box.frame.at - w.position) + along (up, .191f * m);
      const auto rest = along (up, .934f * m) + along (w.heading, .19f * m);
      w.lift = WalkerPose::Lift { .centre = rest + (grip - rest) * reach,
                                  .span = (.235f + .038f * reach) * m };
      return box;
    }
  }

  bool handed_over (const MarketDay& day, const Errand& e, seconds_t now) {
    for (const auto& job : day.hauls)
      for (std::size_t i = 0; i < job.errands.size (); ++i)
        if (&day.errands[job.errands[i]] == &e)
          return now >= company::take (job.load, i);
    return false;
  }

  Service service (const MarketDay& day,
                   const Haul& job,
                   seconds_t now,
                   plan_extent_t period,
                   const GroundLevel& ground) {
    using namespace company;
    Service output;
    const auto& run = day.traffic.runs[job.run];
    output.pickup = job.road.drive (now - run.depart).pose (ground);
    for (const auto* stop : { &job.load, &job.unload })
      if (now >= stop->out && now < stop->back)
        output.walking = on_foot (*stop, now, ground);
    for (std::size_t i = 0; i < job.errands.size (); ++i) {
      const auto slot = day.errands[job.errands[i]].slot;
      if (now < take (job.load, i))
        continue;
      auto& box = output.box[slot];
      const auto aboard = bed (output.pickup, slot);
      const auto shelf_at = [&] (const Handling& stop) {
        return counter (day.halls[stop.hall], slot);
      };
      if (now < release (job.load, i)) {
        box = handle (*output.walking,
                      job.load,
                      i,
                      now,
                      period,
                      shelf_at (job.load),
                      aboard);
      } else if (now < take (job.unload, i)) {
        box = aboard;
      } else if (now < release (job.unload, i)) {
        box = handle (*output.walking,
                      job.unload,
                      i,
                      now,
                      period,
                      aboard,
                      shelf_at (job.unload));
      } else {
        box = shelf_at (job.unload);
      }
    }
    return output;
  }
}
