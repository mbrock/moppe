#include <moppe/environment.hh>
#include <moppe/game/blob_shadow.hh>
#include <moppe/game/boarding.hh>
#include <moppe/game/bus.hh>
#include <moppe/game/caddy_render.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/companionship.hh>
#include <moppe/game/fire_truck.hh>
#include <moppe/game/fleet_render.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/glider_render.hh>
#include <moppe/game/harvester_render.hh>
#include <moppe/game/hud.hh>
#include <moppe/game/input_frame.hh>
#include <moppe/game/parking.hh>
#include <moppe/game/player_render.hh>
#include <moppe/game/pogo_render.hh>
#include <moppe/game/sauna_seat.hh>
#include <moppe/game/sling.hh>
#include <moppe/game/walker_render.hh>
#include <moppe/game/wildfire.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/mov/boat.hh>
#include <moppe/mov/car.hh>
#include <moppe/runtime/decision.hh>
#include <moppe/shared/figure.hh>
#include <moppe/shared/fishing.hh>
#include <moppe/shared/garments.hh>
#include <moppe/shared/sand_digger.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <iostream>
#include <set>

namespace moppe::game {
  namespace {
    namespace companionship_parts {
      constexpr auto sand_unit = .002f * u::m;
      PlayerRest player_rest (const CompanionSnapshot& theirs) {
        return {
          .hung = theirs.hung,
          .hammock = theirs.hammock,
          .hammock_load = theirs.hammock_load,
          .swing = theirs.swing,
          .gaze_yaw = theirs.gaze_yaw,
          .gaze_pitch = theirs.gaze_pitch,
          .place_rest = theirs.place_rest,
          .place_rest_load = theirs.place_rest_load,
        };
      }

      bool bathing (const CompanionSnapshot& guest,
                    const SaunaPerformance* action) {
        using enum PlaceRest::Transfer;
        const auto where = guest.place_rest.transfer;
        return action || ((where == ledge || where == futon) &&
                          guest.place_rest_load > proportion_t {});
      }

      direction_t safe_left (const direction_t& up,
                             const direction_t& forward) {
        const direction_t raw = unit_direction (
          cross (direction_value (up), direction_value (forward)));
        if (length2 (direction_value (raw)) > 1e-6f)
          return unit_direction (normalized (direction_value (raw)));
        const direction_t fallback = unit_direction (
          cross (Vec3 (0.0f, 1.0f, 0.0f), direction_value (forward)));
        if (length2 (direction_value (fallback)) > 1e-6f)
          return unit_direction (normalized (direction_value (fallback)));
        return unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
      }

      position_t point_in_frame (const position_t& origin,
                                 const direction_t& forward,
                                 const direction_t& up,
                                 const displacement_t& local) {
        const direction_t left = safe_left (up, forward);
        return origin +
               quantity_cast<isq::position_vector> (
                 along (left, x_of (local)) + along (up, y_of (local)) +
                 along (forward, z_of (local)));
      }

      std::optional<SlingPose> sling_pose_of (const CompanionSnapshot& theirs) {
        const auto crane_load = theirs.equip.crane_truck.load;
        if (!theirs.sling_hooked && !crane_load)
          return {};
        const Machine load =
          theirs.sling_hooked ? theirs.sling_load : *crane_load;
        SlingPose sling;
        const MachineKind& kind = machine_kind (load);
        visit (theirs.fleet, load, [&] (Machine, const auto& p) {
          direction_t fwd {};
          direction_t up {};
          if constexpr (requires { p.render_orientation; }) {
            fwd = p.render_orientation;
            up = p.render_normal;
          } else {
            fwd = p.forward;
            up = p.up;
          }
          sling.ring = point_in_frame (p.position, fwd, up, kind.ring);
          for (std::size_t i = 0; i < kind.legs.size (); ++i)
            sling.legs[i] = point_in_frame (p.position, fwd, up, kind.legs[i]);
        });
        if (theirs.sling_hooked) {
          const HelicopterPose& heli = theirs.fleet.helicopter;
          sling.hook = point_in_frame (
            heli.position, heli.forward, heli.up, sling_hook ());
          sling.taut = theirs.sling_taut;
        } else {
          // The crane's hook holds the ring itself.
          sling.hook = sling.ring;
          sling.taut = true;
        }
        return sling;
      }

      void stamp_peer_snow (RemotePeer& peer,
                            const CompanionSnapshot& theirs,
                            SnowPack& snow,
                            const WorldGround& ground) {
        const Doing mode = theirs.mode;
        const std::optional<Machine> driven = driven_machine (mode);
        const bool foot =
          mode == Doing::on_foot () && theirs.walker && !theirs.lying_down ();
        const bool pogo = mode == Doing::pogoing () && theirs.pogo;
        position_t at = position (Vec3 ());
        direction_t heading = unit_direction (Vec3 (0, 0, 1));
        bool contact = false;
        if (foot) {
          at = theirs.walker->position;
          heading = theirs.walker->heading;
          contact = theirs.walker->grounded && !theirs.walker->swimming;
        } else if (pogo) {
          at = theirs.pogo->position;
          heading = theirs.pogo->heading;
          const meters_t elev =
            terrain::surface_elevation_value (ground.elevation (plan (at))) *
            u::m;
          contact = static_cast<float> (position_value (at)[1]) * u::m <=
                    elev + 0.35f * u::m;
        } else if (driven && machine_kind (*driven).medium == Medium::land) {
          visit (theirs.fleet, *driven, [&] (Machine, const auto& pose) {
            at = pose.position;
            if constexpr (requires { pose.render_orientation; })
              heading = pose.render_orientation;
            else
              heading = pose.forward;
          });
          const meters_t elev =
            terrain::surface_elevation_value (ground.elevation (plan (at))) *
            u::m;
          contact = static_cast<float> (position_value (at)[1]) * u::m <=
                    elev + 1.4f * u::m;
        }
        const proportion_t cover =
          contact ? ground.snow_cover (plan (at)) : 0.0f * proportion[one];
        press_snow_tracks (snow,
                           peer.snow,
                           mode,
                           at,
                           heading,
                           contact,
                           cover,
                           foot ? &*theirs.walker : nullptr);
      }
    }
  }

  void Companionship::notice (std::string words) {
    last_notice = std::move (words);
    notice_at = link ? link->now () : link_time (0.0);
    std::cerr << "moppe: multiplayer: " << last_notice << std::endl;
  }

  bool Companionship::seek (const std::string& address,
                            std::string* error_out) {
    disconnect ();
    target_address = address;
    last_error.clear ();
    CompanionLink::Config config { .address = address };
    std::string error;
    link = CompanionLink::open (config, error);
    if (!link) {
      last_error = error;
      if (error_out)
        *error_out = error;
      std::cerr << "moppe: multiplayer: " << error << std::endl;
      return false;
    }
    pose_clock = link_time (0.0);
    pose_heard = link_time (-1.0);
    stepped = 0.0 * si::second;
    std::cerr << "moppe: multiplayer: " << link->transport_description ()
              << std::endl;
    return true;
  }

  const CompanionSnapshot* Companionship::watched () const {
    if (watching)
      for (const auto& peer : active)
        if (peer.player == watching && peer.camera.lens > degrees_t {})
          return &peer;
    return nullptr;
  }

  void Companionship::cycle_camera () {
    bool next = !watching;
    for (const auto& peer : active) {
      if (next && peer.camera.lens > degrees_t {}) {
        watching = peer.player;
        return;
      }
      if (peer.player == watching)
        next = true;
    }
    watching = 0;
  }

  void Companionship::disconnect () {
    link.reset ();
    target_address.clear ();
    last_error.clear ();
    forget ();
  }

  void Companionship::prefer (Outfit jacket) {
    if (preferred == jacket)
      return;
    preferred = jacket;
    recompute_outfits ();
  }

  AvatarCustomization
  Companionship::dressed (AvatarCustomization avatar) const {
    if (!avatar.tailored () && preferred != outfit)
      avatar.jacket = static_cast<std::size_t> (outfit);
    return avatar;
  }

  void Companionship::recompute_outfits () {
    outfit = preferred;
    if (!link)
      return;
    struct Choice {
      std::uint64_t player;
      Outfit* jacket;
      bool duplicate = false;
    };
    static_assert (max_companions + 1 <= outfit_count);
    std::vector<Choice> choices { { link->player (), &outfit } };
    for (auto& peer : peers) {
      peer.outfit = peer.customization
                      ? peer.customization->avatar.nearest_outfit ()
                      : Outfit::blue_jacket;
      choices.push_back ({ peer.player, &peer.outfit });
    }
    std::ranges::sort (choices, {}, &Choice::player);
    // Reserve all first choices before reassigning any duplicate.
    std::array<bool, outfit_count> taken {};
    for (auto& choice : choices) {
      auto& used = taken[static_cast<std::size_t> (*choice.jacket)];
      choice.duplicate = used;
      used = true;
    }
    for (auto& choice : choices) {
      if (!choice.duplicate)
        continue;
      const auto vacant = std::ranges::find (taken, false);
      if (vacant == taken.end ())
        break;
      *choice.jacket = static_cast<Outfit> (vacant - taken.begin ());
      *vacant = true;
    }
    for (auto& peer : peers) {
      if (!peer.customization)
        continue;
      peer.dressed = peer.customization->avatar;
      if (!peer.dressed.tailored () &&
          peer.dressed.nearest_outfit () != peer.outfit)
        peer.dressed.jacket = static_cast<std::size_t> (peer.outfit);
    }
  }

  std::optional<Outfit>
  Companionship::outfit_of (std::uint64_t player_id) const {
    for (const RemotePeer& peer : peers)
      if (peer.player == player_id)
        return peer.outfit;
    return std::nullopt;
  }

  CompanionSnapshot Companionship::snapshot_of (const GameSession& session,
                                                const WorldSummary& world,
                                                bool day_turning) {
    const GameLogicState& state = session.logic ();
    const seconds_t sim_time =
      static_cast<float> (seconds_into_play (state.m_total_time)) * u::s;
    CompanionSnapshot mine;
    mine.play_time = state.m_total_time;
    const auto& beds = state.m_riga.beds;
    if (!std::ranges::equal (
          beds, RigaPlay::initial_beds, [] (const auto& a, const auto& b) {
            return a.harvests == b.harvests && a.moisture == b.moisture &&
                   a.ripe == b.ripe;
          })) {
      auto& garden = mine.garden.emplace ();
      for (std::size_t i = 0; i < beds.size (); ++i)
        garden[i] = { beds[i].harvests, beds[i].ripe, beds[i].moisture };
    }
    mine.country = state.m_sand.country;
    mine.world = world.tag;
    mine.world_info = world;
    mine.day_hours = day_turning ? state.m_day_hours : clock_time (-1.0);
    mine.mode = state.m_doing;
    mine.signals = state.signals ();
    mine.ride_target = passenger_in (state.m_doing) ? state.m_ride_peer : 0;
    mine.fleet = poses (session.fleet ());
    mine.jeep_in_pickup = state.m_jeep_in_pickup;
    if (state.m_jeep_in_pickup)
      mine.fleet.jeep = jeep_in_pickup_pose (mine.fleet.pickup);
    mine.equip = state.m_equip;
    mine.equip.harvester.stumps.clear ();
    mine.equip.harvester.ground_logs.clear ();
    mine.sling_hooked = state.m_sling.hooked;
    mine.sling_load = state.m_sling.load;
    mine.sling_taut = state.m_sling.stretch > -0.05f * u::m;
    if (state.m_heli_bucket && !state.m_sling.hooked) {
      mine.heli_bucket = HeliBucketSnapshot {
        .dumping = state.m_heli_bucket_dumping,
        .scooping = state.m_heli_bucket_scooping,
        .fill = state.m_heli_bucket_fill,
        .bucket_position = state.m_heli_bucket_pos,
        .hang = state.m_heli_bucket_hang,
      };
    }
    mine.customization = state.m_customization;
    mine.customization->avatar = state.worn_avatar ();
    mine.bus_clock = bus_time (state);
    if (state.m_doing == Doing::driving (Machine::boat))
      mine.helm_rod =
        rod_pose (state.m_fishing.line, state.m_total_time, sim_time);
    if (state.m_doing == Doing::gliding ())
      mine.glider = glider_pose (session.glider ());
    if (state.m_doing == Doing::pogoing ()) {
      mine.pogo = pogo_pose (session.pogo (), state.m_look_pitch);
      if (state.m_fire_hose)
        mine.pogo->hose = HosePose { .aim = state.m_fire_hose_aim,
                                     .spraying = state.m_fire_hose_spraying };
    }
    if (state.m_doing == Doing::parachuting ())
      mine.parachute = parachute_pose (session.parachute ());
    if (state.m_doing == Doing::on_foot ())
      mine.walker = on_foot_pose (session, sim_time);
    if (state.m_doing.on_transit ()) {
      mine.bus = state.m_bus;
      mine.bus_seat = state.m_bus_seat;
      mine.walker = walker_pose (session.walker (), state.m_look_pitch);
      mine.walker->position = state.m_seat_position;
      mine.walker->heading = state.m_seat_heading;
      mine.walker->velocity = state.m_seat_velocity;
    }
    const Camp& camp = state.m_camp;
    mine.hung = camp.has_bed ();
    mine.hammock = camp.active_bed ();
    mine.hammock_load = hammock_load (camp, state.m_total_time);
    mine.swing = camp.swing;
    mine.gaze_yaw = camp.gaze_yaw;
    mine.gaze_pitch = camp.gaze_pitch;
    mine.place_rest = camp.place_rest;
    mine.place_rest_load = place_rest_load (camp, state.m_total_time);
    if (state.m_sauna.seated && camp.resting)
      mine.sauna_pace = state.m_day_haste;
    mine.hearth_laid = hearth_laid (camp);
    mine.hearth = camp.hearth;
    mine.fire_burn = fire_burn (camp, state.m_total_time);
    mine.cable = state.m_cable.line;
    mine.beacons = 0;
    for (std::size_t i = 0; i < state.m_beacons.size () && i < 32; ++i)
      if (state.m_beacons[i].burning ())
        mine.beacons |= 1u << i;
    mine.pan_on = camp.pan.on;
    mine.pan_place = camp.pan.place;
    mine.pan_yaw = camp.pan.yaw;
    mine.pan_cooked =
      pan_cooked (camp.pan, state.m_total_time).numerical_value_in (one) *
      proportion[one];
    mine.pan_turn = camp.pan.turn_at;
    mine.pan_count = static_cast<std::uint8_t> (camp.pan.count);
    std::copy (std::begin (camp.pan.mushrooms),
               std::end (camp.pan.mushrooms),
               std::begin (mine.pan_mushrooms));
    mine.pan_has_fish = camp.pan.has_fish;
    mine.pan_fish = camp.pan.fish;
    mine.pan_eggs = static_cast<std::uint8_t> (camp.pan.eggs);
    mine.pick_used = static_cast<std::uint32_t> (state.m_basket.used);
    return mine;
  }

  void Companionship::hear_of_picks (RemotePeer& peer,
                                     const CompanionSnapshot& theirs,
                                     MushroomPatch& mushrooms) {
    if (theirs.pick_count < peer.picks.size ())
      peer.picks.clear ();
    constexpr std::uint32_t unknown = UINT32_MAX;
    const std::size_t max_picks =
      mushrooms.streaming () ? 65536u : mushrooms.mushroom_count ();
    if (theirs.pick_count > max_picks)
      return;
    peer.picks.resize (theirs.pick_count, unknown);
    for (std::size_t i = 0; i < theirs.picks.size (); ++i) {
      if (theirs.picks_from > peer.picks.size () ||
          i >= peer.picks.size () - theirs.picks_from)
        continue;
      const std::size_t ordinal = std::size_t (theirs.picks_from) + i;
      const std::uint32_t index = theirs.picks[i];
      if (!mushrooms.streaming () && index >= mushrooms.mushroom_count ())
        continue;
      peer.picks[ordinal] = index;
      mushrooms.take (index);
    }
  }

  std::optional<Companionship::Location>
  Companionship::locate (const GameSession& session,
                         const CompanionSnapshot& peer) const {
    if (peer.place_rest_load > .5f * proportion[one])
      return Location { peer.place_rest.seat, peer.place_rest.forward };
    if (peer.lying_down ())
      return Location { hammock_middle (peer.hammock),
                        hammock_along (peer.hammock) };
    if (peer.walker)
      return Location { peer.walker->position, peer.walker->heading };
    if (peer.pogo)
      return Location { peer.pogo->position, peer.pogo->heading };
    if (peer.parachute)
      return Location { peer.parachute->position, peer.parachute->heading };
    if (peer.glider)
      return Location { peer.glider->position, peer.glider->heading };

    const auto seat = passenger_in (peer.mode);
    const auto machine = seat ? seat : driven_machine (peer.mode);
    if (!machine)
      return std::nullopt;
    const CompanionSnapshot* owner = &peer;
    if (seat) {
      if (link && peer.ride_target == link->player ()) {
        const auto vehicle = session.machine_body (*seat);
        const auto where = machine_kind (*seat).passenger_seat;
        return Location { where ? vehicle.point (*where) : vehicle.position,
                          vehicle.forward };
      }
      const auto host = std::ranges::find (
        active, peer.ride_target, &CompanionSnapshot::player);
      if (host == active.end ())
        return std::nullopt;
      owner = &*host;
    }
    return visit (owner->fleet, *machine, [&] (Machine m, const auto& pose) {
      Location result { seat ? passenger_seat (*owner, m) : pose.position, {} };
      if constexpr (requires { pose.render_orientation; })
        result.heading = pose.render_orientation;
      else
        result.heading = pose.forward;
      return result;
    });
  }

  void Companionship::leave_ride (GameSession& session) {
    GameLogicState& state = session.logic ();
    const auto seat = passenger_in (state.m_doing);
    if (!seat)
      return;
    const auto left =
      companionship_parts::safe_left (state.m_seat_up, state.m_seat_heading);
    const auto medium = machine_kind (*seat).medium;
    const bool water = medium == Medium::water;
    const bool flying = medium == Medium::air;
    const auto side = (water ? 1.1f : flying ? 2.0f : 1.4f) * u::m;
    const auto carry = flying ? 1.f : water ? .5f : .35f;
    session.walker ().spawn (
      state.m_seat_position -
        quantity_cast<isq::position_vector> (along (left, side)),
      state.m_seat_heading,
      velocity (velocity_value (state.m_seat_velocity) * carry));
    state.m_ride_peer = 0;
    session.set_mode (Doing::on_foot ());
  }

  struct Companionship::RideRules {
    struct Facts {
      bool riding, host_present, kept, dismount, auto_board;
      std::optional<Machine> driven;
      bool operator== (const Facts&) const = default;
    };
    struct Ride {
      enum { follow, leave, displaced, board } action;
      Machine machine = Machine::jeep;
      bool operator== (const Ride&) const = default;
    };
    using Turn = runtime::Decision<Facts, Ride>;

    static Turn::Rule passenger () {
      for (;;) {
        const auto f = std::get<Facts> (co_yield Turn::begin ());
        if (!f.riding)
          continue;
        // A departure and a fresh boarding never share a tick.
        auto bid =
          Turn::veto ([] (const Ride& r) { return r.action == Ride::board; });
        if (f.host_present)
          bid.post.push_back (Ride { Ride::follow });
        co_yield std::move (bid);
      }
    }

    static Turn::Rule seat_lost () {
      for (;;) {
        const auto f = std::get<Facts> (co_yield Turn::begin ());
        if (!f.kept) {
          auto bid = Turn::veto (
            [] (const Ride& r) { return r.action == Ride::follow; });
          bid.post.push_back (Ride { Ride::displaced });
          co_yield std::move (bid);
        }
      }
    }

    static Turn::Rule mount_key () {
      for (;;) {
        const auto f = std::get<Facts> (co_yield Turn::begin ());
        if (f.riding && f.dismount)
          co_yield Turn::veto (
            [] (const Ride& r) { return r.action != Ride::leave; });
      }
    }

    static Turn::Rule step_off () {
      for (;;) {
        const auto f = std::get<Facts> (co_yield Turn::begin ());
        if (f.riding)
          co_yield Turn::offer ({ Ride::leave });
      }
    }

    static Turn::Rule capture () {
      for (;;) {
        const auto f = std::get<Facts> (co_yield Turn::begin ());
        if (f.auto_board)
          co_yield Turn::offer (
            { Ride::board,
              f.driven && machine_kind (*f.driven).passenger_seat
                ? *f.driven
                : Machine::jeep });
      }
    }

    static Turn::Game rules () {
      Turn::Game game;
      game.add (capture ());
      game.add (passenger ());
      game.add (seat_lost ());
      game.add (mount_key ());
      // Silent departure is the fallback, mandatory on the mount key.
      game.add (step_off ());
      return game;
    }
    runtime::CachedDecision<Facts, Ride> turn { rules () };
  };

  Companionship::Companionship () = default;
  Companionship::~Companionship () = default;
  Companionship::Companionship (Companionship&&) noexcept = default;
  Companionship& Companionship::operator= (Companionship&&) noexcept = default;

  displacement_t companion_grip (direction_t facing, scale_factor_t size) {
    return (along (facing, .46f * u::m) + displacement ({}, 1.16f * u::m, {})) *
           size.numerical_value_in (one);
  }

  displacement_t companion_waist (scale_factor_t size) {
    return displacement ({}, .83f * u::m * size.numerical_value_in (one), {});
  }

  void Companionship::carry_along (GameSession& session,
                                   const InputFrame& input,
                                   seconds_t dt,
                                   const mov::TrunkField& trunks) {
    auto& c = session.carry;
    auto& walker = session.walker ();
    const auto& state = session.logic ();
    const auto requesting = [&] (const CompanionSnapshot& peer) {
      return link && peer.walker && peer.mode == Doing::on_foot () &&
             peer.walker->carry.load == Load::companion &&
             peer.walker->carry.peer == link->player ();
    };
    if (refused_lift && !std::ranges::any_of (active, [&] (const auto& peer) {
          return peer.player == refused_lift && requesting (peer);
        }))
      refused_lift = 0;
    const auto host = std::ranges::find_if (active, [&] (const auto& peer) {
      if (!requesting (peer) || peer.player == refused_lift)
        return false;
      // Crossed grabs: the lower player ID keeps the grip. Never give
      // up a loose object or a different passenger to accept a lift.
      if (c.load != Load::none)
        return c.peer == peer.player && peer.player < link->player ();
      return !c.carried_by || peer.player == c.carried_by;
    });
    if (host == active.end ()) {
      c.carried_by = 0;
      return;
    }
    if (c.peer)
      c = {};
    // Each player owns their own motion. Check the invitation against
    // our feet, never accept a destination supplied by a remote player.
    const auto& arms = *host->walker;
    const auto feet = walker.position ();
    const auto size = host->customization ? host->customization->avatar.scale ()
                                          : 1.f * scale_factor[one];
    const auto lift =
      companion_grip (arms.heading, size) - companion_waist (walker.scale ());
    const displacement_t step = arms.position - feet + lift;
    const auto guest = walker.scale ().numerical_value_in (one);
    const auto low = displacement ({}, .38f * u::m * guest, {});
    const auto high = displacement ({}, 1.32f * u::m * guest, {});
    const mov::MoverScene scene (&trunks, session.physics ().id ());
    if (y_of (lift) < meters_t {} ||
        std::abs (direction_value (arms.heading)[1]) > .5f ||
        state.m_doing != Doing::on_foot () || state.m_camp.resting ||
        state.m_sitting || state.m_holding_phone || state.m_camp.pan.on ||
        line_out (state.m_fishing.line) || state.m_sand.active ||
        state.m_sauna.busy () || state.m_fire_hose || walker.on_runners () ||
        walker.swimming () || session.hauling () ||
        input.boost > .1f * proportion[one] || input.toggle_mount ||
        input.use || abs (input.drive) > .2f * control_signal[one] ||
        abs (input.turn) > .2f * control_signal[one] || input.point_hand[0] ||
        input.point_hand[1] ||
        (arms.position - feet).magnitude () >
          2.f * u::m * size.numerical_value_in (one) ||
        scene.cast_mover (feet, low, high, .24f * u::m * guest, step) <
          1.f * proportion[one]) {
      refused_lift = host->player;
      c.carried_by = 0;
      return;
    }
    if (!c.carried_by)
      notice ("Move or jump to wriggle free");
    c.carried_by = host->player;
    const auto across =
      unit_direction (cross (Vec3 (0, 1, 0), direction_value (arms.heading)));
    walker.spawn (feet + as_move (step * smoothing_alpha (17.f / u::s, dt)
                                           .numerical_value_in (one)),
                  across);
  }

  void Companionship::ride_along (GameSession& session, InputFrame& input) {
    GameLogicState& state = session.logic ();
    const std::uint64_t my_id = link ? link->player () : 0;
    const bool someone_in_our_boat =
      std::ranges::any_of (active, [my_id] (const CompanionSnapshot& peer) {
        return passenger_in (peer.mode) == Machine::boat &&
               (peer.ride_target == my_id || peer.ride_target == 0);
      });
    session.boat ().set_passenger (someone_in_our_boat);

    // Bus riders can slide to another seat independently of a capture.
    const bool kept = resolve_seats (state, my_id, active);
    const bool riding = passenger_in (state.m_doing).has_value ();
    const bool auto_board = !active.empty () && !rode_along &&
                            moppe::environment ("MOPPE_RIDE_ALONG");
    if (!riding && !auto_board)
      return;

    const auto host =
      std::ranges::find (active, state.m_ride_peer, &CompanionSnapshot::player);
    if (!m_ride_rules)
      m_ride_rules = std::make_unique<RideRules> ();
    const auto ride = m_ride_rules->turn.choose ({
      .riding = riding,
      .host_present = host != active.end (),
      .kept = kept,
      .dismount = input.toggle_mount,
      .auto_board = auto_board,
      .driven =
        auto_board ? driven_machine (active.front ().mode) : std::nullopt,
    });
    using Ride = RideRules::Ride;
    switch (ride.action) {
    case Ride::follow:
      keep_seat (state, *host);
      break;
    case Ride::displaced:
      notice ("That seat is no longer free");
      [[fallthrough]];
    case Ride::leave:
      leave_ride (session);
      input.toggle_mount = false;
      break;
    case Ride::board:
      rode_along = true;
      take_seat (session, active.front (), ride.machine);
      break;
    }
  }

  void Companionship::keep_time (GameSession& session) {
    if (!link)
      return;
    const RemotePeer* leader = nullptr;
    for (const RemotePeer& peer : peers) {
      if (!peer.snapshot)
        continue;
      if (!leader) {
        leader = &peer;
        continue;
      }
      const play_time_t peer_bus =
        peer.snapshot->bus_clock + peer.track.delay ();
      const play_time_t lead_bus =
        leader->snapshot->bus_clock + leader->track.delay ();
      if (peer_bus > lead_bus + 1.0 * si::second ||
          (abs (peer_bus - lead_bus) <= 1.0 * si::second &&
           peer.player > leader->player))
        leader = &peer;
    }
    if (leader && leader->snapshot)
      keep_bus_time (session.logic (),
                     *leader->snapshot,
                     leader->track.delay (),
                     link->player ());
  }

  void Companionship::meet_strangers (const GameSession& session,
                                      seconds_t interval) {
    strangers.clear ();
    for (RemotePeer& peer : peers) {
      if (!peer.snapshot) {
        peer.strangers_were.reset ();
        continue;
      }
      const CompanionSnapshot& theirs = *peer.snapshot;
      std::array<position_t, machine_count> were {};
      for (int i = 0; i < machine_count; ++i) {
        const Machine machine = static_cast<Machine> (i);
        if (theirs.equip.water_cargo.carries (machine) ||
            (machine == Machine::jeep && theirs.jeep_in_pickup))
          continue;
        MachineBody body;
        body.machine = machine;
        bool has_authoritative_velocity = false;
        visit (theirs.fleet, machine, [&] (Machine, const auto& pose) {
          body.position = pose.position;
          if constexpr (requires { pose.render_orientation; }) {
            body.forward = pose.render_orientation;
            body.up = pose.render_normal;
          } else {
            body.forward = pose.forward;
            body.up = pose.up;
          }
          if constexpr (requires { pose.velocity; }) {
            body.velocity = pose.velocity;
            has_authoritative_velocity = true;
          }
          if constexpr (requires { pose.trailer_position; }) {
            body.towing = true;
            body.towed_position = pose.trailer_position;
            body.towed_forward = pose.trailer_forward;
            body.towed_up = pose.trailer_up;
          }
        });
        const auto local = session.machine_body (machine);
        were[i] = body.position;
        // The first packet can arrive before the newcomer has a chance
        // to move aside. An overlap at that instant is not an impact.
        // Once clear, even a return to the same bay is a real collision.
        const auto bit = 1u << i;
        // A delayed bike can block the very line we are trying to repeat.
        // Let riders pass through each other until clear of the timed ride.
        if (timing_echo && machine == Machine::bike &&
            driven_machine (theirs.mode) == Machine::bike) {
          peer.shared_bays |= bit;
          continue;
        }
        const bool shared = (peer.shared_bays & bit) != 0;
        if (!peer.strangers_were || shared) {
          const auto separation = (local.position - body.position).magnitude ();
          const auto clearance =
            shared ? 2.f * Parking::bay_radius (machine) : 1.5f * u::m;
          if (separation < clearance) {
            peer.shared_bays |= bit;
            continue;
          }
          peer.shared_bays &= ~bit;
        }
        // Re-parking is a teleport, never estimate a velocity from it.
        if (!shared && !has_authoritative_velocity && peer.strangers_were &&
            std::isfinite (seconds_value (interval)) &&
            interval > 0.0f * si::second) {
          const displacement_t moved = quantity_cast<isq::displacement> (
            body.position - (*peer.strangers_were)[i]);
          if (moved.magnitude () < 5.0f * u::m)
            body.velocity = quantity_cast<isq::velocity> (moved / interval);
        }
        strangers.push_back (body);
      }
      peer.strangers_were = were;
    }
  }

  std::vector<CompanionSnapshot>
  Companionship::hear (MushroomPatch& mushrooms,
                       const WorldSummary& world,
                       mov::TrunkField* trunks,
                       std::vector<std::uint32_t>* newly_felled,
                       WildfireSystem* wildfire,
                       const plan_extent_t* period) {
    std::vector<CompanionSnapshot> newly_met;
    if (!link)
      return newly_met;

    if (const std::string err = link->last_error ();
        !err.empty () && err != last_error) {
      last_error = err;
      notice ("Connection lost: " + err);
    }

    arrived.clear ();
    link->set_world (world);
    link->receive (arrived);
    const link_time_t now = link->now ();
    pose_clock =
      pose_heard < link_time (0.0)
        ? now
        : pose_clock +
            (stepped > 0.0 * si::second ? stepped : now - pose_heard);
    pose_heard = now;
    stepped = 0.0 * si::second;

    if (link->heard_elsewhere ()) {
      const std::optional<WorldSummary> other = link->elsewhere_world ();
      const std::string note = other
                                 ? describe_world_mismatch (world, *other)
                                 : "Someone is playing, but in another world";
      if (arrived.empty () && peers.empty ()) {
        if (!elsewhere || note != elsewhere_note) {
          elsewhere = true;
          elsewhere_note = note;
          last_logged_elsewhere = note;
          notice (elsewhere_note);
        }
      } else if (note != last_logged_elsewhere) {
        last_logged_elsewhere = note;
        std::cerr << "moppe: multiplayer: " << note << std::endl;
      }
    }

    bool roster_changed = false;
    const std::size_t chats_before = incoming_chats.size ();
    for (CompanionSnapshot& theirs : arrived) {
      elsewhere = false;
      elsewhere_note.clear ();
      RemotePeer* peer = nullptr;
      for (RemotePeer& existing : peers)
        if (existing.player == theirs.player) {
          peer = &existing;
          break;
        }
      if (!peer) {
        if (peers.size () >= max_companions)
          continue;
        std::set<std::uint32_t> used_slots;
        for (const RemotePeer& existing : peers)
          used_slots.insert (existing.slot);
        std::uint32_t free_slot = 1;
        while (used_slots.contains (free_slot))
          ++free_slot;
        peers.push_back (RemotePeer {
          .player = theirs.player,
          .slot = free_slot,
          .address = link->address_of (theirs.player),
        });
        peer = &peers.back ();
        roster_changed = true;
        newly_met.push_back (theirs);
      } else {
        if (!peer->track.present (now))
          peer->picks.clear ();
        if (const std::string addr = link->address_of (theirs.player);
            !addr.empty ())
          peer->address = addr;
      }
      hear_of_picks (*peer, theirs, mushrooms);
      // Collect every strip, even on frames which skip several poses.
      if (const auto& box = theirs.sand; box && box->driving) {
        if (peer->sand_bed.empty ())
          peer->sand_bed = sand::detail::surface (SandPlay {});
        const auto start = box->strip * box->bed.size ();
        for (std::size_t i = 0; i < box->bed.size (); ++i)
          peer->sand_bed[start + i] =
            box->bed[i] * companionship_parts::sand_unit;
      }
      if (theirs.customization) {
        if (!peer->customization ||
            peer->customization->avatar != theirs.customization->avatar)
          roster_changed = true;
        peer->customization = theirs.customization;
      }
      if (!theirs.felled.empty ()) {
        for (const FelledTree& ft : theirs.felled) {
          if (std::ranges::find (peer->felled_ids, ft.tree_index) !=
              peer->felled_ids.end ())
            continue;
          if (peer->felled_ids.size () < 4096u)
            peer->felled_ids.push_back (ft.tree_index);
          peer->stumps.push_back (ft.stump);
          if (peer->stumps.size () > 128)
            peer->stumps.erase (peer->stumps.begin ());
          if (trunks)
            trunks->remove_tree (ft.tree_index);
          if (newly_felled)
            newly_felled->push_back (ft.tree_index);
        }
      }
      if (wildfire && !theirs.wildfires.empty ()) {
        const plan_extent_t wrap =
          period ? *period : plan_extent (0.0f * u::m, 0.0f * u::m);
        wildfire->merge_remote (theirs.wildfires, wrap, trunks);
      }
      if (theirs.chat_seq > peer->last_chat_seq && !theirs.chat_text.empty ()) {
        peer->last_chat_seq = theirs.chat_seq;
        incoming_chats.push_back (PeerChatEvent {
          .player = peer->player,
          .outfit = peer->outfit,
          .text = theirs.chat_text,
        });
      }
      peer->hours = theirs.day_hours;
      peer->last_play_time = theirs.play_time;
      peer->track.push (std::move (theirs), now);
    }

    // Retire peers who have fallen silent.
    std::vector<RemotePeer> departed;
    std::erase_if (peers, [&] (RemotePeer& peer) {
      if (peer.track.present (now))
        return false;
      if (peer.announced)
        departed.push_back (std::move (peer));
      roster_changed = true;
      return true;
    });

    if (roster_changed) {
      recompute_outfits ();
      for (std::size_t i = chats_before; i < incoming_chats.size (); ++i)
        if (const std::optional<Outfit> assigned =
              outfit_of (incoming_chats[i].player))
          incoming_chats[i].outfit = *assigned;
    }

    for (RemotePeer& peer : peers) {
      if (peer.track.present (now) && !peer.announced) {
        peer.announced = true;
        if (peers.size () == 1)
          notice ("Your companion has arrived");
        else
          notice ("A companion in " + std::string (outfit_name (peer.outfit)) +
                  " has arrived (" + std::to_string (peers.size () + 1) +
                  " players)");
        std::cerr << "moppe: multiplayer: companion #" << peer.slot << " ("
                  << outfit_name (peer.outfit) << ") at " << peer.address
                  << std::endl;
      }
    }
    for (const RemotePeer& gone : departed) {
      if (peers.empty ())
        notice ("Your companion has gone");
      else
        notice ("A companion in " + std::string (outfit_name (gone.outfit)) +
                " has gone");
    }

    // Leading day clock across all peers whose day is turning.
    hours = clock_time (-1.0);
    for (const RemotePeer& peer : peers)
      if (peer.hours >= clock_time (0.0) && peer.hours > hours)
        hours = peer.hours;

    return newly_met;
  }

  void Companionship::follow (GameSession& session,
                              const WorldSummary& world,
                              const WorldGround& ground,
                              bool day_turning,
                              seconds_t interval,
                              WildfireSystem* wildfire,
                              const SaunaSite* sauna) {
    auto& tray = session.logic ().m_sand;
    auto& outing = tray.country;
    if (!link) {
      if (tray.crew.catching && tray.active && !outing.active)
        sand::mount (tray);
      tray.crew = {};
      if (outing.visitor || outing.count) {
        outing.count = 0;
        outing.driving = outing.visitor = outing.yielding = false;
        outing.course.lifting = false;
      }
      return;
    }
    const link_time_t now = link->now ();
    const position_t subject = session.subject_position ();
    const plan_extent_t period = ground.period ();
    const seconds_t sim_time =
      static_cast<float> (seconds_into_play (session.logic ().m_total_time)) *
      u::s;
    const seconds_t fx_dt = std::isfinite (seconds_value (interval))
                              ? std::clamp (interval, 0.0f * u::s, 0.05f * u::s)
                              : 0.0f * u::s;

    active.clear ();
    active_outfits.clear ();
    for (RemotePeer& peer : peers) {
      const auto last_hearth = peer.snapshot && peer.snapshot->hearth_laid
                                 ? std::optional { peer.snapshot->hearth }
                                 : std::nullopt;
      peer.snapshot = peer.track.advance (now, interval);
      if (!peer.snapshot)
        continue;
      rebase_snapshot (*peer.snapshot, subject, period);
      CompanionSnapshot& theirs = *peer.snapshot;
      // A harvest starts a new crop. Within it, water and growth only
      // advance. Never replay a peer's meal or reach on the local walker.
      if (theirs.garden) {
        auto& beds = session.logic ().m_riga.beds;
        for (std::size_t i = 0; i < beds.size (); ++i) {
          auto& bed = beds[i];
          const auto& other = (*theirs.garden)[i];
          if (other.harvests > bed.harvests) {
            bed.harvests = other.harvests;
            bed.ripe = other.ripe;
            bed.moisture = other.moisture;
          } else if (other.harvests == bed.harvests) {
            bed.ripe = std::max (bed.ripe, other.ripe);
            bed.moisture = std::max (bed.moisture, other.moisture);
          }
        }
      }
      // The hill draws its own riders. The walker's parked position is
      // under the gate, where it would also invite a spurious lift.
      if (theirs.run)
        theirs.walker.reset ();
      const auto time = session.logic ().m_total_time;
      const bool warm =
        theirs.hearth_laid && theirs.fire_burn > proportion_t {};
      if (!last_hearth ||
          length (terrain::torus_offset (
            plan (*last_hearth), plan (theirs.hearth), period)) > .3f * u::m) {
        peer.thaw = {};
        peer.heat_initial = {};
        peer.heat_changed = time;
      }
      if (warm != peer.fire_warm) {
        peer.heat_initial = peer.thaw;
        peer.fire_warm = warm;
        peer.heat_changed = time;
      }
      peer.thaw = hearth_thaw (
        warm, peer.heat_initial, seconds_between (time, peer.heat_changed));
      // Appearance may arrive during interpolation between two poses.
      if (theirs.walker && peer.dressed.gardener ())
        theirs.walker->adjusting_pack = {};
      if (sauna)
        theirs.place_rest.transfer =
          sauna_transfer (theirs.place_rest, *sauna, period);
      // Solve the grip against the interpolated feet and skillet.
      if (theirs.pan_on && theirs.walker && !theirs.lying_down () &&
          theirs.place_rest.kind == PlaceRest::Kind::none)
        tend_pan (*theirs.walker,
                  theirs.pan_place,
                  theirs.pan_yaw,
                  Pan::frying * theirs.pan_cooked.numerical_value_in (one),
                  theirs.pan_turn);
      const auto* walker = theirs.mode == Doing::on_foot () && theirs.walker &&
                               !theirs.lying_down ()
                             ? &*theirs.walker
                             : nullptr;
      if (walker && (walker->runners.skating () || walker->runners.skiing ())) {
        peer.snow.last.reset ();
        const auto at = plan (walker->position);
        const bool near = length (at - plan (subject)) < 70.f * u::m;
        if (walker->runners.skiing ())
          peer.ski_trail.cut (*walker,
                              session.logic ().m_snow,
                              ground.snow_cover (at),
                              near ? &session.dust () : nullptr);
        else
          peer.ski_trail.lift ();
        if (walker->runners.skating () && near)
          peer.ice_trail.cut (
            *walker, session.logic ().m_total_time, session.dust ());
        else
          peer.ice_trail.lift ();
      } else {
        peer.ski_trail.lift ();
        peer.ice_trail.lift ();
        companionship_parts::stamp_peer_snow (
          peer, theirs, session.logic ().m_snow, ground);
      }

      // Drive remote peer's firefighting effects (handheld hose, roof water
      // cannon, and helicopter water bucket) locally from their synced source
      // poses so streams render smoothly and douse local wildfires too.
      if (wildfire && fx_dt > 0.0f * u::s) {
        const position_t reel_pos =
          fire_truck_hose_reel_position (theirs.fleet.fire_truck);
        WaterSource water_source;
        const bool walker_hose =
          theirs.walker && theirs.walker->hose && !theirs.lying_down ();
        const bool pogo_hose = theirs.pogo && theirs.pogo->hose;
        if (walker_hose || pogo_hose) {
          const HosePose hose_pose =
            pogo_hose ? *theirs.pogo->hose : *theirs.walker->hose;
          const position_t grip =
            pogo_hose
              ? pogo_hose_grip (*theirs.pogo, sim_time)
              : walker_hose_grip (*theirs.walker,
                                  sim_time,
                                  { &ground.surface (), &ground.trunks });
          const auto nozzle = hand_nozzle (grip, hose_pose.aim);
          peer.fire_hose.step (fx_dt,
                               reel_pos,
                               nozzle.tail,
                               hose_pose.aim,
                               hose_pose.spraying,
                               ground);
          // A remote pogo pose carries no linear velocity.
          const velocity_t carrier =
            pogo_hose ? velocity_t {} : theirs.walker->velocity;
          water_source =
            WaterSource::handheld (nozzle.tip, hose_pose.spraying, carrier);
        } else {
          peer.fire_hose.clear ();
          water_source =
            WaterSource::monitor (theirs.fleet.fire_truck,
                                  theirs.equip.fire_truck,
                                  theirs.fleet.fire_truck.velocity);
        }
        peer.water_cannon.step (
          fx_dt, sim_time, water_source, ground, *wildfire);

        const bool bucket_out = theirs.heli_bucket.has_value ();
        if (bucket_out) {
          const HelicopterPose& heli = theirs.fleet.helicopter;
          const position_t hook = companionship_parts::point_in_frame (
            heli.position, heli.forward, heli.up, sling_hook ());
          if (!theirs.heli_bucket->dumping)
            peer.heli_bucket.sync_fill (theirs.heli_bucket->fill);
          peer.heli_bucket.step (fx_dt,
                                 sim_time,
                                 true,
                                 theirs.heli_bucket->dumping,
                                 hook,
                                 velocity (Vec3 ()),
                                 ground,
                                 *wildfire);
        } else if (peer.heli_bucket.active ()) {
          peer.heli_bucket.clear ();
        }
      }

      active.push_back (theirs);
      active_outfits.push_back (peer.outfit);
      // Keep the received feet for distance checks. Draw an acknowledged
      // passenger in today's arms rather than a round trip behind them.
      if (session.carry.peer == peer.player && theirs.walker &&
          theirs.walker->carry.carried_by == link->player ()) {
        const auto& carrier = session.walker ();
        const auto guest = theirs.customization
                             ? theirs.customization->avatar.scale ()
                             : 1.f * scale_factor[one];
        theirs.walker->position =
          carrier.position () +
          as_move (session.carry.centre - companion_waist (guest));
        theirs.walker->heading = unit_direction (
          cross (Vec3 (0, 1, 0), direction_value (carrier.facing ())));
      }
    }

    if (!outing.active && !tray.natural) {
      auto& crew = tray.crew;
      RemotePeer* partner = nullptr;
      for (auto& peer : peers) {
        if (!peer.snapshot || !peer.snapshot->sand)
          continue;
        if (!partner ||
            (peer.snapshot->sand->driving != partner->snapshot->sand->driving
               ? peer.snapshot->sand->driving
               : peer.player < partner->player))
          partner = &peer;
      }
      if (!partner) {
        if (crew.catching && tray.active)
          sand::mount (tray);
        crew = {};
      } else {
        const auto& other = *partner->snapshot->sand;
        // Start the return stream with the bed we just handed over. The
        // first strip must not replace the other 28 with untouched sand.
        if (crew.passing && !other.driving)
          partner->sand_bed = tray.depth;
        const bool driving = tray.digger.riding && !crew.passing;
        const bool follow_arm =
          other.driving &&
          (crew.watching || !driving || partner->player < link->player ());
        if (follow_arm) {
          if (!crew.catching && !crew.watching) {
            tray.primary = tray.secondary = tray.releasing = false;
            tray.held = SandTool::none;
            crew.aim = other.aim;
            tray.falling.clear ();
          }
          tray.digger = other.arm;
          tray.bucket = other.pail;
          tray.castle = other.castle;
          tray.depth = partner->sand_bed;
          crew.passing = false;
          crew.catching = tray.active;
          crew.watching = !tray.active;
        } else if (tray.active && !crew.passing &&
                   (driving || other.passing ||
                    link->player () < partner->player)) {
          if (!driving) {
            tray.held = SandTool::none;
            crew.left = crew.right = false;
            sand::mount (tray);
          }
          if (crew.paired && !crew.catching && !other.driving &&
              crew.deliveries != other.deliveries)
            sand::build_tower (tray);
          crew.catching = false;
          crew.watching = false;
          crew.aim = other.aim;
          crew.deliveries = other.deliveries;
        }
        crew.paired = tray.active;
      }
    }

    if (outing.active) {
      const CompanionSnapshot* driver = nullptr;
      // Two riders arriving together need one shared course immediately.
      // An occupied seat wins over a late join. On a handoff the previous
      // operator sits out the election until another takes the controls.
      bool together = false, first = !outing.yielding;
      for (const auto& peer : active) {
        if (!peer.country.active)
          continue;
        together = true;
        if (!peer.country.yielding && peer.player < link->player ())
          first = false;
        if (peer.country.driving && (!driver || peer.player < driver->player))
          driver = &peer;
      }
      const bool taking_bike = outing.yielding;
      if (!together || driver)
        outing.yielding = false;
      if (!together && outing.count)
        outing.driving = false;
      if (!driver && together && first)
        outing.driving = true;
      const bool was_guest = outing.visitor;
      outing.visitor =
        driver && (!outing.driving || driver->player < link->player ());
      if (outing.visitor) {
        const auto& course = driver->country.course;
        const bool restart =
          outing.course.round != course.round || (!was_guest && !taking_bike);
        outing.driving = false;
        outing.course = course;
        if (restart) {
          outing.checkpoint = country::pitch;
          country::action (outing, country::retry, true);
        }
      } else if (was_guest) {
        outing.course.lifting = outing.course.hose = false;
      }
      outing.count = 0;
      for (const auto& peer : active) {
        const auto& other = peer.country;
        if (other.active && !other.driving &&
            other.course.round == outing.course.round &&
            outing.count < (outing.driving ? 3 : 2))
          outing.friends[outing.count++] = other.bike;
      }
      // In a pair the roles trade places on one bike. Keep the rider's
      // position warm for Tab or a disconnect, not a spare bike at start.
      if (outing.driving && outing.count == 1) {
        outing.bike = outing.friends.front ();
        outing.launch = outing.follow = outing.bike.y;
        outing.speed = outing.rise = {};
        outing.go = outing.back = outing.held = outing.sprung = false;
        outing.air = outing.preload = outing.buffer = {};
        if (outing.course.crossing == country::gorge &&
            outing.bike.x > 15 * country::pitch)
          outing.checkpoint = 15 * country::pitch;
      }
    }
    meet_strangers (session, interval);

    if (!link->due ())
      return;
    CompanionSnapshot mine = snapshot_of (session, world, day_turning);
    mine.invite = invite;
    mine.pitch = pitch;
    mine.echo = echo;
    mine.run = run;
    mine.camera = local_camera;
    mine.parking_marks = parking_marks;
    const std::uint32_t seq = snapshots_sent++;
    if (tray.active && !outing.active && !tray.natural) {
      auto& box = mine.sand.emplace ();
      box.driving = tray.digger.riding && !tray.crew.passing;
      box.passing = tray.crew.passing;
      box.aim = tray.crew.aim;
      box.deliveries = tray.crew.deliveries;
      if (box.driving) {
        box.arm = tray.digger;
        box.pail = tray.bucket;
        box.castle = tray.castle;
        box.strip = seq % (sand::detail::rows / 2);
        const auto start = box.strip * box.bed.size ();
        for (std::size_t i = 0; i < box.bed.size (); ++i)
          box.bed[i] = std::clamp (
            std::lround (scalar_value (tray.depth[start + i] /
                                       companionship_parts::sand_unit)),
            0L,
            255L);
      }
    }
    const std::vector<std::uint32_t>& picked = session.logic ().m_basket.picked;
    mine.pick_count = static_cast<std::uint32_t> (picked.size ());
    mine.picks_from = companion_pick_window_start (picked.size (), seq);
    for (std::size_t i = mine.picks_from;
         i < picked.size () && mine.picks.size () < companion_pick_window;
         ++i)
      mine.picks.push_back (picked[i]);

    const std::vector<FelledTree>& felled = session.logic ().m_felled_trees;
    mine.felled_count = static_cast<std::uint32_t> (felled.size ());
    mine.felled_from = companion_felled_window_start (felled.size (), seq);
    for (std::size_t i = mine.felled_from;
         i < felled.size () && mine.felled.size () < companion_felled_window;
         ++i)
      mine.felled.push_back (felled[i]);

    if (wildfire)
      mine.wildfires = wildfire->snapshot ();

    if (outgoing_chat_hold > 0.0f * u::s && outgoing_chat_seq != 0 &&
        !outgoing_chat_text.empty ()) {
      mine.chat_seq = outgoing_chat_seq;
      mine.chat_text = outgoing_chat_text;
      outgoing_chat_hold =
        std::max (0.0f * u::s, outgoing_chat_hold - interval);
    }

    link->send (std::move (mine), pose_clock, &session.logic ().m_sauna);
  }

  void Companionship::stage_sauna (const std::optional<SaunaSite>& site,
                                   const SaunaRoom& local,
                                   plan_extent_t period) {
    SaunaCast next;
    if (link && site)
      for (const auto& peer : peers) {
        if (!peer.snapshot || peer.snapshot->mode != Doing::on_foot () ||
            !peer.snapshot->walker)
          continue;
        SaunaRoom visitor;
        if (!link->sample_sauna (
              peer.player, peer.track.picture_time (), visitor))
          continue;
        // A sleeper may still own a hook, never a ladder or a utensil.
        if (peer.snapshot->place_rest.kind != PlaceRest::Kind::none) {
          if (!visitor.pack.hanging ())
            continue;
          visitor = SaunaRoom { .pack = visitor.pack };
        }
        visitor.heat = local.heat;
        if (const auto pose =
              sauna_performance (site, visitor, peer.snapshot->walker, period))
          next.offer (peer.player, *pose, local, sauna_cast);
      }
    sauna_cast = next;
  }

  Companionship::HighFives
  Companionship::high_fives (const FrameView& frame,
                             const WorldGround& ground,
                             const WalkerPose* local,
                             const AvatarCustomization& style,
                             bool basket) const {
    if (peers.empty ())
      return {};
    struct Waver {
      std::uint32_t slot;
      position_t feet;
      scale_factor_t size;
      AvatarSkeleton body;
    };
    // Everyone (including spectators) pairs in player ID order, not local
    // slot order. The snapshots already use the nearest torus image.
    std::map<std::uint64_t, Waver> waving;
    const auto offer = [&] (std::uint64_t id,
                            std::uint32_t slot,
                            const WalkerPose& w,
                            const AvatarCustomization* look,
                            bool carrying) {
      if (!w.waving[1] || w.point_hand[1] <= .25f * proportion[one] ||
          !w.grounded || w.swimming || w.runners.equipped () ||
          w.sitting > proportion_t {} || w.lift || w.carry.carried_by ||
          w.carry.load != Load::none)
        return;
      const figure::ScopedAvatar guard (look);
      auto footing = walker_footing (ground, w);
      footing.origin = w.position;
      waving.emplace (id,
                      Waver { slot,
                              w.position,
                              footing.scale,
                              pose_avatar (local_walker (w, w.position),
                                           frame.environment.time,
                                           carrying,
                                           footing) });
    };
    if (local && !frame.actors.preview_time &&
        frame.actors.active_mode == Doing::on_foot ())
      offer (link ? link->player () : 0, 0, *local, &style, basket);
    for (const auto& peer : peers) {
      const auto& s = peer.snapshot;
      if (!s || !s->walker || s->mode != Doing::on_foot ())
        continue;
      const auto rest = companionship_parts::player_rest (*s);
      if (!rest.on_seat () && !rest.on_hammock () &&
          !sauna_cast.performing (peer.player))
        offer (peer.player,
               peer.slot,
               *s->walker,
               peer.avatar (),
               s->pick_used < s->pick_count);
    }
    HighFives result;
    for (auto& [id, a] : waving) {
      if (result.pose (a.slot))
        continue;
      for (auto& [other, b] : waving) {
        if (other <= id || result.pose (b.slot))
          continue;
        if (high_five (a.body, a.size, b.body, b.size, b.feet - a.feet)) {
          result.poses.emplace (a.slot, a.body);
          result.poses.emplace (b.slot, b.body);
          break;
        }
      }
    }
    return result;
  }

  void Companionship::draw (render::Renderer& r,
                            render::DrawList& dl,
                            seconds_t time,
                            const GameLogicState& logic,
                            const KalnaSite* kalna,
                            const MushroomPatch& mushrooms,
                            BlobShadow& blob,
                            const map::SurfaceGeometry& surface,
                            const WorldGround& ground,
                            const HighFives& greetings) {
    const auto local = dressed (logic.worn_avatar ());
    for (const RemotePeer& peer : peers) {
      if (!peer.snapshot)
        continue;
      const CompanionSnapshot& theirs = *peer.snapshot;

      FleetRiders riders {};
      if (const std::optional<Machine> driven = driven_machine (theirs.mode))
        riders[static_cast<std::size_t> (*driven)].driver = peer.outfit;
      if (const std::optional<Machine> seat = passenger_in (logic.m_doing);
          seat && logic.m_ride_peer == peer.player) {
        Riders& who = riders[static_cast<std::size_t> (*seat)];
        who.passenger = outfit;
        who.passenger_avatar = &local;
        who.passenger_body = logic.m_body.pose ();
        who.passenger_headless = !watching && logic.m_cam_mode == CAM_HELMET;
      }
      for (const RemotePeer& other : peers) {
        if (!other.snapshot || other.player == peer.player)
          continue;
        if (const std::optional<Machine> seat =
              passenger_in (other.snapshot->mode);
            seat && other.snapshot->ride_target == peer.player) {
          Riders& who = riders[static_cast<std::size_t> (*seat)];
          who.passenger = other.outfit;
          who.passenger_avatar = other.avatar ();
          who.passenger_body = {};
          who.passenger_headless =
            watching == other.player && other.snapshot->camera.helmet;
        }
      }

      HarvesterEquip timber;
      if (!peer.stumps.empty ()) {
        timber.stumps = peer.stumps;
        for (CutStump& st : timber.stumps)
          st.root = terrain::nearest_image (
            st.root, theirs.fleet.harvester.position, ground.period ());
      }

      basket.clear ();
      // Inventory updates can arrive ahead of the interpolated hands.
      const auto visible = std::span (peer.picks)
                             .first (std::min<std::size_t> (
                               theirs.pick_count, peer.picks.size ()));
      for (std::size_t i = theirs.pick_used; i < visible.size (); ++i)
        if (mushrooms.has_site (peer.picks[i]))
          basket.push_back (mushrooms.site (peer.picks[i]));
      pan.clear ();
      if (theirs.pan_on) {
        for (int i = 0; i < theirs.pan_count; ++i)
          if (mushrooms.has_site (theirs.pan_mushrooms[i]))
            pan.push_back (mushrooms.site (theirs.pan_mushrooms[i]));
      }

      const bool spraying =
        (theirs.walker && theirs.walker->hose &&
         theirs.walker->hose->spraying) ||
        (theirs.pogo && theirs.pogo->hose && theirs.pogo->hose->spraying);
      // The close cameras look through the spot where visitors stand.
      // Only the operator belongs inside this tabletop view.
      const bool draw_walker =
        theirs.walker.has_value () && !logic.m_sand.active &&
        (theirs.lying_down () || !theirs.mode.on_transit ());
      if (draw_walker && theirs.walker->carry.load != Load::none &&
          !theirs.walker->carry.peer) {
        dl.push ();
        dl.translate (theirs.walker->position +
                      as_move (theirs.walker->carry.centre));
        draw_load (dl, theirs.walker->carry.load);
        dl.pop ();
      }

      std::optional<WalkerPose> seated;
      std::optional<AvatarSkeleton> operator_pose;
      const auto& tray = logic.m_sand;
      if (kalna && (tray.country.active
                      ? tray.country.visitor && theirs.country.driving
                      : theirs.sand && theirs.sand->driving &&
                          (tray.crew.catching || tray.crew.watching))) {
        const auto seat = sand::seat (logic.m_sand, *kalna);
        seated = WalkerPose { .position = terrain::nearest_image (
                                seat.at, dl.origin (), ground.period ()),
                              .heading = seat.forward };
        operator_pose = sand::rider (logic.m_sand, *kalna);
      } else if (kalna && tray.crew.paired && !tray.crew.catching &&
                 theirs.sand && !theirs.sand->driving) {
        RigaFrame place;
        operator_pose = sand::detail::catcher (tray, *kalna, place);
        seated = WalkerPose { .position = terrain::nearest_image (
                                place.at, dl.origin (), ground.period ()),
                              .heading = place.forward };
      }
      const auto* bath = sauna_cast.performing (peer.player);
      PlayerRenderState state {
        .owner_slot = peer.slot,
        .outfit = peer.outfit,
        .avatar_style = peer.avatar (),
        .vehicle_style =
          peer.customization ? &peer.customization->vehicle : nullptr,
        .headless = watching == peer.player && theirs.camera.helmet,
        .hide_walker = watching == peer.player && theirs.camera.helmet,
        .indoors = companionship_parts::bathing (theirs, bath),
        .fleet = &theirs.fleet,
        .riders = riders,
        .equip = &theirs.equip,
        .timber = peer.stumps.empty () ? nullptr : &timber,
        .helm_rod = theirs.helm_rod,
        .sling = companionship_parts::sling_pose_of (theirs),
        .heli_bucket = &peer.heli_bucket,
        .fire_hose = &peer.fire_hose,
        .fire_hose_spraying = spraying,
        .rest = companionship_parts::player_rest (theirs),
        .hearth_laid = theirs.hearth_laid,
        .hearth = theirs.hearth,
        .fire_burn = theirs.fire_burn,
        .pan_on = theirs.pan_on,
        .pan_place = theirs.pan_place,
        .pan_yaw = theirs.pan_yaw,
        .pan_cooked =
          theirs.pan_cooked.numerical_value_in (one) * doneness[one],
        .pan_mushrooms = pan,
        .pan_fish = theirs.pan_has_fish ? &theirs.pan_fish : nullptr,
        .pan_eggs = theirs.pan_eggs,
        .pan_motion =
          pan_motion (Pan::frying * theirs.pan_cooked.numerical_value_in (one),
                      theirs.pan_turn),
        .walker = seated        ? &*seated
                  : draw_walker ? &*theirs.walker
                                : nullptr,
        .performance = bath,
        .basket = basket,
        .pick_base = draw_walker
                       ? pick_origin (mushrooms, *theirs.walker, visible)
                       : std::nullopt,
        .glider = theirs.glider ? &*theirs.glider : nullptr,
        .pogo = theirs.pogo ? &*theirs.pogo : nullptr,
        .parachute = theirs.parachute ? &*theirs.parachute : nullptr,
        .posed = operator_pose ? &*operator_pose : greetings.pose (peer.slot),
      };
      draw_player (r, dl, time, blob, surface, ground, state);
    }
  }

  void Companionship::cast_shadows (render::Renderer& r,
                                    render::DrawList& caster_dl,
                                    const render::ShadowCascade& cascade,
                                    const FrameView& frame,
                                    const WorldGround& ground,
                                    const HighFives& greetings) const {
    for (const auto& peer : peers) {
      if (!peer.snapshot)
        continue;
      const auto& theirs = *peer.snapshot;
      const figure::ScopedAvatar style (peer.avatar ());
      cast_fleet (r, caster_dl, theirs.fleet, &theirs.equip, &cascade);
      const auto near = [&] (position_t at) {
        return length (plan (at) - plan (frame.camera.position)) < 70.f * u::m;
      };
      if (const auto driven = driven_machine (theirs.mode)) {
        if (visit (theirs.fleet, *driven, [&] (Machine, const auto& p) {
              return near (p.position);
            }))
          cast_rider_shadow (r,
                             frame.environment.time,
                             theirs.fleet,
                             *driven,
                             nullptr,
                             peer.slot);
        continue;
      }
      if (!theirs.walker || theirs.mode.on_transit () ||
          theirs.walker->swimming || !near (theirs.walker->position))
        continue;
      const auto* bath = sauna_cast.performing (peer.player);
      const figure::ScopedGarments clothing (
        peer.slot,
        frame.environment.time,
        theirs.walker->position,
        false,
        companionship_parts::bathing (theirs, bath),
        false);
      cast_player_shadow (r,
                          frame.environment.time,
                          ground,
                          *theirs.walker,
                          theirs.pick_used < theirs.pick_count,
                          companionship_parts::player_rest (theirs),
                          bath,
                          greetings.pose (peer.slot));
    }
  }

  void Companionship::draw_glows (render::Renderer& r,
                                  const FrameView& frame,
                                  bool vehicle_effects) const {
    for (const RemotePeer& peer : peers) {
      if (!peer.snapshot)
        continue;
      const CompanionSnapshot& theirs = *peer.snapshot;
      // Beyond the last visible woodsmoke, skip building a remote
      // player's entire flame batch, even when their bike is nearby.
      constexpr meters_t horizon = 420.f * u::m;
      const displacement_t to_fire = theirs.hearth - frame.camera.position;
      draw_player_glows (
        r,
        frame,
        PlayerGlowState {
          .owner_slot = peer.slot,
          .driven = driven_machine (theirs.mode),
          .show_bike_flames = vehicle_effects,
          .fleet = &theirs.fleet,
          .equip = &theirs.equip,
          .water_cannon = &peer.water_cannon,
          .heli_bucket = &peer.heli_bucket,
          .hearth_laid =
            theirs.hearth_laid && dot (to_fire, to_fire) < horizon * horizon,
          .hearth = theirs.hearth,
          .fire_burn = theirs.fire_burn,
        });
    }
  }

  void Companionship::add_readings (HudState& state, const GameSession&) const {
    if (!link || last_notice.empty ())
      return;
    state.notice = last_notice.c_str ();
    state.notice_age =
      static_cast<float> (
        (link->now () - notice_at).numerical_value_in (si::second)) *
      u::s;
  }
}
