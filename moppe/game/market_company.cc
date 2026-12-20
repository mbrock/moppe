#include <moppe/game/market_company.hh>

#include <moppe/game/market.hh>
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
      const Errand& e;
      plan_position_t at (meters_t d) const {
        const auto& path = e.walk.points;
        if (d <= meters_t {})
          return path.front ();
        if (d >= e.walk.distance)
          return path.back ();
        const auto& t = e.stations;
        const auto k =
          std::size_t (std::ranges::upper_bound (t, d) - t.begin ());
        auto a = path[k - 1], z = path[k];
        return a + (z - a) * scalar_value ((d - t[k - 1]) / (t[k] - t[k - 1]));
      }
      plan_position_t point (meters_t d) const {
        // Round the kink within a boot's width. Use a short chord
        // for the turn so shoulders start to follow before the feet.
        const auto r = std::clamp (
          std::min (d, e.walk.distance - d), meters_t {}, .416f * m);
        const auto here = at (d);
        return here + ((at (d - r) - here) + (at (d + r) - here)) * .25f;
      }
      direction_t heading (meters_t d) const {
        const auto a = at (d - .51f * m), b = at (d + .55f * m);
        auto h = spatial::level_dir (at_height (b, {}) - at_height (a, {}));
        return turn (
          h,
          e.facing,
          ease (e.walk.distance - .89f * m, e.walk.distance - .05f * m, d) *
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
    const Track line { e };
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
}
