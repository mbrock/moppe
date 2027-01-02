// The demo autopilot (demo_pilot.hh).

#include <moppe/environment.hh>
#include <moppe/game/crane_truck.hh>
#include <moppe/game/crane_truck_model.hh>
#include <moppe/game/demo_pilot.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/spatial/geometry.hh>

#include <charconv>
#include <cmath>
#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <string_view>

namespace moppe::game {
  namespace {
    direction_t safe_right_of (const direction_t& heading) {
      const direction_t level =
        spatial::level_dir (heading, unit_direction (Vec3 (0, 0, -1)));
      return -spatial::left_of (level);
    }

    // Steer to the side the nearest contact pushes. The snowmobile
    // looks further and needs a wider gap than a trail bike.
    control_signal_t steer_clear (const WorldGround& ground,
                                  position_t at,
                                  direction_t heading,
                                  control_signal_t turn,
                                  scale_factor_t size,
                                  meters_t radius,
                                  std::initializer_list<meters_t> probes) {
      const auto top =
        as_move (displacement ({}, scaled_by (1.5f * u::m, size), {}));
      radius = scaled_by (radius, size);
      for (const meters_t ahead : probes) {
        const position_t probe =
          at + as_move (along (heading, scaled_by (ahead, size)));
        const auto contact = ground.trunks.collide (probe, probe + top, radius);
        if (contact.hit) {
          const direction_t right = safe_right_of (heading);
          return (dot (direction_value (contact.normal),
                       direction_value (right)) >= 0.f
                    ? 1.f
                    : -1.f) *
                 control_signal[one];
        }
      }
      return turn;
    }
  }

  DemoOptions
  DemoOptions::parse (std::string_view name, const char* road, bool remote) {
    DemoOptions options { .name = std::string (name), .remote = remote };
    // A pump run needs a clear reach in front of the cab or behind
    // the reel. Explicit marks and "off" still take precedence.
    if (!road &&
        (name == "fire_truck" || name == "fire_hose" || name == "pogo_hose"))
      options.automatic_road = true;
    if (road && *road) {
      if (std::string_view (road) == "auto") {
        options.automatic_road = true;
      } else {
        char* end = nullptr;
        const meters_t at = std::strtof (road, &end) * u::m;
        if (end != road && !*end && std::isfinite (meters_value (at)))
          options.road_mark = at;
        if (end != road && *end == ',' && std::isfinite (meters_value (at))) {
          const char* second = end + 1;
          const auto z = std::strtof (second, &end) * u::m;
          if (end != second && *end == ',' &&
              std::isfinite (meters_value (z))) {
            const char* third = end + 1;
            const auto bearing = std::strtof (third, &end) * u::deg;
            if (end != third && !*end &&
                std::isfinite (bearing.numerical_value_in (u::deg)))
              options.start = Start { plan_position (at, z), bearing };
          }
        }
      }
    }
    return options;
  }

  DemoOptions DemoOptions::requested () {
    const auto* name = environment ("MOPPE_DEMO");
    auto options = parse (name ? name : "",
                          environment ("MOPPE_DEMO_ROAD"),
                          environment ("MOPPE_CONTROL_FILE") != nullptr);
    if (const auto* n = environment ("MOPPE_DOWNHILL")) {
      const auto* end = n + std::string_view (n).size ();
      std::size_t which = 0;
      const auto result = std::from_chars (n, end, which);
      if (result.ec == std::errc {} && result.ptr == end && which)
        options.downhill = which - 1;
    }
    return options;
  }

  InputFrame DemoPilot::steer (InputFrame input,
                               GameSession& session,
                               Parking& parking,
                               const WorldGround& ground,
                               seconds_t total_time,
                               seconds_t dt) {
    const std::string_view demo = m_options.name;
    const bool demo_glides = demo == "glide";
    const bool demo_heli_scoop = demo == "heli_scoop";
    const bool demo_heli_water = demo == "heli_water";
    // How fast the bike's and the cruising machines' weave swings.
    constexpr radians_per_second_t weave = 0.25f * u::rad / u::s;
    // The autopilot rides; the player may still look around.
    const radians_t look_yaw = input.look_yaw;
    const radians_t look_pitch = input.look_pitch;
    if (m_options.remote &&
        (session.logic ().m_doing == Doing::driving (Machine::nasa_shuttle) ||
         session.logic ().m_doing == Doing::driving (Machine::harvester) ||
         session.logic ().m_doing == Doing::driving (Machine::timber_truck)))
      return input;
    if (demo == "water_filter") {
      const auto& canteen = session.logic ().m_canteen;
      const bool ready = canteen.state == Canteen::State::filtered;
      return { .hang_hammock = ready && total_time >= 1.8f * u::s,
               .look_yaw = look_yaw,
               .look_pitch = look_pitch };
    }
    if (demo == "crane" &&
        session.logic ().m_doing == Doing::driving (Machine::crane_truck)) {
      input = crane (session);
      input.look_yaw = look_yaw;
      input.look_pitch = look_pitch;
      return input;
    }
    if (demo == "phone" || demo == "programming_house" ||
        demo == "programming_house_inside")
      return { .look_yaw = look_yaw, .look_pitch = look_pitch };
    if (session.logic ().m_doing == Doing::driving (Machine::nasa_shuttle)) {
      if (demo == "nasa_shuttle_pad")
        return { .look_yaw = look_yaw, .look_pitch = look_pitch };
      if (demo == "nasa_shuttle_bay") {
        const bool need_open =
          !session.logic ().m_equip.nasa_shuttle.bay_doors_open;
        return { .hang_hammock = need_open,
                 .look_yaw = look_yaw,
                 .look_pitch = look_pitch };
      }
      // MOPPE_DEMO=nasa_shuttle: pause briefly on LC-39A, ignite all three
      // RS-25 main engines for a steep rocket climb through the 3D volumetric
      // cloud deck into the stratosphere, then open the payload bay doors!
      const seconds_t t = total_time;
      const bool ignited = t >= 1.2f * u::s;
      const bool pitching_over = t >= 3.0f * u::s;
      const bool in_orbit = t >= 18.0f * u::s;
      const bool open_bay_now =
        in_orbit && !session.logic ().m_equip.nasa_shuttle.bay_doors_open;
      return {
        .turn = (pitching_over ? 0.28f * libm::sin ((t - 3.0f * u::s) *
                                                    (0.20f * u::rad / u::s))
                               : 0.0f) *
                control_signal[one],
        .drive = (pitching_over ? 1.0f : 0.0f) * control_signal[one],
        .boost = (ignited ? 1.0f : 0.0f) * proportion[one],
        .use_held = ignited,
        .hang_hammock = open_bay_now,
        .look_yaw = look_yaw,
        .look_pitch = look_pitch,
      };
    }
    const std::optional<Machine> driven =
      driven_machine (session.logic ().m_doing);
    const auto& avatar = session.logic ().m_customization.avatar;
    const auto size = driven ? avatar.vehicle_scale (*driven) : avatar.scale ();
    if (demo == "tunnel" || demo == "tunnel_alpine") {
      if (driven != Machine::rally_car)
        return input;
      const mov::Car& car = session.rally_car ();
      const plan_position_t here = plan (car.position ());
      const plan_direction_t ahead = plan_unit_direction (
        plan (direction_value (spatial::level_dir (car.forward ()))));
      const speed_t speed =
        length (velocity_value (car.velocity ())) * (u::m / u::s);
      // Aim along the lane through the portal. Two controllers correcting
      // the same lateral error could send the car into a growing weave.
      const auto& roads = ground.generated.road_surface ();
      const meters_t lead = std::max (6.6f * u::m, .82f * u::s * speed);
      const auto road = roads.nearest (here);
      // On a narrow deck allow the chassis to settle before applying
      // throttle out of a bend. The rally car can spin its rear tyres.
      speed_t cruise = (road.bridge ? 10.f : 21.f) * u::m / u::s;
      control_signal_t turn {};
      const auto link = roads.link (road);
      const auto& network = ground.generated.roads ().roads;
      if (link && link->road < network.size ()) {
        const auto& points = network[link->road].points;
        const plan_direction_t right = spatial::right_of (road.direction);
        const plan_direction_t side = spatial::right_of (ahead);
        // The shot starts in survey order. Walk the continuation along
        // that same road, including its bridges. A probe straight ahead
        // can miss an entire right-angle bend beyond the portal.
        plan_position_t cursor = here - along (right, road.across);
        plan_position_t target = cursor + along (road.direction, lead);
        meters_t distance {};
        for (std::size_t i = link->first + 1;
             i < points.size () && distance < 44.f * u::m;
             ++i) {
          const plan_position_t next =
            terrain::nearest_image (points[i], cursor, ground.period ());
          const plan_displacement_t step = next - cursor;
          const meters_t span = hypot (step);
          if (span < .02f * u::m)
            continue;
          const plan_direction_t tangent = direction_of (step);
          const auto alignment = dot (plan_value (tangent), plan_value (ahead));
          if (alignment < .96f)
            cruise =
              std::min (cruise, (alignment < .72f ? 5.5f : 10.f) * u::m / u::s);
          if (distance < lead)
            target = cursor + along (tangent, std::min (span, lead - distance));
          cursor = next;
          distance += span;
        }
        const meters_t lane = road.bridge ? .18f * u::m : .92f * u::m;
        target = target + along (right, lane);
        const plan_displacement_t aim = target - here;
        const scale_factor_t error =
          dot (plan_value (aim), plan_value (side)) /
          std::max (1.f, meters_value (hypot (aim))) * scale_factor[one];
        const scale_factor_t gain =
          (1.65f - .55f * smoothstep (6.f, 12.f, speed_value (speed))) *
          scale_factor[one];
        turn = std::clamp (gain.numerical_value_in (one) *
                             error.numerical_value_in (one),
                           -.85f,
                           .85f) *
               control_signal[one];
      }
      return {
        .turn = turn,
        .drive = std::clamp (.24f * speed_value (cruise - speed),
                             -.86f,
                             road.bridge ? .68f : .9f) *
                 control_signal[one],
        .look_yaw = look_yaw,
        .look_pitch = look_pitch,
        .following_path = true,
      };
    }
    if (demo == "rally" && driven == Machine::rally_car)
      return { .drive = 1.f * control_signal[one],
               .look_yaw = look_yaw,
               .look_pitch = look_pitch };
    if (demo == "downhill" || demo == "two-echoes") {
      const auto& runs = ground.generated.trails ().downhills;
      if (driven != Machine::bike || m_options.downhill >= runs.size ())
        return input;
      if (environment ("MOPPE_DOWNHILL_TRACE")) {
        const auto& run = runs[m_options.downhill];
        const auto& bike = session.bike ();
        const auto& line = run.points;
        const plan_position_t p = terrain::nearest_image (
          plan (bike.position ()), line.front (), ground.period ());
        const auto here = std::ranges::min_element (
          line, {}, [p] (plan_position_t q) { return dot (q - p, q - p); });
        const auto i = std::size_t (here - line.begin ());
        const speed_t speed =
          length (velocity_value (bike.velocity ())) * u::m / u::s;
        std::cerr << "RIDE " << total_time.numerical_value_in (u::s) << ' ' << i
                  << ' ' << meters_value (hypot (*here - p)) << ' '
                  << speed_value (speed) << ' '
                  << bike.airtime ().numerical_value_in (u::s) << ' '
                  << meters_value (y_of (bike.position ())) << '\n';
      }
      return { .drive = 1.f * control_signal[one],
               .look_yaw = look_yaw,
               .look_pitch = look_pitch };
    }
    if ((m_options.road_mark || m_options.start) && driven &&
        machine_kind (*driven).medium == Medium::land &&
        *driven != Machine::snowmobile &&
        (m_options.start || ground.on_road (plan (session.subject_position ()),
                                            1.0f * u::m,
                                            true))) {
      // The usual road assist takes the bends. Don't weave against it.
      return { .drive = 1.f * control_signal[one],
               .look_yaw = look_yaw,
               .look_pitch = look_pitch };
    }
    if (session.logic ().m_doing == Doing::driving (Machine::helicopter) &&
        (demo_heli_scoop || demo_heli_water)) {
      const position_t hp = session.helicopter ().position ();
      const meters_t water_y =
        terrain::surface_elevation_value (ground.still_water (plan (hp))) *
        u::m;
      const meters_t over_water = y_of (hp) - water_y;
      input = {
        .turn = 0.0f * control_signal[one],
        .drive = (demo_heli_scoop ? 0.08f : 0.14f) * control_signal[one],
        .boost = (demo_heli_scoop && over_water < 7.0f * u::m ? 0.45f : 0.0f) *
                 proportion[one],
        .look_yaw = look_yaw,
        .look_pitch = look_pitch,
        .run = demo_heli_scoop && over_water > 7.8f * u::m,
      };
    } else if (driven && machine_kind (*driven).medium == Medium::air) {
      // Spool up, climb out, hook what is under the helicopter, and cruise
      // in long easy curves.
      const seconds_t t = total_time;
      constexpr radians_per_second_t swing = 0.22f * u::rad / u::s;
      input = {
        .turn = (t > 9.0f * u::s ? 0.45f * libm::sin ((t - 9.0f * u::s) * swing)
                                 : 0.0f) *
                control_signal[one],
        .drive = (t > 8.0f * u::s ? 1.0f : 0.0f) * control_signal[one],
        .boost =
          (t > 4.0f * u::s && t < 9.0f * u::s ? 1.0f : 0.0f) * proportion[one],
        .toggle_mount = *driven == Machine::helicopter &&
                        !session.logic ().m_sling.hooked &&
                        session.hook_within_reach ().has_value (),
        .look_yaw = look_yaw,
        .look_pitch = look_pitch,
      };
    } else if (demo == "wheelie" &&
               session.logic ().m_doing == Doing::driving (Machine::bike)) {
      // MOPPE_DEMO=wheelie: rolling for a few seconds of every
      // twelve, then up on the back wheel and held there as a rider
      // at the keyboard holds it, the throttle all or nothing --
      // open while the nose is low or falling, shut as it rises, and
      // a dab of the rear brake if it gets too high -- judged by
      // where the pitch is heading a moment on.
      const mov::Vehicle& bike = session.bike ();
      const radians_t pitch = bike.pitch ();
      const radians_per_second_t rate =
        dt > 0.0f * u::s ? (pitch - m_pitch) / dt : 0.0f * u::rad / u::s;
      m_pitch = pitch;
      const radians_t ahead = pitch + (0.4f * u::s) * rate;
      const bool up = fmod (total_time, 12.0f * u::s) > 3.0f * u::s;
      input = {
        .turn = (m_options.automatic_road ? 0.f : .2f) *
                libm::sin (total_time * weave) * control_signal[one],
        .drive = (!up                     ? 0.6f
                  : ahead < 0.7f * u::rad ? 1.0f
                                          : 0.0f) *
                 control_signal[one],
        .lean_back = up,
        .look_yaw = look_yaw,
        .look_pitch = look_pitch,
        .run = up && ahead > 1.1f * u::rad,
      };
    } else if (session.logic ().m_doing == Doing::driving (Machine::boat) ||
               session.logic ().m_doing == Doing::driving (Machine::jet_ski)) {
      input = session.logic ().m_doing == Doing::driving (Machine::boat)
                ? water (session, parking, ground, total_time, true)
                : water (session, parking, ground, total_time, false);
      input.look_yaw = look_yaw;
      input.look_pitch = look_pitch;
    } else if (session.logic ().m_doing ==
               Doing::driving (Machine::fire_truck)) {
      input = {
        .turn = 0.0f * control_signal[one],
        .drive = 0.0f * control_signal[one],
        .boost = 1.0f * proportion[one],
        .use_held = true,
        .look_yaw = look_yaw,
        .look_pitch = look_pitch,
      };
    } else if (session.holding_fire_hose ()) {
      const bool on_pogo = session.logic ().m_doing == Doing::pogoing ();
      input = {
        .turn = 0.0f * control_signal[one],
        .drive = (on_pogo ? 0.05f : 0.25f) * control_signal[one],
        .boost = (on_pogo ? 1.0f : 0.0f) * proportion[one],
        .use_held = true,
        .look_yaw = look_yaw,
        .look_pitch = look_pitch,
      };
    } else if (session.logic ().m_doing ==
               Doing::driving (Machine::snowmobile)) {
      // Carve sweeping powder arcs across the snowfield and down snowy
      // glacier valleys while turning smoothly back from steep drops, water,
      // and bare rock margins.
      const position_t pos = session.subject_position ();
      const plan_position_t here = plan (pos);
      const direction_t heading = session.subject_heading ();
      const direction_t right_dir = safe_right_of (heading);
      const meters_t h0 (ground.elevation (here).delta_from_zero ());
      const radians_t carve =
        0.32f * libm::sin (total_time * (0.22f * u::rad / u::s)) * u::rad;
      scale_factor_t best_score = -1e9f * scale_factor[one];
      radians_t best_angle = 0.0f * u::rad;
      for (int k = -6; k <= 6; ++k) {
        const radians_t angle = (static_cast<float> (k) * 0.22f) * u::rad;
        const quantity<one, float> ca = libm::cos (angle);
        const quantity<one, float> sa = libm::sin (angle);
        const plan_direction_t ray = plan_unit_direction (Vec2 (
          direction_value (heading)[0] * ca.numerical_value_in (one) +
            direction_value (right_dir)[0] * sa.numerical_value_in (one),
          direction_value (heading)[2] * ca.numerical_value_in (one) +
            direction_value (right_dir)[2] * sa.numerical_value_in (one)));
        meters_t prev_h = h0;
        scale_factor_t score =
          -1.6f * std::abs (radians_value (angle - carve)) * scale_factor[one];
        for (int step_i = 1; step_i <= 10; ++step_i) {
          const plan_position_t q = here + along (ray, step_i * 18.0f * u::m);
          const bool frozen = ground.frozen_water (q);
          if (ground.water_depth (q) > terrain::ElevationChange {} && !frozen) {
            score -= 10.0f * scale_factor[one];
            break;
          }
          const terrain::SurfaceElevation surface_q =
            frozen ? ground.still_water (q) : ground.elevation (q);
          const meters_t next_h (surface_q.delta_from_zero ());
          const meters_t rise = abs (next_h - prev_h);
          if (rise > 5.0f * u::m) {
            score -= 8.0f * scale_factor[one];
            break;
          }
          const proportion_t snow = ground.snow_cover (q);
          if (snow < 0.35f * proportion[one]) {
            score -= 2.5f * scale_factor[one];
            break;
          }
          score += (1.4f * snow.numerical_value_in (one) -
                    0.12f * meters_value (rise)) *
                   scale_factor[one];
          prev_h = next_h;
        }
        if (score > best_score) {
          best_score = score;
          best_angle = angle;
        }
      }
      const control_signal_t turn =
        std::clamp (1.35f * radians_value (best_angle), -1.0f, 1.0f) *
        control_signal[one];
      input = {
        .turn = steer_clear (ground,
                             pos,
                             heading,
                             turn,
                             size,
                             2.2f * u::m,
                             { 5.f * u::m, 11.f * u::m, 18.f * u::m }),
        .drive = (abs (best_angle) > 0.9f * u::rad ? 0.65f : 1.0f) *
                 control_signal[one],
        .look_yaw = look_yaw,
        .look_pitch = look_pitch,
      };
    } else {
      // Boost drives the bike's jets, hops the mountain bike, and jumps on
      // foot/pogo; on cars and tractors the same control is the brake.
      const bool uses_boost = !driven || *driven == Machine::bike ||
                              *driven == Machine::mountain_bike;
      // A tracking shot lets the usual steering assist take the road.
      // Keep the jets, hops and glider available on an automatic run.
      const bool follow =
        m_options.automatic_road && driven &&
        machine_kind (*driven).medium == Medium::land &&
        ground.on_road (plan (session.subject_position ()), 1.f * u::m, true);
      input = {
        .turn = (follow ? 0.f : .35f) * libm::sin (total_time * weave) *
                control_signal[one],
        .drive = 1.0f * control_signal[one],
        .boost = uses_boost && fmod (total_time, 11.0f * u::s) <
                                 (demo_glides ? 3.5f : 1.35f) * u::s
                   ? 1.0f * proportion[one]
                   : 0.0f * proportion[one],
        // MOPPE_DEMO=glide opens the wing on the first leap high
        // enough to allow it.
        .use_held = demo_glides,
        .look_yaw = look_yaw,
        .look_pitch = look_pitch,
      };
      input.turn = steer_clear (ground,
                                session.subject_position (),
                                session.subject_heading (),
                                input.turn,
                                size,
                                1.8f * u::m,
                                { 4.f * u::m, 9.f * u::m });
    }

    return input;
  }

  InputFrame DemoPilot::crane (GameSession& session) {
    const CraneTruckEquip& crane = session.logic ().m_equip.crane_truck;
    if (!crane.rigged)
      return { .use = m_crane_job != CraneJob::pack_up &&
                      can_set_up_crane (session) };
    if (!operating_crane (session))
      return {};
    const mov::Car& truck = session.crane_truck ();
    // About the turntable, how far out and round a place is.
    struct Bearing {
      radians_t round;
      meters_t out;
    };
    const position_t centre =
      truck.point (displacement (crane_truck_model::crane_base));
    const auto bearing = [&] (position_t at) {
      const displacement_t to = quantity_cast<isq::displacement> (at - centre);
      const meters_t ahead =
        quantity_cast<isq::length> (dot (to, truck.forward ()));
      const meters_t left =
        quantity_cast<isq::length> (dot (to, truck.left ()));
      return Bearing { libm::atan2 (left, ahead), libm::hypot (left, ahead) };
    };
    const Bearing hook = bearing (crane_hook (session));
    InputFrame input;
    // Works the levers toward `there`, and says when the hook is over it.
    const auto bring = [&] (Bearing there) {
      const radians_t round =
        std::remainder (radians_value (there.round - radians_t (crane.slew)),
                        PI2) *
        u::rad;
      const meters_t out = there.out - hook.out;
      input.turn = std::clamp (-1.8f * radians_value (round), -1.0f, 1.0f) *
                   control_signal[one];
      input.drive =
        std::clamp (meters_value (out), -1.0f, 1.0f) * control_signal[one];
      return abs (round) < 0.04f * u::rad && abs (out) < 0.3f * u::m;
    };
    switch (m_crane_job) {
    case CraneJob::fetch: {
      const auto jeep = session.machine_body (Machine::jeep);
      const position_t ring = jeep.point (machine_kind (Machine::jeep).ring);
      const bool over = bring (bearing (ring));
      const meters_t above = y_of (crane_hook (session)) - y_of (ring);
      input.run = over && above > 0.3f * u::m;
      if (over && !input.run &&
          crane_load_within_reach (session) == Machine::jeep) {
        input.toggle_mount = true;
        m_crane_job = CraneJob::lift;
      }
      break;
    }
    case CraneJob::lift:
      input.boost = 1.0f * proportion[one];
      if (crane.line < 2.6f * u::m)
        m_crane_job = CraneJob::swing;
      break;
    case CraneJob::swing:
      if (bring ({ 0.0f * u::rad, 8.6f * u::m }))
        m_crane_job = CraneJob::lower;
      break;
    case CraneJob::lower:
      if (crane.load) {
        input.run = true;
        input.toggle_mount = crane.stretch < -0.1f * u::m;
      } else if (crane.line > 2.6f * u::m) {
        input.boost = 1.0f * proportion[one];
      } else {
        input.hang_hammock = true;
        m_crane_job = CraneJob::pack_up;
      }
      break;
    case CraneJob::pack_up:
      break;
    }
    return input;
  }

  InputFrame DemoPilot::water (GameSession& session,
                               Parking& parking,
                               const WorldGround& ground,
                               seconds_t t,
                               bool boat) {
    if (boat) {
      const mov::Boat& hull = session.boat ();
      return parking.water_autopilot (
        ground, t, hull.position (), hull.forward (), { .follow_route = true });
    }
    const mov::JetSki& ski = session.jet_ski ();
    return parking.water_autopilot (
      ground,
      t,
      ski.position (),
      ski.forward (),
      { .speed = length (velocity_value (ski.velocity ())) * u::m / u::s,
        .sight = 240.0f * u::m,
        .room = 200.0f * u::m });
  }
}
