#include <moppe/game/bus.hh>
#include <moppe/game/ferry_model.hh>

#include <moppe/game/bus_model.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/place_names.hh>
#include <moppe/game/places.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/shared/model_mesh.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/spatial/search.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>

namespace moppe::game {
  namespace {
    namespace bus_parts {
      // The way to the left of a level direction.
      using spatial::left_of;

      // How far a plan step reaches, as std::hypot measures it (which
      // rounds otherwise than cr::hypot).
      meters_t reach_of (const plan_displacement_t& step) {
        const Vec2& d = plan_value (step);
        return std::hypot (d.x (), d.z ()) * u::m;
      }

      // How long a run of `d` from standing to standing takes, and how far
      // along it a bus is, and how fast it goes, `t` in: gathering pace at
      // the bus's acceleration up to its cruise (or as far as half the run
      // allows), keeping it, and braking as hard.
      struct Run {
        metres_per_second_squared_t a;

        meters_t d;
        speed_t top;
        seconds_t gather;

        Run (meters_t metres, bool rail)
            : a (rail ? 1.25f * u::m / (u::s * u::s) : BusLine::acceleration),
              d (std::max (meters_t::zero (), metres)) {
          const speed_t limit = rail ? BusLine::express : BusLine::cruise;
          top = std::min (limit, speed_t (sqrt (a * d)));
          gather =
            top > speed_t::zero () ? seconds_t (top / a) : seconds_t::zero ();
        }

        seconds_t time () const {
          return top > speed_t::zero ()
                   ? seconds_t (2.0f * gather + (d - top * gather) / top)
                   : seconds_t::zero ();
        }

        meters_t distance (seconds_t t) const {
          const seconds_t total = time ();
          if (t <= seconds_t::zero ())
            return meters_t::zero ();
          if (t >= total)
            return d;
          if (t < gather)
            return meters_t (0.5f * a * t * t);
          if (t > total - gather)
            return meters_t (d - 0.5f * a * (total - t) * (total - t));
          return meters_t (0.5f * top * gather + top * (t - gather));
        }

        speed_t speed (seconds_t t) const {
          const seconds_t total = time ();
          if (t <= seconds_t::zero () || t >= total)
            return speed_t::zero ();
          return std::min ({ top, speed_t (a * t), speed_t (a * (total - t)) });
        }
      };

      // A stop wanted along the loop, the more wanted the lower its rank:
      // the landing's, a branch's, a farm's, and the ones between.
      struct Want {
        meters_t along {};
        int rank = 0;
        std::string name;
        bool farm = false;
      };

      meters_t wrap_along (meters_t along, meters_t length) {
        return terrain::wrap_coordinate (along, length);
      }

      // How far apart two points along the loop are, either way round.
      meters_t apart_along (meters_t a, meters_t b, meters_t length) {
        return abs (terrain::minimum_image_delta (a - b, length));
      }
    }
  }

  BusLine::BusLine (const terrain::Road& loop,
                    std::vector<BusStop> stops,
                    plan_extent_t period,
                    Service service)
      : m_service (service), m_period (period), m_stops (std::move (stops)) {
    using namespace bus_parts;
    const std::size_t n = loop.points.size ();
    if (n < 2 || loop.heights.size () != n)
      return;
    m_along.reserve (n);
    meters_t along = meters_t::zero ();
    for (std::size_t i = 0; i < n; ++i) {
      if (i > 0)
        along += bus_parts::reach_of (loop.points[i] - loop.points[i - 1]);
      m_along.push_back (along);
    }
    m_points = loop.points;
    m_height = loop.heights;
    m_lap = m_points.back () - m_points.front ();
    if (!(along > meters_t::zero ()) || !std::isfinite (meters_value (along))) {
      m_along.clear ();
      return;
    }
    const meters_t length = along;
    for (const terrain::RoadTunnel& t : loop.tunnels) {
      if (t.first < t.last && t.last < m_along.size () &&
          m_along[t.last] > m_along[t.first] + 10.0f * u::m)
        m_tunnels.push_back ({ m_along[t.first], m_along[t.last] });
    }
    std::erase_if (m_stops, [] (const BusStop& stop) {
      return !std::isfinite (meters_value (stop.along));
    });
    for (BusStop& stop : m_stops)
      stop.along = wrap_along (stop.along, length);
    std::ranges::sort (m_stops, {}, &BusStop::along);
    // The timetable: the first stop reached at the round's start.
    seconds_t t = seconds_t::zero ();
    for (std::size_t i = 0; i < m_stops.size (); ++i) {
      m_arrive.push_back (t);
      t += railway () ? 12.0f * u::s : i == 0 ? layover : dwell;
      m_leave.push_back (t);
      const meters_t here = m_stops[i].along;
      const meters_t next = i + 1 < m_stops.size ()
                              ? m_stops[i + 1].along
                              : m_stops.front ().along + length;
      t += Run (next - here, railway ()).time ();
    }
    // With no stop at all, the buses go round without stopping.
    m_round = m_stops.empty () ? seconds_t (length / cruise) : t;
    if (!(m_round > seconds_t::zero ()) ||
        !std::isfinite (seconds_value (m_round))) {
      m_along.clear ();
      m_arrive.clear ();
      m_leave.clear ();
      m_round = seconds_t::zero ();
      return;
    }
    const seconds_t spacing = railway () ? 180.0f * u::s : headway;
    m_buses = std::max<std::size_t> (
      1,
      static_cast<std::size_t> (std::lround (std::clamp (
        seconds_value (m_round) / seconds_value (spacing), 1.0f, 1024.0f))));
  }

  BusLine BusLine::crossing (position_t a,
                             position_t b,
                             BusStop from,
                             BusStop to,
                             plan_extent_t period,
                             play_time_t passage,
                             duration_t interval) {
    constexpr auto sailing = 32.0f * u::s;
    const auto leg = mp_units::value_cast<float> (interval);
    const auto distance = bus_parts::reach_of (plan (b) - plan (a));
    if (distance <= meters_t {} || leg <= sailing)
      return {};
    BusLine line;
    line.m_service = Service::water;
    line.m_period = period;
    line.m_points = { plan (a), plan (b), plan (a) };
    line.m_height.assign (3, terrain::surface_elevation_point (y_of (a)));
    line.m_along = { meters_t {}, distance, 2 * distance };
    const auto jetty_length = [&] (const BusStop& stop, position_t berth) {
      return std::max (meters_t {},
                       bus_parts::reach_of (terrain::torus_offset (
                         terrain::plan (stop.sign), plan (berth), period)) -
                         5.2f * u::m);
    };
    from.jetty = jetty_length (from, a);
    to.jetty = jetty_length (to, b);
    to.along = distance;
    line.m_stops = { std::move (from), std::move (to) };
    line.m_buses = 1;
    line.m_arrive = { seconds_t {}, leg };
    line.m_leave = { leg - sailing, 2 * leg - sailing };
    line.m_start = passage - interval + sailing / 2;
    line.m_ferry_round = 2 * interval;
    line.m_round = 2 * leg;
    return line;
  }

  proportion_t BusLine::ferry_wave (play_time_t now, bool player_aboard) const {
    if (!ferry () || player_aboard)
      return {};
    // Wait for the two-second horn. Read the same leg as bus_at, even
    // when the first frame we see is halfway through the farewell.
    const auto t = phase (0, now);
    const auto elapsed = t - m_leave[t < m_arrive[1] ? 0 : 1] - 2.f * u::s;
    constexpr auto length = 2.5f * u::s;
    if (elapsed <= seconds_t {} || elapsed >= length)
      return {};
    return (elapsed / length).numerical_value_in (one) * proportion[one];
  }

  std::optional<meters_t>
  BusLine::tunnel_depth (meters_t along) const noexcept {
    if (m_tunnels.empty () || empty ())
      return {};
    const meters_t s = bus_parts::wrap_along (along, length ());
    for (const Tunnel& t : m_tunnels)
      if (s >= t.start && s <= t.end)
        return std::min (s - t.start, t.end - s);
    return {};
  }

  blend_weight_t BusLine::tunnel_framing (meters_t along) const noexcept {
    // Leave a second at express speed for the boom to settle before the
    // arch reaches it. Follow the track round the seam, including on exit.
    constexpr meters_t settled = express * (1.f * u::s);
    constexpr meters_t open = express * (3.5f * u::s);
    meters_t gap = open;
    for (const Tunnel& t : m_tunnels) {
      const meters_t half = (t.end - t.start) * .5f;
      const meters_t mid = t.start + half;
      gap =
        std::min (gap, bus_parts::apart_along (along, mid, length ()) - half);
    }
    return (1.f - smoothstep (meters_value (settled),
                              meters_value (open),
                              meters_value (gap))) *
           blend_weight[one];
  }

  position_t BusLine::point (meters_t along) const {
    if (empty () || !std::isfinite (meters_value (along)))
      return position (Vec3 ());
    const meters_t length = m_along.back ();
    const scale_factor_t laps =
      std::floor (meters_value (along) / meters_value (length)) *
      scale_factor[one];
    const meters_t s = along - laps.numerical_value_in (one) * length;
    const auto upper = std::ranges::upper_bound (m_along, s);
    const std::size_t i = std::clamp<std::size_t> (
      static_cast<std::size_t> (upper - m_along.begin ()),
      1,
      m_along.size () - 1);
    const meters_t span = m_along[i] - m_along[i - 1];
    const proportion_t t =
      (span > meters_t::zero ()
         ? meters_value (s - m_along[i - 1]) / meters_value (span)
         : 0.0f) *
      proportion[one];
    const plan_position_t& a = m_points[i - 1];
    const plan_position_t& b = m_points[i];
    const float u = t.numerical_value_in (one);
    const float lap_count = laps.numerical_value_in (one);
    return position (
      Vec3 (std::lerp (meters_value (x_of (a)), meters_value (x_of (b)), u) +
              lap_count * meters_value (x_of (m_lap)),
            std::lerp (terrain::surface_elevation_value (m_height[i - 1]),
                       terrain::surface_elevation_value (m_height[i]),
                       u),
            std::lerp (meters_value (z_of (a)), meters_value (z_of (b)), u) +
              lap_count * meters_value (z_of (m_lap))));
  }

  direction_t BusLine::direction (meters_t along) const {
    // Over a few metres either way, so the lattice's bends are smoothed.
    const plan_displacement_t d =
      plan (point (along + 3.0f * u::m)) - plan (point (along - 3.0f * u::m));
    return moppe::length (d) > 1e-4f * u::m
             ? direction_of (displacement (
                 Vec3 (meters_value (x_of (d)), 0.0f, meters_value (z_of (d)))))
             : unit_direction (Vec3 (0, 0, 1));
  }

  direction_t BusLine::carriage_heading (meters_t along) const {
    // Interpolate bogie chords at fixed survey points. Differencing two
    // moving world positions amplified centimetre rounding into yaw noise.
    const auto s = bus_parts::wrap_along (along, length ());
    const auto upper = std::ranges::upper_bound (m_along, s);
    const auto i =
      std::min<std::size_t> (upper - m_along.begin (), m_along.size () - 1);
    const auto chord = [&] (meters_t at) {
      return position_value (point (at + 5.0f * u::m)) -
             position_value (point (at - 5.0f * u::m));
    };
    const auto t = ((s - m_along[i - 1]) / (m_along[i] - m_along[i - 1]))
                     .numerical_value_in (one);
    return unit_direction (
      normalized (chord (m_along[i - 1]) * (1 - t) + chord (m_along[i]) * t));
  }

  seconds_t BusLine::phase (std::size_t k, play_time_t now) const {
    if (m_buses == 0 || !(m_round > seconds_t::zero ()))
      return seconds_t::zero ();
    // Keep the bridge's double precision period even after many sailings.
    const duration_t round = ferry () ? m_ferry_round : duration_t (m_round);
    const duration_t offset =
      round * (static_cast<double> (k) / static_cast<double> (m_buses));
    const duration_t into = (now - m_start) + offset;
    if (!std::isfinite (into.numerical_value_in (si::second)))
      return seconds_t::zero ();
    const double laps = std::floor (into.numerical_value_in (si::second) /
                                    round.numerical_value_in (si::second));
    const duration_t rem = std::max (duration_t::zero (), into - laps * round);
    return mp_units::value_cast<float> (rem);
  }

  BusPose BusLine::carriage (const BusPose& train, int index) const {
    constexpr auto spacing = 14.f * u::m;
    auto car = train;
    car.along += (1 - index) * spacing;
    car.position = point (car.along);
    car.forward = carriage_heading (car.along);
    const auto& f = direction_value (car.forward);
    car.up = unit_direction (normalized (cross (f, Vec3 (f[2], 0, -f[0]))));
    return car;
  }

  std::optional<BusPose> BusLine::bus_at (std::size_t k,
                                          play_time_t now) const {
    using namespace bus_parts;
    if (empty () || !(m_round > seconds_t::zero ()) || k >= m_buses)
      return std::nullopt;
    const meters_t length = m_along.back ();
    const seconds_t t = phase (k, now);
    BusPose pose;
    meters_t along = meters_t::zero ();
    speed_t speed = speed_t::zero ();
    if (m_stops.empty ()) {
      along = t * cruise;
      speed = cruise;
    } else {
      // The last stop it reached, and how long since it left.
      const auto reached = std::ranges::upper_bound (m_arrive, t);
      const std::size_t i =
        reached == m_arrive.begin ()
          ? 0
          : static_cast<std::size_t> (reached - m_arrive.begin ()) - 1;
      const meters_t here = m_stops[i].along;
      pose.next_stop = i;
      if (t < m_leave[i]) {
        along = here;
        pose.at_stop = i;
        // Opening over a second and a half, and shutting as long.
        const seconds_t open = std::min (t - m_arrive[i], m_leave[i] - t);
        pose.door_open = std::clamp (seconds_value (open) / 1.5f, 0.0f, 1.0f) *
                         proportion[one];
      } else {
        pose.next_stop = (i + 1) % m_stops.size ();
        const meters_t next = i + 1 < m_stops.size ()
                                ? m_stops[i + 1].along
                                : m_stops.front ().along + length;
        if (ferry ()) {
          const auto sailing = (i ? m_round : m_arrive[1]) - m_leave[i];
          const auto angle =
            std::numbers::pi_v<float> *
            ((t - m_leave[i]) / sailing).numerical_value_in (one);
          along = here + (next - here) * (0.5f - 0.5f * std::cos (angle));
          speed = (next - here) / sailing *
                  (0.5f * std::numbers::pi_v<float> * std::sin (angle));
        } else {
          const Run run (next - here, railway ());
          along = here + run.distance (t - m_leave[i]);
          speed = run.speed (t - m_leave[i]);
        }
      }
      if (ferry ()) {
        pose.along = along;
        pose.speed = speed;
        pose.position = point (along);
        pose.forward = m_stops[i].forward;
        return pose;
      }
    }
    pose.along = along;
    pose.speed = speed;
    if (railway ())
      return carriage (pose, 1);
    pose.position = point (pose.along);
    const direction_t level = direction (pose.along);
    const direction_t left = left_of (level);
    // Nose and tail over the line's heights, for its pitch.
    const meters_t rise = y_of (point (pose.along + 3.0f * u::m)) -
                          y_of (point (pose.along - 3.0f * u::m));
    pose.forward =
      direction_of (moppe::along (level, 6.0f * u::m) +
                    displacement (Vec3 (0.0f, meters_value (rise), 0.0f)));
    pose.up = unit_direction (normalized (
      cross (direction_value (pose.forward), direction_value (left))));
    pose.position -=
      quantity_cast<isq::position_vector> (moppe::along (left, lane));
    // The front wheels follow the bend, over the wheelbase; they roll
    // the way it goes.
    {
      constexpr meters_t wheelbase = 6.45f * u::m;
      constexpr meters_t wheel_radius = 0.49f * u::m;
      const direction_t behind = direction (pose.along - 4.0f * u::m);
      const direction_t ahead = direction (pose.along + 4.0f * u::m);
      const Vec3& bv = direction_value (behind);
      const Vec3& av = direction_value (ahead);
      const radians_t to_left =
        std::atan2 (bv[2] * av[0] - bv[0] * av[2], dot (bv, av)) * u::rad;
      pose.steer =
        -std::atan (meters_value (wheelbase) * radians_value (to_left) / 8.0f) *
        u::rad;
      pose.wheel_spin =
        std::fmod (meters_value (along) / meters_value (wheel_radius), PI2) *
        u::rad;
    }
    return pose;
  }

  void BusLine::where (play_time_t now, std::vector<BusPose>& poses) const {
    poses.clear ();
    if (empty () || !(m_round > seconds_t::zero ()))
      return;
    poses.reserve (m_buses);
    each_bus (
      now, [&] (std::size_t, const BusPose& pose) { poses.push_back (pose); });
  }

  std::vector<BusPose> BusLine::where (play_time_t now) const {
    std::vector<BusPose> poses;
    where (now, poses);
    return poses;
  }

  BusDue BusLine::due (std::size_t stop, play_time_t now) const {
    BusDue best;
    if (empty () || stop >= m_stops.size () || !(m_round > seconds_t::zero ()))
      return best;
    seconds_t soonest = std::numeric_limits<float>::infinity () * u::s;
    for (std::size_t k = 0; k < m_buses; ++k) {
      const seconds_t t = phase (k, now);
      if (t >= m_arrive[stop] && t < m_leave[stop]) {
        best.here = true;
        best.wait = m_leave[stop] - t;
        return best;
      }
      seconds_t until = m_arrive[stop] - t;
      if (until < seconds_t::zero ())
        until += m_round;
      soonest = std::min (soonest, until);
    }
    best.wait = soonest;
    return best;
  }

  BusDue BusLine::passenger_due (std::size_t stop,
                                 const GameLogicState& logic,
                                 day_pace_t pace) const {
    auto next = due (stop, bus_time (logic));
    // Björkön always has a ride home. Only Sundvik closes for the night.
    if (!ferry () || stop != 0 || empty ())
      return next;
    const auto hour =
      std::fmod (hours_since_midnight (logic.m_day_hours), 24.0);
    const auto departure =
      next.wait + (next.here ? duration_t {} : duration_t (m_leave.front ()));
    const auto daylight = (18.0 - hour) * si::hour;
    if (hour < 6.0 || hour >= 18.0 || pace * departure > daylight)
      next.service = BusDue::Service::closed;
    else if (pace * (departure + m_ferry_round) > daylight)
      next.service = BusDue::Service::last;
    return next;
  }

  namespace {
    namespace bus_parts {
      struct PavedEdge {
        std::size_t road_idx = 0;
        std::size_t u = 0;
        std::size_t v = 0;
        meters_t len {};
        bool highway = false;
      };
      struct Step {
        std::size_t edge = 0;
        bool reverse = false;
      };
      // Where no road can wind around the world, try a local paved circuit.
      // For each road, find its cheapest return path without using it again.
      std::vector<Step> local_cycle (const std::vector<PavedEdge>& edges,
                                     std::size_t nn) {
        std::vector<std::vector<std::size_t>> adj (nn);
        for (std::size_t ei = 0; ei < edges.size (); ++ei) {
          adj[edges[ei].u].push_back (ei);
          adj[edges[ei].v].push_back (ei);
        }
        // Each candidate omits just one edge. Reuse the return search and
        // the route scratch space for all candidates.
        const auto infinity = std::numeric_limits<float>::infinity () * u::m;
        std::vector<meters_t> dist (nn);
        std::vector<std::size_t> prev_edge (nn), prev_node (nn);
        spatial::MinHeap<std::pair<meters_t, std::size_t>> open;
        std::vector<Step> best_cycle, cyc;
        meters_t best_score = -1.0f * u::m;
        for (std::size_t skip = 0; skip < edges.size (); ++skip) {
          const PavedEdge& se = edges[skip];
          if (se.u == se.v) {
            const meters_t score =
              se.len + (se.highway ? 6000.0f * u::m : 0.0f * u::m);
            if (score > best_score) {
              best_score = score;
              best_cycle = { { skip, false } };
            }
            continue;
          }
          std::ranges::fill (dist, infinity);
          std::ranges::fill (prev_node, nn);
          open.clear ();
          dist[se.v] = meters_t::zero ();
          open.push ({ dist[se.v], se.v });
          while (!open.empty ()) {
            const auto [cost, cur] = open.pop ();
            if (cost > dist[cur])
              continue;
            if (cur == se.u)
              break;
            for (const std::size_t ei : adj[cur]) {
              if (ei == skip)
                continue;
              const PavedEdge& e = edges[ei];
              const std::size_t nxt = e.u == cur ? e.v : e.u;
              const meters_t w = e.len * (e.highway ? 1.0f : 1.35f);
              if (dist[cur] + w < dist[nxt]) {
                dist[nxt] = dist[cur] + w;
                prev_edge[nxt] = ei;
                prev_node[nxt] = cur;
                open.push ({ dist[nxt], nxt });
              }
            }
          }
          if (prev_node[se.u] == nn)
            continue;
          cyc.clear ();
          cyc.push_back ({ skip, false });
          meters_t total = se.len;
          meters_t hw_len = se.highway ? se.len : meters_t::zero ();
          for (std::size_t cur = se.u; cur != se.v; cur = prev_node[cur]) {
            const std::size_t ei = prev_edge[cur];
            const std::size_t p = prev_node[cur];
            cyc.push_back ({ ei, edges[ei].u != p });
            total += edges[ei].len;
            if (edges[ei].highway)
              hw_len += edges[ei].len;
          }
          if (total < 2400.0f * u::m || total > 36000.0f * u::m)
            continue;
          const meters_t score =
            hw_len * 2.0f + std::min (total, 20000.0f * u::m);
          if (score > best_score) {
            best_score = score;
            std::reverse (cyc.begin () + 1, cyc.end ());
            best_cycle.swap (cyc);
          }
        }
        if (best_cycle.empty ()) {
          // Fallback: out-and-back circuit on the longest paved road.
          std::size_t longest = 0;
          for (std::size_t ei = 1; ei < edges.size (); ++ei)
            if (edges[ei].len > edges[longest].len)
              longest = ei;
          best_cycle = { { longest, false }, { longest, true } };
        }
        return best_cycle;
      }

      void append_road (terrain::Road& loop,
                        const terrain::Road& road,
                        bool reverse,
                        plan_extent_t period) {
        // A shared endpoint, or another coincident sample, may disappear. Map
        // deck ends through the actual samples retained, also on the return
        // leg.
        const auto n = road.points.size ();
        std::vector<std::uint32_t> index (n);
        for (std::size_t k = 0; k < n; ++k) {
          const auto i = reverse ? n - 1 - k : k;
          auto p = road.points[i];
          bool keep = true;
          if (!loop.points.empty ()) {
            auto prev = loop.points.back ();
            const auto step = terrain::torus_offset (prev, p, period);
            keep = reach_of (step) >= (k == 0 ? 12.0f : 0.05f) * u::m;
            p = prev + step;
          }
          if (keep) {
            loop.points.push_back (p);
            loop.heights.push_back (road.heights[i]);
          }
          index[i] = static_cast<std::uint32_t> (loop.points.size () - 1);
        }
        for (const auto& bridge : road.bridges) {
          if (bridge.first >= bridge.last || bridge.last >= n)
            continue;
          const auto [first, last] =
            std::minmax (index[bridge.first], index[bridge.last]);
          if (first < last)
            loop.bridges.push_back ({ first, last });
        }
      }

      terrain::Road local_service (const terrain::RoadNetwork& network,
                                   plan_extent_t period) {
        std::vector<plan_position_t> nodes;
        const auto node_for = [&] (plan_position_t pt) {
          for (std::size_t i = 0; i < nodes.size (); ++i) {
            if (bus_parts::reach_of (
                  terrain::torus_offset (nodes[i], pt, period)) < 10.0f * u::m)
              return i;
          }
          nodes.push_back (pt);
          return nodes.size () - 1;
        };
        std::vector<PavedEdge> edges;
        for (std::size_t ri = 0; ri < network.roads.size (); ++ri) {
          const terrain::Road& r = network.roads[ri];
          if (r.kind != terrain::Road::Kind::Road || r.points.size () < 2 ||
              r.heights.size () != r.points.size ())
            continue;
          if (r.tier != terrain::WayTier::Highway &&
              r.tier != terrain::WayTier::CountryRoad)
            continue;
          meters_t rlen = meters_t::zero ();
          for (std::size_t k = 1; k < r.points.size (); ++k)
            rlen += bus_parts::reach_of (r.points[k] - r.points[k - 1]);
          // Even a short connector can be the only way to close a circuit.
          const std::size_t u = node_for (r.points.front ());
          const std::size_t v = node_for (r.points.back ());
          if (u == v && rlen < 1200.0f * u::m)
            continue;
          edges.push_back ({
            .road_idx = ri,
            .u = u,
            .v = v,
            .len = rlen,
            .highway = r.tier == terrain::WayTier::Highway,
          });
        }
        if (edges.empty ())
          return {};
        const auto best_cycle = local_cycle (edges, nodes.size ());
        terrain::Road synthetic_loop;
        synthetic_loop.kind = terrain::Road::Kind::Road;
        synthetic_loop.loop = true;
        synthetic_loop.tier = terrain::WayTier::CountryRoad;
        for (const Step& st : best_cycle)
          if (edges[st.edge].highway)
            synthetic_loop.tier = terrain::WayTier::Highway;
        for (const Step& st : best_cycle)
          append_road (synthetic_loop,
                       network.roads[edges[st.edge].road_idx],
                       st.reverse,
                       period);
        // Close the loop seam cleanly so the bus wraps seamlessly without jump.
        if (synthetic_loop.points.size () >= 3) {
          const plan_position_t first = synthetic_loop.points.front ();
          const plan_position_t last = synthetic_loop.points.back ();
          const plan_displacement_t close =
            terrain::torus_offset (last, first, period);
          if (bus_parts::reach_of (close) > 0.05f * u::m &&
              bus_parts::reach_of (close) < 25.0f * u::m) {
            synthetic_loop.points.push_back (last + close);
            synthetic_loop.heights.push_back (synthetic_loop.heights.front ());
          }
        }
        if (synthetic_loop.points.size () < 4)
          return {};
        return synthetic_loop;
      }
    } // namespace bus_parts
  } // namespace

  BusLine plan_bus_line (const terrain::RoadNetwork& network,
                         std::span<const std::string> names,
                         const PlacesPlan& places,
                         const PlaceGround& ground,
                         std::uint32_t seed,
                         std::span<const terrain::RoutePlace> centers,
                         std::span<const std::string> center_names) {
    using namespace bus_parts;
    const auto found =
      std::ranges::find (network.roads, true, &terrain::Road::loop);
    const bool local = found == network.roads.end ();
    const auto fallback =
      local ? local_service (network, ground.period) : terrain::Road {};
    const auto& loop = local ? fallback : *found;
    const BusLine line (loop, {});
    if (line.empty ())
      return {};
    const meters_t length = line.length ();
    const plan_extent_t period = ground.period;
    // The ground's and the water's heights, as the places read them.
    const auto ground_at = [&] (const plan_position_t& at) {
      return ground.ground (at);
    };
    const auto water_at = [&] (const plan_position_t& at) {
      return ground.water (at);
    };

    // How far along the loop its nearest point to `at` lies, and how far
    // from it `at` is, across the seam.
    const auto nearest_along = [&] (const plan_position_t& at) {
      meters_t best_along = meters_t::zero ();
      meters_t best = std::numeric_limits<float>::infinity () * u::m;
      meters_t along = meters_t::zero ();
      for (std::size_t i = 1; i < loop.points.size (); ++i) {
        const plan_position_t& a = loop.points[i - 1];
        const plan_position_t& b = loop.points[i];
        const plan_displacement_t to = terrain::torus_offset (a, at, period);
        const plan_displacement_t step = b - a;
        const square_meters_t span2 = dot (step, step);
        const proportion_t t =
          span2 > 0.0f * u::m2
            ? std::clamp (proportion_t (dot (to, step) / span2),
                          0.0f * proportion[one],
                          1.0f * proportion[one])
            : 0.0f * proportion[one];
        const meters_t off =
          bus_parts::reach_of (to - step * t.numerical_value_in (one));
        const meters_t span = sqrt (span2);
        if (off < best) {
          best = off;
          best_along = along + t.numerical_value_in (one) * span;
        }
        along += span;
      }
      return std::pair (best_along, best);
    };
    const auto distance_to = [&] (const terrain::RoadPlace& place,
                                  const plan_position_t& at) {
      return bus_parts::reach_of (terrain::torus_offset (at, place.at, period));
    };

    std::vector<Want> wants;
    std::vector<std::string> taken;
    const auto claim = [&] (const std::string& name) {
      if (name.empty () || std::ranges::find (taken, name) != taken.end ())
        return false;
      taken.push_back (name);
      return true;
    };
    // The landing can be up a spur, even on a different island. Don't
    // give its name to an unrelated terminus on the mainland.
    wants.push_back ({ meters_t::zero (), 0, "", false });
    for (std::size_t p = 0; p < network.places.size () && p < names.size ();
         ++p) {
      const auto& place = network.places[p];
      if (distance_to (place, loop.points.front ()) > 220.0f * u::m)
        continue;
      if (place.kind == terrain::RoadPlace::Kind::Landing) {
        wants.front ().name = names[p];
        break;
      }
      if (place.kind == terrain::RoadPlace::Kind::Trailhead)
        wants.front ().name = names[p];
    }
    // Prefer the settlement itself to a nearby branch or farm.
    for (std::size_t i = 0; i < centers.size () && i < center_names.size ();
         ++i) {
      const auto& place = centers[i];
      if ((place.kind != terrain::PlaceKind::Village &&
           place.kind != terrain::PlaceKind::Crossroads &&
           place.kind != terrain::PlaceKind::Harbor) ||
          place.abandoned != age_t::zero () || center_names[i].empty ())
        continue;
      const auto [along, off] = nearest_along (place.at);
      if (off > 220.0f * u::m)
        continue;
      if (wants.front ().name.empty () &&
          apart_along (along, meters_t::zero (), length) < 350.0f * u::m)
        wants.front ().name = center_names[i];
      else
        wants.push_back ({ along, 1, center_names[i], false });
    }
    // Just past each cart road that leaves it, for the place that road
    // leads toward: the nearest of the places off the loop to where it
    // branches.
    for (const terrain::Road& road : network.roads) {
      if (road.loop || road.kind != terrain::Road::Kind::Road ||
          road.points.size () < 2)
        continue;
      for (const bool back : { false, true }) {
        const plan_position_t& end =
          back ? road.points.back () : road.points.front ();
        const plan_position_t& far =
          back ? road.points.front () : road.points.back ();
        const auto [along, off] = nearest_along (end);
        if (off > 8.0f * u::m)
          continue;
        std::size_t nearest = network.places.size ();
        meters_t nearest_m = std::numeric_limits<float>::infinity () * u::m;
        for (std::size_t p = 0; p < network.places.size (); ++p) {
          const terrain::RoadPlace& place = network.places[p];
          if (place.kind == terrain::RoadPlace::Kind::Landing)
            continue;
          // Toward it along the branch: nearer its far end than the loop.
          const meters_t m = distance_to (place, end);
          if (distance_to (place, far) < m && m < nearest_m) {
            nearest_m = m;
            nearest = p;
          }
        }
        std::string name;
        if (nearest < names.size ())
          name = nearest_m < 600.0f * u::m ? names[nearest]
                                           : names[nearest] + " vägskäl";
        wants.push_back ({ along + 30.0f * u::m, 1, name, false });
      }
    }
    // Named places from the original road network.
    for (std::size_t p = 0; p < network.places.size () && p < names.size ();
         ++p) {
      if (names[p].empty ())
        continue;
      const auto [along, off] = nearest_along (network.places[p].at);
      if (off < 220.0f * u::m)
        wants.push_back ({ along, 1, names[p], false });
    }
    // By each farm near it.
    for (const Farm& farm : places.farms) {
      if (farm.buildings.empty () || farm.ruined)
        continue;
      const auto [along, off] =
        nearest_along (plan (farm.buildings.front ().at));
      if (off < 160.0f * u::m)
        wants.push_back ({ along, 2, "", true });
    }
    // The most wanted first; none within a few hundred metres of
    // another.
    std::ranges::stable_sort (wants, {}, &Want::rank);
    std::vector<Want> kept;
    for (Want& want : wants) {
      want.along = wrap_along (want.along, length);
      if (std::ranges::any_of (kept, [&] (const Want& other) {
            return apart_along (other.along, want.along, length) <
                   350.0f * u::m;
          }))
        continue;
      kept.push_back (std::move (want));
    }
    // And between them wherever they lie far apart.
    std::ranges::sort (kept, {}, &Want::along);
    {
      constexpr meters_t farthest = 1400.0f * u::m, between = 1100.0f * u::m;
      std::vector<Want> filled;
      for (std::size_t i = 0; i < kept.size (); ++i) {
        filled.push_back (kept[i]);
        const meters_t from = kept[i].along;
        const meters_t to = i + 1 < kept.size () ? kept[i + 1].along
                                                 : kept.front ().along + length;
        const meters_t gap = to - from;
        if (gap <= farthest)
          continue;
        const int more = static_cast<int> (std::ceil (meters_value (gap) /
                                                      meters_value (between))) -
                         1;
        for (int k = 1; k <= more; ++k)
          filled.push_back (
            { wrap_along (from + gap * static_cast<float> (k) /
                                   static_cast<float> (more + 1),
                          length),
              3,
              "",
              false });
      }
      kept = std::move (filled);
    }

    // Each where the verge is level and dry beside it, off any bridge and
    // clear of other roads, the nearest such within a few dozen metres;
    // the landing's anyway.
    std::vector<std::pair<meters_t, meters_t>> decks;
    {
      std::vector<meters_t> along (loop.points.size (), meters_t::zero ());
      for (std::size_t i = 1; i < loop.points.size (); ++i)
        along[i] = along[i - 1] +
                   bus_parts::reach_of (loop.points[i] - loop.points[i - 1]);
      for (const terrain::RoadBridge& bridge : loop.bridges)
        if (bridge.first < along.size () && bridge.last < along.size ())
          decks.push_back ({ along[bridge.first] - 15.0f * u::m,
                             along[bridge.last] + 15.0f * u::m });
    }
    const meters_t tread =
      loop.tier != terrain::WayTier::Count
        ? terrain::tier_spec (loop.tier).half_width +
            terrain::tier_spec (loop.tier).shoulder
        : (ground.roads ? ground.roads->formation ().half_width +
                            ground.roads->formation ().shoulder
                        : 3.25f * u::m);
    const meters_t sign_off = tread + 0.9f * u::m;
    const meters_t shelter_off = tread + 3.0f * u::m;
    // How poorly a stop would stand at `along` (how far its verge lies
    // above or below the tread), or below zero if it cannot.
    const auto badness = [&] (meters_t along,
                              bool& sheltered) -> terrain::ElevationChange {
      const terrain::ElevationChange cannot = -1.0f * u::m;
      for (const auto& [from, to] : decks)
        if (along > from && along < to)
          return cannot;
      const position_t centre = line.point (along);
      const terrain::SurfaceElevation tread_height =
        terrain::surface_elevation_point (position_value (centre)[1] * u::m);
      const direction_t right = -left_of (line.direction (along));
      terrain::ElevationChange worst = terrain::ElevationChange::zero ();
      for (const meters_t off : { sign_off,
                                  shelter_off - 0.8f * u::m,
                                  shelter_off,
                                  shelter_off + 0.8f * u::m }) {
        const plan_position_t p =
          plan (centre + quantity_cast<isq::position_vector> (
                           moppe::along (right, off)));
        const terrain::SurfaceElevation height = ground_at (p);
        if (water_at (p) > height - 0.3f * u::m)
          return cannot;
        worst = std::max (worst, abs (height - tread_height));
        if (ground.roads && off > sign_off) {
          const terrain::RoadSample sample = ground.roads->nearest (p);
          if (sample.found && abs (sample.across) < sample.half_width +
                                                      sample.shoulder +
                                                      0.35f * u::m)
            return cannot;
        }
      }
      sheltered = worst < 0.7f * u::m;
      return worst < 1.4f * u::m ? worst : cannot;
    };
    std::vector<BusStop> stops;
    std::size_t rolled = 0;
    for (Want& want : kept) {
      meters_t best_along = want.along;
      // A metre off level is as bad as no shelter, or a hundred metres
      // shifted.
      meters_t best = std::numeric_limits<float>::infinity () * u::m;
      bool best_sheltered = false;
      for (meters_t shift = meters_t::zero (); shift <= 64.0f * u::m;
           shift += 4.0f * u::m)
        for (const int sign : { 1, -1 }) {
          if (shift == meters_t::zero () && sign < 0)
            continue;
          const meters_t along =
            wrap_along (want.along + static_cast<float> (sign) * shift, length);
          bool sheltered = false;
          const terrain::ElevationChange bad = badness (along, sheltered);
          if (bad < terrain::ElevationChange::zero ())
            continue;
          const meters_t score = quantity_cast<isq::length> (bad) +
                                 (sheltered ? 0.0f : 1.0f) * u::m +
                                 0.01f * shift;
          if (score < best) {
            best = score;
            best_along = along;
            best_sheltered = sheltered;
          }
        }
      if (!(best < std::numeric_limits<float>::infinity () * u::m) &&
          want.rank > 0)
        continue;
      if (!claim (want.name)) {
        for (int attempt = 0; attempt < 1024; ++attempt) {
          want.name = name_bus_stop (seed, rolled++, want.farm, taken);
          if (claim (want.name))
            break;
        }
        if (want.name.empty () ||
            std::ranges::find (taken, want.name) == taken.end ()) {
          want.name = "Hållplats " + std::to_string (stops.size () + 1);
          claim (want.name);
        }
      }
      BusStop stop;
      stop.name = want.name;
      stop.along = best_along;
      stop.forward = line.direction (stop.along);
      const direction_t right = -left_of (stop.forward);
      const position_t centre = line.point (stop.along);
      const auto on_ground = [&] (meters_t off) {
        const plan_position_t p =
          plan (centre + quantity_cast<isq::position_vector> (
                           moppe::along (right, off)));
        return terrain::at_elevation (p, ground_at (p))
          .point_for (terrain::torus_origin, period);
      };
      stop.sign = on_ground (sign_off);
      if (best_sheltered)
        stop.shelter = on_ground (shelter_off);
      stops.push_back (std::move (stop));
    }
    BusLine planned (loop, std::move (stops), period);
    std::cerr << "moppe: bus: a loop of " << std::lround (meters_value (length))
              << " m, " << planned.stops ().size () << " stops, "
              << planned.buses () << " buses, "
              << std::lround (seconds_value (planned.round_trip ()))
              << " s round:";
    for (const BusStop& stop : planned.stops ())
      std::cerr << ' ' << stop.name << " ("
                << std::lround (meters_value (stop.along)) << ")";
    std::cerr << std::endl;
    return planned;
  }

  MachineBody
  bus_body (const BusPose& pose, const position_t& near, plan_extent_t period) {
    static const Bumper bumpers[] = {
      { displacement (Vec3 (0, 1.35f, 4.3f)), 1.3f * u::m },
      { displacement (Vec3 (0, 1.35f, 2.15f)), 1.3f * u::m },
      { displacement (Vec3 (0, 1.35f, 0.0f)), 1.3f * u::m },
      { displacement (Vec3 (0, 1.35f, -2.15f)), 1.3f * u::m },
      { displacement (Vec3 (0, 1.35f, -4.3f)), 1.3f * u::m },
    };
    MachineBody body;
    body.position = terrain::nearest_image (pose.position, near, period);
    body.forward = pose.forward;
    body.up = pose.up;
    body.velocity =
      velocity (direction_value (pose.forward) * speed_value (pose.speed));
    body.bumpers = bumpers;
    return body;
  }

  MachineBody BusLine::body (const BusPose& pose, position_t near) const {
    auto body = bus_body (pose, near, m_period);
    if (railway ()) {
      // From rail level to the roof, with the lower row close enough
      // to the tread to catch loose loads between the bogies.
      static const auto coach = [] {
        std::array<Bumper, 14> row;
        constexpr auto radius = 1.46f * u::m;
        constexpr auto pitch = 1.75f * u::m;
        for (int i = 0; i < 7; ++i) {
          const auto z = (i - 3) * pitch;
          row[i] = { displacement (meters_t {}, radius, z), radius };
          row[i + 7] = { displacement (meters_t {}, 2.45f * u::m, z), radius };
        }
        return row;
      }();
      body.bumpers = coach;
    } else if (ferry ()) {
      // The origin is the waterline. Taper the hull at both gates,
      // leaving the jetty clear, and step up to the wheelhouse amidships.
      static const Bumper hull[] = {
        { displacement (Vec3 (0, .4f, -3.9f)), 1.f * u::m },
        { displacement (Vec3 (0, .5f, -2.f)), 1.4f * u::m },
        { displacement (Vec3 (0, .5f, 0)), 1.5f * u::m },
        { displacement (Vec3 (0, .5f, 2.f)), 1.4f * u::m },
        { displacement (Vec3 (0, .4f, 3.9f)), 1.f * u::m },
        { displacement (Vec3 (0, 1.8f, -1.5f)), 1.08f * u::m },
        { displacement (Vec3 (0, 1.8f, 0)), 1.08f * u::m },
        { displacement (Vec3 (0, 1.8f, 1.5f)), 1.08f * u::m },
        { displacement (Vec3 (0, 3.45f, 0)), .85f * u::m },
      };
      body.bumpers = hull;
    }
    return body;
  }

  Mat4 bus_frame (const BusPose& pose) {
    return model_mesh::body_frame (pose.position, pose.forward, pose.up);
  }

  position_t bus_door (const BusPose& pose) {
    return position (bus_frame (pose).transform_point (bus_model::door));
  }

  displacement_t bus_seat_in_model (std::size_t seat) {
    static const std::array<displacement_t, 8> seats {
      displacement (bus_model::seat_01), displacement (bus_model::seat_02),
      displacement (bus_model::seat_03), displacement (bus_model::seat_04),
      displacement (bus_model::seat_05), displacement (bus_model::seat_06),
      displacement (bus_model::seat_07), displacement (bus_model::seat_08),
    };
    return seats[std::min<std::size_t> (seat, 7)];
  }

  position_t bus_seat (const BusPose& pose, std::size_t seat) {
    return position (bus_frame (pose).transform_point (
      displacement_value (bus_seat_in_model (seat))));
  }

  play_time_t bus_time (const GameLogicState& logic) {
    return logic.m_total_time + logic.m_bus_lead;
  }

  void
  wait_for_bus (GameLogicState& logic, const BusLine& line, std::size_t stop) {
    constexpr duration_t approach = 5.0 * si::second;
    const BusDue due = line.due (stop, bus_time (logic));
    if (!due.here && due.wait > approach)
      logic.m_bus_lead += due.wait - approach;
  }

  meters_t BusStop::distance_to (position_t at, plan_extent_t period) const {
    auto d = terrain::torus_offset (terrain::plan (sign), plan (at), period);
    if (jetty > meters_t {}) {
      const auto& v = direction_value (forward);
      const auto run = x_of (d) * v[0] + z_of (d) * v[2];
      d -= plan (moppe::along (forward, std::clamp (run, meters_t {}, jetty)));
    }
    return bus_parts::reach_of (d);
  }

  std::optional<std::size_t> bus_at_hand (const BusLine& line,
                                          const position_t& feet,
                                          play_time_t now,
                                          plan_extent_t period) {
    constexpr meters_t reach = 4.5f * u::m;
    for (std::size_t k = 0; k < line.buses (); ++k) {
      const auto bus = line.bus_at (k, now);
      if (!bus || !bus->at_stop)
        continue;
      const auto distance =
        line.railway () || line.ferry ()
          ? line.stops ()[*bus->at_stop].distance_to (feet, period)
          : bus_parts::reach_of (terrain::torus_offset (
              plan (feet), plan (bus_door (*bus)), period));
      if (distance < reach)
        return k;
    }
    return std::nullopt;
  }

  namespace {
    namespace bus_parts {
      // The ridden bus as it is now, if it runs.
      std::optional<BusPose> ridden (const GameSession& session,
                                     const BusLine& line) {
        return line.bus_at (session.logic ().m_bus,
                            bus_time (session.logic ()));
      }

      // The ferry turns about at each berth without turning: her pose
      // faces the next shore. A rider keeps the bench they sat down on,
      // so on the ferry the seat (bus_seat) names an end, 0 the one the
      // first stop's course leads with, and the pose faces it.
      BusPose ferry_end (BusPose pose, const BusLine& line, std::uint8_t end) {
        if (line.ferry () && !line.stops ().empty ())
          pose.forward = end ? -line.stops ().front ().forward
                             : line.stops ().front ().forward;
        return pose;
      }

      // The ridden bus in the copy of the world nearest `near`, so
      // boarding and crossing the loop's seam keep the seat continuous.
      BusPose
      near_copy (BusPose pose, const position_t& near, plan_extent_t period) {
        pose.position = terrain::nearest_image (pose.position, near, period);
        return pose;
      }

      void take_seat (GameLogicState& logic,
                      const BusLine& line,
                      const BusPose& pose) {
        logic.m_train_enclosure = line.railway ()
                                    ? line.tunnel_framing (pose.along)
                                    : blend_weight_t {};
        logic.m_seat_position =
          logic.m_doing == Doing::on_the_ferry ()
            // In the middle of the bench at the end she was heading for
            // when boarded (ferry_end), looking out through the gate.
            ? position (
                model_mesh::body_frame (pose.position, pose.forward, pose.up)
                  .transform_point (displacement_value (ferry_rider_seat ())))
            : logic.m_doing == Doing::on_the_train ()
                ? pose.position + quantity_cast<isq::position_vector> (
                                    along (pose.up, 2.45f * u::m))
                : bus_seat (pose, logic.m_bus_seat);
        logic.m_seat_heading = pose.forward;
        logic.m_seat_up = pose.up;
        logic.m_seat_velocity =
          velocity (direction_value (pose.forward) * speed_value (pose.speed));
      }

      // Down by the door, on the verge side, facing out.
      void step_down (GameSession& session,
                      const BusPose& pose,
                      const BusLine& line) {
        if ((line.railway () || line.ferry ()) && pose.at_stop) {
          const auto& stop = line.stops ()[*pose.at_stop];
          auto feet = stop.sign.point_for (
            terrain::world_origin, pose.position, line.period ());
          // Over the ferry's gate onto the end of the jetty, whose
          // planks lie a metre over the still water, facing the shore.
          if (line.ferry ())
            feet = terrain::at_elevation (
              plan (feet) + plan (moppe::along (stop.forward, stop.jetty)),
              terrain::surface_elevation_point (y_of (pose.position) +
                                                1.05f * u::m));
          session.walker ().spawn (
            feet, line.ferry () ? -stop.forward : left_of (stop.forward));
          session.set_mode (Doing::on_foot ());
          session.logic ().m_bus_alight = false;
          session.logic ().m_fp_eye = session.walker ().eye_position ();
          return;
        }
        const displacement_t right = displacement (
          cross (direction_value (pose.forward), direction_value (pose.up)));
        const plan_displacement_t flat = plan (right);
        const direction_t out =
          length (flat) > 1e-4f * u::m
            ? direction_of (displacement (Vec3 (
                meters_value (x_of (flat)), 0.0f, meters_value (z_of (flat)))))
            : -left_of (pose.forward);
        session.walker ().spawn (bus_door (pose) +
                                   quantity_cast<isq::position_vector> (
                                     displacement (Vec3 (0, 0.2f, 0))),
                                 out);
        session.set_mode (Doing::on_foot ());
        session.logic ().m_bus_alight = false;
        session.logic ().m_fp_eye = session.walker ().eye_position ();
      }
    }
  }

  displacement_t ferry_rider_seat () {
    return displacement ((ferry_model::seat_01 + ferry_model::seat_02) * 0.5f);
  }

  static Doing passenger_mode (const BusLine& line) {
    if (line.ferry ())
      return Doing::on_the_ferry ();
    return line.railway () ? Doing::on_the_train () : Doing::on_the_bus ();
  }

  void board_bus (GameSession& session,
                  const BusLine& line,
                  std::size_t bus,
                  std::size_t seat) {
    GameLogicState& logic = session.logic ();
    const std::optional<BusPose> pose = line.bus_at (bus, bus_time (logic));
    if (!pose)
      return;
    logic.m_bus = static_cast<std::uint8_t> (bus);
    logic.m_bus_seat = static_cast<std::uint8_t> (seat);
    if (line.ferry () && !line.stops ().empty ())
      logic.m_bus_seat =
        dot (direction_value (pose->forward),
             direction_value (line.stops ().front ().forward)) > 0
          ? 0
          : 1;
    logic.m_bus_alight = false;
    session.clear_controls ();
    session.set_mode (passenger_mode (line));
    bus_parts::take_seat (
      logic,
      line,
      bus_parts::ferry_end (bus_parts::near_copy (*pose,
                                                  session.walker ().position (),
                                                  line.period ()),
                            line,
                            logic.m_bus_seat));
  }

  void leave_bus (GameSession& session, const BusLine& line) {
    if (session.logic ().m_doing != passenger_mode (line))
      return;
    const std::optional<BusPose> pose = bus_parts::ridden (session, line);
    if (!pose || pose->at_stop)
      bus_parts::step_down (
        session,
        pose ? bus_parts::near_copy (
                 *pose, session.logic ().m_seat_position, line.period ())
             : BusPose {
                 .position = session.logic ().m_seat_position,
                 .forward = session.logic ().m_seat_heading,
               }, line);
    else
      session.logic ().m_bus_alight = !session.logic ().m_bus_alight;
  }

  void ride_bus (GameSession& session, const BusLine& line) {
    GameLogicState& logic = session.logic ();
    if (logic.m_doing != passenger_mode (line))
      return;
    const std::optional<BusPose> pose = bus_parts::ridden (session, line);
    if (!pose) {
      leave_bus (session, line);
      return;
    }
    const BusPose here = bus_parts::ferry_end (
      bus_parts::near_copy (*pose, logic.m_seat_position, line.period ()),
      line,
      logic.m_bus_seat);
    bus_parts::take_seat (logic, line, here);
    if (logic.m_bus_alight && here.at_stop)
      bus_parts::step_down (session, here, line);
  }

  std::optional<std::size_t> bus_stop_near (const BusLine& line,
                                            const position_t& at,
                                            meters_t reach,
                                            plan_extent_t period) {
    std::optional<std::size_t> nearest;
    meters_t best = reach;
    for (std::size_t i = 0; i < line.stops ().size (); ++i) {
      const meters_t d = line.stops ()[i].distance_to (at, period);
      if (d < best) {
        best = d;
        nearest = i;
      }
    }
    return nearest;
  }
}
