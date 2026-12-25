// Ridden bike scoring and effects: air spin and stunt landings, wheelies,
// drift/skid/roost/jet/exhaust/landing particles, crash damage and respawn,
// and star pickups.

#include <moppe/environment.hh>
#include <moppe/game/game_session_internal.hh>
#include <moppe/mov/ground_contact.hh>
#include <moppe/spatial/finite.hh>
#include <moppe/terrain/roads.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <random>

namespace moppe::game {
  namespace {
    // A hollow firework with a gold five-point star inside. Use the
    // bike's horizontal heading so the star stays upright through a whip.
    void starburst (Dust& dust,
                    position_t origin,
                    direction_t heading,
                    velocity_t drift,
                    bool encore) {
      Dust::Style spark;
      spark.additive = true;
      spark.spread = .009f * one;
      spark.lifetime = 1.48f * u::s;
      spark.size = .15f * u::m;
      spark.downward_acceleration =
        4.f * isq::acceleration[u::m / pow<2> (u::s)];
      const auto side = cross (Vec3 (0, 1, 0), direction_value (heading));
      const auto ray = [&] (radians_t angle) {
        return side * libm::sin (angle) + Vec3 (0, libm::cos (angle), 0);
      };
      const auto fire = [&] (Vec3 radial, DisplayColor colour) {
        constexpr speed_t speed = 4.65f * u::m / u::s;
        dust.emit (origin,
                   drift +
                     velocity (radial * speed.numerical_value_in (u::m / u::s)),
                   1,
                   colour,
                   spark);
      };
      constexpr auto turn = 6.2831853f * u::rad;
      for (int i = 0; i < 64; ++i) {
        const auto angle = turn * i / 64.f;
        fire (ray (angle),
              encore ? DisplayColor (1.f, .21f, .56f)
                     : DisplayColor (.12f, .97f, 1.f));
      }
      const auto tip = [&] (int i) {
        return ray (turn * i / 10.f) * (i % 2 ? .32f : .79f);
      };
      spark.size = .17f * u::m;
      for (int i = 0; i < 10; ++i) {
        const auto a = tip (i), b = tip (i + 1);
        for (int j = 0; j < 6; ++j)
          fire (a + (b - a) * (j / 6.f), DisplayColor (1.f, .72f, .12f));
      }
    }

    constexpr meters_t motocross_half_width = .065f * u::m;
  }

  pascals_t TyreLoad::pressure () const {
    // Box3D represents the wheel as a sphere. Spread its measured force
    // over an elliptical print one tyre wide and .35 radii long.
    const square_meters_t area = .5f * PI * half_width * (.35f * radius);
    if (!(half_width > meters_t {}) || !(area > square_meters_t {}) ||
        !(force > newtons_t {}))
      return {};
    const pascals_t p = force / area;
    return std::isfinite (p.numerical_value_in (si::pascal)) ? p : pascals_t {};
  }

  // These are tuning parameters for the top course. Rolled gravel yields
  // less than a track or a path through loose soil. Mud and dry sand
  // give, stones hold, and on bare rock a tyre leaves nothing.
  meters_t top_course_yield (meters_t half_width,
                             const terrain::BedGround& ground) {
    const auto share = [] (proportion_t p) {
      return p.numerical_value_in (one);
    };
    return terrain::by_width<meters_t> (
             half_width, .006f * u::m, .013f * u::m, .017f * u::m) *
           std::clamp ((.80f + .70f * share (ground.damp)) *
                         (1.20f - .45f * share (ground.stone)),
                       .5f,
                       1.6f) *
           (1.f - .95f * share (ground.rock));
  }

  render::RutSection TyreLoad::imprint () const {
    const auto p = pressure ();
    if (!(yield > meters_t {}) || !(p > pascals_t {}) ||
        !std::isfinite (skid.numerical_value_in (one)) ||
        !std::isfinite (wear.numerical_value_in (one)))
      return {};
    const auto slip = std::clamp (skid.numerical_value_in (one), 0.f, 1.f);
    const auto packed = std::clamp (wear.numerical_value_in (one), 0.f, 1.f);
    constexpr pascals_t half_yield = 70000.f * si::pascal;
    const auto sink = (p / (p + half_yield)).numerical_value_in (one);
    // Bound the wall slope on a tiny wheel and leave a bearing layer
    // under a hard landing. A locked tyre ploughs more soil sideways.
    const auto depth =
      std::min ({ .016f * u::m,
                  .20f * half_width,
                  yield * sink * (1.f + .35f * slip) * (1.f - .30f * packed) });
    const auto compaction = .60f - .30f * slip;
    return { depth, depth * (1.f - compaction) };
  }

  rolling_resistance_t TyreLoad::resistance () const {
    const auto [depth, berm] = imprint ();
    if (!(depth > meters_t {}))
      return {};
    // The quartic trough has area 16wD/15. The berms take 16wB/15.
    // Approximate a linear rise to the tyre pressure as the pores
    // close. Moving loose grains into the lips takes half that mean
    // pressure. Multiplying by the swept area gives work per metre.
    const square_meters_t area =
      (16.f / 15.f) * half_width * (.5f * (depth - berm) + .25f * berm);
    const newtons_t work = pressure () * area;
    return std::min (.025f, scalar_value (work / force)) *
           isq::rolling_resistance_factor[one];
  }

  TyreSoil sample_tyre_mark (const render::TyreMark& mark,
                             meters_t along,
                             meters_t side) {
    const auto w = mark.half_width;
    const auto span = length (mark.to - mark.from);
    if (!(abs (side) < 2.f * w) || !(span > meters_t {}) ||
        !(along >= meters_t {} && along <= span))
      return {};
    const auto t = (along / span).numerical_value_in (one);
    const auto depth =
      mark.entry.depth + t * (mark.exit.depth - mark.entry.depth);
    const auto berm = mark.entry.berm + t * (mark.exit.berm - mark.entry.berm);
    // The quartic trough integrates to 16w/15. Each shoulder uses the
    // same shape at half the width. Thus the volume raised per metre is
    // exactly 16w/15 times the berm height, shared equally left and right.
    const auto u = (abs (side) / w).numerical_value_in (one);
    const auto v = 2.f * u - 3.f;
    const auto bed = std::max (0.f, 1.f - u * u);
    const auto rim = std::max (0.f, 1.f - v * v);
    const auto slope = (4.f * depth * u * bed - 8.f * berm * v * rim) / w;
    // A column loses the mass passed to the berms. Closing pores reduces
    // its depth further without removing any more grains.
    const auto remaining = TyreSoil::layer - berm * bed * bed;
    const auto height = TyreSoil::layer - depth * bed * bed;
    return { .offset = berm * rim * rim - depth * bed * bed,
             .crossfall = (side < meters_t {} ? -1.f : 1.f) *
                          slope.numerical_value_in (one) * grade[one],
             .density = TyreSoil::loose *
                        (remaining / height).numerical_value_in (one) };
  }

  void
  TyreTrace::roll (Machine machine, plan_position_t at, const TyreLoad& tyre) {
    const auto half_width = tyre.half_width;
    const auto section = tyre.imprint ();
    if (!spatial::finite (at) || !(section.depth > meters_t {}) ||
        !(half_width <= 1.f * u::m)) {
      lift ();
      return;
    }
    const auto step = m_last ? length (at - *m_last) : meters_t {};
    if (!m_last || machine != m_machine || step > 3.f * u::m ||
        (m_open && half_width != m_marks.back ().half_width)) {
      m_last = at;
      m_section = section;
      m_machine = machine;
      m_open = false;
      return;
    }
    // Let slow motion accumulate. A parked suspension settling in place
    // should neither disturb more soil nor push a good stroke out of view.
    if (step < .024f * u::m)
      return;
    const auto skid =
      std::clamp (tyre.skid, proportion_t {}, 1.f * proportion[one]);
    meters_t station {};
    if (m_open) {
      auto& previous = m_marks.back ();
      const auto run = previous.to - previous.from;
      // Extend the current chord while the wheel rolls straight. Keep a
      // corner or a change in slip, even when travelling at walking pace.
      if (length (at - previous.from) <= .65f * u::m &&
          abs (section.depth - previous.exit.depth) < .002f * u::m &&
          abs (skid - previous.skid) < .15f * proportion[one] &&
          dot (plan_value (direction_of (run)),
               plan_value (direction_of (at - previous.to))) > .99f) {
        previous.to = at;
        previous.exit = section;
        m_section = section;
        m_last = at;
        return;
      }
      // tyre-face in tread.lisp fits whole pairs of alternating blocks
      // into nine metres at normal size. Wrap only at that boundary.
      const auto size =
        (half_width / motocross_half_width).numerical_value_in (one);
      station = terrain::wrap_coordinate (previous.station + length (run),
                                          9.f * size * u::m);
    }
    m_marks.push_back (
      { *m_last, at, station, half_width, skid, m_section, section });
    m_section = section;
    m_last = at;
    m_open = true;
    meters_t covered {};
    unsigned keep = 0;
    for (auto it = m_marks.rbegin (); it != m_marks.rend (); ++it) {
      covered += length (it->to - it->from);
      if (covered > 20.f * u::m || keep == limit)
        break;
      ++keep;
    }
    m_marks.erase (m_marks.begin (), m_marks.end () - keep);
  }
}

namespace moppe::game::session_detail {
  std::optional<TyrePatch> rear_tyre (const WorldParams& world,
                                      const map::SurfaceGeometry& surface,
                                      const GameSession& session,
                                      const GroundCover& ground,
                                      terrain::WaterView water) {
    const auto& logic = session.logic ();
    if (!(ground.snow < .05f * proportion[one]) ||
        !(logic.m_doing == Doing::driving (Machine::bike) ||
          game::pedalled (logic.m_doing)))
      return std::nullopt;
    const auto& bike = session.ridden_bike ();
    const auto* roads = mov::attached_roads (surface);
    if (!roads || !bike.grounded ())
      return std::nullopt;
    // The rear is an independently suspended sphere. Its patch of dirt
    // on a bank lies down the ground normal from the hub.
    const auto state = bike.state ().rigid;
    const auto hub = position (state.rear_wheel.position.rounded ());
    if (!state.rear_contact || !spatial::finite (hub))
      return std::nullopt;
    const auto speed =
      length (plan (state.rear_wheel.linear_velocity)) * u::m / u::s;
    if (speed < .06f * u::m / u::s)
      return std::nullopt;
    const auto m = logic.m_doing.machine;
    const auto scale =
      logic.m_customization.avatar.vehicle_scale (m).numerical_value_in (one);
    const auto radius = machine_kind (m).tyres.rear_radius * scale;
    const auto soil = mov::mesh_contact (surface, plan (hub));
    const auto patch = plan (hub) - plan (along (soil.normal, radius));
    const auto lane = roads->nearest (patch);
    if (!lane.found || lane.bridge || lane.tunnel || lane.paved ||
        abs (lane.across) > lane.half_width ||
        mov::on_frozen_ice (surface, hub) ||
        soil.height <= water_at (world, surface, water, logic, hub))
      return std::nullopt;
    const auto width = m == Machine::bike ? motocross_half_width : .033f * u::m;
    // The collision patch can have .85 m cells. Keep this much finer
    // yielding layer below that support scale, driven by its impulses.
    return TyrePatch { patch,
                       { .half_width = width * scale,
                         .radius = radius,
                         .force = state.rear_load,
                         .skid = state.skid,
                         .yield = top_course_yield (lane.half_width,
                                                    roads->bed_ground (lane)),
                         .wear = roads->tread_use (lane).wear } };
  }

  GameSessionAdvanceResult
  advance_ridden_bike (const WorldParams& world,
                       const map::SurfaceGeometry& surface,
                       GameSession& session,
                       seconds_t dt,
                       const GroundCover& ground,
                       terrain::WaterView water) {
    const seconds_t elapsed = dt;
    GameLogicState& logic = session.logic ();
    mov::Vehicle& mountain_bike = session.mountain_bike ();
    mov::Vehicle& long_john = session.long_john ();

    const position_t subject = session.subject_position ();
    // What follows is the ridden bike's: the motocross, or the pedalled
    // mountainbike, which has no engine to roost, smoke, or burn.
    mov::Vehicle& vehicle = session.ridden_bike ();
    const bool pedalled = game::pedalled (logic.m_doing);

    // A parked bike's impacts shouldn't linger until remount.
    for (mov::Vehicle* bike : { &session.bike (), &mountain_bike, &long_john })
      if (bike != &vehicle ||
          !(logic.m_doing == Doing::driving (Machine::bike) || pedalled)) {
        bike->pop_impact ();
        bike->pop_fall_drop ();
      }

    const bool in_water =
      y_of (subject) <
      water_at (world, surface, water, logic, subject) + 0.3f * u::m;
    const bool driving =
      logic.m_doing == Doing::driving (Machine::bike) || pedalled;
    if (const auto tyre = rear_tyre (world, surface, session, ground, water))
      logic.m_tyre_trace.roll (logic.m_doing.machine, tyre->at, tyre->load);
    else
      logic.m_tyre_trace.lift ();
    const speed_t impact =
      driving ? vehicle.pop_impact () : 0.0f * (u::m / u::s);

    // Air steering is a visible motocross whip and a scoring mechanic. The
    // shortest signed angle between successive headings survives wraparound.
    // Returning the bike to line unwinds the live angle, but the largest
    // committed angle stays banked so a proper whip-and-recover earns credit.
    bool clean_stunt_landing = false;
    int landed_trick_quarters = 0;
    if (driving && vehicle.airtime () > 0.0f * u::s) {
      const Vec3& raw_heading = direction_value (vehicle.orientation ());
      const plan_displacement_t flat_heading =
        plan_displacement (raw_heading[0] * u::m, raw_heading[2] * u::m);
      const direction_t heading =
        hypot (flat_heading) > 0.01f * u::m
          ? unit_direction (
              normalized (Vec3 (raw_heading[0], 0.0f, raw_heading[2])))
          : logic.m_jump_last_heading;

      if (logic.m_jump_airtime > 0.0f * u::s) {
        const Vec3& raw_prev = direction_value (logic.m_jump_last_heading);
        const plan_displacement_t flat_prev =
          plan_displacement (raw_prev[0] * u::m, raw_prev[2] * u::m);
        if (hypot (flat_prev) > 0.01f * u::m) {
          const direction_t previous =
            unit_direction (normalized (Vec3 (raw_prev[0], 0.0f, raw_prev[2])));
          const proportion_t sine =
            static_cast<float> (cross (direction_value (previous),
                                       direction_value (heading))[1]) *
            proportion[one];
          const proportion_t cosine =
            std::clamp (
              dot (direction_value (previous), direction_value (heading)),
              -1.0f,
              1.0f) *
            proportion[one];
          logic.m_jump_spin += std::atan2 (sine.numerical_value_in (one),
                                           cosine.numerical_value_in (one)) *
                               u::rad;
          logic.m_jump_peak_spin =
            std::max (logic.m_jump_peak_spin, abs (logic.m_jump_spin));
        }
      } else {
        logic.m_jump_spin = 0.0f * u::rad;
        logic.m_jump_peak_spin = 0.0f * u::rad;
      }
      // Cross each mark once, regardless of render rate. One burst
      // per two seconds lets the last sparks die before the next ring.
      if (!pedalled && !in_water &&
          vehicle.boost_level () > .5f * proportion[one]) {
        const auto beat = [] (seconds_t air) {
          return int (std::floor ((seconds_value (air) + 1.4f) / 2.f));
        };
        const auto n = beat (vehicle.airtime ());
        if (n > beat (logic.m_jump_airtime))
          starburst (session.dust (),
                     subject - quantity_cast<isq::position_vector> (
                                 along (heading, 1.35f * u::m)),
                     heading,
                     vehicle.velocity () * .85f,
                     n % 2 == 0);
      }
      logic.m_jump_last_heading = heading;
      logic.m_jump_airtime = vehicle.airtime ();
      logic.m_landed_age += elapsed;
    } else {
      if (driving && logic.m_jump_airtime >= 0.75f * u::s) {
        // Degrees as the scoring has always counted them: radians times
        // 180 over pi, in that order.
        constexpr radians_t half_turn = 3.14159265f * u::rad;
        const degrees_t spin =
          (logic.m_jump_peak_spin / half_turn).numerical_value_in (one) *
          180.0f * u::deg;
        landed_trick_quarters =
          (int)std::floor ((spin.numerical_value_in (u::deg) + 10.0f) / 90.0f);

        const Vec3& raw_vel = velocity_value (vehicle.velocity ());
        const speed_t horiz_speed =
          std::hypot (raw_vel[0], raw_vel[2]) * (u::m / u::s);
        proportion_t alignment = 1.0f * proportion[one];
        if (horiz_speed > 1.0f * (u::m / u::s)) {
          const direction_t horiz_dir =
            unit_direction (Vec3 (raw_vel[0] / speed_value (horiz_speed),
                                  0.0f,
                                  raw_vel[2] / speed_value (horiz_speed)));
          alignment =
            std::abs (dot (direction_value (horiz_dir),
                           direction_value (vehicle.orientation ()))) *
            proportion[one];
        }
        clean_stunt_landing =
          impact < 7.0f * (u::m / u::s) && alignment > 0.82f * proportion[one];

        const seconds_t airtime = logic.m_jump_airtime;
        if (environment ("MOPPE_DOWNHILL_TRACE"))
          std::cerr << "moppe: landing: " << seconds_value (airtime) << " s, "
                    << speed_value (impact) << " m/s, "
                    << (clean_stunt_landing ? "clean" : "hard") << '\n';
        const scale_factor_t air_points =
          (60.0f * seconds_value (airtime) * seconds_value (airtime)) *
          scale_factor[one];
        const scale_factor_t trick_points =
          (125.0f * landed_trick_quarters * landed_trick_quarters) *
          scale_factor[one];
        const scale_factor_t landing_multiplier =
          (clean_stunt_landing ? 1.5f : 1.0f) * scale_factor[one];
        logic.m_landed_airtime = logic.m_jump_airtime;
        logic.m_landed_spin = spin;
        logic.m_landed_clean = clean_stunt_landing;
        logic.m_landed_points =
          (int)std::round (((air_points + trick_points) * landing_multiplier)
                             .numerical_value_in (one));
        logic.m_score += logic.m_landed_points;
        logic.m_landed_age = 0.0f * u::s;
      }
      logic.m_jump_airtime = 0.0f * u::s;
      logic.m_jump_spin = 0.0f * u::rad;
      logic.m_jump_peak_spin = 0.0f * u::rad;
      logic.m_landed_age += elapsed;
    }

    // A wheelie scores the ground it covers on the back wheel, two points a
    // metre once it has gone five, unless it ends in a loop. Once up it
    // lasts until the front wheel comes down (for a moment more than a
    // bump's), or the bike leaves the ground for a jump.
    logic.m_wheelie_age += elapsed;
    const bool riding_up =
      logic.m_doing == Doing::driving (Machine::bike) &&
      (vehicle.wheeling () ||
       (logic.m_wheelie_m > 0.0f * u::m && !vehicle.front_down () &&
        vehicle.airtime () < 0.5f * u::s));
    if (riding_up) {
      const Vec3& vel = velocity_value (vehicle.velocity ());
      const speed_t ground_speed = std::hypot (vel[0], vel[2]) * (u::m / u::s);
      logic.m_wheelie_m += ground_speed * elapsed;
      logic.m_wheelie_gap = 0.0f * u::s;
    } else if (logic.m_wheelie_m > 0.0f * u::m) {
      logic.m_wheelie_gap += elapsed;
      if (logic.m_wheelie_gap > 0.15f * u::s ||
          logic.m_doing != Doing::driving (Machine::bike)) {
        logic.m_last_wheelie_m = logic.m_wheelie_m;
        // One looped over onto its back scores nothing.
        const bool looped = direction_value (vehicle.up ())[1] < 0.3f;
        logic.m_last_wheelie_points =
          logic.m_wheelie_m >= 5.0f * u::m && !looped
            ? (int)std::round (2.0f * meters_value (logic.m_wheelie_m))
            : 0;
        logic.m_score += logic.m_last_wheelie_points;
        logic.m_best_wheelie_m =
          std::max (logic.m_best_wheelie_m, logic.m_wheelie_m);
        logic.m_wheelie_m = 0.0f * u::m;
        logic.m_wheelie_age = 0.0f * u::s;
      }
    }
    const DisplayColor dust_color = ground.dust_color;
    const DisplayColor clod_color = ground.clod_color;
    // Loose ground gives up its dust; turf and litter hold most of theirs.
    const auto loose = [&ground] (scale_factor_t count) {
      return static_cast<int> (
        std::round ((count * ground.dust).numerical_value_in (one)));
    };
    const DisplayColor spray_color (0.85f, 0.92f, 1.0f);
    const direction_t heading = session.subject_heading ();
    const meters_t rear_offset =
      (logic.m_doing == Doing::driving (Machine::long_john) ? 0.95f
       : pedalled                                           ? 0.55f
                                                            : 0.61f) *
      u::m;
    const position_t rear_wheel =
      subject -
      quantity_cast<isq::position_vector> (along (heading, rear_offset)) +
      quantity_cast<isq::position_vector> (displacement (Vec3 (0, -0.25f, 0)));

    if (clean_stunt_landing && landed_trick_quarters > 0) {
      Dust::Style trick_flash;
      trick_flash.size = 0.22f * u::m;
      trick_flash.lifetime = 0.65f * u::s;
      trick_flash.downward_acceleration =
        5.0f * isq::acceleration[u::m / pow<2> (u::s)];
      trick_flash.spread = 1.2f * one;
      trick_flash.additive = true;
      session.dust ().emit (
        moppe::position (position_value (subject) + Vec3 (0, 0.1f, 0)),
        velocity (velocity_value (vehicle.velocity ()) * 0.15f +
                  Vec3 (0, 3, 0)),
        std::min (24, 8 + landed_trick_quarters * 4),
        DisplayColor (0.25f, 0.78f, 1.0f),
        trick_flash);
    }

    // Drift kicks up dirt from the rear wheel (or spray), and so does a
    // tyre sliding under the locked rear brake, in a low fan swept out
    // sideways as the tail comes round.
    if (driving && vehicle.grounded () &&
        vehicle.drift_speed () > 6.0f * u::m / u::s) {
      const scale_factor_t count =
        std::min (4.0f, speed_value (vehicle.drift_speed ()) * 0.2f) *
        scale_factor[one];
      session.dust ().emit (
        rear_wheel,
        velocity (velocity_value (vehicle.velocity ()) * 0.15f),
        in_water ? static_cast<int> (count.numerical_value_in (one))
                 : loose (count),
        in_water ? spray_color : dust_color);
    }
    const speed_t sliding =
      length (velocity_value (vehicle.velocity ())) * (u::m / u::s);
    if (driving && vehicle.grounded () &&
        vehicle.skid () > 0.3f * proportion[one] &&
        sliding > 1.5f * (u::m / u::s)) {
      const scale_factor_t count =
        (std::min (3.0f, speed_value (sliding) * (pedalled ? 0.25f : 0.15f)) *
         vehicle.skid ().numerical_value_in (one)) *
        scale_factor[one];
      Dust::Style spray;
      spray.size = (pedalled ? 0.22f : 0.35f) * u::m;
      spray.lifetime = 0.8f * u::s;
      spray.downward_acceleration =
        2.0f * isq::acceleration[u::m / pow<2> (u::s)];
      spray.spread = 0.8f * one;
      session.dust ().emit (
        rear_wheel,
        velocity (velocity_value (vehicle.velocity ()) * 0.4f +
                  Vec3 (0, 0.6f, 0)),
        std::max (1,
                  in_water ? static_cast<int> (
                               std::round (count.numerical_value_in (one)))
                           : loose (count)),
        in_water ? spray_color : dust_color,
        spray);
    }

    // Fallen leaves fly up behind the rear wheel and flutter back down.
    if (driving && vehicle.grounded () && !in_water &&
        ground.leaves > 0.15f * proportion[one]) {
      const speed_t speed =
        length (velocity_value (vehicle.velocity ())) * (u::m / u::s);
      const int count = static_cast<int> (std::min (
        3.0f,
        ground.leaves.numerical_value_in (one) * speed_value (speed) * 0.08f));
      if (count > 0) {
        Dust::Style leaf;
        leaf.size = 0.08f * u::m;
        leaf.lifetime = 1.8f * u::s;
        leaf.downward_acceleration =
          1.6f * isq::acceleration[u::m / pow<2> (u::s)];
        leaf.spread = 1.1f * one;
        leaf.flake = true;
        const velocity_t lift = velocity (
          velocity_value (vehicle.velocity ()) * 0.25f + Vec3 (0, 2.4f, 0));
        session.dust ().emit (rear_wheel,
                              lift,
                              (count + 1) / 2,
                              DisplayColor (0.93f, 0.67f, 0.20f),
                              leaf);
        session.dust ().emit (rear_wheel,
                              lift,
                              count / 2,
                              DisplayColor (0.86f, 0.44f, 0.14f),
                              leaf);
      }
    }

    // Roost: hard throttle sprays an arc of dirt clods backward off the rear
    // knobby, heaviest when the engine wins against the ground.
    if (driving && !pedalled && vehicle.grounded () && !in_water &&
        vehicle.thrust () > 0.6f * control_signal[one]) {
      const speed_t speed =
        length (velocity_value (vehicle.velocity ())) * (u::m / u::s);
      const proportion_t slip =
        (vehicle.thrust ().numerical_value_in (one) *
         (1.0f - std::min (1.0f, speed_value (speed) / 30.0f))) *
        proportion[one];
      if (slip > 0.15f * proportion[one]) {
        const scale_factor_t slip_s =
          slip.numerical_value_in (one) * scale_factor[one];
        Dust::Style roost;
        roost.size = 0.16f * u::m;
        roost.flake = true;
        roost.lifetime = 0.9f * u::s;
        roost.downward_acceleration =
          12.0f * isq::acceleration[u::m / pow<2> (u::s)];
        roost.spread = 0.5f * one;
        session.dust ().emit (
          rear_wheel,
          velocity (direction_value (heading) *
                      (-6.0f - 14.0f * slip_s.numerical_value_in (one)) +
                    Vec3 (0, 3.5f + 3.0f * slip_s.numerical_value_in (one), 0)),
          1 + static_cast<int> (slip_s.numerical_value_in (one) * 3.0f),
          clod_color,
          roost);
      }
    }

    // While the jets burn: hot additive embers shot out along them, a
    // thin smoke trailing off their ends, and, close over the ground, a
    // blast of whatever the ground is made of. The nozzles swing from
    // straight down at rest to back and down under full drive.
    if (driving && vehicle.boost_level () > 0.05f * proportion[one]) {
      const proportion_t level = vehicle.boost_level ();
      const radians_t swing = quantity_cast<isq::angular_measure> (
        1.047f * u::rad * vehicle.boost_drive ());
      const direction_t jet_way = unit_direction (
        normalized (Vec3 (0, -libm::cos (swing), 0) -
                    direction_value (heading) * libm::sin (swing)));
      const position_t nozzles =
        subject -
        quantity_cast<isq::position_vector> (along (heading, 0.18f * u::m)) +
        quantity_cast<isq::position_vector> (
          displacement (Vec3 (0, -0.04f, 0)));
      std::uniform_real_distribution<float> chance (0.0f, 1.0f);
      const auto happens = [&] (per_second_t rate) {
        const probability_t odds (rate * elapsed);
        return chance (logic.m_fx_rng) * probability[one] < odds;
      };
      if (happens (per_second_t (90.0f * level / u::s))) {
        Dust::Style ember;
        ember.size = 0.12f * u::m;
        ember.lifetime = 0.76f * u::s;
        ember.downward_acceleration =
          6.0f * isq::acceleration[u::m / pow<2> (u::s)];
        ember.spread = 0.35f * one;
        ember.additive = true;
        session.dust ().emit (
          nozzles +
            quantity_cast<isq::position_vector> (along (jet_way, 0.4f * u::m)),
          velocity (velocity_value (vehicle.velocity ()) * 0.6f +
                    direction_value (jet_way) * 16.0f),
          2,
          chance (logic.m_fx_rng) < 0.5f ? DisplayColor (.16f, 1.f, .75f)
                                         : DisplayColor (.76f, .48f, 1.f),
          ember);
      }
      if (happens (per_second_t (22.0f * level / u::s))) {
        Dust::Style smoke;
        smoke.size = 0.55f * u::m;
        smoke.lifetime = 1.1f * u::s;
        smoke.downward_acceleration =
          -1.5f * isq::acceleration[u::m / pow<2> (u::s)];
        smoke.spread = 0.45f * one;
        session.dust ().emit (
          nozzles +
            quantity_cast<isq::position_vector> (along (
              jet_way, (2.0f + 2.5f * level.numerical_value_in (one)) * u::m)),
          velocity (velocity_value (vehicle.velocity ()) * 0.3f +
                    direction_value (jet_way) * 3.0f),
          1,
          DisplayColor (0.62f, 0.60f, 0.58f),
          smoke);
      }
      if (vehicle.grounded () && direction_value (jet_way)[1] < -0.5f &&
          happens (per_second_t (40.0f * level / u::s))) {
        Dust::Style blast;
        blast.size = 0.30f * u::m;
        blast.lifetime = 0.9f * u::s;
        blast.downward_acceleration =
          3.0f * isq::acceleration[u::m / pow<2> (u::s)];
        blast.spread = 1.4f * one;
        const radians_t around = 6.2831853f * chance (logic.m_fx_rng) * u::rad;
        const direction_t out =
          unit_direction (Vec3 (libm::cos (around), 0.0f, libm::sin (around)));
        session.dust ().emit (
          moppe::position (position_value (nozzles) + Vec3 (0, -0.4f, 0)),
          velocity (direction_value (out) * 7.0f + Vec3 (0, 1.5f, 0)),
          in_water ? 3 : std::max (1, loose (3.0f * scale_factor[one])),
          in_water ? spray_color : dust_color,
          blast);
      }
    }

    // Exhaust smoke: faint gray puffs rise off the muffler while the
    // throttle is open.
    if (driving && !pedalled &&
        abs (vehicle.thrust ()) > 0.3f * control_signal[one]) {
      std::uniform_real_distribution<float> chance (0.0f, 1.0f);
      const probability_t puff (14.0f / u::s * elapsed);
      if (chance (logic.m_fx_rng) * probability[one] < puff) {
        Dust::Style smoke;
        smoke.size = 0.35f * u::m;
        smoke.lifetime = 0.8f * u::s;
        smoke.downward_acceleration =
          -2.5f * isq::acceleration[u::m / pow<2> (u::s)];
        smoke.spread = 0.25f * one;
        session.dust ().emit (
          subject -
            quantity_cast<isq::position_vector> (along (heading, 1.2f * u::m)) +
            quantity_cast<isq::position_vector> (
              displacement (Vec3 (0, -0.4f, 0))),
          velocity (velocity_value (vehicle.velocity ()) * 0.25f),
          1,
          DisplayColor (0.45f, 0.45f, 0.48f),
          smoke);
      }
    }

    // Wading fast throws up a bow wave.
    if (driving && in_water &&
        length (velocity_value (vehicle.velocity ())) * (u::m / u::s) >
          15.0f * (u::m / u::s))
      session.dust ().emit (
        moppe::position (position_value (subject) + Vec3 (0, -0.2f, 0)),
        velocity (velocity_value (vehicle.velocity ()) * 0.3f),
        3,
        spray_color);

    // Hard landings shake the camera and burst dirt outward: a low pancake of
    // dust plus a ring of ballistic clods.
    if (impact > 8.0f * (u::m / u::s)) {
      logic.m_shake = std::min (0.28f, 0.010f * speed_value (impact)) * u::deg;
      logic.m_shake_time = 0.0f * u::s;
      session.dust ().emit (
        moppe::position (position_value (subject) + Vec3 (0, -0.25f, 0)),
        velocity (velocity_value (vehicle.velocity ()) * 0.2f),
        in_water ? 12 : loose (12.0f * scale_factor[one]),
        in_water ? spray_color : dust_color);
      if (!in_water) {
        Dust::Style burst;
        burst.size = 0.2f * u::m;
        burst.flake = true;
        burst.lifetime = 1.1f * u::s;
        burst.downward_acceleration =
          10.0f * isq::acceleration[u::m / pow<2> (u::s)];
        burst.spread = 1.4f * one;
        session.dust ().emit (
          moppe::position (position_value (subject) + Vec3 (0, -0.2f, 0)),
          velocity (velocity_value (vehicle.velocity ()) * 0.15f +
                    Vec3 (0, 2.0f + 0.15f * speed_value (impact), 0)),
          (int)std::min (10.0f, speed_value (impact) * 0.5f),
          clod_color,
          burst);
      }
    }

    GameSessionAdvanceResult result;
    // Crashes hurt; health trickles back slowly. Falls from above a hundred
    // metres are simply fatal -- house rule.
    if (impact > 9.0f * (u::m / u::s))
      logic.m_health -= (speed_value (impact) - 9.0f) * 4.5f * health[one];
    if (driving && vehicle.pop_fall_drop () > 100.0f * u::m)
      logic.m_health = 0.0f * health[one];
    logic.m_health =
      std::min (100.0f * health[one],
                logic.m_health + 1.5f * seconds_value (elapsed) * health[one]);
    if (logic.m_health <= 0.0f * health[one]) {
      session.dust ().emit (subject,
                            velocity (Vec3 (0, 6, 0)),
                            40,
                            DisplayColor (1.0f, 0.5f, 0.1f));
      --logic.m_lives;
      if (logic.m_lives <= 0) {
        logic.m_game_over = true;
      } else {
        // Halfway through the hearts, the game offers its sympathies out
        // loud. The app realizes this platform effect after the advance.
        result.say_ouchies = logic.m_lives == 5;

        // Respawn where you crashed, upright on the ground.
        const meters_t ground = ground_at (surface, subject);
        const position_t respawn =
          at_height (plan (subject), ground + (pedalled ? 0.5f : 1.2f) * u::m);
        vehicle.reset (position_value (respawn));
        logic.m_health = 100.0f * health[one];
        logic.m_shake = 1.0f * u::deg;
        logic.m_shake_time = 0.0f * u::s;
      }
    }

    // Star pickups sparkle gold and top up the boost reserve.
    {
      const int picked =
        session.stars ().update (subject, logic.m_total_time, elapsed);
      if (picked > 0) {
        Dust::Style sparkle;
        sparkle.size = 0.38f * u::m;
        sparkle.lifetime = 0.85f * u::s;
        sparkle.downward_acceleration =
          -1.5f * isq::acceleration[u::m / pow<2> (u::s)];
        sparkle.spread = 1.7f * one;
        sparkle.additive = true;
        session.dust ().emit (session.stars ().last_pos (),
                              velocity (Vec3 (0, 4, 0)),
                              32,
                              DisplayColor (1.0f, 0.72f, 0.12f),
                              sparkle);
        Dust::Style flash;
        flash.size = 0.9f * u::m;
        flash.lifetime = 0.35f * u::s;
        flash.spread = 0.25f * one;
        flash.additive = true;
        session.dust ().emit (session.stars ().last_pos (),
                              velocity (Vec3 ()),
                              5,
                              DisplayColor (1.0f, 0.95f, 0.55f),
                              flash);
      }
    }

    if (driving)
      logic.m_odometer += length (velocity_value (vehicle.velocity ())) *
                          seconds_value (elapsed) * u::m;

    return result;
  }
}
