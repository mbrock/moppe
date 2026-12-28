#include <moppe/game/crane_truck.hh>

#include <moppe/game/crane_truck_model.hh>
#include <moppe/game/game_session_internal.hh>
#include <moppe/gfx/signal.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace {
    namespace crane_rig {
      namespace model = crane_truck_model;

      // Setting up or packing up, from the deck to working height.
      constexpr seconds_t raising = 4.0f * u::s;
      // The hook drawn in and all the way out: the boom comes down as it
      // telescopes, so the hook moves mostly level.
      constexpr radians_t steep = 1.05f * u::rad;
      constexpr radians_t shallow = 0.55f * u::rad;
      constexpr meters_t longest = 6.6f * u::m;
      constexpr seconds_t full_reach = 9.0f * u::s;
      constexpr radians_per_second_t slewing = 0.34f * u::rad / u::s;
      constexpr damping_t slew_response = 2.5f / u::s;
      constexpr speed_t hoisting = 1.3f * u::m / u::s;
      // How far a machine's ring may be from the hook.
      constexpr meters_t grab = 2.6f * u::m;
      // Takes the swing out of a hanging load, as it moves against the
      // boom's head.
      constexpr damping_t steadying = 1.5f / u::s;
    }

    bool at_the_levers (const GameSession& session) {
      return session.logic ().m_doing == Doing::driving (Machine::crane_truck);
    }

    position_t tip_of (const GameSession& session) {
      const auto& crane = session.logic ().m_equip.crane_truck;
      return session.machine_body (Machine::crane_truck)
        .point (crane_pose (crane).tip);
    }
  }

  CranePose crane_pose (const CraneTruckEquip& crane) {
    using namespace crane_rig;
    const blend_weight_t out =
      crane.reach.numerical_value_in (one) * blend_weight[one];
    // The outriggers bear before the boom leaves its rest.
    const proportion_t up =
      band (0.35f * proportion[one], 1.0f * proportion[one], crane.raised);
    CranePose pose;
    pose.luff = radians_t (lerp (steep, shallow, out) * up);
    pose.extension = meters_t (longest * crane.reach * up);
    pose.turntable = Mat4::translation (model::crane_base) *
                     Mat4::rotation (crane.slew, Vec3 (0, 1, 0));
    pose.boom = pose.turntable *
                Mat4::translation (model::crane_hinge - model::crane_base) *
                Mat4::rotation (-pose.luff, Vec3 (1, 0, 0));
    pose.tip = displacement (
      pose.boom.transform_point (model::crane_tip - model::crane_hinge +
                                 Vec3 (0, 0, meters_value (pose.extension))));
    return pose;
  }

  position_t crane_hook (const GameSession& session) {
    const auto& crane = session.logic ().m_equip.crane_truck;
    return tip_of (session) -
           quantity_cast<isq::position_vector> (
             displacement (meters_t {}, crane.line, meters_t {}));
  }

  bool can_set_up_crane (const GameSession& session) {
    const mov::Car& truck = session.crane_truck ();
    return at_the_levers (session) && truck.grounded () &&
           truck.velocity ().magnitude () < 0.8f * u::m / u::s &&
           direction_value (truck.up ())[1] > 0.94f;
  }

  bool operating_crane (const GameSession& session) {
    const auto& crane = session.logic ().m_equip.crane_truck;
    return at_the_levers (session) && crane.rigged &&
           crane.raised >= 1.0f * proportion[one];
  }

  std::optional<Machine> crane_load_within_reach (const GameSession& session) {
    if (!operating_crane (session) || session.logic ().m_equip.crane_truck.load)
      return std::nullopt;
    const position_t hook = crane_hook (session);
    std::optional<Machine> nearest;
    meters_t best = crane_rig::grab;
    for (int i = 0; i < machine_count; ++i) {
      const auto machine = static_cast<Machine> (i);
      if (machine == Machine::crane_truck || !session.can_be_slung (machine))
        continue;
      const position_t ring =
        session.machine_body (machine).point (machine_kind (machine).ring);
      const meters_t off =
        quantity_cast<isq::displacement> (ring - hook).magnitude ();
      if (off < best) {
        best = off;
        nearest = machine;
      }
    }
    return nearest;
  }

  bool crane_can_lift (const GameSession& session, Machine machine) {
    return session.machine_body (machine).mass <= crane_capacity;
  }

  // The rope is as long as it is when the hook takes hold.
  void hook_crane_load (GameSession& session, Machine machine) {
    auto& crane = session.logic ().m_equip.crane_truck;
    const position_t ring =
      session.machine_body (machine).point (machine_kind (machine).ring);
    crane.load = machine;
    crane.line =
      quantity_cast<isq::displacement> (tip_of (session) - ring).magnitude ();
    crane.stretch = {};
  }

  void fold_crane (GameSession& session) {
    auto& crane = session.logic ().m_equip.crane_truck;
    crane = { .lights_on = crane.lights_on };
  }

  namespace session_detail {
    void tend_crane (GameSession& session,
                     const map::SurfaceGeometry& surface,
                     seconds_t dt) {
      using namespace crane_rig;
      auto& crane = session.logic ().m_equip.crane_truck;
      if (!at_the_levers (session))
        crane.load.reset ();
      if (!crane.working () || !std::isfinite (seconds_value (dt)) ||
          dt <= seconds_t {})
        return;

      const position_t tip_was = tip_of (session);
      const proportion_t step = proportion_t (dt / raising);
      const proportion_t reach_step = proportion_t (dt / full_reach);
      const meters_t hoist_step = hoisting * dt;
      if (crane.rigged) {
        crane.raised = std::min (crane.raised + step, 1.0f * proportion[one]);
        const Controls hands =
          operating_crane (session) ? session.logic ().m_controls : Controls {};
        // Positive slew is to the left.
        const radians_per_second_t wanted =
          -hands.turn.numerical_value_in (one) * slewing;
        crane.slew_rate +=
          (wanted - crane.slew_rate) *
          smoothing_alpha (slew_response, dt).numerical_value_in (one);
        crane.slew = std::remainder (
                       radians_value (crane.slew + crane.slew_rate * dt), PI2) *
                     u::rad;
        crane.reach = std::clamp (
          crane.reach + reach_step * hands.go.numerical_value_in (one),
          0.0f * proportion[one],
          1.0f * proportion[one]);
        // A load set down leaves the rope slack: pay out no more of it.
        if (hands.lift > control_signal_t {} || !crane.load ||
            crane.stretch > -0.4f * u::m)
          crane.line -= hoist_step * hands.lift.numerical_value_in (one);
      } else if (crane.load) {
        // Keep the boom still until the wheels take the weight.
        crane.slew_rate = {};
        crane.line = std::min (crane.line + hoist_step, CraneTruckEquip::rope);
      } else {
        // Packing up: rope and boom in and round to the front, then down.
        crane.slew_rate = {};
        const auto turn = slewing * dt;
        crane.slew -= std::clamp (crane.slew, -turn, turn);
        crane.reach =
          std::max (crane.reach - 2.0f * reach_step, 0.0f * proportion[one]);
        crane.line = std::max (crane.line - 2.0f * hoist_step,
                               CraneTruckEquip::stowed_line);
        if (crane.slew == radians_t {} && crane.reach == proportion_t {} &&
            crane.line == CraneTruckEquip::stowed_line)
          crane.raised = std::max (crane.raised - step, 0.0f * proportion[one]);
        if (!crane.working ()) {
          fold_crane (session);
          return;
        }
      }
      crane.line = std::clamp (
        crane.line, CraneTruckEquip::stowed_line, CraneTruckEquip::rope);

      const position_t tip = tip_of (session);
      if (!crane.load) {
        // The empty hook comes to rest just over the ground.
        const meters_t room = y_of (tip) - ground_at (surface, tip);
        crane.line = std::clamp (
          room - 0.2f * u::m, CraneTruckEquip::stowed_line, crane.line);
        return;
      }

      // The outriggers bear the pull, so the truck stands through it.
      const MachineBody load = session.machine_body (*crane.load);
      const position_t ring = load.point (machine_kind (*crane.load).ring);
      const force_t pull = line_pull (tip, ring, crane.line, crane.stretch, dt);
      // A slack line means the load has settled. Over a drop, pay out
      // the entire rope before releasing instead of locking the truck.
      if (!crane.rigged && (crane.stretch < -.2f * u::m ||
                            crane.line >= CraneTruckEquip::rope)) {
        crane.load.reset ();
        crane.stretch = {};
        return;
      }
      if (length2 (force_value (pull)) <= 0.0f)
        return;
      const velocity_t drift =
        load.velocity - quantity_cast<isq::velocity> ((tip - tip_was) / dt);
      const velocity_t swing =
        velocity (x_of (drift), speed_t {}, z_of (drift));
      const force_t steady =
        quantity_cast<isq::force> (swing * -(load.mass * steadying));
      session.push_machine (
        *crane.load, ring, quantity_cast<isq::impulse> ((pull + steady) * dt));
    }
  }
}
