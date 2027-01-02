#include <moppe/game/way_back.hh>

#include <moppe/game/bus.hh>
#include <moppe/game/crane_truck.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/rest_visits.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/mov/helicopter.hh>
#include <moppe/mov/rigid_bike.hh>
#include <moppe/spatial/finite.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <limits>
#include <type_traits>
#include <vector>

namespace moppe::game {
  namespace {
    // Named apart: the unity build joins this file's helpers with
    // parking's.
    namespace way_back_parts {
      constexpr proportion_t whole = 1.0f * proportion[one];

      using spatial::moved;

      meters_t height_of (const position_t& at) {
        return position_value (at)[1] * u::m;
      }

      direction_t upward () {
        return unit_direction (Vec3 (0, 1, 0));
      }

      using spatial::left_of;

      direction_t bearing_direction (radians_t angle) {
        return unit_direction (Vec3 (std::cos (radians_value (angle)),
                                     0.0f,
                                     std::sin (radians_value (angle))));
      }

      plan_direction_t plan_bearing (radians_t angle) {
        return plan_unit_direction (Vec2 (std::cos (radians_value (angle)),
                                          std::sin (radians_value (angle))));
      }

      direction_t safe_unit (const Vec3& v, const direction_t& fallback) {
        return length2 (v) > 1e-8f ? unit_direction (normalized (v)) : fallback;
      }

      // `d` on the level, as a way, or `otherwise` where it stands near
      // upright.
      direction_t level_way (const displacement_t& d,
                             const direction_t& otherwise) {
        const displacement_t flat =
          displacement (lift (plan (displacement_value (d))));
        return length (displacement_value (flat)) > 0.01f ? direction_of (flat)
                                                          : otherwise;
      }

      bool clear_of_peers (const WorldGround& ground,
                           const plan_position_t& at,
                           std::span<const position_t> avoid,
                           meters_t room) {
        const square_meters_t limit = room * room;
        const plan_extent_t period = ground.period ();
        for (const position_t& other : avoid) {
          const plan_displacement_t apart =
            terrain::torus_offset (at, plan (other), period);
          if (dot (apart, apart) < limit)
            return false;
        }
        return true;
      }

      std::vector<meters_t>
      ring_radii (meters_t start, meters_t mid, meters_t far, meters_t limit) {
        std::vector<meters_t> radii;
        for (meters_t r = start; r <= limit;) {
          radii.push_back (r);
          if (r < mid)
            r += start;
          else if (r < far)
            r += 2.0f * start;
          else
            r += 4.0f * start;
        }
        return radii;
      }

      // The cubic Bézier from `a` to `d`, drawn toward `b` and then `c`, at
      // `s` of the way.
      position_t bezier (const position_t& a,
                         const position_t& b,
                         const position_t& c,
                         const position_t& d,
                         proportion_t s) {
        const proportion_t r = whole - s;
        return a + (b - a) * (3.0f * (r * r * s).numerical_value_in (one)) +
               (c - a) * (3.0f * (r * s * s).numerical_value_in (one)) +
               (d - a) * (s * s * s).numerical_value_in (one);
      }
    }
  }
  namespace wb = way_back_parts;

  std::optional<RoadsidePlace>
  roadside_near (const BusLine& line,
                 const WorldGround& ground,
                 const position_t& from,
                 std::span<const position_t> avoid) {
    const plan_extent_t period = ground.period ();
    const std::optional<std::size_t> stop = bus_stop_near (
      line, from, std::numeric_limits<float>::infinity () * u::m, period);
    if (!stop)
      return std::nullopt;
    const BusStop& at = line.stops ()[*stop];
    // A bus's length and more short of the stop, and over the line onto
    // the half no bus drives on; step further along the road if a peer is
    // already parked there.
    const meters_t aside = 1.7f * u::m;
    constexpr std::array<meters_t, 8> road_slots {
      14.0f * u::m, 22.0f * u::m, 30.0f * u::m, 6.0f * u::m,
      38.0f * u::m, 46.0f * u::m, -8.0f * u::m, 54.0f * u::m,
    };
    meters_t where = at.along - road_slots[0];
    direction_t heading = line.direction (where);
    position_t machine =
      wb::moved (line.point (where), along (wb::left_of (heading), aside));
    for (const meters_t short_of : road_slots) {
      const meters_t along_road = at.along - short_of;
      const direction_t dir = line.direction (along_road);
      const position_t candidate =
        wb::moved (line.point (along_road), along (wb::left_of (dir), aside));
      if (wb::clear_of_peers (ground, plan (candidate), avoid, 6.5f * u::m)) {
        where = along_road;
        heading = dir;
        machine = candidate;
        break;
      }
    }
    RoadsidePlace place;
    place.stop = *stop;
    place.heading = heading;
    place.machine =
      at_height (terrain::nearest_image (plan (machine), plan (from), period),
                 wb::height_of (machine));
    plan_position_t feet =
      (terrain::plan (at.sign) + plan (along (heading, -6.0f * u::m)))
        .point_for (terrain::world_plan_origin, plan (from), period);
    for (const meters_t back :
         { -6.0f * u::m, -8.5f * u::m, -3.5f * u::m, -11.0f * u::m }) {
      const plan_position_t candidate =
        (terrain::plan (at.sign) + plan (along (heading, back)))
          .point_for (terrain::world_plan_origin, plan (from), period);
      if (wb::clear_of_peers (ground, candidate, avoid, 2.2f * u::m)) {
        feet = candidate;
        break;
      }
    }
    place.feet =
      terrain::at_elevation (feet, ground.elevation (feet) + 0.1f * u::m);
    place.destination = "bus stop";
    return place;
  }

  std::optional<RoadsidePlace>
  snowfield_near (const WorldGround& ground,
                  const position_t& from,
                  std::span<const position_t> avoid) {
    constexpr proportion_t min_spawn_snow = 0.55f * proportion[one];
    constexpr proportion_t min_run_snow = 0.45f * proportion[one];
    const plan_extent_t period = ground.period ();

    const auto snow_surface = [&] (const plan_position_t& p) -> meters_t {
      const terrain::SurfaceElevation s =
        ground.frozen_water (p) ? ground.still_water (p) : ground.elevation (p);
      return meters_t (s.delta_from_zero ());
    };

    const auto snow_ray = [&] (const plan_position_t& p,
                               meters_t h,
                               const plan_direction_t& way) -> scale_factor_t {
      meters_t last = h;
      scale_factor_t run = 0.0f * scale_factor[one];
      for (int step = 1; step <= 8; ++step) {
        const plan_position_t q = p + along (way, step * 22.0f * u::m);
        if (ground.water_depth (q) > terrain::ElevationChange {} &&
            !ground.frozen_water (q))
          break;
        const proportion_t snow = ground.snow_cover (q);
        if (snow < min_run_snow)
          break;
        const meters_t next = snow_surface (q);
        const meters_t step_drop = abs (next - last);
        if (step_drop > 7.5f * u::m)
          break;
        if (step <= 3 && !ground.frozen_water (q) &&
            !ground.open (q, 2.6f * u::m, 1.5f * u::m))
          break;
        const proportion_t smooth =
          wb::whole - std::clamp (proportion_t (step_drop / (7.5f * u::m)),
                                  0.0f * proportion[one],
                                  wb::whole);
        run += scale_factor_t (
          snow * (0.65f * scale_factor[one] +
                  0.35f * smooth.numerical_value_in (one) * scale_factor[one]));
        last = next;
      }
      return run;
    };

    struct SnowCandidate {
      plan_position_t at {};
      direction_t heading = unit_direction (Vec3 (0, 0, 1));
      scale_factor_t score = 0.0f * scale_factor[one];
    };

    const auto evaluate =
      [&] (const plan_position_t& p,
           scale_factor_t min_run) -> std::optional<SnowCandidate> {
      const bool frozen = ground.frozen_water (p);
      if (ground.water_depth (p) > terrain::ElevationChange {} && !frozen)
        return std::nullopt;
      const proportion_t snow_here = ground.snow_cover (p);
      if (snow_here < min_spawn_snow)
        return std::nullopt;
      if (!frozen && !ground.open (p, 3.8f * u::m, 1.4f * u::m))
        return std::nullopt;
      if (!wb::clear_of_peers (ground, p, avoid, 7.0f * u::m))
        return std::nullopt;
      const meters_t h = snow_surface (p);
      scale_factor_t best_run = -1.0f * scale_factor[one];
      direction_t best_dir = unit_direction (Vec3 (0, 0, 1));
      for (int bearing = 0; bearing < 16; ++bearing) {
        const radians_t a = bearing * (PI / 8.0f) * u::rad;
        const scale_factor_t run = snow_ray (p, h, wb::plan_bearing (a));
        if (run > best_run) {
          best_run = run;
          best_dir = wb::bearing_direction (a);
        }
      }
      if (best_run < min_run)
        return std::nullopt;
      return SnowCandidate { p, best_dir, best_run };
    };

    std::optional<SnowCandidate> chosen;
    const plan_position_t origin = plan (from);
    for (const meters_t r : wb::ring_radii (
           16.0f * u::m, 160.0f * u::m, 640.0f * u::m, 1600.0f * u::m)) {
      const int around = std::clamp (
        static_cast<int> (2.0f * PI * meters_value (r) / 28.0f), 12, 64);
      for (int k = 0; k < around; ++k) {
        const radians_t a = (2.0f * PI * k / around) * u::rad;
        const plan_position_t p = origin + along (wb::plan_bearing (a), r);
        if (const std::optional<SnowCandidate> c =
              evaluate (p, 1.5f * scale_factor[one]))
          if (!chosen || c->score > chosen->score)
            chosen = *c;
      }
      if (chosen)
        break;
    }

    // Fallback when far from any mountain snowpack: coarse periodic scan
    // taking the nearest rideable snowfield across the world.
    if (!chosen) {
      const auto& domain = ground.surface ().domain ();
      constexpr int grid = 64;
      square_meters_t best_d2 = std::numeric_limits<float>::infinity () * u::m2;
      for (int z = 0; z < grid; ++z)
        for (int x = 0; x < grid; ++x) {
          const plan_position_t raw = plan_position (
            domain.period_x () * x / grid, domain.period_z () * z / grid);
          const plan_position_t p =
            terrain::nearest_image (raw, origin, period);
          const plan_displacement_t d = p - origin;
          const square_meters_t d2 = dot (d, d);
          if (d2 >= best_d2)
            continue;
          if (const std::optional<SnowCandidate> c =
                evaluate (p, 1.0f * scale_factor[one])) {
            best_d2 = d2;
            chosen = *c;
          }
        }
    }

    if (!chosen)
      return std::nullopt;
    const plan_position_t at =
      terrain::nearest_image (chosen->at, origin, period);
    const position_t spot = at_height (at, snow_surface (at));
    RoadsidePlace place;
    place.machine = spot;
    place.feet = wb::moved (spot, along (wb::upward (), 0.1f * u::m));
    place.heading = chosen->heading;
    place.destination = "snowfield";
    return place;
  }

  std::optional<RoadsidePlace> water_near (const WorldGround& ground,
                                           const position_t& from,
                                           meters_t min_depth,
                                           std::span<const position_t> avoid) {
    const plan_extent_t period = ground.period ();
    const meters_t run_depth = std::max (0.55f * u::m, min_depth - 0.1f * u::m);

    const auto navigable = [&] (const plan_position_t& p, meters_t depth) {
      return !ground.frozen_water (p) && ground.water_depth (p) >= depth;
    };

    const auto water_ray = [&] (const plan_position_t& p,
                                radians_t a) -> meters_t {
      const plan_direction_t ahead = wb::plan_bearing (a);
      const plan_direction_t left = wb::plan_bearing (a + 0.30f * u::rad);
      const plan_direction_t right = wb::plan_bearing (a - 0.30f * u::rad);
      meters_t reach = 0.0f * u::m;
      for (const meters_t step : { 10.0f * u::m,
                                   22.0f * u::m,
                                   36.0f * u::m,
                                   54.0f * u::m,
                                   76.0f * u::m }) {
        if (!navigable (p + along (ahead, step), run_depth))
          break;
        if (step <= 36.0f * u::m &&
            (!navigable (p + along (left, step * 0.7f), run_depth) ||
             !navigable (p + along (right, step * 0.7f), run_depth)))
          break;
        reach = step;
      }
      return reach;
    };

    struct WaterCandidate {
      plan_position_t at {};
      direction_t heading = unit_direction (Vec3 (0, 0, 1));
      meters_t reach = 0.0f * u::m;
    };

    const auto evaluate =
      [&] (const plan_position_t& p,
           meters_t min_reach) -> std::optional<WaterCandidate> {
      if (!navigable (p, min_depth) ||
          !wb::clear_of_peers (ground, p, avoid, 6.5f * u::m))
        return std::nullopt;
      meters_t best_reach = 0.0f * u::m;
      direction_t best_dir = unit_direction (Vec3 (0, 0, 1));
      for (int bearing = 0; bearing < 16; ++bearing) {
        const radians_t a = bearing * (PI / 8.0f) * u::rad;
        const meters_t reach = water_ray (p, a);
        if (reach > best_reach) {
          best_reach = reach;
          best_dir = wb::bearing_direction (a);
        }
      }
      if (best_reach < min_reach)
        return std::nullopt;
      return WaterCandidate { p, best_dir, best_reach };
    };

    std::optional<WaterCandidate> chosen;
    const plan_position_t origin = plan (from);
    for (const meters_t r : wb::ring_radii (
           8.0f * u::m, 80.0f * u::m, 320.0f * u::m, 1600.0f * u::m)) {
      const int around = std::clamp (
        static_cast<int> (2.0f * PI * meters_value (r) / 14.0f), 12, 72);
      for (int k = 0; k < around; ++k) {
        const radians_t a = (2.0f * PI * k / around) * u::rad;
        const plan_position_t p = origin + along (wb::plan_bearing (a), r);
        if (const std::optional<WaterCandidate> c = evaluate (p, 22.0f * u::m))
          if (!chosen || c->reach > chosen->reach)
            chosen = *c;
      }
      if (chosen)
        break;
    }

    if (!chosen) {
      const auto& domain = ground.surface ().domain ();
      constexpr int grid = 64;
      square_meters_t best_d2 = std::numeric_limits<float>::infinity () * u::m2;
      for (int z = 0; z < grid; ++z)
        for (int x = 0; x < grid; ++x) {
          const plan_position_t raw = plan_position (
            domain.period_x () * x / grid, domain.period_z () * z / grid);
          const plan_position_t p =
            terrain::nearest_image (raw, origin, period);
          const plan_displacement_t d = p - origin;
          const square_meters_t d2 = dot (d, d);
          if (d2 >= best_d2)
            continue;
          if (const std::optional<WaterCandidate> c =
                evaluate (p, 22.0f * u::m)) {
            best_d2 = d2;
            chosen = *c;
          }
        }
    }

    if (!chosen)
      return std::nullopt;
    const plan_position_t at =
      terrain::nearest_image (chosen->at, origin, period);
    const meters_t level =
      terrain::surface_elevation_value (ground.still_water (at)) * u::m;
    RoadsidePlace place;
    place.machine = at_height (at, level);
    place.feet = place.machine;
    place.heading = chosen->heading;
    place.water_level = level;
    place.destination = "open water";
    return place;
  }

  std::optional<RoadsidePlace>
  clearing_near (const WorldGround& ground,
                 const position_t& from,
                 std::span<const position_t> avoid) {
    const plan_extent_t period = ground.period ();
    const plan_position_t origin = plan (from);
    const meters_t room = mov::Helicopter::rotor_radius + 2.5f * u::m;
    constexpr meters_t relief = 1.0f * u::m;

    const auto corridor_score = [&] (const plan_position_t& p,
                                     meters_t h,
                                     const plan_direction_t& way) -> meters_t {
      meters_t score = 0.0f * u::m;
      for (const meters_t step : { 14.0f * u::m, 28.0f * u::m, 45.0f * u::m }) {
        const plan_position_t q = p + along (way, step);
        const meters_t hq (ground.elevation (q).delta_from_zero ());
        if (hq > h + 0.25f * step)
          break;
        score += 12.0f * u::m + std::max (0.0f * u::m, h - hq);
      }
      return score;
    };

    std::optional<plan_position_t> chosen;
    direction_t chosen_heading = unit_direction (Vec3 (0, 0, 1));
    meters_t best_corridor = -1.0f * u::m;
    for (const meters_t r : wb::ring_radii (
           12.0f * u::m, 120.0f * u::m, 360.0f * u::m, 800.0f * u::m)) {
      const int around = std::clamp (
        static_cast<int> (2.0f * PI * meters_value (r) / 18.0f), 12, 64);
      for (int k = 0; k < around; ++k) {
        const radians_t a = (2.0f * PI * k / around) * u::rad;
        const plan_position_t p = origin + along (wb::plan_bearing (a), r);
        if (!ground.open (p, room, relief) ||
            !wb::clear_of_peers (ground, p, avoid, 10.0f * u::m))
          continue;
        const meters_t h (ground.elevation (p).delta_from_zero ());
        for (int bearing = 0; bearing < 16; ++bearing) {
          const radians_t b = bearing * (PI / 8.0f) * u::rad;
          const meters_t score = corridor_score (p, h, wb::plan_bearing (b));
          if (score > best_corridor) {
            best_corridor = score;
            chosen = p;
            chosen_heading = wb::bearing_direction (b);
          }
        }
      }
      if (chosen)
        break;
    }

    if (!chosen)
      return std::nullopt;
    const plan_position_t at = terrain::nearest_image (*chosen, origin, period);
    const position_t spot = terrain::at_elevation (at, ground.elevation (at));
    RoadsidePlace place;
    place.machine = spot;
    place.feet = wb::moved (spot, along (wb::upward (), 0.1f * u::m));
    place.heading = chosen_heading;
    place.destination = "clearing";
    return place;
  }

  std::optional<RoadsidePlace>
  rescue_place_for (const GameSession& session,
                    const BusLine& line,
                    const WorldGround& ground,
                    const position_t& from,
                    std::span<const position_t> avoid) {
    const Doing doing = session.logic ().m_doing;
    if (const std::optional<Machine> machine = driven_machine (doing)) {
      if (machine_kind (*machine).medium == Medium::air) {
        if (const auto pad = clearing_near (ground, from, avoid))
          return pad;
      } else {
        switch (*machine) {
        case Machine::snowmobile:
          if (const auto snow = snowfield_near (ground, from, avoid))
            return snow;
          break;
        case Machine::boat:
          if (const auto water = water_near (ground, from, 0.85f * u::m, avoid))
            return water;
          break;
        case Machine::jet_ski:
          if (const auto water = water_near (ground, from, 0.70f * u::m, avoid))
            return water;
          break;
        default:
          break;
        }
      }
    }
    if (const auto road = roadside_near (line, ground, from, avoid))
      return road;
    return clearing_near (ground, from, avoid);
  }

  bool can_take_way_back (const GameSession& session) {
    const GameLogicState& logic = session.logic ();
    return !logic.m_doing.on_transit () &&
           logic.m_doing.way != Doing::Way::passenger && !logic.m_camp.resting;
  }

  bool arrives_on_foot (const GameSession& session,
                        const RoadsidePlace& place) {
    const Doing doing = session.logic ().m_doing;
    if (doing == Doing::gliding ())
      return !session.glider ().bike_attached ();
    if (const std::optional<Machine> machine = driven_machine (doing))
      return machine_kind (*machine).medium == Medium::water &&
             !place.water_level.has_value ();
    return true;
  }

  bool arrives_on_foot (const GameSession& session) {
    return arrives_on_foot (session, RoadsidePlace {});
  }

  void set_down (GameSession& session, const RoadsidePlace& place) {
    GameLogicState& logic = session.logic ();
    logic.m_tyre_trace.lift ();
    leave_visit (session);
    if (logic.m_haul.active)
      let_go_rope (session);
    let_load_go (session);
    if (logic.m_doing == Doing::driving (Machine::crane_truck))
      fold_crane (session);
    if (logic.m_fire_hose)
      drop_fire_hose (session);
    logic.m_heli_bucket = false;
    logic.m_heli_bucket_dumping = false;
    logic.m_heli_bucket_scooping = false;
    logic.m_fishing.line.phase = Line::Phase::idle;
    // Gliding with the bike under the wing, the bike comes along.
    if (logic.m_doing == Doing::gliding () &&
        session.glider ().bike_attached ()) {
      session.glider ().drop_bike ();
      session.set_mode (Doing::driving (Machine::bike));
    }
    if (arrives_on_foot (session, place)) {
      if (const std::optional<Machine> afloat = driven_machine (logic.m_doing))
        step_out (session, *afloat);
      session.set_mode (Doing::on_foot ());
      session.walker ().spawn (place.feet, place.heading);
      return;
    }
    const Machine machine = logic.m_doing.machine;
    logic.m_trouble[static_cast<std::size_t> (machine)] =
      Trouble { .anchor = place.machine };
    visit (session.fleet (), machine, [&] (Machine m, auto& body) {
      using Body = std::remove_cvref_t<decltype (body)>;
      if constexpr (std::same_as<Body, mov::Vehicle>) {
        const mov::BikeRig& rig = m == Machine::mountain_bike
                                    ? mov::mountain_bike_rig
                                  : m == Machine::long_john ? mov::long_john_rig
                                                            : mov::trail90_rig;
        body.set_heading (direction_value (place.heading));
        body.reset (position_value (
          wb::moved (place.machine,
                     along (wb::upward (),
                            rig.ride_height () *
                                logic.m_customization.avatar.vehicle_scale (m)
                                  .numerical_value_in (one) +
                              0.02f * u::m))));
      } else if constexpr (requires {
                             body.place (place.machine,
                                         place.heading,
                                         *place.water_level);
                           }) {
        body.place (place.machine,
                    place.heading,
                    place.water_level.value_or (wb::height_of (place.machine)));
      } else if constexpr (requires {
                             body.place (place.machine, place.heading);
                           }) {
        body.place (place.machine, place.heading);
      }
    });
  }

  RoadsidePlace sandbox_arrival (const GameSession& session,
                                 const WorldGround& ground,
                                 plan_position_t target,
                                 direction_t heading) {
    const auto machine = driven_machine (session.logic ().m_doing);
    const auto room = machine ? 3.2f * u::m : 1.f * u::m;
    const bool boat =
      machine && machine_kind (*machine).medium == Medium::water;
    const auto level =
      terrain::surface_elevation_value (ground.still_water (target)) * u::m;
    const bool afloat = boat && level > y_of (ground.on_ground (target)) &&
                        !ground.frozen_water (target);
    const auto at = afloat ? at_height (target, level)
                           : ground.on_ground (ground.open_near (
                               target, room, 2.f * u::m, 18.f * u::m));
    RoadsidePlace place { .machine = at, .feet = at, .heading = heading };
    if (boat)
      place.water_level = y_of (at);
    return place;
  }

  void teleport_to (GameSession& session,
                    const WorldGround& ground,
                    const plan_position_t& target) {
    if (!std::isfinite (meters_value (x_of (target))) ||
        !std::isfinite (meters_value (z_of (target))))
      return;
    GameLogicState& logic = session.logic ();
    logic.m_tyre_trace.lift ();
    leave_visit (session);
    if (logic.m_haul.active)
      let_go_rope (session);
    let_load_go (session);
    if (logic.m_doing == Doing::driving (Machine::crane_truck))
      fold_crane (session);
    if (logic.m_fire_hose)
      drop_fire_hose (session);
    logic.m_fishing.line.phase = Line::Phase::idle;

    const direction_t heading = wb::level_way (
      displacement (direction_value (session.subject_heading ())),
      unit_direction (Vec3 (0.0f, 0.0f, 1.0f)));

    // A map pick at a start gate faces the vehicle down the run. Keep
    // the rider in the current copy of the world across a seam.
    if (logic.m_doing == Doing::driving (Machine::bike) ||
        logic.m_doing == Doing::driving (Machine::mountain_bike) ||
        logic.m_doing == Doing::driving (Machine::rally_car)) {
      for (const auto& run : ground.generated.trails ().downhills) {
        const auto start = terrain::nearest_image (
          run.points[run.start], target, ground.period ());
        if (hypot (target - start) <= 12.f * u::m) {
          set_down (
            session,
            { .machine = ground.on_ground (start),
              .heading = unit_direction (lift (plan_value (run.heading ()))) });
          return;
        }
      }
    }

    // A pick can be on a constructed surface, including a bridge over
    // open water. Test and place on the same support the tyres will meet.
    const meters_t ground_y = y_of (ground.on_ground (target));
    const meters_t water_y =
      terrain::surface_elevation_value (ground.still_water (target)) * u::m;
    const meters_t depth = water_y - ground_y;
    const bool frozen = ground.frozen_water (target);
    const bool open_water = depth > 0.35f * u::m && !frozen;
    const meters_t top_y = std::max (ground_y, water_y);
    const auto road = ground.generated.road_surface ().nearest (target);
    const bool deck = road.found && road.bridge &&
                      abs (road.across) <= road.half_width + road.shoulder;
    const auto land = [&] (meters_t room, meters_t relief, meters_t range) {
      // The dry-land search rejects water under a bridge or ice sheet.
      if (frozen || deck)
        return at_height (target, top_y);
      return ground.on_ground (ground.open_near (target, room, relief, range));
    };

    const Doing doing = logic.m_doing;
    if (doing == Doing::gliding ()) {
      const position_t air = at_height (target, top_y + 90.0f * u::m);
      const bool carry_bike = session.glider ().bike_attached ();
      session.glider ().launch (
        air, velocity (direction_value (heading) * 18.0f), heading, carry_bike);
      if (carry_bike) {
        session.bike ().set_heading (direction_value (heading));
        const meters_t hang =
          mov::Glider::bike_hang *
          logic.m_customization.avatar.scale ().numerical_value_in (one);
        session.bike ().reset (
          position_value (wb::moved (air, along (wb::upward (), -hang))));
      }
      return;
    }
    if (doing == Doing::parachuting ()) {
      const position_t air = at_height (target, top_y + 90.0f * u::m);
      session.parachute ().deploy (
        air, velocity (direction_value (heading) * 6.0f), heading);
      return;
    }
    if (doing == Doing::pogoing ()) {
      if (open_water) {
        session.set_mode (Doing::on_foot ());
        session.walker ().spawn (at_height (target, water_y), heading);
      } else {
        const auto spot = land (1.0f * u::m, 2.0f * u::m, 8.0f * u::m);
        session.pogo ().spawn (
          wb::moved (spot, along (wb::upward (), .30f * u::m)), heading);
      }
      return;
    }
    if (const std::optional<Machine> driven = driven_machine (doing);
        driven && machine_kind (*driven).medium == Medium::air) {
      visit (session.fleet (), *driven, [&] (Machine m, auto& craft) {
        if constexpr (std::same_as<std::remove_cvref_t<decltype (craft)>,
                                   mov::Helicopter>) {
          const bool keep_air =
            open_water || craft.altitude () > 2.0f * u::m ||
            (m == Machine::helicopter && logic.m_heli_bucket);
          if (keep_air) {
            const position_t hover = at_height (target, top_y + 22.0f * u::m);
            craft.place (hover, heading);
            mov::Helicopter::State hs = craft.state ();
            hs.body.position = position_value (hover);
            hs.body.linear_velocity = Vec3 ();
            hs.body.angular_velocity = Vec3 ();
            hs.rotor = 1.0f * proportion[one];
            hs.parked = false;
            hs.grounded = false;
            hs.asleep = false;
            craft.restore (hs);
            logic.m_trouble[static_cast<std::size_t> (m)] =
              Trouble { .anchor = hover };
          } else {
            const auto at = land (4.5f * u::m, 1.4f * u::m, 22.0f * u::m);
            craft.place (at, heading);
            logic.m_trouble[static_cast<std::size_t> (m)] =
              Trouble { .anchor = at };
          }
        }
      });
      return;
    }
    if (const std::optional<Machine> driven = driven_machine (doing)) {
      const MachineKind& kind = machine_kind (*driven);
      if (kind.medium == Medium::water) {
        if (depth > 0.55f * u::m && !frozen) {
          RoadsidePlace place {
            .machine = at_height (target, water_y),
            .feet = at_height (target, water_y),
            .heading = heading,
            .water_level = water_y,
            .destination = "map",
          };
          set_down (session, place);
        } else {
          const auto spot = land (1.0f * u::m, 2.0f * u::m, 10.0f * u::m);
          step_out (session, *driven);
          session.set_mode (Doing::on_foot ());
          session.walker ().spawn (
            wb::moved (spot, along (wb::upward (), .08f * u::m)), heading);
        }
        return;
      }
      // Land vehicle: keep the vehicle on dry land or ice; step out swimming
      // if teleporting directly into open water.
      if (open_water) {
        step_out (session, *driven);
        session.set_mode (Doing::on_foot ());
        session.walker ().spawn (at_height (target, water_y), heading);
        return;
      }
      const auto spot = land (3.2f * u::m, 1.6f * u::m, 18.0f * u::m);
      RoadsidePlace place {
        .machine = spot,
        .feet = wb::moved (spot, along (wb::upward (), .08f * u::m)),
        .heading = heading,
        .destination = "map",
      };
      set_down (session, place);
      return;
    }

    // On foot, bus, or passenger: step onto foot at the clicked spot.
    session.set_mode (Doing::on_foot ());
    if (open_water) {
      session.walker ().spawn (at_height (target, water_y), heading);
    } else {
      const auto spot = land (0.9f * u::m, 2.5f * u::m, 8.0f * u::m);
      session.walker ().spawn (
        wb::moved (spot, along (wb::upward (), .08f * u::m)), heading);
    }
  }

  void WayBack::start (const FrameCameraReading& from,
                       const position_t& subject,
                       const position_t& to,
                       const RoadsidePlace& place,
                       const WorldGround& ground) {
    if (!spatial::finite (from.position) || !spatial::finite (subject) ||
        !spatial::finite (to))
      return;
    m_from = from;
    m_subject = subject;
    const plan_position_t to_near =
      terrain::nearest_image (plan (to), plan (subject), ground.period ());
    m_to = at_height (to_near, wb::height_of (to));
    m_place = place;
    const plan_displacement_t way = to_near - plan (subject);
    m_across = displacement (lift (plan_value (way)));
    // Clear of the highest ground on the way, and over both ends' eyes,
    // by more the further it goes.
    meters_t highest =
      std::max (wb::height_of (from.position), wb::height_of (to));
    constexpr int samples = 48;
    for (int i = 0; i <= samples; ++i) {
      const plan_position_t p =
        plan (subject) + way * (static_cast<float> (i) / samples);
      highest = std::max (
        highest,
        terrain::surface_elevation_value (ground.elevation (p)) * u::m);
    }
    const meters_t distance = length (way);
    const meters_t clearance =
      std::clamp (0.35f * distance + 15.0f * u::m, 22.0f * u::m, 380.0f * u::m);
    m_top = at_height (plan (subject) + way * 0.5f, highest + clearance);
    m_length =
      std::clamp (seconds_t (2.2f * u::s + distance / (180.0f * u::m / u::s)),
                  2.4f * u::s,
                  9.5f * u::s);
    m_elapsed = 0.0f * u::s;
    m_arrived = false;
    m_active = true;
  }

  bool WayBack::tick (seconds_t dt) {
    if (!m_active || !std::isfinite (seconds_value (dt)) || dt <= 0.0f * u::s)
      return false;
    m_elapsed += dt;
    if (m_elapsed >= m_length)
      m_active = false;
    if (m_arrived || m_elapsed < 0.5f * m_length)
      return false;
    m_arrived = true;
    return true;
  }

  proportion_t WayBack::progress () const {
    if (!(m_length > 0.0f * u::s) || !std::isfinite (seconds_value (m_elapsed)))
      return wb::whole;
    return std::clamp ((m_elapsed / m_length).numerical_value_in (one) *
                         proportion[one],
                       0.0f * proportion[one],
                       wb::whole);
  }

  proportion_t WayBack::motion_blur () const {
    const proportion_t t = progress ();
    return quantity_cast<proportion> (t * (wb::whole - t));
  }

  FrameCameraReading WayBack::camera (const FrameCameraReading& play,
                                      const WorldGround& ground) const {
    const proportion_t t = progress ();
    const proportion_t eased = band (0.0f * u::s, m_length, m_elapsed);
    // Most of the way up to the top, and back from what it looked at a
    // little: the zoom out of the view, or the way down into it.
    const auto lifted = [&] (const position_t& eye,
                             const position_t& looked_at) {
      const meters_t climb = wb::height_of (m_top) - wb::height_of (eye);
      const direction_t back = wb::level_way (
        displacement (position_value (eye) - position_value (looked_at)),
        wb::upward ());
      return wb::moved (wb::moved (eye, along (back, 0.25f * climb)),
                        along (wb::upward (), 0.9f * climb));
    };
    // Over the top it goes level, the way across.
    const displacement_t pass = m_across * 0.22f;
    position_t eye =
      !m_arrived
        ? wb::bezier (m_from.position,
                      lifted (m_from.position, m_subject),
                      wb::moved (m_top, pass * -1.0f),
                      m_top,
                      std::min (2.0f * eased, wb::whole))
        : wb::bezier (m_top,
                      wb::moved (m_top, pass),
                      lifted (play.position, m_to),
                      play.position,
                      std::max (2.0f * eased - wb::whole, 0.0f * wb::whole));
    // Well clear of the ground it flies over, and as near it as play's
    // view at the ends.
    const proportion_t mid =
      quantity_cast<proportion> (4.0f * t * (wb::whole - t));
    const meters_t floor =
      terrain::surface_elevation_value (ground.elevation (plan (eye))) * u::m +
      1.2f * u::m * mid.numerical_value_in (one) +
      30.0f * u::m * (mid * mid).numerical_value_in (one);
    if (wb::height_of (eye) < floor)
      eye = at_height (plan (eye), floor);

    // It looks at where the player was, then ahead on the way to where
    // they come down, leaning the way it goes; from play's view at first,
    // and into it at the last.
    const position_t aim =
      m_subject +
      (m_to - m_subject) * band (0.1f * m_length, 0.65f * m_length, m_elapsed)
                             .numerical_value_in (one);
    const direction_t travel = wb::level_way (
      m_across,
      wb::level_way (displacement (direction_value (m_from.forward)),
                     unit_direction (Vec3 (0, 0, 1))));
    const direction_t aim_dir =
      wb::safe_unit (position_value (aim) - position_value (eye), travel);
    const direction_t look = wb::safe_unit (
      direction_value (aim_dir) + direction_value (travel) * 0.15f, travel);
    const proportion_t leaving =
      wb::whole - band (0.0f * u::s, 0.2f * m_length, m_elapsed);
    const proportion_t landing = band (0.8f * m_length, m_length, m_elapsed);
    const direction_t forward = wb::safe_unit (
      direction_value (m_from.forward) * leaving.numerical_value_in (one) +
        direction_value (play.forward) * landing.numerical_value_in (one) +
        direction_value (look) *
          (wb::whole - leaving - landing).numerical_value_in (one),
      look);

    FrameCameraReading shot;
    shot.position = eye;
    shot.forward = forward;
    // A little wider over the top, as it zooms out.
    shot.field_of_view =
      lerp (m_from.field_of_view, play.field_of_view, eased) +
      12.0f * u::deg * mid.numerical_value_in (one);
    shot.view =
      Mat4::look_at (position_value (eye),
                     position_value (eye) + direction_value (forward) * 100.0f,
                     Vec3 (0, 1, 0));
    return shot;
  }
}
