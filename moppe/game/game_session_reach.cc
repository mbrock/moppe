// Machine body queries, reach and action predicates, hauling and sling
// forces, and mode/mount/equipment transitions for GameSession.

#include <moppe/game/game_session_internal.hh>
#include <moppe/game/step_out.hh>
#include <moppe/game/trail_drive.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/character.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <vector>

namespace moppe::game {
  namespace {
    // Unload beside the trailer, clear of both its wheels and its cargo.
    const displacement_t jeep_unload = displacement (Vec3 (2.4f, 0, -4.6f));

    direction_t flat_heading (const direction_t& forward) {
      const displacement_t flat =
        displacement (Vec3 (static_cast<float> (direction_value (forward)[0]),
                            0.0f,
                            static_cast<float> (direction_value (forward)[2])));
      return flat.magnitude () > 1e-3f * u::m
               ? direction_of (flat)
               : unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    }

    // Lets the rope go; a machine let go of on purpose is taken to be
    // out of its trouble, so that the key gets into it again.
    void let_go (GameSession& session, bool freed) {
      GameLogicState& logic = session.logic ();
      Haul& haul = logic.m_haul;
      if (freed)
        session_detail::trouble_of (logic, haul.machine) = {
          .anchor = session.machine_body (haul.machine).position
        };
      haul.active = false;
    }
  }

  namespace session_detail {
    void finish_parachute (GameSession& session) {
      GameLogicState& logic = session.logic ();
      const mov::Parachute& chute = session.parachute ();
      session.walker ().spawn (
        chute.position (), chute.heading (), chute.velocity ());
      session.set_mode (Doing::on_foot ());
      Controls k = logic.m_controls;
      k.boost = 0.0f * proportion[one];
      steer (session, k);
    }

    // Pulls the machine on the rope after the walker, and holds the
    // walker to the rope's length.
    void tend_haul (GameSession& session, seconds_t step) {
      GameLogicState& logic = session.logic ();
      const Haul& haul = logic.m_haul;
      if (!haul.active)
        return;
      if (logic.m_doing != Doing::on_foot ()) {
        let_go (session, false);
        return;
      }
      const MachineBody body = session.machine_body (haul.machine);
      const auto size =
        logic.m_customization.avatar.vehicle_scale (haul.machine)
          .numerical_value_in (one);
      const position_t tie = body.point (haul.tie);
      Walker& walker = session.walker ();
      displacement_t out = displacement (position_value (walker.position ()) -
                                         position_value (tie));
      Vec3& level = out.numerical_value_ref_in (si::metre);
      const meters_t drop = std::abs (level[1]) * u::m;
      level[1] = 0.0f;
      // Pulled out of the hand: the machine fell away, or the walker did.
      if (length (level) > meters_value (haul.rope + 4.0f * u::m * size) ||
          drop > 4.0f * u::m * size) {
        let_go (session, false);
        return;
      }
      const HaulForce force =
        haul_force (haul, body, walker.position (), walker.velocity ());
      session.push_machine (
        haul.machine, tie, quantity_cast<isq::impulse> (force.pull * step));
      session.push_machine (
        haul.machine,
        body.point (machine_kind (haul.machine).centre * size),
        quantity_cast<isq::impulse> (force.lift * step));
      walker.tether (
        tie,
        std::max (0.6f * u::m * size, haul.rope - rope_give * size),
        haul.rope + rope_give * size);
    }

    // The line's pull between the helicopter and what hangs on it, each
    // taking its share.
    void tend_sling (GameSession& session, seconds_t dt) {
      GameLogicState& logic = session.logic ();
      Sling& sling = logic.m_sling;
      mov::Helicopter& heli = session.helicopter ();
      if (sling.hooked && logic.m_doing != Doing::driving (Machine::helicopter))
        sling.hooked = false;
      if (!sling.hooked) {
        if (logic.m_heli_bucket)
          heli.set_load (logic.m_heli_bucket_pull, logic.m_heli_bucket_hang);
        else
          heli.set_load (force (Vec3 ()), meters_t {});
        sling.stretch = {};
        return;
      }
      const position_t hook = heli.point (sling_hook ());
      const position_t ring = session.machine_body (sling.load)
                                .point (machine_kind (sling.load).ring);
      const force_t pull = sling_pull (sling, hook, ring, dt);
      if (length2 (force_value (pull)) > 0.0f) {
        session.push_machine (
          sling.load, ring, quantity_cast<isq::impulse> (pull * dt));
        heli.push (hook, quantity_cast<isq::impulse> (-pull * dt));
      }
      heli.set_load (-pull, sling_hang);
    }
  }

  // What the hands do with the machines; game/affordances.hh says when.
  void deploy_glider (GameSession& session,
                      const map::SurfaceGeometry& terrain) {
    if (!session.can_deploy_glider (terrain))
      return;
    const position_t position = session.bike ().position ();
    const direction_t heading = session.bike ().orientation ();
    const velocity_t inherited = session.bike ().velocity ();
    session.bike ().set_thrust (0.0f * control_signal[one]);
    session.bike ().set_yaw (0 * u::deg);
    session.bike ().set_boost (0.0f * proportion[one],
                               0.0f * control_signal[one]);
    session.glider ().launch (
      moppe::position (position_value (position) +
                       Vec3 (0, meters_value (mov::Glider::bike_hang), 0)),
      inherited,
      heading,
      true);
    GameLogicState& logic = session.logic ();
    session.set_mode (Doing::gliding ());
    session_detail::steer (session, logic.m_controls);
  }

  void drop_bike (GameSession& session) {
    session.glider ().drop_bike ();
  }

  void mount_pogo (GameSession& session) {
    if (!session.can_mount_pogo ())
      return;
    const Walker& walker = session.walker ();
    session.pogo ().spawn (
      walker.position (), walker.heading (), walker.velocity ());
    session.set_mode (Doing::pogoing ());
    session_detail::steer (session, session.logic ().m_controls);
  }

  void dismount_pogo (GameSession& session) {
    if (session.logic ().m_doing != Doing::pogoing ())
      return;
    const mov::Pogo& pogo = session.pogo ();
    session.walker ().spawn (
      pogo.position (), pogo.heading (), pogo.velocity ());
    session.set_mode (Doing::on_foot ());
    Controls k = session.logic ().m_controls;
    k.boost = 0.0f * proportion[one];
    session_detail::steer (session, k);
  }

  void deploy_parachute (GameSession& session,
                         const map::SurfaceGeometry& terrain) {
    if (!session.can_deploy_parachute (terrain))
      return;
    const Doing doing = session.logic ().m_doing;
    position_t feet {};
    velocity_t vel {};
    direction_t heading = unit_direction (Vec3 (0, 0, 1));
    if (doing == Doing::pogoing ()) {
      feet = session.pogo ().position ();
      vel = session.pogo ().velocity ();
      heading = session.pogo ().heading ();
    } else {
      feet = session.walker ().position ();
      vel = session.walker ().velocity ();
      heading = session.walker ().heading ();
    }
    session.parachute ().deploy (feet, vel, heading);
    session.set_mode (Doing::parachuting ());
    Controls k = session.logic ().m_controls;
    k.boost = 0.0f * proportion[one];
    session_detail::steer (session, k);
  }

  void cut_parachute (GameSession& session) {
    if (session.logic ().m_doing != Doing::parachuting ())
      return;
    session_detail::finish_parachute (session);
  }

  // An explicit choice targets this machine even if another is nearer.
  // Only the mount key needs the automatic stuck diagnosis.
  bool take_rope (GameSession& session, Machine machine) {
    const auto& logic = session.logic ();
    if (!session.unlocked (machine) ||
        logic.m_equip.water_cargo.carries (machine) ||
        logic.m_doing != Doing::on_foot () || logic.m_haul.active ||
        logic.m_fire_hose || logic.m_on_moon ||
        (logic.m_jeep_in_pickup && machine == Machine::jeep) ||
        logic.slung (machine))
      return false;
    const MachineBody body = session.machine_body (machine);
    const position_t feet = session.walker ().position ();
    const auto& kind = machine_kind (machine);
    const auto size =
      logic.m_customization.avatar.vehicle_scale (machine).numerical_value_in (
        one);
    if ((feet - body.point (kind.reach_from * size)).magnitude () >=
        kind.reach * size)
      return false;
    const bool front =
      dot (position_value (feet) - position_value (body.position),
           direction_value (body.forward)) >= 0.0f;
    Haul& haul = session.logic ().m_haul;
    haul = { .active = true,
             .machine = machine,
             .tie = (front ? kind.front_tie : kind.back_tie) * size };
    displacement_t out = displacement (position_value (feet) -
                                       position_value (body.point (haul.tie)));
    Vec3& level = out.numerical_value_ref_in (si::metre);
    level[1] = 0.0f;
    haul.rope = std::clamp (length (level), size, 1.8f * size) * u::m;
    return true;
  }

  void let_go_rope (GameSession& session) {
    let_go (session, true);
  }

  void take_fire_hose (GameSession& session) {
    if (!session.can_take_fire_hose ())
      return;
    GameLogicState& logic = session.logic ();
    logic.m_fire_hose = true;
    logic.m_fire_hose_spraying = false;
    logic.m_fire_hose_aim = session.subject_heading ();
  }

  void drop_fire_hose (GameSession& session) {
    GameLogicState& logic = session.logic ();
    logic.m_fire_hose = false;
    logic.m_fire_hose_spraying = false;
  }

  void load_jeep_in_pickup (GameSession& session) {
    if (!session.can_load_jeep_in_pickup ())
      return;
    GameLogicState& logic = session.logic ();
    if (logic.m_haul.active && logic.m_haul.machine == Machine::jeep)
      let_go_rope (session);
    const bool was_driving_jeep =
      logic.m_doing == Doing::driving (Machine::jeep);
    drive (session.fleet (), Machine::jeep, Controls {}, false);
    session.jeep ().set_parked (true);
    logic.m_jeep_in_pickup = true;
    // The bed pose follows the pickup. Leave the full-size rig out of
    // the solver until unloading places it behind the pickup.
    session.jeep ().set_enabled (false);
    if (was_driving_jeep)
      get_in (session, Machine::pickup);
  }

  void unload_jeep_from_pickup (GameSession& session,
                                const map::SurfaceGeometry& surface) {
    GameLogicState& logic = session.logic ();
    if (!logic.m_jeep_in_pickup)
      return;
    logic.m_jeep_in_pickup = false;
    session.jeep ().set_enabled (true);
    const mov::Car& pickup = session.pickup ();
    const position_t behind = pickup.point (jeep_unload);
    const meters_t ground = session_detail::ground_at (surface, behind);
    const position_t at = at_height (plan (behind), ground + 0.05f * u::m);
    const direction_t heading = flat_heading (pickup.forward ());
    session.jeep ().place (at, heading);
    session.jeep ().set_parked (true);
  }

  void get_in (GameSession& session, Machine machine) {
    if (!session.unlocked (machine) ||
        session.logic ().m_equip.water_cargo.carries (machine))
      return;
    session.set_mode (Doing::driving (machine));
    session_detail::steer (session, session.logic ().m_controls);
  }

  void take_over (GameSession& session, Machine machine) {
    if (!session.unlocked (machine) ||
        session.logic ().m_equip.water_cargo.carries (machine))
      return;
    GameLogicState& logic = session.logic ();
    if (logic.m_haul.active)
      let_go_rope (session);
    let_load_go (session);
    if (machine == Machine::jeep && logic.m_jeep_in_pickup) {
      logic.m_jeep_in_pickup = false;
      session.jeep ().set_enabled (true);
      const mov::Car& pickup = session.pickup ();
      const position_t behind = pickup.point (jeep_unload);
      const direction_t heading = flat_heading (pickup.forward ());
      session.jeep ().place (behind, heading);
    }
    if (const std::optional<Machine> from = driven_machine (logic.m_doing))
      drive (session.fleet (), *from, Controls {}, false);
    get_in (session, machine);
  }

  namespace {
    // Test the whole interval it takes to stand, including a fast bus
    // that starts and ends clear. A trailer has its own frame.
    bool exit_occupied (position_t feet,
                        plan_extent_t period,
                        std::span<const MachineBody> traffic) {
      for (const auto& other : traffic) {
        const auto sweep = plan (
          quantity_cast<isq::displacement> (other.velocity * (.9f * u::s)));
        const auto square = dot (sweep, sweep);
        const auto touches = [&] (const MachineBody& body, const Bumper& b) {
          const auto centre = body.point (b.centre);
          const auto height = y_of (centre) - y_of (feet);
          if (height < -b.radius || height > mov::Character::height + b.radius)
            return false;
          auto delta =
            terrain::torus_offset (plan (feet), plan (centre), period);
          if (square > .0001f * u::m2) {
            const auto time = -dot (delta, sweep) / square;
            delta +=
              sweep * std::clamp (time.numerical_value_in (one), 0.f, 1.f);
          }
          return length (delta) <
                 b.radius + mov::Character::radius + .17f * u::m;
        };
        const auto& kind = machine_kind (other.machine);
        for (const auto& b :
             other.bumpers.empty () ? kind.bumpers : other.bumpers)
          if (touches (other, b))
            return true;
        if (other.towing) {
          MachineBody trailer;
          trailer.position = other.towed_position;
          trailer.up = other.towed_up;
          trailer.forward = other.towed_forward;
          for (const auto& b : kind.towed_bumpers)
            if (touches (trailer, b))
              return true;
        }
      }
      return false;
    }
  }

  std::optional<position_t>
  step_out_landing (const GameSession& session,
                    Machine machine,
                    const WorldGround& ground,
                    std::span<const MachineBody> traffic) {
    const auto& kind = machine_kind (machine);
    if (session.logic ().m_doing != Doing::driving (machine) ||
        kind.medium != Medium::land || !kind.step_out ||
        ride_tap (true, false, {}, session.subject_speed_kmh ()) !=
          RideTap::get_off)
      return {};
    const auto body = session.machine_body (machine);
    const auto here = plan (body.position);
    const auto& roads = ground.generated.road_surface ();
    // Check both doors and the path between them at the vehicle's
    // level. A height field alone would put the driver on the roof.
    const auto landing_at = [&] (plan_position_t at) {
      if (const auto bore =
            roads.inside_tunnel (at_height (at, y_of (body.position))))
        return at_height (at, meters_t (bore->floor.delta_from_zero ()));
      return ground.on_ground (at);
    };
    const auto floor = landing_at (here);
    using mov::Character;
    const auto& avatar = session.logic ().m_customization.avatar;
    const auto size = avatar.scale ().numerical_value_in (one);
    const auto ride = avatar.vehicle_scale (machine).numerical_value_in (one);
    if (abs (y_of (body.position) - y_of (floor)) > Character::height * ride)
      return {};
    RideBarriers walls;
    walls.gather (roads, ground.period (), here);
    // Include the actual hull and wheels at the destination so the first
    // walking tick cannot push the hiker back into passing traffic.
    const mov::MoverScene scene (&ground.trunks, session.physics ().id ());
    const auto radius = (Character::radius + .06f * u::m) * size;
    const auto low = displacement (meters_t {}, radius, meters_t {});
    const auto high = displacement (
      meters_t {}, Character::height * size - radius, meters_t {});
    std::vector<mov::MoverPlane> planes;
    const auto clear = [&] (position_t feet) {
      const auto to = plan (feet);
      if (!walls.clear (here, to, radius) ||
          exit_occupied (feet, ground.period (), traffic))
        return false;
      auto last = floor;
      const auto stride = Character::step_height * size;
      const auto count = (length (to - here) / stride).numerical_value_in (one);
      const auto steps = std::max (1, int (std::ceil (count)));
      for (int i = 1; i <= steps; ++i) {
        const auto p = here + (to - here) * (float (i) / steps);
        const auto next = landing_at (p);
        if (abs (y_of (next) - y_of (last)) > stride ||
            (!roads.inside_tunnel (next) &&
             ground.still_water (p) >
               terrain::surface_elevation_point (y_of (next) + .1f * u::m) &&
             !mov::on_frozen_ice (ground.surface (), next)) ||
            ground.trunks.cast_mover (last, low, high, radius, next - last) <
              1.f * proportion[one])
          return false;
        last = next;
      }
      const auto normal = mov::ground_normal (
        ground.surface (), meters_value (x_of (to)), meters_value (z_of (to)));
      if (const auto bore = roads.inside_tunnel (feet)) {
        if (abs (bore->across) + radius > bore->half_width)
          return false;
      } else if (Character::too_steep (unit_direction (normal)))
        return false;
      planes.clear ();
      scene.collide_mover (feet, low, high, radius, planes);
      return std::ranges::none_of (
        planes, [] (const auto& p) { return p.depth > meters_t {}; });
    };

    // Local +X is left. Keep the driver's usual side away from roads.
    // When pulled over, prefer the verge on our side of the centre line.
    const auto offset = *kind.step_out * ride;
    std::optional<position_t> best;
    meters_t room {};
    for (const auto side : { x_of (offset), -x_of (offset) }) {
      const auto door = displacement (side, y_of (offset), z_of (offset));
      const auto feet = landing_at (plan (body.point (door)));
      const auto road = roads.nearest (plan (feet));
      const auto gap = road.found && road.kind == terrain::Road::Kind::Road
                         ? abs (road.across) - road.half_width
                         : 10.f * u::m;
      if ((!best || gap > room + .1f * u::m) && clear (feet)) {
        room = gap;
        best = feet;
      }
    }
    return best;
  }

  // Out of `machine` and onto the feet, where its kind says
  // (MachineKind::step_out), letting go of everything. Bailing out mid-air
  // from a helicopter or airborne machine gives a clean hop clear of it.
  static void leave_machine (GameSession& session,
                             Machine machine,
                             std::optional<position_t> landing) {
    GameLogicState& logic = session.logic ();
    const MachineKind& kind = machine_kind (machine);
    const bool air_bail =
      kind.medium == Medium::air && !session.can_step_out_of_aircraft ();
    drive (session.fleet (), machine, Controls {}, false);
    visit (session.fleet (), machine, [&] (Machine, const Drivable auto& b) {
      if (landing) {
        session.walker ().spawn (*landing, b.forward ());
        return;
      }
      const auto size = logic.m_customization.avatar.vehicle_scale (machine);
      const position_t at =
        kind.step_out ? session.machine_body (machine).point (
                          *kind.step_out * size.numerical_value_in (one))
                      : session.boat_landing ();
      // Off the water's machines one steps with half their way on.
      const proportion_t keep =
        (kind.medium == Medium::water ? 0.5f : 1.0f) * proportion[one];
      velocity_t vel = moppe::velocity (velocity_value (b.velocity ()) *
                                        keep.numerical_value_in (one));
      if (air_bail) {
        const direction_t out = unit_direction (normalized (
          cross (direction_value (b.forward ()), direction_value (b.up ()))));
        vel += moppe::velocity (direction_value (out) * 2.5f +
                                Vec3 (0.0f, 1.8f, 0.0f));
      } else if constexpr (requires { b.grounded (); }) {
        if (!b.grounded () && kind.medium == Medium::land)
          vel += moppe::velocity (Vec3 (0.0f, 2.2f, 0.0f));
      }
      session.walker ().spawn (at, b.forward (), vel);
    });
    if (machine == Machine::bike)
      session.walker ().inherit_brace (session.bike ().rider_tension ());
    session.set_mode (Doing::on_foot ());
    session_detail::steer (session, landing ? Controls {} : logic.m_controls);
  }

  void step_out (GameSession& session, Machine machine) {
    leave_machine (session, machine, {});
  }

  bool step_out_safely (GameSession& session,
                        Machine machine,
                        const WorldGround& ground,
                        std::span<const MachineBody> traffic) {
    const auto landing = step_out_landing (session, machine, ground, traffic);
    if (!landing)
      return false;
    leave_machine (session, machine, landing);
    return true;
  }

  // The line goes on as long as it is: no slack, and none too little.
  void hook_load (GameSession& session, Machine under) {
    stow_heli_bucket (session);
    const position_t hook = session.helicopter ().point (sling_hook ());
    const position_t ring =
      session.machine_body (under).point (machine_kind (under).ring);
    const meters_t span =
      length (position_value (hook) - position_value (ring)) * u::m;
    session.logic ().m_sling = { .hooked = true,
                                 .load = under,
                                 .stretch =
                                   std::min (span - sling_line, meters_t {}),
                                 .payout =
                                   std::max (span - sling_line, meters_t {}) };
  }

  void let_load_go (GameSession& session) {
    session.logic ().m_sling.hooked = false;
    session.logic ().m_equip.crane_truck.load.reset ();
  }

  void deploy_heli_bucket (GameSession& session) {
    GameLogicState& logic = session.logic ();
    if (logic.m_sling.hooked)
      return;
    logic.m_heli_bucket = true;
    logic.m_heli_bucket_dumping = false;
    const position_t hook = session.helicopter ().point (sling_hook ());
    logic.m_heli_bucket_pos = hook + quantity_cast<isq::position_vector> (
                                       displacement (Vec3 (0.0f, -6.5f, 0.0f)));
  }

  void stow_heli_bucket (GameSession& session) {
    GameLogicState& logic = session.logic ();
    logic.m_heli_bucket = false;
    logic.m_heli_bucket_dumping = false;
    logic.m_heli_bucket_scooping = false;
    logic.m_heli_bucket_fill = 0.0f * proportion[one];
    logic.m_heli_bucket_pull = force (Vec3 ());
    logic.m_heli_bucket_hang = 0.0f * u::m;
  }

  void toggle_heli_bucket_dump (GameSession& session) {
    GameLogicState& logic = session.logic ();
    if (!logic.m_heli_bucket)
      return;
    if (logic.m_heli_bucket_dumping) {
      logic.m_heli_bucket_dumping = false;
    } else if (logic.m_heli_bucket_fill > 0.03f * proportion[one]) {
      logic.m_heli_bucket_dumping = true;
    }
  }

  MachineBody GameSession::machine_body (Machine machine) const {
    return visit (m_fleet, machine, [] (Machine m, const Drivable auto& b) {
      MachineBody body;
      body.machine = m;
      body.position = b.position ();
      body.forward = b.forward ();
      body.up = b.up ();
      body.velocity = b.velocity ();
      body.mass = b.mass ();
      if constexpr (requires { b.trailer_position (); }) {
        body.towing = true;
        body.towed_position = b.trailer_position ();
        body.towed_forward = b.trailer_forward ();
        body.towed_up = b.trailer_up ();
      }
      return body;
    });
  }

  void GameSession::push_machine (Machine machine,
                                  const position_t& at,
                                  const impulse_t& impulse) {
    visit (m_fleet, machine, [&] (Machine, Drivable auto& b) {
      b.push (at, impulse);
    });
  }

  std::optional<Machine> GameSession::haul_within_reach () const {
    if (m_logic.m_doing != Doing::on_foot () || m_logic.m_haul.active)
      return std::nullopt;
    const std::optional<Machine> machine = mount_within_reach ();
    if (!machine)
      return std::nullopt;
    // The boat run up on the land is dragged back to the water by its
    // bow handle; it goes nowhere under its own power there.
    if (*machine == Machine::boat && m_fleet.boat.grounded () &&
        !m_fleet.boat.afloat ())
      return machine;
    // And the jet ski, whose pump has nothing to work on there, by the
    // eye in its stem.
    if (*machine == Machine::jet_ski && m_fleet.jet_ski.grounded () &&
        !m_fleet.jet_ski.afloat ())
      return machine;
    if (!m_logic.m_trouble[static_cast<std::size_t> (*machine)].stuck)
      return std::nullopt;
    return machine;
  }

  std::optional<Machine> GameSession::hauling () const {
    if (m_logic.m_doing != Doing::on_foot () || !m_logic.m_haul.active)
      return std::nullopt;
    return m_logic.m_haul.machine;
  }

  position_t GameSession::rope_end () const {
    const Haul& haul = m_logic.m_haul;
    return machine_body (haul.machine).point (haul.tie);
  }

  bool GameSession::stuck () const {
    const std::optional<Machine> driven = driven_machine (m_logic.m_doing);
    return driven &&
           m_logic.m_trouble[static_cast<std::size_t> (*driven)].stuck;
  }

  bool GameSession::can_load_jeep_in_pickup () const {
    if (m_logic.m_equip.water_cargo.boat || m_logic.m_jeep_in_pickup ||
        m_logic.m_fire_hose)
      return false;
    if (m_logic.slung (Machine::jeep) || m_logic.slung (Machine::pickup))
      return false;
    const position_t bed =
      m_fleet.pickup.point (displacement (Vec3 (0.0f, 0.36f, -1.52f)));
    const meters_t apart =
      quantity_cast<isq::displacement> (m_fleet.jeep.position () - bed)
        .magnitude ();
    if (apart > 7.5f * u::m)
      return false;

    const Doing doing = m_logic.m_doing;
    if (doing == Doing::driving (Machine::jeep) ||
        doing == Doing::driving (Machine::pickup))
      return true;
    if (doing == Doing::on_foot ()) {
      const position_t feet = m_walker.position ();
      const meters_t to_bed =
        quantity_cast<isq::displacement> (feet - bed).magnitude ();
      const meters_t to_jeep =
        quantity_cast<isq::displacement> (feet - m_fleet.jeep.position ())
          .magnitude ();
      return to_bed <= 4.5f * u::m || to_jeep <= 4.5f * u::m;
    }
    return false;
  }

  bool GameSession::can_unload_jeep_from_pickup () const {
    if (!m_logic.m_jeep_in_pickup)
      return false;
    const Doing doing = m_logic.m_doing;
    if (doing == Doing::driving (Machine::pickup)) {
      const speed_t spd =
        length (velocity_value (m_fleet.pickup.velocity ())) * (u::m / u::s);
      return spd < 6.0f * (u::m / u::s);
    }
    if (doing == Doing::on_foot ()) {
      const position_t bed =
        m_fleet.pickup.point (displacement (Vec3 (0.0f, 0.36f, -1.52f)));
      const meters_t to_bed =
        quantity_cast<isq::displacement> (m_walker.position () - bed)
          .magnitude ();
      return to_bed <= 4.5f * u::m;
    }
    return false;
  }

  std::optional<Machine> GameSession::mount_within_reach () const {
    if (m_logic.m_doing != Doing::on_foot ())
      return std::nullopt;
    const position_t feet = m_walker.position ();
    std::optional<Machine> nearest;
    square_meters_t best = 1e30f * u::m2;
    for_each_machine (m_fleet, [&] (Machine m, const Drivable auto&) {
      if (retired_vehicle (m) || m_logic.m_equip.water_cargo.carries (m))
        return;
      if (m_logic.m_on_moon && m != Machine::nasa_shuttle)
        return;
      if (m_logic.m_jeep_in_pickup && m == Machine::jeep)
        return;
      const MachineKind& kind = machine_kind (m);
      const meters_t reach =
        m_logic.m_on_moon ? std::max (kind.reach, 11.5f * u::m) : kind.reach;
      const auto size = m_logic.m_customization.avatar.vehicle_scale (m);
      const auto door = machine_body (m).point (kind.reach_from *
                                                size.numerical_value_in (one));
      const square_meters_t d =
        length2 (position_value (feet) - position_value (door)) * u::m2;
      const auto range = reach * size.numerical_value_in (one);
      if (d < range * range && d < best) {
        best = d;
        nearest = m;
      }
    });
    return nearest;
  }

  bool GameSession::can_be_slung (Machine machine) const {
    return unlocked (machine) && !retired_vehicle (machine) &&
           !m_logic.m_equip.water_cargo.carries (machine) &&
           !(m_logic.m_jeep_in_pickup && machine == Machine::jeep);
  }

  std::optional<Machine> GameSession::hook_within_reach () const {
    if (m_logic.m_doing != Doing::driving (Machine::helicopter) ||
        m_logic.m_sling.hooked || m_fleet.helicopter.altitude () < 2.0f * u::m)
      return std::nullopt;
    const position_t hook = m_fleet.helicopter.point (sling_hook ());
    std::optional<Machine> nearest;
    meters_t best = 1e30f * u::m;
    for (int i = 0; i < machine_count; ++i) {
      const Machine machine = static_cast<Machine> (i);
      if (machine == Machine::helicopter || !can_be_slung (machine))
        continue;
      const position_t ring =
        machine_body (machine).point (machine_kind (machine).ring);
      const displacement_t off =
        displacement (position_value (hook) - position_value (ring));
      const Vec3& v = displacement_value (off);
      const meters_t aside = std::hypot (v[0], v[2]) * u::m;
      if (v[1] < 1.0f || aside > sling_reach ||
          length (v) > meters_value (sling_line + sling_slack))
        continue;
      if (aside < best) {
        best = aside;
        nearest = machine;
      }
    }
    return nearest;
  }

  bool GameSession::can_step_out_of_aircraft () const {
    const std::optional<Machine> driven = driven_machine (m_logic.m_doing);
    if (!driven || machine_kind (*driven).medium != Medium::air)
      return false;
    bool low_and_slow = false;
    visit (m_fleet, *driven, [&] (Machine, const auto& craft) {
      if constexpr (requires { craft.altitude (); }) {
        low_and_slow =
          craft.altitude () < 1.2f * u::m &&
          length (velocity_value (craft.velocity ())) * (u::m / u::s) <
            4.0f * (u::m / u::s);
      }
    });
    return low_and_slow;
  }

  bool GameSession::can_step_out_of_helicopter () const {
    return m_logic.m_doing == Doing::driving (Machine::helicopter) &&
           can_step_out_of_aircraft ();
  }

  bool
  GameSession::can_deploy_glider (const map::SurfaceGeometry& terrain) const {
    if (m_logic.m_doing != Doing::driving (Machine::bike) ||
        !m_fleet.bike.airborne ())
      return false;
    const position_t position = m_fleet.bike.position ();
    const meters_t ground = session_detail::ground_at (terrain, position);
    return position_value (position)[1] * u::m - ground > 3.0f * u::m;
  }

  bool GameSession::can_drop_bike () const {
    return m_logic.m_doing == Doing::gliding () && m_glider.bike_attached ();
  }

  bool GameSession::can_deploy_parachute (
    const map::SurfaceGeometry& terrain) const {
    if (m_logic.m_on_moon || m_logic.m_fire_hose)
      return false;
    if (m_logic.m_doing == Doing::on_foot ()) {
      if (m_walker.grounded () || m_walker.swimming () ||
          m_logic.m_camp.resting)
        return false;
      const position_t pos = m_walker.position ();
      const meters_t agl = position_value (pos)[1] * u::m -
                           session_detail::ground_at (terrain, pos);
      const speed_t vy =
        velocity_value (m_walker.velocity ())[1] * (u::m / u::s);
      return agl >= 3.0f * u::m ||
             (agl >= 2.0f * u::m && vy < -1.5f * (u::m / u::s));
    }
    if (m_logic.m_doing == Doing::pogoing ()) {
      if (m_pogo.grounded ())
        return false;
      const position_t pos = m_pogo.position ();
      const meters_t agl = position_value (pos)[1] * u::m -
                           session_detail::ground_at (terrain, pos);
      return agl >= 3.2f * u::m;
    }
    return false;
  }

  bool GameSession::can_mount_pogo () const {
    return m_logic.m_doing == Doing::on_foot () && !m_walker.swimming () &&
           !m_logic.m_camp.resting && !m_logic.m_haul.active;
  }

  position_t GameSession::fire_hose_reel () const {
    return m_fleet.fire_truck.point (
      displacement (Vec3 (0.46f, 1.44f, -3.23f)));
  }

  bool GameSession::can_take_fire_hose () const {
    if (m_logic.m_fire_hose)
      return false;
    const bool on_foot = m_logic.m_doing == Doing::on_foot () &&
                         !m_walker.swimming () && !m_logic.m_camp.resting &&
                         !m_logic.m_haul.active;
    const bool on_pogo = m_logic.m_doing == Doing::pogoing ();
    if (!on_foot && !on_pogo)
      return false;
    const position_t me = subject_position ();
    const position_t reel = fire_hose_reel ();
    const position_t truck = m_fleet.fire_truck.position ();
    const meters_t to_reel =
      quantity_cast<isq::displacement> (me - reel).magnitude ();
    const meters_t to_truck =
      quantity_cast<isq::displacement> (me - truck).magnitude ();
    return to_reel <= 5.2f * u::m || to_truck <= 5.6f * u::m;
  }
}
