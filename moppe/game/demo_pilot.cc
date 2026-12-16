// The demo autopilot (demo_pilot.hh).

#include <moppe/environment.hh>
#include <moppe/game/demo_pilot.hh>

#include <cmath>
#include <cstdlib>
#include <string_view>

namespace moppe::game {
  namespace {
    direction_t safe_right_of (const direction_t& heading) {
      const displacement_t raw =
        displacement (cross (direction_value (heading), Vec3 (0, 1, 0)));
      return dot (raw, raw) > 1e-6f * u::m2 ? direction_of (raw)
                                            : unit_direction (Vec3 (1, 0, 0));
    }
  }

  bool DemoPilot::active () {
    static const bool demo = [] {
      const char* name = moppe::environment ("MOPPE_DEMO");
      return name && std::string_view (name) != "train" &&
             std::string_view (name) != "farewell" &&
             std::string_view (name) != "ferry";
    }();
    return demo;
  }

  std::optional<meters_t> DemoPilot::road_mark () {
    static const auto mark = [] () -> std::optional<meters_t> {
      const char* text = moppe::environment ("MOPPE_DEMO_ROAD");
      if (!text || !*text)
        return {};
      char* end = nullptr;
      const meters_t at = std::strtof (text, &end) * u::m;
      if (*end || !std::isfinite (meters_value (at)))
        return {};
      return at;
    }();
    return mark;
  }

  InputFrame DemoPilot::steer (InputFrame input,
                               GameSession& session,
                               Parking& parking,
                               const WorldGround& ground,
                               seconds_t total_time,
                               seconds_t dt) {
    static const bool demo_glides = [] {
      const char* name = moppe::environment ("MOPPE_DEMO");
      return name && std::string_view (name) == "glide";
    }();
    static const bool demo_wheelies = [] {
      const char* name = moppe::environment ("MOPPE_DEMO");
      return name && std::string_view (name) == "wheelie";
    }();
    static const bool demo_heli_scoop = [] {
      const char* name = moppe::environment ("MOPPE_DEMO");
      return name && std::string_view (name) == "heli_scoop";
    }();
    static const bool demo_heli_water = [] {
      const char* name = moppe::environment ("MOPPE_DEMO");
      return name && std::string_view (name) == "heli_water";
    }();
    // How fast the bike's and the cruising machines' weave swings.
    constexpr radians_per_second_t weave = 0.25f * u::rad / u::s;
    // The autopilot rides; the player may still look around.
    const radians_t look_yaw = input.look_yaw;
    const radians_t look_pitch = input.look_pitch;
    static const bool has_remote =
      moppe::environment ("MOPPE_CONTROL_FILE") != nullptr;
    if (has_remote &&
        (session.logic ().m_doing == Doing::driving (Machine::nasa_shuttle) ||
         session.logic ().m_doing == Doing::driving (Machine::harvester) ||
         session.logic ().m_doing == Doing::driving (Machine::timber_truck)))
      return input;
    static const bool demo_filter = [] {
      const char* name = moppe::environment ("MOPPE_DEMO");
      return name && std::string_view (name) == "water_filter";
    }();
    if (demo_filter) {
      const auto& canteen = session.logic ().m_canteen;
      const bool ready = canteen.state == Canteen::State::filtered;
      return { .hang_hammock = ready && total_time >= 1.8f * u::s,
               .look_yaw = look_yaw,
               .look_pitch = look_pitch };
    }
    static const bool demo_phone = [] {
      const char* name = moppe::environment ("MOPPE_DEMO");
      return name && (std::string_view (name) == "phone" ||
                      std::string_view (name) == "programming_house" ||
                      std::string_view (name) == "programming_house_inside");
    }();
    if (demo_phone)
      return { .look_yaw = look_yaw, .look_pitch = look_pitch };
    static const bool demo_shuttle_pad = [] {
      const char* name = moppe::environment ("MOPPE_DEMO");
      return name && std::string_view (name) == "nasa_shuttle_pad";
    }();
    static const bool demo_shuttle_bay = [] {
      const char* name = moppe::environment ("MOPPE_DEMO");
      return name && std::string_view (name) == "nasa_shuttle_bay";
    }();
    if (session.logic ().m_doing == Doing::driving (Machine::nasa_shuttle)) {
      if (demo_shuttle_pad)
        return { .look_yaw = look_yaw, .look_pitch = look_pitch };
      if (demo_shuttle_bay) {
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
    if (road_mark () && driven &&
        machine_kind (*driven).medium == Medium::land &&
        *driven != Machine::snowmobile &&
        ground.on_road (
          plan (session.subject_position ()), 1.0f * u::m, true)) {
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
    } else if (demo_wheelies &&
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
        .turn = 0.2f * libm::sin (total_time * weave) * control_signal[one],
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
      control_signal_t turn =
        std::clamp (1.35f * radians_value (best_angle), -1.0f, 1.0f) *
        control_signal[one];
      for (const meters_t ahead : { 5.0f * u::m, 11.0f * u::m, 18.0f * u::m }) {
        const position_t probe =
          pos + quantity_cast<isq::position_vector> (along (heading, ahead));
        const mov::TrunkContact contact =
          ground.trunks.collide (probe,
                                 probe + quantity_cast<isq::position_vector> (
                                           displacement (Vec3 (0, 1.5f, 0))),
                                 2.2f * u::m);
        if (contact.hit) {
          turn = dot (direction_value (contact.normal),
                      direction_value (right_dir)) >= 0.0f
                   ? 1.0f * control_signal[one]
                   : -1.0f * control_signal[one];
          break;
        }
      }
      input = {
        .turn = turn,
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
      input = {
        .turn = 0.35f * libm::sin (total_time * weave) * control_signal[one],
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
      // Look a few metres ahead; where a trunk stands in the way, steer
      // hard toward the side its contact pushes, so a ride through the
      // woods weaves between trees instead of stopping at the first.
      const position_t at = session.subject_position ();
      const direction_t heading = session.subject_heading ();
      const direction_t right = safe_right_of (heading);
      for (const meters_t ahead : { 4.0f * u::m, 9.0f * u::m }) {
        const position_t probe =
          at + quantity_cast<isq::position_vector> (along (heading, ahead));
        const mov::TrunkContact contact =
          ground.trunks.collide (probe,
                                 probe + quantity_cast<isq::position_vector> (
                                           displacement (Vec3 (0, 1.5f, 0))),
                                 1.8f * u::m);
        if (contact.hit) {
          input.turn = dot (direction_value (contact.normal),
                            direction_value (right)) >= 0.0f
                         ? 1.0f * control_signal[one]
                         : -1.0f * control_signal[one];
          break;
        }
      }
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
