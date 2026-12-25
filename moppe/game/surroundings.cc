#include <moppe/game/yard.hh>
// What the walker does by hand, as part of the session's step: the clock,
// picking mushrooms and eggs, the camp's hammock and fire, supper in the
// pan, fishing from the bank or the boat, the beacons, and the animals and
// hens about (surroundings.hh).

#include <moppe/game/surroundings.hh>

#include <moppe/game/boatyard.hh>
#include <moppe/game/bus.hh>
#include <moppe/game/market.hh>

#include <moppe/game/camp.hh>
#include <moppe/game/companion.hh>
#include <moppe/game/convivial_places.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/rest_visits.hh>
#include <moppe/game/riga_play.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/ground_contact.hh>
#include <moppe/shared/farm_model.hh>
#include <moppe/shared/fishing.hh>
#include <moppe/shared/riga_sites.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <random>
#include <string>

namespace moppe::game {
  namespace {
    const PlacesPlan& places_of (const Surroundings& around) {
      static const PlacesPlan none;
      return around.places ? *around.places : none;
    }

    meters_t ground_at (const Surroundings& around, const position_t& at) {
      return terrain::surface_elevation_value (
               ground_height_at (*around.surface, plan (at))) *
             u::m;
    }

    using spatial::moved;

    square_meters_t plan_distance2 (const position_t& a, const position_t& b) {
      const plan_displacement_t d = plan (a) - plan (b);
      return x_of (d) * x_of (d) + z_of (d) * z_of (d);
    }

    meters_t plan_distance (const position_t& a, const position_t& b) {
      const plan_displacement_t d = plan (a) - plan (b);
      return libm::hypot (x_of (d), z_of (d));
    }

    speed_t horizontal_speed (const velocity_t& v) {
      return libm::hypot (x_of (v), z_of (v));
    }

    std::optional<direction_t> flat_unit (const direction_t& dir) {
      const displacement_t flat = displacement (
        Vec3 (direction_value (dir)[0], 0.0f, direction_value (dir)[2]));
      if (flat.magnitude () < 1e-3f * u::m)
        return std::nullopt;
      return direction_of (flat);
    }

    void splash (GameSession& session,
                 const Surroundings& around,
                 const position_t& at,
                 int drops,
                 proportion_t vigour) {
      const proportion_t shade =
        0.25f * proportion[one] + 0.65f * around.daylight;
      const float s = shade.numerical_value_in (one);
      Dust::Style spray;
      spray.size = 0.07f * u::m;
      spray.lifetime = 0.7f * u::s;
      spray.downward_acceleration =
        6.0f * isq::acceleration[u::m / pow<2> (u::s)];
      spray.spread = (0.5f + 0.5f * vigour.numerical_value_in (one)) * one;
      spray.flake = true;
      session.dust ().emit (
        moved (at, displacement (Vec3 (0, 0.03f, 0))),
        velocity (Vec3 (0, 1.2f + 1.4f * vigour.numerical_value_in (one), 0)),
        drops,
        DisplayColor (s, s * 1.02f, s),
        spray);
    }

    // The clock runs with play, and faster for someone lying down to
    // watch it.
    void
    pass_time (GameSession& session, const Surroundings& around, seconds_t dt) {
      GameLogicState& logic = session.logic ();
      clock_time_t& hours = logic.m_day_hours;
      const auto elapsed =
        around.day_pace * dt * logic.m_day_haste.numerical_value_in (one);
      hours += elapsed;
      // Only count accelerated time spent asleep. Sharing someone
      // else's sky or watching the view from a bench is not sleep.
      const auto& camp = logic.m_camp;
      if (camp.resting && camp.place_rest.kind != PlaceRest::Kind::bench &&
          logic.m_day_haste > 1.f * scale_factor[one]) {
        const auto skipped = elapsed - around.day_pace * dt;
        logic.m_body.sleep (mp_units::value_cast<float> (skipped.in (u::s)));
      }
      // Two players share one sky: whoever's clock is ahead leads, as
      // when one of them lies down to let the hours run. A little ahead
      // is caught up smoothly, a long way at once.
      if (!around.day_turning || !around.companion_clock)
        return;
      const auto behind = *around.companion_clock - hours;
      if (behind > 0.25 * si::hour)
        hours += behind;
      else if (behind > 0.0 * si::hour)
        hours += std::min (behind, behind * (6.0 * seconds_value (dt)));
    }

    // The pair of trees the walker stands between, if a hammock would
    // hang there; looked for again only once they have moved.
    void seek_hammock_site (GameSession& session, const Surroundings& around) {
      GameLogicState& logic = session.logic ();
      const position_t feet = session.walker ().position ();
      if (logic.m_hammock_sought_from &&
          length2 (position_value (feet) -
                   position_value (*logic.m_hammock_sought_from)) < 0.3f * 0.3f)
        return;
      logic.m_hammock_sought_from = feet;
      logic.m_hammock_at_hand = hammock_in_reach (session, around);
    }

    // What fries in the pan gives off a little steam, and then smoke.
    void steam_pan (GameSession& session, const Surroundings& around) {
      GameLogicState& logic = session.logic ();
      Camp& camp = logic.m_camp;
      const play_time_t now = logic.m_total_time;
      Pan& pan = camp.pan;
      if (!pan.on || now < pan.next_steam)
        return;
      const doneness_t cooked = pan_cooked (pan, now);
      const bool scorching = cooked > 1.2f * doneness[one];
      pan.next_steam = now + (scorching ? 0.25 : 0.45) * si::second;
      const proportion_t shade =
        scorching ? 0.18f * proportion[one]
                  : 0.55f * proportion[one] + 0.35f * around.daylight;
      const float s = shade.numerical_value_in (one);
      Dust::Style steam;
      steam.size = 0.16f * u::m;
      steam.lifetime = 1.6f * u::s;
      steam.downward_acceleration =
        -0.5f * isq::acceleration[u::m / pow<2> (u::s)];
      steam.spread = 0.25f * one;
      session.dust ().emit (
        moved (pan.place, displacement (Vec3 (0, 0.08f, 0))),
        velocity (Vec3 (0, 0.5f, 0)),
        1,
        DisplayColor (s, s, s),
        steam);
    }

    // On foot by open water, or at the helm of a boat that only floats,
    // the pick key casts a line, and while it is out the key is the
    // line's: it strikes when something takes the float under, and
    // otherwise winds the line in. Walking off, or getting the boat under
    // way, winds it in too; while a fish is fought in and held up, the
    // walker stands and the boat's engine rests.
    void go_fishing (GameSession& session,
                     const Surroundings& around,
                     InputFrame& input,
                     seconds_t dt) {
      GameLogicState& logic = session.logic ();
      Fishing& fishing = logic.m_fishing;
      Line& line = fishing.line;
      const play_time_t now = logic.m_total_time;
      const std::optional<Angler> from = angler (session);
      const bool afloat = logic.m_doing == Doing::driving (Machine::boat);
      if (!from || (line_out (line) && line.from_boat != afloat)) {
        line.phase = Line::Phase::idle;
        return;
      }
      if (!line_out (line))
        return;

      const bool fast = line.phase == Line::Phase::casting ||
                        line.phase == Line::Phase::waiting ||
                        line.phase == Line::Phase::biting ||
                        line.phase == Line::Phase::playing;
      bool gone;
      if (afloat) {
        // The line goes where the boat drifts; opening the throttle
        // while the float rides, or making way through the water
        // however it comes about, takes it in.
        line.stand = from->at;
        const mov::Boat& boat = session.boat ();
        const velocity_t way =
          boat.velocity () - current_at (around, boat.position ());
        const meters_t max_out = longest_cast + 4.0f * u::m;
        gone = horizontal_speed (way) > 1.5f * (u::m / u::s) ||
               plan_distance2 (line.bobber, from->at) > max_out * max_out ||
               (abs (input.drive) > 0.1f * control_signal[one] &&
                (line.phase == Line::Phase::waiting ||
                 line.phase == Line::Phase::biting));
      } else {
        gone =
          plan_distance2 (from->at, line.stand) > fishing_leash * fishing_leash;
      }
      if (fast && gone) {
        if (line.phase == Line::Phase::playing) {
          fishing.creel.last = line.fish;
          fishing.creel.last_lost = true;
          fishing.creel.last_time = now;
          line.bobber = fish_in_water (line, now);
        }
        line.phase = Line::Phase::empty;
        line.since = now;
      }

      const Line::Phase before = line.phase;
      tend_line (fishing, now, false);
      if (line.phase == Line::Phase::casting ||
          line.phase == Line::Phase::playing ||
          line.phase == Line::Phase::landed) {
        input.drive = 0.0f * control_signal[one];
        input.turn = 0.0f * control_signal[one];
        input.boost = 0.0f * proportion[one];
        input.run = false;
      }

      // A river carries the float downstream while there is water under
      // it and line to give: held back by a line to the bank, but along
      // with the boat it is cast from, which the river carries too.
      if (line.phase == Line::Phase::waiting) {
        const proportion_t carried =
          (line.from_boat ? 0.9f : 0.45f) * proportion[one];
        const position_t next =
          moved (line.bobber,
                 quantity_cast<isq::displacement> (
                   current_at (around, line.bobber) * (carried * dt)));
        const meters_t level = water_surface_at (
          *around.world, *around.surface, around.water, next, now);
        if (level - mov::ground_under (*around.surface, next) > 0.2f * u::m &&
            plan_distance (next, line.stand) < longest_cast + 2.5f * u::m)
          line.bobber = at_height (plan (next), level);
      }

      // The water answers: where the float lands, where it is taken
      // under, about a fish fought in, and where it leaves the water.
      if (before == Line::Phase::casting && line.phase == Line::Phase::waiting)
        splash (session, around, line.bobber, 4, 0.0f * proportion[one]);
      if (before == Line::Phase::waiting && line.phase == Line::Phase::biting)
        splash (session, around, line.bobber, 3, 0.2f * proportion[one]);
      if (line.phase == Line::Phase::playing && now >= line.next_splash) {
        line.next_splash = now + 0.18 * si::second;
        splash (session,
                around,
                fish_in_water (line, now),
                2,
                0.5f * proportion[one]);
      }
      if (before == Line::Phase::playing && line.phase == Line::Phase::landed) {
        logic.m_body.relieve (.88f * proportion[one]);
        splash (session, around, line.bobber, 8, 1.0f * proportion[one]);
      }
    }

    void return_unpoured_water (GameLogicState& logic) {
      auto& camp = logic.m_camp;
      if (camp.steam_contact &&
          seconds_between (logic.m_total_time, camp.steam_time) <
            pour_release) {
        camp.steam_contact.reset ();
        logic.m_canteen.state = Canteen::State::raw;
      }
    }

    // Sparks fly up from a burning fire and its smoke drifts off; a
    // doused one smoulders a while.
    void feed_fire (GameSession& session, const Surroundings& around) {
      GameLogicState& logic = session.logic ();
      Camp& camp = logic.m_camp;
      const play_time_t now = logic.m_total_time;
      const proportion_t burn = fire_burn (camp, now);
      const bool smouldering =
        !camp.fire && now - camp.fire_time < 8.0 * si::second;
      if (burn <= 0.02f * proportion[one] && !smouldering)
        return;
      std::uniform_real_distribution<float> unit (0.0f, 1.0f);
      std::mt19937& rng = logic.m_fx_rng;
      const auto scatter = [&] (meters_t reach) {
        return (unit (rng) - 0.5f) * 2.0f * reach;
      };
      const auto scatter_speed = [&] (speed_t reach) {
        return (unit (rng) - 0.5f) * 2.0f * reach;
      };
      if (burn > 0.3f * proportion[one] && now >= camp.next_spark) {
        camp.next_spark = now + (0.10 + 0.55 * unit (rng)) * si::second;
        Dust::Style spark;
        spark.size = 0.05f * u::m;
        spark.lifetime = (1.2f + unit (rng)) * u::s;
        spark.downward_acceleration =
          -0.6f * isq::acceleration[u::m / pow<2> (u::s)];
        spark.spread = 0.5f * one;
        spark.additive = true;
        session.dust ().emit (
          moved (camp.hearth,
                 displacement (Vec3 (meters_value (scatter (0.12f * u::m)),
                                     0.4f,
                                     meters_value (scatter (0.12f * u::m))))),
          velocity (Vec3 (speed_value (scatter_speed (0.5f * (u::m / u::s))),
                          1.3f + 1.4f * unit (rng),
                          speed_value (scatter_speed (0.5f * (u::m / u::s))))),
          unit (rng) < 0.3f ? 2 : 1,
          DisplayColor (1.0f, 0.62f, 0.22f),
          spark);
      }
      if (now >= camp.next_smoke) {
        camp.next_smoke = now + (smouldering ? 0.22 : 0.5) * si::second;
        // Smoke shows by the light there is to see it in.
        const proportion_t shade =
          0.06f * proportion[one] + 0.36f * around.daylight;
        const float s = shade.numerical_value_in (one);
        Dust::Style smoke;
        smoke.size = 0.5f * u::m;
        smoke.lifetime = 4.0f * u::s;
        smoke.downward_acceleration =
          -0.35f * isq::acceleration[u::m / pow<2> (u::s)];
        smoke.spread = 0.45f * one;
        session.dust ().emit (
          moved (camp.hearth, displacement (Vec3 (0, 0.9f, 0))),
          velocity (Vec3 (0.35f, 0.7f, 0.12f)),
          1,
          DisplayColor (s * 1.06f, s, s * 0.95f),
          smoke);
      }
    }

    // Each beacon burns as fiercely as the fire either player keeps on
    // it; the other's catch and die down here as they are heard of.
    void tend_beacons (GameSession& session, const Surroundings& around) {
      GameLogicState& logic = session.logic ();
      const play_time_t now = logic.m_total_time;
      const std::vector<Beacon>& beacons = logic.m_beacons;
      logic.m_their_beacons.resize (beacons.size ());
      logic.m_beacon_burn.resize (beacons.size ());
      for (std::size_t i = 0; i < beacons.size (); ++i) {
        Beacon& theirs = logic.m_their_beacons[i];
        bool lit = false;
        if (i < 32)
          for (const CompanionSnapshot& peer : around.companions)
            if (peer.beacons >> i & 1u) {
              lit = true;
              break;
            }
        if (lit != theirs.burning ()) {
          (lit ? theirs.lit : theirs.out) = now;
          std::cerr << "moppe: places: the other player "
                    << (lit ? "lit" : "put out") << " the beacon on sanctuary "
                    << i << std::endl;
        }
        logic.m_beacon_burn[i] =
          std::max (beacon_burn (beacons[i].lit, beacons[i].out, now),
                    beacon_burn (theirs.lit, theirs.out, now));
      }
    }

    // Hanging and taking down the hammock, lighting and dousing the
    // fire, lying down and getting up; and, while lying there, rocking it
    // and looking about, which is all that a sleeper's controls do.
    void tend_camp (GameSession& session,
                    const Surroundings& around,
                    InputFrame& input,
                    seconds_t dt) {
      GameLogicState& logic = session.logic ();
      Camp& camp = logic.m_camp;
      const play_time_t now = logic.m_total_time;
      // Watching a meal never locks movement or the camera. Once
      // dismissed it stays dismissed, even upon walking back to eat.
      if (now < camp.pan.watch_until &&
          (logic.m_doing != Doing::on_foot () || camp.resting ||
           input.cycle_camera || input.boost > .1f * proportion[one] ||
           abs (input.drive) > .08f * control_signal[one] ||
           abs (input.turn) > .08f * control_signal[one] ||
           abs (input.look_yaw) + abs (input.look_pitch) > .012f * u::rad ||
           !beside_pan (session)))
        camp.pan.watch_until = now;
      scale_factor_t haste = 1.0f * scale_factor[one];
      control_signal_t push = 0.0f * control_signal[one];
      if (logic.m_doing != Doing::on_foot ()) {
        if (camp.resting) {
          return_unpoured_water (logic);
          camp.resting = false;
          camp.rest_progress = 1.f * proportion[one];
          camp.place_rest.kind = PlaceRest::Kind::none;
          camp.rest_time = now;
        }
      } else if (camp.resting) {
        if (input.boost > 0.5f * proportion[one]) {
          get_up (session);
        } else if (camp.place_rest.kind != PlaceRest::Kind::none) {
          const bool bench = camp.place_rest.kind == PlaceRest::Kind::bench;
          const radians_t yaw_lim = (bench ? 1.65f : 1.25f) * u::rad;
          camp.gaze_yaw =
            std::clamp (camp.gaze_yaw + input.look_yaw, -yaw_lim, yaw_lim);
          camp.gaze_pitch =
            std::clamp (camp.gaze_pitch + radians_value (input.look_pitch) *
                                            inclination[u::rad],
                        -0.45f * inclination[u::rad],
                        1.15f * inclination[u::rad]);
          if (bench) {
            // Lingering on a bench keeps natural time; holding forward lets
            // the sun and clouds drift smoothly across the vista.
            if (input.drive > 0.3f * control_signal[one])
              haste = 24.0f * scale_factor[one];
          } else {
            // Sheltered in a vindskydd, hours glide forward to dawn after a
            // quiet moment (hold back to keep ordinary time).
            if (input.drive > -0.3f * control_signal[one])
              haste = 1.0f * scale_factor[one] +
                      (resting_haste - 1.0f * scale_factor[one]) *
                        smoothstep (2.5f,
                                    7.0f,
                                    seconds_value (
                                      seconds_between (now, camp.rest_time)));
          }
        } else {
          push = input.turn;
          camp.gaze_yaw = std::clamp (
            camp.gaze_yaw + input.look_yaw, -2.6f * u::rad, 2.6f * u::rad);
          camp.gaze_pitch =
            std::clamp (camp.gaze_pitch + radians_value (input.look_pitch) *
                                            inclination[u::rad],
                        -0.2f * inclination[u::rad],
                        1.5f * inclination[u::rad]);
          // After a quiet moment the hours begin to run; holding back
          // keeps them at their ordinary pace.
          if (input.drive > -0.3f * control_signal[one])
            haste = 1.0f * scale_factor[one] +
                    (resting_haste - 1.0f * scale_factor[one]) *
                      smoothstep (
                        2.5f,
                        7.0f,
                        seconds_value (seconds_between (now, camp.rest_time)));
        }
        const bool cycle = input.cycle_camera;
        input = {};
        input.cycle_camera = cycle;
      } else {
        if (camp.place_rest.kind != PlaceRest::Kind::none) {
          if (camp.place_rest.animated ()) {
            if (place_rest_load (camp, now) > proportion_t {}) {
              const bool cycle = input.cycle_camera;
              input = {};
              input.cycle_camera = cycle;
            } else {
              camp.place_rest = {};
              camp.rest_progress = 1.f * proportion[one];
            }
          } else {
            const auto speed = session.walker ().velocity ().magnitude ();
            camp.rising_hurry +=
              dt * (3.f * smoothstep (.12f, 2.4f, speed_value (speed)));
            if (place_rest_load (camp, now) <= proportion_t {}) {
              camp.place_rest.kind = PlaceRest::Kind::none;
              camp.rest_progress = 1.f * proportion[one];
            }
          }
        }
        seek_hammock_site (session, around);
      }
      if (camp.guest_bed && !camp.resting &&
          hammock_load (camp, now) <= proportion_t {}) {
        camp.guest_bed.reset ();
        camp.swing = {};
        camp.swing_rate = {};
      }
      // The hammock is a pendulum, damped more when no one is in it.
      camp.swing_rate +=
        (-6.8f / (u::s * u::s) * camp.swing -
         (camp.resting ? 0.30f : 0.9f) / u::s * camp.swing_rate +
         1.5f * input_value (push) * u::rad / (u::s * u::s)) *
        dt;
      camp.swing = std::clamp (
        camp.swing + camp.swing_rate * dt, -0.6f * u::rad, 0.6f * u::rad);
      logic.m_day_haste += (haste - logic.m_day_haste) *
                           std::min (1.0f, 1.5f * seconds_value (dt));
      feed_fire (session, around);
      tend_beacons (session, around);
    }
  }

  terrain::SurfaceElevation
  ground_height_at (const map::SurfaceGeometry& surface,
                    const plan_position_t& at) {
    return spatial::sample<terrain::surface_elevation> (
      surface, at_height (at, 0.0f * u::m));
  }

  std::optional<HammockSite> hammock_in_reach (const GameSession& session,
                                               const Surroundings& around) {
    if (!around.surface || !around.trunks)
      return {};
    const auto feet = session.walker ().position ();
    const auto trees = around.trunks->gather (feet, 8.f * u::m);
    // The trees and scanner stand on refined land when it is present.
    // A ridge on the coarse map can be above the entire clearing.
    const auto* fine = mov::attached_refinement (*around.surface);
    return hammock_site_at (
      trees,
      feet,
      [&] (plan_position_t at) {
        if (fine)
          if (const auto height = fine->sample_height (at))
            return *height;
        return ground_height_at (*around.surface, at);
      },
      around.hammock_aim ? &*around.hammock_aim : nullptr);
  }

  bool beside_hammock (const GameSession& session) {
    const Camp& camp = session.logic ().m_camp;
    return camp.hung &&
           hammock_distance (camp.hammock, session.walker ().position ()) <
             1.5f * u::m;
  }

  std::optional<PlaceRest> bench_at_hand (const GameSession& session,
                                          const Surroundings& around) {
    const GameLogicState& logic = session.logic ();
    const auto* tree = around.places && around.places->tree_bench
                         ? &*around.places->tree_bench
                         : nullptr;
    const auto* yard = around.places ? around.places->boatyard.get () : nullptr;
    const auto* day = around.places ? around.places->market.get () : nullptr;
    if ((!around.convivial && !around.bus && !tree && !yard && !day) ||
        logic.m_doing != Doing::on_foot () || logic.m_camp.resting)
      return std::nullopt;
    const position_t feet = session.walker ().position ();
    const plan_extent_t period =
      around.convivial && x_of (around.convivial->period) > 0.0f * u::m
        ? around.convivial->period
        : (around.bus      ? around.bus->period ()
           : around.places ? around.places->period
                           : plan_extent_t {});
    std::optional<PlaceRest> best;
    square_meters_t best_d2 = 2.6f * 2.6f * u::m2;
    const auto consider = [&] (const position_t& raw_seat,
                               const direction_t& fwd,
                               meters_t reach,
                               bool fireside = false,
                               bool level = false) {
      const position_t near =
        x_of (period) > 0.0f * u::m && z_of (period) > 0.0f * u::m
          ? terrain::nearest_image (raw_seat, feet, period)
          : raw_seat;
      const square_meters_t d2 = plan_distance2 (feet, near);
      if (d2 < reach * reach && d2 < best_d2) {
        best_d2 = d2;
        const meters_t gy =
          around.surface && !level ? ground_at (around, near) : y_of (near);
        best = PlaceRest {
          .kind = PlaceRest::Kind::bench,
          .seat = at_height (plan (near), gy),
          .forward = fwd,
          .return_spot = feet,
          .fireside = fireside,
        };
      }
    };
    if (yard && yard->workshop && yard->workshop->guest) {
      const auto site = yard->waterline ();
      const auto& bay = *yard->workshop;
      consider (site.world (*bay.guest),
                bay.side () > 0 ? site.across () : -site.across (),
                1.34f * u::m,
                false,
                true);
    }
    if (day)
      for (const auto& h : day->halls)
        if (h.bay.guest)
          consider (h.frame.world (*h.bay.guest),
                    h.bay.side () > 0 ? h.frame.across () : -h.frame.across (),
                    1.34f * u::m,
                    false,
                    true);
    if (tree && length (terrain::torus_offset (
                  plan (tree->root), plan (feet), period)) < 4.f * u::m) {
      // The boards are level even when the feet of the trestles differ.
      // Moving around the tree changes the view from the same bench.
      for (int j = tree->first + TreeBench::elbow;
           j <= tree->last - TreeBench::elbow;
           ++j)
        consider (tree->seat (j), tree->at (j), 1.65f * u::m, false, true);
    }
    if (around.convivial) {
      for (const ConvivialProp& prop : around.convivial->props) {
        if (prop.kind == ConvivialPropKind::ViewBench) {
          consider (
            prop.at, prop.forward, 2.6f * u::m, false, prop.has_footboard);
        } else if (prop.kind == ConvivialPropKind::Campsite) {
          // Fireside bench stands 1.75 m in front of the fire ring, facing it.
          const position_t seat =
            moved (prop.at, along (prop.forward, 1.75f * u::m));
          consider (seat,
                    unit_direction (-direction_value (prop.forward)),
                    2.2f * u::m,
                    true);
        }
      }
    }
    if (around.bus) {
      for (const BusStop& stop : around.bus->stops ()) {
        if (!stop.shelter)
          continue;
        const direction_t to_road =
          unit_direction (Vec3 (direction_value (stop.forward)[2],
                                0.0f,
                                -direction_value (stop.forward)[0]));
        const position_t shelter_at =
          stop.shelter->point_for (terrain::world_origin, feet, period);
        // The shelter bench runs along the inside back wall (-0.45 m from
        // shelter center along to_road), facing straight out toward the road.
        const position_t seat =
          moved (shelter_at, along (to_road, -0.45f * u::m));
        consider (seat, to_road, 2.5f * u::m);
      }
    }
    return best;
  }

  std::optional<PlaceRest> shelter_at_hand (const GameSession& session,
                                            const Surroundings& around) {
    const GameLogicState& logic = session.logic ();
    if (logic.m_doing != Doing::on_foot () || logic.m_camp.resting)
      return std::nullopt;
    const position_t feet = session.walker ().position ();
    const auto bed = [&] (const Building& b,
                          plan_extent_t span) -> std::optional<PlaceRest> {
      const auto at = terrain::nearest_image (b.at, feet, span);
      const auto d = feet - at;
      const auto axis = spatial::left_of (b.forward);
      if (abs (dot (d, axis)) > 3.32f * u::m ||
          abs (dot (d, b.forward)) > 2.32f * u::m ||
          abs (y_of (feet) - y_of (at) - .64f * u::m) > .55f * u::m)
        return {};
      const auto seat =
        position (building_frame (b).transform_point (farm_model::house_bed) +
                  displacement_value (at - b.at));
      if (plan_distance2 (feet, seat) > 1.65f * 1.65f * u::m2)
        return {};
      return PlaceRest { .kind = PlaceRest::Kind::shelter,
                         .seat = seat,
                         .forward = axis,
                         .return_spot = feet,
                         .cottage = true };
    };
    if (around.base && around.base->house.valid)
      if (auto rest = bed (around.base->house.building, around.base->period))
        return rest;
    if (around.places)
      if (auto* b = around.places->cottage_at (feet))
        if (auto rest = bed (*b, around.places->period))
          return rest;
    if (!around.convivial)
      return {};
    const plan_extent_t period = around.convivial->period;
    std::optional<PlaceRest> best;
    square_meters_t best_d2 = 2.85f * 2.85f * u::m2;
    for (const ConvivialProp& prop : around.convivial->props) {
      if (prop.kind != ConvivialPropKind::Campsite)
        continue;
      // Vindskydd timber sleeping deck sits behind the hearth at z = -2.55 m,
      // looking out (+forward) across the fire ring and peak vista.
      const position_t raw_deck =
        moved (prop.at, along (prop.forward, -2.55f * u::m));
      const position_t near =
        x_of (period) > 0.0f * u::m && z_of (period) > 0.0f * u::m
          ? terrain::nearest_image (raw_deck, feet, period)
          : raw_deck;
      const square_meters_t d2 = plan_distance2 (feet, near);
      if (d2 < best_d2) {
        best_d2 = d2;
        const meters_t gy = around.surface ? ground_at (around, near)
                                           : position_value (near)[1] * u::m;
        best = PlaceRest {
          .kind = PlaceRest::Kind::shelter,
          .seat = at_height (plan (near), gy + 0.36f * u::m),
          .forward = prop.forward,
          .return_spot = feet,
        };
      }
    }
    return best;
  }

  std::optional<std::size_t> kiosk_at_hand (const GameSession& session,
                                            const Surroundings& around) {
    const GameLogicState& logic = session.logic ();
    if (!around.convivial || logic.m_doing != Doing::on_foot () ||
        logic.m_camp.resting)
      return std::nullopt;
    const position_t feet = session.walker ().position ();
    const plan_extent_t period = around.convivial->period;
    std::optional<std::size_t> best;
    square_meters_t best_d2 = 3.2f * 3.2f * u::m2;
    for (std::size_t i = 0; i < around.convivial->props.size (); ++i) {
      const ConvivialProp& prop = around.convivial->props[i];
      if (prop.kind != ConvivialPropKind::Trailhead)
        continue;
      const position_t near =
        x_of (period) > 0.0f * u::m && z_of (period) > 0.0f * u::m
          ? terrain::nearest_image (prop.at, feet, period)
          : prop.at;
      const square_meters_t d2 = plan_distance2 (feet, near);
      if (d2 < best_d2) {
        best_d2 = d2;
        best = i;
      }
    }
    return best;
  }

  std::optional<ComputerStationKind>
  computer_at_hand (const GameSession& session, const Surroundings& around) {
    const GameLogicState& logic = session.logic ();
    if (!around.base || logic.m_doing != Doing::on_foot () ||
        logic.m_camp.resting)
      return std::nullopt;
    return programming_house_station_at (*around.base,
                                         session.walker ().position ());
  }

  std::optional<position_t> hearth_ahead (const GameSession& session,
                                          const Surroundings& around) {
    const Walker& walker = session.walker ();
    const std::optional<direction_t> ahead = flat_unit (walker.heading ());
    if (!ahead)
      return std::nullopt;
    const position_t ahead_spot =
      moved (walker.position (), along (*ahead, 1.3f * u::m));
    const meters_t ground = ground_at (around, ahead_spot);
    if (ground < around.world->water_level + 0.2f * u::m)
      return std::nullopt;
    const position_t hearth = at_height (plan (ahead_spot), ground);
    const direction_t side = unit_direction (
      Vec3 (direction_value (*ahead)[2], 0.0f, -direction_value (*ahead)[0]));
    for (const displacement_t& off : { along (*ahead, 0.5f * u::m),
                                       along (*ahead, -0.5f * u::m),
                                       along (side, 0.5f * u::m),
                                       along (side, -0.5f * u::m) })
      if (abs (ground_at (around, moved (hearth, off)) - ground) > 0.22f * u::m)
        return std::nullopt;
    // Keep the dry, level-ground test on the simulation surface. Seat
    // the stones and everything they carry on the actual near triangles,
    // just as we do for the hiker's boots. Only the plan position is
    // used for reach, including when a companion cooks on this fire.
    const auto bed = mov::mesh_contact (*around.surface, plan (hearth));
    return at_height (plan (hearth), bed.height);
  }

  std::optional<position_t> fire_at_hand (const GameSession& session,
                                          const Surroundings& around) {
    const GameLogicState& logic = session.logic ();
    if (logic.m_doing != Doing::on_foot () || logic.m_camp.resting)
      return std::nullopt;
    const position_t feet = session.walker ().position ();
    const Camp& camp = logic.m_camp;
    std::optional<position_t> found;
    square_meters_t nearest = 2.4f * 2.4f * u::m2;
    const auto consider = [&] (const position_t& hearth, proportion_t burn) {
      if (around.hearth_aim &&
          (*around.hearth_aim - hearth).magnitude () >= .15f * u::m)
        return;
      const square_meters_t dist2 = plan_distance2 (feet, hearth);
      if (burn > 0.5f * proportion[one] && dist2 < nearest) {
        nearest = dist2;
        found = hearth;
      }
    };
    consider (camp.hearth, fire_burn (camp, logic.m_total_time));
    for (const CompanionSnapshot& peer : around.companions)
      if (peer.hearth_laid)
        consider (peer.hearth, peer.fire_burn);
    const PlacesPlan& places = places_of (around);
    if (around.riga && around.riga->fukusima) {
      const auto fire = around.riga->fukusima->fire.world (riga::hearth);
      const auto near = terrain::nearest_image (fire, feet, places.period);
      if (abs (y_of (near) - y_of (feet)) < 1.f * u::m)
        consider (near, riga::pit_burn (logic.m_riga, logic.m_total_time));
    }
    for (std::size_t i = 0;
         i < places.sanctuaries.size () && i < logic.m_beacon_burn.size ();
         ++i)
      consider (places.sanctuaries[i].hearth, logic.m_beacon_burn[i]);
    return found;
  }

  bool beside_pan (const GameSession& session) {
    const GameLogicState& logic = session.logic ();
    const Pan& pan = logic.m_camp.pan;
    if (!pan.on || logic.m_doing != Doing::on_foot () || logic.m_camp.resting)
      return false;
    return plan_distance2 (session.walker ().position (), pan.place) <
           pan_reach * pan_reach;
  }

  bool food_for_pan (const GameLogicState& logic) {
    const auto& basket = logic.m_basket;
    return basket.used < basket.picked.size () || basket.eggs > 0 ||
           logic.m_fishing.creel.kept () > 0;
  }

  Supper supper_in_pan (const Pan& pan, play_time_t now) {
    if (!pan.on)
      return Supper::none;
    if (can_turn (pan, now))
      return Supper::turn;
    const doneness_t cooked = pan_cooked (pan, now);
    return cooked < 1.f * doneness[one]    ? Supper::frying
           : cooked > 1.4f * doneness[one] ? Supper::eat_burnt
                                           : Supper::eat;
  }

  Supper supper_at_hand (const GameSession& session,
                         const Surroundings& around) {
    const GameLogicState& logic = session.logic ();
    const Camp& camp = logic.m_camp;
    if (beside_pan (session))
      return supper_in_pan (camp.pan, logic.m_total_time);
    if (!camp.pan.on && food_for_pan (logic) && fire_at_hand (session, around))
      return Supper::fry;
    return Supper::none;
  }

  std::optional<std::size_t> beacon_at_hand (const GameSession& session,
                                             const Surroundings& around) {
    const GameLogicState& logic = session.logic ();
    if (logic.m_doing != Doing::on_foot () || logic.m_camp.resting)
      return std::nullopt;
    return sanctuary_at_hand (places_of (around),
                              session.walker ().position ());
  }

  bool their_beacon (const GameLogicState& logic, std::size_t i) {
    return i < logic.m_their_beacons.size () &&
           logic.m_their_beacons[i].burning ();
  }

  std::optional<std::size_t> egg_at_hand (const GameSession& session,
                                          const Surroundings& around) {
    const GameLogicState& logic = session.logic ();
    if (logic.m_doing != Doing::on_foot () || logic.m_camp.resting)
      return std::nullopt;
    const PlacesPlan& places = places_of (around);
    return nest_within_reach (around.nests,
                              logic.m_nests,
                              session.walker ().position (),
                              session.walker ().heading (),
                              places.period);
  }

  std::optional<Angler> angler (const GameSession& session) {
    const GameLogicState& logic = session.logic ();
    if (logic.m_doing == Doing::on_foot () && !logic.m_camp.resting &&
        !session.walker ().swimming ()) {
      const Walker& walker = session.walker ();
      return Angler { walker.position (), walker.heading () };
    }
    if (logic.m_doing == Doing::driving (Machine::boat)) {
      const mov::Boat& boat = session.boat ();
      return Angler {
        boat.helm_seat (),
        unit_direction (Quaternion::rotate (
          direction_value (boat.forward ()), Vec3 (0, 1, 0), -logic.m_look_yaw))
      };
    }
    return std::nullopt;
  }

  velocity_t current_at (const Surroundings& around, const position_t& at) {
    if (!around.water)
      return velocity (Vec3 ());
    velocity_t current = velocity (
      around.water
        .sample<terrain::water_velocity> (at_height (plan (at), 0.0f * u::m))
        .numerical_value_in (u::m / u::s));
    velocity_value (current)[1] = 0.0f;
    return current;
  }

  bool boat_drifting (const GameSession& session, const Surroundings& around) {
    const mov::Boat& boat = session.boat ();
    velocity_t way = boat.velocity () - current_at (around, boat.position ());
    velocity_value (way)[1] = 0.0f;
    return boat.afloat () && abs (boat.state ().drive) < 0.1f * one &&
           length2 (velocity_value (way)) < 0.8f * 0.8f;
  }

  std::optional<FishingWater> water_ahead (const GameSession& session,
                                           const Surroundings& around) {
    const std::optional<Angler> from = angler (session);
    if (!from || !around.water)
      return std::nullopt;
    const std::optional<direction_t> ahead = flat_unit (from->ahead);
    if (!ahead)
      return std::nullopt;
    if (session.logic ().m_doing == Doing::driving (Machine::boat)) {
      const std::optional<direction_t> bow =
        flat_unit (session.boat ().forward ());
      if (!bow || dot (*ahead, *bow).numerical_value_in (one) < -0.17f)
        return std::nullopt;
    }
    const auto sheets = around.water;
    const meters_t sea = around.world->water_level;
    const auto at_spot = [&] (position_t spot) -> std::optional<FishingWater> {
      // Aim and casts must agree at the shore. In a refined patch the
      // water covers the local bed, not the coarse cell beneath it.
      // This also keeps the float off bridge decks.
      const meters_t ground = mov::ground_under (*around.surface, spot);
      const meters_t level =
        still_water_at (*around.world, *around.surface, sheets, spot);
      if (level - ground < fishing_depth ||
          mov::on_frozen_ice (*around.surface, spot))
        return std::nullopt;
      const position_t at = at_height (plan (spot), level);
      FishingWater found { .aim = at, .upland = level > sea + 150.0f * u::m };
      const position_t where = at_height (plan (at), 0.0f * u::m);
      const meters_t sheet =
        terrain::surface_elevation_value (
          sheets.sample<terrain::surface_elevation> (where)) *
        u::m;
      if (sheet > ground && sheet > sea + 0.05f * u::m)
        found.waters =
          horizontal_speed (current_at (around, at)) > 0.15f * (u::m / u::s)
            ? Waters::running
            : Waters::still;
      else
        found.waters = Waters::sea;
      return found;
    };
    if (around.cast_aim && session.logic ().m_doing == Doing::on_foot ()) {
      const auto target = *around.cast_aim;
      const auto distance = length (plan (target) - plan (from->at));
      if (distance < shortest_cast || distance > longest_cast)
        return {};
      const auto level = at_height (plan (target), y_of (from->at));
      const auto towards = direction_of (level - from->at);
      if (dot (*ahead, towards).numerical_value_in (one) < .99f)
        return {};
      return at_spot (target);
    }
    for (meters_t reach = longest_cast; reach >= shortest_cast;
         reach -= 0.5f * u::m)
      if (auto water = at_spot (moved (from->at, along (*ahead, reach))))
        return water;
    return std::nullopt;
  }

  std::optional<Waters> drinking_water_at_hand (const GameSession& session,
                                                const Surroundings& around) {
    if (session.logic ().m_doing != Doing::on_foot () || !around.water ||
        !around.world || !around.surface)
      return std::nullopt;
    const Walker& walker = session.walker ();
    const position_t feet = walker.position ();
    const displacement_t level_ahead = displacement (
      Vec3 (static_cast<float> (direction_value (walker.heading ())[0]),
            0.0f,
            static_cast<float> (direction_value (walker.heading ())[2])));
    const direction_t ahead = level_ahead.magnitude () > 1e-3f * u::m
                                ? direction_of (level_ahead)
                                : unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    const meters_t sea = around.world->water_level;
    const auto sample = [&] (position_t at) -> std::optional<Waters> {
      const meters_t ground = mov::ground_under (*around.surface, at);
      const meters_t level =
        still_water_at (*around.world, *around.surface, around.water, at);
      if (level - ground < min_scoop_depth ||
          mov::on_frozen_ice (*around.surface, at))
        return {};
      const position_t where = at_height (plan (at), 0.0f * u::m);
      const meters_t sheet =
        terrain::surface_elevation_value (
          around.water.sample<terrain::surface_elevation> (where)) *
        u::m;
      if (sheet > ground && sheet > sea + 0.05f * u::m) {
        const speed_t flow =
          quantity_cast<isq::speed> (current_at (around, at).magnitude ());
        return flow > 0.15f * (u::m / u::s) ? Waters::running : Waters::still;
      }
      return Waters::sea;
    };
    if (around.scoop_aim) {
      const auto at = at_height (plan (*around.scoop_aim), y_of (feet));
      const auto away = plan_distance (at, feet);
      if (away > max_scoop_reach ||
          (away > .1f * u::m &&
           dot (ahead, direction_of (at - feet)).numerical_value_in (one) <
             .99f))
        return {};
      return sample (at);
    }
    for (auto reach = 0.f * u::m; reach <= max_scoop_reach; reach += .4f * u::m)
      if (const auto source = sample (moved (feet, along (ahead, reach))))
        return source;
    return std::nullopt;
  }

  void take_water (GameSession& session, const Surroundings& around) {
    GameLogicState& logic = session.logic ();
    Canteen& canteen = logic.m_canteen;
    if (canteen.state != Canteen::State::empty)
      return;
    const std::optional<Waters> source =
      drinking_water_at_hand (session, around);
    if (!source)
      return;
    canteen.state = Canteen::State::raw;
    canteen.source = *source;
    canteen.filter_progress = 0.0f * proportion[one];
    canteen.note = Canteen::Note::took_water;
    canteen.note_time = logic.m_total_time;
  }

  void filter_water (GameSession& session) {
    GameLogicState& logic = session.logic ();
    Canteen& canteen = logic.m_canteen;
    if (canteen.state != Canteen::State::raw)
      return;
    canteen.state = Canteen::State::filtering;
    canteen.filter_started = logic.m_total_time;
    canteen.filter_progress = 0.0f * proportion[one];
    canteen.note = Canteen::Note::filtering_started;
    canteen.note_time = logic.m_total_time;
  }

  void tend_canteen (GameSession& session) {
    GameLogicState& logic = session.logic ();
    Canteen& canteen = logic.m_canteen;
    if (canteen.state != Canteen::State::filtering)
      return;
    const seconds_t elapsed =
      seconds_between (logic.m_total_time, canteen.filter_started);
    const proportion_t progress =
      std::clamp ((elapsed / Canteen::filter_duration).numerical_value_in (one),
                  0.0f,
                  1.0f) *
      proportion[one];
    canteen.filter_progress = progress;
    if (elapsed >= Canteen::filter_duration) {
      canteen.state = Canteen::State::filtered;
      canteen.filter_progress = 1.0f * proportion[one];
      canteen.note = Canteen::Note::filtered_ready;
      canteen.note_time = logic.m_total_time;
    }
  }

  void drink_water (GameSession& session) {
    GameLogicState& logic = session.logic ();
    Canteen& canteen = logic.m_canteen;
    if (canteen.state != Canteen::State::filtered)
      return;
    canteen.state = Canteen::State::empty;
    canteen.filter_progress = 0.0f * proportion[one];
    canteen.drank_time = logic.m_total_time;
    canteen.note = Canteen::Note::drank_water;
    canteen.note_time = logic.m_total_time;
    ++canteen.drinks_taken;
    logic.m_body.relieve (.42f * proportion[one]);
    logic.m_health =
      std::min (100.0f * health[one], logic.m_health + 30.0f * health[one]);
  }

  std::optional<std::uint32_t> mushroom_at_hand (const GameSession& session,
                                                 const Surroundings& around) {
    if (!around.mushrooms || session.logic ().m_doing != Doing::on_foot ())
      return std::nullopt;
    const Walker& walker = session.walker ();
    return around.mushrooms->within_reach (walker.position (),
                                           walker.heading ());
  }

  void pick (GameSession& session,
             const Surroundings& around,
             std::uint32_t mushroom) {
    GameLogicState& logic = session.logic ();
    Basket& basket = logic.m_basket;
    const MushroomSite& site = around.mushrooms->site (mushroom);
    basket.last_reach_time = logic.m_total_time;
    basket.last_egg = false;
    basket.last_kind = site.kind;
    // A poisonous one is left where it grows.
    basket.last_refused = !mushroom_edible (site.kind);
    if (basket.last_refused)
      return;
    basket.picked.push_back (mushroom);
    ++basket.count[static_cast<int> (site.kind)];
  }

  void take_egg (GameSession& session, std::size_t nest) {
    GameLogicState& logic = session.logic ();
    Basket& basket = logic.m_basket;
    if (basket.eggs >= basket_holds_eggs)
      return;
    --logic.m_nests[nest].eggs;
    ++basket.eggs;
    basket.last_reach_time = logic.m_total_time;
    basket.last_egg = true;
    basket.last_refused = false;
  }

  void cook (GameSession& session, const Surroundings& around) {
    GameLogicState& logic = session.logic ();
    Camp& camp = logic.m_camp;
    Basket& basket = logic.m_basket;
    const play_time_t now = logic.m_total_time;
    switch (supper_at_hand (session, around)) {
    case Supper::fry: {
      const auto hearth = *fire_at_hand (session, around);
      Pan pan = pan_set_on (
        hearth, session.walker ().position (), session.camera ().position ());
      // Fukušima has a fixed stack of split logs rising .285 m above
      // the hearth. Hold the pan above it, including on the far image.
      const auto at_pit = [&] {
        if (!around.riga || !around.riga->fukusima)
          return false;
        const auto pit = around.riga->fukusima->fire.world (riga::hearth);
        const auto near =
          terrain::nearest_image (pit, hearth, places_of (around).period);
        return (near - hearth).magnitude () < .15f * u::m;
      };
      if (around.on_grill (hearth) || at_pit ())
        pan.place = at_height (plan (pan.place), y_of (hearth) + grate_height);
      pan.since = now;
      pan.watch_until = now + 12.0 * si::second;
      pan.next_steam = now + 1.0 * si::second;
      // A fish first, if there is one, and mushrooms beside it.
      Creel& creel = logic.m_fishing.creel;
      if (creel.kept () > 0) {
        pan.has_fish = true;
        pan.fish = creel.fish[creel.used++];
      }
      // Then eggs, and mushrooms in the room they leave.
      const int room = Pan::room - (pan.has_fish ? 2 : 0);
      pan.eggs = std::min (basket.eggs, room);
      basket.eggs -= pan.eggs;
      while (pan.count + pan.eggs < room &&
             basket.used < basket.picked.size ()) {
        const std::uint32_t index = basket.picked[basket.used++];
        pan.mushrooms[pan.count++] = index;
        if (around.mushrooms && around.mushrooms->has_site (index)) {
          int& kind_count =
            basket
              .count[static_cast<int> (around.mushrooms->site (index).kind)];
          if (kind_count > 0)
            --kind_count;
        }
      }
      camp.pan = pan;
      break;
    }
    case Supper::turn:
      camp.pan.turn_at = seconds_between (now, camp.pan.since);
      break;
    case Supper::eat:
    case Supper::eat_burnt: {
      // Eating mends the walker, less so what was left to burn.
      camp.ate_cooked =
        pan_cooked (camp.pan, now).numerical_value_in (one) * proportion[one];
      camp.ate_count = camp.pan.count;
      camp.ate_eggs = camp.pan.eggs;
      camp.ate_fish = camp.pan.has_fish;
      camp.ate = camp.pan.fish;
      camp.ate_time = now;
      const auto servings =
        camp.ate_count + camp.ate_eggs + (camp.ate_fish ? 2 : 0);
      const bool burnt = camp.ate_cooked > 1.4f * proportion[one];
      logic.m_body.eat ((burnt ? .10f : .25f) * servings * proportion[one]);
      camp.pan.watch_until = std::min (camp.pan.watch_until, now);
      camp.pan.on = false;
      logic.m_health = std::min (100.0f * health[one],
                                 logic.m_health + (burnt ? 5.0f : 20.0f) *
                                                    servings * health[one]);
      break;
    }
    case Supper::frying:
    case Supper::none:
      break;
    }
  }

  void cast (GameSession& session, const Surroundings& around) {
    GameLogicState& logic = session.logic ();
    const std::optional<Angler> from = angler (session);
    const std::optional<FishingWater> water = water_ahead (session, around);
    if (!from || !water)
      return;
    Line& line = logic.m_fishing.line;
    cast_line (line,
               from->at,
               water->aim,
               water->waters,
               water->upland,
               logic.m_total_time);
    line.from_boat = logic.m_doing == Doing::driving (Machine::boat);
  }

  void tend_line_by_hand (GameSession& session) {
    GameLogicState& logic = session.logic ();
    const auto before = logic.m_fishing.line.phase;
    tend_line (logic.m_fishing, logic.m_total_time, true);
    if (before == Line::Phase::playing &&
        logic.m_fishing.line.phase == Line::Phase::landed)
      logic.m_body.relieve (.88f * proportion[one]);
  }

  void hang_hammock (GameSession& session, const Surroundings& around) {
    GameLogicState& logic = session.logic ();
    // A harvester can remove either tree even while the walker stands
    // still. Recheck at the instant a hand reaches for the strap.
    auto directed = around;
    if (!directed.hammock_aim)
      directed.hammock_aim = logic.m_hammock_at_hand;
    if (!directed.hammock_aim)
      return;
    const auto site = hammock_in_reach (session, directed);
    if (!site)
      return;
    Camp& camp = logic.m_camp;
    camp.hung = true;
    camp.hammock = *site;
    camp.swing = 0.0f * u::rad;
    camp.swing_rate = 0.5f * u::rad / u::s;
  }

  void take_down_hammock (GameSession& session) {
    session.logic ().m_camp.hung = false;
  }

  void lie_down (GameSession& session, std::optional<HammockSite> guest_bed) {
    GameLogicState& logic = session.logic ();
    Camp& camp = logic.m_camp;
    camp.rest_progress = hammock_load (camp, logic.m_total_time);
    camp.guest_bed = guest_bed;
    const auto side = hammock_across (camp.active_bed ());
    const auto eye =
      session.camera ().position () - hammock_middle (camp.active_bed ());
    camp.view_from_other_side =
      dot (displacement_value (eye), direction_value (side)) < 0.f;
    camp.place_rest.kind = PlaceRest::Kind::none;
    camp.resting = true;
    camp.rest_time = logic.m_total_time;
    camp.swing_rate +=
      (camp.view_from_other_side ? .37f : -.37f) * u::rad / u::s;
    camp.gaze_yaw = 0.0f * u::rad;
    camp.gaze_pitch = 1.1f * inclination[u::rad];
  }

  namespace {
    void settle_at (GameSession& session,
                    PlaceRest spot,
                    PlaceRest::Kind kind,
                    inclination_t pitch) {
      auto& logic = session.logic ();
      auto& camp = logic.m_camp;
      const auto now = logic.m_total_time;
      const bool same =
        camp.place_rest.kind == kind &&
        (camp.place_rest.seat - spot.seat).magnitude () < .01f * u::m;
      camp.rest_progress = same ? place_rest_load (camp, now) : proportion_t {};
      camp.rising_hurry = {};
      camp.resting = true;
      spot.kind = kind;
      camp.place_rest = spot;
      camp.rest_time = now;
      if (camp.rest_progress == proportion_t {}) {
        camp.gaze_yaw = {};
        camp.gaze_pitch = pitch;
      }
    }
  }

  void sit_bench (GameSession& session, const PlaceRest& spot) {
    settle_at (
      session, spot, PlaceRest::Kind::bench, .04f * inclination[u::rad]);
  }

  void rest_shelter (GameSession& session, const PlaceRest& spot) {
    settle_at (
      session, spot, PlaceRest::Kind::shelter, .08f * inclination[u::rad]);
  }

  void read_kiosk (GameSession& session) {
    session.logic ().m_camp.kiosk_map_requested = true;
  }

  void use_computer (GameSession& session, ComputerStationKind kind) {
    session.logic ().m_camp.computer_requested =
      kind == ComputerStationKind::radar ? 2u : 1u;
  }

  void get_up (GameSession& session) {
    GameLogicState& logic = session.logic ();
    Camp& camp = logic.m_camp;
    if (logic.m_total_time - camp.rest_time <= 0.8 * si::second)
      return;
    return_unpoured_water (logic);
    const auto load = camp.place_rest.kind == PlaceRest::Kind::none
                        ? hammock_load (camp, logic.m_total_time)
                        : place_rest_load (camp, logic.m_total_time);
    camp.rest_progress = 1.f * proportion[one] - load;
    camp.rising_hurry = {};
    camp.resting = false;
    camp.rest_time = logic.m_total_time;
  }

  void leave_visit (GameSession& session) {
    auto& logic = session.logic ();
    auto& camp = logic.m_camp;
    auto& play = logic.m_riga;
    const auto now = logic.m_total_time;
    if (play.pouring) {
      // Leaving before release keeps the ladle. Once thrown, the water
      // reaches the stove even as the player travels away.
      if (seconds_between (now, camp.steam_time) >= pour_release &&
          play.stove.apply (SaunaAction::pour))
        play.poured = now;
      play.pouring = false;
    } else {
      return_unpoured_water (logic);
    }
    play.in_hot_room = false;
    play.yard.sliding = false;
    yard::park (play.yard);
    irrigation::leave (play.water);
    play.nozzle = {};
    play.trigger_ready = false;
    if (logic.m_sand.active)
      sand::end (logic.m_sand);
    camp.steam_time = play_time (-100.);
    camp.steam_contact.reset ();
    camp.resting = false;
    camp.rest_time = play_time (-100.);
    camp.rest_progress = {};
    camp.rising_hurry = {};
    camp.place_rest = {};
    camp.guest_bed.reset ();
    camp.swing = {};
    camp.swing_rate = {};
    camp.pan.watch_until = play_time (-100.);
    logic.m_day_haste = 1.f * scale_factor[one];
    logic.m_hammock_at_hand.reset ();
    logic.m_hammock_sought_from.reset ();

    // The ladder and point approach can take control of the next step
    // even after a map jump. Preserve the stove and the actual door
    // positions so the colliders keep following their opening motion.
    auto& room = logic.m_sauna;
    const auto heat = room.heat;
    const auto door = room.door, entry = room.entry;
    room = {};
    room.heat = heat;
    room.door = door;
    room.entry = entry;
  }

  void tend_beacon (GameSession& session,
                    const Surroundings& around,
                    std::size_t beacon) {
    // A sanctuary's fire is lit on its platform, and shows from the
    // summits that see it.
    GameLogicState& logic = session.logic ();
    const play_time_t now = logic.m_total_time;
    Beacon& b = logic.m_beacons[beacon];
    if (b.burning () || !their_beacon (logic, beacon))
      (b.burning () ? b.out : b.lit) = now;
    const PlacesPlan& places = places_of (around);
    std::cerr << "moppe: places: the beacon on sanctuary " << beacon
              << (b.burning () ? " lit, seen from " : " put out")
              << (b.burning () ? std::to_string (
                                   places.sanctuaries[beacon].seen_from.size ())
                               : std::string ())
              << (b.burning () ? " others" : "") << std::endl;
  }

  bool grill_lit (const Camp& camp, const Surroundings& around) {
    if (camp.fire && around.on_grill (camp.hearth))
      return true;
    for (const auto& peer : around.companions)
      if (peer.hearth_laid && peer.fire_burn > proportion_t {} &&
          around.on_grill (peer.hearth))
        return true;
    return false;
  }

  std::optional<position_t> fire_place (const GameSession& session,
                                        const Surroundings& around) {
    // A directed light must never fall back to the ground on approach.
    if (around.hearth_aim && !around.on_grill (*around.hearth_aim))
      return std::nullopt;
    if (around.grill &&
        (*around.grill - session.walker ().position ()).magnitude () <
          2.4f * u::m) {
      if (grill_lit (session.logic ().m_camp, around))
        return std::nullopt;
      return around.grill;
    }
    if (around.hearth_aim)
      return std::nullopt;
    // An old fire ring takes the fire, or else level ground ahead.
    if (const std::optional<position_t> ring =
          hearth_at_hand (places_of (around), session.walker ().position ()))
      return *ring;
    return hearth_ahead (session, around);
  }

  bool beside_fire (const GameSession& session) {
    const Camp& camp = session.logic ().m_camp;
    return camp.fire && plan_distance2 (session.walker ().position (),
                                        camp.hearth) < 9.0f * u::m2;
  }

  void light_fire (GameSession& session, const position_t& hearth) {
    GameLogicState& logic = session.logic ();
    Camp& camp = logic.m_camp;
    camp.thaw_at_change = plan_distance2 (hearth, camp.hearth) < .09f * u::m2
                            ? hearth_thaw (camp, logic.m_total_time)
                            : meters_t {};
    camp.fire = true;
    camp.hearth = hearth;
    camp.fire_time = logic.m_total_time;
    camp.next_spark = camp.next_smoke = logic.m_total_time;
  }

  void douse_fire (GameSession& session) {
    GameLogicState& logic = session.logic ();
    logic.m_camp.thaw_at_change =
      hearth_thaw (logic.m_camp, logic.m_total_time);
    logic.m_camp.fire = false;
    logic.m_camp.fire_time = logic.m_total_time;
  }

  bool can_steam_stones (const GameSession& session) {
    const auto& logic = session.logic ();
    const auto& camp = logic.m_camp;
    const auto& seat = camp.place_rest;
    if (logic.m_doing != Doing::on_foot () || !camp.resting || !seat.fireside ||
        seat.kind != PlaceRest::Kind::bench ||
        logic.m_canteen.state != Canteen::State::raw ||
        place_rest_load (camp, logic.m_total_time) < 1.f * proportion[one] ||
        !camp.fire || camp.pan.on ||
        steam_age (camp, logic.m_total_time) < 9.f * u::s ||
        fire_burn (camp, logic.m_total_time) < .85f * proportion[one])
      return false;
    const auto ring = moved (seat.seat, along (seat.forward, 1.75f * u::m));
    return plan_distance (ring, camp.hearth) < .18f * u::m;
  }

  void steam_stones (GameSession& session) {
    if (!can_steam_stones (session))
      return;
    auto& logic = session.logic ();
    auto& camp = logic.m_camp;
    logic.m_canteen.state = Canteen::State::empty;
    logic.m_canteen.note = Canteen::Note::none;
    camp.steam_time = logic.m_total_time;
    camp.steam_contact =
      camp.steam_time + duration_t (pour_release + pour_flight);
    camp.hot_stones = moved (camp.hearth,
                             along (camp.place_rest.forward, -.42f * u::m) +
                               displacement (Vec3 (0, .11f, 0)));
  }

  void tend_by_hand (GameSession& session,
                     const Surroundings& around,
                     InputFrame& input,
                     seconds_t dt) {
    pass_time (session, around, dt);
    go_fishing (session, around, input, dt);
    steam_pan (session, around);
    tend_camp (session, around, input, dt);
    if (around.pier)
      repair::step (session, around, dt);
    riga::step (session, around, dt);
    yard::step (session, around, input, dt);
    tend_canteen (session);
  }

  void tend_animals (GameSession& session,
                     const Surroundings& around,
                     std::span<const MachineBody> traffic,
                     seconds_t interval) {
    GameLogicState& logic = session.logic ();
    if (!around.animal_ground || interval <= 0.0f * u::s)
      return;
    {
      const position_t subject = session.subject_position ();
      velocity_t moving = velocity (Vec3 ());
      if (logic.m_last_subject)
        moving = velocity (
          (position_value (subject) - position_value (*logic.m_last_subject)) *
          (1.0f / seconds_value (interval)));
      logic.m_last_subject = subject;
      if (length2 (velocity_value (moving)) > 60.0f * 60.0f)
        moving = velocity (Vec3 ());
      const Presence self { .position = subject,
                            .velocity = moving,
                            .machine = logic.m_doing != Doing::on_foot () };
      std::array<Presence, 1> solo { self };
      std::vector<Presence> group;
      std::span<const Presence> presences = solo;
      if (!around.companions.empty ()) {
        group.reserve (1 + around.companions.size ());
        group.push_back (self);
        for (const CompanionSnapshot& peer : around.companions) {
          if (peer.walker) {
            group.push_back ({ .position = peer.walker->position,
                               .velocity = peer.walker->velocity });
          } else if (const std::optional<Machine> driven =
                       driven_machine (peer.mode)) {
            visit (peer.fleet, *driven, [&] (Machine, const auto& pose) {
              velocity_t vel = velocity (Vec3 ());
              if constexpr (requires { pose.velocity; })
                vel = pose.velocity;
              group.push_back ({ .position = pose.position,
                                 .velocity = vel,
                                 .machine = true });
            });
          }
        }
        presences = group;
      }
      const AnimalGround& ground = *around.animal_ground;
      session.animals ().step (ground,
                               presences,
                               session.camera ().position (),
                               700.0f * u::m,
                               interval);
      session.hens ().step (ground,
                            presences,
                            session.camera ().position (),
                            160.0f * u::m,
                            static_cast<float> (std::fmod (
                              hours_since_midnight (logic.m_day_hours), 24.0)) *
                              si::hour,
                            interval);
      if (!logic.m_flocks.empty ()) {
        const auto now = bus_time (logic);
        const auto passing = [&] (position_t at) {
          if (group.empty ())
            group.push_back (self);
          group.push_back ({ .position = at, .machine = true });
        };
        // Reuse the buses and market trucks sampled for this step. The
        // companion fleet also contains parked vehicles, which stay quiet.
        for (const auto& body : traffic)
          if (body.velocity.magnitude () > .5f * u::m / u::s)
            passing (body.position);
        for (const auto* line : { around.rail, around.ferry })
          if (line)
            line->each_bus (now, [&] (std::size_t, const BusPose& bus) {
              passing (bus.position);
            });
        if (!group.empty ())
          presences = group;
        sky::step (
          logic.m_flocks, ground, presences, now, logic.m_day_hours, interval);
      }
    }
    lay_eggs (logic.m_nests, logic.m_day_hours, around.egg_seed);
  }
}
